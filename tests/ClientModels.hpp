// SPDX-License-Identifier: GPL-3.0-or-later
// Modes of the stand-in for a 64-bit client (ClientStandIn.cpp, which includes this file once, after ClientSpells.hpp): what a model
// frame shows and wears, of wxl.script.

#pragma once

#include "wxl/abi/Script.h"

namespace
{
    void Models()
    {
        for (const char* name : { "served-a", "served-b", "served-c", "served-d", "served-e", "served-f", "served-g", "served-h" })
            StageServed(name);
        CHECK(g_start(&g_api) == 1);
        const auto* const found = Found<WXL_ScriptApi>(WXL_SCRIPT_API_NAME);
        CHECK(found && found->structSize == sizeof *found);
        if (!found) return;
        const WXL_ScriptApi& api = *found;
        g_stage(1);
        g_stage(2);
        BuildInterface(1, { "SHOW" }, kGlueToc);
        const auto ask = [&](const char* who, auto&& call) {
            int said = -1;
            CHECK(As(who, [&] { said = call(); }));
            return said;
        };
        const auto show = [&](const char* who, uint64_t frame, uint32_t display)
        { return ask(who, [&] { return api.ModelDisplay(frame, display); }); };
        const auto wear = [&](const char* who, uint64_t frame, uint32_t display, uint32_t race = 1) {
            const WXL_ModelOutfit outfit = { sizeof outfit, display, race, 0, 1, 0, 0, 0, 0, 0, {} };
            return ask(who, [&] { return api.ModelOutfit(frame, &outfit); });
        };
        const auto bare = [&](const char* who, uint64_t frame) { return ask(who, [&] { return api.ModelOutfit(frame, nullptr); }); };
        const auto worn = [&](uint64_t frame) { return At(frame).outfit ? At(frame).outfit->display : 0; };
        const auto kill = [&](const char* who) {
            CHECK(!As(who, [] { *g_absent = 1; }));
            return LineWith(std::string("extensions: '") + who + "' is disabled");
        };
        const auto made = [] { return MakeWidget("", "PlayerModel"); };

        // ---- every number goes over, and what is refused changes nothing ----
        const uint64_t player = made(), room = MakeWidget("", "DressUpModel"), plain = MakeWidget("", "Frame"),
                       tabard = MakeWidget("", "TabardModel"), dead = made();
        g_widgetObjects[size_t(dead - 1)].alive = false;
        CHECK(show("served-a", player, 49) == WXL_OK && At(player).display == 49 && show("served-a", player, 0) == WXL_OK &&
              At(player).display == 0);
        struct
        {
            WXL_ModelOutfit known;
            uint32_t        later[4];
        } longer = { { sizeof longer, 50, 5, 1, 8, 11, 12, 13, 14, 15, { 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111 } },
                     { ~0u, ~0u, ~0u, ~0u } };
        CHECK(ask("served-a", [&] { return api.ModelOutfit(room, &longer.known); }) == WXL_OK && At(room).outfit);
        const ext_model_outfit got = At(room).outfit.value_or(ext_model_outfit{});
        CHECK(got.struct_size == sizeof got && got.display == 50 && got.race == 5 && got.sex == 1 && got.class_id == 8 && got.skin == 11 &&
              got.face == 12 && got.hair_style == 13 && got.hair_colour == 14 && got.facial_hair == 15);
        for (uint32_t i = 0; i < 11; ++i) CHECK(got.items[i] == 101 + i);
        for (const uint64_t wrong : { uint64_t(0), dead, uint64_t(1) << 40, plain, tabard })
            CHECK(show("served-a", wrong, 49) == WXL_E_DENIED && wear("served-a", wrong, 49) == WXL_E_DENIED &&
                  bare("served-a", wrong) == WXL_E_DENIED);
        CHECK(show("served-a", player, 1001) == WXL_E_DENIED && wear("served-a", room, 1001) == WXL_E_DENIED &&
              wear("served-a", room, 50, 0) == WXL_E_DENIED && worn(room) == 50);
        const int asked = g_modelSets;
        longer.known.structSize = sizeof(WXL_ModelOutfit) - 4;
        CHECK(ask("served-a", [&] { return api.ModelOutfit(room, &longer.known); }) == WXL_E_INVALID_ARGUMENT && g_modelSets == asked);
        // What cannot be read is the extension's fault, and the frame keeps its outfit.
        CHECK(!As("served-e", [&] { api.ModelOutfit(room, reinterpret_cast<const WXL_ModelOutfit*>(uintptr_t(16))); }) &&
              g_modelSets == asked && worn(room) == 50);
        CHECK(OnThread([&] {
            longer.known.structSize = sizeof longer;
            CHECK(api.ModelDisplay(player, 1) == WXL_E_DENIED && api.ModelOutfit(player, &longer.known) == WXL_E_DENIED &&
                  api.ModelOutfit(room, nullptr) == WXL_E_DENIED);
        }) && g_modelSets == asked);

        // ---- one for a frame: the last one holds, and the end of the first changes nothing ----
        const uint64_t both = made(), taken = made(), off = made(), refused = made(), seen = made();
        CHECK(wear("served-b", both, 1) == WXL_OK && wear("served-b", taken, 2) == WXL_OK && wear("served-b", off, 3) == WXL_OK &&
              wear("served-b", refused, 4) == WXL_OK);
        CHECK(show("served-b", seen, 77) == WXL_OK && wear("served-a", both, 5) == WXL_OK && bare("served-a", off) == WXL_OK &&
              !At(off).outfit);
        CHECK(wear("served-a", refused, 1001) == WXL_E_DENIED && worn(refused) == 4);
        CHECK(kill("served-b").find("taken back: 2 outfits") != std::string::npos && worn(taken) == 2);
        Frames(1);
        CHECK(worn(both) == 5 && !At(taken).outfit && !At(refused).outfit && At(seen).display == 77 && worn(room) == 50);
        const int since = g_modelSets;
        Frames(3);
        CHECK(g_modelSets == since);

        // ---- the script of the frame runs inside the call ----
        const uint64_t tooltip = MakeWidget("Tip", "GameTooltip"), inner = made(), lost = made(), ends = made(), cleared = made();
        WidgetHeard    c{ { "c", [] {} }, nullptr };
        CHECK(ask("served-c", [&] { return api.OnTooltipSized(&OnWidgetTold, &c); }) == WXL_OK);
        const auto during = [&](uint64_t frame, std::function<void()> script)
        { g_widgetObjects[size_t(frame - 1)].script = std::move(script); };
        // It gives the frame another outfit, whose extension then holds it.
        during(inner, [&] { CHECK(wear("served-d", inner, 7) == WXL_OK); });
        CHECK(wear("served-c", inner, 6) == WXL_OK && worn(inner) == 7);
        // It dresses the frame while an outfit is taken off: the new one stays noted.
        CHECK(wear("served-c", cleared, 6) == WXL_OK);
        during(cleared, [&] { CHECK(wear("served-d", cleared, 8) == WXL_OK); });
        CHECK(bare("served-c", cleared) == WXL_OK && worn(cleared) == 8);
        // The client gives up after the script has run: the one before is still held, and that of the script when it gave one.
        CHECK(wear("served-d", lost, 9) == WXL_OK && wear("served-c", lost, 10, 9) == WXL_E_DENIED && worn(lost) == 9);
        during(refused, [&] { CHECK(wear("served-d", refused, 11) == WXL_OK); });
        CHECK(wear("served-c", refused, 10, 9) == WXL_E_DENIED && worn(refused) == 11);
        // It ends the extension that asked, and the one whose outfit was there.
        c.with = [](uint64_t) { *g_absent = 1; };
        const auto fault = [&] { g_tooltipSized(tooltip); };
        during(ends, fault);
        CHECK(wear("served-c", ends, 12) == WXL_OK && worn(ends) == 12);
        CHECK(Told().size() == 1 && LineWith("extensions: 'served-c' is disabled").find("1 outfits") != std::string::npos);
        Frames(1);
        CHECK(!At(ends).outfit && worn(inner) == 7 && worn(cleared) == 8 && worn(lost) == 9 && worn(refused) == 11);
        WidgetHeard d{ { "d", nullptr }, [](uint64_t) { *g_absent = 1; } };
        CHECK(ask("served-d", [&] { return api.OnTooltipSized(&OnWidgetTold, &d); }) == WXL_OK);
        during(lost, fault);
        CHECK(wear("served-a", lost, 10, 9) == WXL_E_DENIED && worn(lost) == 9 && Told().size() == 1 &&
              Logged("extensions: 'served-d' is disabled"));
        Frames(1);
        CHECK(!At(lost).outfit && !At(inner).outfit && !At(cleared).outfit && !At(refused).outfit && worn(room) == 50 && worn(both) == 5);

        // ---- the end of the one that dressed a frame leaves no bare body in it ----
        {
            const auto     shows  = [&](uint64_t frame) { return At(frame).display; };
            const uint64_t before = made(), after = made(), others = made(), later = made(), own = made(), beast = made(), script = made();
            const uint64_t given = made(), dressed = made(), again = made(), bared = made(), failed = made(), gone = made(),
                           over = made();
            for (const uint64_t frame : { before, given, dressed, again, bared, failed, gone, over })
                CHECK(show("served-f", frame, 50) == WXL_OK && wear("served-f", frame, 50) == WXL_OK);
            // The outfit first; the display of another before it, after it; one the outfit does not dress; one of a script of the client.
            CHECK(wear("served-f", after, 50) == WXL_OK && show("served-f", after, 50) == WXL_OK);
            CHECK(show("served-a", others, 50) == WXL_OK && wear("served-f", others, 50) == WXL_OK);
            CHECK(wear("served-f", later, 50) == WXL_OK && show("served-a", later, 50) == WXL_OK);
            CHECK(show("served-f", own, 60) == WXL_OK);
            CHECK(wear("served-f", beast, 50) == WXL_OK && show("served-f", beast, 60) == WXL_OK);
            CHECK(wear("served-f", script, 50) == WXL_OK);
            g_widgetObjects[size_t(script - 1)].display = 50;
            // What is refused, and what is taken off, changes nothing of what is noted.
            CHECK(show("served-a", failed, 1001) == WXL_E_DENIED && bare("served-f", bared) == WXL_OK && shows(bared) == 50);
            g_widgetObjects[size_t(gone - 1)].alive   = false;
            g_widgetObjects[size_t(over - 1)].display = 70; // by a script over one of ours: not told, so it goes too
            CHECK(kill("served-f").find("taken back: 12 outfits") != std::string::npos && shows(before) == 50 && worn(before) == 50);
            // Before the frame comes: another display, another outfit. In it, the script of a frame dresses that frame anew.
            CHECK(show("served-a", given, 50) == WXL_OK && wear("served-a", dressed, 50) == WXL_OK);
            during(again, [&] { CHECK(wear("served-a", again, 50) == WXL_OK && show("served-a", again, 50) == WXL_OK); });
            Frames(1);
            for (const uint64_t frame : { before, after, others, failed, over }) CHECK(shows(frame) == 0 && !At(frame).outfit);
            for (const uint64_t frame : { later, given, script, bared }) CHECK(shows(frame) == 50 && !At(frame).outfit);
            CHECK(shows(own) == 60 && shows(beast) == 60 && !At(beast).outfit);
            CHECK(shows(dressed) == 50 && worn(dressed) == 50 && shows(again) == 50 && worn(again) == 50);
            const int then = g_modelSets;
            Frames(2);
            CHECK(g_modelSets == then);
            // Emptied by an extension, then filled by a script: it is not ours to empty.
            CHECK(show("served-g", before, 50) == WXL_OK && wear("served-g", before, 50) == WXL_OK &&
                  show("served-a", before, 0) == WXL_OK);
            g_widgetObjects[size_t(before - 1)].display = 50;
            CHECK(kill("served-g").find("taken back: 1 outfits") != std::string::npos);
            Frames(1);
            CHECK(shows(before) == 50 && !At(before).outfit);
        }

        // ---- what was given, as each extension sees it, and nothing asked of the client ----
        {
            // "display outfit", each with a star when it is the caller's own.
            const auto given = [&](const char* who, uint64_t frame) {
                WXL_ModelGiven said  = { sizeof said, 77, 77, 77, 77 };
                const int      calls = g_modelSets, alive = g_aliveAsked;
                CHECK(ask(who, [&] { return api.ModelGiven(frame, &said); }) == WXL_OK && g_modelSets == calls && g_aliveAsked == alive);
                CHECK(said.structSize == sizeof said && said.displayOwn < 2 && said.outfitOwn < 2);
                return std::to_string(said.display) + (said.displayOwn ? "* " : " ") + std::to_string(said.outfit) +
                       (said.outfitOwn ? "*" : "");
            };
            const uint64_t frame = made(), mixed = made(), swapped = made();
            CHECK(given("served-a", frame) == "0 0" && given("served-a", plain) == "0 0" && given("served-a", 0) == "0 0");
            CHECK(show("served-a", frame, 49) == WXL_OK && given("served-a", frame) == "49* 0" && given("served-h", frame) == "49 0");
            CHECK(wear("served-h", frame, 50) == WXL_OK && given("served-a", frame) == "49* 50" && given("served-h", frame) == "49 50*");
            // The last one holds; what is refused leaves the one before; a script of the client is not seen.
            CHECK(show("served-h", frame, 51) == WXL_OK && show("served-a", frame, 1001) == WXL_E_DENIED &&
                  given("served-a", frame) == "51 50");
            CHECK(wear("served-a", frame, 52, 9) == WXL_E_DENIED && given("served-h", frame) == "51* 50*");
            g_widgetObjects[size_t(frame - 1)].display = 60;
            CHECK(given("served-h", frame) == "51* 50*");
            // Emptied and taken off, by whoever.
            CHECK(show("served-a", frame, 0) == WXL_OK && given("served-a", frame) == "0 50" && given("served-h", frame) == "0 50*");
            CHECK(bare("served-a", frame) == WXL_OK && given("served-h", frame) == "0 0");
            // From the script that runs inside a call: the new one already.
            std::string inside;
            during(swapped, [&] { inside = given("served-h", swapped); });
            CHECK(show("served-a", swapped, 49) == WXL_OK && inside == "49 0");

            WXL_ModelGiven said = { sizeof said - 1, 77, 77, 77, 77 };
            CHECK(ask("served-a", [&] { return api.ModelGiven(frame, &said); }) == WXL_E_INVALID_ARGUMENT && said.display == 77);
            CHECK(ask("served-a", [&] { return api.ModelGiven(frame, nullptr); }) == WXL_E_INVALID_ARGUMENT);
            struct
            {
                WXL_ModelGiven known;
                uint32_t       later;
            } more = { { sizeof more, 77, 77, 77, 77 }, 78 };
            CHECK(ask("served-a", [&] { return api.ModelGiven(frame, &more.known); }) == WXL_OK && !more.known.display && more.later == 78);
            said.structSize = sizeof said;
            CHECK(OnThread([&] { CHECK(api.ModelGiven(frame, &said) == WXL_E_DENIED); }) && said.display == 77);

            // The end of one: its own until the frame, then what the frame has.
            CHECK(show("served-h", mixed, 50) == WXL_OK && wear("served-h", mixed, 50) == WXL_OK &&
                  show("served-h", swapped, 61) == WXL_OK);
            CHECK(kill("served-h").find("1 outfits") != std::string::npos && given("served-a", mixed) == "50 50");
            Frames(1);
            CHECK(given("served-a", mixed) == "0 0" && given("served-a", swapped) == "61 0");
        }

        // ---- many frames made and lost, and a reload ----
        g_aliveAsked = 0;
        CHECK(As("served-a", [&] {
            const WXL_ModelOutfit outfit = { sizeof outfit, 1, 1, 0, 1, 0, 0, 0, 0, 0, {} };
            for (int i = 0; i < 5000; ++i)
            {
                CHECK(api.ModelOutfit(made(), &outfit) == WXL_OK);
                g_widgetObjects.back().alive = false;
            }
        }));
        CHECK(g_aliveAsked > 0 && g_aliveAsked < 3 * 5000);
        g_aliveAsked = 0;
        CHECK(As("served-a", [&] {
            for (int i = 0; i < 5000; ++i)
            {
                CHECK(api.ModelDisplay(made(), 1) == WXL_OK);
                g_widgetObjects.back().alive = false;
            }
        }));
        CHECK(g_aliveAsked > 0 && g_aliveAsked < 3 * 5000);
        BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc");
        WXL_ModelGiven kept = { sizeof kept, 0, 0, 0, 0 };
        CHECK(ask("served-a", [&] { return api.ModelGiven(room, &kept); }) == WXL_OK && !kept.outfit);
        const uint64_t game = made();
        CHECK(wear("served-a", game, 20) == WXL_OK && kill("served-a").find("taken back: 1 outfits") != std::string::npos);
        g_stage(3);
        const int last = g_modelSets;
        CHECK(worn(game) == 20); // the client takes it off itself
        PoisonTables();
        CHECK(api.ModelDisplay(game, 1) == WXL_E_DENIED && api.ModelOutfit(game, nullptr) == WXL_E_DENIED &&
              api.ModelGiven(room, &kept) == WXL_OK && !kept.display && !kept.outfit &&
              api.ModelOutfit(game, &longer.known) == WXL_E_DENIED && g_modelSets == last);
        g_stop();
        CHECK(g_trapped == 0 && g_wrongUses == 0 && FreeLibrary(g_dll));
    }

    /// A client whose "widgets" table ends before set_model_display.
    void ModelsOlder()
    {
        const size_t size = offsetof(ext_widgets_api, set_model_display);
        void (*const trap)() = &Trap;
        for (size_t at = size; at < sizeof g_widgets; at += sizeof trap)
            std::memcpy(reinterpret_cast<char*>(&g_widgets) + at, &trap, sizeof trap);
        g_widgets.struct_size = uint32_t(size);
        StageServed("served-a");
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        const auto* const api = Found<WXL_ScriptApi>(WXL_SCRIPT_API_NAME);
        CHECK(api && api->OnWidgetEnd && api->structSize == offsetof(WXL_ScriptApi, ModelDisplay) && !api->ModelDisplay &&
              !api->ModelOutfit);
        BuildInterface(1, { "SHOW" }, kGlueToc);
        Frames(2);
        BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc");
        g_stage(3);
        PoisonTables();
        g_stop();
        CHECK(g_trapped == 0 && FreeLibrary(g_dll));
    }
}
