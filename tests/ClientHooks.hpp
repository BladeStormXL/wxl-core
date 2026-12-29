// SPDX-License-Identifier: GPL-3.0-or-later
// Modes of the stand-in for a 64-bit client (ClientStandIn.cpp, which includes this file once, after ClientAddons.hpp): functions of the
// client hooked by their names.

#pragma once

#include "host/StillRuns.hpp"
#include "wxl/Hook.hpp"
#include "wxl/abi/Hooks.h"

namespace
{
    // ---- the client's side: functions with a place, and the table "hooks" ----

    using Code = void (*)(void);
    struct PutOn
    {
        uint32_t    number;
        int32_t     order;
        std::string who;
        Code        mine;
        Code*       next;
    };
    struct Placed
    {
        const char*        name;
        uint64_t           signature, layout;
        int (*itself)(int);
        uint32_t           state = 1;
        std::vector<PutOn> on    = {};
        std::atomic<Code>  first{ nullptr };
        bool               stuck = false; ///< its code cannot be written any more
    };
    __attribute__((noinline)) int PlainItself(int x) { return x; }
    __attribute__((noinline)) int HeldItself(int x) { return x + 100; }

    std::deque<Placed> g_placed;
    uint32_t           g_lastHook = 0;
    const DWORD        g_hookThread = GetCurrentThreadId();
    bool               g_attachAltered = false;
    std::string        g_attachFaults; ///< the extension that is stopped on another thread while its hook is put on
    std::function<void()> g_whileAttaching;

    void PlaceFunctions()
    {
        g_placed.emplace_back("Client::Plain", 0x11u, 0x21u, &PlainItself);
        g_placed.emplace_back("Client::Plain", 0x13u, 0x23u, &HeldItself); // another of the same name
        g_placed.emplace_back("Client::Held", 0x12u, 0x22u, &HeldItself);
        for (Placed& p : g_placed) p.first = reinterpret_cast<Code>(p.itself);
    }
    Placed* PlacedOf(const char* name, uint64_t signature)
    {
        for (Placed& p : g_placed)
            if (!std::strcmp(p.name, name) && p.signature == signature) return &p;
        return nullptr;
    }
    int CallPlaced(const char* name, uint64_t signature, int x) { return reinterpret_cast<int (*)(int)>(PlacedOf(name, signature)->first.load())(x); }
    int Plain(int x) { return CallPlaced("Client::Plain", 0x11, x); }
    int Held(int x) { return CallPlaced("Client::Held", 0x12, x); }

