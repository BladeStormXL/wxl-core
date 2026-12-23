// SPDX-License-Identifier: GPL-3.0-or-later
// FrameScript_CreateEvents(names, count) (0x0081B5F0) makes an interface's events from a table of names: an event's
// index is its place in the table, and the client finds the event of a name in a hash, without case, so a name
// present twice gives two indexes to one event. It keeps the pointer to the name, not a copy. It has two callers:
// CGlueMgr::Resume (0x004DA5F0) with 0x29 names, CGGameUI::InitializeFrameXML (0x0052A980) with 0x2D2, at each
// reload too.
//
// Other parties detour the same function, each appending its names to a copy of the table it is given, some
// keeping the place where they appended as their index, and each telling the glue table from the game's by
// count < 0x2D2. This detour is the last of the chain, next to the client: the others then see the client's own
// count, and their names are in the table before ours are appended after them, so none of them moves. Should
// another one run after it all the same, nothing here depends on it: an event's index is looked up by name in the
// client's table (s_scriptEvents 0x00D3F7D0) when the event is raised, never taken from where it was appended, and a
// glue table is never grown to 0x2D2 names.
//
// Raising. FrameScript_SignalEvent(index, L, argCount) (0x0081AA00) takes the event's name then its arguments on
// the stack, argCount counting both, and leaves them there. The scope is the one vFrameScript_SignalEvent
// (0x0081AC90) opens around its pushes and the dispatch, with no taint whatever the code running: one more native
// scope, lua_tainted null, then the three globals as found.
//
// The extension's push function runs in a protected call. A script error raised in it is a _longjmp (0x0088C734,
// from luaD_throw 0x008562E0) to the __setjmp3 of luaD_rawrunprotected (0x00855AF0): with no protected call on the
// stack the client ends. The order is: the owners' guard, lua_pcall, a function of ours, the owners' guard again,
// the extension's function.
//  - A fault in the extension's function is caught by the inner guard before any frame of the client's Lua is
//    left: caught by a guard outside lua_pcall, the frames of the protected call would be dropped with
//    L->errorJmp still pointing into them, and the next script error would jump there.
//  - A script error jumps over the inner guard. _longjmp unwinds the handler chain down to the registration
//    __setjmp3 recorded (RtlUnwind): the guard's frame is unlinked by the unwind, its handler declines an unwind,
//    and nothing of the guard is left on the chain. The line of the inner guard that puts the current owner back is
//    skipped, and the owner it had set is the one the outer guard set too; the outer guard returns and puts back
//    the owner found. No frame crossed by the jump holds an object with a destructor.
// The client checks a script function's address before each call (OsValidateFunctionPointer, from luaD_precall
// 0x00856370): ours is named to the registry's check.

#include "engine/script/InterfaceSeams.hpp"

#include "common/Log.hpp"
#include "engine/hook/Hook.hpp"
#include "engine/script/LuaRegistry.hpp"
#include "engine/script/Taint.hpp"
#include "runtime/script/Interface.hpp"
#include "wxl/game/Binding.hpp"
#include "wxl/game/Script.hpp"
#include "wxl/offsets/free/FrameScript.hpp"
#include "wxl/offsets/free/S.hpp"
#include "wxl/offsets/free/lua.hpp"

#include <climits>
#include <cstring>

namespace
{
    namespace gs     = wxl::game::script;
    namespace off    = wxl::offsets;
    namespace iface  = wxl::runtime::iface;
    namespace owners = wxl::runtime::owners;
    namespace taint  = wxl::script::taint;

    /// The game interface's table has 0x2D2 names, the glue screens' 0x29.
    constexpr uint32_t kGameEventCount = 0x2D2;
    /// s_scriptEvents is a TSFixedArray<FrameScript_EventObject*>: m_alloc, m_count, m_data.
    constexpr size_t kEventsCount = 0x4;
    constexpr size_t kEventsData  = 0x8;
    /// FrameScript_EventObject's key, the pointer to its name (TSHashObject::m_key).
    constexpr size_t kEventName = 0x14;
    /// The last link of the chain, next to the client.
    constexpr int kNextToTheClient = INT_MAX;

