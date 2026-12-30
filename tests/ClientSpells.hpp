// SPDX-License-Identifier: GPL-3.0-or-later
// Modes of the stand-in for a 64-bit client (ClientStandIn.cpp, which includes this file once, after ClientVariables.hpp): spells,
// and the tooltips and the ends of widgets of wxl.script.

#pragma once

#include "wxl/abi/Script.h"
#include "wxl/abi/Spells.h"

namespace
{
    // ---- the client's side of the spells ----

    std::vector<uint32_t> g_heldTools;
    bool                  g_replacing = false, g_fighting = false, g_categoriesRead = false;
    uint32_t              g_attackFlags = 0, g_attackKnown = 7; ///< the flags of an attack, and those the client knows
    void (*g_replacedFn)() = nullptr;
    int                   g_toolSets = 0, g_replaceSets = 0, g_replacedSets = 0, g_attackSets = 0, g_spellsAsked = 0;
    std::function<void()> g_barScripts; ///< run inside the calls that tell the bars

    void RunBars()
    {
        if (const auto scripts = std::exchange(g_barScripts, nullptr)) scripts();
    }

    ext_spells_api g_spellsApi = {
        sizeof(ext_spells_api), 1,
        [](uint32_t spell, char* out, uint32_t size) {
            ++g_spellsAsked;
            const std::string text = spell == 133 ? "Hurls" : spell == 5 ? std::string(1023, 'x') : "";
            if (!out || size < 2 || text.empty()) return 0u;
            const auto length = uint32_t(text.copy(out, size - 1));
            out[length]       = 0;
            return length;
        },
        [](const uint32_t* categories, uint32_t count) {
            ++g_toolSets;
            CHECK(count <= 16);
            for (uint32_t i = 0; i < count; ++i)
                if (!g_categoriesRead || categories[i] < 1 || categories[i] > 200) return 0;
            g_heldTools.assign(categories, categories + count);
            RunBars();
            return 1;
        },
        [](int on) {
            ++g_replaceSets;
            if ((on != 0) != g_replacing && g_fighting) return 0;
            g_replacing = on != 0;
            RunBars();
            return 1;
        },
        [](uint32_t spell) { return ++g_spellsAsked, g_replacing && spell == 133 ? 134u : spell; },
        [](void (*fn)()) { return ++g_replacedSets, g_replacedFn = fn, 1; },
        [](uint32_t flags) {
            ++g_attackSets;
            if (flags & ~g_attackKnown) return 0;
            g_attackFlags = flags;
            return 1;
        },
    };

    void __cdecl OnReplaced(void* user)
    {
        auto& heard = *static_cast<Heard*>(user);
        g_told.push_back(heard.name + (g_taint ? g_taint : ""));
        if (heard.does) heard.does();
    }