    void ChainPlaced(Placed& p)
    {
        Code next = reinterpret_cast<Code>(p.itself);
        for (auto one = p.on.rbegin(); one != p.on.rend(); ++one) *one->next = next, next = one->mine;
        p.first = next;
    }
    bool OfNoModule(Code code)
    {
        HMODULE module = nullptr;
        return !GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                   reinterpret_cast<LPCSTR>(code), &module);
    }

    uint32_t HookFind(const char* name, uint64_t signature)
    {
        CHECK(GetCurrentThreadId() == g_hookThread && name);
        const Placed* const found = PlacedOf(name, signature);
        if (found) return found->state;
        for (const Placed& p : g_placed)
            if (!std::strcmp(p.name, name)) return 3;
        return 2;
    }
    int HookDescribe(const char* name, uint32_t which, ext_hook_function* out)
    {
        CHECK(GetCurrentThreadId() == g_hookThread && name && out);
        for (Placed& p : g_placed)
        {
            if (std::strcmp(p.name, name) || which--) continue;
            *out = { p.signature, p.layout, p.name, "int (int)", "Client.cpp", 7, 0, p.state, static_cast<uint32_t>(p.on.size()),
                     p.state == 1 ? reinterpret_cast<Code>(p.itself) : nullptr };
            return 1;
        }
        return 0;
    }
    uint32_t HookAttach(const char* who, const char* name, uint64_t signature, int32_t order, Code mine, Code* next, uint32_t* hook)
    {
        const uint32_t why = g_attachAltered ? 12 : HookFind(name, signature);
        if (why != 1) return why;
        // At its closing the client looks into the module of each hook, which may be gone: it is given none.
        CHECK(OfNoModule(mine) && who && next && hook);
        Placed& p  = *PlacedOf(name, signature);
        auto    at = p.on.begin();
        while (at != p.on.end() && at->order < order) ++at;
        p.on.insert(at, { ++g_lastHook, order, who, mine, next });
        ChainPlaced(p);
        *hook = g_lastHook;
        if (g_whileAttaching) std::exchange(g_whileAttaching, nullptr)();
        return 1;
    }
    int HookDetach(uint32_t hook)
    {
        CHECK(GetCurrentThreadId() == g_hookThread);
        for (Placed& p : g_placed)
            for (auto one = p.on.begin(); one != p.on.end(); ++one)
            {
                if (one->number != hook) continue;
                if (p.stuck) return 0;
                p.on.erase(one);
                ChainPlaced(p);
                return 1;
            }
        return 0;
    }
    ext_hooks_api g_hooksApi = { sizeof(ext_hooks_api), 1, &HookFind, &HookDescribe, &HookAttach, &HookDetach };

    // ---- the extensions' side ----

    void StageHooked(const std::string& name)
    {
        const std::string built = g_built + "\\" + name + "\\";
        Stage(name, built + name + ".dll", ManifestOf(built + "wxl.json", "startup"));
    }
    int HookPlain(const char* who, int order, int digit) { return Export<int (*)(int, int)>(who, "Test_Plain")(order, digit); }
    std::string WhoIsOn(uint64_t signature = 0x11)
    {
        std::string who;
        for (const PutOn& one : PlacedOf("Client::Plain", signature)->on) who += one.who + " ";
        return who;
    }

    void HooksServed()
    {
        Serve("hooks", g_hooksApi);
        PlaceFunctions();
        for (const char* name : { "hooked-a", "hooked-b", "hooked-c", "hooked-d", "hooked-e", "hooked-f" }) StageHooked(name);
        StageServed("served-a");
        CHECK(g_start(&g_api) == 1 && !Logged("host: no wxl.hooks"));
        const auto* const found = Found<WXL_HooksApi>(WXL_HOOKS_API_NAME);
        CHECK(found && found->structSize == sizeof *found && found->structSize == 40 && found->apiVersion == 1);
        if (!found) return;
        const WXL_HooksApi& api = *found;
        g_stage(1);
        g_stage(2);

        // ---- what the table says of a function ----
        CHECK(api.Find("Client::Plain", 0x11) == WXL_HOOK_CAN && api.Find("Client::Plain", 0x14) == WXL_HOOK_CHANGED &&
              api.Find("Client::Gone", 0x11) == WXL_HOOK_NO_NAME && api.Find(nullptr, 1) == WXL_HOOK_ARGUMENT);
        WXL_HookFunction said{};
        CHECK(!api.Describe("Client::Plain", 0, &said) && !api.Describe("Client::Plain", 0, nullptr));
        said.structSize = sizeof said;
        CHECK(!api.Describe(nullptr, 0, &said) && !api.Describe("Client::Plain", 2, &said) && api.Describe("Client::Plain", 1, &said));
        CHECK(said.signature == 0x13 && said.layout == 0x23 && said.line == 7 && said.state == WXL_HOOK_CAN && !said.hooks && said.code &&
              !std::strcmp(said.name, "Client::Plain") && !std::strcmp(said.text, "int (int)") && !std::strcmp(said.file, "Client.cpp"));

        // ---- hooks of several extensions, in their order, each in its own name ----
        CHECK(Plain(0) == 0 && HookPlain("hooked-a", 0, 1) == WXL_HOOK_CAN && Plain(0) == 1);
        CHECK(HookPlain("hooked-b", 0, 2) == WXL_HOOK_CAN && Plain(0) == 21);
        CHECK(HookPlain("hooked-c", 5, 3) == WXL_HOOK_CAN && Plain(0) == 213);
        CHECK(WhoIsOn() == "hooked-b hooked-a hooked-c " && WhoIsOn(0x13).empty());
        CHECK(OnThread([] { CHECK(Plain(0) == 213); }));

        // ---- one goes away by itself, and comes back elsewhere: by the same gate ----
        const Code gate = PlacedOf("Client::Plain", 0x11)->on[1].mine;
        CHECK(Export<int (*)()>("hooked-a", "Test_Off")() == 0 && Plain(0) == 23 && WhoIsOn() == "hooked-b hooked-c ");
        CHECK(reinterpret_cast<int (*)(int)>(gate)(0) == 3); // a thread that had read the way to it goes on
        CHECK(HookPlain("hooked-a", -7, 1) == WXL_HOOK_CAN && Plain(0) == 123 && PlacedOf("Client::Plain", 0x11)->on[0].mine == gate);

        // ---- the refusals: one error with who, what and why, and nothing changed ----
        CHECK(HookPlain("hooked-d", 0, 4) == WXL_HOOK_DENIED);
        CHECK(Count("hooks: no hook of 'hooked-d' on Client::Plain: wxl.json needs \"permissions\": { \"low_level\": true }") == 1);
        CHECK(Export<int (*)(int)>("hooked-e", "Test_Fields")(1) == WXL_HOOK_LAYOUT);
        CHECK(Count("hooks: no hook of 'hooked-e' on Client::Plain: a structure it reads has other fields in this client") == 1);
        for (const uint32_t state : { 4u, 5u, 6u, 7u, 8u, 9u })
        {
            PlacedOf("Client::Plain", 0x11)->state = state;
            CHECK(HookPlain("hooked-e", 0, 5) == static_cast<int>(state));
            CHECK(Count(std::string("hooks: no hook of 'hooked-e' on Client::Plain: ") + wxl::HookReason(state)) == 1);
        }
        PlacedOf("Client::Plain", 0x11)->state = 1;
        g_attachAltered = true;
        CHECK(HookPlain("hooked-e", 0, 5) == WXL_HOOK_ALTERED);
        g_attachAltered = false;
        CHECK(Plain(0) == 123 && WhoIsOn() == "hooked-a hooked-b hooked-c ");
        CHECK(OnThread([] { CHECK(HookPlain("hooked-e", 0, 5) == WXL_HOOK_NOT_NOW); }));
        // The other layout does not matter to a hook that reads nothing.
        CHECK(Export<int (*)(int)>("hooked-e", "Test_Fields")(0) == WXL_HOOK_CAN && Plain(0) == 123);
        // The table itself: an extension is asked by its number, and has no hook of another.
        uint32_t        number = 0;
        WXL_HookCode    never  = nullptr;
        WXL_HookCode*   next   = &never;
        const auto      mine   = [](int) { return 9; };
        WXL_HookRequest request{ sizeof request, 0, "Client::Plain", 0x11, 0, 0, 0, reinterpret_cast<WXL_HookCode>(+mine) };
        CHECK(api.Attach(&request, &number, &next) == WXL_HOOK_NOT_NOW && next == &never && !number);
        request.self = 99;
        CHECK(api.Attach(&request, &number, &next) == WXL_HOOK_NOT_NOW && api.Attach(nullptr, &number, &next) == WXL_HOOK_ARGUMENT &&
              api.Attach(&request, nullptr, &next) == WXL_HOOK_ARGUMENT && api.Attach(&request, &number, nullptr) == WXL_HOOK_ARGUMENT);
        request.structSize -= 8;
        CHECK(api.Attach(&request, &number, &next) == WXL_HOOK_ARGUMENT);
        CHECK(!api.Detach(99, PlacedOf("Client::Plain", 0x11)->on[0].number) && !api.Detach(1, 0) && Plain(0) == 123);

        // ---- a fault stops an extension: its hooks are off with it ----
        Export<void (*)()>("hooked-b", "Test_Fault")();
        CHECK(Has(LineWith("extensions: 'hooked-b' is disabled"), "1 hooks") && Plain(0) == 13 && WhoIsOn() == "hooked-a hooked-e hooked-c ");
        CHECK(HookPlain("hooked-b", 0, 2) == -1 && Plain(0) == 13);

        // ---- on another thread: shut out at once, taken from the client at the next frame ----
        CHECK(OnThread([] { Export<void (*)()>("hooked-c", "Test_Fault")(); }));
        CHECK(WhoIsOn() == "hooked-a hooked-e hooked-c " && Plain(0) == 1);
        Frames(1);
        CHECK(WhoIsOn() == "hooked-a hooked-e " && Plain(0) == 1);

        // ---- a hook the client cannot take away goes on without its extension, and its gate serves for nothing else ----
        PlacedOf("Client::Plain", 0x11)->stuck = true;
        CHECK(Export<int (*)()>("hooked-a", "Test_Off")() == 0 && Plain(0) == 0 && WhoIsOn() == "hooked-a hooked-e ");
        PlacedOf("Client::Plain", 0x11)->stuck = false;
        CHECK(HookPlain("hooked-a", 3, 6) == WXL_HOOK_CAN && Plain(0) == 6 && WhoIsOn() == "hooked-a hooked-e hooked-a " &&
              PlacedOf("Client::Plain", 0x11)->on[2].mine != gate);

        // ---- stopped on another thread in the middle of an Attach ----
        g_whileAttaching = [] { CHECK(OnThread([] { Export<void (*)()>("hooked-e", "Test_Fault")(); })); };
        HookPlain("hooked-e", 0, 7);
        CHECK(Plain(0) == 6);
        Frames(1);
        CHECK(Plain(0) == 6 && WhoIsOn() == "hooked-a hooked-a ");

        // ---- the end: no hook is on when OnStop runs, and none is put on there ----
        int stopped = -1, stoppedToo = -1; // the second never had a hook
        Export<void (*)(int*)>("hooked-a", "Test_Stopped")(&stopped);
        Export<void (*)(int*)>("hooked-f", "Test_Stopped")(&stoppedToo);
        Export<void (*)()>("hooked-a", "Test_Thread")(); // a thread of its own, in its code: its own to end
        const ULONGLONG before = GetTickCount64();
        g_stage(3);
        CHECK(GetTickCount64() - before < 900);
        CHECK(stopped == WXL_HOOK_NOT_NOW && stoppedToo == WXL_HOOK_NOT_NOW && !GetModuleHandleA("hooked-a.dll") && Plain(0) == 0);
        PoisonTables();
        CHECK(api.Find("Client::Plain", 0x11) == WXL_HOOK_NOT_NOW && !api.Describe("Client::Plain", 0, &said) && !api.Detach(1, 1));
        g_stop();
        CHECK(g_trapped == 0 && FreeLibrary(g_dll) && !GetModuleHandleA("WarcraftXL64.dll"));
        CHECK(Plain(0) == 0 && reinterpret_cast<int (*)(int)>(gate)(4) == 4); // the gates outlive the core
    }

    /// The client closes while another thread is inside a hook: `returns`, and the DLL goes after it; or it does not in time, and stays.
    void HooksHeld(bool returns)
    {
        Serve("hooks", g_hooksApi);
        PlaceFunctions();
        StageHooked("hooked-a");
        StageHooked("hooked-b");
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        const HANDLE entered = CreateEventA(nullptr, TRUE, FALSE, nullptr), go = CreateEventA(nullptr, TRUE, FALSE, nullptr);
        CHECK(Export<int (*)(HANDLE, HANDLE)>("hooked-b", "Test_Held")(entered, go) == WXL_HOOK_CAN && HookPlain("hooked-a", 0, 1) == WXL_HOOK_CAN);
        int stopped = -1;
        Export<void (*)(int*)>("hooked-b", "Test_Stopped")(&stopped);

        std::atomic<int> said{ 0 };
        std::thread      caller([&] { said = Held(1); });
        CHECK(WaitForSingleObject(entered, 5000) == WAIT_OBJECT_0);
        std::thread releases;
        if (returns) releases = std::thread([&] { Sleep(200), SetEvent(go); });
        g_stage(3);
        CHECK(PlacedOf("Client::Held", 0x12)->on.empty() && Held(1) == 101);
        if (returns)
        {
            CHECK(said == 102 && stopped == WXL_HOOK_NOT_NOW && !GetModuleHandleA("hooked-b.dll"));
            CHECK(!Logged("is not unloaded"));
            releases.join();
        }
        else CHECK(said == 0 && stopped == -1 && GetModuleHandleA("hooked-b.dll") && Logged("extensions: 'hooked-b' is not unloaded, nor told to stop: its code still runs"));
        CHECK(!GetModuleHandleA("hooked-a.dll"));
        PoisonTables();
        g_stop();
        CHECK(FreeLibrary(g_dll) && (GetModuleHandleA("WarcraftXL64.dll") != nullptr) == !returns);
        SetEvent(go);
        caller.join();
        CHECK(said == 102 && g_trapped == 0);
        CloseHandle(entered), CloseHandle(go);
    }

    /// A client without the table, or with a short one: no service, and an extension with hooks goes on without them.
    void HooksNone(bool isShort)
    {
        PlaceFunctions();
        if (isShort)
        {
            g_hooksApi.struct_size -= 8;
            Serve("hooks", g_hooksApi);
        }
        StageHooked("hooked-a");
        StageServed("served-a");
        CHECK(g_start(&g_api) == 1 && !Found<WXL_HooksApi>(WXL_HOOKS_API_NAME));
        CHECK(Count("host: no wxl.hooks: the client lacks the \"hooks\" table") == 1);
        g_stage(1);
        g_stage(2);
        CHECK(HookPlain("hooked-a", 0, 1) == WXL_HOOK_ABSENT && Plain(0) == 0);
        CHECK(Logged("hooked-a: no hook on Client::Plain: this client, or this core, has no hooks by name"));
        Frames(2);
        g_stage(3);
        PoisonTables();
        g_stop();
        CHECK(g_trapped == 0 && FreeLibrary(g_dll) && !GetModuleHandleA("hooked-a.dll"));
    }
}
