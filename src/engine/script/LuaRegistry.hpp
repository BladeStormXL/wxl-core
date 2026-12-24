// SPDX-License-Identifier: GPL-3.0-or-later
// The registry of extension script functions, and the two seams that put them into every context.

#pragma once

#include "wxl/abi/Lua.h"

namespace wxl::script
{
    /// Hooks the callback check and the interface load; false (and nothing registered) when either fails.
    bool InstallSeams();

    /// Adds a global script function to the live context and every later one. The name (63 characters
    /// at most) is copied; false for a null argument or a long name. A name added before, with either call, is
    /// replaced.
    bool AddFunction(const char* name, WXL_LuaFunction fn);

    /// The same for a function that reads `value` as its first upvalue, a light userdata: one function for any
    /// number of names, of WXL_SCRIPT_MAX_NAME characters at most (abi/Script.h). False as well when the function
    /// cannot be named to the client's check.
    bool AddClosure(const char* name, WXL_LuaFunction fn, void* value);

    /// The script state closed: the next one gets the functions of AddClosure written once, at its first load.
    void StateClosed();

    /// Lets a script callback of the core's own pass the client's check of script functions, which refuses any
    /// outside its image; it gets no global name. False when the seams are not hooked or the list is full.
    bool AllowCallback(WXL_LuaFunction fn);

    /// Runs `source` (static text) after every interface load, and now on a live context.
    bool AddChunk(const char* name, const char* source);
}
