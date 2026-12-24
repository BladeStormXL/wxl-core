// SPDX-License-Identifier: GPL-3.0-or-later
// Test extension without a hook or a client address: script functions through Interface::AddFunction, a widget kept
// as a handle and a script function kept and called, from a script function and from a frame.

#include "wxl/wxl.hpp"

#include <string>

using namespace wxl;

namespace
{
    Service<Interface> ui;
    Widget             widget;
    ScriptFunction     kept;
    int                alive   = 0; ///< objects of Counted that live now
    bool               atFrame = false;

    struct Counted
    {
        Counted() { ++alive; }
        ~Counted() { --alive; }
    };
}

class Scripts : public Extension
{
    void OnStart() override
    {
        if (!ui)
        {
            Log::Info("no wxl.interface");
            return;
        }
        int  added = 0;
        auto add   = [&added](const char* name, auto f) {
            if (ui->AddFunction(name, f)) ++added;
        };
        for (int i = 0; i < 600; ++i)
        {
            const std::string name = "TS_Many" + std::to_string(i);
            if (ui->AddFunction(name.c_str(), [](ScriptCall& call) { return call.Return(call.Number(1) * 2); })) ++added;
        }
        add("TS_Many7", [](ScriptCall& call) { return call.Return("replaced"); });
        add("TS_Fail", [](ScriptCall& call) {
            const Counted     counted;
            const std::string text = "refused with " + std::to_string(alive) + " object(s) alive";
            return call.Fail(text);
        });
        add("TS_Alive", [](ScriptCall& call) { return call.Return(alive); });
        add("TS_Fault", [](ScriptCall& call) {
            const Counted counted;
            volatile int* nowhere = nullptr;
            *nowhere              = 1;
            return call.Return();
        });
        add("TS_Types", [](ScriptCall& call) {
            return call.Return(call.Count(), call.Type(1), call.Number(1), call.Bool(1), call.Text(1),
                               call.Widget(1).Alive(), call.Function(1).Alive(), call.Secure());
        });
        add("TS_Widget", [](ScriptCall& call) {
            widget = call.Widget(1);
            if (!widget) return call.Fail("a widget is expected");
            const auto box = widget.Rect();
            return call.Return(widget.Name(), widget.Type(), widget.Parent(), widget.Shown(), widget.Visible(),
                               box ? box->width : -1.0f, widget.Scale(), widget.Alpha(), widget.Is("frame"));
        });
        add("TS_Kept", [](ScriptCall& call) {
            // The rectangle first: its layout may end the widget, and the other reads then answer nothing.
            const bool sized = widget.Rect().has_value();
            return call.Return(widget, widget.Alive(), widget.Name(), widget.Type(), sized, widget.Parent().Alive());
        });
        add("TS_Keep", [](ScriptCall& call) {
            kept = call.Function(1);
            return call.Return(kept.Alive());
        });
        add("TS_Call", [](ScriptCall& call) {
            const Counted counted;
            return call.Return(kept.Call(1, "two", widget), kept.Alive());
        });
        add("TS_Drop", [](ScriptCall& call) {
            kept.Drop();
            return call.Return();
        });
        add("TS_AtFrame", [](ScriptCall& call) {
            atFrame = true;
            return call.Return();
        });
        Log::Info("loaded: {} functions added", added);
    }

    void OnUpdate(float, uint32_t) override
    {
        if (!atFrame) return;
        atFrame        = false;
        const bool ran = kept.Call("frame");
        Log::Info("at a frame: the kept function {}, {} object(s) alive", ran ? "returned" : "did not return", alive);
    }
};

Export<Scripts> extension;
