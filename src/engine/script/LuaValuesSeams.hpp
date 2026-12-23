// SPDX-License-Identifier: GPL-3.0-or-later
// The client's side of the wxl.lua-values service: the client's Lua calls, and the protected call a push runs in.

#pragma once

namespace wxl::script
{
    /// Names this file's functions as the host of the lua-values walk; false, and the walk without a host, when the
    /// client's check of script functions cannot be told of the protected call's function. After InstallSeams.
    bool InstallLuaValuesSeams();
}
