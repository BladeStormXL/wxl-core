// SPDX-License-Identifier: GPL-3.0-or-later
// Modes of the stand-in for a 64-bit client (ClientStandIn.cpp, which includes this file once, after ClientSounds.hpp): the addons an
// extension answers for, and the files it loads for them.

#pragma once

#include "wxl/abi/Addons.h"

namespace
{
    // ---- the client's side: one source, asked as the client's own code, and the only place where a taint set aside may load files ----

    ext_addon_source         g_source{};
    int                      g_sourceSets = 0, g_sourceErrors = 0;
    std::vector<std::string> g_loadingAddons, g_askingAddons; ///< by `load`, and by `state`
    bool g_olderAddons = false; ///< a client that does not ask for the state while `load` runs, and asks it again from inside

    ext_addons_api g_addonsApi = {
        sizeof(ext_addons_api), 1,
        [](const ext_addon_source* source) {
            if (source && source->struct_size < sizeof *source) return 0;
            return ++g_sourceSets, g_source = source ? *source : ext_addon_source{}, 1;
        },
    };

    /// Calls a function of the source: the taint set aside, a script error that leaves it caught. `loads`: files may be loaded inside.
    int AskSource(bool loads, std::function<int()> ask)
    {
        struct Asking
        {
            std::function<int()>* ask;
            bool                  loads;
            int                   said;
        } asking{ &ask, loads, 0 };
        const char* const found = std::exchange(g_taint, nullptr);
        const int         aside = std::exchange(g_aside, g_aside || found ? 1 : 0);
        ++g_untold;
        const auto inside = [](void*, void* user) {
            auto* const a = static_cast<Asking*>(user);
            if (a->loads && g_aside) g_aside = 2;
            a->said = (*a->ask)();
            return 0;
        };
        if (Protect(&g_state, 0, inside, &asking) < 0) g.stack.pop_back(), ++g_sourceErrors, asking.said = 0;
        --g_untold;
        g_aside = aside, g_taint = found;
        return asking.said;
    }
    bool ListLeavesOut(const char* name) { return g_source.owns && AskSource(false, [=] { return g_source.owns(name); }); }
    int  AddonState(const char* name)
    {
        const auto holds = [name](const auto& names)
        { return std::ranges::any_of(names, [name](const auto& one) { return !_stricmp(one.c_str(), name); }); };
        const bool loading = holds(g_loadingAddons);
        if (!g_source.state) return 0;
        if (g_olderAddons) return loading ? 2 : AskSource(false, [=] { return g_source.state(name); });
        if (holds(g_askingAddons)) return loading ? 2 : 1;
        g_askingAddons.push_back(name);
        const int said = AskSource(false, [=] { return g_source.state(name); });
        g_askingAddons.pop_back();
        return !loading ? said : said == 3 ? 3 : 2;
    }
    /// "" when it can be loaded, else the two reasons.
    std::string AddonRefusal(const char* name, int demand)
    {
        if (!AddonState(name)) return "0 0";
        uint32_t   reason = 0, dependency = 0;
        const bool yes = AskSource(false, [&] { return g_source.loadable(name, demand, &reason, &dependency); });
        return yes ? "" : std::to_string(reason) + " " + std::to_string(dependency);
    }
    /// LoadAddOn of a script, and a dependency.
    bool LoadAddOn(const char* name)
    {
        if (AddonState(name) >= 2) return true;
        if (!AddonRefusal(name, 1).empty()) return false;
        g_loadingAddons.push_back(name);
        const bool loaded = AskSource(true, [=] { return g_source.load(name); }) != 0;
        g_loadingAddons.pop_back();
        return loaded;
    }
    std::string AddonLine(const char* name, const char* key)
    {
        std::string text = "(none)";
        AskSource(false, [&] {
            const char* const said = g_source.metadata(name, key);
            return said ? text = said, 1 : 0;
        });
        return text;
    }

    // ---- an extension's side ----

