// SPDX-License-Identifier: GPL-3.0-or-later
// The script registry's writes and chunks against the client's taint globals: the functions are registered and the
// chunks run with no taint, at an addon's load included, and the load and its caller see the taint they had.
//
// The client's Lua is not here. The three client functions the registry calls are stand-ins put at their addresses:
// FrameScript_RegisterFunction (0x00817F90) keeps the lua_tainted it was called under, which is the taint the client
// gives the function it pushes; FrameScript_Execute (0x00819210) opens and closes its scope as the client's does;
// lua_gc (0x0084ED50) runs the collection steps due. A registration may find a step due that runs an addon's __gc,
// which leaves that addon's taint set before the function is made, and the load may load another .toc inside itself.

#include "tests/seams/Harness.hpp"

#include "engine/script/LuaRegistry.hpp"
#include "engine/script/Profiles.hpp"
#include "wxl/offsets/free/F.hpp"
#include "wxl/offsets/free/FrameScript.hpp"
#include "wxl/offsets/free/L.hpp"
#include "wxl/offsets/free/lua.hpp"

#include <windows.h>

#include <cstring>
#include <string>
#include <vector>

// The registry loads the startup profile at the first interface load: not this check's matter.
namespace wxl::script::profiles
{
    void LoadStartupOnce() {}
}

namespace harness
{
    namespace
    {
        namespace off = wxl::offsets;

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

        Taint Now() { return Taint{ Tainted(), Expected(), Closure() }; }
        void  Set(const Taint& t)
        {
            Tainted()  = t.tainted;
            Expected() = t.expected;
            Closure()  = t.closure;
        }

        struct Written
        {
            std::string name;
            void*       function;
            const char* taint;
        };
        std::vector<Written> g_written;
        std::vector<Taint>   g_chunksRan;
        std::vector<Taint>   g_loadsSaw;
        int                  g_context = 0;
        bool                 g_chunkLeavesScopeOpen = false;
        int                  g_finalizersDue = 0; ///< collection steps due, each of which runs an addon's __gc
        int                  g_stepsAsked    = 0; ///< lua_gc calls

        /// The detour, for a load asked from inside the load, and whether that load gave its caller its state back.
        off::FrameXML_CreateFramesFn g_load       = nullptr;
        bool                         g_loadInside = false;
        bool                         g_insideKept = false;

        void* __cdecl FakeGetContext() { return &g_context; }

        /// lua_pushcclosure (0x0084E400) runs the collection step due, then gives the function lua_tainted as its
        /// taint, and lua_rawset (0x0084E970) on the globals table writes it with that taint: a raw write, in which no
        /// __newindex runs. A step that runs an addon's __gc leaves lua_tainted set (GCTM 0x0085B300).
        void __cdecl FakeRegisterFunction(const char* name, void* function)
        {
            if (g_finalizersDue > 0)
            {
                --g_finalizersDue;
                Tainted() = "AFinalizer";
            }
            g_written.push_back(Written{ name, function, Tainted() });
        }

        /// lua_gc (0x0084ED50) asked for a step with 0: every step due runs before it returns.
        int __cdecl FakeGc(void*, int what, int data)
        {
            ++g_stepsAsked;
            if (what == 5 && data == 0 && g_finalizersDue > 0)
            {
                g_finalizersDue = 0;
                Tainted()       = "AFinalizer";
            }
            return 0;
        }

        /// The scope of the client's FrameScript_Execute(source, name, taint). The chunk may be one whose error left a
        /// native scope open under a taint it read.
        void __cdecl FakeExecute(const char*, const char*, void* taint)
        {
            const char* saved = Tainted();
            if (++Expected() && !Closure()) Tainted() = static_cast<const char*>(taint);
            g_chunksRan.push_back(Now());
            if (g_chunkLeavesScopeOpen)
            {
                ++Expected();
                Tainted() = "ReadByTheChunk";
                return;
            }
            if (Expected() && !Closure()) Tainted() = saved;
            if (--Expected() <= 0) Expected() = 0;
        }

