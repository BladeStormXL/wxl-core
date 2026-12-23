// SPDX-License-Identifier: GPL-3.0-or-later
// The settings sets and the script functions that reach them by name: WXL_Settings_List, _IsAvailable, _Get, _Set,
// _GetAll, _ApplyPreset, _Save, and WXL_Command behind /wxl. It holds no client address: the Lua calls it is made of
// are the host's (Host), one table per client architecture.

#pragma once

#include "runtime/Owners.hpp"
#include "wxl/abi/Lua.h"

#include <cstdint>

namespace wxl::runtime::luasettings
{
    /// The host's Lua. Indices are Lua's: one-based, or from the top when negative. Every member is called on the
    /// main thread, inside a script function, with the state that function was given. Any push, createTable, rawSet,
    /// checkStack or a toString of a number may raise a script error, which leaves the script function by a jump.
    struct Host
    {
        int (*top)(void* state);                    ///< lua_gettop
        void (*setTop)(void* state, int index);     ///< lua_settop
        int (*checkStack)(void* state, int extra);  ///< lua_checkstack: nonzero when `extra` more slots are there
        int (*type)(void* state, int index);        ///< lua_type
        int (*toBoolean)(void* state, int index);   ///< lua_toboolean
        double (*toNumber)(void* state, int index); ///< lua_tonumber
        const char* (*toString)(void* state, int index); ///< lua_tolstring; asked of a string or a number
        void (*pushNil)(void* state);
        void (*pushBoolean)(void* state, int value);
        void (*pushNumber)(void* state, double value);
        void (*pushString)(void* state, const char* text); ///< lua_pushstring
        void (*createTable)(void* state, int array, int records);
        void (*rawSet)(void* state, int table);     ///< lua_rawset
    };

    /// Names the host; before the first script function runs.
    void Bind(const Host* host);

    struct Function
    {
        const char*     name;
        WXL_LuaFunction fn;
    };

    /// The script functions, for the host to register as its own: the seven WXL_Settings_*, then WXL_Command.
    constexpr uint32_t kSettingsFunctions = 7, kFunctions = 8;
    const Function*    Functions();

    /// The script that makes /wxl of WXL_Command, and its name; to run after a load of the game interface.
    extern const char* const kSlashName;
    extern const char* const kSlashSource;

    /// Adds a set, or replaces the one of the same name; false for a bad set or a full table (32). The callbacks of
    /// a set of the core (owners::kCore) are called as they are, and the set stays for the session. Those of an
    /// extension's set run as that extension under the owners' guard: a fault disables it, and the function that
    /// called answers nil or false.
    bool Add(const WXL_SettingsSet* set, owners::Id owner);

    /// The sets registered, in registration order.
    uint32_t               Count();
    const WXL_SettingsSet* At(uint32_t index);

    /// Forgets the sets of an extension; how many. For owners::OnDisable.
    uint32_t TakeBack(owners::Id owner);
}
