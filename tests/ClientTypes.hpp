// SPDX-License-Identifier: GPL-3.0-or-later
// Modes of the stand-in for a 64-bit client (ClientStandIn.cpp, which includes this file once, after ClientModels.hpp): a model that
// stays in its frame, the buttons of the mouse, and the script types an extension declares, of wxl.script.

#pragma once

#include "wxl/abi/Script.h"

namespace
{
    void __cdecl OnButtonTold(void* user, WXL_Widget frame, uint32_t button, int down)
    {
        auto& heard = *static_cast<WidgetHeard*>(user);
        g_told.push_back(heard.name + std::to_string(frame) + (down ? "+" : "-") + std::to_string(button) + (g_taint ? g_taint : ""));
        if (heard.with) heard.with(frame);
    }

    void Types()
    {
        for (const char* name :
             { "served-a", "served-b", "served-c", "served-d", "served-e", "served-f", "served-g", "served-h", "served-i" })
            StageServed(name);
        CHECK(g_start(&g_api) == 1);
        const auto* const found = Found<WXL_ScriptApi>(WXL_SCRIPT_API_NAME);
        CHECK(found && found->structSize == sizeof *found);
        if (!found) return;
        const WXL_ScriptApi& api = *found;
        const auto ask = [&](const char* who, auto&& call) {
            int said = -1;
            CHECK(As(who, [&] { said = call(); }));
            return said;
        };
        const auto kill = [&](const char* who) {
            CHECK(!As(who, [] { *g_absent = 1; }));
            return LineWith(std::string("extensions: '") + who + "' is disabled");
        };
        const auto during = [&](uint64_t frame, std::function<void()> script)
        { g_widgetObjects[size_t(frame - 1)].script = std::move(script); };
        const auto made = [] { return MakeWidget("", "PlayerModel"); };

        // ---- script types: declared before the first load ----
        const auto declare = [&](const char* who, const char* kind, const char* name, const char* arguments) {
            return ask(who, [&] { return api.DeclareScript(kind, name, arguments); });
        };
        CHECK(declare("served-a", "Frame", "OnStirred", "self,x,y") == WXL_OK && g_scriptTypes["onstirred"].arguments == "self,x,y");
        // Another with the same arguments has it too, for this kind or for one more, and in any case.
        CHECK(declare("served-b", "Frame", "OnStirred", "self,x,y") == WXL_OK &&
              declare("served-b", "Button", "OnSTIRRED", "self,x,y") == WXL_OK && g_scriptTypes.size() == 1 &&
              g_scriptTypes["onstirred"].kinds.size() == 2);
        CHECK(
            declare("served-b", "Frame", "Onstirred", "self,x") == WXL_E_DENIED &&
            Logged("script: 'served-b' does not get the script type Onstirred with the arguments self,x: 'served-a' has it with self,x,y"));
        CHECK(declare("served-b", "PlayerModel", "OnLoaded", nullptr) == WXL_OK && g_scriptTypes["onloaded"].arguments == "self");
        CHECK(declare("served-a", "PlayerModel", "OnLoaded", "self") == WXL_OK);
        CHECK(declare("served-a", "Frame", "OnShow", "self") == WXL_E_DENIED &&
              declare("served-a", "Horse", "OnRun", "self") == WXL_E_DENIED &&
              Logged("script: 'served-a' does not get the script type OnRun for Horse with the arguments self: the client has it, or"));
        {
            const int         asked = g_declared;
            const std::string longest(63, 'n'), more(64, 'n'), list(256, 's');
            for (const auto& [kind, name, arguments] :
                 { std::array<const char*, 3>{ nullptr, "OnRun", "self" }, { "Frame", nullptr, "self" }, { more.c_str(), "OnRun", "self" },
                   { "Frame", more.c_str(), "self" }, { "Frame", "OnRun", list.c_str() } })
                CHECK(declare("served-a", kind, name, arguments) == WXL_E_INVALID_ARGUMENT);
            CHECK(g_declared == asked && declare("served-a", "Frame", longest.c_str(), "self") == WXL_E_DENIED && g_declared == asked + 1);
            CHECK(!As("served-h", [&] { api.DeclareScript("Frame", reinterpret_cast<const char*>(uintptr_t(16)), "self"); }) &&
                  g_declared == asked + 1);
            CHECK(OnThread([&] { CHECK(api.DeclareScript("Frame", "OnRun", "self") == WXL_E_DENIED); }) && g_declared == asked + 1);
        }
        g_stage(1);
        g_stage(2);
        BuildInterface(1, { "SHOW" }, kGlueToc);
        CHECK(g_readySets == 0 && g_buttonSets == 0);

        // ---- run: the frame, then the values, as the client's own and with the security of the function ----
        const uint64_t       stirred = MakeWidget("Stirred", "Frame"), silent = MakeWidget("", "Frame");
        std::vector<Value>   got;
        std::string          under;
        std::function<bool()> does; ///< false: it raises
        const auto give = [&](uint64_t frame, const char* name, const char* taint = nullptr) {
            g_widgetObjects[size_t(frame - 1)].handlers[Lower(name)] = FunctionValue(
                [&](const std::vector<Value>& values) {
                    got   = values;
                    under = g_taint ? g_taint : "clean";
                    const auto now = does; // it may give another
                    return now ? now() : true;
                },
                taint);
        };
        const auto run = [&](const char* who, uint64_t frame, const char* name, std::vector<WXL_ScriptValue> values = {}) {
            const size_t depth = g.stack.size();
            const int    said  = ask(who, [&] { return api.RunScript(frame, name, values.data(), uint32_t(values.size())); });
            CHECK(g.stack.size() == depth || g_contexts > 1);
            return said;
        };
        const auto number = [](double of) {
            WXL_ScriptValue value{};
            return value.type = 3, value.number = of, value;
        };
        give(stirred, "OnStirred");
        {
            WXL_ScriptValue text{}, yes{}, other{}, gone{};
            text.type = 4, text.bytes = "a\0b", text.size = 3;
            yes.type = 1, yes.boolean = 1;
            other.type = gone.type = WXL_SCRIPT_WIDGET, other.handle = silent, gone.handle = 0;
            CHECK(run("served-a", stirred, "OnStirred", { number(3), text, yes, other, gone }) == 1 && got.size() == 6 && under == "clean");
            if (got.size() == 6)
                CHECK(got[0].table == At(stirred).object.table && got[1].number == 3 && got[2].type == 4 &&
                      *got[2].text == std::string("a\0b", 3) && got[3].type == 1 && got[3].boolean &&
                      got[4].table == At(silent).object.table && got[5].type == 0);
        }
        // Declared by one, run by another; and in any case.
        CHECK(run("served-d", stirred, "onstirred") == 1 && got.size() == 1);
        // Called for the script of an addon: the client's own function runs clean, that of an addon as that addon's.
        g_taint = "Caller";
        CHECK(run("served-a", stirred, "OnStirred", { number(1) }) == 1 && under == "clean" && got.size() == 2 && !got[1].taint &&
              g_taint && std::string(g_taint) == "Caller");
        give(stirred, "OnStirred", "Other");
        CHECK(run("served-a", stirred, "OnStirred", { number(1) }) == 1 && under == "Other" && std::string(g_taint) == "Caller");
        g_taint = nullptr;
        CHECK(run("served-a", stirred, "OnStirred") == 1 && under == "Other" && !g_taint);
        give(stirred, "OnStirred");
        // Its error is the client's to tell.
        does = [] { return false; };
        CHECK(run("served-a", stirred, "OnStirred") == 1 && g_handled.size() == 1);
        does = nullptr, got.clear(), g_handled.clear();
        // Nothing to run, and what the client is never asked.
        CHECK(run("served-a", silent, "OnStirred", { number(1) }) == 0 && run("served-a", stirred, "OnShow") == 0 &&
              run("served-a", 0, "OnStirred") == 0 && run("served-a", uint64_t(1) << 40, "OnStirred", { number(1) }) == 0 &&
              run("served-a", stirred, nullptr) == 0 && run("served-a", stirred, std::string(64, 'n').c_str()) == 0 && got.empty());
        CHECK(run("served-a", stirred, "OnStirred", std::vector<WXL_ScriptValue>(99, number(7))) == 1 && got.size() == 100);
        got.clear();
        CHECK(run("served-a", stirred, "OnStirred", std::vector<WXL_ScriptValue>(100, number(7))) == 0 && got.empty());
        // No room on the stack, and no memory for a value: nothing runs, nothing stays there.
        g.room = 0;
        CHECK(run("served-a", stirred, "OnStirred", { number(1) }) == 0);
        g.room = 1, g.raise = &RaiseMemory;
        {
            WXL_ScriptValue text{};
            text.type = 4, text.bytes = "late", text.size = 4;
            g.failAt = g.allocations + 1;
            CHECK(run("served-a", stirred, "OnStirred", { number(1), text }) == 0 && got.empty() && !g_jump);
            g.failAt = 0;
            CHECK(run("served-a", stirred, "OnStirred", { number(1), text }) == 1 && got.size() == 3);
        }
        CHECK(OnThread([&] { CHECK(api.RunScript(stirred, "OnStirred", nullptr, 0) == 0); }));
        CHECK(!As("served-g", [&] { api.RunScript(stirred, "OnStirred", reinterpret_cast<const WXL_ScriptValue*>(uintptr_t(16)), 2); }));
        // One inside another, each with its own values; and the end of its frame, and of its extension, inside.
        {
            std::vector<Value> inner;
            does = [&] {
                does              = nullptr;
                const auto outer  = got;
                const bool ran    = run("served-b", stirred, "OnStirred", { number(8), number(9) }) == 1;
                inner             = got;
                got               = outer;
                return ran;
            };
            CHECK(run("served-a", stirred, "OnStirred", { number(5) }) == 1 && got.size() == 2 && got[1].number == 5 && inner.size() == 3 &&
                  inner[2].number == 9 && g_handled.empty());
            const uint64_t ends = MakeWidget("", "Frame");
            give(ends, "OnStirred");
            WidgetHeard f{ { "f", nullptr }, [](uint64_t) { *g_absent = 1; } };
            CHECK(ask("served-f", [&] { return api.OnTooltipSized(&OnWidgetTold, &f); }) == WXL_OK);
            does = [&] { return EndWidget(ends), g_tooltipSized(stirred), true; };
            CHECK(run("served-f", ends, "OnStirred") == 1 && Told().size() == 1 && Logged("extensions: 'served-f' is disabled"));
            does = nullptr, got.clear();
            CHECK(run("served-a", ends, "OnStirred") == 0 && got.empty());
            // What a disabled extension still runs by its own means does nothing.
            int late = 1;
            As("served-f", [&] { late = api.RunScript(stirred, "OnStirred", nullptr, 0); });
            CHECK(late == 1 && got.empty());
        }

        // ---- the animation of a frame: the last one holds, and goes with its extension ----
        const auto pose = [&](const char* who, uint64_t frame, int32_t animation, int32_t variation = -1) {
            return ask(who, [&] { return api.ModelAnimation(frame, animation, variation); });
        };
        const auto posed = [&](uint64_t frame) { return std::to_string(At(frame).animation) + "/" + std::to_string(At(frame).variation); };
        const uint64_t one = made(), shared = made(), off = made(), failed = made(), room = MakeWidget("", "DressUpModel");
        CHECK(pose("served-b", one, 69) == WXL_OK && posed(one) == "69/-1" && pose("served-b", room, 0, 2) == WXL_OK &&
              posed(room) == "0/2");
        for (const uint64_t wrong : { uint64_t(0), uint64_t(1) << 40, stirred })
            CHECK(pose("served-b", wrong, 69) == WXL_E_DENIED && ask("served-b", [&] { return api.ModelKeep(wrong, 1); }) == WXL_E_DENIED);
        CHECK(pose("served-b", shared, 5) == WXL_OK && pose("served-a", shared, 6) == WXL_OK && pose("served-b", off, 5) == WXL_OK &&
              pose("served-a", off, -1) == WXL_OK && posed(off) == "-1/-1");
        // One that lets it stand again holds nothing: its end leaves the frame as others made it.
        const uint64_t stands = made();
        CHECK(pose("served-b", stands, 5) == WXL_OK && pose("served-b", stands, -1) == WXL_OK && posed(stands) == "-1/-1");
        CHECK(pose("served-b", failed, 5) == WXL_OK && pose("served-a", failed, 70000) == WXL_E_DENIED &&
              pose("served-a", failed, -2) == WXL_E_DENIED && posed(failed) == "5/-1");

        // ---- the model kept while its frame is hidden ----
        const auto keep = [&](const char* who, uint64_t frame, int on) { return ask(who, [&] { return api.ModelKeep(frame, on); }); };
        const uint64_t full = MakeWidget("Full", "PlayerModel"), inside = made();
        CHECK(keep("served-b", one, 7) == WXL_OK && At(one).kept && keep("served-b", shared, 1) == WXL_OK &&
              keep("served-a", shared, 1) == WXL_OK && keep("served-b", off, 1) == WXL_OK && keep("served-a", off, 0) == WXL_OK &&
              !At(off).kept);
        // The script of the frame keeps it for another; one that is refused after the script has run changes nothing.
        during(inside, [&] { CHECK(keep("served-a", inside, 1) == WXL_OK); });
        CHECK(keep("served-b", inside, 1) == WXL_OK && keep("served-b", full, 1) == WXL_E_DENIED);

        // Its end: at the next frame, for what it still holds.
        const std::string taken = kill("served-b");
        CHECK(Has(taken, "3 held animations") && Has(taken, "1 kept models") && posed(one) == "69/-1" && At(one).kept);
        Frames(1);
        CHECK(posed(one) == "-1/-1" && posed(room) == "-1/-1" && posed(failed) == "-1/-1" && posed(shared) == "6/-1" && !At(one).kept &&
              At(shared).kept && At(inside).kept);
        const int sets = g_modelSets;
        Frames(2);
        CHECK(g_modelSets == sets);
        CHECK(OnThread(
                  [&]
                  {
                      CHECK(api.ModelAnimation(one, 1, -1) == WXL_E_DENIED && api.ModelKeep(one, 1) == WXL_E_DENIED &&
                            !api.SliderHeld(one));
                  }) &&
              g_modelSets == sets);

        // ---- the models that can be drawn, and the buttons of the mouse: told to all, inside the client's notice ----
        WidgetHeard a{ { "a", nullptr }, nullptr }, c{ { "c", nullptr }, nullptr }, d{ { "d", nullptr }, nullptr };
        const auto ready = [&](const char* who, WidgetHeard& heard)
        { return ask(who, [&] { return api.OnModelReady(&OnWidgetTold, &heard); }); };
        const auto button = [&](const char* who, WidgetHeard& heard)
        { return ask(who, [&] { return api.OnMouseButton(&OnButtonTold, &heard); }); };
        CHECK(ready("served-a", a) == WXL_OK && g_modelReady && !g_mouseButton && ready("served-c", c) == WXL_OK &&
              ready("served-d", d) == WXL_OK && g_readySets == 1);
        CHECK(button("served-a", a) == WXL_OK && button("served-c", c) == WXL_OK && button("served-d", d) == WXL_OK && g_mouseButton &&
              g_buttonSets == 1);
        CHECK(ask("served-a", [&] { return api.OnModelReady(nullptr, &a); }) == WXL_E_INVALID_ARGUMENT &&
              ask("served-a", [&] { return api.OnMouseButton(nullptr, &a); }) == WXL_E_INVALID_ARGUMENT);
        const std::string first = std::to_string(one);
        a.with = [&](uint64_t frame) { CHECK(api.ModelDisplay(frame, 49) == WXL_OK && api.ModelAnimation(frame, 4, -1) == WXL_OK); };
        ByClient([&] { g_modelReady(one); });
        CHECK(Told() == All("a" + first, "c" + first, "d" + first) && At(one).display == 49 && posed(one) == "4/-1");
        // A script error of one and the frame it ended: the others are told of the same press, clean.
        a.with = [&](uint64_t frame) { EndWidget(frame), g_taint = "Addon", Error(nullptr, "from the press"); };
        const uint64_t pressed = MakeWidget("", "Button");
        ByClient([&] { g_mouseButton(pressed, 1, 1); });
        const std::string there = std::to_string(pressed);
        CHECK(Told() == All("a" + there + "+1", "c" + there + "+1", "d" + there + "+1") && !g_taint &&
              Logged("WXL_ScriptApi::OnMouseButton: 'served-a' let a script error out: Test.lua:7: from the press"));
        a.with = nullptr;
        // A fault stops its extension alone; no frame, and the last button.
        c.with = [](uint64_t) { *g_absent = 1; };
        ByClient([&] { g_mouseButton(0, 5, 0); });
        CHECK(Told() == All("a0-5", "c0-5", "d0-5"));
        const std::string lost = LineWith("extensions: 'served-c' is disabled");
        CHECK(Has(lost, "1 model listeners") && Has(lost, "1 mouse listeners"));
        ByClient([&] { g_mouseButton(0, 2, 1), g_modelReady(shared); });
        CHECK(Told() == All("a0+2", "d0+2", "a" + std::to_string(shared), "d" + std::to_string(shared)));
        CHECK(OnThread([&] {
            CHECK(api.OnModelReady(&OnWidgetTold, &a) == WXL_E_DENIED && api.OnMouseButton(&OnButtonTold, &a) == WXL_E_DENIED);
        }));

        // ---- the mouse past a frame: the last one holds, and goes with its extension, in a combat too ----
        const auto past = [&](const char* who, uint64_t frame, uint32_t flags, uint32_t buttons) {
            return ask(who, [&] { return api.MousePast(frame, flags, buttons); });
        };
        using Past = std::pair<uint32_t, uint32_t>;
        const uint64_t over = MakeWidget("", "Button"), both = MakeWidget("", "Frame"), freed = MakeWidget("", "Frame"),
                       again = MakeWidget("", "Frame"), image = MakeWidget("", "Texture");
        CHECK(past("served-i", over, WXL_MOUSE_NO_CLICKS, 0) == WXL_MOUSE_DONE && At(over).past == Past(2, 0));
        CHECK(past("served-i", both, 0, 1) == WXL_MOUSE_DONE && past("served-a", both, 3, 31) == WXL_MOUSE_DONE &&
              At(both).past == Past(3, 31));
        CHECK(past("served-i", freed, 1, 0) == WXL_MOUSE_DONE && past("served-i", freed, 0, 0) == WXL_MOUSE_DONE &&
              At(freed).past == Past());
        CHECK(past("served-i", over, 4, 0) == WXL_MOUSE_REFUSED && past("served-i", over, 0, 32) == WXL_MOUSE_REFUSED &&
              past("served-i", image, 1, 0) == WXL_MOUSE_REFUSED && past("served-i", 0, 1, 0) == WXL_MOUSE_REFUSED &&
              At(over).past == Past(2, 0));
        g_combat = true, g_taint = "Addon";
        CHECK(past("served-i", over, 1, 0) == WXL_MOUSE_BLOCKED && past("served-i", over, 0, 0) == WXL_MOUSE_BLOCKED &&
              At(over).past == Past(2, 0) && std::string(g_taint) == "Addon");
        // Inside the refusal an extension that is not blocked gives the frame something: it stays.
        g_onRefusal = [&] {
            const char* const found = std::exchange(g_taint, nullptr);
            CHECK(past("served-a", again, 2, 4) == WXL_MOUSE_DONE);
            g_taint = found;
        };
        CHECK(past("served-i", again, 1, 0) == WXL_MOUSE_BLOCKED && At(again).past == Past(2, 4));
        g_taint = nullptr, g_onRefusal = nullptr;
        {
            const int sets = g_pastSets;
            CHECK(OnThread([&] { CHECK(api.MousePast(over, 0, 0) == WXL_MOUSE_REFUSED); }) && g_pastSets == sets);
            CHECK(Has(kill("served-i"), "1 frames the mouse goes past") && At(over).past == Past(2, 0));
            Frames(1);
            CHECK(At(over).past == Past() && At(both).past == Past(3, 31) && At(again).past == Past(2, 4) && g_pastSets == sets + 1);
            g_combat = false;
        }

        // ---- the thumb of a slider ----
        const uint64_t slider = MakeWidget("", "Slider");
        CHECK(!api.SliderHeld(slider) && !api.SliderHeld(0) && !api.SliderHeld(stirred));
        g_widgetObjects[size_t(slider - 1)].held = true;
        CHECK(api.SliderHeld(slider) == 1);

        // ---- a reload, inside a script that an extension runs ----
        does = [&] { return BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc"), true; };
        CHECK(run("served-a", stirred, "OnStirred", { number(1), number(2) }) == 1 && g_gameUp &&
              run("served-a", stirred, "OnStirred") == 0);
        does = nullptr;
        CHECK(kill("served-a").find("held animations") == std::string::npos &&
              LineWith("'served-a' is disabled").find("mouse goes past") == std::string::npos);
        const uint64_t after = made(), late = MakeWidget("", "Frame");
        give(late, "OnStirred");
        CHECK(run("served-d", late, "OnStirred") == 1 && pose("served-d", after, 9) == WXL_OK && g_scriptTypes.size() == 2);
        // The first that had a name is gone, the name is still its.
        CHECK(declare("served-d", "Frame", "OnStirred", "self") == WXL_E_DENIED && Logged("'served-a' has it with self,x,y"));
        Frames(1);
        CHECK(g_modelReady && g_mouseButton && ask("served-e", [&] { return api.OnModelReady(&OnWidgetTold, &a); }) == WXL_OK);
        kill("served-d");
        Frames(1);
        CHECK(g_modelReady && !g_mouseButton && g_buttonSets == 2 && g_readySets == 1 && posed(after) == "-1/-1");
        CHECK(keep("served-e", after, 1) == WXL_OK);
        Told();

        // ---- the client closes: it takes back the rest itself ----
        CHECK(api.OnMouseButton(&OnButtonTold, &a) == WXL_OK); // of the core, whose functions no end of an extension takes back
        Frames(1);
        CHECK(g_mouseButton);
        g_stage(3);
        CHECK(!g_modelReady && !g_mouseButton && At(after).kept);
        PoisonTables();
        CHECK(api.ModelAnimation(after, 1, -1) == WXL_E_DENIED && api.ModelKeep(after, 0) == WXL_E_DENIED &&
              api.OnModelReady(&OnWidgetTold, &a) == WXL_E_DENIED && api.OnMouseButton(&OnButtonTold, &a) == WXL_E_DENIED &&
              !api.SliderHeld(slider) && api.DeclareScript("Frame", "OnStirred", "self,x,y") == WXL_E_DENIED &&
              !api.RunScript(late, "OnStirred", nullptr, 0));
        g_stop();
        CHECK(g_trapped == 0 && g_wrongUses == 0 && FreeLibrary(g_dll));
    }

    /// A client whose "widgets" table ends before set_model_animation, or before set_mouse.
    void TypesOlder(size_t size)
    {
        const bool types = size > offsetof(ext_widgets_api, set_model_animation);
        void (*const trap)() = &Trap;
        for (size_t at = size; at < sizeof g_widgets; at += sizeof trap)
            std::memcpy(reinterpret_cast<char*>(&g_widgets) + at, &trap, sizeof trap);
        g_widgets.struct_size = uint32_t(size);
        StageServed("served-a");
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        const auto* const api = Found<WXL_ScriptApi>(WXL_SCRIPT_API_NAME);
        CHECK(api && api->ModelGiven && !api->MousePast && !api->ModelAnimation == !types && !api->DeclareScript == !types &&
              api->structSize == (types ? offsetof(WXL_ScriptApi, MousePast) : offsetof(WXL_ScriptApi, ModelAnimation)));
        BuildInterface(1, { "SHOW" }, kGlueToc);
        const uint64_t frame = MakeWidget("", "PlayerModel");
        CHECK(As("served-a", [&] { CHECK(api->ModelDisplay(frame, 49) == WXL_OK && !api->RunScript(frame, "OnStirred", nullptr, 0)); }));
        Frames(2);
        BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc");
        g_stage(3);
        PoisonTables();
        g_stop();
        CHECK(g_trapped == 0 && FreeLibrary(g_dll));
    }
}