    void Spells()
    {
        Serve("spells", g_spellsApi);
        for (const char* name : { "served-a", "served-b", "served-c", "served-d", "served-e" }) StageServed(name);
        CHECK(g_start(&g_api) == 1 && g_asked["spells"] == 1 && !Logged("host: no wxl.spells"));
        const auto* const found = Found<WXL_SpellsApi>(WXL_SPELLS_API_NAME);
        CHECK(found);
        if (!found) return;
        const WXL_SpellsApi& api = *found;
        CHECK(api.structSize == sizeof api && api.apiVersion == 1);
        const auto ask = [&](const char* who, auto&& call) {
            int said = -1;
            CHECK(As(who, [&] { said = call(); }));
            return said;
        };
        const auto tools = [&](const char* who, std::vector<uint32_t> list) {
            return ask(who, [&] { return api.SetHeldTools(list.data(), uint32_t(list.size())); });
        };
        const auto replace = [&](const char* who, int on) { return ask(who, [&] { return api.SetReplacements(on); }); };
        const auto attack  = [&](const char* who, uint32_t flags) { return ask(who, [&] { return api.SetAttackPolicy(flags); }); };
        using List         = std::vector<uint32_t>;
        // Before the client has read its tables no category is one, and what was asked is not kept.
        CHECK(tools("served-a", { 2 }) == WXL_E_INVALID_ARGUMENT && g_toolSets == 1);
        CHECK(replace("served-a", 1) == WXL_OK && attack("served-a", 1) == WXL_OK && g_replacing && g_attackFlags == 1);
        g_stage(1);
        g_stage(2);
        g_categoriesRead = true;
        BuildInterface(1, { "SHOW" }, kGlueToc);
        Frames(2);
        CHECK(g_toolSets == 1 && g_replaceSets == 1 && g_attackSets == 1 && g_replacedSets == 0);

        // ---- the text ----
        char out[WXL_SPELL_TEXT + 8];
        std::fill(std::begin(out), std::end(out), '?');
        CHECK(api.Description(133, out, sizeof out) == 5 && !std::strcmp(out, "Hurls") && out[6] == '?');
        CHECK(api.Description(133, out, 3) == 2 && !std::strcmp(out, "Hu") && out[3] == 'l');
        CHECK(api.Description(5, out, sizeof out) == 1023 && std::strlen(out) == 1023 && out[1024] == '?');
        CHECK(api.Description(7, out, 8) == 0 && !out[0]);
        const int asked = g_spellsAsked;
        CHECK(api.Description(133, nullptr, 8) == 0 && api.Description(133, out, 0) == 0 && g_spellsAsked == asked);
        // A place that cannot be written is the extension's fault.
        CHECK(!As("served-d", [&] { api.Description(133, reinterpret_cast<char*>(uintptr_t(16)), 8); }) && g_spellsAsked == asked);
        CHECK(Logged("extensions: 'served-d' is disabled: an access violation"));

        // ---- the tools: all that are asked, each once ----
        CHECK(tools("served-a", { 14, 2, 2 }) == WXL_OK && g_heldTools == List({ 2, 14 }));
        CHECK(tools("served-b", { 3, 14 }) == WXL_OK && g_heldTools == List({ 2, 3, 14 }));
        const int sets = g_toolSets;
        CHECK(tools("served-a", { 2 }) == WXL_OK && g_toolSets == sets && tools("served-a", { 9 }) == WXL_OK && g_heldTools == List({ 3, 9, 14 }));
        CHECK(tools("served-a", { 201 }) == WXL_E_INVALID_ARGUMENT && g_heldTools == List({ 3, 9, 14 }) && tools("served-b", { 3 }) == WXL_OK && g_heldTools == List({ 3, 9 }));
        List sixteen;
        for (uint32_t i = 100; i < 116; ++i) sixteen.push_back(i);
        int reached = g_toolSets;
        CHECK(tools("served-a", sixteen) == WXL_E_DENIED && api.SetHeldTools(sixteen.data(), 17) == WXL_E_INVALID_ARGUMENT &&
              api.SetHeldTools(nullptr, 1) == WXL_E_INVALID_ARGUMENT && g_toolSets == reached && g_heldTools == List({ 3, 9 }));
        // One that asks others counts without those it asked before; one that asks nothing any more leaves nothing.
        for (const uint32_t one : { 1u, 50u })
        {
            for (uint32_t i = 0; i < 16; ++i) sixteen[i] = one + i;
            CHECK(tools("served-e", sixteen) == WXL_OK && g_heldTools == sixteen); // 3 and 9 of the others are of the first ones
            CHECK(tools("served-a", {}) == WXL_OK && tools("served-b", {}) == WXL_OK);
        }
        CHECK(tools("served-e", {}) == WXL_OK && g_heldTools.empty() && tools("served-a", { 9 }) == WXL_OK && tools("served-b", { 3 }) == WXL_OK);
        CHECK(!As("served-e", [] { *g_absent = 1; }) && LineWith("extensions: 'served-e' is disabled").find("it held nothing to take back") != std::string::npos);
        // Scripts inside the call lead back: what the last call asked is what the client has, and nothing is told twice.
        reached      = g_toolSets;
        g_barScripts = [&] { CHECK(tools("served-b", { 4 }) == WXL_OK); };
        CHECK(tools("served-a", { 2 }) == WXL_OK && g_heldTools == List({ 2, 4 }) && g_toolSets == reached + 2);
        // They end the extension that asked: its part goes at the next frame.
        Heard b{ "b", [] { *g_absent = 1; } };
        ask("served-b", [&] { return api.OnReplacements(&OnReplaced, &b); });
        g_barScripts = [] { g_replacedFn(); };
        ask("served-b", [&] { const uint32_t one = 5; return api.SetHeldTools(&one, 1); });
        CHECK(Logged("extensions: 'served-b' is disabled: an access violation") && Logged("1 spell requests, 1 spell listeners") && g_heldTools == List({ 2, 5 }));
        CHECK(Told() == All("b"));
        Frames(1);
        CHECK(!g_replacedFn && std::exchange(g_replacedSets, 0) == 2);
        CHECK(g_heldTools == List({ 2 }) && tools("served-a", {}) == WXL_OK && g_heldTools.empty());

        // ---- the replacements: on while one asks, and a fight ----
        CHECK(replace("served-c", 1) == WXL_OK && replace("served-a", 1) == WXL_OK && g_replaceSets == 1 && api.Replacement(133) == 134 && api.Replacement(9) == 9);
        CHECK(replace("served-a", 0) == WXL_OK && g_replacing && g_replaceSets == 1 && replace("served-a", 0) == WXL_OK);
        g_fighting = true;
        CHECK(replace("served-c", 0) == WXL_E_DENIED && g_replacing);
        Frames(2);
        CHECK(g_replacing && g_replaceSets == 2);
        g_fighting = false;
        CHECK(replace("served-c", 0) == WXL_OK && !g_replacing && api.Replacement(133) == 133);
        g_fighting = true;
        CHECK(replace("served-c", 1) == WXL_E_DENIED);
        g_fighting = false;
        Frames(2);
        CHECK(!g_replacing); // what was refused is not kept
        CHECK(replace("served-c", 1) == WXL_OK && g_replacing);

        // ---- told of them ----
        Heard a{ "a", nullptr }, c{ "c", nullptr };
        for (const auto& [who, heard] : { std::pair("served-c", &c), std::pair("served-a", &a) })
            CHECK(As(who, [&, heard = heard] { CHECK(api.OnReplacements(&OnReplaced, heard) == WXL_OK); }));
        CHECK(g_replacedFn && g_replacedSets == 1 && api.OnReplacements(nullptr, &a) == WXL_E_INVALID_ARGUMENT);
        c.does = [&] {
            CHECK(api.Replacement(133) == 134);
            g_taint = "Addon";
            Error(nullptr, "from the replacements");
        };
        ByClient([] { g_replacedFn(); });
        CHECK(Told() == All("c", "a") && !g_taint && Logged("WXL_SpellsApi::OnReplacements: 'served-c' let a script error out: Test.lua:7: from the replacements"));

        // ---- the attack: each flag while one asks for it ----
        CHECK(attack("served-c", 3) == WXL_OK && g_attackFlags == 3 && attack("served-c", 2) == WXL_OK && g_attackFlags == 3);
        CHECK(attack("served-a", 0) == WXL_OK && g_attackFlags == 2 && attack("served-a", 8) == WXL_E_INVALID_ARGUMENT && g_attackFlags == 2);
        CHECK(attack("served-a", 5) == WXL_OK && g_attackFlags == 7 && attack("served-c", 6) == WXL_OK && attack("served-a", 1) == WXL_OK && g_attackFlags == 7);
        CHECK(attack("served-c", 2) == WXL_OK && g_attackFlags == 3);
        // A client from before the last flag refuses the call that has it: what the caller asked before stands, and the others go on.
        g_attackKnown      = 3;
        const int attempts = g_attackSets;
        CHECK(attack("served-a", 5) == WXL_E_UNSUPPORTED && g_attackSets == attempts + 1 && g_attackFlags == 3);
        Frames(2);
        CHECK(g_attackSets == attempts + 1 && attack("served-c", 0) == WXL_OK && g_attackFlags == 1);
        CHECK(attack("served-c", 4) == WXL_E_UNSUPPORTED && attack("served-c", 6) == WXL_E_UNSUPPORTED && g_attackFlags == 1);
        CHECK(attack("served-a", 0) == WXL_OK && g_attackFlags == 0 && attack("served-c", 2) == WXL_OK && attack("served-a", 1) == WXL_OK && g_attackFlags == 3);
        g_attackKnown = 7;

        // ---- another thread ----
        const int before = g_spellsAsked + g_toolSets + g_replaceSets + g_attackSets;
        CHECK(OnThread([&] {
            const uint32_t one = 2;
            out[0]             = '?';
            CHECK(api.Description(133, out, 8) == 0 && !out[0] && api.SetHeldTools(&one, 1) == WXL_E_DENIED && api.SetReplacements(0) == WXL_E_DENIED &&
                  api.Replacement(133) == 0 && api.OnReplacements(&OnReplaced, &a) == WXL_E_DENIED && api.SetAttackPolicy(0) == WXL_E_DENIED);
        }) && Count("off the main thread: refused") == 6 && before == g_spellsAsked + g_toolSets + g_replaceSets + g_attackSets);

        // ---- the ends, in a fight: told from the frame, and the replacements when the fight is over ----
        CHECK(tools("served-c", { 7 }) == WXL_OK && tools("served-a", { 8 }) == WXL_OK && g_heldTools == List({ 7, 8 }));
        g_fighting = true;
        c.does     = [] { *g_absent = 1; };
        ByClient([] { g_replacedFn(); });
        CHECK(Told() == All("c", "a") && Count("1 spell requests, 1 spell listeners") == 2);
        CHECK(g_heldTools == List({ 7, 8 }) && g_attackFlags == 3 && g_replacing);
        Frames(2);
        CHECK(g_heldTools == List({ 8 }) && g_attackFlags == 1 && g_replacing && g_replacedFn);
        g_fighting = false;
        Frames(1);
        CHECK(!g_replacing && g_replacedSets == 1);
        CHECK(replace("served-a", 1) == WXL_OK);
        g_stage(3);
        CHECK(g_heldTools.empty() && !g_attackFlags && !g_replacing && !g_replacedFn && Told().empty());
        PoisonTables();
        CHECK(api.SetReplacements(1) == WXL_E_DENIED && api.Replacement(133) == 0 && api.Description(133, out, 8) == 0 && api.SetHeldTools(nullptr, 0) == WXL_E_DENIED &&
              api.SetAttackPolicy(1) == WXL_E_DENIED && api.OnReplacements(&OnReplaced, &a) == WXL_E_DENIED);
        g_stop();
        CHECK(g_trapped == 0 && g_wrongUses == 0 && FreeLibrary(g_dll));
    }

