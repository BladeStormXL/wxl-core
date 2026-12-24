// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.script service's registry: the functions extensions added, each call of one with the result it described,
// and the script functions kept for an extension. It holds no client address and no script state of its own: what
// touches the client is the host's (Host), which also says when the interface in place ends.
//
// A function of an extension reads, describes its result and returns. Nothing the registry does while that function
// is on the stack can raise a script error: the result is pushed, or the error raised, by the host once the call has
// come back from the extension, with Results and Message. A call's record is taken from a pool and given back with
// End; it holds the result's own copies, so no object with a destructor is on the stack when the host raises.

#pragma once

#include "runtime/Owners.hpp"
#include "wxl/abi/Script.h"

#include <cstddef>
#include <cstdint>

namespace wxl::runtime::script
{
    /// What the host does on the client's side. Every member is called on the main thread. The reads of a call and
    /// of a widget never raise a script error; the pushes may, and are only called from Results.
    struct Host
    {
        /// Makes `name` a global script function that calls Begin with `entry`; false when the client refuses.
        bool (*Register)(const char* name, void* entry);

        int (*Top)(void* state);
        int (*Type)(void* state, int index);
        double (*Number)(void* state, int index);
        int (*Boolean)(void* state, int index);
        /// Asked of a string only.
        const char* (*Text)(void* state, int index, size_t* size);
        /// The widget at `index`, 0 for anything else.
        uint64_t (*WidgetAt)(void* state, int index);
        /// Keeps the function at `index`: a number of the host's, 0 for none.
        uint64_t (*Keep)(void* state, int index);
        int (*Secure)(void* state);

        void (*PushNil)(void* state);
        void (*PushBoolean)(void* state, int value);
        void (*PushNumber)(void* state, double value);
        void (*PushText)(void* state, const char* bytes, size_t size);
        /// Pushes the widget; 0, with nothing pushed, for one that no longer answers.
        int (*PushWidget)(void* state, uint64_t widget);

        int (*WidgetAlive)(uint64_t widget);
        const char* (*WidgetType)(uint64_t widget);
        int (*WidgetIs)(uint64_t widget, const char* type);
        /// Valid until the next call of the host.
        const char* (*WidgetName)(uint64_t widget);
        uint64_t (*WidgetParent)(uint64_t widget);
        int (*WidgetShown)(uint64_t widget);
        int (*WidgetVisible)(uint64_t widget);
        int (*WidgetRect)(uint64_t widget, float* left, float* bottom, float* width, float* height);
        float (*WidgetScale)(uint64_t widget);
        float (*WidgetAlpha)(uint64_t widget);

        /// Calls a kept function in a protected call, with the security it was kept with: `push` runs inside the
        /// protected call, pushes the arguments and answers how many. Nonzero when the function returned; its
        /// script error went to the client's error handler.
        int (*CallKept)(uint64_t kept, int (*push)(void* state, void* user), void* user);
        void (*Drop)(uint64_t kept);
    };

    /// Names the host, null for none: the service then answers nothing. Registers what a disabled extension gives
    /// back, once.
    void Bind(const Host* host);

    /// The service's table.
    const WXL_ScriptApi* Api();

    /// How a call ended.
    enum class Outcome
    {
        Returned, ///< Results pushes what it answered
        Failed,   ///< it said Fail: Message is the script error
        Faulted,  ///< a fault or an exception disabled its extension: Message says so
        Disabled, ///< its extension was disabled before: not called, Message says so
    };

    /// One call of an added function.
    struct Call;

    /// Takes the record of a call of `entry` (what Register was given) on `state`. Before the host's protected call:
    /// the record is the caller's until End, whatever leaves that protected call.
    Call* Open(void* entry, void* state);
    /// Runs the function, as its extension's code under the owners' guard. It raises no script error of its own. A
    /// function that raises one by hand (with the script state it was given) leaves it by a jump, over the guard: End
    /// then puts things back.
    void Run(Call* call);
    Outcome OutcomeOf(const Call* call);
    /// The text of the script error: what Fail was given, or the function's name and why it was not run to its end.
    const char* Message(const Call* call);
    /// Pushes the results on `state` with the host's pushes, which may raise; answers how many.
    int Results(Call* call, void* state);
    /// Gives the record back, once the protected call has returned and before the host raises on a path that never
    /// comes back to it. For a function that was left by a jump, the current owner is put back as Open found it.
    void End(Call* call);

    /// The interface in place ends: no function kept from it can be called again, and none is dropped at the host.
    void InterfaceEnded();

    /// How many functions are added.
    uint32_t Added();

    /// Forgets everything, the host included: for a test.
    void Forget();
}
