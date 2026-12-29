// SPDX-License-Identifier: GPL-3.0-or-later
// A script error of an extension is an error of the log in every build, said once: a handler that is called each frame and fails each
// time has one line, until it goes well again.

#pragma once

#include "common/Log.hpp"
#include "runtime/Owners.hpp"

#include <cstring>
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
            bool                now   = false; ///< in the run of that handler that goes on

            bool Is(const Handler& h) const { return owner == h.owner && fn == h.fn && user == h.user && what == h.what; }
        };
        inline std::vector<Failing> g_failing;
        constexpr size_t            kMost = 256; ///< then the oldest is forgotten, and may be said again
    }

    /// It failed: whether that is to be said. Main thread, as Well.
    inline bool First(const Handler& h)
    {
        for (const auto& one : detail::g_failing)
            if (one.Is(h)) return false;
        if (detail::g_failing.size() >= detail::kMost) detail::g_failing.erase(detail::g_failing.begin());
        detail::g_failing.push_back({ h.owner, h.what, h.fn, h.user });
        return true;
    }

    /// It went well: its next failure is said again.
    inline void Well(const Handler& h)
    {
        if (!detail::g_failing.empty()) std::erase_if(detail::g_failing, [&](const auto& one) { return one.Is(h); });
    }

    /// A handler returned: what it asked for in vain is said again once it has run without that.
    inline void Returned(runtime::owners::Id owner, const runtime::owners::Handler& handler)
    {
        bool left = false;
        std::erase_if(detail::g_failing, [&](auto& one) {
            const bool over = one.asked && one.owner == owner && one.fn == handler.fn && one.user == handler.user && !std::exchange(one.now, false);
            left |= one.asked && !over;
            return over;
        });
        if (!left) runtime::owners::OnReturned(nullptr);
    }

    /// Something the running handler of an extension asked of a service failed, `what` naming the service: whether that is to be said. One
    /// line for the handler, however many times it asks and whatever for, until it runs and nothing of it fails.
    inline bool FirstAsked(const char* what)
    {
        const runtime::owners::Handler running = runtime::owners::RunningHandler();
        const Handler                  asked{ runtime::owners::Current(), what, running.fn, running.user };
        const bool                     first = First(asked);
        for (auto& one : detail::g_failing)
            if (one.Is(asked)) one.asked = one.now = true;
        runtime::owners::OnReturned(&Returned);
        return first;
    }
}
