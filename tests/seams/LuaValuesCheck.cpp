// SPDX-License-Identifier: GPL-3.0-or-later
// The lua-values service through the 32-bit host: the client's Lua calls at their addresses, and a push inside the
// client's protected call. Values pushed under the taint of the code running, an error raised in the middle of a push,
// and a thousand pushes with the stack, the three taint globals, the current owner and the protected calls open
// compared before and after.
//
// The client's Lua is not here: its functions are stand-ins put at their addresses (tests/FakeLua.hpp). lua_pcall
// (0x0084EC50) is made as the client's is: luaD_rawrunprotected (0x00855AF0) records where to come back with
// _setjmp3(buffer, 0) and an error comes back by longjmp, as luaD_throw (0x008562E0) does, over the frames of the
// host's function and of the walk. luaD_pcall (0x00856970) then cuts the stack back to the function, puts the error
// there and clears the mark of a tainted closure. The closure of the protected call itself is not made to fail: no
// protected call of the service is open around it.

#include "tests/seams/Harness.hpp"

#include "engine/script/LuaValuesSeams.hpp"
#include "runtime/Owners.hpp"
#include "runtime/script/LuaValues.hpp"
#include "tests/FakeLua.hpp"
#include "wxl/game/Script.hpp"
#include "wxl/offsets/free/L.hpp"
#include "wxl/offsets/free/O.hpp"
#include "wxl/offsets/free/lua.hpp"

#include <windows.h>

#include <csetjmp>
#include <cstring>
#include <string>

namespace harness
{
    namespace
    {
        namespace off    = wxl::offsets;
        namespace gs     = wxl::game::script;
        namespace fl     = fakelua;
        namespace lv     = wxl::runtime::luavalues;
        namespace owners = wxl::runtime::owners;

        struct Taint
        {
            const char* tainted;
            int32_t     expected;
            int32_t     closure;
            bool operator==(const Taint&) const = default;
        };
        const char*& Tainted() { return *reinterpret_cast<const char**>(off::lua_tainted); }
        int32_t&     Expected() { return *reinterpret_cast<int32_t*>(off::lua_taintexpected); }
        int32_t&     Closure() { return *reinterpret_cast<int32_t*>(off::lua_taintedclosure); }
        Taint        Now() { return Taint{ Tainted(), Expected(), Closure() }; }
        void         Set(const Taint& t)
        {
            Tainted()  = t.tainted;
            Expected() = t.expected;
            Closure()  = t.closure;
        }

        struct ErrorJump
        {
            jmp_buf    buffer;
            ErrorJump* previous;
        };
        ErrorJump* g_errorJump = nullptr;
        int        g_state     = 0;
        int        g_refused   = 0; ///< script functions the client's check would have refused, fatally
        int        g_pcalls    = 0;
        off::OsValidateFunctionPointerFn g_validate = nullptr;

        void __cdecl FakeValidateOriginal(const void*) { ++g_refused; }

        /// luaD_throw: the jump to the protected call open.
        void Raise()
        {
            if (!g_errorJump)
            {
                std::printf("FAIL a script error with no protected call open: the client ends here\n");
                std::fflush(stdout);
                ExitProcess(1);
            }
            longjmp(g_errorJump->buffer, 1);
        }

        void __cdecl FakePushCClosure(void*, void* function, int)
        {
            fl::Value v = fl::Nil();
            v.type      = 6;
            v.function  = function;
            fl::g.stack.push_back(v);
        }

        /// lua_pcall with no argument and every result kept. No object with a destructor in this frame.
        int __cdecl FakePCall(void* state, int, int, int)
        {
            ++g_pcalls;
            const size_t function = fl::g.stack.size() - 1;
            const size_t base     = fl::g.base;
            ErrorJump    jump;
            jump.previous = g_errorJump;
            g_errorJump   = &jump;
            if (_setjmp3(jump.buffer, 0) == 0)
            {
                const auto fn = reinterpret_cast<gs::Function>(fl::g.stack[function].function);
                g_validate(reinterpret_cast<const void*>(fn));
                fl::g.base         = function + 1;
                const int results  = fn(state);
                const size_t first = fl::g.stack.size() - static_cast<size_t>(results);
                for (int i = 0; i < results; ++i) fl::g.stack[function + static_cast<size_t>(i)] = fl::g.stack[first + static_cast<size_t>(i)];
                fl::g.stack.resize(function + static_cast<size_t>(results));
                fl::g.base  = base;
                g_errorJump = jump.previous;
                return 0;
            }
            fl::g.base  = base;
            g_errorJump = jump.previous;
            fl::g.stack.resize(function);
            fl::PushLString(state, "not enough memory", 17);
            Closure() = 0;
            return 4; // LUA_ERRMEM
        }

