// SPDX-License-Identifier: GPL-3.0-or-later
// The 32-bit client's side of the extension loads: the three detours that call the load stages, and what the
// client's part of the core takes back from a disabled extension.

#pragma once

namespace wxl::runtime::extensions
{
    /// Publishes the core's services and attaches the three load seams (InitializeGlobal for "startup",
    /// OpenArchives for "before-archives", engine init for the rest), from DllMain; extensions load in
    /// folder-name order, a failure stops none.
    bool InstallLoader();

    /// Loads the engine-stage extensions on the first call. The device-create seam calls it too: the
    /// client builds its graphics device before it reaches engine initialisation, and a device
    /// extension must be there first.
    void EnsureLoaded();
}
