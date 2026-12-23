// SPDX-License-Identifier: GPL-3.0-or-later
// The interface service through its seams: the names it appends to a glue and a game table with another party
// appending before and after it, an event found by name after a reload, the order and the taint of what runs around
// a load, and an event raised with arguments pushed by an extension that returns, miscounts, raises a script error
// or faults.
//
// The client's Lua is not here. Its functions are stand-ins put at their addresses over a small stack of values.
// lua_pcall (0x0084EC50) and luaL_error (0x0084F280) are made as the client's are: luaD_rawrunprotected
// (0x00855AF0) records where to come back with _setjmp3(buffer, 0), and luaD_throw (0x008562E0) comes back by
// longjmp, which on x86 unwinds the thread's handler chain down to the registration recorded (the client's
// _longjmp, 0x0088C734, calls RtlUnwind the same way). So a script error raised under the owners' guard crosses
// the guard's frame as it does in the client. What this cannot show is in the client's own Lua: the value stack, the
// call records and the collector after such a jump.

#include "tests/seams/Harness.hpp"

#include "engine/script/InterfaceSeams.hpp"
#include "runtime/Owners.hpp"
#include "runtime/script/Interface.hpp"
#include "wxl/Common.hpp"
#include "wxl/game/Script.hpp"
#include "wxl/offsets/free/F.hpp"
#include "wxl/offsets/free/FrameScript.hpp"
#include "wxl/offsets/free/L.hpp"
#include "wxl/offsets/free/O.hpp"
#include "wxl/offsets/free/S.hpp"
#include "wxl/offsets/free/lua.hpp"

#include <windows.h>

