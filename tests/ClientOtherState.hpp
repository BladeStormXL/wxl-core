// SPDX-License-Identifier: GPL-3.0-or-later
// Modes of the stand-in for a 64-bit client (ClientStandIn.cpp, which includes this file once, after ClientStages.hpp): a script error
// raised on another state than the one an extension was called with. It lands where the client resumed that state, over every call of
// the host in between, and what those calls had noted must be over with them, while a call further out goes on.

#pragma once

namespace
{
    /// What the extension does, or a call of the client: true when the error of the other state came out of it.
    template <class F>
    bool Jumped(F&& fn)
    {
        const size_t loading = g_loadingAddons.size(), asking = g_askingAddons.size();
        const int    depth   = g_loadDepth;
        const bool   whole   = Resumed(fn);
        g_loadingAddons.resize(loading), g_askingAddons.resize(asking), g_loadDepth = depth;
        return !whole;
    }
    void LeaveByError() { Error(&g_other, "on another state"); }

    std::function<int()>                g_redirecting;
    std::function<void(WXL_ScriptCall*)> g_outerRuns, g_innerRuns;

    void OtherState(bool older)
    {
        if (!older) Serve("addons", g_addonsApi);
        Serve("items", g_itemsApi);
        Serve("characters", g_charactersApi);
        g_strictLoads = !older;
        g_gameLoads   = true;
        for (const char* name : { "served-a", "served-b", "served-c" }) StageServed(name);
        CHECK(g_start(&g_api) == 1);
        const auto* const        addons     = Found<WXL_AddonsApi>(WXL_ADDONS_API_NAME);
        static const auto* const ui         = Found<WXL_InterfaceApi>(WXL_INTERFACE_API_NAME);
        static const auto* const script     = Found<WXL_ScriptApi>(WXL_SCRIPT_API_NAME);
        const auto* const        items      = Found<WXL_ItemsApi>(WXL_ITEMS_API_NAME);
        const auto* const        characters = Found<WXL_CharactersApi>(WXL_CHARACTERS_API_NAME);
        const auto* const        storage    = Found<WXL_StorageApi>("wxl.storage");
        CHECK(!addons == older && ui && script && items && characters && storage);
        if (!addons != older || !ui || !script || !items || !characters || !storage) return;
        g_whoRuns = Export<uint32_t (*)()>("served-a", "Test_Self");
        g_stage(1);
        g_stage(2);
        BuildInterface(1, { "SHOW" }, kGlueToc);
        BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc");
        const auto nobody = [] { return g_whoRuns() == 0 && g.stack.empty() && !g_jump && !g_taint; };

        static const char* const file  = "Interface\\Try\\Main.lua";
        const auto               loads = [] { return ui->LoadFiles(&file, 1, "Try", nullptr); };
        static WXL_KeptFunction  kept  = 0;
        CHECK(As("served-a", [&] {
            CHECK(script->AddFunction("Try_Keep", [](WXL_ScriptCall* call) { kept = script->Function(call, 1); }) == WXL_OK);
            CHECK(script->AddFunction("Try_Outer", [](WXL_ScriptCall* call) { g_outerRuns(call); }) == WXL_OK);
        }));
        CHECK(As("served-b", [&] { CHECK(script->AddFunction("Try_Inner", [](WXL_ScriptCall* call) { g_innerRuns(call); }) == WXL_OK); }));
        CHECK(!Call("Try_Keep", { FunctionValue([](const std::vector<Value>&) { return LeaveByError(), true; }) }).raised && kept);

        // ---- a taint set aside by a call that was jumped over ----
        g_loginFiles[file] = [] { return true; };
        g_taint            = "Player";
        CHECK(Jumped([&] { As("served-a", [&] { script->FunctionCallOwn(kept, nullptr, 0); }); }) && std::string(g_taint) == "Player");
        CHECK(loads() == WXL_E_DENIED);
        g_taint = nullptr;
        CHECK(nobody() && loads() == WXL_OK);

        // ---- the files of a load ----
        g_loginFiles[file] = [] { return LeaveByError(), true; };
        CHECK(Jumped([&] { As("served-b", [&] { loads(); }); }) && nobody());
        if (g_onSource)
        {
            const char* other = nullptr;
            size_t      size  = 0;
            CHECK(!g_onSource("Interface\\Try\\Later.lua", "x", 1, &other, &size) && !g_onSource); // nobody loads: the client is told so
        }
        CHECK(Jumped([&] { As("served-b", [&] { loads(); }); }));
        uint32_t left = 0;
        const char* const two[] = { "Interface\\Try\\Gone.lua", "Interface\\Try\\Good.lua" };
        g_loginFiles[two[1]]    = [] { return true; };
        CHECK(As("served-a", [&] { CHECK(ui->LoadFiles(two, 2, "Try", &left) == WXL_OK); }) && left == 1 && !g_onSource && !g_onParsed);
        CHECK(Count("interface:   not there, or not to be read: Interface\\Try\\Gone.lua") == 1 && Count("not to be read") == 1);
        // One further out goes on, and names its own.
        g_loginFiles[two[1]] = [&] { CHECK(Jumped([&] { As("served-b", [&] { loads(); }); })); return true; };
        CHECK(As("served-a", [&] { CHECK(ui->LoadFiles(two, 2, "Try", &left) == WXL_OK); }) && left == 1 && !g_onSource && !g_onParsed);
        CHECK(Count("interface:   not there, or not to be read: Interface\\Try\\Gone.lua") == 2 && Count("not to be read") == 2 &&
              nobody());

        // ---- a function of a script, and what the one further out was given ----
        g_innerRuns = [](WXL_ScriptCall*) { LeaveByError(); };
        double read = 0;
        g_outerRuns = [&](WXL_ScriptCall* call) {
            CHECK(Jumped([] { Call("Try_Inner"); }));
            read = script->Number(call, 1);
        };
        CHECK(!Call("Try_Outer", { N(5) }).raised && read == 5 && nobody());
        g_outerRuns = [&](WXL_ScriptCall* call) { read = script->Number(call, 1); };
        CHECK(Jumped([] { Call("Try_Inner"); }) && !Call("Try_Outer", { N(6) }).raised && read == 6);

        // Another thread that asks is told nothing, wherever its stack lies, and the call stays that of the main one.
        for (int i = 0; i < 6; ++i)
        {
            double theirs = 1;
            g_outerRuns   = [&](WXL_ScriptCall* call) {
                std::thread([&] { theirs = script->Number(call, 1); }).join();
                read = script->Number(call, 1);
            };
            CHECK(!Call("Try_Outer", { N(7 + i) }).raised && theirs == 0 && read == 7 + i);
        }

        // ---- a kept function: let go at the client once it is dropped, also after its calls were jumped over ----
        {
            const size_t held = g_keptFns.size();
            CHECK(Jumped([&] { As("served-a", [&] { script->FunctionCall(kept, nullptr, 0); }); }) && nobody());
            CHECK(As("served-a", [&] { script->FunctionDrop(kept); }) && g_keptFns.size() + 1 == held);
            static WXL_KeptFunction s_drops = 0;
            const auto drops = [](const std::vector<Value>&) { return script->FunctionDrop(s_drops), LeaveByError(), true; };
            CHECK(!Call("Try_Keep", { FunctionValue(drops) }).raised && (s_drops = kept) && g_keptFns.size() == held);
            CHECK(Jumped([&] { As("served-a", [&] { script->FunctionCall(kept, nullptr, 0); }); }) && nobody());
            Frames(1);
            CHECK(g_keptFns.size() + 1 == held);
        }

        // ---- the ends of objects: those behind the one that raised are told at the next frame ----
        {
            static std::vector<int> s_ends;
            static int              s_numbers[] = { 1, 2, 3 };
            CHECK(As("served-a", [&] {
                const WXL_ScriptMethod method{ "One", [](WXL_ScriptCall*) {} };
                const WXL_ObjectType   type = script->ObjectType("TryObject", &method, 1, [](void* self) {
                    s_ends.push_back(*static_cast<int*>(self));
                    if (s_ends.size() == 1) LeaveByError();
                });
                for (int& number : s_numbers) script->ObjectRelease(script->ObjectNew(type, &number));
            }));
            CHECK(CollectObjects() == 3 && Jumped([] { Frames(1); }) && s_ends.size() == 1 && nobody());
            Frames(1);
            std::ranges::sort(s_ends);
            CHECK(s_ends == std::vector<int>({ 1, 2, 3 }));
        }

        // ---- the ends of widgets: those that were not told yet are, at the next frame ----
        WidgetHeard a{ { "a", nullptr }, nullptr }, b{ { "b", nullptr }, nullptr };
        for (WidgetHeard* const one : { &a, &b })
            CHECK(As("served-" + one->name, [&] { CHECK(script->OnWidgetEnd(&OnWidgetTold, one) == WXL_OK); }));
        Frames(1);
        const uint64_t first = MakeWidget("", "Frame"), second = MakeWidget("", "Frame");
        a.with = [&](uint64_t widget) {
            if (widget == first) LeaveByError();
        };
        EndWidget(first), EndWidget(second);
        CHECK(Jumped([] { Frames(1); }) && Told() == All("a" + std::to_string(first)) && nobody());
        Frames(1);
        CHECK(Told() == All("a" + std::to_string(second), "b" + std::to_string(second)));
        // A frame that began while a script ran, and was jumped over: the script goes on as its extension.
        g_outerRuns = [&](WXL_ScriptCall*) {
            const uint32_t before = g_whoRuns();
            const uint64_t third  = MakeWidget("", "Frame");
            a.with                = [](uint64_t) { LeaveByError(); };
            EndWidget(third);
            CHECK(Jumped([] { Frames(1); }) && before && g_whoRuns() == before);
        };
        CHECK(!Call("Try_Outer").raised && nobody());
        a.with = nullptr;
        Told();

        // ---- the list of characters: the state that waited is told before the next one ----
        ListHeard list;
        list.name = "l";
        CHECK(As("served-a", [&] { CHECK(characters->OnList(&OnListTold, &list) == WXL_OK); }));
        int lists = 0;
        list.does = [&] {
            if (!lists++) TellList(WXL_CHARACTERS_FAILED, {}, 4), LeaveByError();
        };
        CHECK(Jumped([] { TellList(WXL_CHARACTERS_ASKED); }) && Told() == All("l1") && nobody());
        TellList(WXL_CHARACTERS_ARRIVED, { { 1, "One" } });
        CHECK(Told() == All("l3", "l2") && list.guids == std::vector<uint64_t>({ 1 }));

        // ---- a taint set aside, by a call whose caller covers the place of one that was jumped over, and writes there meanwhile ----
        if (older)
        {
            static std::function<void()> s_inside;
            static volatile char*        s_room = nullptr;
            g_loginFiles[file]                  = [] { return true; };
            CHECK(!Call("Try_Keep", { FunctionValue([](const std::vector<Value>&) { return s_inside(), true; }) }).raised && kept);
            static const auto own = [] { As("served-a", [] { script->FunctionCallOwn(kept, nullptr, 0); }); };
            const auto small = [] {
                volatile char room[600];
                room[0] = 1;
                own();
                room[1] = 1;
            };
            const auto large = [] {
                char room[8192];
                s_room = room;
                __asm__ volatile("" : : "r"(room) : "memory");
                own();
                __asm__ volatile("" : : "r"(room) : "memory");
            };
            int said = -1;
            for (const char* const taint : { "Player", static_cast<const char*>(nullptr) })
            {
                g_taint  = "Player";
                s_inside = [] { LeaveByError(); };
                CHECK(Jumped(small));
                s_inside = [&] {
                    for (int i = 0; i < 8192; ++i) s_room[i] = 0x55;
                    said = loads();
                };
                g_taint = taint;
                large();
                CHECK(said == (taint ? WXL_E_DENIED : WXL_OK) && g_taint == taint);
            }
            s_inside = nullptr;
            CHECK(nobody());
        }

        // ---- a line of an item: every service refuses while it is written, and no longer ----
        Liner line{ "Rare" };
        CHECK(As("served-a", [&] { CHECK(items->OnNameLine(&OnItemLine, &line) == WXL_OK); }) && g_itemLine);
        line.does           = [] { LeaveByError(); };
        char     text[1024] = "";
        uint32_t argb      = 0xFFFFFFFFu;
        CHECK(Jumped([&] { g_itemLine(25, text, sizeof text, &argb); }) && nobody());
        CHECK(As("served-b", [&] { CHECK(characters->SetLimit(WXL_CHARACTERS_MAX) == WXL_OK); }) &&
              !Logged("while the tooltip of an item"));

        // ---- a redirect: another may be registered after it ----
        CHECK(As("served-c", [&] { storage->RegisterClientRedirect([](const char*, char*, uint32_t) { return g_redirecting(); }); }));
        g_redirecting = [] { return LeaveByError(), 1; };
        char other[260] = "";
        CHECK(g_resolver.load() && Jumped([&] { g_resolver.load()("Stored\\one.txt", other, sizeof other); }) && nobody());
        g_redirecting = [] { return 0; };
        CHECK(As("served-b", [&] { storage->RegisterClientRedirect([](const char*, char*, uint32_t) { return 0; }); }));
        CHECK(!Logged("registered from inside a redirect"));

        if (!older)
        {
            // ---- the questions about an addon: asked again right away, and the one further out still waits ----
            AddonHeard mine{ "a" }, theirs{ "b" };
            CHECK(As("served-a", [&] { CHECK(addons->Add("Mine", &kAnswers, &mine) == WXL_OK); }) &&
                  As("served-b", [&] { CHECK(addons->Add("Theirs", &kAnswers, &theirs) == WXL_OK); }));
            mine.asked    = [] { return LeaveByError(), 1u; };
            mine.loadable = [](uint32_t*, uint32_t*) { return LeaveByError(), 1; };
            mine.line     = [](const char*) { return LeaveByError(), "never"; };
            CHECK(Jumped([] { AddonState("Mine"); }) && nobody());
            uint32_t reason = 0, dependency = 0;
            CHECK(Jumped([&] { g_source.loadable("Mine", 1, &reason, &dependency); }) && Jumped([] { AddonLine("Mine", "Title"); }) &&
                  nobody());
            mine.asked = nullptr, mine.loadable = nullptr, mine.line = [](const char*) { return "The first"; };
            CHECK(AddonState("Mine") == 1 && AddonRefusal("Mine", 1).empty() && AddonLine("Mine", "Title") == "The first");
            CHECK(!Logged("what the client is asking it"));
            std::string again;
            theirs.asked   = [] { return LeaveByError(), 1u; };
            mine.line      = [&](const char*) {
                CHECK(Jumped([] { AddonState("Theirs"); }));
                return again = AddonLine("Mine", "Title"), "The second";
            };
            CHECK(AddonLine("Mine", "Title") == "The second" && again == "(none)" && Count("what the client is asking it") == 1 &&
                  nobody());
            theirs.asked = nullptr;

            // ---- a load: told of the one that let the error out, and of none that a script caught ----
            const std::string told = "addons: the Load of an addon of '";
            theirs.load            = [](const char*) { return 1; };
            mine.load              = [](const char*) {
                CHECK(LoadAddOn("Theirs"));
                return Error(nullptr, "after it"), 1;
            };
            CHECK(!LoadAddOn("Mine"));
            Frames(1);
            CHECK(Count(told) == 1 && Count(told + "served-a'") == 1);
            mine.load = [](const char*) {
                CHECK(LoadAddOn("Theirs"));
                return LeaveByError(), 1;
            };
            CHECK(Jumped([] { LoadAddOn("Mine"); }) && nobody());
            Frames(1);
            CHECK(Count(told) == 2 && Count(told + "served-a'") == 2);
            theirs.load = [](const char*) { return LeaveByError(), 1; };
            mine.load   = [](const char*) {
                CHECK(Jumped([] { LoadAddOn("Theirs"); }));
                return 1;
            };
            CHECK(LoadAddOn("Mine"));
            Frames(1);
            CHECK(Count(told) == 2);
            // A frame that begins while one is open takes nothing from it, and its extension goes on as itself.
            uint32_t before = 0, after = 0;
            mine.load = [&](const char*) { return before = g_whoRuns(), Frames(1), after = g_whoRuns(), 1; };
            CHECK(LoadAddOn("Mine") && before && before == after && Count(told) == 2 && nobody());
        }

        g_stage(3);
        PoisonTables();
        g_stop();
        CHECK(g_trapped == 0 && FreeLibrary(g_dll));
    }
}
