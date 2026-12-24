// SPDX-License-Identifier: GPL-3.0-or-later
// Test extension without a hook or a client address: script functions through Interface::AddFunction, a widget kept
// as a handle and a script function kept and called, from a script function, from a frame and from a call the core
// does not make (Test_CallKept), and an object with methods given to the scripts (TS.New). TS_Raise raises a script error by hand, which the header forbids; TS_CallBad hands
// FunctionCall a pointer that cannot be read; TS_Take and TS_TakeLua give one name to wxl.script and to wxl.lua.

#include "wxl/wxl.hpp"

#include <string>

using namespace wxl;

namespace
{
    Service<Interface> ui;
    Widget             widget;
    ScriptFunction     kept;
    ScriptFunction     heard; ///< what TS_Hear keeps, for Is and Forward
    int                alive   = 0; ///< objects of Counted that live now
    bool               atFrame = false;

    /// What TS.New gives the scripts.
    struct Thing
    {
        int value = 0;
        ~Thing() { ++thingsEnded; }
        static inline int thingsEnded = 0;
    };
    ScriptType<Thing>   things;
    ScriptObject<Thing> thing; ///< the last one made, until TS.Let

    struct Counted
    {
        Counted() { ++alive; }
        ~Counted() { --alive; }
    };

    const WXL_LuaApi* LuaTable()
    {
        return static_cast<const WXL_LuaApi*>(Api()->GetInterface(WXL_LUA_API_NAME, WXL_LUA_API_VERSION));
    }

    int __cdecl FromLua(void* state)
    {
        LuaTable()->PushString(state, "lua");
        return 1;
    }

    /// No object with a destructor: the script error is a jump out of it.
    void __cdecl Raise(WXL_ScriptCall* call)
    {
        const WXL_ScriptApi* script = detail::ScriptApi();
        LuaTable()->Error(script->State(call), "raised by hand");
    }

    void __cdecl CallBad(WXL_ScriptCall* call)
    {
        const WXL_ScriptApi*   script = detail::ScriptApi();
        const WXL_KeptFunction held   = script->Function(call, 1);
        script->FunctionCall(held, reinterpret_cast<const WXL_ScriptValue*>(uintptr_t(8)), 2);
    }
}

/// For the test: the kept function called from outside any call of the core, and the owner the core then sees.
extern "C" WXL_EXPORT int Test_CallKept(void) { return kept.Call("outside") ? 1 : 0; }
extern "C" WXL_EXPORT uint32_t Test_Self(void) { return Api() ? Api()->Self() : 0xFFFFFFFF; }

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
        add("TS_Hear", [](ScriptCall& call) {
            heard = call.Function(1);
            return call.Return(heard.Alive(), heard.Is(call, 1), ScriptFunction::CanForward());
        });
        add("TS_Is", [](ScriptCall& call) { return call.Return(heard.Is(call, 1), heard.Is(call, 2), call.Secure()); });
        // TS_Tell(word, ...): the function kept hears nil then what follows the word, then "again" and the same.
        add("TS_Tell", [](ScriptCall& call) {
            const Counted counted;
            const int     before = call.Count();
            const bool    once   = heard.Forward(call, 2, nullptr);
            const bool    twice  = heard.Forward(call, 2, "again");
            Log::Info("tell: {} {}, {} then {} argument(s), text '{}', is {}, below one {}", once, twice, before, call.Count(),
                      call.Text(1), heard.Is(call, 1), heard.Forward(call, 0));
            return call.Return(once, twice, call.Count());
        });
        add("TS_Drop", [](ScriptCall& call) {
            kept.Drop();
            return call.Return();
        });
        add("TS_AtFrame", [](ScriptCall& call) {
            atFrame = true;
            return call.Return();
        });
        add("TS_Take", [](ScriptCall& call) {
            const std::string name(call.Text(1));
            return call.Return(bool(ui->AddFunction(name.c_str(), [](ScriptCall& inner) { return inner.Return("script"); })));
        });
        add("TS_TakeLua", [](ScriptCall& call) {
            const std::string name(call.Text(1));
            return call.Return(LuaTable()->RegisterFunction(name.c_str(), &FromLua) != 0);
        });
        things = ui->AddType<Thing>("thing",
                                    ScriptMethod("Value", [](Thing& self, ScriptCall& call) { return call.Return(self.value, call.Count()); }),
                                    ScriptMethod("Drop", [](Thing&, ScriptCall& call) {
                                        const Counted counted;
                                        thing.Release(); // its own object: it lives to the end of the method
                                        return call.Fail("dropped");
                                    }));
        add("TS.New", [](ScriptCall& call) {
            thing = things.New(static_cast<int>(call.Number(1)));
            return call.Return(thing, thing);
        });
        add("TS.Is", [](ScriptCall& call) { return call.Return(thing.Id() && call.Object<Thing>(1) == thing, thing, thing.Alive()); });
        add("TS.Let", [](ScriptCall& call) {
            thing.Release();
            return call.Return();
        });
        add("TS.Ended", [](ScriptCall& call) { return call.Return(Thing::thingsEnded); });
        if (detail::ScriptApi()->AddFunction("TS_Raise", &Raise) == WXL_OK) ++added;
        if (detail::ScriptApi()->AddFunction("TS_CallBad", &CallBad) == WXL_OK) ++added;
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
