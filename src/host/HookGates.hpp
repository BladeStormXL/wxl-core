// SPDX-License-Identifier: GPL-3.0-or-later
// Gates: what the client is given in place of the function of an extension, one for each hook.
//
// A gate is sixteen bytes of code of the core's own, outside of every DLL, and two pointers:
//
//     enter:  jmp [target]      the function of the extension, or `past`
//     past:   jmp [next]        the way on, as the client writes it
//
// It adds one jump to a call, and gives four things. An extension can be shut out at once and from any thread, by one write, while the client
// takes hooks away on its main thread alone. A hook that the client could not take away goes on without the extension. A thread that read the
// way to a hook just before it went still finds code there. And the client, which at its closing looks into the modules its hooks came from,
// is given nothing of a DLL that is freed by then.
//
// A gate is never freed. One that is off serves again for a hook on the same function only: a call that still goes through it, or goes on
// from it, then ends in the function it was made for, with its arguments.

#pragma once

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <new>

namespace wxl::host::gates
{
    using Code = void (*)(void);

    constexpr uint32_t kMost = 4096; ///< as many as the client takes hooks
    constexpr uint32_t kNone = ~0u;

    struct Ways
    {
        std::atomic<Code> target;
        Code              next; ///< written by the client, read by the extension, each as one whole word; never null once a gate is given
    };
    static_assert(sizeof(Ways) == 16);

    namespace detail
    {
        constexpr uint32_t kCodeSize = 16;

        inline uint8_t* g_code = nullptr; ///< kMost times the two jumps, then kMost Ways: never freed
        inline Ways*    g_ways = nullptr;
        inline uint32_t g_used = 0;

        template <class To, class From>
        To Cast(From from)
        {
            static_assert(sizeof(To) == sizeof(From));
            To to;
            std::memcpy(&to, &from, sizeof to);
            return to;
        }

        /// jmp [rip + distance]: six bytes, then two that are never reached.
        inline void Jump(uint8_t* at, const void* through)
        {
            const auto    distance  = static_cast<int32_t>(static_cast<const uint8_t*>(through) - (at + 6));
            const uint8_t opcode[2] = { 0xFF, 0x25 };
            std::memcpy(at, opcode, 2);
            std::memcpy(at + 2, &distance, 4);
            std::memset(at + 6, 0xCC, 2);
        }
    }

    /// Makes them all, once: 128 KB. False without the memory.
    inline bool Open()
    {
        using namespace detail;
        if (g_code) return true;
        constexpr size_t code = size_t(kMost) * kCodeSize, whole = code + sizeof(Ways) * kMost;
        auto* const      made = static_cast<uint8_t*>(VirtualAlloc(nullptr, whole, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        if (!made) return false;
        auto* const ways = reinterpret_cast<Ways*>(made + code);
        for (uint32_t i = 0; i < kMost; ++i)
        {
            ::new (static_cast<void*>(&ways[i])) Ways{ nullptr, nullptr };
            Jump(made + size_t(i) * kCodeSize, &ways[i].target);
            Jump(made + size_t(i) * kCodeSize + 8, &ways[i].next);
        }
        DWORD before = 0;
        if (!VirtualProtect(made, code, PAGE_EXECUTE_READ, &before))
        {
            VirtualFree(made, 0, MEM_RELEASE);
            return false;
        }
        FlushInstructionCache(GetCurrentProcess(), made, code);
        g_code = made, g_ways = ways;
        return true;
    }

    /// A new one, or kNone.
    inline uint32_t Take() { return detail::g_used < kMost && Open() ? detail::g_used++ : kNone; }
    inline uint32_t Used() { return detail::g_used; }

    inline Code Enter(uint32_t gate) { return detail::Cast<Code>(detail::g_code + size_t(gate) * detail::kCodeSize); }
    inline Code Past(uint32_t gate) { return detail::Cast<Code>(detail::g_code + size_t(gate) * detail::kCodeSize + 8); }
    inline Ways& Of(uint32_t gate) { return detail::g_ways[gate]; }

    inline void Aim(uint32_t gate, Code mine) { Of(gate).target.store(mine, std::memory_order_release); }
    inline void Shut(uint32_t gate) { Aim(gate, Past(gate)); }

    /// Whether an address is in the code of the gates.
    inline bool Holds(uint64_t address)
    {
        const auto from = reinterpret_cast<uint64_t>(detail::g_code);
        return from && address >= from && address < from + uint64_t(kMost) * detail::kCodeSize;
    }
}
