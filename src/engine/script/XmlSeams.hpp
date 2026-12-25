// SPDX-License-Identifier: GPL-3.0-or-later
// The client's side of the wxl.xml service: the levels of the interface files as the loader reads them, the nodes,
// and what a word does on a widget.

#pragma once

namespace wxl::script
{
    /// Names this file's functions as the host of the registry of words and hooks the loader of the interface
    /// files; false, and the registry without a host, when a hook refuses. After InstallScriptSeams, whose widgets
    /// it uses.
    bool InstallXmlSeams();
}
