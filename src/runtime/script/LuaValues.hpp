// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.lua-values service: the walk of a value into a flat list, the checks of a list and its push. It holds no
// client address: the Lua calls it is made of are the host's (Host), one table per client architecture.

#pragma once

#include "wxl/abi/LuaValues.h"

#include <cstddef>
#include <vector>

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

    /// A list with its own copies of its strings. It is moved and never copied: its values name the bytes it holds.
    struct Copy
    {
        std::vector<WXL_LuaValue> values;
        std::vector<uint32_t>     array; ///< at a table's place, its pairs 1 to n in order
        std::vector<char>         bytes;

        Copy()                       = default;
        Copy(Copy&&)                 = default;
        Copy& operator=(Copy&&)      = default;
        Copy(const Copy&)            = delete;
        Copy& operator=(const Copy&) = delete;
    };

    /// Checks a list as PushValue does and copies it, strings included. False for one PushValue would refuse, and with no
    /// memory for the copy: `copy` is then not to be pushed. Nothing of the script state is touched, so this is where
    /// the memory of an extension is read.
    bool CopyList(Copy& copy, const WXL_LuaValue* values, uint32_t count);

    /// Pushes a copy CopyList answered true for, in the host's protected call and under the security of the code that runs,
    /// whoever the current owner is. Nonzero with the one value pushed; 0 with nothing pushed. The copy must stay as it is
    /// until the answer, whatever a push runs meanwhile. No frame of it holds an object with a destructor.
    int PushCopy(void* state, const Copy& copy);

    /// The service's table.
    const WXL_LuaValuesApi* Api();
}
