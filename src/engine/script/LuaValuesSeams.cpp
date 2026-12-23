// SPDX-License-Identifier: GPL-3.0-or-later
// The client's Lua 5.1 behind the lua-values walk (runtime/script/LuaValues.cpp).
//
// Reading is not protected. Of the calls it makes only lua_checkstack (0x0084DAB0) has a path to a script error:
// above LUAI_MAXCSTACK it answers 0, under it luaD_growstack reallocates the stack, and luaM_realloc_ (0x0085D6F0)
// throws LUA_ERRMEM when the allocator answers null. The client's allocator, luaM_reallocPool (0x008558E0, given to
// lua_newstate by FrameScript_Initialize 0x00819BB0), takes its blocks from SMemAlloc (0x0076E540) and SMemReAlloc
// (0x0076E5E0), which report Storm's out-of-memory error themselves (0x0076E4E0) and answer null only when that
// error is set not to end the process. The memory error is then the one any push of the client's own script
// functions raises unprotected, and the closure made for the protected call below could raise it as well: a
// protected call around the read would not remove it. lua_next (0x0084EF50) raises only for a key the table does
// not hold (findindex 0x0085BD70), and the walk gives it back the key it pushed; lua_rawgeti (0x0084E670) and
// lua_tolstring (0x0084E0E0) on a string allocate nothing.
//
// Pushing is protected: lua_pushlstring, lua_createtable and lua_rawset allocate and run collection steps, and
// lua_pcall itself raises "C stack overflow" from luaD_call (0x00856760) at LUAI_MAXCCALLS nested C calls. The push runs in a
// function of ours under lua_pcall (0x0084EC50); an error in it is a _longjmp from luaD_throw (0x008562E0) to
// luaD_rawrunprotected (0x00855AF0), over our function and the walk's frames, which hold no object with a
// destructor. luaD_pcall (0x00856970) then cuts the stack back to the function and puts the error there; it is
// dropped and the top is as found. The client checks a script function's address before each call
// (OsValidateFunctionPointer, from luaD_precall 0x00856370): ours is named to the registry's check. The function
// itself is one more closure made for each push, under the taint of the code that runs like the values.
//
// Taint. A value pushed takes lua_tainted (0x00D4139C) as its taint, so the values of a push are those the calling
// script function would have pushed with the same calls: nothing here sets lua_tainted, and lua_pcall and
// luaD_precall do not touch it for a C function. A collection step run by a push may leave an addon's taint set, as
// it may for any push of the client's; that is left as it is. Of the three globals luaD_pcall writes one, on an
// error: it clears lua_taintedclosure (0x00D413A4). The mark and the count of native scopes are put back as found.

#include "engine/script/LuaValuesSeams.hpp"

#include "common/Log.hpp"
#include "engine/script/LuaRegistry.hpp"
#include "engine/script/Taint.hpp"
#include "runtime/script/LuaValues.hpp"
#include "wxl/game/Binding.hpp"
#include "wxl/game/Script.hpp"
#include "wxl/offsets/free/lua.hpp"

namespace
{
    namespace gs    = wxl::game::script;
    namespace off   = wxl::offsets;
    namespace taint = wxl::script::taint;

    using CheckStackFn = int(__cdecl*)(void* state, int extra);
    constexpr int kAllResults = -1; // LUA_MULTRET

    int  Top(void* state) { return gs::ArgCount(state); }
    void SetTop(void* state, int index) { gs::SetTop(state, index); }
    int  CheckStack(void* state, int extra) { return wxl::game::Native<CheckStackFn>(off::lua_checkstack)(state, extra); }
    int  Type(void* state, int index) { return gs::Type(state, index); }
    int  ToBoolean(void* state, int index) { return gs::ToBoolean(state, index) ? 1 : 0; }
    double ToNumber(void* state, int index) { return gs::ToNumber(state, index); }
    const char* ToLString(void* state, int index, size_t* length)
    {
        return wxl::game::Native<off::lua_tolstringFn>(off::lua_tolstring)(state, index, length);
    }
    int  Next(void* state, int table) { return gs::Next(state, table); }
    void RawGetI(void* state, int table, int n) { gs::RawGetI(state, table, n); }
    void PushNil(void* state) { gs::PushNil(state); }
    void PushBoolean(void* state, int value) { gs::PushBoolean(state, value != 0); }
    void PushNumber(void* state, double value) { gs::PushNumber(state, value); }
    void PushLString(void* state, const char* bytes, size_t length) { gs::PushLString(state, bytes, length); }
    void CreateTable(void* state, int array, int records)
    {
        wxl::game::Native<off::lua_createtableFn>(off::lua_createtable)(state, array, records);
    }
    void RawSet(void* state, int table) { gs::RawSet(state, table); }

    /// One protected call in progress; one made from inside another has its own.
    struct Protected
    {
        int (*body)(void* state, void* context);
        void* context;
        int   kept;
    };
    Protected* g_protected = nullptr;

    /// What lua_pcall calls: its one result is the value `body` left on top. A script error leaves it by a jump: no
    /// object with a destructor here.
    int __cdecl Trampoline(void* state)
    {
        Protected* const call = g_protected;
        call->kept            = call->body(state, call->context);
        if (call->kept) return 1;
        gs::SetTop(state, 0);
        return 0;
    }

    int Protect(void* state, int (*body)(void* state, void* context), void* context)
    {
        if (!CheckStack(state, 2)) return 0;
        const int          top   = gs::ArgCount(state);
        const taint::State found = taint::Now();
        wxl::game::Native<off::lua_pushcclosureFn>(off::lua_pushcclosure)(state, reinterpret_cast<void*>(&Trampoline), 0);
        Protected        call{ body, context, 0 };
        Protected* const outer = g_protected;
        g_protected            = &call;
        const int status       = gs::PCall(state, 0, kAllResults, 0);
        g_protected            = outer;
        taint::Set(taint::State{ taint::Now().tainted, found.expected, found.closure });
        if (status == 0 && call.kept) return 1;
        if (status != 0)
        {
            const char* message = gs::Type(state, -1) == 4 ? gs::ToString(state, -1) : nullptr; // a string as it stands
            WLOG_WARN("lua-values: a value is not pushed, a script error was raised while it was built: %s",
                      message ? message : "?");
        }
        gs::SetTop(state, top);
        return 0;
    }

    int IsSecure(void*) { return taint::Now().tainted == nullptr ? 1 : 0; }

    const wxl::runtime::luavalues::Host g_host = {
        &Top,      &SetTop,      &CheckStack, &Type,        &ToBoolean,   &ToNumber,    &ToLString, &Next,     &RawGetI,
        &PushNil,  &PushBoolean, &PushNumber, &PushLString, &CreateTable, &RawSet,      &Protect,   &IsSecure,
    };
}

namespace wxl::script
{
    bool InstallLuaValuesSeams()
    {
        static_assert(off::lua_pcall == 0x0084EC50 && off::lua_next == 0x0084EF50 && off::lua_checkstack == 0x0084DAB0);
        if (!AllowCallback(reinterpret_cast<WXL_LuaFunction>(&Trampoline)))
        {
            WLOG_WARN("lua-values: the protected call's function is refused by the callback check: no lua-values service");
            return false;
        }
        wxl::runtime::luavalues::Bind(&g_host);
        return true;
    }
}
