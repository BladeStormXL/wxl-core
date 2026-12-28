// SPDX-License-Identifier: GPL-3.0-or-later
// Modes of the stand-in for a 64-bit client (ClientStandIn.cpp, which includes this file once, before its main): the login
// screens' files, their end and their tooltips, a folder of the archives, the frame under the mouse.

#pragma once

#include "wxl/abi/Files.h"
#include "wxl/abi/Interface.h"
#include "wxl/abi/Script.h"
#include "wxl/abi/Xml.h"

namespace
{
    void StageServed(const std::string& name, const char* load = "startup")
    {
        Stage(name, g_built + "\\wxl-test-served\\wxl-test-served.dll", ManifestOf(g_built + "\\wxl-test-served\\wxl.json", load));
    }
    template <class Api>
    const Api* Found(const char* service, const std::string& module = "served-a")
    {
        const auto find = Export<const void* (*)(const char*, uint32_t)>(module, "Test_Find");
        return find ? static_cast<const Api*>(find(service, 1)) : nullptr;
    }
    /// What a listener of the test writes down, and what it does beside.
    struct Heard
    {
        std::string           name;
        std::function<void()> does;
    };
    std::vector<std::string> g_told;
    std::vector<std::string> Told() { return std::exchange(g_told, {}); }
    using Strings = std::vector<std::string>;
    template <class... Texts>
    Strings All(const Texts&... texts)
    {
        return { std::string(texts)... };
    }

    void __cdecl OnClosing(void* user, uint32_t where)
    {
        auto& heard = *static_cast<Heard*>(user);
        g_told.push_back(heard.name + std::to_string(where) + " " + (g_taint ? g_taint : "clean"));
        if (heard.does) heard.does();
    }
    constexpr const char* kGlueToc = "Interface\\GlueXML\\GlueXML.toc";