        int __cdecl FakeCreateFrames(const char*, const char*, void*, void*)
        {
            g_loadsSaw.push_back(Now());
            if (g_loadInside)
            {
                // LoadAddOn (0x005F80B0) asked from the files being loaded: another addon's taint, one more scope.
                g_loadInside = false;
                const Taint outer  = Now();
                const Taint inside = { "AnotherAddOn", outer.expected + 1, 0 };
                Set(inside);
                g_load("Interface\\AddOns\\AnotherAddOn\\AnotherAddOn.toc", "AnotherAddOn", nullptr, nullptr);
                g_insideKept = Now() == inside;
                Set(outer);
            }
            return 1;
        }

        int __cdecl ScriptFunctionA(void*) { return 0; }
        int __cdecl ScriptFunctionB(void*) { return 0; }

        /// A jump to `target` written at a client function's address.
        template <class Fn>
        bool Put(uintptr_t address, Fn* target)
        {
            if (!InClientImage(address, 5)) return false;
            DWORD old = 0;
            if (!VirtualProtect(reinterpret_cast<void*>(address), 5, PAGE_EXECUTE_READWRITE, &old)) return false;
            auto* code = reinterpret_cast<uint8_t*>(address);
            const int32_t distance = static_cast<int32_t>(reinterpret_cast<uintptr_t>(target) - (address + 5));
            code[0] = 0xE9;
            std::memcpy(code + 1, &distance, sizeof distance);
            FlushInstructionCache(GetCurrentProcess(), code, 5);
            return true;
        }

        bool AllUntainted()
        {
            for (const Written& w : g_written)
                if (w.taint) return false;
            return true;
        }

        /// The value each name holds in the end is the one written last.
        bool LastUntainted(const char* name)
        {
            const char* taint = "never written";
            for (const Written& w : g_written)
                if (w.name == name) taint = w.taint;
            return taint == nullptr;
        }
    }

