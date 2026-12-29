// SPDX-License-Identifier: GPL-3.0-or-later
// Which of the DLLs that are about to go a thread runs, or will come back to.
//
// The calling thread is walked frame by frame, by the tables of the code. Another thread is stopped for the time its stack is copied, and the
// copy is looked at once it runs again: nothing that takes a lock is done while it stands, for it may hold that very lock. The copy is not
// walked, though it could be: a walk that goes wrong ends early, and a DLL is freed under a thread. Every word of it that is a place behind a
// call in the DLL's code counts instead, and a word that is left over from a call long ended is taken for one that is open: the answer errs
// on the side of keeping the DLL.
//
// The threads a DLL started itself do not count: they are its own to end, which it does as it stops, once its DLL goes. One is told by the
// outermost code on its stack that is no part of Windows: the DLL's.

#pragma once

#include <windows.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace wxl::host::still
{
    class Module
    {
    public:
        explicit Module(const void* module) : base_(static_cast<const uint8_t*>(module))
        {
            const auto* const dos      = reinterpret_cast<const IMAGE_DOS_HEADER*>(base_);
            const auto* const nt       = reinterpret_cast<const IMAGE_NT_HEADERS*>(base_ + dos->e_lfanew);
            const auto*       section  = IMAGE_FIRST_SECTION(nt);
            for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section)
                if (section->Characteristics & IMAGE_SCN_MEM_EXECUTE)
                    code_.push_back({ base_ + section->VirtualAddress, base_ + section->VirtualAddress + section->Misc.VirtualSize });
        }

        bool Is(const void* module) const { return base_ == module; }

        /// Whether an address is in its code.
        bool Holds(uint64_t address) const
        {
            for (const auto& [from, to] : code_)
                if (address >= reinterpret_cast<uint64_t>(from) && address < reinterpret_cast<uint64_t>(to)) return true;
            return false;
        }

        /// Whether a word is a place in its code that a call comes back to.
        bool Returns(uint64_t word) const
        {
            for (const auto& [from, to] : code_)
            {
                if (word < reinterpret_cast<uint64_t>(from) + 7 || word > reinterpret_cast<uint64_t>(to)) continue;
                const auto* const at = reinterpret_cast<const uint8_t*>(word);
                if (at[-5] == 0xE8) return true; // call rel32
                for (const int size : { 2, 3, 4, 6, 7 }) // call through a register or memory: FF /2, by the size of its operand
                    if (at[-size] == 0xFF && (at[1 - size] >> 3 & 7) == 2) return true;
            }
            return false;
        }

    private:
        const uint8_t*                                       base_;
        std::vector<std::pair<const uint8_t*, const uint8_t*>> code_;
    };

    namespace detail
    {
        inline HMODULE ModuleOf(uint64_t address)
        {
            HMODULE module = nullptr;
            GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<LPCWSTR>(address), &module);
            return module;
        }

        /// Whether a module is one of Windows: it lies in its folder.
        inline bool OfWindows(HMODULE module)
        {
            wchar_t    path[MAX_PATH] = L"", windows[MAX_PATH] = L"";
            const UINT length         = GetSystemWindowsDirectoryW(windows, MAX_PATH);
            return length && length < MAX_PATH && GetModuleFileNameW(module, path, MAX_PATH) && !_wcsnicmp(path, windows, length) &&
                   path[length] == L'\\';
        }

        /// The stack of a stopped thread, from where it stands to its outermost frame.
        struct Copy
        {
            static constexpr size_t kMost = size_t(8) << 20;

            uint64_t* words = static_cast<uint64_t*>(VirtualAlloc(nullptr, kMost, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
            size_t    count = 0;
            uint64_t  at    = 0; ///< the instruction

            Copy() = default;
            ~Copy()
            {
                if (words) VirtualFree(words, 0, MEM_RELEASE);
            }
            Copy(const Copy&)            = delete;
            Copy& operator=(const Copy&) = delete;

            /// False when it could not be read whole. Nothing here may take a lock between the two calls.
            bool Take(HANDLE thread)
            {
                if (!words || SuspendThread(thread) == static_cast<DWORD>(-1)) return false;
                CONTEXT context{};
                context.ContextFlags = CONTEXT_CONTROL;
                bool taken           = GetThreadContext(thread, &context) != 0;
                if (taken)
                {
                    MEMORY_BASIC_INFORMATION stack{};
                    const uint64_t           from = context.Rsp & ~uint64_t(7);
                    taken = VirtualQuery(reinterpret_cast<const void*>(from), &stack, sizeof stack) == sizeof stack && stack.State == MEM_COMMIT;
                    const uint64_t size = taken ? reinterpret_cast<uint64_t>(stack.BaseAddress) + stack.RegionSize - from : 0;
                    taken               = taken && size <= kMost;
                    if (taken) std::memcpy(words, reinterpret_cast<const void*>(from), size), count = size / 8, at = context.Rip;
                }
                ResumeThread(thread);
                return taken;
            }
        };

        /// The module that started the thread of this stack; null when none is found.
        inline HMODULE Starter(const Copy& stack)
        {
            for (size_t i = stack.count; i-- > 0;)
            {
                const HMODULE module = stack.words[i] > 0xFFFF ? ModuleOf(stack.words[i]) : nullptr;
                if (!module || OfWindows(module)) continue;
                if (Module(module).Returns(stack.words[i])) return module;
            }
            return nullptr;
        }
    }

    /// Those of `dlls` that something runs, by their place among them.
    using Which = std::vector<bool>;
    inline bool Any(const Which& which) { return std::find(which.begin(), which.end(), true) != which.end(); }

    /// Those the calling thread is in, or comes back to.
    inline Which Here(const std::vector<Module>& dlls)
    {
        static void* frames[2048];
        const USHORT count = RtlCaptureStackBackTrace(0, 2048, frames, nullptr);
        Which        which(dlls.size(), false);
        for (size_t d = 0; d < dlls.size(); ++d)
            for (USHORT i = 0; i < count && !which[d]; ++i) which[d] = dlls[d].Holds(reinterpret_cast<uint64_t>(frames[i]));
        return which;
    }

    /// Those another thread is in, or comes back to. `also(address)`: other code where a thread stands that may go on into any of them.
    /// All of them for a thread that cannot be read.
    inline Which Elsewhere(const std::vector<Module>& dlls, bool (*also)(uint64_t address))
    {
        const Which  all(dlls.size(), true);
        const HANDLE threads = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (threads == INVALID_HANDLE_VALUE) return all;
        Which         which(dlls.size(), false);
        detail::Copy  stack;
        THREADENTRY32 one{};
        one.dwSize = sizeof one;
        for (BOOL more = Thread32First(threads, &one); more; more = Thread32Next(threads, &one))
        {
            if (one.th32OwnerProcessID != GetCurrentProcessId() || one.th32ThreadID == GetCurrentThreadId()) continue;
            const HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | SYNCHRONIZE, FALSE, one.th32ThreadID);
            if (!thread)
            {
                if (GetLastError() == ERROR_INVALID_PARAMETER) continue; // that one has ended since
                which = all;
                break;
            }
            const bool taken = stack.Take(thread), ended = !taken && WaitForSingleObject(thread, 0) == WAIT_OBJECT_0;
            CloseHandle(thread);
            if (ended) continue;
            if (!taken || also(stack.at))
            {
                which = all;
                break;
            }
            for (size_t d = 0; d < dlls.size(); ++d)
            {
                bool runs = dlls[d].Holds(stack.at);
                for (size_t i = 0; i < stack.count && !runs; ++i) runs = dlls[d].Returns(stack.words[i]);
                if (runs && !dlls[d].Is(detail::Starter(stack))) which[d] = true;
            }
        }
        CloseHandle(threads);
        return which;
    }
}
