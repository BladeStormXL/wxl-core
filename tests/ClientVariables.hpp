// SPDX-License-Identifier: GPL-3.0-or-later
// Modes of the stand-in for a 64-bit client (ClientStandIn.cpp, which includes this file once, after ClientCharacters.hpp): settings
// kept among the client's own.

#pragma once

#include "wxl/abi/Variables.h"

namespace
{
    // ---- the client's side ----

    struct Variable
    {
        std::string value, base;
        uint32_t    scope   = 0; ///< 0: one of the client's own
        bool        telling = false;
    };
    std::map<std::string, Variable> g_vars;
    void (*g_varFn)(const char*, const char*, uint32_t) = nullptr;
    int  g_varSets = 0, g_varAsked = 0; ///< functions given, and calls that reached the client
    bool g_varsRead = false;            ///< the file of the machine

    // Any setting: those that changed since the last frame, in order, with the value of before.
    void (*g_anyFn)(const char*, const char*) = nullptr;
    int                                              g_anySets = 0;
    std::vector<std::pair<std::string, std::string>> g_noted;
    int SetAnyChanged(void (*fn)(const char*, const char*)) { return ++g_anySets, g_noted.clear(), g_anyFn = fn, 1; }
    /// A frame of the client: what changed before it, then the DLL's own.
    void VariablesFrame()
    {
        for (size_t left = g_noted.size(); left && g_anyFn; --left)
        {
            const auto [name, before] = g_noted.front();
            g_noted.erase(g_noted.begin());
            std::string told[] = { name, g_vars[name].value };
            if (told[1] == before) continue;
            ByClient([&] { g_anyFn(told[0].c_str(), told[1].c_str()); });
            for (std::string& text : told) std::fill(text.begin(), text.end(), '?');
        }
        g_frame();
    }

    void Change(const std::string& name, const std::string& value, uint32_t why)
    {
        Variable& variable = g_vars[name];
        if (g_anyFn && why == WXL_VARIABLE_SET && std::none_of(g_noted.begin(), g_noted.end(), [&](const auto& one) { return one.first == name; }))
            g_noted.emplace_back(name, variable.value);
        if (std::exchange(variable.value, value) == value || !g_varFn || !variable.scope) return;
        // What is told is wiped once it has been.
        std::string told[] = { name, value };
        variable.telling   = true;
        ByClient([&] { g_varFn(told[0].c_str(), told[1].c_str(), why); });
        variable.telling = false;
        for (std::string& text : told) std::fill(text.begin(), text.end(), '?');
    }

    ext_variables_api g_variablesApi = {
        sizeof(ext_variables_api), 1,
        [](const char* name, const char* value, uint32_t scope) {
            ++g_varAsked;
            if (const auto found = g_vars.find(name); found != g_vars.end()) return int(found->second.scope == scope && found->second.base == value);
            return g_vars[name] = Variable{ value, value, scope }, 1;
        },
        [](const char* name, char* out, uint32_t size) {
            ++g_varAsked;
            const auto        found = g_vars.find(name);
            const std::string value = found == g_vars.end() ? "" : found->second.value;
            if (out && size) out[value.copy(out, size - 1)] = 0;
            return uint32_t(value.size());
        },
        [](const char* name, const char* value) {
            ++g_varAsked;
            const auto found = g_vars.find(name);
            if (found == g_vars.end() || !found->second.scope || found->second.telling || !g_varsRead) return 0;
            return Change(name, value, 1), 1;
        },
        [](void (*fn)(const char*, const char*, uint32_t)) { return ++g_varSets, g_varFn = fn, 1; },
        &SetAnyChanged,
    };

    // ---- the extensions' side ----

    void __cdecl OnVariable(void* user, const char* name, const char* value, uint32_t why)
    {
        auto& heard = *static_cast<Heard*>(user);
        g_told.push_back(heard.name + " " + name + "=" + value + " " + std::to_string(why) + (g_taint ? g_taint : ""));
        if (heard.does) heard.does();
    }

    void __cdecl OnAnyVariable(void* user, const char* name, const char* value)
    {
        auto& heard = *static_cast<Heard*>(user);
        g_told.push_back(heard.name + " " + name + ":" + value + (g_taint ? g_taint : ""));
        if (heard.does) heard.does();
    }

