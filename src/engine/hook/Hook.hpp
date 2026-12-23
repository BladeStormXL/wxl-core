// SPDX-License-Identifier: GPL-3.0-or-later
// Detour chains over MinHook: several parties on one function, each calling the next.

#pragma once

#include <cstdint>

/// The detours on one address, chained (each one's original is the next detour) behind a `jmp [head]` thunk,
/// so a link is added or taken out with one store; each link records its owner for DropOwner.
namespace wxl::hook
{
    /// Chain position: lower runs first, closer to the caller. Equal values keep install order.
    constexpr int kDefaultPriority = 0;

    /// Starts MinHook and sets how the threads are frozen (WXL_HOOK_FAST_FREEZE, on by default), told once.
    bool Init();

    /// How the other threads are found while a detour is written. Fast: this process's only, through
    /// NtGetNextThread. Otherwise MinHook's own way: a Toolhelp snapshot of every thread of the system, walked at
    /// each enable that has an address to patch. Answers whether the fast way is in use: false when asked off, or
    /// when the system lacks it.
    bool SetFastFreeze(bool fast);

    /// Registers a detour in its target's chain; `*original` is kept pointing at the next link, the
    /// function's trampoline from this call on. A target MinHook cannot hook is refused here; the jump
    /// itself is written at EnableAll. A resident link stays when its owner is
    /// dropped, and the module holding its detour is pinned in the process.
    bool Install(const char* name, void* target, void* detour, void** original, int priority = kDefaultPriority,
                 bool resident = false);

    inline bool Install(const char* name, uintptr_t target, void* detour, void** original,
                        int priority = kDefaultPriority, bool resident = false)
    {
        return Install(name, reinterpret_cast<void*>(target), detour, original, priority, resident);
    }

    /// Writes the jump of every chain registered since the last call.
    bool EnableAll();

    /// The two ends of the load: the extensions' last stage, and the core's own features that wait for the
    /// graphics device. Once both are told, a pass that patches an address is a late one.
    enum class LoadPart : uint32_t
    {
        Extensions = 1,
        Features   = 2,
    };
    void LoadDone(LoadPart part);

    /// A pass of EnableAll that patched at least one address after the load: every other thread stood still in the
    /// middle of the session while it did. Each is told in the log once the threads run again (the first 32,
    /// then one each time their count doubles).
    struct LatePass
    {
        uint32_t    number        = 0;  ///< late passes so far; 0: none yet
        const char* owner         = ""; ///< whose code asked (an extension's name, or "core")
        uint32_t    addresses     = 0;  ///< patched by the pass
        uint32_t    threads       = 0;  ///< suspended while it wrote
        uint32_t    slowestThread = 0;  ///< the id of the one that took the longest to suspend and read; 0: none
        double      slowestMs     = 0;  ///< and how long it took
        double      freezeMs      = 0;  ///< suspending and reading them all
        double      ms            = 0;  ///< the whole pass
        bool        told          = false; ///< whether it got its line
    };
    LatePass LastLatePass();

    /// What the detours cost since the start.
    struct Cost
    {
        uint32_t attached = 0; ///< links registered (Install)
        uint32_t patched  = 0; ///< addresses patched
        uint32_t passes   = 0; ///< EnableAll calls
        uint32_t freezes  = 0; ///< the passes that had an address to patch: the threads are frozen once for each
        double   ms       = 0; ///< spent in EnableAll
    };
    Cost Costs();

    /// Takes an extension's links out of their chains, its resident ones excepted; the others and the
    /// function are called as if they had never been there. Answers how many.
    uint32_t DropOwner(uint32_t owner);

    /// How many resident links an extension holds.
    uint32_t Resident(uint32_t owner);
}
