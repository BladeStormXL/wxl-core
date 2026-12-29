// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.hooks service over a 64-bit client's "hooks" table: a function of an extension in the place of one of the client, by name.
//
// The client is given a gate for each hook (HookGates.hpp) and never a function of an extension. So a hook ends at one moment whatever the
// thread: the gate is shut, and the client takes the hook away when it can, on its main thread, at the latest in the next frame.
//
// An extension disabled during the game. Its gates are shut the moment it is stopped, on the thread that stops it, and its hooks are taken
// from the client with all it holds. A call that began before goes on in its code, and so may the hook of another extension that is in a
// service of it: its DLL is not freed before the client closes.
//
// The client closes. A hook of one extension may call a service of any other, so the hooks of all of them end together, before the first DLL
// goes, and the calls that began before are waited for once, a second at most (StillRuns.hpp). This thread is not waited for: a hook it is
// in, below the close, is over only after it. Where a thread stays in one, no DLL is freed, for that thread may go on into any of them, and
// the core stays in memory with them until the process ends: each stops by its WXL_Stop, and one that has none is not told. Nobody waits
// when there never was a hook.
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
#include <atomic>
#include <cstddef>
#include <cstring>
#include <vector>

namespace
{
    namespace client = wxl::host::client;
    namespace ch     = wxl::host::client::hooks;
    namespace gates  = wxl::host::gates;
    namespace owners = wxl::runtime::owners;

    static_assert(ch::kCan == WXL_HOOK_CAN && ch::kNotNow == WXL_HOOK_NOT_NOW);

    /// The hook of a gate. Written under g_lock, on the main thread; another one only ends a hook: `on` and `owed`.
    struct Hook
    {
        gates::Code function = nullptr; ///< the client's, for which the gate was made
        owners::Id  owner    = owners::kCore;
        uint32_t    number   = 0;     ///< what the extension knows it by; never given twice
        uint32_t    client   = 0;     ///< the client's number; 0 while it is being put on
        bool        on       = false; ///< the extension has it
        bool        owed     = false; ///< it gave it back: the gate is shut, and the client is still to take the hook away
        bool        left     = false; ///< the client could not take it away: the gate stays shut, and serves for nothing else
    };

    std::vector<Hook> g_hooks; ///< by gate
    SRWLOCK           g_lock = SRWLOCK_INIT;
    uint32_t          g_last = 0;
    std::atomic<bool> g_serving{ false };
    std::atomic<bool> g_owed{ false };  ///< one is owed
    bool              g_ever   = false; ///< there was a hook
    bool              g_ending = false; ///< the extensions stop: no hook from here on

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

    /// On the main thread, where the client takes calls. One that is being put on is left to Put.
    void TakeAway(uint32_t gate)
    {
        gates::Shut(gate);
        const uint32_t client = g_hooks[gate].client;
        const bool     gone   = client && ch::Detach(client);
        const Locked   locked;
        g_hooks[gate].on   = false;
        g_hooks[gate].owed = !client;
        g_hooks[gate].left = client && !gone;
    }

    uint32_t DropHooks(owners::Id owner)
    {
        uint32_t taken = 0;
        for (uint32_t gate = 0; gate < g_hooks.size(); ++gate)
            if (g_hooks[gate].on && g_hooks[gate].owner == owner) TakeAway(gate), ++taken;
        return taken;
    }

    /// Those given back where the client could not be told.
    void TakeOwed()
    {
        for (uint32_t gate = 0; gate < g_hooks.size(); ++gate)
            if (g_hooks[gate].owed) TakeAway(gate);
    }

