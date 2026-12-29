// SPDX-License-Identifier: GPL-3.0-or-later

#include "runtime/Owners.hpp"

#include "common/Log.hpp"
#include "common/Standing.hpp"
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
        /// Why what an owner holds is taken back after its end: another thread, or a client that refused its functions (Hold).
        constexpr int kNotLate = 0, kLateThread = 1, kLateHeld = 2;

        struct Owner
        {
            std::string       name;
            std::string       folder;
            bool              lowLevel = false;
            std::atomic<bool> running{ true };
            uint64_t          code = 0, codeEnd = 0; ///< its DLL: HasCode
            std::atomic<int>  late{ kNotLate }; ///< disabled where nothing could be taken back yet, and why
        };

        struct Kind
        {
            const char* what;
            TakeBack    takeBack;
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

        thread_local Id               g_current = kCore; ///< it counts while a call of g_calls stands
        thread_local Handler          g_handler;         ///< as g_current
        thread_local stack::Outermost g_calls;           ///< the calls of this thread into an owner, or into the core for one
        struct Open
        {
            Id      owner;
            Handler handler;
        };
        constexpr uint32_t    kMostOpen = 64;
        thread_local Open     g_open[kMostOpen]; ///< the calls of g_calls, the outermost first
        thread_local uint32_t g_openCount = 0;   ///< as g_current; those there was no room for count too

        thread_local const void* g_innermost = nullptr; ///< as g_current: where the innermost of them comes back to

        thread_local const char*      g_held = nullptr;
        thread_local stack::Outermost g_holding; ///< the calls of Hold of this thread: g_held is the text of the outermost

        void (*g_note)(Place& place)                        = nullptr;
        void (*g_putBack)(const Place& place, bool damaged) = nullptr;

        std::atomic<DWORD> g_mainThread{ 0 }; ///< 0: any thread takes back
        std::atomic<bool>  g_late{ false };   ///< an owner waits for TakeBackLate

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

        std::atomic<bool (*)()> g_hostFault{ nullptr };
        std::atomic<void (*)(Id)> g_stop{ nullptr };
        std::atomic<void (*)(Id, const Handler&)> g_returned{ nullptr };
        std::atomic<uintptr_t (*)()>      g_leaveClient{ nullptr };
        std::atomic<void (*)(uintptr_t)>  g_backToClient{ nullptr };

        void Stopped(Id owner)
        {
            if (const auto stop = g_stop.load(std::memory_order_acquire)) stop(owner);
        }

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

    const char* Folder(Id owner)
    {
        const Owner* o = Find(owner);
        return o ? o->folder.c_str() : "";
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

    void OnStop(void (*stop)(Id owner)) { g_stop.store(stop, std::memory_order_release); }

    bool Running(Id owner)
    {
        if (owner == kCore) return true;
        const Owner* o = Find(owner);
        return o && o->running.load(std::memory_order_acquire);
    }

    Id Current() { return g_calls.Stands() ? g_current : kCore; }

    void Resume(Id owner) { g_current = owner; }

    void SetPlace(void (*note)(Place& place), void (*putBack)(const Place& place, bool damaged))
    {
        g_note    = note;
        g_putBack = putBack;
    }

    void SetHostFault(bool (*fn)()) { g_hostFault.store(fn, std::memory_order_release); }

    void SetHostMark(uintptr_t (*leave)(), void (*back)(uintptr_t mark))
    {
        g_backToClient.store(back, std::memory_order_release);
        g_leaveClient.store(back ? leave : nullptr, std::memory_order_release);
    }

    bool Runs(Id owner, const Handler& handler)
    {
        if (!g_calls.Stands()) return false;
        for (uint32_t i = 0; i < g_openCount && i < kMostOpen; ++i)
            if (g_open[i].owner == owner && g_open[i].handler == handler) return true;
        return false;
    }

    void HasCode(Id owner, const void* module)
    {
        Owner* const o = Find(owner);
        if (!o) return;
        o->code = o->codeEnd = 0;
        if (!module) return;
        const auto* const dos = static_cast<const IMAGE_DOS_HEADER*>(module);
        const auto* const nt  = reinterpret_cast<const IMAGE_NT_HEADERS*>(static_cast<const uint8_t*>(module) + dos->e_lfanew);
        o->code               = reinterpret_cast<uintptr_t>(module);
        o->codeEnd            = o->code + nt->OptionalHeader.SizeOfImage;
    }

    Entered OnStack()
    {
        const void* const end   = g_calls.Stands() ? g_innermost : nullptr;
        const auto        whose = [](const void* at) {
            const uint64_t address = reinterpret_cast<uintptr_t>(at);
            for (Id id = g_count.load(std::memory_order_acquire); id >= 1; --id)
                if (address >= g_owners[id - 1]->code && address < g_owners[id - 1]->codeEnd) return id;
            return kCore;
        };
        // Who asks is most often a few frames away: the whole stack is only read when those do not tell.
        constexpr USHORT kFew = 16, kMost = 256;
        void*            frames[kMost];
        for (const USHORT most : { kFew, kMost })
        {
            const USHORT count = RtlCaptureStackBackTrace(0, most, frames, nullptr);
            const auto   ends  = [&](USHORT i) { return i == count || frames[i] == end; };
            USHORT       i     = 0;
            while (!ends(i) && whose(frames[i]) == kCore) ++i;
            const Id owner = ends(i) ? kCore : whose(frames[i]);
            while (owner != kCore && !ends(i + 1) && whose(frames[i + 1]) == owner) ++i;
            if (i + 1 >= count && count == most && most != kMost) continue; // it may go on further out
            if (owner == kCore) return {};
            DWORD64           base     = 0;
            const auto* const function = RtlLookupFunctionEntry(reinterpret_cast<DWORD64>(frames[i]), &base, nullptr);
            return { owner, function ? reinterpret_cast<const void*>(base + function->BeginAddress) : frames[i] };
        }
        return {};
    }

    Handler RunningHandler() { return g_calls.Stands() ? g_handler : Handler{}; }

    void OnReturned(void (*fn)(Id owner, const Handler& handler)) { g_returned.store(fn, std::memory_order_release); }

    namespace
    {
        /// `from`: where the call comes back to, as the stack has it.
        bool CallAs(Id owner, const char* what, void (*fn)(void*), void* context, bool last, const Handler& handler, const void* from);
    }

    WXL_NOINLINE bool Call(Id owner, const char* what, void (*fn)(void*), void* context, const Handler& handler)
    {
        return CallAs(owner, what, fn, context, false, handler, WXL_RETURN_ADDRESS());
    }

    WXL_NOINLINE bool CallLast(Id owner, const char* what, void (*fn)(void*), void* context)
    {
        return CallAs(owner, what, fn, context, true, {}, WXL_RETURN_ADDRESS());
    }

    namespace
    {
        /// The state a fault left may be damaged: a second fault, here, would end the process.
        void PutBack(const Place& place, const char* name)
        {
            struct Step
            {
                const Place& place;
                bool         damaged;
            };
            for (const bool damaged : { false, true })
            {
                Step       step{ place, damaged };
                seh::Fault fault;
                if (Guarded([](void* p) { g_putBack(static_cast<Step*>(p)->place, static_cast<Step*>(p)->damaged); }, &step, &fault)) return;
                if (fault.code == EXCEPTION_STACK_OVERFLOW) _resetstkoflw();
                char described[256];
                Describe(fault, described, sizeof described);
                WLOG_ERROR("extensions: after the fault of '%s', the client's state could not be put back%s: %s", name, damaged ? " at all" : " whole", described);
            }
        }

        bool CallAs(Id owner, const char* what, void (*fn)(void*), void* context, bool last, const Handler& handler, const void* from)
        {
            // Disabled and not taken back yet: none of its code runs, whatever still names it.
            if (const Owner* o = Find(owner); !last && o && o->late.load(std::memory_order_acquire)) return false;
            const Id      previous = Current();
            const Handler outer = g_handler, own = Known(what, handler);
            const uint32_t open = g_calls.Stands() ? g_openCount : 0;
            const void* const further = g_innermost;
            const auto    leave = owner == kCore ? nullptr : g_leaveClient.load(std::memory_order_acquire);
            uintptr_t     mark  = 0;
            seh::Fault    fault;
            Place         place{};
            bool          returned = true;
            g_calls.Around(
                [&](bool) {
                    g_current = owner, g_handler = own;
                    if (open < kMostOpen) g_open[open] = { owner, own };
                    g_openCount = open + 1, g_innermost = from;
                    if (leave) mark = leave();
                    if (owner == kCore) return fn(context);
                    if (g_note) g_note(place);
                    returned = Guarded(fn, context, &fault);
                },
                [&](bool) {
                    g_current = previous, g_handler = outer, g_openCount = open, g_innermost = further;
                    if (!leave) return;
                    if (const auto back = g_backToClient.load(std::memory_order_acquire)) back(mark);
                });
            if (returned)
            {
                const auto   told = owner == kCore ? nullptr : g_returned.load(std::memory_order_acquire);
                const DWORD  main = told ? g_mainThread.load(std::memory_order_acquire) : 0;
                if (told && (!main || main == GetCurrentThreadId())) told(owner, own);
                return true;
            }

            if (fault.code == EXCEPTION_STACK_OVERFLOW) _resetstkoflw();
            char described[256];
            Describe(fault, described, sizeof described);
            char reason[320];
            std::snprintf(reason, sizeof reason, "%s in %s", described, what ? what : "a call");
            if (g_putBack)
            {
                WLOG_ERROR("extensions: '%s' faulted: %s", Name(owner), reason);
                PutBack(place, Name(owner));
            }
            Disable(owner, reason);
            return false;
        }
    }

    void OnDisable(const char* what, TakeBack takeBack)
    {
        if (takeBack) Kinds().push_back(Kind{ what, takeBack });
    }

    namespace
    {
        /// Stops calling the owner's code and takes back what it holds; false when that was done already. `held`
        /// says what was taken back.
        bool Stop(Owner* o, Id owner, std::string& held);

        /// What `owner` holds, taken back kind by kind, in words.
        std::string TakeAll(Id owner);
    }

    void Disable(Id owner, const char* reason)
    {
        Owner*      o = Find(owner);
        std::string held;
        if (!o) return;
        const DWORD mainThread = g_mainThread.load(std::memory_order_acquire);
        const bool  elsewhere  = mainThread && GetCurrentThreadId() != mainThread;
        if (elsewhere || Held())
        {
            if (!o->running.exchange(false)) return;
            Stopped(owner);
            o->late.store(elsewhere ? kLateThread : kLateHeld, std::memory_order_release);
            g_late.store(true, std::memory_order_release);
            WLOG_ERROR("extensions: '%s' is disabled: %s; what it holds is taken back %s", o->name.c_str(),
                       reason ? reason : "no reason given", elsewhere ? "on the main thread" : "at the next frame");
            return;
        }
        if (!Stop(o, owner, held)) return;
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

    void Hold(const char* why, void (*fn)(void*), void* context)
    {
        g_holding.Around([&](bool first) {
            if (first) g_held = why;
            fn(context);
        });
    }
    const char* Held() { return g_holding.Stands() ? g_held : nullptr; }

    bool RefusedHere(const char* call)
    {
        const char* const why = Held();
        if (!why) return false;
        WLOG_WARN("%s called by '%s' %s: refused", call, Name(Current()), why);
        return true;
    }

    void MainThread() { g_mainThread.store(GetCurrentThreadId(), std::memory_order_release); }

    uint32_t TakeBackLate()
    {
        if (!g_late.load(std::memory_order_acquire) || !g_late.exchange(false)) return 0;
        uint32_t   owners = 0;
        const Id   count  = g_count.load(std::memory_order_acquire);
        for (Id owner = 1; owner <= count; ++owner)
        {
            Owner* o = g_owners[owner - 1];
            const int late = o->late.exchange(kNotLate);
            if (!late) continue;
            const std::string held = TakeAll(owner);
            WLOG_INFO("extensions: '%s', disabled %s: %s", o->name.c_str(),
                      late == kLateThread ? "on another thread" : "while the client refused its functions", held.c_str());
            ++owners;
        }
        return owners;
    }

    namespace
    {
        bool Stop(Owner* o, Id owner, std::string& held)
        {
            // An owner disabled where nothing could be taken back is stopped already, and still holds everything.
            const bool ran = o->running.exchange(false);
            const int  late = o->late.exchange(kNotLate);
            if (!ran && !late) return false;
            if (ran) Stopped(owner);
            held = TakeAll(owner);
            return true;
        }

        std::string TakeAll(Id owner)
        {
            std::string taken;
            for (const Kind& kind : Kinds())
            {
                const uint32_t n = kind.takeBack(owner);
                if (n)
                {
                    if (!taken.empty()) taken += ", ";
                    taken += std::to_string(n) + " " + kind.what;
                }
            }
            return taken.empty() ? "it held nothing to take back" : "taken back: " + taken;
        }
    }
}