    void Login()
    {
        for (const char* name : { "served-a", "served-b", "served-c", "served-d", "served-e", "served-f" }) StageServed(name);
        g_archive["Interface\\AddOns\\One\\One.toc"]  = "## one";
        g_archive["Interface\\AddOns\\One\\Main.lua"] = "x";
        g_archive["Interface\\AddOns\\two.txt"]       = "2";
        CHECK(g_start(&g_api) == 1);
        const auto* const ui     = Found<WXL_InterfaceApi>(WXL_INTERFACE_API_NAME);
        const auto* const files  = Found<WXL_FilesApi>(WXL_FILES_API_NAME);
        const auto* const script = Found<WXL_ScriptApi>(WXL_SCRIPT_API_NAME);
        CHECK(ui && files && script);
        if (!ui || !files || !script) return;
        CHECK(ui->structSize == sizeof *ui && files->structSize == sizeof *files && script->structSize == sizeof *script);
        g_whoRuns = Export<uint32_t (*)()>("served-a", "Test_Self");

        // ---- a folder ----
        std::vector<std::string> names;
        const WXL_FileListFn     note = [](void* user, const char* name, int folder) {
            static_cast<std::vector<std::string>*>(user)->push_back(std::string(name) + (folder == 1 ? "\\" : folder ? "?" : ""));
        };
        CHECK(files->List("Interface", note, &names) == WXL_E_NOT_FOUND); // the archives are not open
        g_stage(1);
        g_stage(2);
        CHECK(As("served-a", [&] { CHECK(files->List("Interface\\AddOns", note, &names) == WXL_OK); }) && names == All("One\\", "two.txt"));
        names.clear();
        CHECK(files->List("", note, &names) == WXL_OK && names == All("Interface\\"));
        names.clear();
        CHECK(files->List("Nowhere", note, &names) == WXL_OK && files->List("..", note, &names) == WXL_E_INVALID_ARGUMENT && names.empty());
        CHECK(files->List(nullptr, note, &names) == WXL_E_INVALID_ARGUMENT && files->List("Interface", nullptr, &names) == WXL_E_INVALID_ARGUMENT);
        // The client is done when the names are told: another list and a read work there. The read is of the archives alone.
        static const WXL_FilesApi* api = files;
        static std::string         toc;
        const WXL_ByteSink         sink = { nullptr, [](void*, const void* bytes, uint32_t size) { toc.assign(static_cast<const char*>(bytes), size); } };
        static const WXL_ByteSink* into = &sink;
        const WXL_FileListFn       deep = [](void* user, const char* name, int folder) {
            if (!folder) return;
            CHECK(!g_reading && api->List((std::string("Interface\\AddOns\\") + name).c_str(), *static_cast<WXL_FileListFn*>(user), &g_told) == WXL_OK);
            CHECK(api->ReadArchived("Interface\\AddOns\\One\\One.toc", 64, into) == WXL_OK);
        };
        g_readFlags.clear();
        CHECK(As("served-a", [&] { CHECK(files->List("Interface\\AddOns", deep, const_cast<WXL_FileListFn*>(&note)) == WXL_OK); }));
        CHECK(toc == "## one" && Told() == All("Main.lua", "One.toc") && g_readFlags == std::vector<uint32_t>{ 2 } && g_calledBack == 0);
        CHECK(files->Read("Interface\\AddOns\\two.txt", 64, &sink) == WXL_OK && g_readFlags.back() == 0);
        CHECK(files->ReadArchived("Interface\\none", 64, &sink) == WXL_E_NOT_FOUND && files->ReadArchived("", 64, &sink) == WXL_E_INVALID_ARGUMENT &&
              files->ReadArchived("Interface\\AddOns\\two.txt", 0, &sink) == WXL_E_DENIED);
        // A fault in the function stops the extension, not the client.
        int answer = -1;
        CHECK(As("served-f", [&] { answer = files->List("Interface", [](void*, const char*, int) { *g_absent = 1; }, nullptr); }) == false || answer == WXL_E_DENIED);
        CHECK(Logged("extensions: 'served-f' is disabled: an access violation") && Logged(" in WXL_FileListFn"));
        CHECK(OnThread([&] {
            CHECK(files->List("Interface", note, &names) == WXL_E_DENIED && files->ReadArchived("Interface\\AddOns\\two.txt", 64, &sink) == WXL_E_DENIED);
        }) && names.empty());

        // ---- the tooltips: while one asks ----
        const auto tooltip = [&](const char* who, int on) {
            int said = -1;
            CHECK(As(who, [&] { said = script->LoginTooltip(on); }));
            return said;
        };
        CHECK(tooltip("served-a", 0) == WXL_OK && g_tooltipSets == 0);
        CHECK(tooltip("served-a", 1) == WXL_OK && tooltip("served-a", 7) == WXL_OK && tooltip("served-e", 1) == WXL_OK);
        CHECK(g_loginTooltip == 1 && g_tooltipSets == 1);
        CHECK(tooltip("served-a", 0) == WXL_OK && g_loginTooltip == 1 && g_tooltipSets == 1);
        CHECK(!As("served-e", [] { *g_absent = 1; }) && Logged(" requests of login tooltips") && g_loginTooltip == 1);
        g_frame(); // told outside of what the client was doing
        CHECK(g_loginTooltip == 0 && g_tooltipSets == 2);
        CHECK(tooltip("served-b", 1) == WXL_OK && g_loginTooltip == 1);

        // ---- files: where and when the client can ----
        uint32_t           failed = 77;
        const char* const  main[] = { "Interface\\AddOns\\One\\Main.lua", "Interface\\AddOns\\One\\None.lua", "Interface\\AddOns\\One\\Last.lua" };
        const char* const  holed[] = { main[0], nullptr };
        const char* const  outside[] = { main[0], "Data\\Main.lua" };
        Strings              order;
        g_loginFiles[main[0]] = [&] { return order.push_back(std::string("main ") + RunningAs()), true; };
        g_loginFiles[main[2]] = [&] { return order.push_back("last"), true; };
        CHECK(ui->LoadFiles(main, 3, nullptr, &failed) == WXL_E_DENIED && failed == 77 && g_loginLoaded.empty()); // no login screens
        // An event and two script functions, for what runs with the taint set aside.
        static const WXL_InterfaceApi* s_ui     = ui;
        static const WXL_ScriptApi*    s_script = script;
        static WXL_KeptFunction        s_kept   = 0;
        static const char*             s_file   = main[0];
        static std::vector<int>        s_said;
        WXL_InterfaceEvent             event = 0;
        const WXL_PushArguments        push  = [](void*, void*) { return s_said.push_back(s_ui->LoadFiles(&s_file, 1, nullptr, nullptr)), 0; };
        CHECK(As("served-a", [&] {
            CHECK(ui->AddEvent("TRY_LOAD", WXL_INTERFACE_GLUE, &event) == WXL_OK);
            CHECK(script->AddFunction("Try_Keep", [](WXL_ScriptCall* call) { s_kept = s_script->Function(call, 1); }) == WXL_OK);
            CHECK(script->AddFunction("Try_Own", [](WXL_ScriptCall*) { CHECK(s_script->FunctionCallOwn(s_kept, nullptr, 0) == 1); }) == WXL_OK);
        }));
        // From the notice of a load: after the first file only.
        struct Asking
        {
            const WXL_InterfaceApi* ui;
            const char* const*      files;
            std::vector<int>        said;
        } asking{ ui, main, {} };
        CHECK(As("served-a", [&] {
            CHECK(ui->OnLoad(WXL_INTERFACE_GLUE, [](void* user, const WXL_InterfaceLoad* load) {
                auto&    a    = *static_cast<Asking*>(user);
                uint32_t left = 0;
                a.said.push_back(a.ui->LoadFiles(a.files, 3, "One", &left) * 1000 + int(load->when * 10 + left));
            }, &asking) == WXL_OK);
        }));
        BuildInterface(1, { "SHOW" }, kGlueToc);
        CHECK(asking.said == std::vector<int>({ WXL_E_DENIED * 1000 + 10, 21 }));
        CHECK(g_loginLoaded == All(std::string(main[0]) + "|One", std::string(main[1]) + "|One", std::string(main[2]) + "|One"));
        CHECK(order == All("main clean", "last"));
        // Later, by another one, without a name and without a count; nothing and a wrong list.
        g_loginLoaded.clear();
        CHECK(As("served-b", [&] {
            CHECK(ui->LoadFiles(main, 1, nullptr, nullptr) == WXL_OK && ui->LoadFiles(nullptr, 0, "One", &failed) == WXL_OK && failed == 0);
            CHECK(ui->LoadFiles(nullptr, 1, "One", &failed) == WXL_E_INVALID_ARGUMENT && ui->LoadFiles(holed, 2, "One", &failed) == WXL_E_INVALID_ARGUMENT);
            CHECK(ui->LoadFiles(main, WXL_INTERFACE_MAX_FILES + 1, "One", &failed) == WXL_E_INVALID_ARGUMENT);
            failed = 77;
            CHECK(ui->LoadFiles(outside, 2, "One", &failed) == WXL_E_DENIED && failed == 77);
        }));
        CHECK(g_loginLoaded == All(std::string(main[0]) + "|-"));
        // Not while an addon's code runs, and the core does not put that aside.
        g_taint = "Addon";
        CHECK(ui->LoadFiles(main, 1, nullptr, nullptr) == WXL_E_DENIED && RunningAs() == "Addon");
        g_taint = nullptr;
        // Nor where the core put it aside for that code: in a kept function run as the client's own, one inside another, and in a Signal.
        CHECK(!Call("Try_Keep", { FunctionValue([&](const std::vector<Value>&) {
            CHECK(RunningAs() == "clean");
            const int said = ui->LoadFiles(main, 1, nullptr, nullptr);
            CHECK(As("served-a", [&] { CHECK(ui->Signal(event, push, nullptr) == WXL_OK); }) && s_said.back() == said);
            return s_said.push_back(ui->LoadFiles(main, 1, nullptr, nullptr)), true;
        }) }).raised && s_kept);
        for (const char* const taint : { "Addon", static_cast<const char*>(nullptr), "Addon" })
        {
            const int expected = taint ? WXL_E_DENIED : WXL_OK;
            s_said.clear(), g_loginLoaded.clear();
            g_taint = taint;
            CHECK(!Call("Try_Own").raised && As("served-a", [&] { CHECK(ui->Signal(event, push, nullptr) == WXL_OK); }) && g_taint == taint);
            g_taint = nullptr;
            CHECK(s_said == std::vector<int>({ expected, expected, expected }) && g_loginLoaded.size() == (taint ? 0u : 4u));
            CHECK(ui->LoadFiles(main, 1, nullptr, nullptr) == WXL_OK); // over with the call
        }
        // The same without a script function around it.
        g_taint = "Addon";
        CHECK(As("served-a", [&] { CHECK(script->FunctionCallOwn(s_kept, nullptr, 0) == 1); }));
        g_taint = nullptr;
        CHECK(s_said.back() == WXL_E_DENIED && ui->LoadFiles(main, 1, nullptr, nullptr) == WXL_OK);
        // A script error that jumps over it ends it too.
        g_taint  = "Addon";
        g.raise  = &RaiseMemory;
        g.failAt = g.allocations + 1;
        CHECK(As("served-a", [&] { CHECK(ui->Signal(event, nullptr, nullptr) == WXL_E_INVALID_ARGUMENT); }) && g_taint);
        g.failAt = 0;
        g_taint  = nullptr;
        CHECK(ui->LoadFiles(main, 1, nullptr, nullptr) == WXL_OK);
        CHECK(OnThread([&] { CHECK(ui->LoadFiles(main, 1, nullptr, nullptr) == WXL_E_DENIED && script->LoginTooltip(1) == WXL_E_DENIED && !script->MouseFocus()); }));
        CHECK(Logged("interface: LoadFiles called by 'core' off the main thread: refused"));
        // Loads nest, each with its own count; a script error stops one file; the names are the core's by then.
        std::string        inner = main[2];
        uint32_t           nested = 0;
        g_loginFiles[main[1]] = [&] {
            const char* one = inner.c_str();
            CHECK(As("served-c", [&] { CHECK(ui->LoadFiles(&one, 1, "Two", &nested) == WXL_OK); }));
            Error(nullptr, "stops");
            return true;
        };
        g_loginFiles[main[2]] = [&] { return inner.assign(inner.size(), '?'), false; };
        g_loginLoaded.clear();
        CHECK(As("served-b", [&] { CHECK(ui->LoadFiles(main, 2, "One", &failed) == WXL_OK && failed == 1 && nested == 1); }));
        CHECK(g_loginLoaded == All(std::string(main[0]) + "|One", std::string(main[1]) + "|One", std::string(main[2]) + "|Two") && g_whoRuns() == 0);
        g_loginFiles.erase(main[1]);

        // ---- which ones: not read, by name; of those read, by the error, or by name when there is no other ----
        const std::string  unread = "interface:   not there, or not to be read: ", stopped = "interface:   stopped on a script error: ";
        const char* const  many[] = { "Interface\\Try\\Good.lua", "Interface\\Try\\Gone.lua", "Interface\\Try\\Bad.xml", "Interface\\Try\\Good.xml", "Interface\\Try\\Stops.lua",
                                      "Interface\\Try\\Gone.xml" };
        const char* const  stops = "Interface\\Try\\Stops.lua";
        for (const char* const name : { many[0], many[3] }) g_loginFiles[name] = [] { return true; };
        g_loginFiles[many[2]] = [] { return false; };
        g_loginFiles[stops]   = [&] { // one inside another names its own
            const char* const inside = "Interface\\Try\\Inside.lua";
            CHECK(As("served-a", [&] { CHECK(ui->LoadFiles(&inside, 1, nullptr, nullptr) == WXL_OK); }));
            return Error(nullptr, "stops"), true;
        };
        const auto loads = [&](const char* const* list, uint32_t count) {
            uint32_t left = 0;
            CHECK(As("served-b", [&] { CHECK(ui->LoadFiles(list, count, "One", &left) == WXL_OK); }));
            CHECK(!g_onParsed && !g_onSource); // the client tells nobody when none is loading
            return left;
        };
        const std::string other  = "interface:   1 stopped on a script error, which names its file";
        const Times       before = Count(unread), others = Count(other);
        CHECK(loads(many, 6) == 4 && Count(unread) == before + 4 && Logged("interface: 4 of the 6 file(s) 'served-b' loads did not load"));
        for (const char* const name : { many[1], many[2], many[5], "Interface\\Try\\Inside.lua" }) CHECK(Count(unread + name) == 1);
        CHECK(!Logged(unread + stops) && !Logged(stopped + stops) && Count(other) == others + 1);
        CHECK(Logged("interface: 1 of the 1 file(s) 'served-a' loads did not load"));
        CHECK(loads(&stops, 1) == 1 && Count(stopped + stops) == 1);
        const Times  lines = Count("did not load");
        CHECK(loads(many, 1) == 0 && Count("did not load") == lines);
        // An extension that hears the files hears those of a load, and still does after it.
        const auto* const words = Found<WXL_XmlApi>(WXL_XML_API_NAME);
        static bool       s_notes = true; // for the loads just below
        CHECK(words && As("served-b", [&] {
            CHECK(words->OnFile([](WXL_XmlFile*) { if (s_notes) g_told.push_back("file"); }, nullptr) == WXL_OK);
            CHECK(words->OnSource([](WXL_XmlSource*) { if (s_notes) g_told.push_back("source"); }, nullptr) == WXL_OK);
        }));
        uint32_t wrong = 0;
        CHECK(As("served-b", [&] { CHECK(ui->LoadFiles(many, 4, nullptr, &wrong) == WXL_OK); }) && wrong == 2 && Told() == All("source", "file"));
        CHECK(g_onParsed && g_onSource && Count(unread + many[1]) == 2);
        s_notes = false;
        const std::vector<const char*> gone(40, many[1]);
        CHECK(As("served-b", [&] { CHECK(ui->LoadFiles(gone.data(), 40, "One", &wrong) == WXL_OK); }) && wrong == 40 && Logged("interface:   and 8 more") && Count(unread + many[1]) == 34);

        // ---- the end of the screens: each is told, whatever the one before did ----
        Heard a{ "a", nullptr }, b{ "b", nullptr }, c{ "c", nullptr }, d{ "d", nullptr };
        for (const auto& [who, heard] : { std::pair("served-a", &a), std::pair("served-c", &c), std::pair("served-b", &b) })
            CHECK(As(who, [&, heard = heard] { CHECK(ui->OnClose(WXL_INTERFACE_GLUE, &OnClosing, heard) == WXL_OK); }));
        for (const uint32_t where : { 0u, 2u, 3u, 4u, 8u }) CHECK(ui->OnClose(where, &OnClosing, &a) == WXL_E_INVALID_ARGUMENT);
        CHECK(ui->OnClose(WXL_INTERFACE_GLUE, nullptr, &a) == WXL_E_INVALID_ARGUMENT);
        CHECK(OnThread([&] { CHECK(ui->OnClose(WXL_INTERFACE_GLUE, &OnClosing, &a) == WXL_E_DENIED); }));
        a.does = [&] { // no load there, one more is added, and a taint and a script error are left
            CHECK(ui->LoadFiles(main, 1, nullptr, nullptr) == WXL_E_DENIED && ui->OnClose(WXL_INTERFACE_GLUE, &OnClosing, &d) == WXL_OK);
            g_taint = "Addon";
            Error(nullptr, "from the notice");
        };
        c.does = [] { *g_absent = 1; };
        BuildInterface(1, { "SHOW" }, kGlueToc);
        CHECK(Told() == All("a1 clean", "c1 clean", "b1 clean") && g_whoRuns() == 0 && !g_taint);
        CHECK(Logged("WXL_InterfaceCloseFn: 'served-a' let a script error out: Test.lua:7: from the notice"));
        CHECK(Logged("extensions: 'served-c' is disabled: an access violation") && Logged("1 interface close handlers") && !Logged("'served-b' is disabled"));
        a.does = nullptr;
        BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc");
        CHECK(Told() == All("a1 clean", "b1 clean", "d1 clean"));
        CHECK(ui->LoadFiles(main, 1, nullptr, nullptr) == WXL_E_DENIED); // in the game, for a client that loads none there
        // For one that does, nothing here is against it: from the notice of the load, after a reload too, with a name and without.
        Asking inGame{ ui, main, {} };
        CHECK(As("served-b", [&] {
            CHECK(ui->OnLoad(WXL_INTERFACE_GAME, [](void* user, const WXL_InterfaceLoad* load) {
                auto&    asks = *static_cast<Asking*>(user);
                uint32_t left = 0;
                for (const char* const addon : { static_cast<const char*>(nullptr), "One" })
                    asks.said.push_back(asks.ui->LoadFiles(asks.files, 1, addon, &left) * 1000 + int(load->when * 10 + left));
            }, &inGame) == WXL_OK);
        }));
        g_gameLoads = true;
        for (int load = 0; load < 2; ++load)
        {
            g_loginLoaded.clear(), inGame.said.clear();
            BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc");
            CHECK(inGame.said == std::vector<int>({ WXL_E_DENIED * 1000 + 10, WXL_E_DENIED * 1000 + 10, 20, 20 }));
            CHECK(g_loginLoaded == All(std::string(main[0]) + "|-", std::string(main[0]) + "|One"));
            CHECK(ui->LoadFiles(main, 1, "One", nullptr) == WXL_OK);
        }
        g_gameLoads = false;
        BuildInterface(1, { "SHOW" }, kGlueToc);
        CHECK(Told().empty());

        // ---- the mouse ----
        const uint64_t frame = MakeWidget("Under", "Frame");
        CHECK(script->MouseFocus() == 0);
        g_mouseOn = frame;
        CHECK(script->MouseFocus() == frame && script->WidgetShown(script->MouseFocus()));

        // ---- the end: with the screens there, nothing is told and nothing stays with the client ----
        g_stage(3);
        CHECK(Told().empty() && !g_loginClosing && g_loginTooltip == 0 && Logged("extensions: 6 unloaded"));
        const int asked = g_mouseAsked;
        PoisonTables();
        CHECK(ui->LoadFiles(main, 1, nullptr, nullptr) == WXL_E_DENIED && script->MouseFocus() == 0 && g_mouseAsked == asked &&
              files->List("Interface", note, &names) == WXL_E_NOT_FOUND);
        g_stop();
        CHECK(g_trapped == 0 && g_wrongUses == 0 && FreeLibrary(g_dll));
    }

