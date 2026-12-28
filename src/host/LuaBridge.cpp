// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.lua service over a 64-bit client's "lua" and "interface" tables.
//
// The client refuses to call a script function outside its own code, so an extension's function is never given to
// it: the client registers a function of its own that calls Dispatch below with the entry. From there the call is
// contained: the owners' guard, the client's protected call, Trampoline, the owners' guard again, the extension's
// function.
//  - A script error raised in the extension's function (Error, or a push that fails) is a jump to the protected
//    call. It crosses the inner guard, whose owner is the one the outer guard set too; the outer guard returns
//    normally and puts back the owner it found. Dispatch then answers -1 and the client raises the value again.
//  - A fault in the extension's function is caught by the inner guard, before any frame of the client's Lua is left:
//    the extension is disabled and Trampoline raises a script error.
//  - The function of a disabled extension is not called: a script error says so.
//  - The count the function answers is checked against its stack: a negative one, or more than the values there, is
//    a script error that names the function. The client would take -1 as the order to raise the value on top.
//  - What an addon wrote and the function read, in a table of its arguments, tells its taint to the script that called
//    (lua::Protect).
// No frame the jump crosses holds an object with a destructor.

#include "host/Bridges.hpp"

#include "common/Log.hpp"
#include "host/ClientTables.hpp"
#include "runtime/Owners.hpp"
#include "runtime/extensions/Services.hpp"
#include "runtime/script/SettingsFunctions.hpp"
#include "wxl/abi/Lua.h"

#include <cstdio>
#include <cstring>
#include <deque>

namespace
{
    namespace lua    = wxl::host::client::lua;
    namespace ui     = wxl::host::client::ui;
    namespace owners = wxl::runtime::owners;

    struct Entry
    {
        char            name[64];
        owners::Id      owner;
        WXL_LuaFunction fn;
    };
    /// Never moved, never freed: the client's functions point at them for the whole session.
    std::deque<Entry> g_entries;

    /// One call of a registered function; a call made from inside another has its own.
    struct Calling
    {
        void*        state;
        const Entry* entry;
        int          args;
        int          answer; ///< the protected call's: the count of results, or -1
        int          results;
        void*        inner;  ///< the state the protected function runs with
    };

    void RunExtension(void* context)
    {
        auto* c    = static_cast<Calling*>(context);
        c->results = c->entry->fn(c->inner);
    }

    int RaiseBody(void* state, void* message)
    {
        lua::Error(state, static_cast<const char*>(message));
        return 0;
    }

    /// Leaves on top the error value of `message`, with the position of the calling script, in place of the top
    /// `args` values; answers the -1 that has the client raise it.
    int Raise(void* state, int args, const char* what, const char* name)
    {
        char message[160];
        std::snprintf(message, sizeof message, "%s: %s", name, what);
        lua::Protect(state, args, &RaiseBody, message);
        return -1;
    }

    /// What the protected call calls. A script error leaves it by a jump.
    int Trampoline(void* state, void* context)
    {
        auto* c  = static_cast<Calling*>(context);
        c->inner = state;
        if (!owners::Call(c->entry->owner, c->entry->name, &RunExtension, c))
        {
            char message[160];
            std::snprintf(message, sizeof message, "%s: its extension faulted and is disabled", c->entry->name);
            lua::Error(state, message);
        }
        const int held = lua::Top(state);
        if (c->results < 0 || c->results > held)
        {
            char message[160];
            std::snprintf(message, sizeof message, "%s: it answered %d result(s) with %d value(s) on its stack", c->entry->name,
                          c->results, held);
            lua::Error(state, message);
        }
        return c->results;
    }

    void RunProtected(void* context)
    {
        auto* c   = static_cast<Calling*>(context);
        c->answer = lua::Protect(c->state, c->args, &Trampoline, c);
    }

    /// What the client's own script function calls for a registered name.
    int Dispatch(void* state, void* user)
    {
        const auto* entry = static_cast<const Entry*>(user);
        // Once the client's tables are let go nothing can be read, pushed or raised: no result.
        if (!wxl::host::client::g_lua) return 0;
        const int   args  = lua::Top(state);
        if (!owners::Running(entry->owner)) return Raise(state, args, "its extension is disabled", entry->name);
        Calling c{ state, entry, args, 0, 0, nullptr };
        if (!owners::Call(entry->owner, entry->name, &RunProtected, &c))
        {
            // A fault outside the extension's function, in the protected call itself: its frames are gone.
            WLOG_ERROR("lua: %s: a fault in the protected call around the function; the script state may not recover",
                       entry->name);
            return Raise(state, 0, "a fault around its call", entry->name);
        }
        return c.answer;
    }