    /// A client without the table, or with a shorter one: no service, one line that is no warning.
    void SpellsNone(bool shorter)
    {
        if (shorter) Serve("spells", g_spellsApi), g_spellsApi.struct_size = offsetof(ext_spells_api, set_attack_policy);
        StageServed("served-a");
        CHECK(g_start(&g_api) == 1 && !Found<WXL_SpellsApi>(WXL_SPELLS_API_NAME));
        CHECK(Count("host: no wxl.spells: the client lacks the \"spells\" table") == 1);
        g_stage(1);
        g_stage(2);
        BuildInterface(1, { "SHOW" }, kGlueToc);
        Frames(2);
        g_stage(3);
        PoisonTables();
        g_stop();
        CHECK(g_toolSets + g_replaceSets + g_replacedSets + g_attackSets + g_spellsAsked == 0 && g_trapped == 0 && FreeLibrary(g_dll));
    }

    // ---- the tooltips, and the ends of widgets ----

    struct WidgetHeard : Heard
    {
        std::function<void(uint64_t)> with;
    };
    void __cdecl OnWidgetTold(void* user, WXL_Widget widget)
    {
        auto& heard = *static_cast<WidgetHeard*>(user);
        g_told.push_back(heard.name + std::to_string(widget) + (g_taint ? g_taint : ""));
        if (heard.with) heard.with(widget);
    }