    struct AddonHeard
    {
        std::string                             who;
        uint32_t                                state = WXL_ADDON_NOT_LOADED;
        std::function<uint32_t()>               asked;    ///< the state, when set
        std::function<int(uint32_t*, uint32_t*)> loadable; ///< yes, when not set
        std::function<int(const char*)>         load;
        std::function<const char*(const char*)> line;
        std::vector<std::string>                told; ///< each question, with the name it came with
    };

    const WXL_AddonAnswers kAnswers = {
        sizeof(WXL_AddonAnswers), 0,
        [](void* user, const char* name) -> uint32_t {
            auto& heard = *static_cast<AddonHeard*>(user);
            heard.told.push_back(std::string("state ") + name + (g_taint ? g_taint : ""));
            return heard.asked ? heard.asked() : heard.state;
        },
        [](void* user, const char* name, int demand, uint32_t* reason, uint32_t* dependency) -> int {
            auto& heard = *static_cast<AddonHeard*>(user);
            heard.told.push_back(std::string("loadable ") + name + (demand ? " asked" : ""));
            return heard.loadable ? heard.loadable(reason, dependency) : 1;
        },
        [](void* user, const char* name) -> int {
            auto& heard = *static_cast<AddonHeard*>(user);
            heard.told.push_back(std::string("load ") + name);
            return heard.load(name);
        },
        [](void* user, const char* name, const char* key) -> const char* {
            auto& heard = *static_cast<AddonHeard*>(user);
            heard.told.push_back(std::string("line ") + name + " " + key);
            return heard.line(key);
        },
    };

