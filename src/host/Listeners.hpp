// SPDX-License-Identifier: GPL-3.0-or-later
// The functions several extensions gave for one notice of the client: each is told, in the order they were added.
//
// The client tells one function, and its scripts are then the extensions' to use. So each function runs in three layers: the
// taint set aside, so that what one extension read does not stay for the next; the client's protected call, so that a script error
// one lets out ends there and not in the client, over those that were still to be told; the owners' guard, so that a fault stops
// that extension alone. The frames a script error crosses hold no object with a destructor.
//
// But one raised on another script state, a coroutine kept from before, passes the protected call and jumps further out, over the
// notice itself: the functions behind that one do not hear this notice.
//
// A function may add one, which hears the next notice, and end any extension, which is then called no more. Notices nest.

#pragma once

#include "common/Log.hpp"
#include "common/Standing.hpp"
#include "host/ClientTables.hpp"
#include "host/SaidOnce.hpp"
#include "runtime/Owners.hpp"

#include <deque>

namespace wxl::host
{
    /// Runs fn(context) as `owner`'s code, called by the client. False: it did not return, for a script error or a fault, and
    /// the log says so: a script error once, until the same handler returns again. `handler` and `user` tell it from others of the extension.
    /// On the main thread, where the client takes calls.
    inline bool Tell(runtime::owners::Id owner, const char* what, void (*fn)(void* context), void* context, const void* handler = nullptr,
                     const void* user = nullptr)
    {
        namespace lua    = client::lua;
        namespace owners = runtime::owners;
        struct Telling
        {
            owners::Id  owner;
            const char* what;
            void (*fn)(void*);
            void*       context;
            const void* handler;
            const void* user;
            bool        returned;
        };
        Telling t{ owner, what, fn, context, handler, user, false };
        if (!lua::State()) return owners::Call(owner, what, fn, context, { handler, user });
        lua::AsOwn(
            [](void* p) {
                auto* const       t      = static_cast<Telling*>(p);
                void* const       state  = lua::State();
                const int         top    = lua::Top(state);
                const owners::Id  before = owners::Current();
                const auto        inside = [](void*, void* q) {
                    auto* const c = static_cast<Telling*>(q);
                    c->returned   = owners::Call(c->owner, c->what, c->fn, c->context, { c->handler, c->user });
                    return 0;
                };
                if (lua::Protect(state, 0, inside, t) < 0)
                {
                    owners::Resume(before);
                    const char* const message = lua::Type(state, -1) == 4 ? lua::ToLString(state, -1, nullptr) : nullptr;
                    if (said::First({ t->owner, t->what, t->handler, t->user }))
                        WLOG_ERROR("%s: '%s' let a script error out: %s", t->what, owners::Name(t->owner), message ? message : "?");
                }
                lua::SetTop(state, top);
            },
            &t);
        if (t.returned) said::Well({ owner, what, handler, user });
        return t.returned;
    }

    template <class Fn>
    class Listeners
    {
    public:
        void Add(runtime::owners::Id owner, Fn fn, void* user) { list_.push_back(One{ owner, fn, user, true }); }

        /// Whether one is there to be told.
        bool Any() const
        {
            for (const One& one : list_)
                if (one.live) return true;
            return false;
        }

        /// Takes back those of `owner`, from inside a notice too; answers how many.
        uint32_t Drop(runtime::owners::Id owner)
        {
            uint32_t taken = 0;
            for (One& one : list_)
                if (one.live && one.owner == owner) one.live = false, ++taken;
            Sweep();
            return taken;
        }

        /// call(fn, user) for each, as its extension's code; `call` keeps nothing that needs a destructor.
        template <class Call>
        void Each(const char* what, Call&& call)
        {
            Walk(nullptr, what, call);
        }
        /// For those of one extension.
        template <class Call>
        void EachOf(runtime::owners::Id owner, const char* what, Call&& call)
        {
            Walk(&owner, what, call);
        }

        void Clear()
        {
            for (One& one : list_) one.live = false;
            Sweep();
        }

    private:
        struct One
        {
            runtime::owners::Id owner;
            Fn                  fn;
            void*               user;
            bool                live;
        };

        template <class Call>
        void Walk(const runtime::owners::Id* only, const char* what, Call& call)
        {
            walk_.Around([&](bool) { TellEach(only, what, call); });
            Sweep();
        }

        template <class Call>
        void TellEach(const runtime::owners::Id* only, const char* what, Call& call)
        {
            const size_t count = list_.size(); // one added meanwhile hears the next notice; nothing is erased meanwhile
            for (size_t i = 0; i < count; ++i)
            {
                const One one = list_[i];
                if (!one.live || (only && one.owner != *only) || !runtime::owners::Running(one.owner)) continue;
                struct Context
                {
                    const One* one;
                    Call*      call;
                } context{ &one, &call };
                host::Tell(
                    one.owner, what,
                    [](void* p) {
                        const auto* c = static_cast<const Context*>(p);
                        (*c->call)(c->one->fn, c->one->user);
                    },
                    &context, reinterpret_cast<const void*>(one.fn), one.user);
            }
        }

        void Sweep()
        {
            if (!walk_.Stands()) std::erase_if(list_, [](const One& one) { return !one.live; });
        }

        std::deque<One>  list_;
        stack::Outermost walk_; ///< the notices being told
    };
}