    int __cdecl ApiRegisterFunction(const char* name, WXL_LuaFunction fn)
    {
        if (!wxl::host::client::g_interface || !name || !*name || !fn || std::strlen(name) >= sizeof Entry{}.name) return 0;
        if (owners::RefusedHere("lua: RegisterFunction")) return 0;
        Entry* e = nullptr;
        for (Entry& held : g_entries)
            if (std::strcmp(held.name, name) == 0) e = &held;
        const bool added = !e;
        if (added)
        {
            g_entries.emplace_back();
            e = &g_entries.back();
            std::strcpy(e->name, name);
        }
        const Entry before = *e;
        e->owner           = owners::Current();
        e->fn              = fn;
        // The client writes it into the context in place and into every later one.
        if (!ui::RegisterFunction(e->name, &Dispatch, e))
        {
            if (!added) *e = before;
            else g_entries.pop_back();
            WLOG_WARN("lua: %s is refused by the client", name);
            return 0;
        }
        WLOG_INFO("lua: %s registered by '%s'", e->name, owners::Name(e->owner));
        return 1;
    }

    /// The set is the calling extension's: its callbacks run as it, and it is taken back with it.
    int __cdecl ApiRegisterSettings(const WXL_SettingsSet* set)
    {
        if (owners::RefusedHere("lua: RegisterSettings")) return 0;
        return wxl::runtime::luasettings::Add(set, owners::Current()) ? 1 : 0;
    }

    // A fault of the client on what an extension hands it is the client's and ends it: a script state that is null
    // is refused here, where the test costs nothing.
    int __cdecl ApiArgCount(void* state) { return state ? lua::Top(state) : 0; }
    int __cdecl ApiType(void* state, int i) { return state ? lua::Type(state, i) : 0; }
    double __cdecl ApiToNumber(void* state, int i) { return state ? lua::ToNumber(state, i) : 0; }
    const char* __cdecl ApiToString(void* state, int i) { return state ? lua::ToLString(state, i, nullptr) : nullptr; }
    int __cdecl ApiToBoolean(void* state, int i) { return state && lua::ToBoolean(state, i) ? 1 : 0; }
    void __cdecl ApiPushNil(void* state) { if (state) lua::PushNil(state); }
    void __cdecl ApiPushNumber(void* state, double v) { if (state) lua::PushNumber(state, v); }
    void PushText(void* state, const char* v) { lua::PushLString(state, v ? v : "", v ? std::strlen(v) : 0); }
    void __cdecl ApiPushString(void* state, const char* v) { if (state) PushText(state, v); }
    void __cdecl ApiPushBoolean(void* state, int v) { if (state) lua::PushBoolean(state, v != 0); }
    void __cdecl ApiNewTable(void* state) { if (state) lua::CreateTable(state, 0, 0); }

    /// t[key] = value on the table at the top: key and value pushed above it, then a raw set at -3.
    void __cdecl ApiSetFieldNumber(void* state, const char* key, double v)
    {
        if (!state) return;
        PushText(state, key);
        lua::PushNumber(state, v);
        lua::RawSet(state, -3);
    }
    void __cdecl ApiSetFieldString(void* state, const char* key, const char* v)
    {
        if (!state) return;
        PushText(state, key);
        PushText(state, v);
        lua::RawSet(state, -3);
    }
    void __cdecl ApiSetFieldBoolean(void* state, const char* key, int v)
    {
        if (!state) return;
        PushText(state, key);
        lua::PushBoolean(state, v != 0);
        lua::RawSet(state, -3);
    }
    void __cdecl ApiError(void* state, const char* message) { if (state) lua::Error(state, message ? message : "error"); }

    const WXL_LuaApi g_api = {
        sizeof(WXL_LuaApi), WXL_LUA_API_VERSION, &ApiRegisterFunction, &ApiRegisterSettings, &ApiArgCount,
        &ApiType,           &ApiToNumber,        &ApiToString,         &ApiToBoolean,        &ApiPushNil,
        &ApiPushNumber,     &ApiPushString,      &ApiPushBoolean,      &ApiNewTable,         &ApiSetFieldNumber,
        &ApiSetFieldString, &ApiSetFieldBoolean, &ApiError,
    };
}

namespace wxl::host
{
    bool PublishLua()
    {
        if (!client::g_lua || !client::g_interface) return false;
        runtime::extensions::PublishInterface(WXL_LUA_API_NAME, WXL_LUA_API_VERSION, const_cast<WXL_LuaApi*>(&g_api));
        return true;
    }

    bool AddScriptFunction(const char* name, int (*fn)(void* state)) { return ApiRegisterFunction(name, fn) != 0; }
}
