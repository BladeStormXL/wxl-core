// SPDX-License-Identifier: GPL-3.0-or-later
// What is noted while a call stands on the stack, and must not outlive it.
//
// A script error leaves by a jump, to the protected call of the script state it was raised on. For an error raised on another state
// than the one a function was called with, a coroutine kept from before, that call may be anywhere further out: no destructor of the
// frames between runs, and neither does the line that would take the note back.
//
// But the jump of both clients (longjmp) unwinds the stack as Windows does for a fault, and has the handler of every frame it leaves
// called. So a note is taken back by such a handler, of a frame around the call (Around): it goes at the very moment its call is over,
// by a return, a fault, an exception or a jump, and it is kept in the core's own memory. Nothing is concluded from what lies on the stack.
//
// NOT COVERED: a jump that has no handler called, one that puts the registers back by itself. Neither client has one; an extension that
// jumps so over the core's functions leaves their notes behind. A place is kept with most of them for that: a call can only be open for
// one further in on the stack, so such a note is over once something further out than the function that made the call asks. Asked from
// that function itself, or from further in, it is believed: a walk of the bus is taken for open and lets nothing go, and what ran
// further in is still named.

#pragma once

#include "wxl/Common.hpp"

#include <cstdint>
#include <iterator>
#include <list>
#include <type_traits>
#include <utility>

#if defined(WXL_ARCH_X86)
/// The handler of a frame of Around, a C function so the image's SafeSEH table can name it.
extern "C" inline EXCEPTION_DISPOSITION __cdecl wxl_stack_x86_left(EXCEPTION_RECORD* record, void* establisher, CONTEXT*, void*);
#endif

namespace wxl::stack
{
    namespace detail
    {
#if defined(WXL_ARCH_X86)
        /// One registration on the thread's handler chain: the record the system walks, then ours.
        struct Registration
        {
            void* prev;
            void* handler;
            void (*over)(void*);
            void*         note;
            volatile bool linked;

            Registration(void (*fn)(void*), void* what) noexcept
                : prev(seh::x86::ChainHead()), handler(reinterpret_cast<void*>(&wxl_stack_x86_left)), over(fn), note(what), linked(true)
            {
                seh::x86::SetChainHead(this);
            }
            ~Registration()
            {
                if (!linked) return;
                linked = false;
                seh::x86::SetChainHead(prev);
                over(note);
            }
            Registration(const Registration&)            = delete;
            Registration& operator=(const Registration&) = delete;
        };

        WXL_NOINLINE inline void Enclose(void (*fn)(void*), void* context, void (*over)(void*), void* note)
        {
            const Registration registration(over, note);
            fn(context);
        }
#else
        WXL_NOINLINE inline void Enclose(void (*fn)(void*), void* context, void (*over)(void*), void* note)
        {
            __try
            {
                seh::Called(fn, context);
            }
            __finally
            {
                over(note);
            }
        }
#endif
    }

    /// f(), then over(), once, however the call ends. After a jump over() runs before anything where the jump lands, while the frames
    /// further out are still whole. It only puts back what the core notes: it calls nothing of the client nor of an extension.
    template <class F, class Over>
    void Around(F&& f, Over&& over)
    {
        using Fn   = std::remove_reference_t<F>;
        using Last = std::remove_reference_t<Over>;
        detail::Enclose([](void* p) { (*static_cast<Fn*>(p))(); }, const_cast<void*>(static_cast<const void*>(&f)),
                        [](void* p) { (*static_cast<Last*>(p))(); }, const_cast<void*>(static_cast<const void*>(&over)));
    }

    /// The place of a call on the stack of its thread, the only one that may ask. Never read, only compared.
    class Noted
    {
    public:
        constexpr Noted() = default;
        explicit Noted(const volatile void* at) : at_(reinterpret_cast<uintptr_t>(at)) {}

        /// Whether the call may still be open for the function that asks.
        WXL_NOINLINE bool Stands() const
        {
            const volatile char here = 0;
            return at_ > reinterpret_cast<uintptr_t>(&here);
        }

    private:
        uintptr_t at_ = 0;
    };

    /// Whether a call of some kind is open: the outermost one is noted. One for each thread that makes such calls.
    class Outermost
    {
    public:
        constexpr Outermost() = default;
        bool Stands() const { return noted_.Stands(); }

        /// f(first), then over(first), as stack::Around. `first`: no other stood when it began.
        template <class F, class Over>
        void Around(F&& f, Over&& over)
        {
            const volatile char place = 0;
            const bool          first = !Stands();
            if (first) noted_ = Noted(&place);
            stack::Around([&] { f(first); },
                          [&] {
                              if (first) noted_ = Noted();
                              over(first);
                          });
        }
        template <class F>
        void Around(F&& f)
        {
            Around(f, [](bool) {});
        }

    private:
        Noted noted_;
    };

    /// Something kept for each open call of some kind, on one thread. It is kept here and not in the call's frame, whose destructors a
    /// jump does not run.
    template <class T>
    class Kept
    {
    public:
        /// Those of the open calls, the outermost first.
        std::list<std::pair<Noted, T>>& Standing()
        {
            list_.remove_if([](const auto& one) { return !one.first.Stands(); });
            return list_;
        }

        /// f(the value), as stack::Around.
        template <class F>
        void Around(T value, F&& f)
        {
            const volatile char place = 0;
            Standing().emplace_back(Noted(&place), std::move(value));
            const auto own = std::prev(list_.end());
            stack::Around([&] { f(own->second); }, [&] { list_.erase(own, list_.end()); }); // and what is behind it
        }

    private:
        std::list<std::pair<Noted, T>> list_;
    };
}

#if defined(WXL_ARCH_X86)
/// Called by the system for each frame it unwinds, and first to ask who takes a fault: nobody here.
extern "C" inline __attribute__((used)) EXCEPTION_DISPOSITION __cdecl wxl_stack_x86_left(EXCEPTION_RECORD* record, void* establisher,
                                                                                         CONTEXT*, void*)
{
    auto* const frame = static_cast<::wxl::stack::detail::Registration*>(establisher);
    if ((record->ExceptionFlags & (EXCEPTION_UNWINDING | EXCEPTION_EXIT_UNWIND)) && frame->linked)
    {
        frame->linked = false; // the system takes it off the chain itself
        frame->over(frame->note);
    }
    return ExceptionContinueSearch;
}
__asm__(".safeseh _wxl_stack_x86_left");
#endif