    void CheckScriptTaint()
    {
        const bool made = InClientImage(off::lua_tainted, 12) && Put(off::FrameScript_GetContext, &FakeGetContext) &&
                          Put(off::FrameScript_RegisterFunction, &FakeRegisterFunction) && Put(off::lua_gc, &FakeGc) &&
                          Put(off::FrameScript_Execute, &FakeExecute);
        if (!made)
        {
            std::printf("FAIL the client's script functions and taint globals are outside this test's image: script "
                        "taint not checked\n");
            ++g_failures;
            return;
        }
        CHECK(wxl::script::InstallSeams());
        auto load = Detour("FrameXML_CreateFrames", static_cast<off::FrameXML_CreateFramesFn>(&FakeCreateFrames));
        g_load    = load;

        const char* const addon   = "AnAddOn";
        const Taint       clean   = { nullptr, 0, 0 };
        const Taint       loading = { addon, 1, 0 }; // LoadAddOn (0x005F80B0) around its FrameXML_CreateFrames
        const Taint       marked  = { addon, 2, 1 }; // the same, asked from a tainted closure being called

        // A function added while an addon's code runs is the core's, not the addon's.
        Set(loading);
        CHECK(wxl::script::AddFunction("WXL_Check_A", reinterpret_cast<WXL_LuaFunction>(&ScriptFunctionA)));
        CHECK(g_written.size() == 1 && g_written[0].name == "WXL_Check_A" && g_written[0].taint == nullptr);
        CHECK(Now() == loading);
        Set(marked);
        CHECK(wxl::script::AddFunction("WXL_Check_B", reinterpret_cast<WXL_LuaFunction>(&ScriptFunctionB)));
        CHECK(g_written.size() == 2 && AllUntainted());
        CHECK(Now() == marked);

        // A chunk added then: run with no taint and no mark, so that what it reads from an addon still taints it.
        CHECK(wxl::script::AddChunk("check chunk", "local a = 1"));
        CHECK(g_chunksRan.size() == 1 && g_chunksRan[0] == (Taint{ nullptr, 3, 0 }));
        CHECK(Now() == marked);

        // The client's own load: nothing to put aside, nothing changed.
        g_written.clear();
        g_chunksRan.clear();
        Set(clean);
        CHECK(load("Interface\\FrameXML\\FrameXML.toc", nullptr, nullptr, nullptr) == 1);
        CHECK(g_written.size() == 2 && AllUntainted());
        CHECK(g_loadsSaw.size() == 1 && g_loadsSaw[0] == clean);
        CHECK(g_chunksRan.size() == 1 && g_chunksRan[0] == (Taint{ nullptr, 1, 0 }));
        CHECK(Now() == clean);

        // An addon's load: the functions written again before it and the chunk run after it are untainted, the
        // addon's files load under its taint, and LoadAddOn gets back the state it set.
        for (const Taint& found : { loading, marked })
        {
            g_written.clear();
            g_chunksRan.clear();
            g_loadsSaw.clear();
            Set(found);
            CHECK(load("Interface\\AddOns\\AnAddOn\\AnAddOn.toc", addon, nullptr, nullptr) == 1);
            CHECK(g_written.size() == 2 && AllUntainted());
            CHECK(g_loadsSaw.size() == 1 && g_loadsSaw[0] == found);
            CHECK(g_chunksRan.size() == 1 && g_chunksRan[0] == (Taint{ nullptr, found.expected + 1, 0 }));
            CHECK(Now() == found);
        }

        // A chunk whose error left a scope open under a taint it read: put back all the same.
        g_chunkLeavesScopeOpen = true;
        Set(loading);
        CHECK(load("Interface\\AddOns\\AnAddOn\\AnAddOn.toc", addon, nullptr, nullptr) == 1);
        CHECK(Now() == loading);
        g_chunkLeavesScopeOpen = false;

        // No collection step was asked for so far: no finalizer ran in a registration.
        CHECK(g_stepsAsked == 0);

        // A collection step due at a registration runs an addon's __gc before the function is made: the steps due
        // are run, the function is written again with no taint, and the next one is written with none.
        g_written.clear();
        g_finalizersDue = 2;
        Set(loading);
        CHECK(load("Interface\\AddOns\\AnAddOn\\AnAddOn.toc", addon, nullptr, nullptr) == 1);
        CHECK(g_written.size() == 3 && g_written[0].taint != nullptr);
        CHECK(LastUntainted("WXL_Check_A") && LastUntainted("WXL_Check_B"));
        CHECK(g_stepsAsked == 1 && g_finalizersDue == 0);
        CHECK(Now() == loading);

        // The same for a function added while an addon's code runs.
        g_written.clear();
        g_finalizersDue = 1;
        Set(marked);
        CHECK(wxl::script::AddFunction("WXL_Check_B", reinterpret_cast<WXL_LuaFunction>(&ScriptFunctionB)));
        CHECK(g_written.size() == 2 && LastUntainted("WXL_Check_B"));
        CHECK(g_stepsAsked == 2);
        CHECK(Now() == marked);
        g_stepsAsked = 0;

        // A load inside the load: both loads see the state their caller set, the functions written before each and
        // the chunk run after each are untainted, and each caller finds its state again.
        for (const Taint& found : { loading, marked })
        {
            g_written.clear();
            g_chunksRan.clear();
            g_loadsSaw.clear();
            g_loadInside = true;
            g_insideKept = false;
            Set(found);
            CHECK(load("Interface\\AddOns\\AnAddOn\\AnAddOn.toc", addon, nullptr, nullptr) == 1);
            CHECK(g_insideKept);
            CHECK(g_written.size() == 4 && AllUntainted());
            CHECK(g_loadsSaw.size() == 2 && g_loadsSaw[0] == found && g_loadsSaw[1].expected == found.expected + 1 &&
                  g_loadsSaw[1].closure == 0 && std::string(g_loadsSaw[1].tainted) == "AnotherAddOn");
            CHECK(g_chunksRan.size() == 2 && g_chunksRan[0] == (Taint{ nullptr, found.expected + 2, 0 }) &&
                  g_chunksRan[1] == (Taint{ nullptr, found.expected + 1, 0 }));
            CHECK(Now() == found);
        }
        Set(clean);
    }
}