    using SignalEventFn = void(__cdecl*)(uint32_t index, void* state, int32_t argCount);
    using CheckStackFn  = int(__cdecl*)(void* state, int extra);
    using GcFn          = int(__cdecl*)(void* state, int what, int data);
    constexpr int kGcStep     = 5; // LUA_GCSTEP
    constexpr int kPushTries  = 3;
    constexpr int kAllResults = -1; // LUA_MULTRET

    off::FrameScript_CreateEventsFn g_origCreateEvents = nullptr;

    void __cdecl CreateEventsDetour(const char** names, uint32_t count)
    {
        if (names && count)
        {
            const bool     game = count >= kGameEventCount;
            const uint32_t room = game ? UINT32_MAX : kGameEventCount - 1 - count;
            iface::Extend(names, count, game ? WXL_INTERFACE_GAME : WXL_INTERFACE_GLUE, room);
        }
        g_origCreateEvents(names, count);
    }

    int32_t IndexOf(const char* name, int32_t hint)
    {
        const uint32_t count = wxl::game::Read<uint32_t>(off::s_scriptEvents + kEventsCount);
        void* const*   data  = wxl::game::Read<void* const*>(off::s_scriptEvents + kEventsData);
        if (!count || !data) return -1;
        const auto named = [data, name](uint32_t i) {
            const void* event = data[i];
            if (!event) return false;
            const char* key = wxl::game::At<const char*>(event, kEventName);
            return key && _stricmp(key, name) == 0;
        };
        if (hint >= 0 && static_cast<uint32_t>(hint) < count && named(static_cast<uint32_t>(hint))) return hint;
        for (uint32_t i = 0; i < count; ++i)
            if (named(i)) return static_cast<int32_t>(i);
        return -1;
    }

    /// One Signal in progress; a Signal made from inside another has its own.
    struct Raising
    {
        owners::Id        owner;
        WXL_PushArguments push;
        void*             user;
        void*             state;
        int               said;     ///< the count `push` answered
        int               status;   ///< lua_pcall's
        bool              returned; ///< `push` came back, without a fault
        bool              miscount; ///< what it answered is not what it pushed
    };
    Raising* g_raising = nullptr;

    void CallPush(void* context)
    {
        auto* raising = static_cast<Raising*>(context);
        raising->said = raising->push(raising->user, raising->state);
    }

    /// What lua_pcall calls. Its results are the arguments: the last `said` values pushed, as for any script
    /// function, and all of them when the count answered is not one it can have pushed. A script error leaves it
    /// by a jump: no object with a destructor here.
    int __cdecl PushTrampoline(void* state)
    {
        Raising* const raising = g_raising;
        raising->returned      = owners::Call(raising->owner, "WXL_PushArguments", &CallPush, raising);
        const int pushed       = gs::ArgCount(state);
        if (!raising->returned)
        {
            gs::SetTop(state, 0);
            return 0;
        }
        if (raising->said == pushed) return pushed;
        raising->miscount = true;
        return raising->said < 0 || raising->said > pushed ? pushed : raising->said;
    }

    void CallProtected(void* context)
    {
        auto* raising   = static_cast<Raising*>(context);
        raising->status = gs::PCall(raising->state, 0, kAllResults, 0);
    }

    /// A value pushed with no taint. A push may run a collection step first, and the step an addon's __gc, after
    /// which the collector leaves that addon's taint set: the value is then dropped, the steps due are run and it
    /// is pushed again (engine/script/LuaRegistry.cpp tells the same of a function's registration).
    template <class Push>
    void PushOwn(void* state, const taint::State& scope, Push push)
    {
        for (int attempt = 1;; ++attempt)
        {
            push();
            if (!taint::Now().tainted) return;
            if (attempt == kPushTries)
            {
                WLOG_WARN("interface: a value is pushed under the taint a finalizer left, after %d tries", attempt);
                taint::Set(scope);
                return;
            }
            gs::SetTop(state, -2);
            wxl::game::Native<GcFn>(off::lua_gc)(state, kGcStep, 0);
            taint::Set(scope);
        }
    }

