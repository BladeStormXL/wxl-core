// SPDX-License-Identifier: GPL-3.0-or-later
// The client's side of the wxl.script service: the added functions, the script objects as handles, kept functions.

#pragma once

namespace wxl::script
{
    /// Names this file's functions as the host of the script registry and hooks the life of the script objects and
    /// the end of the script state; false, and the registry without a host, when a hook or the client's check of
    /// script functions refuses. After InstallSeams.
    bool InstallScriptSeams();
}
