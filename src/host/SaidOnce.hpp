// SPDX-License-Identifier: GPL-3.0-or-later
// A script error of an extension is an error of the log in every build, said once: a handler that is called each frame and fails each
// time has one line, until it goes well again. A handler that runs inside itself is one run, the outermost.
//
// A function of an extension in the place of one of the client is called by the client, and no Call of its own is around it: who asks is
// then told by the code on the stack, and what asked is the function the client entered. Nothing tells where its run ends, so a frame stands
// for one: it is said again once a frame has passed in which it asked and nothing of it failed, or once it has asked for nothing for a good
// while. Nothing is kept of an extension that has stopped.

#pragma once

#include "common/Log.hpp"
#include "runtime/Owners.hpp"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace wxl::host::said
{
    /// What failed: the handler of an extension, by its function and what it was given, or, with neither, what the extension asked for.
    struct Handler
    {
        runtime::owners::Id owner;
        const char*         what;
        const void*         fn   = nullptr;
        const void*         user = nullptr;
    };

    namespace detail
    {
        struct Failing
        {
            runtime::owners::Id owner;
            std::string         what;
            const void*         fn;
            const void*         user;
            bool                asked = false; ///< by a handler, of a service: FirstAsked
            bool                now   = false; ///< in the run of that handler that goes on, or in this frame
            bool                bare  = false; ///< by the code of an extension that no Call of its own is around: told by frames
            bool                well  = false; ///< `bare`: something it asked for was done in this frame
            uint32_t            quiet = 0;     ///< `bare`: the frames since it asked last

            bool Is(const Handler& h) const { return owner == h.owner && fn == h.fn && user == h.user && what == h.what; }
        };
        inline std::vector<Failing> g_failing;
        constexpr size_t            kMost = 256; ///< then the oldest is forgotten, and may be said again
        constexpr uint32_t          kQuiet = 600; ///< frames without a word from a hook until it is forgotten: while it is not, Answered looks
    }

    /// It failed: whether that is to be said. Main thread, as Well.
    inline bool First(const Handler& h)
    {
        for (auto& one : detail::g_failing)
            if (one.Is(h)) return one.now = true, false;
        if (detail::g_failing.size() >= detail::kMost) detail::g_failing.erase(detail::g_failing.begin());
        detail::g_failing.push_back({ h.owner, h.what, h.fn, h.user, false, true });
        return true;
    }

    /// A run of a handler of an extension is over, `returned` or not: once it went well, runs inside it too, its next failure is said again.
    inline void Ran(const Handler& h, bool returned)
    {
        namespace owners = runtime::owners;
        if (detail::g_failing.empty() || owners::Runs(h.owner, owners::Known(h.what, { h.fn, h.user }))) return;
        std::erase_if(detail::g_failing, [&](auto& one) { return one.Is(h) && !std::exchange(one.now, false) && returned; });
    }

    /// It went well: its next failure is said again.
    inline void Well(const Handler& h)
    {
        if (!detail::g_failing.empty()) std::erase_if(detail::g_failing, [&](const auto& one) { return one.Is(h); });
    }

    /// A handler returned: what it asked for in vain is said again once it has run without that.
    inline void Returned(runtime::owners::Id owner, const runtime::owners::Handler& handler)
    {
        if (runtime::owners::Runs(owner, handler)) return; // it ran inside itself, and goes on
        bool left = false;
        std::erase_if(detail::g_failing, [&](auto& one) {
            const bool over = one.asked && one.owner == owner && one.fn == handler.fn && one.user == handler.user && !std::exchange(one.now, false);
            left |= one.asked && !over;
            return over;
        });
        if (!left) runtime::owners::OnReturned(nullptr);
    }

    namespace detail
    {
        struct Asker
        {
            Handler handler;
            bool    bare;
        };
        /// Who asks a service for something, now: the handler that runs, or the code of an extension that the client entered by itself.
        inline Asker Asks(const char* what)
        {
            namespace owners              = runtime::owners;
            const owners::Entered code    = owners::OnStack();
            const owners::Id      current = owners::Current();
            if (code.owner != owners::kCore && code.owner != current) return { { code.owner, what, code.fn }, true };
            const owners::Handler running = owners::RunningHandler();
            return { { current, what, running.fn, running.user }, false };
        }
    }

    /// Something an extension asked of a service failed, `what` naming the service: whose name to say, or null when that was said. One line
    /// for the handler, however many times it asks and whatever for, until it runs and nothing of it fails.
    inline const char* FirstAsked(const char* what)
    {
        const detail::Asker by    = detail::Asks(what);
        const bool          first = First(by.handler);
        for (auto& one : detail::g_failing)
            if (one.Is(by.handler)) (by.bare ? one.bare : one.asked) = true;
        if (!by.bare) runtime::owners::OnReturned(&Returned);
        return first ? runtime::owners::Name(by.handler.owner) : nullptr;
    }

    /// Something an extension asked of a service was done. It looks no further when nothing waits for it.
    inline void Answered(const char* what)
    {
        if (std::none_of(detail::g_failing.begin(), detail::g_failing.end(), [&](const auto& one) { return one.bare && one.what == what; })) return;
        const detail::Asker by = detail::Asks(what);
        for (auto& one : detail::g_failing)
            if (one.bare && one.Is(by.handler)) one.well = true;
    }

    /// Each frame of the client.
    inline void Frame()
    {
        std::erase_if(detail::g_failing, [](auto& one) {
            if (!one.bare) return false;
            const bool failed = std::exchange(one.now, false), well = std::exchange(one.well, false);
            one.quiet = failed ? 0 : one.quiet + 1;
            return !failed && (well || one.quiet >= detail::kQuiet);
        });
    }

    /// Once, before any extension: what is kept of one goes with it.
    inline void Open()
    {
        runtime::owners::OnDisable("errors", [](runtime::owners::Id owner) {
            std::erase_if(detail::g_failing, [owner](const auto& one) { return one.owner == owner; });
            return 0u; // nothing that it held
        });
    }
}