    /// The changes of every setting, and a client from before them: the table then ends before that member, the rest is as it was.
    void VariablesAny(bool older)
    {
        Serve("variables", g_variablesApi);
        if (older) g_variablesApi.struct_size = offsetof(ext_variables_api, set_any_changed);
        for (const char* name : { "served-a", "served-b", "served-c", "served-d" }) StageServed(name);
        g_vars["clientOwn"] = Variable{ "1", "" };
        CHECK(g_start(&g_api) == 1 && !Logged("host: no wxl.variables"));
        const auto* const found = Found<WXL_VariablesApi>(WXL_VARIABLES_API_NAME);
        CHECK(found && found->structSize == (older ? offsetof(WXL_VariablesApi, OnAnyChange) : sizeof *found));
        if (!found) return;
        const WXL_VariablesApi& api = *found;
        g_whoRuns  = Export<uint32_t (*)()>("served-a", "Test_Self");
        g_varsRead = true;
        CHECK(api.Declare("tryOne", "1", WXL_VARIABLE_MACHINE) == WXL_OK);
        g_stage(1);
        g_stage(2);
        BuildInterface(1, { "SHOW" }, kGlueToc);
        Heard a{ "a", nullptr }, b{ "b", nullptr }, c{ "c", nullptr }, d{ "d", nullptr };
        if (older)
        {
            CHECK(api.OnAnyChange(&OnAnyVariable, &a) == WXL_E_UNSUPPORTED && api.OnChange(&OnVariable, &a) == WXL_OK);
            CHECK(api.Set("tryOne", "2") == WXL_OK && Told() == All("a tryOne=2 1"));
            Change("clientOwn", "2", WXL_VARIABLE_SET);
            VariablesFrame();
            CHECK(Told().empty());
        }
        else
        {
            CHECK(g_anySets == 0 && api.OnAnyChange(nullptr, &a) == WXL_E_INVALID_ARGUMENT);
            Change("clientOwn", "2", WXL_VARIABLE_SET);
            for (const auto& [who, heard] : { std::pair("served-a", &a), std::pair("served-c", &c), std::pair("served-b", &b) })
                CHECK(As(who, [&, heard = heard] { CHECK(api.OnAnyChange(&OnAnyVariable, heard) == WXL_OK); }));
            CHECK(g_anyFn && g_anySets == 1 && !g_varFn && g_varSets == 0);
            VariablesFrame();
            CHECK(Told().empty()); // of before
            // The client's own setting and a declared one, set by an extension: each once, to all, at the frame.
            Change("clientOwn", "3", WXL_VARIABLE_SET);
            CHECK(As("served-c", [&] { CHECK(api.Set("tryOne", "2") == WXL_OK && api.Set("tryOne", "3") == WXL_OK); }) && Told().empty());
            VariablesFrame();
            CHECK(Told() == All("a clientOwn:3", "c clientOwn:3", "b clientOwn:3", "a tryOne:3", "c tryOne:3", "b tryOne:3"));
            Change("clientOwn", "4", WXL_VARIABLE_READ);
            VariablesFrame();
            CHECK(Told().empty());
            // One that sets settings, its own included, and one that comes meanwhile: the frame after.
            a.does = [&] {
                a.does = nullptr;
                Change("clientOwn", "6", WXL_VARIABLE_SET);
                CHECK(api.Set("tryOne", "4") == WXL_OK && As("served-d", [&] { CHECK(api.OnAnyChange(&OnAnyVariable, &d) == WXL_OK); }));
            };
            Change("clientOwn", "5", WXL_VARIABLE_SET);
            VariablesFrame();
            CHECK(Told() == All("a clientOwn:5", "c clientOwn:5", "b clientOwn:5"));
            VariablesFrame();
            CHECK(Told() == All("a clientOwn:6", "c clientOwn:6", "b clientOwn:6", "d clientOwn:6", "a tryOne:4", "c tryOne:4", "b tryOne:4", "d tryOne:4"));
            VariablesFrame();
            CHECK(Told().empty());
            // A script error of one and a fault of another: the rest is told, clean.
            a.does = [] {
                g_taint = "Addon";
                Error(nullptr, "from any change");
            };
            c.does = [] { *g_absent = 1; };
            Change("clientOwn", "7", WXL_VARIABLE_SET);
            VariablesFrame();
            CHECK(Told() == All("a clientOwn:7", "c clientOwn:7", "b clientOwn:7", "d clientOwn:7") && g_whoRuns() == 0 && !g_taint);
            CHECK(Logged("WXL_AnyVariableFn: 'served-a' let a script error out: Test.lua:7: from any change"));
            CHECK(Logged("extensions: 'served-c' is disabled: an access violation") && Logged("1 listeners of any setting"));
            a.does = nullptr;
            CHECK(OnThread([&] { CHECK(api.OnAnyChange(&OnAnyVariable, &a) == WXL_E_DENIED); }) && Logged("variables: OnAnyChange called by"));
            // The ends: the last one leaves with a change still to tell, and the function goes from the frame.
            for (const char* who : { "served-a", "served-b" }) CHECK(!As(who, [] { *g_absent = 1; }));
            VariablesFrame();
            CHECK(g_anyFn && g_anySets == 1);
            Change("clientOwn", "8", WXL_VARIABLE_SET);
            CHECK(!As("served-d", [] { *g_absent = 1; }) && g_anyFn);
            VariablesFrame();
            CHECK(Told().empty() && !g_anyFn && g_anySets == 2);
            CHECK(api.OnAnyChange(&OnAnyVariable, &a) == WXL_OK && g_anyFn && g_anySets == 3);
        }
        g_stage(3);
        CHECK(!g_anyFn && !g_varFn && Told().empty());
        PoisonTables();
        CHECK(api.OnAnyChange(&OnAnyVariable, &a) == WXL_E_DENIED);
        g_stop();
        CHECK((!older || g_anySets == 0) && g_trapped == 0 && g_wrongUses == 0 && FreeLibrary(g_dll));
    }

