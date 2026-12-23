// SPDX-License-Identifier: GPL-3.0-or-later
// The detour and patch members of WXL_Api: the 32-bit client's, defined with the hook engine.

#pragma once

#include "wxl/abi/Plugin.h"

#if !defined(WXL_ARCH_X86)
#error "runtime/extensions/ApiLowLevel.hpp is x86 only: a 64-bit host has no hook system"
#endif

namespace wxl::runtime::extensions::lowlevel
{
    int __cdecl HookAttach(const char* name, uintptr_t target, void* detour, void** original, int priority);
    int __cdecl HookAttachByName(const char* pointName, void* detour, void** original, int priority);
    int __cdecl InterceptAttach(const char* name, uintptr_t target, void* detour, void** original);
    int __cdecl Patch(const char* name, uintptr_t address, const void* expected, const void* bytes, uint32_t length);
    int __cdecl HookAttachEx(const char* name, uintptr_t target, void* detour, void** original, int priority,
                             uint32_t flags);
}
