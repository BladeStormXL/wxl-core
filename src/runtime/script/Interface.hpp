// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.interface service's registry: the events extensions declared, the scripts and the handlers that run around
// an interface load, and the order they run in. It holds no client address: what touches the client is the host's
// (Host), and the host tells it when a table of event names is about to be created and when a load starts and ends.

#pragma once

#include "runtime/Owners.hpp"
#include "wxl/abi/Interface.h"

#include <cstdint>

namespace wxl::runtime::iface
{
    /// What the host does on the client's side. Every member is called on the main thread.
    struct Host
    {
        /// The index of the event called `name` in the interface in place, or -1 when it has none. `hint` is the
        /// index answered last for that name (-1: none yet): the host checks it before it searches.
        int32_t (*IndexOf)(const char* name, int32_t hint);

        /// Raises the event at `index`, called `name`: `push` (null: nothing) runs as `owner`'s code under the
        /// owners' guard and as the client's own script code. WXL_OK; WXL_E_INVALID_ARGUMENT when `push` raised
        /// a script error or `owner` was disabled by a fault in it; WXL_E_NOT_FOUND with no script context.
        int (*Raise)(uint32_t index, const char* name, owners::Id owner, WXL_PushArguments push, void* user);

        /// Runs a script as the client's own code.
        void (*Execute)(const char* name, const char* source);

        /// Runs fn(context) with the client's script taint set aside, and puts it back.
        void (*AsOwn)(void (*fn)(void* context), void* context);
    };

    /// Names the host, null for none: nothing is then ready, raised or run. Registers what a disabled extension
    /// gives back, once.
    void Bind(const Host* host);

    /// The service's table.
    const WXL_InterfaceApi* Api();

    /// A table of `count` event names is about to become the events of interface `where` (WXL_INTERFACE_GLUE or
    /// _GAME). The declared names of that interface the table lacks are appended to a copy, `room` at most, in
    /// declaration order; no name of the table moves. Answers whether `names` and `count` were changed: with
    /// nothing to add they are left as they came. The copy lives until the next call; the names themselves for
    /// the whole session.
    bool Extend(const char**& names, uint32_t& count, uint32_t where, uint32_t room = UINT32_MAX);

    /// A load of `where` (one WXL_INTERFACE_*) is about to start or is over (`when`): the handlers of that
    /// interface in registration order, then its scripts of that moment in registration order. A handler or a
    /// script registered during the walk starts at the next one.
    void Load(uint32_t where, uint32_t when, const char* toc, const char* addon);

    /// The calling thread is the client's main thread. A host calls it before it loads an extension, when it stands
    /// on that thread for certain; without it the thread is known from the first table of names or load on.
    void MainThread();

    /// Why no function of the client is to be called now, for a line of the log: "off the main thread", or what the owners' Holding
    /// says. Null when one may be; any thread may while the main one is not known.
    const char* Refusal();

    /// Whether functions of the client may be called now: Refusal has nothing to say.
    bool IsMainThread();

    /// How many events are declared for an interface.
    uint32_t Declared(uint32_t where);

    /// Forgets every event, script and handler, the host and the main thread: for a test.
    void Forget();
}