    void Variables()
    {
        Serve("variables", g_variablesApi);
        for (const char* name : { "served-a", "served-b", "served-c", "served-d" }) StageServed(name);
        g_vars["clientOwn"] = Variable{ std::string(300, 'o'), "" };
        CHECK(g_start(&g_api) == 1 && g_asked["variables"] == 1 && !Logged("host: no wxl.variables"));
        const auto* const found = Found<WXL_VariablesApi>(WXL_VARIABLES_API_NAME);
        CHECK(found);
        if (!found) return;
        const WXL_VariablesApi& api = *found;
        CHECK(api.structSize == sizeof api && api.apiVersion == 1);
        g_whoRuns = Export<uint32_t (*)()>("served-a", "Test_Self");

        // ---- declared at the start, before the file of the machine is read ----
        const auto declare = [&](const char* who, const char* name, const char* value, uint32_t scope) {
            int said = -1;
            CHECK(As(who, [&] { said = api.Declare(name, value, scope); }));
            return said;
        };
        const std::string longest(63, 'n'), most(188, 'v');
        CHECK(declare("served-a", "tryOne", "1", WXL_VARIABLE_MACHINE) == WXL_OK && declare("served-b", "tryOne", "1", WXL_VARIABLE_MACHINE) == WXL_OK);
        CHECK(declare("served-b", "try.Two_2", "", WXL_VARIABLE_ACCOUNT) == WXL_OK && declare("served-b", longest.c_str(), most.c_str(), WXL_VARIABLE_CHARACTER) == WXL_OK);
        CHECK(g_vars["tryOne"].scope == 1 && g_vars["try.Two_2"].scope == 2 && g_vars[longest].scope == 3 && g_vars[longest].value == most);
        CHECK(declare("served-b", "tryOne", "2", WXL_VARIABLE_MACHINE) == WXL_E_DENIED && declare("served-b", "tryOne", "1", WXL_VARIABLE_ACCOUNT) == WXL_E_DENIED &&
              declare("served-b", "clientOwn", "", WXL_VARIABLE_MACHINE) == WXL_E_DENIED && api.Set("tryOne", "2") == WXL_E_DENIED);
        // What can never be one does not reach the client.
        const int         asked = std::exchange(g_varAsked, 0);
        const std::string over  = longest + "n", overBoth = most + "v";
        for (const char* const name : { "", "a b", "a-b", "a\"b", "\xC3\xA9", over.c_str(), static_cast<const char*>(nullptr) })
            CHECK(api.Declare(name, "1", WXL_VARIABLE_MACHINE) == WXL_E_INVALID_ARGUMENT && api.Set(name, "1") == WXL_E_INVALID_ARGUMENT);
        for (const char* const value : { "a\"b", "a\nb", "a\r", overBoth.c_str(), static_cast<const char*>(nullptr) })
            CHECK(api.Declare(longest.c_str(), value, WXL_VARIABLE_CHARACTER) == WXL_E_INVALID_ARGUMENT && api.Set(longest.c_str(), value) == WXL_E_INVALID_ARGUMENT);
        for (const uint32_t scope : { 0u, 4u }) CHECK(api.Declare("tryNone", "1", scope) == WXL_E_INVALID_ARGUMENT);
        CHECK(asked == 8 && g_varAsked == 0 && api.OnChange(nullptr, nullptr) == WXL_E_INVALID_ARGUMENT);

        // ---- read: of any setting, cut to the room there is ----
        char out[8] = "???????";
        CHECK(api.Get("clientOwn", nullptr, 0) == 300 && api.Get("clientOwn", out, 4) == 300 && !std::strcmp(out, "ooo") && out[4] == '?');
        CHECK(api.Get("clientOwn", out, 0) == 300 && out[0] == 'o' && api.Get("clientOwn", out, 1) == 300 && !out[0]);
        CHECK(api.Get("tryOne", out, 2) == 1 && !std::strcmp(out, "1") && api.Get("tryNone", out, 8) == 0 && !out[0]);
        out[0] = '?';
        CHECK(api.Get(nullptr, out, 8) == 0 && !out[0]);
        // A pointer that cannot be read is the extension's fault, not the client's.
        g_varAsked = 0;
        CHECK(!As("served-d", [&] { api.Declare("tryBad", reinterpret_cast<const char*>(uintptr_t(16)), 1); }) && g_varAsked == 0);
        CHECK(Logged("extensions: 'served-d' is disabled: an access violation"));

        // ---- told: each of all, whoever made the change ----
        g_stage(1);
        g_stage(2);
        BuildInterface(1, { "SHOW" }, kGlueToc);
        g_varsRead = true;
        Frames(2);
        CHECK(g_varSets == 0 && api.Set("tryOne", "2") == WXL_OK && g_vars["tryOne"].value == "2");
        Heard a{ "a", nullptr }, b{ "b", nullptr }, c{ "c", nullptr }, late{ "l", nullptr };
        for (const auto& [who, heard] : { std::pair("served-a", &a), std::pair("served-c", &c), std::pair("served-b", &b) })
            CHECK(As(who, [&, heard = heard] { CHECK(api.OnChange(&OnVariable, heard) == WXL_OK); }));
        CHECK(g_varFn && g_varSets == 1);
        CHECK(As("served-c", [&] { CHECK(api.Set("tryOne", "3") == WXL_OK && api.Set("tryOne", "3") == WXL_OK); })); // another one's, and once
        CHECK(Told() == All("a tryOne=3 1", "c tryOne=3 1", "b tryOne=3 1"));
        Change("try.Two_2", "x", WXL_VARIABLE_READ);
        Change("try.Two_2", "", WXL_VARIABLE_ENDED);
        CHECK(Told() == All("a try.Two_2=x 2", "c try.Two_2=x 2", "b try.Two_2=x 2", "a try.Two_2= 3", "c try.Two_2= 3", "b try.Two_2= 3"));
        // One sets another inside, declares one, and may not set the one being told; one that comes meanwhile hears the next change.
        a.does = [&] {
            a.does = nullptr;
            CHECK(api.Set("tryOne", "9") == WXL_E_DENIED && api.Set("try.Two_2", "y") == WXL_OK && api.Declare("tryNew", "0", WXL_VARIABLE_MACHINE) == WXL_OK);
            CHECK(As("served-b", [&] { CHECK(api.OnChange(&OnVariable, &late) == WXL_OK); }));
        };
        Change("tryOne", "4", WXL_VARIABLE_SET);
        CHECK(Told() == All("a tryOne=4 1", "a try.Two_2=y 1", "c try.Two_2=y 1", "b try.Two_2=y 1", "c tryOne=4 1", "b tryOne=4 1"));
        // A script error of one and a fault of another: the rest is told, clean.
        a.does = [] {
            g_taint = "Addon";
            Error(nullptr, "from the change");
        };
        c.does = [] { *g_absent = 1; };
        Change("tryNew", "1", WXL_VARIABLE_SET);
        CHECK(Told() == All("a tryNew=1 1", "c tryNew=1 1", "b tryNew=1 1", "l tryNew=1 1") && g_whoRuns() == 0 && !g_taint);
        CHECK(Logged("WXL_VariableFn: 'served-a' let a script error out: Test.lua:7: from the change"));
        CHECK(Logged("extensions: 'served-c' is disabled: an access violation") && Logged("1 setting listeners"));
        // The error is said once while the same handler goes on failing, and again once it has gone well.
        const char* const fails = "WXL_VariableFn: 'served-a' let a script error out";
        Change("tryNew", "2", WXL_VARIABLE_SET);
        Change("tryNew", "3", WXL_VARIABLE_SET);
        CHECK(Count(fails) == 1);
        const auto failing = std::exchange(a.does, nullptr);
        Change("tryNew", "4", WXL_VARIABLE_SET);
        a.does = failing;
        Change("tryNew", "5", WXL_VARIABLE_SET);
        CHECK(Count(fails) == 2 && Told().size() == 12 && !g_taint);
        a.does = nullptr;

        // ---- another thread ----
        g_varAsked = 0;
        out[0]     = '?';
        CHECK(OnThread([&] {
            CHECK(api.Declare("tryFar", "1", 1) == WXL_E_DENIED && api.Set("tryOne", "7") == WXL_E_DENIED && api.Get("tryOne", out, 8) == 0 && !out[0] &&
                  api.OnChange(&OnVariable, &a) == WXL_E_DENIED);
        }) && Count("off the main thread: refused") == 4 && g_varAsked == 0);

        // ---- the ends: the function goes from the frame, the settings stay ----
        CHECK(!As("served-a", [] { *g_absent = 1; }));
        Frames(1);
        CHECK(g_varFn && !As("served-b", [] { *g_absent = 1; }) && g_varFn && g_varSets == 1);
        Change("tryOne", "5", WXL_VARIABLE_SET);
        CHECK(Told().empty());
        Frames(2);
        CHECK(!g_varFn && g_varSets == 2 && g_vars.count("tryOne") && api.Set("tryOne", "6") == WXL_OK && Told().empty());
        CHECK(api.OnChange(&OnVariable, &a) == WXL_OK && g_varFn);
        g_stage(3);
        CHECK(!g_varFn && Told().empty());
        PoisonTables();
        CHECK(api.Declare("tryOne", "1", 1) == WXL_E_DENIED && api.Get("tryOne", out, 8) == 0 && api.Set("tryOne", "1") == WXL_E_DENIED &&
              api.OnChange(&OnVariable, &a) == WXL_E_DENIED);
        g_stop();
        CHECK(g_trapped == 0 && g_wrongUses == 0 && FreeLibrary(g_dll));
    }

    /// A client without the table, or with a shorter one: no service, one line that is no warning.
    void VariablesNone(bool shorter)
    {
        if (shorter) Serve("variables", g_variablesApi), g_variablesApi.struct_size = offsetof(ext_variables_api, set_changed);
        StageServed("served-a");
        CHECK(g_start(&g_api) == 1 && !Found<WXL_VariablesApi>(WXL_VARIABLES_API_NAME));
        CHECK(Count("host: no wxl.variables: the client lacks the \"variables\" table") == 1 && !Logged("variables\" table is refused"));
        g_stage(1);
        g_stage(2);
        BuildInterface(1, { "SHOW" }, kGlueToc);
        Frames(2);
        g_stage(3);
        PoisonTables();
        g_stop();
        CHECK(g_varSets + g_varAsked == 0 && g_trapped == 0 && FreeLibrary(g_dll));
    }
}