    void Tooltips()
    {
        for (const char* name : { "served-a", "served-b", "served-c", "served-d" }) StageServed(name);
        CHECK(g_start(&g_api) == 1);
        const auto* const found = Found<WXL_ScriptApi>(WXL_SCRIPT_API_NAME);
        CHECK(found && found->structSize == sizeof *found);
        if (!found) return;
        const WXL_ScriptApi& api = *found;
        g_stage(1);
        g_stage(2);
        BuildInterface(1, { "SHOW" }, kGlueToc);
        Frames(2);
        CHECK(g_sizedSets == 0 && g_endedSets == 0);

        // ---- a line ----
        const uint64_t tooltip = MakeWidget("Tip", "GameTooltip"), left = MakeWidget("", "FontString", tooltip), right = MakeWidget("", "FontString", tooltip);
        g_tooltipLines[tooltip] = { { left, right } };
        CHECK(api.TooltipLine(tooltip, 1, 0) == left && api.TooltipLine(tooltip, 1, 7) == right && !api.TooltipLine(tooltip, 0, 0) &&
              !api.TooltipLine(tooltip, 2, 0) && !api.TooltipLine(left, 1, 0) && !api.TooltipLine(0, 1, 0));

        // ---- the size: one after the other, inside the client's call ----
        WidgetHeard a{ { "a", nullptr }, nullptr }, b{ { "b", nullptr }, nullptr }, c{ { "c", nullptr }, nullptr }, e{ { "e", nullptr }, nullptr };
        const auto  listen = [&](const char* who, WidgetHeard& heard, bool ends) {
            int said = -1;
            CHECK(As(who, [&] { said = (ends ? api.OnWidgetEnd : api.OnTooltipSized)(&OnWidgetTold, &heard); }));
            CHECK(said == WXL_OK);
        };
        listen("served-a", a, false), listen("served-c", c, false), listen("served-b", b, false);
        CHECK(g_tooltipSized && g_sizedSets == 1 && g_endedSets == 0 && api.OnTooltipSized(nullptr, &a) == WXL_E_INVALID_ARGUMENT);
        WidgetOf(tooltip)->width = 100;
        const auto add           = [&](float room) { return [=](uint64_t widget) { WidgetOf(widget)->width += room; }; };
        a.with = add(8), b.with = add(3);
        ByClient([&] { g_tooltipSized(tooltip); });
        CHECK(WidgetOf(tooltip)->width == 111 && Told() == All("a" + std::to_string(tooltip), "c" + std::to_string(tooltip), "b" + std::to_string(tooltip)));
        a.with = [](uint64_t) { g_taint = "Addon", Error(nullptr, "from the size"); };
        c.with = [](uint64_t) { *g_absent = 1; };
        ByClient([&] { g_tooltipSized(tooltip); });
        CHECK(WidgetOf(tooltip)->width == 114 && Told().size() == 3 && !g_taint && Logged("extensions: 'served-c' is disabled") && Logged("1 tooltip listeners"));
        CHECK(Logged("WXL_ScriptApi::OnTooltipSized: 'served-a' let a script error out: Test.lua:7: from the size"));
        a.with = b.with = nullptr;

        // ---- the ends: noted inside the client's call, told from the frame ----
        listen("served-a", a, true), listen("served-d", e, true), listen("served-b", b, true);
        CHECK(g_widgetEnded && g_endedSets == 1 && api.OnWidgetEnd(nullptr, &a) == WXL_E_INVALID_ARGUMENT);
        EndWidget(right);
        CHECK(Told().empty() && !api.WidgetAlive(right));
        const std::string first = std::to_string(right), second = std::to_string(left), third = std::to_string(tooltip);
        a.with = [&](uint64_t widget) { if (widget == right) EndWidget(left); }; // one ends another
        Frames(1);
        CHECK(Told() == All("a" + first, "e" + first, "b" + first, "a" + second, "e" + second, "b" + second));
        Frames(2);
        CHECK(Told().empty());
        // The rest with the interface: told before its first file, after nothing else.
        const auto* const ui = Found<WXL_InterfaceApi>(WXL_INTERFACE_API_NAME);
        CHECK(ui && As("served-a", [&] {
            CHECK(ui->OnLoad(WXL_INTERFACE_GAME, [](void*, const WXL_InterfaceLoad* load) { g_told.push_back("load" + std::to_string(load->when)); }, nullptr) == WXL_OK);
        }));
        a.with = [](uint64_t) { g_taint = "Addon", Error(nullptr, "from the end"); };
        e.with = [](uint64_t) { *g_absent = 1; };
        BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc");
        CHECK(Told() == All("a" + third, "e" + third, "b" + third, "load1", "load2") && !g_taint);
        CHECK(Logged("WXL_ScriptApi::OnWidgetEnd: 'served-a' let a script error out: Test.lua:7: from the end") && Logged("1 widget end listeners"));
        a.with = nullptr;

        // ---- another thread, and the ends of the extensions ----
        const int sets = g_sizedSets + g_endedSets;
        CHECK(OnThread([&] {
            CHECK(api.OnTooltipSized(&OnWidgetTold, &a) == WXL_E_DENIED && api.OnWidgetEnd(&OnWidgetTold, &a) == WXL_E_DENIED && !api.TooltipLine(tooltip, 1, 0));
        }) && sets == g_sizedSets + g_endedSets);
        CHECK(!As("served-a", [] { *g_absent = 1; }));
        Frames(1);
        CHECK(g_tooltipSized && g_widgetEnded && !As("served-b", [] { *g_absent = 1; }) && g_tooltipSized && g_widgetEnded);
        const uint64_t late = MakeWidget("Late", "Frame");
        EndWidget(late);
        Frames(1);
        CHECK(!g_tooltipSized && !g_widgetEnded && g_sizedSets == 2 && g_endedSets == 2 && Told().empty());
        CHECK(api.OnWidgetEnd(&OnWidgetTold, &a) == WXL_OK && api.OnTooltipSized(&OnWidgetTold, &a) == WXL_OK && g_widgetEnded && g_tooltipSized);
        EndWidget(MakeWidget("Last", "Frame"));
        g_stage(3);
        CHECK(!g_tooltipSized && !g_widgetEnded && Told().empty());
        PoisonTables();
        CHECK(!api.TooltipLine(tooltip, 1, 0) && api.OnTooltipSized(&OnWidgetTold, &a) == WXL_E_DENIED && api.OnWidgetEnd(&OnWidgetTold, &a) == WXL_E_DENIED);
        g_stop();
        CHECK(g_trapped == 0 && g_wrongUses == 0 && FreeLibrary(g_dll));
    }

