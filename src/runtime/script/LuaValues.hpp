// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.lua-values service: the walk of a value into a flat list, the checks of a list and its push. It holds no
// client address: the Lua calls it is made of are the host's (Host), one table per client architecture.

#pragma once

#include "wxl/abi/LuaValues.h"

#include <cstddef>

namespace wxl::runtime::luavalues
{
    /// The host's Lua. Indices are Lua's: one-based, or from the top when negative. Every member is called on the
    /// main thread, with the state the extension gave.
    struct Host
    {
        int (*top)(void* state);                 ///< lua_gettop
        void (*setTop)(void* state, int index);  ///< lua_settop
        int (*checkStack)(void* state, int extra); ///< lua_checkstack: nonzero when `extra` more slots are there
        int (*type)(void* state, int index);     ///< lua_type
        int (*toBoolean)(void* state, int index); ///< lua_toboolean
        double (*toNumber)(void* state, int index); ///< lua_tonumber; asked of a number only
        /// lua_tolstring; asked of a string only, so that no value is ever converted where it stands
        const char* (*toLString)(void* state, int index, size_t* length);
        int (*next)(void* state, int table);     ///< lua_next
        void (*rawGetI)(void* state, int table, int n); ///< lua_rawgeti
        void (*pushNil)(void* state);            ///< lua_pushnil
        void (*pushBoolean)(void* state, int value); ///< lua_pushboolean
        void (*pushNumber)(void* state, double value); ///< lua_pushnumber
        void (*pushLString)(void* state, const char* bytes, size_t length); ///< lua_pushlstring
        void (*createTable)(void* state, int array, int records); ///< lua_createtable
        void (*rawSet)(void* state, int table);  ///< lua_rawset

        /// Runs body(state, context) inside a protected call, on a stack frame of its own with 20 free slots at
        /// least. `body` answers nonzero when it left the one value to keep on top. Nonzero: `body` answered so, and
        /// the value is now on top of the caller's stack, pushed under the taint of the code that runs. Zero: `body`
        /// answered zero, or a script error was raised in it; the stack is as found. No frame between this call and
        /// `body` may hold an object with a destructor when the host's errors are jumps.
        int (*protect)(void* state, int (*body)(void* state, void* context), void* context);

        /// Nonzero while the script code that runs is the host's own.
        int (*isSecure)(void* state);
    };

    /// Names the host, null for none: every call is then refused.
    void Bind(const Host* host);

    /// The service's table.
    const WXL_LuaValuesApi* Api();
}