    /// A client from before these functions: each service is there and its table ends before them. Without `all`, the "widgets"
    /// table alone is of before: half of what wxl.script has is none of it.
    void LoginOlder(bool all)
    {
        const auto cut = [](auto& table, size_t size) {
            table.struct_size = uint32_t(size);
            void (*const trap)() = &Trap;
            for (size_t at = size; at < sizeof table; at += sizeof trap) std::memcpy(reinterpret_cast<char*>(&table) + at, &trap, sizeof trap);
        };
        cut(g_widgets, offsetof(ext_widgets_api, mouse_focus));
        if (all) cut(g_interface, offsetof(ext_interface_api, load_files)), cut(g_files, offsetof(ext_files_api, list));
        StageServed("served-a");
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        const auto* const ui     = Found<WXL_InterfaceApi>(WXL_INTERFACE_API_NAME);
        const auto* const files  = Found<WXL_FilesApi>(WXL_FILES_API_NAME);
        const auto* const script = Found<WXL_ScriptApi>(WXL_SCRIPT_API_NAME);
        CHECK(ui && files && script && !Logged("is not published"));
        if (!ui || !files || !script) return;
        CHECK(ui->structSize == (all ? offsetof(WXL_InterfaceApi, LoadFiles) : sizeof *ui) && !ui->LoadFiles == all && !ui->OnClose == all);
        CHECK(files->structSize == (all ? offsetof(WXL_FilesApi, List) : sizeof *files) && !files->List == all && !files->ReadArchived == all);
        CHECK(script->structSize == offsetof(WXL_ScriptApi, MouseFocus) && !script->MouseFocus && !script->LoginTooltip);
        BuildInterface(1, { "SHOW" }, kGlueToc);
        Frames(2);
        BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc");
        g_stage(3);
        PoisonTables();
        g_stop();
        CHECK(g_trapped == 0 && g_tooltipSets == 0 && FreeLibrary(g_dll));
    }
}
