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
    /// One method of a type, as the host is given it.
    struct HostMethod
    {
        const char* name;
        void*       entry;
    };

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
        /// Keeps the value at `index`, a function or a table or userdata whose metatable has a `__call` that is a
        /// function: a number of the host's, 0 for anything else. It leaves the security in place as it found it.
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
        /// protected call, pushes the arguments and answers how many, or less than 0 with nothing pushed when the stack
        /// has no room for them: the function is then not called, and the answer is 0. Nonzero when the function
        /// returned; its script error went to the client's error handler.
        int (*CallKept)(uint64_t kept, int (*push)(void* state, void* user), void* user);
        void (*Drop)(uint64_t kept);

        // ---- objects: null members for a client that has none ---------------------------------------------------

        /// Whether Register takes "Table.Name"; null: it does not.
        bool (*TakesTables)();
        /// Makes a type whose methods call Begin with their entry: a number of the host's, 0 when refused. `name` is
        /// unique among the types.
        uint32_t (*TypeAdd)(const char* name, const HostMethod* methods, uint32_t count);
        /// A new object of the type, held once: a number never given again, 0 for none. The host says its end with
        /// ObjectEnded, which may come from inside this very call for another object.
        uint64_t (*ObjectCreate)(uint32_t type);
        /// The object of `type` at `index`, 0 for anything else. It raises nothing.
        uint64_t (*ObjectAt)(void* state, int index, uint32_t type);
        /// Pushes the object; 0, with nothing pushed, for one that is over.
        int (*ObjectPush)(void* state, uint64_t object);
        int (*ObjectAlive)(uint64_t object);
        /// Nonzero when held; 0 for an object that is over.
        int (*ObjectHold)(uint64_t object);
        void (*ObjectRelease)(uint64_t object);

        // ---- the arguments of a call: null members for a client that has none -----------------------------------

        /// Whether the value at `index` is the very one `kept` keeps. It raises nothing and leaves the security in
        /// place as it found it.
        int (*Is)(uint64_t kept, void* state, int index);
        /// CallKept, with the values of `from` from `first` (1 or more) to its top passed after those `push` pushed, as
        /// they are; `from` is left as it was. 0, with nothing called, when they cannot all be passed.
        int (*Forward)(uint64_t kept, int (*push)(void* state, void* user), void* user, void* from, int first);

        /// Whether `extra` more values can be pushed on `state` from here, asked before the first push of a list: a
        /// function the client calls is sure of 20 slots only. It raises nothing but Lua's memory error.
        int (*Room)(void* state, int extra);

        /// The bytes of the global `name`, a string: null for one that is absent or of another type. Null member for a
        /// client that reads no global. It is read raw and raises nothing but Lua's memory error, and the security the
        /// value has is told to the code that runs, as when a script reads it: what the call's script does next is an
        /// addon's when the value is. Valid until anything else is asked of the script state.
        const char* (*Global)(void* state, const char* name, size_t nameSize, size_t* size);

        /// CallKept with the security in place set aside: a function kept without one runs as the client's own, as do the
        /// values `push` pushes, one kept with a security runs with that. What was in place is put back when the function
        /// returned or raised. No collection step is due meanwhile. Null member for a client that cannot.
        int (*CallKeptOwn)(uint64_t kept, int (*push)(void* state, void* user), void* user);

        /// Runs what the frame has for a script type an extension declared, with the values `push` pushes as the client's own and the
        /// security it was set with. Nonzero when one ran, its script error included. Null member for a client that has none.
        int (*RunScript)(uint64_t frame, const char* name, int (*push)(void* state, void* user), void* user);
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
    /// Whether the interface the call was made on ended while its function ran. Nothing of its script state may be
    /// touched then: Results answers 0, no error is raised, and the host leaves the stack alone.
    bool Ended(const Call* call);
    /// Gives the record back, once the protected call has returned and before the host raises on a path that never
    /// comes back to it. For a function that was left by a jump, the current owner is put back as Open found it.
    void End(Call* call);

    /// The interface in place ends: no function kept from it can be called again, and none is dropped at the host.
    /// A call in progress reads as one without arguments from here on, and what it describes is dropped.
    /// The objects are not touched: the host says the end of each with ObjectEnded.
    void InterfaceEnded();

    /// The host says an object is over: no script holds it any more, or its script state closes. From anywhere, the
    /// inside of a collection and of ObjectCreate included: the number is only noted, and nothing else is touched.
    void ObjectEnded(uint64_t object);
    /// Once in a frame, outside every script: the extensions hear the end of the objects noted since.
    void Frame();
    /// How many objects have not heard their end yet.
    uint32_t Objects();

    /// How many functions are added.
    uint32_t Added();

    /// Forgets everything, the host included: for a test.
    void Forget();
}