#include <cctype>
#include <csetjmp>
#include <cstdarg>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace harness
{
    namespace
    {
        namespace off    = wxl::offsets;
        namespace gs     = wxl::game::script;
        namespace iface  = wxl::runtime::iface;
        namespace owners = wxl::runtime::owners;

        // --- the taint globals --------------------------------------------------------------------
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

        // --- the script state: values, the base of the function running, the protected calls open --
        struct Value
        {
            std::string text;     ///< a string, or a number printed
            void*       function; ///< a script function, else null
            const char* taint;    ///< lua_tainted when it was pushed
        };
        std::vector<Value> g_stack;
        size_t             g_base      = 0;
        int                g_state     = 0;
        bool               g_noContext = false;

        struct ErrorJump
        {
            jmp_buf    buffer;
            ErrorJump* previous;
        };
        ErrorJump*  g_errorJump = nullptr;
        std::string g_errorMessage;
        int         g_panics  = 0; ///< script errors with no protected call open: the client ends there
        int         g_refused = 0; ///< script functions the client's check would have refused, fatally
        off::OsValidateFunctionPointerFn g_validate = nullptr;

        void* __cdecl FakeGetContext() { return g_noContext ? nullptr : &g_state; }
        int __cdecl   FakeGetTop(void*) { return static_cast<int>(g_stack.size() - g_base); }
        void __cdecl  FakeSetTop(void*, int index)
        {
            g_stack.resize(index >= 0 ? g_base + static_cast<size_t>(index) : g_stack.size() - static_cast<size_t>(-index - 1));
        }
        int __cdecl  FakeCheckStack(void*, int) { return 1; }
        void __cdecl FakePushString(void*, const char* value) { g_stack.push_back(Value{ value, nullptr, Tainted() }); }
        void __cdecl FakePushNumber(void*, double value)
        {
            g_stack.push_back(Value{ std::to_string(static_cast<int>(value)), nullptr, Tainted() });
        }
        void __cdecl FakePushCClosure(void*, void* function, int)
        {
            g_stack.push_back(Value{ "function", function, Tainted() });
        }
        const char* __cdecl FakeToLString(void*, int index, size_t*)
        {
            const size_t at = index < 0 ? g_stack.size() - static_cast<size_t>(-index) : g_base + static_cast<size_t>(index) - 1;
            return at < g_stack.size() ? g_stack[at].text.c_str() : nullptr;
        }
        int __cdecl FakeGc(void*, int, int) { return 0; }
        void __cdecl FakeValidateOriginal(const void*) { ++g_refused; }

        /// luaL_error: the message, then luaD_throw's jump to the protected call open.
        void __cdecl FakeError(void*, const char* format, ...)
        {
            va_list args;
            va_start(args, format);
            g_errorMessage = std::strcmp(format, "%s") == 0 ? va_arg(args, const char*) : format;
            va_end(args);
            if (!g_errorJump)
            {
                ++g_panics;
                std::printf("FAIL a script error with no protected call open: the client ends here\n");
                std::fflush(stdout);
                ExitProcess(1);
            }
            longjmp(g_errorJump->buffer, 1);
        }

        /// lua_pcall with no arguments: the function below the top is checked and called on a base of its own; its
        /// last results take its place. On an error the stack is cut back to the function, the message is pushed
        /// and the mark of a tainted closure is cleared, as luaD_pcall does. No object with a destructor here.
        int __cdecl FakePCall(void* state, int argCount, int, int)
        {
            const size_t function = g_stack.size() - static_cast<size_t>(argCount) - 1;
            const size_t base     = g_base;
            ErrorJump    jump;
            jump.previous = g_errorJump;
            g_errorJump   = &jump;
            if (_setjmp3(jump.buffer, 0) == 0)
            {
                const auto fn = reinterpret_cast<gs::Function>(g_stack[function].function);
                g_validate(reinterpret_cast<const void*>(fn));
                g_base            = function + 1;
                const int results = fn(state);
                const size_t first = g_stack.size() - static_cast<size_t>(results);
                for (int i = 0; i < results; ++i) g_stack[function + static_cast<size_t>(i)] = g_stack[first + static_cast<size_t>(i)];
                g_stack.resize(function + static_cast<size_t>(results));
                g_base      = base;
                g_errorJump = jump.previous;
                return 0;
            }
            g_base      = base;
            g_errorJump = jump.previous;
            g_stack.resize(function);
            g_stack.push_back(Value{ g_errorMessage, nullptr, Tainted() });
            Closure() = 0;
            return 2; // LUA_ERRRUN
        }

        // --- the client's events: FrameScript_CreateEvents' table, an event per name -----------------
        struct FakeEvent
        {
            uint8_t bytes[0x50] = {};
        };
        std::map<std::string, std::unique_ptr<FakeEvent>> g_eventsByName;
        std::vector<void*>                                g_eventData;
        const char**                                      g_createdFrom  = nullptr;
        uint32_t                                          g_createdCount = 0;
        std::vector<const char*>                          g_laterParty; ///< names a party next to the client appends
        std::vector<const char*>                          g_laterTable;

        std::string Lower(const char* name)
        {
            std::string lower(name);
            for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return lower;
        }

        void SetEventTable()
        {
            *reinterpret_cast<uint32_t*>(off::s_scriptEvents + 0x4) = static_cast<uint32_t>(g_eventData.size());
            *reinterpret_cast<void***>(off::s_scriptEvents + 0x8)   = g_eventData.empty() ? nullptr : g_eventData.data();
        }

        /// FrameScript_Destroy and FrameScript_Flush leave no event.
        void DestroyEvents()
        {
            g_eventData.clear();
            g_eventsByName.clear();
            SetEventTable();
        }

        void __cdecl FakeCreateEvents(const char** names, uint32_t count)
        {
            g_createdFrom  = names;
            g_createdCount = count;
            if (!g_laterParty.empty())
            {
                g_laterTable.assign(names, names + count);
                g_laterTable.insert(g_laterTable.end(), g_laterParty.begin(), g_laterParty.end());
                names = g_laterTable.data();
                count = static_cast<uint32_t>(g_laterTable.size());
            }
            g_eventData.assign(count, nullptr);
            for (uint32_t i = 0; i < count; ++i)
            {
                if (!names[i]) continue;
                std::unique_ptr<FakeEvent>& event = g_eventsByName[Lower(names[i])];
                if (!event)
                {
                    event = std::make_unique<FakeEvent>();
                    std::memcpy(event->bytes + 0x14, &names[i], sizeof names[i]); // the pointer, not a copy
                }
                g_eventData[i] = event.get();
            }
            SetEventTable();
        }

        struct Signalled
        {
            uint32_t                 index;
            std::vector<std::string> arguments; ///< the name first
            bool                     untainted; ///< every argument pushed with no taint
            Taint                    taint;
            owners::Id               current;
        };
        std::vector<Signalled> g_signalled;

        /// FrameScript_SignalEvent: the arguments are the last argCount values, left where they are.
        void __cdecl FakeSignalEvent(uint32_t index, void*, int32_t argCount)
        {
            Signalled s{ index, {}, true, Now(), owners::Current() };
            for (size_t i = g_stack.size() - static_cast<size_t>(argCount); i < g_stack.size(); ++i)
            {
                s.arguments.push_back(g_stack[i].text);
                s.untainted = s.untainted && g_stack[i].taint == nullptr;
            }
            g_signalled.push_back(std::move(s));
        }

        // --- the load ------------------------------------------------------------------------------
        std::string g_order;
        std::vector<Taint> g_handlerTaints, g_scriptTaints, g_loadTaints;

        void __cdecl FakeRegisterFunction(const char*, void*)
        {
            if (g_order.empty() || g_order.back() != 'W') g_order += "W";
        }
        void __cdecl FakeExecute(const char*, const char* name, void* taint)
        {
            const char* saved = Tainted();
            if (++Expected() && !Closure()) Tainted() = static_cast<const char*>(taint);
            g_order += "[";
            g_order += name;
            g_order += "]";
            g_scriptTaints.push_back(Now());
            if (Expected() && !Closure()) Tainted() = saved;
            if (--Expected() <= 0) Expected() = 0;
        }
        int __cdecl FakeCreateFrames(const char*, const char*, void*, void*)
        {
            g_order += "LOAD";
            g_loadTaints.push_back(Now());
            return 1;
        }

        struct LoadSeen
        {
            uint32_t    where, when;
            std::string toc, addon;
            bool        hasAddon;
        };
        std::vector<LoadSeen> g_loadsSeen;
        WXL_InterfaceEvent    g_raiseInHandler = 0;

        void __cdecl LoadHandler(void* user, const WXL_InterfaceLoad* load)
        {
            g_order += static_cast<const char*>(user);
            g_handlerTaints.push_back(Now());
            g_loadsSeen.push_back(LoadSeen{ load->where, load->when, load->toc, load->addon ? load->addon : "", load->addon != nullptr });
            if (g_raiseInHandler && load->when == WXL_INTERFACE_AFTER_LOAD && static_cast<const char*>(user)[1] == '1')
                CHECK(iface::Api()->Signal(g_raiseInHandler, nullptr, nullptr) == WXL_OK);
        }
        void __cdecl LoadHandlerFaults(void* user, const WXL_InterfaceLoad*)
        {
            g_order += static_cast<const char*>(user);
            *static_cast<volatile int*>(nullptr) = 1;
        }

        // --- what an extension's push does ----------------------------------------------------------
        struct Push
        {
            int                values   = 0;       ///< numbers pushed, 1 to `values`
            int                answer   = 0;       ///< the count answered
            bool               error    = false;   ///< a script error after the pushes
            bool               fault    = false;   ///< a fault after the pushes
            bool               dirty    = false;   ///< leaves a taint and the mark behind, as reading an addon's value does
            WXL_InterfaceEvent inner    = 0;       ///< an event raised from inside, before the pushes
            Push*              innerPush = nullptr;
            int                innerAnswer = -1;
            int                calls    = 0;
            Taint              saw{};
            owners::Id         current  = 0;
        };

        int __cdecl PushArguments(void* user, void* state)
        {
            auto* push = static_cast<Push*>(user);
            ++push->calls;
            push->saw     = Now();
            push->current = owners::Current();
            if (push->inner)
                push->innerAnswer = iface::Api()->Signal(push->inner, push->innerPush ? &PushArguments : nullptr, push->innerPush);
            for (int i = 1; i <= push->values; ++i) gs::PushNumber(state, i);
            if (push->dirty)
            {
                Tainted() = "ReadByThePush";
                Closure() = 1;
            }
            if (push->error) gs::Error(state, "%s", "raised by the push");
            if (push->fault) *static_cast<volatile int*>(nullptr) = 1;
            return push->answer;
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

        std::vector<std::string> g_stockStorage;
        /// A table of `count` names as the client's own: "<prefix>_0", ...
        std::vector<const char*> Stock(const char* prefix, uint32_t count)
        {
            const size_t first = g_stockStorage.size();
            g_stockStorage.reserve(4096);
            for (uint32_t i = 0; i < count; ++i) g_stockStorage.push_back(std::string(prefix) + "_" + std::to_string(i));
            std::vector<const char*> names;
            for (uint32_t i = 0; i < count; ++i) names.push_back(g_stockStorage[first + i].c_str());
            return names;
        }

        int32_t IndexInClient(const char* name)
        {
            for (size_t i = 0; i < g_eventData.size(); ++i)
            {
                if (!g_eventData[i]) continue;
                const char* key;
                std::memcpy(&key, static_cast<FakeEvent*>(g_eventData[i])->bytes + 0x14, sizeof key);
                if (_stricmp(key, name) == 0) return static_cast<int32_t>(i);
            }
            return -1;
        }

        WXL_InterfaceEvent Declare(const char* name, uint32_t where)
        {
            WXL_InterfaceEvent event = 0;
            CHECK(iface::Api()->AddEvent(name, where, &event) == WXL_OK && event != 0);
            return event;
        }

        constexpr uint32_t kGlueCount = 0x29;
        constexpr uint32_t kGameCount = 0x2D2;
    }

    void CheckInterface()
    {
        const bool made =
            InClientImage(off::s_scriptEvents, 12) && InClientImage(off::lua_tainted, 12) &&
            Put(off::FrameScript_GetContext, &FakeGetContext) && Put(off::FrameScript_RegisterFunction, &FakeRegisterFunction) &&
            Put(off::FrameScript_Execute, &FakeExecute) && Put(off::FrameScript_SignalEvent, &FakeSignalEvent) &&
            Put(off::lua_gc, &FakeGc) && Put(off::lua_gettop, &FakeGetTop) && Put(off::lua_settop, &FakeSetTop) &&
            Put(off::lua_checkstack, &FakeCheckStack) && Put(off::lua_pushstring, &FakePushString) &&
            Put(off::lua_pushnumber, &FakePushNumber) && Put(off::lua_pushcclosure, &FakePushCClosure) &&
            Put(off::lua_tolstring, &FakeToLString) && Put(off::lua_pcall, &FakePCall) && Put(off::luaL_error, &FakeError);
        if (!made)
        {
            std::printf("FAIL the client's script functions and event table are outside this test's image: the interface "
                        "service not checked\n");
            ++g_failures;
            return;
        }
        CHECK(wxl::script::InstallInterfaceSeams());
        const auto create = Detour("FrameScript_CreateEvents", static_cast<off::FrameScript_CreateEventsFn>(&FakeCreateEvents));
        const auto load   = Detour("FrameXML_CreateFrames", static_cast<off::FrameXML_CreateFramesFn>(&FakeCreateFrames));
        g_validate        = Detour("OsValidateFunctionPointer", static_cast<off::OsValidateFunctionPointerFn>(&FakeValidateOriginal));
        const WXL_InterfaceApi* const api = iface::Api();

        std::vector<const char*> glue = Stock("GLUE", kGlueCount);
        std::vector<const char*> game = Stock("GAME", kGameCount);
        const Taint clean = { nullptr, 0, 0 };
        Set(clean);

        // --- nothing declared: the client gets the very table it gave, and a load runs nothing more ---
        create(glue.data(), kGlueCount);
        CHECK(g_createdFrom == glue.data() && g_createdCount == kGlueCount);
        create(game.data(), kGameCount);
        CHECK(g_createdFrom == game.data() && g_createdCount == kGameCount);
        g_order.clear();
        CHECK(load("Interface\\FrameXML\\FrameXML.toc", nullptr, nullptr, nullptr) == 1);
        CHECK(g_order == "WLOAD[check chunk]"); // the two functions and the chunk the taint check left registered
        DestroyEvents();

        // --- names declared ---------------------------------------------------------------------
        const owners::Id ext   = owners::Add("interface-check");
        const owners::Id other = owners::Add("interface-check-other");
        WXL_InterfaceEvent inGame = 0, inBoth = 0, stock = 0;
        owners::Run(ext, "declare", [&] {
            inGame = Declare("CHECK_IN_GAME", WXL_INTERFACE_GAME);
            inBoth = Declare("CHECK_IN_BOTH", WXL_INTERFACE_GLUE | WXL_INTERFACE_GAME);
            stock  = Declare("game_7", WXL_INTERFACE_GAME); // a name the client has, in another case
        });
        CHECK(!api->EventReady(inGame) && api->Signal(inGame, nullptr, nullptr) == WXL_E_NOT_FOUND);

        // The glue table: the 0x29 names where they were, the one declared for it after them.
        create(glue.data(), kGlueCount);
        CHECK(g_createdFrom != glue.data() && g_createdCount == kGlueCount + 1);
        for (uint32_t i = 0; i < kGlueCount; ++i) CHECK(g_createdFrom[i] == glue[i]);
        CHECK(IndexInClient("CHECK_IN_BOTH") == int32_t(kGlueCount) && IndexInClient("CHECK_IN_GAME") == -1);
        CHECK(api->EventReady(inBoth) && !api->EventReady(inGame) && !api->EventReady(stock));

        // The game table: the same after its 0x2D2 names; the name the client has is not added.
        DestroyEvents();
        CHECK(!api->EventReady(inBoth));
        create(game.data(), kGameCount);
        CHECK(g_createdCount == kGameCount + 2);
        for (uint32_t i = 0; i < kGameCount; ++i) CHECK(g_createdFrom[i] == game[i]);
        CHECK(IndexInClient("CHECK_IN_GAME") == int32_t(kGameCount) && IndexInClient("CHECK_IN_BOTH") == int32_t(kGameCount) + 1);
        CHECK(api->EventReady(inGame) && api->EventReady(inBoth) && api->EventReady(stock));
        g_signalled.clear();
        CHECK(api->Signal(inGame, nullptr, nullptr) == WXL_OK && api->Signal(stock, nullptr, nullptr) == WXL_OK);
        CHECK(g_signalled.size() == 2 && g_signalled[0].index == kGameCount && g_signalled[1].index == 7);
        CHECK(g_signalled[0].arguments == std::vector<std::string>{ "CHECK_IN_GAME" } && g_stack.empty());

        // A reload with another party that appends before this detour (it is given 0x2D2 names and hands over a
        // longer copy) and one that appends after it (next to the client): their names stay where each put them,
        // and ours are found where they now are.
        DestroyEvents();
        std::vector<const char*> before = game;
        before.push_back("PARTY_BEFORE_A");
        before.push_back("PARTY_BEFORE_B");
        g_laterParty = { "PARTY_AFTER" };
        create(before.data(), static_cast<uint32_t>(before.size()));
        CHECK(g_createdCount == kGameCount + 4);
        for (uint32_t i = 0; i < kGameCount + 2; ++i) CHECK(g_createdFrom[i] == before[i]);
        CHECK(IndexInClient("PARTY_BEFORE_A") == int32_t(kGameCount) && IndexInClient("PARTY_BEFORE_B") == int32_t(kGameCount) + 1);
        CHECK(IndexInClient("PARTY_AFTER") == int32_t(g_createdCount)); // the count it was given: the index it keeps
        g_signalled.clear();
        CHECK(api->Signal(inGame, nullptr, nullptr) == WXL_OK && api->Signal(inBoth, nullptr, nullptr) == WXL_OK);
        CHECK(g_signalled.size() == 2 && g_signalled[0].index == kGameCount + 2 && g_signalled[1].index == kGameCount + 3);

        // A reload without them, and one in which the party next to the client appends a name declared here too:
        // one event under two indexes, raised once, at either.
        DestroyEvents();
        g_laterParty.clear();
        create(game.data(), kGameCount);
        g_signalled.clear();
        CHECK(api->Signal(inBoth, nullptr, nullptr) == WXL_OK && g_signalled.size() == 1 && g_signalled[0].index == kGameCount + 1);
        DestroyEvents();
        g_laterParty = { "check_in_game" };
        create(game.data(), kGameCount);
        CHECK(g_eventData[kGameCount] == g_eventData[kGameCount + 2]);
        g_signalled.clear();
        CHECK(api->Signal(inGame, nullptr, nullptr) == WXL_OK && g_signalled.size() == 1 &&
              g_eventData[g_signalled[0].index] == g_eventData[kGameCount]);
        g_laterParty.clear();

        // A glue table other parties grew close to the game table's size is never made to reach it: every
        // party tells the two apart by count < 0x2D2.
        DestroyEvents();
        WXL_InterfaceEvent glueOnly = 0;
        owners::Run(other, "declare", [&] { glueOnly = Declare("CHECK_IN_GLUE", WXL_INTERFACE_GLUE); });
        std::vector<const char*> grown = Stock("GROWN", kGameCount - 2);
        create(grown.data(), kGameCount - 2);
        CHECK(g_createdCount == kGameCount - 1 && IndexInClient("CHECK_IN_BOTH") == int32_t(kGameCount) - 2);
        CHECK(!api->EventReady(glueOnly));
        DestroyEvents();
        create(glue.data(), kGlueCount);
        CHECK(g_createdCount == kGlueCount + 2 && api->EventReady(glueOnly) && api->EventReady(inBoth));

        // --- raising, in the game interface ---------------------------------------------------------
        DestroyEvents();
        create(game.data(), kGameCount);
        const char* const addon   = "AnAddOn";
        const Taint       loading = { addon, 1, 0 };
        const Taint       marked  = { addon, 2, 1 };
        void* const       chain   = wxl::seh::x86::ChainHead();

        // Arguments pushed and counted right, whatever the code running: pushed and dispatched with no taint, in
        // one more native scope, as the extension's code, and the caller finds stack, taint and owner as they were.
        g_stack.push_back(Value{ "below", nullptr, nullptr });
        for (const Taint& found : { clean, loading, marked })
        {
            Push push;
            push.values = 3;
            push.answer = 3;
            g_signalled.clear();
            Set(found);
            CHECK(api->Signal(inGame, &PushArguments, &push) == WXL_OK);
            CHECK(push.calls == 1 && push.saw == (Taint{ nullptr, found.expected + 1, 0 }) && push.current == ext);
            CHECK(g_signalled.size() == 1 && g_signalled[0].index == kGameCount && g_signalled[0].untainted &&
                  g_signalled[0].arguments == (std::vector<std::string>{ "CHECK_IN_GAME", "1", "2", "3" }));
            CHECK(g_signalled[0].taint == (Taint{ nullptr, found.expected + 1, 0 }) && g_signalled[0].current == owners::kCore);
            CHECK(Now() == found && g_stack.size() == 1 && owners::Current() == owners::kCore);
        }
        // A push that left a taint and the mark behind: the dispatch starts clean all the same.
        {
            Push push;
            push.values = 1;
            push.answer = 1;
            push.dirty  = true;
            g_signalled.clear();
            Set(loading);
            CHECK(api->Signal(inGame, &PushArguments, &push) == WXL_OK);
            CHECK(g_signalled.size() == 1 && g_signalled[0].taint == (Taint{ nullptr, 2, 0 }) && Now() == loading);
        }
        Set(clean);
        // From the extension's own stack: its owner around the call, and after it.
        {
            Push push;
            push.values = 1;
            push.answer = 1;
            int        answer = -1;
            owners::Id after  = 99;
            owners::Run(ext, "signal", [&] {
                answer = api->Signal(inGame, &PushArguments, &push);
                after  = owners::Current();
            });
            CHECK(answer == WXL_OK && after == ext && push.current == ext && owners::Current() == owners::kCore);
        }
        // An extension that did not declare the event does not raise it.
        {
            Push push;
            int  answer = -1;
            owners::Run(other, "signal", [&] { answer = api->Signal(inGame, &PushArguments, &push); });
            CHECK(answer == WXL_E_INVALID_ARGUMENT && push.calls == 0);
        }

        // A count that is not what was pushed: fewer answered, the last ones pass, as for any script function;
        // more than pushed or a negative one, all that was pushed passes. The stack is as before each time.
        const struct { int values, answer; std::vector<std::string> expected; } miscounts[] = {
            { 3, 1, { "CHECK_IN_GAME", "3" } },
            { 3, 0, { "CHECK_IN_GAME" } },
            { 2, 5, { "CHECK_IN_GAME", "1", "2" } },
            { 1, -1, { "CHECK_IN_GAME", "1" } },
            { 0, 4, { "CHECK_IN_GAME" } },
        };
        for (const auto& m : miscounts)
        {
            Push push;
            push.values = m.values;
            push.answer = m.answer;
            g_signalled.clear();
            CHECK(api->Signal(inGame, &PushArguments, &push) == WXL_OK);
            CHECK(g_signalled.size() == 1 && g_signalled[0].arguments == m.expected);
            CHECK(g_stack.size() == 1 && Now() == clean);
        }

        // A script error raised in the push, 1000 times, under each taint, from the core's stack and from the
        // extension's: not raised, the extension still runs, and the stack, the taint, the current owner, the
        // protected calls open and the thread's handler chain are as before.
        g_signalled.clear();
        int wrong = 0;
        for (int i = 0; i < 1000; ++i)
        {
            const Taint& found = i % 3 == 0 ? clean : i % 3 == 1 ? loading : marked;
            Push push;
            push.values = 2;
            push.answer = 2;
            push.error  = true;
            Set(found);
            int        answer = -1;
            owners::Id after  = owners::kCore;
            if (i % 2)
                owners::Run(ext, "signal", [&] {
                    answer = api->Signal(inGame, &PushArguments, &push);
                    after  = owners::Current() == ext ? owners::kCore : 99;
                });
            else
                answer = api->Signal(inGame, &PushArguments, &push);
            const bool right = answer == WXL_E_INVALID_ARGUMENT && push.calls == 1 && after == owners::kCore &&
                               owners::Current() == owners::kCore && Now() == found && g_stack.size() == 1 &&
                               g_errorJump == nullptr && wxl::seh::x86::ChainHead() == chain && owners::Running(ext);
            if (!right) ++wrong;
        }
        CHECK(wrong == 0);
        CHECK(g_signalled.empty() && g_panics == 0 && g_refused == 0);
        Set(clean);

        // An event raised from inside a push whose own push raises a script error: the inner one is not raised,
        // the outer one goes on and is.
        {
            Push inner;
            inner.values = 1;
            inner.error  = true;
            Push outer;
            outer.values    = 2;
            outer.answer    = 2;
            outer.inner     = inBoth;
            outer.innerPush = &inner;
            g_signalled.clear();
            CHECK(api->Signal(inGame, &PushArguments, &outer) == WXL_OK);
            CHECK(inner.calls == 1 && outer.innerAnswer == WXL_E_INVALID_ARGUMENT);
            CHECK(g_signalled.size() == 1 && g_signalled[0].arguments == (std::vector<std::string>{ "CHECK_IN_GAME", "1", "2" }));
            CHECK(g_stack.size() == 1 && g_errorJump == nullptr && owners::Current() == owners::kCore);
        }
        // And the reverse: the inner one raised, then the outer push raises its error.
        {
            Push inner;
            inner.values = 1;
            inner.answer = 1;
            Push outer;
            outer.values    = 2;
            outer.error     = true;
            outer.inner     = inBoth;
            outer.innerPush = &inner;
            g_signalled.clear();
            CHECK(api->Signal(inGame, &PushArguments, &outer) == WXL_E_INVALID_ARGUMENT && outer.innerAnswer == WXL_OK);
            CHECK(g_signalled.size() == 1 && g_signalled[0].arguments == (std::vector<std::string>{ "CHECK_IN_BOTH", "1" }));
            CHECK(g_stack.size() == 1 && g_errorJump == nullptr && wxl::seh::x86::ChainHead() == chain);
        }

        // No script context: nothing raised.
        g_noContext = true;
        {
            Push push;
            CHECK(api->Signal(inGame, &PushArguments, &push) == WXL_E_NOT_FOUND && push.calls == 0);
        }
        g_noContext = false;

        // --- around a load --------------------------------------------------------------------------
        const auto text = [](const char* s) { return const_cast<char*>(s); };
        owners::Run(ext, "register", [&] {
            CHECK(api->OnLoad(WXL_INTERFACE_GLUE | WXL_INTERFACE_GAME | WXL_INTERFACE_ADDON, &LoadHandler, text("h1 ")) == WXL_OK);
            CHECK(api->AddScript("before script", "local a", WXL_INTERFACE_GAME | WXL_INTERFACE_ADDON, WXL_INTERFACE_BEFORE_LOAD) == WXL_OK);
            CHECK(api->AddScript("after script", "local b", WXL_INTERFACE_GAME | WXL_INTERFACE_ADDON, WXL_INTERFACE_AFTER_LOAD) == WXL_OK);
        });
        owners::Run(other, "register", [&] {
            CHECK(api->OnLoad(WXL_INTERFACE_GAME, &LoadHandler, text("h2 ")) == WXL_OK);
            CHECK(api->AddScript("glue script", "local c", WXL_INTERFACE_GLUE, WXL_INTERFACE_AFTER_LOAD) == WXL_OK);
        });
        const auto reset = [] {
            g_order.clear();
            g_handlerTaints.clear();
            g_scriptTaints.clear();
            g_loadTaints.clear();
            g_loadsSeen.clear();
        };

        // The game interface: the core's functions, the handlers, the scripts, the load, the core's chunk, the
        // handlers, the scripts; an event raised by a handler after the load is.
        reset();
        g_raiseInHandler = inGame;
        g_signalled.clear();
        CHECK(load("Interface\\FrameXML\\FrameXML.toc", nullptr, nullptr, nullptr) == 1);
        CHECK(g_order == "Wh1 h2 [before script]LOAD[check chunk]h1 h2 [after script]");
        CHECK(g_loadsSeen.size() == 4 && g_loadsSeen[0].where == WXL_INTERFACE_GAME && g_loadsSeen[0].when == WXL_INTERFACE_BEFORE_LOAD &&
              g_loadsSeen[0].toc == "Interface\\FrameXML\\FrameXML.toc" && !g_loadsSeen[0].hasAddon &&
              g_loadsSeen[2].when == WXL_INTERFACE_AFTER_LOAD);
        CHECK(g_signalled.size() == 1 && g_signalled[0].index == kGameCount && Now() == clean && g_stack.size() == 1);
        g_raiseInHandler = 0;

        // The glue screens' load.
        reset();
        CHECK(load("Interface\\GlueXML\\GlueXML.toc", nullptr, nullptr, nullptr) == 1);
        CHECK(g_order == "Wh1 LOAD[check chunk]h1 [glue script]" && g_loadsSeen[0].where == WXL_INTERFACE_GLUE);

        // An addon's load, under its taint and under the mark: the handlers and the scripts run with none, each
        // script in a native scope of its own, the files load under the taint their caller set, which it finds again.
        for (const Taint& found : { loading, marked })
        {
            reset();
            Set(found);
            CHECK(load("Interface\\AddOns\\AnAddOn\\AnAddOn.toc", addon, nullptr, nullptr) == 1);
            CHECK(g_order == "Wh1 [before script]LOAD[check chunk]h1 [after script]");
            CHECK(g_loadsSeen.size() == 2 && g_loadsSeen[0].where == WXL_INTERFACE_ADDON && g_loadsSeen[0].hasAddon &&
                  g_loadsSeen[0].addon == addon && g_loadsSeen[1].when == WXL_INTERFACE_AFTER_LOAD);
            CHECK(g_handlerTaints.size() == 2 && g_handlerTaints[0] == (Taint{ nullptr, found.expected, 0 }) &&
                  g_handlerTaints[1] == g_handlerTaints[0]);
            CHECK(g_scriptTaints.size() == 3);
            for (const Taint& ran : g_scriptTaints) CHECK(ran == (Taint{ nullptr, found.expected + 1, 0 }));
            CHECK(g_loadTaints.size() == 1 && g_loadTaints[0] == found && Now() == found);
        }
        Set(clean);

        // --- a fault in a push: that extension only is disabled, nothing raised, everything as before; its
        // scripts and handlers are taken back, its events stay and are no longer raised ------------------
        {
            Push push;
            push.values = 2;
            push.answer = 2;
            push.fault  = true;
            g_signalled.clear();
            Set(loading);
            CHECK(api->Signal(inGame, &PushArguments, &push) == WXL_E_INVALID_ARGUMENT);
            CHECK(push.calls == 1 && g_signalled.empty() && !owners::Running(ext) && owners::Running(other));
            CHECK(Now() == loading && g_stack.size() == 1 && owners::Current() == owners::kCore && g_errorJump == nullptr &&
                  wxl::seh::x86::ChainHead() == chain);
            Set(clean);
            CHECK(api->Signal(inGame, &PushArguments, &push) == WXL_E_DENIED && push.calls == 1); // disabled by now
            CHECK(api->EventReady(inGame));
        }
        reset();
        CHECK(load("Interface\\FrameXML\\FrameXML.toc", nullptr, nullptr, nullptr) == 1);
        CHECK(g_order == "Wh2 LOAD[check chunk]h2 ");
        DestroyEvents();
        create(game.data(), kGameCount);
        CHECK(g_createdCount == kGameCount + 2 && api->EventReady(inGame));

        // A script error after that fault, from the other extension, still comes back: the guard and the
        // protected call are whole. Then a handler of its own faults in a load, and the load goes on.
        WXL_InterfaceEvent others = 0;
        owners::Run(other, "declare", [&] { others = Declare("CHECK_IN_BOTH", WXL_INTERFACE_GAME); });
        CHECK(others == inBoth);
        for (int i = 0; i < 100; ++i)
        {
            Push push;
            push.values = 1;
            push.error  = true;
            CHECK(api->Signal(inBoth, &PushArguments, &push) == WXL_E_INVALID_ARGUMENT && push.current == other);
        }
        {
            Push push;
            push.values = 1;
            push.answer = 1;
            g_signalled.clear();
            CHECK(api->Signal(inBoth, &PushArguments, &push) == WXL_OK && g_signalled.size() == 1);
        }
        owners::Run(other, "register", [&] { CHECK(api->OnLoad(WXL_INTERFACE_GAME, &LoadHandlerFaults, text("f ")) == WXL_OK); });
        reset();
        Set(loading);
        CHECK(load("Interface\\FrameXML\\FrameXML.toc", nullptr, nullptr, nullptr) == 1);
        CHECK(g_order == "Wh2 f LOAD[check chunk]" && !owners::Running(other) && Now() == loading);
        Set(clean);
        CHECK(api->Signal(inBoth, nullptr, nullptr) == WXL_E_DENIED); // both of its extensions are disabled
        CHECK(g_stack.size() == 1 && g_errorJump == nullptr && wxl::seh::x86::ChainHead() == chain && g_panics == 0 && g_refused == 0);
        g_stack.clear();
        DestroyEvents();
    }
}
