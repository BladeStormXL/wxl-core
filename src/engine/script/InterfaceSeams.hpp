// SPDX-License-Identifier: GPL-3.0-or-later
// The client's side of the wxl.interface service: the event names an interface is created with, where an event
// stands in the client's table, and how one is raised.

#pragma once

namespace wxl::script
{
    /// Hooks FrameScript_CreateEvents and names this file's functions as the interface registry's host; false, and
    /// the registry without a host, when the hook fails. After InstallSeams.
    bool InstallInterfaceSeams();
}
