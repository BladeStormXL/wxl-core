// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.items service over a 64-bit client's "items" table: the client tells its answers to one function, has one range of numbers
// and asks one function for a line; the host has several extensions share them.
//
// The ranges of the extensions make one, from the lowest number to the highest: a request that leaves a gap is refused, for the
// client would take real items in it for some that come and go. Only the end of an extension can leave one, and the client's range
// then goes on over it: the items of the others stay what they were.
//
// The lines are one text for the client, a row for each. While they are asked for it refuses every function of its main thread, and
// a tooltip is half written: the services refuse by themselves for that time, and what an extension that faults there holds is taken
// back at the next frame. The end of any extension only takes its things off the lists, and the frame brings the client to the rest.

#include "host/Bridges.hpp"

#include "common/Log.hpp"
#include "host/ClientTables.hpp"
#include "host/Listeners.hpp"
#include "runtime/Owners.hpp"
#include "runtime/extensions/Services.hpp"
#include "runtime/script/Interface.hpp"
#include "wxl/abi/Items.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>

namespace
{
    namespace client = wxl::host::client;
    namespace ci     = wxl::host::client::items;
    namespace owners = wxl::runtime::owners;

    static_assert(ci::kAnswered == WXL_ITEM_ANSWERED && ci::kRefused == WXL_ITEM_REFUSED && ci::kLineSize == WXL_ITEM_LINE_TEXT);

    using AnswerFn = int(__cdecl*)(void* user, const WXL_ItemAnswer* answer);
    using LineFn   = int(__cdecl*)(void* user, uint32_t id, char* text, uint32_t size, uint32_t* argb);

    /// Both numbers in it; 0, 0 for none.
    struct Range
    {
        uint32_t first = 0, last = 0;
        bool     operator==(const Range&) const = default;
    };
    using Ranges = std::map<owners::Id, Range>;

    bool                           g_serving = false;
    Ranges                         g_ranges; ///< what each extension asks, none of them empty
    wxl::host::Listeners<AnswerFn> g_answers;
    wxl::host::Listeners<LineFn>   g_lines;

    // What the client has.
    Range g_range;
    bool  g_gap = false; ///< whether it goes over numbers nobody asked for
    bool  g_answerSet = false, g_lineSet = false;

    bool g_roomTold = false; ///< whether the log has said that a line had no room

    /// Whether the caller may go on: the main thread, outside of a line, an extension that runs.
    bool May(const char* what)
    {
        const char* const why = wxl::runtime::iface::Refusal();
        if (!why) return g_serving && owners::Running(owners::Current());
        WLOG_WARN("items: %s called by '%s' %s: refused", what, owners::Name(owners::Current()), why);
        return false;
    }

    /// From the lowest number of all to the highest; `gap` says whether one between them is in no range. An extension that was disabled
    /// in a line and still waits for its frame asks for nothing any more.
    Range Cover(const Ranges& ranges, bool& gap)
    {
        gap = false;
        std::vector<Range> all;
        for (const auto& [owner, range] : ranges)
            if (owners::Running(owner)) all.push_back(range);
        if (all.empty()) return {};
        std::sort(all.begin(), all.end(), [](const Range& a, const Range& b) { return a.first < b.first; });
        Range cover = all.front();
        for (const Range& range : all)
        {
            if (range.first > uint64_t{ cover.last } + 1) gap = true;
            cover.last = (std::max)(cover.last, range.last);
        }
        return cover;
    }

    /// Brings the client to the ranges asked; false when it refuses, and it has then what it had.
    bool SyncRange()
    {
        bool        gap;
        const Range wanted = Cover(g_ranges, gap);
        if (wanted != g_range && !ci::SetVolatile(wanted.first, wanted.last)) return false;
        g_range = wanted;
        if (gap && !g_gap)
            WLOG_INFO("items: the range %u to %u goes on over the numbers an extension no longer asks for", wanted.first, wanted.last);
        g_gap = gap;
        return true;
    }

    int OnClientAnswer(uint32_t id, uint32_t what, uint32_t flags, const uint8_t* tail, uint32_t size)
    {
        if (!g_serving) return 0;
        bool offDisk = false;
        g_answers.Each("WXL_ItemsApi::OnAnswer", [&](AnswerFn fn, void* user) {
            // Its own for each: one that writes in it changes nothing for the next.
            const WXL_ItemAnswer answer{ sizeof(WXL_ItemAnswer), id, what, flags, tail, tail ? size : 0, 0 };
            if (fn(user, &answer)) offDisk = true;
        });
        return offDisk ? 1 : 0;
    }