    int Raise(uint32_t index, const char* name, owners::Id owner, WXL_PushArguments push, void* user)
    {
        void* const state = gs::Context();
        if (!state) return WXL_E_NOT_FOUND;
        const int top = gs::ArgCount(state);

        const taint::State found = taint::Now();
        const taint::Own   own; // the three globals as found when this returns
        const taint::State scope{ nullptr, found.expected + 1, 0 };
        taint::Set(scope);

        wxl::game::Native<CheckStackFn>(off::lua_checkstack)(state, 4);
        PushOwn(state, scope, [state, name] { gs::PushString(state, name); });
        int answer = WXL_OK;
        if (push)
        {
            PushOwn(state, scope, [state] {
                wxl::game::Native<off::lua_pushcclosureFn>(off::lua_pushcclosure)(
                    state, reinterpret_cast<void*>(&PushTrampoline), 0);
            });
            Raising        raising{ owner, push, user, state, 0, 0, false, false };
            Raising* const outer = g_raising;
            g_raising            = &raising;
            const bool held      = owners::Call(owner, "WXL_InterfaceApi::Signal", &CallProtected, &raising);
            g_raising            = outer;
            if (!held)
            {
                // A fault outside the extension's function, in the protected call itself: its frames are gone.
                WLOG_ERROR("interface: event %s: a fault in the protected call around the arguments of '%s'; the "
                           "script state may not recover",
                           name, owners::Name(owner));
                answer = WXL_E_INVALID_ARGUMENT;
            }
            else if (raising.status != 0)
            {
                const char* message = gs::ToString(state, -1);
                WLOG_WARN("interface: event %s is not raised, '%s' raised a script error in its arguments: %s", name,
                          owners::Name(owner), message ? message : "?");
                answer = WXL_E_INVALID_ARGUMENT;
            }
            else if (!raising.returned)
                answer = WXL_E_INVALID_ARGUMENT; // the fault disabled the extension, and the log says so
            else if (raising.miscount)
                WLOG_WARN("interface: event %s: '%s' answered %d argument(s) and pushed another count; %d passed", name,
                          owners::Name(owner), raising.said, gs::ArgCount(state) - top - 1);
        }
        if (answer == WXL_OK)
        {
            // The protected call cleared the mark on an error only; the dispatch starts from the scope either way.
            taint::Set(scope);
            wxl::game::Native<SignalEventFn>(off::FrameScript_SignalEvent)(index, state, gs::ArgCount(state) - top);
        }
        gs::SetTop(state, top);
        return answer;
    }

    void Execute(const char* name, const char* source)
    {
        if (!gs::Context()) return;
        const taint::Own own;
        gs::Execute(source, name);
    }

    void AsOwn(void (*fn)(void*), void* context)
    {
        const taint::Own own;
        fn(context);
    }

    const iface::Host g_host = { &IndexOf, &Raise, &Execute, &AsOwn };
}

namespace wxl::script
{
    bool InstallInterfaceSeams()
    {
        static_assert(off::FrameScript_CreateEvents == 0x0081B5F0 && off::FrameScript_SignalEvent == 0x0081AA00 &&
                      off::s_scriptEvents == 0x00D3F7D0);
        const bool allowed = AllowCallback(reinterpret_cast<WXL_LuaFunction>(&PushTrampoline));
        const bool hooked  = allowed && wxl::hook::Install("FrameScript_CreateEvents", off::FrameScript_CreateEvents,
                                                           reinterpret_cast<void*>(&CreateEventsDetour),
                                                           reinterpret_cast<void**>(&g_origCreateEvents), kNextToTheClient);
        if (!hooked)
        {
            WLOG_WARN("interface: the event names could not be hooked (callback %s): no interface service",
                      allowed ? "allowed" : "refused");
            return false;
        }
        wxl::runtime::iface::Bind(&g_host);
        return true;
    }
}