    /// A client whose "widgets" table ends before a line of a tooltip, or before the end of a widget alone.
    void TooltipsOlder(bool both)
    {
        const size_t size = both ? offsetof(ext_widgets_api, tooltip_line) : offsetof(ext_widgets_api, set_ended);
        void (*const trap)() = &Trap;
        for (size_t at = size; at < sizeof g_widgets; at += sizeof trap) std::memcpy(reinterpret_cast<char*>(&g_widgets) + at, &trap, sizeof trap);
        g_widgets.struct_size = uint32_t(size);
        StageServed("served-a");
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        const auto* const api = Found<WXL_ScriptApi>(WXL_SCRIPT_API_NAME);
        CHECK(api && api->MouseFocus && api->structSize == (both ? offsetof(WXL_ScriptApi, TooltipLine) : offsetof(WXL_ScriptApi, OnWidgetEnd)));
        CHECK(api && !api->TooltipLine == both && !api->OnTooltipSized == both && !api->OnWidgetEnd);
        BuildInterface(1, { "SHOW" }, kGlueToc);
        WidgetHeard a{ { "a", nullptr }, nullptr };
        if (!both) CHECK(As("served-a", [&] { CHECK(api->OnTooltipSized(&OnWidgetTold, &a) == WXL_OK); }) && g_tooltipSized);
        Frames(2);
        BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc");
        g_stage(3);
        PoisonTables();
        g_stop();
        CHECK(!g_tooltipSized && g_trapped == 0 && FreeLibrary(g_dll));
    }
}