    /// The lines of all in `text`, a row for each, in the colour of the first; the codes of a text give the others theirs.
    int OnClientLine(uint32_t id, char* text, uint32_t size, uint32_t* argb)
    {
        if (!g_serving || !text || !size || !argb) return 0;
        size_t     length = 0;
        const auto append = [&](LineFn fn, void* user) {
            char     line[ci::kLineSize] = {};
            uint32_t colour              = 0xFFFFFFFFu;
            if (!fn(user, id, line, sizeof line, &colour)) return;
            line[sizeof line - 1] = 0;
            const size_t bytes    = std::strlen(line);
            if (!bytes) return;
            char open[16] = "";
            if (length) std::snprintf(open, sizeof open, "\n|c%08X", static_cast<unsigned>(colour));
            const char* const close = length ? "|r" : "";
            const size_t      all   = std::strlen(open) + bytes + std::strlen(close);
            if (length + all >= size)
            {
                if (!g_roomTold)
                    WLOG_WARN("items: the line of '%s' for item %u has no room under those before it: left out",
                              owners::Name(owners::Current()), id);
                g_roomTold = true;
                return;
            }
            if (!length) *argb = colour;
            std::snprintf(text + length, size - length, "%s%s%s", open, line, close);
            length += all;
        };
        owners::Hold("while the tooltip of an item is written", [&] { g_lines.Each("WXL_ItemsApi::OnNameLine", append); });
        return length ? 1 : 0;
    }

    void SyncFunctions()
    {
        if (g_answers.Any() != g_answerSet && ci::SetAnswer(g_answerSet ? nullptr : &OnClientAnswer)) g_answerSet = !g_answerSet;
        if (g_lines.Any() != g_lineSet && ci::SetNameLine(g_lineSet ? nullptr : &OnClientLine)) g_lineSet = !g_lineSet;
    }

    int __cdecl OnAnswer(AnswerFn fn, void* user)
    {
        if (!fn) return WXL_E_INVALID_ARGUMENT;
        if (!May("OnAnswer")) return WXL_E_DENIED;
        g_answers.Add(owners::Current(), fn, user);
        SyncFunctions();
        return WXL_OK;
    }

    int __cdecl SetVolatile(uint32_t first, uint32_t last)
    {
        if (first > last) return WXL_E_INVALID_ARGUMENT;
        if (!May("SetVolatile")) return WXL_E_DENIED;
        const owners::Id owner = owners::Current();
        const Range      asked{ first, last };
        const auto       held = g_ranges.find(owner);
        if ((held == g_ranges.end() ? Range{} : held->second) == asked) return WXL_OK;
        Ranges next = g_ranges;
        if (asked == Range{}) next.erase(owner);
        else next[owner] = asked;
        bool        gap;
        const Range cover = Cover(next, gap);
        if (gap && asked != Range{})
        {
            WLOG_WARN("items: the range %u to %u of '%s' would leave a gap in %u to %u, that of all the extensions: refused", first, last,
                      owners::Name(owner), cover.first, cover.last);
            return WXL_E_DENIED;
        }
        g_ranges.swap(next);
        if (SyncRange()) return WXL_OK;
        g_ranges.swap(next);
        return WXL_E_DENIED;
    }

    int __cdecl OnNameLine(LineFn fn, void* user)
    {
        if (!fn) return WXL_E_INVALID_ARGUMENT;
        if (!May("OnNameLine")) return WXL_E_DENIED;
        g_lines.Add(owners::Current(), fn, user);
        SyncFunctions();
        return WXL_OK;
    }

    const WXL_ItemsApi g_api = { sizeof(WXL_ItemsApi), WXL_ITEMS_API_VERSION, &OnAnswer, &SetVolatile, &OnNameLine };
}

namespace wxl::host
{
    bool PublishItems()
    {
        if (!client::g_items) return false;
        g_serving = true;
        owners::OnDisable("item ranges", [](owners::Id owner) { return static_cast<uint32_t>(g_ranges.erase(owner)); });
        owners::OnDisable("item listeners", [](owners::Id owner) { return g_answers.Drop(owner) + g_lines.Drop(owner); });
        runtime::extensions::PublishInterface(WXL_ITEMS_API_NAME, WXL_ITEMS_API_VERSION, const_cast<WXL_ItemsApi*>(&g_api));
        return true;
    }

    void ItemsFrame()
    {
        if (!g_serving) return;
        SyncRange();
        SyncFunctions();
    }

    void WithdrawItems()
    {
        if (!g_serving) return;
        g_answers.Clear();
        g_lines.Clear();
        g_ranges.clear();
        SyncRange();
        SyncFunctions();
        g_serving = false;
    }
}
