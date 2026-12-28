// SPDX-License-Identifier: GPL-3.0-or-later
// What is noted while a call stands on the stack, and must not outlive it.
//
// A script error leaves by a jump, to the protected call of the script state it was raised on. For an error raised on another state
// than the one a function was called with, a coroutine kept from before, that call may be anywhere further out: no destructor of the
// frames between runs, and neither does the line that would take the note back. So such a note is never believed for being there:
// it holds the place of an object on the stack and a number that object alone has, and it stands while the object is further out than
// the function that asks and still has the number.
//
// A call further out may still stand when one inside was jumped over, so nothing of this waits for a frame or empties a whole list.

#pragma once

#include "wxl/abi/Common.h"

#include <cstdint>
#include <list>
#include <utility>

namespace wxl::stack
{
    /// An object of a call that stands. On the stack only.
    class Place
    {
    public:
        Place() : number_(++s_last) {}
        ~Place() { number_ = 0; }
        Place(const Place&)            = delete;
        Place& operator=(const Place&) = delete;

        uint64_t Number() const { return number_; }

    private:
        static inline thread_local uint64_t s_last = 0;

        volatile uint64_t number_; ///< read, at the worst, where another frame's bytes are by now
    };

    /// The note of a place: empty, or of the thread that made it, which alone may ask.
    class Noted
    {
    public:
        constexpr Noted() = default;
        explicit Noted(const Place& place) : at_(&place), number_(place.Number()) {}

        /// Whether that call is still open. What lies further out than this function is stack in use, and can be read.
        WXL_NOINLINE bool Stands() const
        {
            const volatile char here = 0;
            return at_ && reinterpret_cast<uintptr_t>(at_) > reinterpret_cast<uintptr_t>(&here) && at_->Number() == number_;
        }

    private:
        const Place* at_     = nullptr;
        uint64_t     number_ = 0;
    };

    /// Whether a call of some kind is open: the outermost one is noted, and those inside it need no note. One for each thread that
    /// makes such calls.
    class Outermost
    {
    public:
        constexpr Outermost() = default;
        bool Stands() const { return noted_.Stands(); }

        /// Around one call.
        class Here
        {
        public:
            explicit Here(Outermost& of) : of_(of), first_(!of.Stands()) // the number of place_ is new by then, also where a dead one was
            {
                if (first_) of_.noted_ = Noted(place_);
            }
            ~Here()
            {
                if (first_) of_.noted_ = Noted();
            }
            Here(const Here&)            = delete;
            Here& operator=(const Here&) = delete;

            /// No other stood when it began.
            bool First() const { return first_; }

        private:
            Place      place_;
            Outermost& of_;
            const bool first_;
        };

    private:
        Noted noted_;
    };

    /// Something kept for each open call of some kind, on one thread. It is kept here and not in the call's frame, for it is freed,
    /// and may be read or written, after a jump over that frame.
    template <class T>
    class Kept
    {
    public:
        /// Those of the calls that stand, the outermost first.
        std::list<std::pair<Noted, T>>& Standing()
        {
            list_.remove_if([](const auto& one) { return !one.first.Stands(); });
            return list_;
        }

        /// Around one call.
        class Here
        {
        public:
            Here(Kept& of, T value) : of_(of)
            {
                of_.Standing().emplace_back(Noted(place_), std::move(value));
                own_ = &of_.list_.back().second;
            }
            /// It stands, so it is in the list still; what is behind it was jumped over.
            ~Here()
            {
                while (&of_.list_.back().second != own_) of_.list_.pop_back();
                of_.list_.pop_back();
            }
            Here(const Here&)            = delete;
            Here& operator=(const Here&) = delete;

            T& operator*() const { return *own_; }
            T* operator->() const { return own_; }

        private:
            Place place_;
            Kept& of_;
            T*    own_;
        };

    private:
        std::list<std::pair<Noted, T>> list_;
    };
}
