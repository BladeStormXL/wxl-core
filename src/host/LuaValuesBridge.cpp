// SPDX-License-Identifier: GPL-3.0-or-later
// A 64-bit client's Lua behind the lua-values walk (runtime/script/LuaValues.hpp), over its "lua" table. Reading is
// made of calls that do not raise for the values the walk gives them; pushing runs inside the client's protected
// call. A push reads nothing of the script state, so no taint rises in it and the call leaves the taint as found: a
// finalizer that a collection step runs in it leaves none, whether it returns or raises. The read runs in the call the
// extension's function runs in: what an addon wrote in a table tells its taint there, and that call leaves it on the
// script it was called from.

#include "host/Bridges.hpp"

#include "common/Log.hpp"
#include "host/ClientTables.hpp"
#include "host/SaidOnce.hpp"
#include "runtime/extensions/Services.hpp"
#include "runtime/script/LuaValues.hpp"

namespace
{
    namespace lua = wxl::host::client::lua;

    /// The slots the walk is promised in the protected call's frame.
    constexpr int kFreeSlots = 20;

    struct Protected
    {
        int (*body)(void* state, void* context);
        void* context;
        int   kept;
    };

    /// What the protected call calls: its one result is the value `body` left on top. A script error leaves it by a
    /// jump.
    int Trampoline(void* state, void* context)
    {
        auto* call = static_cast<Protected*>(context);
        if (lua::CheckStack(state, kFreeSlots)) call->kept = call->body(state, call->context);
        if (call->kept) return 1;
        lua::SetTop(state, 0);
        return 0;
    }

    int Protect(void* state, int (*body)(void* state, void* context), void* context)
    {
        const int top = lua::Top(state);
        Protected call{ body, context, 0 };
        const wxl::host::said::Handler asked{ wxl::runtime::owners::Current(), "lua-values", reinterpret_cast<const void*>(body) };
        const int                      results = lua::Protect(state, 0, &Trampoline, &call);
        if (results >= 0) wxl::host::said::Well(asked);
        if (results == 1 && call.kept) return 1;
        if (results < 0)
        {
            const char* message = lua::Type(state, -1) == 4 ? lua::ToLString(state, -1, nullptr) : nullptr;
            if (wxl::host::said::First(asked))
                WLOG_ERROR("lua-values: a value of '%s' is not pushed, a script error was raised while it was built: %s",
                           wxl::runtime::owners::Name(asked.owner), message ? message : "?");
        }
        lua::SetTop(state, top);
        return 0;
    }

    int IsSecure(void* state) { return lua::IsSecure(state) ? 1 : 0; }

    const wxl::runtime::luavalues::Host g_host = {
        &lua::Top,     &lua::SetTop,      &lua::CheckStack, &lua::Type,        &lua::ToBoolean,   &lua::ToNumber,
        &lua::ToLString, &lua::Next,      &lua::RawGetI,    &lua::PushNil,     &lua::PushBoolean, &lua::PushNumber,
        &lua::PushLString, &lua::CreateTable, &lua::RawSet, &Protect,          &IsSecure,
    };
}

namespace wxl::host
{
    bool PublishLuaValues()
    {
        if (!client::g_lua) return false;
        runtime::luavalues::Bind(&g_host);
        runtime::extensions::PublishInterface(WXL_LUA_VALUES_API_NAME, WXL_LUA_VALUES_API_VERSION,
                                              const_cast<WXL_LuaValuesApi*>(runtime::luavalues::Api()));
        return true;
    }

    void WithdrawLuaValues() { runtime::luavalues::Bind(nullptr); }
}
