// SPDX-License-Identifier: GPL-3.0-or-later

#include "runtime/extensions/ApiLowLevel.hpp"

#include "common/Log.hpp"
#include "engine/hook/Hook.hpp"
#include "engine/patch/Patch.hpp"
#include "runtime/HookPoints.hpp"
#include "runtime/Owners.hpp"

namespace wxl::runtime::extensions::lowlevel
{
    namespace
    {
        /// Raw detours and patches: the core's own, or an extension granted permissions.low_level.
        bool MayHook(const char* what)
        {
            const owners::Id caller = owners::Current();
            if (owners::LowLevel(caller)) return true;
            WLOG_ERROR("extensions: '%s' may not change '%s' of the client: add \"permissions\": { \"low_level\": true } "
                       "to its wxl.json (for a call, wxl::Intercept needs none)",
                       owners::Name(caller), what ? what : "?");
            return false;
        }
    }

    int __cdecl HookAttach(const char* name, uintptr_t target, void* detour, void** original, int priority)
    {
        if (!target || !detour || !original || !MayHook(name)) return 0;
        return hook::Install(name ? name : "extension", target, detour, original, priority) ? 1 : 0;
    }

    int __cdecl HookAttachEx(const char* name, uintptr_t target, void* detour, void** original, int priority,
                             uint32_t flags)
    {
        if (!target || !detour || !original || !MayHook(name)) return 0;
        return hook::Install(name ? name : "extension", target, detour, original, priority,
                             (flags & WXL_HOOK_RESIDENT) != 0) ? 1 : 0;
    }

    int __cdecl HookAttachByName(const char* pointName, void* detour, void** original, int priority)
    {
        if (!detour || !original || !MayHook(pointName)) return 0;
        return hookpoints::AttachByName(pointName, detour, original, priority);
    }

    /// An interceptor's detour: no permission needed, its handlers run under the guard (WXL_Api::Run).
    int __cdecl InterceptAttach(const char* name, uintptr_t target, void* detour, void** original)
    {
        if (!target || !detour || !original) return 0;
        if (!hook::Install(name ? name : "interceptor", target, detour, original, hook::kDefaultPriority)) return 0;
        // One attached after the extensions loaded is enabled now.
        hook::EnableAll();
        return 1;
    }

    int __cdecl Patch(const char* name, uintptr_t address, const void* expected, const void* bytes, uint32_t length)
    {
        if (!MayHook(name ? name : "a patch")) return WXL_E_DENIED;
        return patch::Write(name, address, expected, bytes, length, owners::Current());
    }
}