    /// Before the first extension stops: every hook is off, and the calls that began before have come back, or the DLLs they are in are the
    /// answer.
    std::vector<void*> Leave(const std::vector<void*>& modules)
    {
        namespace still = wxl::host::still;
        g_ending        = true;
        if (!g_ever) return {};
        {
            const Locked locked;
            for (uint32_t gate = 0; gate < g_hooks.size(); ++gate) gates::Shut(gate);
        }
        for (uint32_t gate = 0; gate < g_hooks.size(); ++gate)
            if (g_hooks[gate].on || g_hooks[gate].owed) TakeAway(gate);

        std::vector<still::Module> dlls;
        for (const void* module : modules) dlls.emplace_back(module);
        constexpr ULONGLONG kMost = 1000;
        const ULONGLONG     since = GetTickCount64();
        still::Which        busy  = still::Elsewhere(dlls, &gates::Holds);
        while (still::Any(busy) && GetTickCount64() - since < kMost) Sleep(10), busy = still::Elsewhere(dlls, &gates::Holds);
        const still::Which here = still::Here(dlls);
        std::vector<void*> stay;
        for (size_t i = 0; i < modules.size(); ++i)
            if (busy[i] || here[i]) stay.push_back(modules[i]);
        if (stay.empty()) return stay;
        // Their code goes on to run, and calls the core's.
        HMODULE self = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCWSTR>(&g_hooks), &self);
        return stay;
    }

    /// The gate for one more hook on this function: one that served for it and is off, or a new one.
    uint32_t GateFor(gates::Code function)
    {
        for (uint32_t gate = 0; gate < g_hooks.size(); ++gate)
            if (g_hooks[gate].function == function && !g_hooks[gate].on && !g_hooks[gate].owed && !g_hooks[gate].left) return gate;
        const uint32_t gate = gates::Take();
        if (gate == gates::kNone) return gate;
        gates::Shut(gate);
        gates::Of(gate).next = function; // until the client writes the way on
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

    /// `layout`: that of the client, once the function is found.
    uint32_t Put(const WXL_HookRequest& r, uint32_t* hook, WXL_HookCode** next, uint64_t& layout)
    {
        if (!owners::LowLevel(r.self)) return WXL_HOOK_DENIED;
        if (const uint32_t why = ch::Find(r.name, r.signature); why != ch::kCan) return why;
        ext_hook_function function{};
        if (!Describe(r.name, r.signature, function) || !function.code) return WXL_HOOK_NO_NAME;
        layout = function.layout;
        if (r.flags & WXL_HOOK_READS_FIELDS && r.layout != layout) return WXL_HOOK_LAYOUT;

        const uint32_t gate = GateFor(function.code);
        if (gate == gates::kNone) return WXL_HOOK_ARGUMENT;
        // All of it before the client has it: the first call may come before `attach` has returned, and may give the hook back.
        const uint32_t      wasHook = *hook, number = ++g_last;
        WXL_HookCode* const wasNext = *next;
        std::atomic_ref(*next).store(&gates::Of(gate).next, std::memory_order_release);
        std::atomic_ref(*hook).store(number, std::memory_order_release);
        {
            const Locked locked;
            Hook&        one = g_hooks[gate];
            one.owner = r.self, one.on = true, one.owed = false, one.number = number, one.client = 0;
            gates::Aim(gate, r.mine);
        }
        uint32_t       client = 0;
        const uint32_t why =
            ch::Attach(owners::Name(r.self), r.name, r.signature, r.order, gates::Enter(gate), &gates::Of(gate).next, &client);
        bool owed = false;
        {
            const Locked locked;
            Hook&        one = g_hooks[gate];
            one.client       = client;
            // Stopped meanwhile, on another thread: it may have come before `on` was there to be seen.
            if (why != ch::kCan || !owners::Running(r.self)) gates::Shut(gate);
            if (why != ch::kCan) one.on = one.owed = false;
            owed = one.owed;
        }
        if (why != ch::kCan)
        {
            *next = wasNext, *hook = wasHook;
            return why;
        }
        g_ever = true;
        if (owed) TakeAway(gate);
        return WXL_HOOK_CAN;
    }

    // ---- the service -------------------------------------------------------------------------------------------------

    bool May() { return g_serving.load(std::memory_order_acquire) && !wxl::runtime::iface::Refusal(); }

    uint32_t __cdecl Find(const char* name, uint64_t signature)
    {
        return !name ? WXL_HOOK_ARGUMENT : !May() ? WXL_HOOK_NOT_NOW : ch::Find(name, signature);
    }

    int __cdecl Describe(const char* name, uint32_t which, WXL_HookFunction* out)
    {
        ext_hook_function f{};
        if (!name || !out || out->structSize < offsetof(WXL_HookFunction, code) + sizeof out->code || !May() || !ch::Describe(name, which, &f)) return 0;
        // As long as the caller's: one of an older SDK has no room for more, and one of a newer asks for what is not known here.
        const uint32_t         size = out->structSize;
        const WXL_HookFunction said{ size, f.state, f.signature, f.layout, f.name, f.text, f.file, f.line, f.flags, f.hooks, 0, f.code };
        std::memset(out, 0, size);
        std::memcpy(out, &said, std::min<size_t>(size, sizeof said));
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
        const bool             lives = r.self != owners::kCore && !g_ending && owners::Running(r.self);
        uint64_t               here = 0;
        const uint32_t         why  = May() && lives ? Put(r, hook, next, here) : WXL_HOOK_NOT_NOW;
        if (why == WXL_HOOK_LAYOUT)
            WLOG_ERROR("hooks: no hook of '%s' on %s: %s (layout 0x%016llX here, 0x%016llX in the extension)", owners::Name(r.self), r.name,
                       wxl::HookReason(why), static_cast<unsigned long long>(here), static_cast<unsigned long long>(r.layout));
        else if (why != WXL_HOOK_CAN) WLOG_ERROR("hooks: no hook of '%s' on %s: %s", owners::Name(r.self), r.name, wxl::HookReason(why));
        return why;
    }

    int __cdecl Detach(uint32_t self, uint32_t hook)
    {
        if (!hook || !g_serving.load(std::memory_order_acquire)) return 0;
        {
            const Locked locked;
            uint32_t     gate = 0;
            while (gate < g_hooks.size() && !(g_hooks[gate].on && g_hooks[gate].number == hook && g_hooks[gate].owner == self)) ++gate;
            if (gate == g_hooks.size()) return 0;
            gates::Shut(gate);
            g_hooks[gate].on = false, g_hooks[gate].owed = true;
            g_owed.store(true, std::memory_order_release);
        }
        if (May()) wxl::host::HooksFrame();
        return 1;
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
        host.extensionsLeaving = &Leave;
        runtime::extensions::SetHost(host);
        runtime::extensions::PublishInterface(WXL_HOOKS_API_NAME, WXL_HOOKS_API_VERSION, const_cast<WXL_HooksApi*>(&g_api));
        return true;
    }

    void HooksFrame()
    {
        if (g_owed.load(std::memory_order_acquire) && May() && g_owed.exchange(false)) TakeOwed();
    }

    void WithdrawHooks() { g_serving = false; }
}