        template <class Fn>
        bool Put(uintptr_t address, Fn* target)
        {
            if (!InClientImage(address, 5)) return false;
            DWORD old = 0;
            if (!VirtualProtect(reinterpret_cast<void*>(address), 5, PAGE_EXECUTE_READWRITE, &old)) return false;
            auto*         code     = reinterpret_cast<uint8_t*>(address);
            const int32_t distance = static_cast<int32_t>(reinterpret_cast<uintptr_t>(target) - (address + 5));
            code[0]                = 0xE9;
            std::memcpy(code + 1, &distance, sizeof distance);
            FlushInstructionCache(GetCurrentProcess(), code, 5);
            return true;
        }

        WXL_LuaValue N(double n)
        {
            WXL_LuaValue v{};
            v.type   = 3;
            v.number = n;
            return v;
        }
        WXL_LuaValue S(const char* s, uint32_t size)
        {
            WXL_LuaValue v{};
            v.type  = 4;
            v.bytes = s;
            v.size  = size;
            return v;
        }
        WXL_LuaValue T(uint32_t pairs)
        {
            WXL_LuaValue v{};
            v.type  = 5;
            v.pairs = pairs;
            return v;
        }
    }

    void CheckLuaValues()
    {
        const bool made =
            InClientImage(off::lua_tainted, 12) && Put(off::lua_gettop, &fl::GetTop) && Put(off::lua_settop, &fl::SetTop) &&
            Put(off::lua_checkstack, &fl::CheckStack) && Put(off::lua_type, &fl::Type) && Put(off::lua_toboolean, &fl::ToBoolean) &&
            Put(off::lua_tonumber, &fl::ToNumber) && Put(off::lua_tolstring, &fl::ToLString) && Put(off::lua_next, &fl::Next) &&
            Put(off::lua_rawgeti, &fl::RawGetI) && Put(off::lua_pushnil, &fl::PushNil) && Put(off::lua_pushboolean, &fl::PushBoolean) &&
            Put(off::lua_pushnumber, &fl::PushNumber) && Put(off::lua_pushlstring, &fl::PushLString) &&
            Put(off::lua_createtable, &fl::CreateTable) && Put(off::lua_rawset, &fl::RawSet) &&
            Put(off::lua_pushcclosure, &FakePushCClosure) && Put(off::lua_pcall, &FakePCall);
        if (!made)
        {
            std::printf("FAIL the client's Lua functions are outside this test's image: the lua-values service not checked\n");
            ++g_failures;
            return;
        }
        CHECK(wxl::script::InstallLuaValuesSeams());
        g_validate    = Detour("OsValidateFunctionPointer", static_cast<off::OsValidateFunctionPointerFn>(&FakeValidateOriginal));
        fl::g         = fl::State{};
        fl::g.raise   = &Raise;
        fl::g.tainted = reinterpret_cast<const char**>(off::lua_tainted);
        void* const                   L   = &g_state;
        const WXL_LuaValuesApi* const api = lv::Api();
        const Taint                   clean{ nullptr, 0, 0 };
        Set(clean);

        // Nested tables, as the client's own code and as an addon's: each value takes the taint of the code running,
        // and the three globals are as found.
        const WXL_LuaValue list[] = {
            T(3), N(1), S("one", 3), S("in", 2), T(2), N(1), T(1), S("deep", 4), N(4), S("k", 1), N(2), N(2), T(0),
        };
        const uint32_t count = sizeof list / sizeof list[0];
        fl::g.stack                = { fl::Number(5) };
        CHECK(api->IsSecure(L) == 1);
        CHECK(api->PushValue(L, list, count) == WXL_OK && fl::g.stack.size() == 2 && Now() == clean);
        // The order held is the order set: 1, 'in', 2.
        CHECK(fl::Print(fl::g.stack[1]) == "{1.0='one','in'={1.0={'deep'=4.0,},'k'=2.0,},2.0={},}");
        CHECK(g_refused == 0 && g_pcalls == 1 && g_errorJump == nullptr);
        // Read back through the client's calls.
        const WXL_LuaValue* out = nullptr;
        uint32_t            n   = 0;
        CHECK(api->ReadValue(L, -1, 0, 0, &out, &n) == WXL_OK && n == 13 && out[0].pairs == 3 && out[1].number == 1 &&
              out[2].size == 3 && std::memcmp(out[2].bytes, "one", 3) == 0 && out[3].number == 2 && out[4].type == 5 &&
              out[4].pairs == 0 && out[5].type == 4 && out[6].pairs == 2);
        CHECK(fl::g.stack.size() == 2 && fl::g.conversions == 0 && fl::g.badKeys == 0 && g_pcalls == 1); // a read is not protected
        fl::g.stack.resize(1);

        const Taint addon{ "AnAddon", 2, 1 };
        Set(addon);
        CHECK(api->IsSecure(L) == 0);
        CHECK(api->PushValue(L, list, count) == WXL_OK && fl::g.stack.size() == 2 && Now() == addon);
        CHECK(fl::Print(fl::g.stack[1]) ==
              "{1.0@AnAddon='one'@AnAddon,'in'@AnAddon={1.0@AnAddon={'deep'@AnAddon=4.0@AnAddon,}@AnAddon,'k'@AnAddon=2.0@AnAddon,}"
              "@AnAddon,2.0@AnAddon={}@AnAddon,}@AnAddon");
        fl::g.stack.resize(1);

        // An error at each allocation of the push in turn: nothing pushed, the mark luaD_pcall cleared put back.
        fl::g.allocations = 0;
        CHECK(api->PushValue(L, list, count) == WXL_OK);
        const long allocations = fl::g.allocations;
        fl::g.stack.resize(1);
        CHECK(allocations >= 8);
        for (long at = 1; at <= allocations; ++at)
        {
            fl::g.allocations = 0;
            fl::g.failAt      = at;
            CHECK(api->PushValue(L, list, count) == WXL_E_INVALID_ARGUMENT);
            fl::g.failAt = 0;
            CHECK(fl::g.stack.size() == 1 && fl::g.base == 0 && Now() == addon && g_errorJump == nullptr);
        }
        // No room for the function of the protected call: refused before anything.
        fl::g.room        = 0;
        const int pcalls  = g_pcalls;
        CHECK(api->PushValue(L, list, count) == WXL_E_INVALID_ARGUMENT && g_pcalls == pcalls && fl::g.stack.size() == 1);
        fl::g.room = 1;
        // A list refused by its check never reaches the protected call.
        const WXL_LuaValue bad[] = { T(1), N(1) };
        CHECK(api->PushValue(L, bad, 2) == WXL_E_INVALID_ARGUMENT && g_pcalls == pcalls);

        // A thousand pushes as an extension's code, under a protected call of the client's already open, one in
        // three with an error in the middle: everything around is as found each time.
        const owners::Id ext = owners::Add("lua-values-check");
        ErrorJump        outer;
        outer.previous = nullptr;
        g_errorJump    = &outer;
        int wrong      = 0;
        owners::Run(ext, "push", [&] {
            for (int i = 0; i < 1000; ++i)
            {
                const Taint      found   = i % 2 ? addon : clean;
                const bool       fails   = i % 3 == 0;
                const owners::Id current = owners::Current();
                Set(found);
                fl::g.allocations = 0;
                fl::g.failAt      = fails ? 1 + i % allocations : 0;
                const int answer  = api->PushValue(L, list, count);
                fl::g.failAt      = 0;
                const size_t size = fails ? 1 : 2;
                if (answer != (fails ? WXL_E_INVALID_ARGUMENT : WXL_OK) || fl::g.stack.size() != size || fl::g.base != 0 ||
                    !(Now() == found) || owners::Current() != current || g_errorJump != &outer)
                    ++wrong;
                if (!fails && fl::g.stack.back().taint != found.tainted) ++wrong;
                fl::g.stack.resize(1);
            }
        });
        g_errorJump = nullptr;
        CHECK(wrong == 0 && g_refused == 0 && owners::Running(ext) && owners::Current() == owners::kCore);
        CHECK(fl::g.conversions == 0 && fl::g.badKeys == 0);
        Set(clean);
        fl::g.stack.clear();
    }
}
