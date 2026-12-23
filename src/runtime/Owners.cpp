// SPDX-License-Identifier: GPL-3.0-or-later

#include "runtime/Owners.hpp"

#include "common/Log.hpp"
#include "wxl/Common.hpp"

#include <windows.h>
#include <malloc.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace wxl::runtime::owners
{
    namespace
    {
        struct Owner
        {
            std::string       name;
            std::string       folder;
            bool              lowLevel = false;
            std::atomic<bool> running{ true };
        };

        struct Kind
        {
            const char* what;
            TakeBack    takeBack;
            Kept        kept;
        };

        /// A fixed table: another thread reading it never sees it move.
        constexpr Id     kMaxOwners = 256;
        Owner*           g_owners[kMaxOwners] = {};
        std::atomic<Id>  g_count{ 0 };

        std::vector<Kind>& Kinds()
        {
            static std::vector<Kind> kinds;
            return kinds;
        }

        thread_local Id g_current = kCore;

        Owner* Find(Id owner)
        {
            return owner >= 1 && owner <= g_count.load(std::memory_order_acquire) ? g_owners[owner - 1] : nullptr;
        }

        /// An address in full, whatever its width: at least eight digits, sixteen at most.
        unsigned long long Whole(uintptr_t address) { return address; }

        /// "0x00000000 (Name.dll+0x1234)" for an address inside a module, the bare address otherwise.
        void DescribeAddress(uintptr_t address, char* out, size_t capacity)
        {
            HMODULE module = nullptr;
            if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                   reinterpret_cast<LPCSTR>(address), &module) &&
                module)
            {
                char path[MAX_PATH] = {};
                GetModuleFileNameA(module, path, MAX_PATH);
                const char* name = std::strrchr(path, '\\');
                name             = name ? name + 1 : path;
                std::snprintf(out, capacity, "0x%08llX (%s+0x%llX)", Whole(address), name,
                              Whole(address - reinterpret_cast<uintptr_t>(module)));
                return;
            }
            std::snprintf(out, capacity, "0x%08llX", Whole(address));
        }

        void Describe(const seh::Fault& fault, char* out, size_t capacity)
        {
            char where[160];
            DescribeAddress(fault.address, where, sizeof where);
            switch (fault.code)
            {
            case EXCEPTION_ACCESS_VIOLATION:
                std::snprintf(out, capacity, "an access violation %s 0x%08llX at %s", fault.write ? "writing" : "reading",
                              Whole(fault.target), where);
                return;
            case EXCEPTION_INT_DIVIDE_BY_ZERO: std::snprintf(out, capacity, "a division by zero at %s", where); return;
            case EXCEPTION_ILLEGAL_INSTRUCTION: std::snprintf(out, capacity, "an illegal instruction at %s", where); return;
            case EXCEPTION_STACK_OVERFLOW: std::snprintf(out, capacity, "a stack overflow at %s", where); return;
            case seh::kCppException: std::snprintf(out, capacity, "a C++ exception nothing caught, thrown at %s", where); return;
            default: std::snprintf(out, capacity, "exception 0x%08X at %s", unsigned(fault.code), where); return;
            }
        }

#if !defined(WXL_ARCH_X86)
        std::atomic<bool (*)()> g_hostFault{ nullptr };

        /// The filter of the guard, run where the fault was raised, before any frame is unwound. A fault of the
        /// host's own code keeps searching: nothing is recorded and nothing unwound.
        int FaultFilter(seh::x64::Frame& frame, EXCEPTION_POINTERS* raised) noexcept
        {
            const auto hostFault = g_hostFault.load(std::memory_order_acquire);
            if (hostFault && hostFault()) return EXCEPTION_CONTINUE_SEARCH;
            return seh::x64::Filter(frame, raised);
        }

        /// The owner's code is reached by a call of its own (seh::Called), which is what the guard covers.
        __declspec(noinline) bool Guarded(void (*fn)(void*), void* context, seh::Fault* fault)
        {
            seh::x64::Frame frame{ seh::Catch::Any, {} };
            __try
            {
                seh::Called(fn, context);
                return true;
            }
            __except (FaultFilter(frame, GetExceptionInformation()))
            {
                *fault = frame.fault;
                return false;
            }
        }
