// SPDX-License-Identifier: GPL-3.0-or-later
// The extensions as owners: whose code runs, each call into one under a fault guard, what a fault takes back.

#pragma once

#include "wxl/abi/Common.h"

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace wxl::runtime::owners
{
    /// An extension, numbered from 1 in load order. 0 is the core.
    using Id = uint32_t;
    constexpr Id kCore = 0;

    /// Registers a loaded extension; `folder` (its folder under Extensions\) defaults to its name.
    /// Answers kCore when the table is full.
    Id Add(const char* name, const char* folder = nullptr);

    /// "" for the core.
    const char* Folder(Id owner);

    /// "core" for 0, "?" for an id never added.
    const char* Name(Id owner);

    /// permissions.low_level of its manifest: it may hook functions of the client. The core may.
    void GrantLowLevel(Id owner);
    bool LowLevel(Id owner);

    /// Whether the owner's code is still called. The core always is.
    bool Running(Id owner);

    /// Whose code is innermost on this thread's stack; kCore outside any extension, also after a script error jumped over every Call.
    Id Current();

    /// Says whose code is innermost again, for a host whose client left a Call by a jump (a script error raised from
    /// inside the owner's code, over the guard): `owner` is what Current answered before that Call. It holds while a Call stands.
    void Resume(Id owner);

    /// Which function of an extension a call runs, told from the others of the extension: its address and what it was given, or any two
    /// addresses that are its own. Never read, only compared.
    struct Handler
    {
        const void* fn   = nullptr;
        const void* user = nullptr;

        bool operator==(const Handler&) const = default;
    };

    /// Runs fn(context) as `owner`'s code, under a guard that catches any fault or exception leaving
    /// it: the owner is then disabled and false returned, and the caller goes on as if the call had
    /// returned. The core's own code runs unguarded. `what` names the call for the log ("WXL_Load"). `handler` is for a `what` that
    /// several functions of the extension share.
    bool Call(Id owner, const char* what, void (*fn)(void* context), void* context, const Handler& handler = {});

    /// The same for the last call into an owner, the one that frees its DLL: made whatever the owner's state, also
    /// for one that was disabled on another thread and whose take-back still waits.
    bool CallLast(Id owner, const char* what, void (*fn)(void* context), void* context);

    /// A handler as Call knows it: by the text of `what` when it is not named.
    inline Handler Known(const char* what, const Handler& handler) { return handler == Handler{} ? Handler{ what } : handler; }

    /// Whether a Call of this handler of the owner stands on this thread, the innermost or one further out. Looked for among the 64 outermost.
    bool Runs(Id owner, const Handler& handler);

    /// The DLL of the owner: its code is known from then on, for OnStack; null: no longer. Main thread.
    void HasCode(Id owner, const void* module);

    /// The owner whose own code is innermost on this thread's stack, in a Call or not, as a function of an extension in the place of one of
    /// the client is; and where that code was entered: the start of the outermost of its functions that follow each other there. With a Call
    /// open, only what the innermost one runs is looked at. kCore and null when there is none. It walks the stack: for what is rare. Main
    /// thread.
    struct Entered
    {
        Id          owner = kCore;
        const void* fn    = nullptr;
    };
    Entered OnStack();

    /// The function the innermost Call of this thread runs; the text of its `what` for one that was not named. None outside any Call.
    Handler RunningHandler();
    /// Told on the main thread after each Call of an extension that returned, as `owner`'s `handler`; null: none.
    void OnReturned(void (*fn)(Id owner, const Handler& handler));

    /// For a host that stands on a client whose functions the extensions reach, through the host's services or
    /// directly. The guard asks `fn` at the moment of a fault, on the thread that faulted and before any frame is
    /// unwound: true says the fault was raised while a function of the client ran, whoever called it. The guard then
    /// lets it through as if it were not there: the owner is not disabled, no frame of the client is unwound, and the
    /// fault goes to whatever is outside, which ends the process when nothing is. `fn` only reads. Null: none.
    void SetHostFault(bool (*fn)());

    /// For such a host: a Call may begin while a function of the client runs, when a function of an extension took the place of one that it
    /// calls. What faults inside that Call is the extension's. `leave` is called as each Call of an extension begins and makes the answer
    /// of SetHostFault's function that of a thread outside the client; `back` gets what it answered and puts it back once the Call is over,
    /// however it ends, a script error that jumps over it included. Both only touch the host's own notes. Null: none.
    void SetHostMark(uintptr_t (*leave)(), void (*back)(uintptr_t mark));

    /// What a host keeps of its client over one Call.
    struct Place
    {
        uintptr_t words[16];
    };
    /// For a host whose client keeps a state its own functions put back as they return, the script state and the security
    /// of the code that runs: a fault unwinds their frames, and none of them puts anything back. `note` is called as each
    /// Call of an extension begins, `putBack` with what it noted when a fault ended that Call, once the log has the fault and
    /// before the owner is disabled. A fault in `putBack` itself is told in the log, and it is called once more with
    /// `damaged`: it then puts back what needs nothing of the client's state. The owner is disabled all the same. On the
    /// thread of the Call; null: none.
    void SetPlace(void (*note)(Place& place), void (*putBack)(const Place& place, bool damaged));

    template <class F>
    bool Run(Id owner, const char* what, F&& f, const Handler& handler = {})
    {
        using Fn = std::remove_reference_t<F>;
        return Call(owner, what, [](void* p) { (*static_cast<Fn*>(p))(); },
                    const_cast<void*>(static_cast<const void*>(&f)), handler);
    }

    /// Takes back what an owner holds of one kind; answers how many.
    using TakeBack = uint32_t (*)(Id owner);

    /// Registers a kind of thing Disable takes back, named for the log ("subscriptions").
    void OnDisable(const char* what, TakeBack takeBack);

    /// For code of an owner that is not reached through Call: `stop` is called at the very moment an owner is stopped, on the thread that
    /// stops it, so before what it holds is taken back, which may have to wait. It calls nothing of the client nor of an extension.
    void OnStop(void (*stop)(Id owner));

    /// Stops calling the owner's code and takes back everything registered with OnDisable. Once.
    void Disable(Id owner, const char* reason);

    /// The same at the owner's normal end, once its DLL is unloaded: one line of the log, not an error.
    void Retire(Id owner);

    /// For a host whose lists, and whose client's functions, are one thread's: the calling thread is that one from
    /// now on. A Disable on another thread then stops the owner at once and logs why, and takes nothing back: Call
    /// answers false for that owner without calling it, from any thread, and what it holds waits for TakeBackLate.
    /// A host that never calls this takes back on whatever thread disables.
    void MainThread();

    /// For a host whose client refuses the functions of its main thread for the time of one call it makes: runs fn(context), and
    /// meanwhile, on this thread, the services refuse and say `why` ("while ...", a text that stays), and a Disable stops the owner at
    /// once and takes nothing back, for that would call the client too: it waits for TakeBackLate, as after another thread's.
    void Hold(const char* why, void (*fn)(void*), void* context);

    template <class F>
    void Hold(const char* why, F&& f)
    {
        using Fn = std::remove_reference_t<F>;
        Hold(why, [](void* p) { (*static_cast<Fn*>(p))(); }, const_cast<void*>(static_cast<const void*>(&f)));
    }

    /// What the outermost Hold of the calling thread says; null for none.
    const char* Held();

    /// For a call that a Hold refuses and another thread may make: whether there is one here, and then a line of the log.
    /// `call` names the service and the function, "net: Connected".
    bool RefusedHere(const char* call);

    /// Takes back what the owners that were disabled and still hold everything have, one line of the log each. On the main thread;
    /// answers how many owners.
    uint32_t TakeBackLate();
}
