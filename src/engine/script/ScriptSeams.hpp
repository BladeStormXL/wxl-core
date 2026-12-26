// SPDX-License-Identifier: GPL-3.0-or-later
// The client's side of the wxl.script service: the added functions, the script objects as handles, kept functions.

#pragma once

#include <cstddef>
#include <cstdint>

namespace wxl::script
{
    /// Names this file's functions as the host of the script registry and hooks the life of the script objects and
    /// the end of the script state; false, and the registry without a host, when a hook or the client's check of
    /// script functions refuses. After InstallSeams.
    bool InstallScriptSeams();

    // ---- the widgets, for the other seams of the core ----------------------------------------------------------

    /// The handle of a script object, which gets its table when no script has seen it yet, as the client's own
    /// GetParent gives a parent one; 0 without a script state.
    uint64_t WidgetOf(void* object);
    /// The object of a handle that still answers; null otherwise.
    void* ObjectOfWidget(uint64_t widget);
    /// Pushes the table of the widget; false, with nothing pushed, for one that no longer answers.
    bool PushWidgetTable(void* state, uint64_t widget);
    /// The widget the table at `index` is, 0 for anything else. It leaves lua_tainted as it found it.
    uint64_t WidgetAtIndex(void* state, int index);
    /// What hears the end of a script object (before its handle stops answering), and the end of the script state.
    /// One listener of each; null for none.
    void OnObjectGone(void (*gone)(void* object));
    void OnStateEnded(void (*ended)());

    /// Runs fn(context), code of an extension that hears a load, as the client's own: the taint in place set aside, no
    /// collection step due, inside lua_pcall. False when a script error left it, its text then in `error`. The taint, the
    /// stack and the pace of the collector are as found after it. Without a script state only the taint is set aside.
    bool RunAside(void (*fn)(void* context), void* context, char* error, size_t size);
}