#else
        /// Holds no object with a destructor: the guard may leave it through a longjmp. The owner's code is
        /// reached by a call of its own (seh::Called), which is what the x86-64 guard covers.
        __declspec(noinline) bool Guarded(void (*fn)(void*), void* context, seh::Fault* fault)
        {
            WXL_SEH_TRY(seh::Catch::Any)
            {
                seh::Called(fn, context);
                return true;
            }
            WXL_SEH_EXCEPT
            {
                *fault = WXL_SEH_FAULT();
                return false;
            }
        }
#endif
    }

    Id Add(const char* name, const char* folder)
    {
        const Id count = g_count.load();
        if (count == kMaxOwners) return kCore;
        auto* owner = new Owner();
        owner->name   = name ? name : "extension";
        owner->folder = folder && *folder ? folder : owner->name;
        g_owners[count] = owner;
        g_count.store(count + 1, std::memory_order_release);
        return count + 1;
    }

    const char* Name(Id owner)
    {
        if (owner == kCore) return "core";
        const Owner* o = Find(owner);
        return o ? o->name.c_str() : "?";
    }

    void GrantLowLevel(Id owner)
    {
        if (Owner* o = Find(owner)) o->lowLevel = true;
    }

    bool LowLevel(Id owner)
    {
        if (owner == kCore) return true;
        const Owner* o = Find(owner);
        return o && o->lowLevel;
    }

    const char* Folder(Id owner)
    {
        const Owner* o = Find(owner);
        return o ? o->folder.c_str() : "";
    }

    bool Running(Id owner)
    {
        if (owner == kCore) return true;
        const Owner* o = Find(owner);
        return o && o->running.load(std::memory_order_acquire);
    }

    Id Current() { return g_current; }

#if !defined(WXL_ARCH_X86)
    void SetHostFault(bool (*fn)()) { g_hostFault.store(fn, std::memory_order_release); }
#endif

    bool Call(Id owner, const char* what, void (*fn)(void*), void* context)
    {
        const Id previous = g_current;
        g_current         = owner;
        if (owner == kCore)
        {
            fn(context);
            g_current = previous;
            return true;
        }
        seh::Fault fault;
        const bool returned = Guarded(fn, context, &fault);
        g_current           = previous;
        if (returned) return true;

        if (fault.code == EXCEPTION_STACK_OVERFLOW) _resetstkoflw();
        char described[256];
        Describe(fault, described, sizeof described);
        char reason[320];
        std::snprintf(reason, sizeof reason, "%s in %s", described, what ? what : "a call");
        Disable(owner, reason);
        return false;
    }

    void OnDisable(const char* what, TakeBack takeBack, Kept kept)
    {
        if (takeBack) Kinds().push_back(Kind{ what, takeBack, kept });
    }

    namespace
    {
        /// Stops calling the owner's code and takes back what it holds; false when that was done already. `held`
        /// says what was taken back and what was kept.
        bool Stop(Owner* o, Id owner, std::string& held);
    }

    void Disable(Id owner, const char* reason)
    {
        Owner*      o = Find(owner);
        std::string held;
        if (!o || !Stop(o, owner, held)) return;
        WLOG_ERROR("extensions: '%s' is disabled: %s; %s", o->name.c_str(), reason ? reason : "no reason given",
                   held.c_str());
    }

    void Retire(Id owner)
    {
        Owner*      o = Find(owner);
        std::string held;
        if (!o || !Stop(o, owner, held)) return;
        WLOG_INFO("extensions: '%s' ends; %s", o->name.c_str(), held.c_str());
    }

    namespace
    {
        bool Stop(Owner* o, Id owner, std::string& held)
        {
            if (!o->running.exchange(false)) return false;
            std::string taken, kept;
            for (const Kind& kind : Kinds())
            {
                const uint32_t n = kind.takeBack(owner);
                if (n)
                {
                    if (!taken.empty()) taken += ", ";
                    taken += std::to_string(n) + " " + kind.what;
                }
                const uint32_t k = kind.kept ? kind.kept(owner) : 0;
                if (k)
                {
                    if (!kept.empty()) kept += ", ";
                    kept += std::to_string(k) + " resident " + kind.what;
                }
            }
            held = taken.empty() ? "it held nothing to take back" : "taken back: " + taken;
            if (!kept.empty()) held += "; kept: " + kept;
            return true;
        }
    }
}
