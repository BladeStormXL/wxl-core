// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.hooks service over a 64-bit client's "hooks" table: a function of an extension in the place of one of the client, by name.
//
// The client is given a gate for each hook (HookGates.hpp) and never a function of an extension. So a hook ends at one moment whatever the
// thread: the gate is shut, and the client takes the hook away when it can.
//
// The end of an extension. Its gates are shut the moment it is stopped, on the thread that stops it. Its hooks are taken from the client with
// all it holds, on the main thread. A call that began before still runs its code, on this thread or on another, so before its DLL is freed the
// core waits for the last one, a second at most (StillRuns.hpp). A thread that does not come back in that time keeps the DLL, and the core, in
// memory until the process ends. An extension that never had a hook is not waited for.
//
// The hooks run unguarded, as the client's own code: nothing here is on the way of a call but the gate.

#include "host/Bridges.hpp"

#include "common/Log.hpp"
#include "host/ClientTables.hpp"
#include "host/HookGates.hpp"
#include "host/StillRuns.hpp"
#include "runtime/Owners.hpp"
#include "runtime/extensions/Extensions.hpp"
#include "runtime/extensions/Services.hpp"
#include "runtime/script/Interface.hpp"
#include "wxl/Hook.hpp"
#include "wxl/abi/Hooks.h"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace
{
    namespace client = wxl::host::client;
    namespace ch     = wxl::host::client::hooks;
    namespace gates  = wxl::host::gates;
    namespace owners = wxl::runtime::owners;

    static_assert(ch::kCan == WXL_HOOK_CAN && ch::kNotNow == WXL_HOOK_NOT_NOW);

    /// The hook of a gate. Written on the main thread, under g_lock: another thread reads `owner` and `on` to shut the gates of an extension.
    struct Hook
    {
        gates::Code function = nullptr; ///< the client's, for which the gate was made
        owners::Id  owner    = owners::kCore;
        uint32_t    number   = 0;     ///< the client's
        bool        on       = false; ///< the extension has it
        bool        left     = false; ///< the client could not take it away: the gate stays shut, and serves for nothing else
    };

    std::vector<Hook>       g_hooks; ///< by gate
    SRWLOCK                 g_lock    = SRWLOCK_INIT;
    bool                    g_serving = false;
    std::vector<owners::Id> g_hookers; ///< those that ever had a hook
    owners::Id              g_leaving = owners::kCore;

    struct Locked
    {
        Locked() { AcquireSRWLockExclusive(&g_lock); }
        ~Locked() { ReleaseSRWLockExclusive(&g_lock); }
        Locked(const Locked&)            = delete;
        Locked& operator=(const Locked&) = delete;
    };

    /// Any thread, at the very moment an extension is stopped.
    void ShutAll(owners::Id owner)
    {
        const Locked locked;
        for (uint32_t gate = 0; gate < g_hooks.size(); ++gate)
            if (g_hooks[gate].on && g_hooks[gate].owner == owner) gates::Shut(gate);
    }

    void TakeAway(uint32_t gate)
    {
        const uint32_t number = g_hooks[gate].number;
        gates::Shut(gate);
        const bool     gone = ch::Detach(number);
        const Locked   locked;
        g_hooks[gate].on   = false;
        g_hooks[gate].left = !gone;
    }

    uint32_t DropHooks(owners::Id owner)
    {
        uint32_t taken = 0;
        for (uint32_t gate = 0; gate < g_hooks.size(); ++gate)
            if (g_hooks[gate].on && g_hooks[gate].owner == owner) TakeAway(gate), ++taken;
        return taken;
    }

    /// Before the DLL of an extension is freed: its hooks are off, and once no thread is in its code, true.
    bool Leave(owners::Id owner, void* module)
    {
        g_leaving = owner; // no hook from here on, from its OnStop either
        if (std::find(g_hookers.begin(), g_hookers.end(), owner) == g_hookers.end()) return true;
        DropHooks(owner);
        const wxl::host::still::Module dll(module);
        constexpr int                  kTries = 100;
        for (int i = 0; i < kTries; ++i)
        {
            if (!wxl::host::still::Runs(dll, &gates::Holds)) return true;
            Sleep(10);
        }
        // Its code goes on to run, and calls the core's.
        HMODULE self = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCWSTR>(&g_hooks), &self);
        return false;
    }

    /// The gate for one more hook on this function: one that served for it and is off, or a new one.
    uint32_t GateFor(gates::Code function)
    {
        for (uint32_t gate = 0; gate < g_hooks.size(); ++gate)
            if (g_hooks[gate].function == function && !g_hooks[gate].on && !g_hooks[gate].left) return gate;
        const uint32_t gate = gates::Take();
        if (gate == gates::kNone) return gate;
        gates::Shut(gate);
        const Locked locked;
        g_hooks.push_back({ function });
        return gate;
    }

    /// Of the functions of this name, the one with this signature.
    bool Describe(const char* name, uint64_t signature, ext_hook_function& out)
    {
        for (uint32_t which = 0; ch::Describe(name, which, &out); ++which)
            if (out.signature == signature) return true;
        return false;
    }

    uint32_t Put(const WXL_HookRequest& r, uint32_t* hook, WXL_HookCode** next)
    {
        if (!owners::LowLevel(r.self)) return WXL_HOOK_DENIED;
        if (const uint32_t why = ch::Find(r.name, r.signature); why != ch::kCan) return why;
        ext_hook_function function{};
        if (!Describe(r.name, r.signature, function) || !function.code) return WXL_HOOK_NO_NAME;
        if (r.flags & WXL_HOOK_READS_FIELDS && r.layout != function.layout) return WXL_HOOK_LAYOUT;

        const uint32_t gate = GateFor(function.code);
        if (gate == gates::kNone) return WXL_HOOK_ARGUMENT;
        // All of it before the client has it: the first call may come before `attach` has returned.
        WXL_HookCode* const before = *next;
        *next                      = &gates::Of(gate).next;
        {
            const Locked locked;
            g_hooks[gate].owner = r.self, g_hooks[gate].on = true, g_hooks[gate].number = 0;
            gates::Aim(gate, r.mine);
        }
        uint32_t       number = 0;
        const uint32_t why =
            ch::Attach(owners::Name(r.self), r.name, r.signature, r.order, gates::Enter(gate), &gates::Of(gate).next, &number);
        {
            const Locked locked;
            g_hooks[gate].number = number;
            g_hooks[gate].on     = why == ch::kCan;
            // Stopped meanwhile, on another thread: it may have come before `on` was there to be seen.
            if (why != ch::kCan || !owners::Running(r.self)) gates::Shut(gate);
        }
        if (why != ch::kCan) return *next = before, why;
        if (std::find(g_hookers.begin(), g_hookers.end(), r.self) == g_hookers.end()) g_hookers.push_back(r.self);
        *hook = number;
        return WXL_HOOK_CAN;
    }

    // ---- the service -------------------------------------------------------------------------------------------------

    bool May() { return g_serving && !wxl::runtime::iface::Refusal(); }

    uint32_t __cdecl Find(const char* name, uint64_t signature)
    {
        return !name ? WXL_HOOK_ARGUMENT : !May() ? WXL_HOOK_NOT_NOW : ch::Find(name, signature);
    }

    int __cdecl Describe(const char* name, uint32_t which, WXL_HookFunction* out)
    {
        ext_hook_function f{};
        if (!name || !out || out->structSize < offsetof(WXL_HookFunction, code) + sizeof out->code || !May() || !ch::Describe(name, which, &f)) return 0;
        *out = { out->structSize, f.state, f.signature, f.layout, f.name, f.text, f.file, f.line, f.flags, f.hooks, 0, f.code };
        return 1;
    }

    uint32_t __cdecl Attach(const WXL_HookRequest* request, uint32_t* hook, WXL_HookCode** next)
    {
        if (!request || !hook || !next || request->structSize < offsetof(WXL_HookRequest, mine) + sizeof request->mine || !request->name ||
            !request->mine)
        {
            WLOG_ERROR("hooks: '%s' asks for a hook without saying which: %s", owners::Name(owners::Current()), wxl::HookReason(WXL_HOOK_ARGUMENT));
            return WXL_HOOK_ARGUMENT;
        }
        const WXL_HookRequest& r    = *request;
        const bool             lives = r.self != owners::kCore && r.self != g_leaving && owners::Running(r.self);
        const uint32_t         why  = May() && lives ? Put(r, hook, next) : WXL_HOOK_NOT_NOW;
        if (why != WXL_HOOK_CAN) WLOG_ERROR("hooks: no hook of '%s' on %s: %s", owners::Name(r.self), r.name, wxl::HookReason(why));
        return why;
    }

    int __cdecl Detach(uint32_t self, uint32_t hook)
    {
        if (!hook || !May()) return 0;
        for (uint32_t gate = 0; gate < g_hooks.size(); ++gate)
            if (g_hooks[gate].on && g_hooks[gate].number == hook && g_hooks[gate].owner == self) return TakeAway(gate), 1;
        return 0;
    }

    const WXL_HooksApi g_api = { sizeof(WXL_HooksApi), WXL_HOOKS_API_VERSION, &Find, &Describe, &Attach, &Detach };
}

namespace wxl::host
{
    bool PublishHooks()
    {
        if (!client::g_hooks) return false;
        g_serving = true;
        owners::OnStop(&ShutAll);
        owners::OnDisable("hooks", &DropHooks);
        runtime::extensions::Host host;
        host.extensionLeaving = &Leave;
        runtime::extensions::SetHost(host);
        runtime::extensions::PublishInterface(WXL_HOOKS_API_NAME, WXL_HOOKS_API_VERSION, const_cast<WXL_HooksApi*>(&g_api));
        return true;
    }

    void WithdrawHooks() { g_serving = false; }
}