    void AddonsServed(bool older)
    {
        g_olderAddons = older;
        Serve("addons", g_addonsApi);
        g_strictLoads = g_gameLoads = true;
        for (const char* name : { "served-a", "served-b", "served-c", "served-d", "served-e", "served-f" }) StageServed(name);
        CHECK(g_start(&g_api) == 1 && !Logged("host: no wxl.addons"));
        const auto* const found = Found<WXL_AddonsApi>(WXL_ADDONS_API_NAME);
        CHECK(found && found->structSize == sizeof *found && found->apiVersion == 1);
        if (!found) return;
        const WXL_AddonsApi& api = *found;
        static const auto*   ui  = Found<WXL_InterfaceApi>(WXL_INTERFACE_API_NAME);
        const auto* const    script = Found<WXL_ScriptApi>(WXL_SCRIPT_API_NAME);
        g_whoRuns                   = Export<uint32_t (*)()>("served-a", "Test_Self");
        g_stage(1);
        g_stage(2);
        const auto ask = [&](const char* who, auto&& call) {
            int said = -1;
            CHECK(As(who, [&] { said = call(); }));
            return said;
        };
        const auto add = [&](const char* who, const char* name, AddonHeard& heard)
        { return ask(who, [&] { return api.Add(name, &kAnswers, &heard); }); };
        const auto kill = [&](const char* who) {
            CHECK(!As(who, [] { *g_absent = 1; }));
            return LineWith(std::string("extensions: '") + who + "' is disabled");
        };

        // ---- nothing is asked of a client whose extensions have no addon ----
        Frames(2);
        CHECK(g_sourceSets == 0 && !ListLeavesOut("Mine"));

        // ---- the names: of the first, in any case ----
        AddonHeard a{ "a" }, b{ "b" }, e{ "e" };
        CHECK(add("served-a", "Mine", a) == WXL_OK && g_sourceSets == 1 && g_source.struct_size == 48);
        CHECK(add("served-b", "MINE", b) == WXL_E_DENIED && Logged("addons: 'served-b' does not get the name MINE: 'served-a' has it"));
        CHECK(add("served-b", "Other", b) == WXL_OK && add("served-a", "Second", a) == WXL_OK && add("served-e", "Third", e) == WXL_OK &&
              g_sourceSets == 1);
        {
            WXL_AddonAnswers small = kAnswers;
            small.structSize -= 1;
            const std::string longest(127, 'n'), longer(128, 'n');
            CHECK(ask("served-a", [&] { return api.Add("Small", &small, &a); }) == WXL_E_INVALID_ARGUMENT &&
                  ask("served-a", [&] { return api.Add("None", nullptr, &a); }) == WXL_E_INVALID_ARGUMENT);
            for (const char* const wrong : { static_cast<const char*>(nullptr), "", "a\\b", "a/b", "a:b", longer.c_str() })
                CHECK(add("served-a", wrong, a) == WXL_E_INVALID_ARGUMENT);
            CHECK(add("served-a", longest.c_str(), a) == WXL_OK && ListLeavesOut(longest.c_str()) && !ListLeavesOut(longer.c_str()));
            CHECK(ask("served-a", [&] { return api.Remove(longest.c_str()); }) == WXL_OK && !ListLeavesOut(longest.c_str()));
            CHECK(ask("served-a", [&] { return api.Remove("Other"); }) == WXL_E_NOT_FOUND &&
                  ask("served-a", [&] { return api.Remove(nullptr); }) == WXL_E_INVALID_ARGUMENT);
            CHECK(OnThread([&] { CHECK(api.Add("Late", &kAnswers, &a) == WXL_E_DENIED && api.Remove("Mine") == WXL_E_DENIED); }));
            CHECK(!As("served-f", [&] { api.Add(reinterpret_cast<const char*>(uintptr_t(16)), &kAnswers, &a); }));
        }
        CHECK(ListLeavesOut("mine") && ListLeavesOut("OTHER") && ListLeavesOut("Second") && !ListLeavesOut("Mine2") && !ListLeavesOut("") &&
              a.told.empty());
        BuildInterface(1, { "SHOW" }, kGlueToc);
        BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc");

        // ---- what is asked: of the one that has the name, as the client's own code, with the name as it was added ----
        g_taint = "Player";
        CHECK(AddonState("mine") == 1 && a.told == All("state Mine") && b.told.empty() && AddonState("nobody") == 0 &&
              std::string(g_taint) == "Player");
        g_taint = nullptr;
        a.told.clear();
        a.loadable = [](uint32_t* reason, uint32_t*) { return *reason = WXL_ADDON_DISABLED, 0; };
        b.loadable = [](uint32_t*, uint32_t* dependency) { return *dependency = WXL_ADDON_MISSING, 0; };
        CHECK(AddonRefusal("mine", 0) == "2 0" && AddonRefusal("second", 1) == "2 0" && AddonRefusal("other", 1) == "0 1" &&
              AddonRefusal("third", 1).empty());
        CHECK(a.told == All("state Mine", "loadable Mine", "state Second", "loadable Second asked") && !LoadAddOn("mine"));
        a.loadable = nullptr, b.loadable = nullptr;
        a.line = [](const char* key) { return std::strcmp(key, "Title") ? nullptr : "The first"; };
        CHECK(AddonLine("MINE", "Title") == "The first" && AddonLine("mine", "Notes") == "(none)" &&
              AddonLine("nobody", "Title") == "(none)");
        a.asked = [] { return 9u; };
        CHECK(AddonState("mine") == 0);
        a.asked = nullptr;
        // Without functions: there, and nothing more.
        {
            WXL_AddonAnswers bare{};
            bare.structSize = sizeof bare;
            CHECK(ask("served-a", [&] { return api.Add("Bare", &bare, nullptr); }) == WXL_OK && AddonState("bare") == 1 &&
                  AddonRefusal("bare", 1).empty() && !LoadAddOn("bare") && AddonLine("bare", "Title") == "(none)");
        }
        // One that has the client ask it the same again, by itself or through another: it is not asked there, which ends it. That it can be
        // loaded is what the client answers for a circle. Another question is answered.
        for (int twice = 0; twice < 2; ++twice)
        {
            uint32_t    state = 9;
            std::string first, second, own, other;
            a.asked = [&] { return state = AddonState("MINE"), 1u; };
            CHECK(AddonState("mine") == 1 && state == (older ? 0u : 1u)); // now the client answers that one by itself
            a.asked    = nullptr;
            a.loadable = [&](uint32_t*, uint32_t*) { return first = AddonRefusal("Other", 1), 1; };
            b.loadable = [&](uint32_t*, uint32_t*) { return second = AddonRefusal("mine", 1), 1; };
            CHECK(AddonRefusal("mine", 1).empty() && first.empty() && second.empty());
            a.loadable = nullptr, b.loadable = nullptr;
            const auto line = a.line;
            a.line          = [&](const char* key) {
                if (!std::strcmp(key, "Notes")) return "The notes";
                return own = AddonLine("Mine", "TITLE"), other = AddonLine("mine", "Notes"), "The first";
            };
            CHECK(AddonLine("mine", "Title") == "The first" && own == "(none)" && other == "The notes");
            a.line = line;
        }
        CHECK(Count("what the client is asking it: it is not asked again there") == (older ? 3 : 2) &&
              Logged("addons: 'served-a' asks the client about Mine, in WXL_AddonAnswers::Loadable, what"));
        // A script error of one ends there; a fault stops its extension alone, whose names are unknown at once and free.
        b.asked    = [] { return Error(nullptr, "from the state"), 3u; };
        b.loadable = [](uint32_t* reason, uint32_t*) { return *reason = WXL_ADDON_BANNED, Error(nullptr, "from the answer"), 1; };
        CHECK(AddonState("other") == 0 && Logged("WXL_AddonAnswers::State: 'served-b' let a script error out: Test.lua:7: from the state"));
        b.asked = nullptr;
        CHECK(AddonRefusal("other", 1) == "0 0" && g_sourceErrors == 0);
        b.loadable = nullptr;
        b.line     = [](const char*) { return reinterpret_cast<const char*>(uintptr_t(16)); };
        CHECK(AddonLine("other", "Title") == "(none)");
        CHECK(Has(LineWith("extensions: 'served-b' is disabled"), "in WXL_AddonAnswers::Metadata") &&
              Has(LineWith("extensions: 'served-b' is disabled"), "1 addons"));
        CHECK(!AddonState("other") && !ListLeavesOut("other") && !LoadAddOn("other") && AddonState("mine") == 1);
        AddonHeard c{ "c" };
        CHECK(add("served-c", "other", c) == WXL_OK && AddonState("Other") == 1 && c.told == All("state other"));

        // ---- the files: directly inside Load, whoever asks, and nowhere else ----
        static const char* const file = "Interface\\AddOns\\Mine\\Main.lua";
        const auto               load = [] { return ui->LoadFiles(&file, 1, "Mine", nullptr); };
        std::vector<int>         inFile, inLoad;
        g_loginFiles[file] = [&] {
            inFile.push_back(load());
            return true;
        };
        static WXL_KeptFunction kept = 0;
        static const auto*      sapi = script;
        CHECK(ask("served-a",
                  [&] { return script->AddFunction("Try_Keep", [](WXL_ScriptCall* call) { kept = sapi->Function(call, 1); }); }) == WXL_OK);
        std::function<void()> does;
        CHECK(!Call("Try_Keep", { FunctionValue([&](const std::vector<Value>&) { return does(), true; }) }).raised && kept);
        a.load = [&](const char*) {
            inLoad.push_back(load());
            does = [&] { inLoad.push_back(load()); };
            CHECK(script->FunctionCallOwn(kept, nullptr, 0) == 1); // not what a script calls, nor in the core's own as_own
            inLoad.push_back(load());
            a.state = WXL_ADDON_LOADED;
            return 1;
        };
        // An addon of the player asks: its own calls are refused before and after.
        g_loginLoaded.clear();
        g_taint = "Player";
        CHECK(load() == WXL_E_DENIED && LoadAddOn("Mine") && std::string(g_taint) == "Player" && load() == WXL_E_DENIED &&
              LoadAddOn("mine"));
        g_taint = nullptr;
        CHECK(inLoad == std::vector<int>({ WXL_OK, WXL_E_DENIED, WXL_OK }) && inFile == std::vector<int>({ WXL_E_DENIED, WXL_E_DENIED }));
        CHECK(g_loginLoaded == All(std::string(file) + "|Mine", std::string(file) + "|Mine") && AddonState("mine") == 3 &&
              g_whoRuns() == 0);
        // The same when a function called as the client's own led to it for that addon: Load may, what is around it may not.
        a.load = [&](const char*) { return inLoad.push_back(load()), 1; };
        a.state = WXL_ADDON_NOT_LOADED, inLoad.clear(), inFile.clear();
        does    = [&] {
            inLoad.push_back(load());
            CHECK(LoadAddOn("Mine"));
            inLoad.push_back(load());
        };
        g_taint = "Player";
        CHECK(As("served-a", [&] { CHECK(script->FunctionCallOwn(kept, nullptr, 0) == 1); }));
        g_taint = nullptr;
        CHECK(inLoad == std::vector<int>({ WXL_E_DENIED, WXL_OK, WXL_E_DENIED }) && inFile == std::vector<int>({ WXL_E_DENIED }));
        // The client's own code asks: nothing is refused, in the file either.
        g_loginFiles[file] = [] { return true; };
        inLoad.clear();
        CHECK(LoadAddOn("Mine") && inLoad == std::vector<int>({ WXL_OK }) && load() == WXL_OK);

        // ---- a client that asks for the state meanwhile hears what the extension says, once ----
        {
            const auto     asked = a.asked;
            const auto     loads = a.load;
            const uint32_t state = std::exchange(a.state, WXL_ADDON_NOT_LOADED);
            const auto     now   = [] { return AskSource(false, [] { return g_source.state("mine"); }); };
            int            inside = -1, again = -1;
            a.asked = [&] { return again = now(), a.state; };
            a.load  = [&](const char*) {
                a.state = WXL_ADDON_LOADING, a.told.clear(), inside = now(), a.state = WXL_ADDON_LOADED;
                return 1;
            };
            CHECK(LoadAddOn("Mine") && inside == WXL_ADDON_LOADING && again == WXL_ADDON_UNKNOWN && a.told == All("state Mine"));
            // The scripts have it loaded as soon as it says so, and loading for any other answer; before, until Load returns.
            std::vector<int> seen;
            a.asked = nullptr, a.state = WXL_ADDON_NOT_LOADED;
            a.load  = [&](const char*) {
                seen.push_back(AddonState("Mine")), a.state = WXL_ADDON_LOADED, seen.push_back(AddonState("mine"));
                return 1;
            };
            CHECK(LoadAddOn("Mine") && seen == std::vector<int>({ 2, older ? 2 : 3 }) && AddonState("mine") == 3);
            // One that fails, or lets an error out, and has not said that it is loaded is not.
            a.state = WXL_ADDON_NOT_LOADED;
            a.load  = [&](const char*) { return seen.push_back(AddonState("Mine")), 0; };
            CHECK(!LoadAddOn("Mine") && seen.back() == 2 && AddonState("mine") == 1);
            a.asked = asked, a.load = loads, a.state = state;
        }

        // ---- one that needs another, of another extension, and one that asks for itself ----
        c.load = [&](const char*) {
            CHECK(AddonState("other") == 2 && LoadAddOn("other") && LoadAddOn("mine"));
            return inLoad.push_back(load()), 1;
        };
        inLoad.clear();
        g_taint = "Player";
        CHECK(LoadAddOn("other"));
        g_taint = nullptr;
        CHECK(inLoad == std::vector<int>({ WXL_OK, WXL_OK }));

        // ---- a script error out of Load: refused, told once, and nobody's code runs after it ----
        a.load = [&](const char*) { return Error(nullptr, "from the load"), 1; };
        CHECK(!LoadAddOn("mine") && g_sourceErrors == 1);
        Frames(2);
        CHECK(g_whoRuns() == 0 && Count("addons: the Load of an addon of 'served-a' let a script error out") == 1);

        // ---- the same further out: who led there goes on as itself, and its clean run still loads no file for an addon ----
        {
            static WXL_KeptFunction theirs = 0;
            CHECK(ask("served-e", [&] {
                      return script->AddFunction("Try_KeepTheirs", [](WXL_ScriptCall* call) { theirs = sapi->Function(call, 1); });
                  }) == WXL_OK);
            CHECK(!Call("Try_KeepTheirs", { FunctionValue([&](const std::vector<Value>&) { return does(), true; }) }).raised && theirs);
            uint32_t before = 0, after = 0;
            does = [&] { CHECK(!LoadAddOn("Mine")); };
            CHECK(As("served-e", [&] {
                before = g_whoRuns();
                CHECK(script->FunctionCall(theirs, nullptr, 0) == 1);
                after = g_whoRuns();
                CHECK(api.Add("Mine", &kAnswers, &a) == WXL_E_DENIED);
            }));
            CHECK(before && after == before);
            std::vector<int> said;
            does    = [&] { said.push_back(load()), said.push_back(LoadAddOn("Mine") ? 77 : 0), said.push_back(load()); };
            g_taint = "Player";
            CHECK(As("served-e", [&] { CHECK(script->FunctionCallOwn(theirs, nullptr, 0) == 1 && g_whoRuns() == before); }));
            CHECK(g_taint && load() == WXL_E_DENIED);
            g_taint = nullptr;
            CHECK(said == std::vector<int>({ WXL_E_DENIED, 0, WXL_E_DENIED }));
            Frames(1);
        }

        // ---- a reload in the middle of Load ----
        a.load = [&](const char*) { return BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc"), load() == WXL_OK ? 1 : 0; };
        CHECK(LoadAddOn("mine") && AddonState("mine") == 1);

        // ---- the end of an extension, in its own Load ----
        c.load = [&](const char*) { return *g_absent = 1, 1; };
        CHECK(!LoadAddOn("other") && Has(LineWith("extensions: 'served-c' is disabled"), "in WXL_AddonAnswers::Load") &&
              !AddonState("other") && AddonState("mine") == 1);
        CHECK(g_whoRuns() == 0);

        // ---- no name left: the client is asked for nothing more ----
        CHECK(Has(kill("served-a"), "3 addons") && !AddonState("mine") && g_sourceSets == 1 &&
              ask("served-e", [&] { return api.Remove("THIRD"); }) == WXL_OK);
        Frames(2);
        CHECK(g_sourceSets == 2 && !g_source.owns);
        CHECK(add("served-e", "Mine", e) == WXL_OK && g_sourceSets == 3 && AddonState("mine") == 1);

        g_stage(3);
        CHECK(!g_source.owns);
        PoisonTables();
        CHECK(api.Add("After", &kAnswers, &e) == WXL_E_DENIED && api.Remove("Mine") == WXL_E_DENIED);
        g_stop();
        CHECK(g_trapped == 0 && g_wrongUses == 0 && FreeLibrary(g_dll));
    }

    /// A client without the table: no service, one line that is no warning.
    void AddonsNone()
    {
        StageServed("served-a");
        CHECK(g_start(&g_api) == 1 && !Found<WXL_AddonsApi>(WXL_ADDONS_API_NAME));
        CHECK(Count("host: no wxl.addons: the client lacks the \"addons\" table") == 1);
        g_stage(1);
        g_stage(2);
        BuildInterface(1, { "SHOW" }, kGlueToc);
        Frames(2);
        g_stage(3);
        PoisonTables();
        g_stop();
        CHECK(g_sourceSets == 0 && g_trapped == 0 && FreeLibrary(g_dll));
    }
}
