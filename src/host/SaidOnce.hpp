// SPDX-License-Identifier: GPL-3.0-or-later
// A script error of an extension is an error of the log in every build, said once: a handler that is called each frame and fails each
// time has one line, until it goes well again.

#pragma once

#include "common/Log.hpp"
#include "runtime/Owners.hpp"

#include <cstring>
#include <string>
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
}
