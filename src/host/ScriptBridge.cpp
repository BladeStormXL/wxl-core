// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.script service over a 64-bit client's "lua", "interface" and "widgets" tables: the registry
// (runtime/script/Script.hpp) keeps the functions, the calls and the kept functions, the client does the rest.
//
// A call. The client calls Dispatch from a script function of its own, unprotected. Dispatch enters the client's
// protected call, and Trampoline, inside it, has the registry run the extension's function under the owners' guard.
// That function only reads and describes its result, so it comes back, its destructors run, and no frame of an
// extension is on the stack when Trampoline pushes the result or raises the error it described. A push that fails
// and the error are jumps to the protected call, over Trampoline alone, which holds no object with a destructor;
// Dispatch then gives the call's record back and answers the -1 that has the client raise the value again.
//
// A kept function is the client's: it keeps it, calls it in a protected call under the taint it was kept with (the
// taint in place when it was kept without one), puts the taint back and sends an error to its error handler. The
// host only passes the arguments, pushed inside that protected call.
//
// A client without "widgets", or whose "lua" table ends before keep_function, still gets the functions: a widget
// and a function argument then read as none, with one line in the log.

#include "host/Bridges.hpp"

#include "common/Log.hpp"
#include "host/ClientTables.hpp"
#include "runtime/Owners.hpp"
#include "runtime/extensions/Services.hpp"
#include "runtime/script/Script.hpp"

namespace
{
    namespace lua     = wxl::host::client::lua;
    namespace ui      = wxl::host::client::ui;
    namespace widgets = wxl::host::client::widgets;
    namespace script  = wxl::runtime::script;
    namespace owners  = wxl::runtime::owners;

    /// One call of an added function; a call made from inside another has its own.
    struct Calling
    {
        void*         state;
        void*         entry;
        int           args;
        int           answer; ///< the protected call's: the count of results, or -1
        script::Call* call;
    };

    /// What the protected call calls. A script error leaves it by a jump: no object with a destructor here, and the
    /// extension's function has returned by then.
    int Trampoline(void* state, void* context)
    {
        auto* c = static_cast<Calling*>(context);
        script::Run(c->call);
        if (script::OutcomeOf(c->call) != script::Outcome::Returned) lua::Error(state, script::Message(c->call));
        return script::Results(c->call, state);
    }

    /// What the client's own script function calls for an added name.
    int Dispatch(void* state, void* user)
    {
        // Once the client's tables are let go nothing can be read, pushed or raised: no result.
        if (!wxl::host::client::g_lua) return 0;
        // The record is taken here, outside the protected call: a function that raises a script error by hand jumps
        // over the registry, and End still finds the record and puts the current owner back.
        Calling c{ state, user, lua::Top(state), 0, script::Open(user, state) };
        c.answer = lua::Protect(state, c.args, &Trampoline, &c);
        script::End(c.call);
        return c.answer;
    }

    bool Register(const char* name, void* entry) { return ui::RegisterFunction(name, &Dispatch, entry) != 0; }

    bool g_toldWidgets = false, g_toldKept = false;

    uint64_t WidgetAt(void* state, int index)
    {
        if (wxl::host::client::g_widgets) return widgets::FromScript(state, index);
        if (!g_toldWidgets) WLOG_WARN("script: this client has no \"widgets\" table: a widget argument reads as none");
        g_toldWidgets = true;
        return 0;
    }

    uint64_t Keep(void* state, int index)
    {
        if (lua::HasKept()) return lua::Keep(state, index);
        if (!g_toldKept)
            WLOG_WARN("script: this client keeps no script function (its \"lua\" table ends before keep_function): a "
                      "function argument reads as none");
        g_toldKept = true;
        return 0;
    }

    const char* Text(void* state, int index, size_t* size) { return lua::ToLString(state, index, size); }
    void        PushText(void* state, const char* bytes, size_t size) { lua::PushLString(state, bytes, size); }
    int         PushWidget(void* state, uint64_t widget) { return widgets::Push(state, widget) > 0 ? 1 : 0; }
    int         CallKept(uint64_t kept, int (*push)(void*, void*), void* user) { return lua::CallKept(kept, push, user); }

    const script::Host g_host = {
        &Register,        &lua::Top,        &lua::Type,        &lua::ToNumber,     &lua::ToBoolean,   &Text,
        &WidgetAt,        &Keep,            &lua::IsSecure,    &lua::PushNil,      &lua::PushBoolean, &lua::PushNumber,
        &PushText,        &PushWidget,      &widgets::Alive,   &widgets::Type,     &widgets::IsType,  &widgets::Name,
        &widgets::Parent, &widgets::Shown,  &widgets::Visible, &widgets::Rect,     &widgets::Scale,   &widgets::Alpha,
        &CallKept,        &lua::Drop,
    };
}

namespace wxl::host
{
    bool PublishScript()
    {
        if (!client::g_lua || !client::g_interface) return false;
        script::Bind(&g_host);
        runtime::extensions::PublishInterface(WXL_SCRIPT_API_NAME, WXL_SCRIPT_API_VERSION,
                                              const_cast<WXL_ScriptApi*>(script::Api()));
        return true;
    }

    void WithdrawScript() { script::Bind(nullptr); }
}
