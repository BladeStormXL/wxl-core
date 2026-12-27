// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.drawing service over a 64-bit client's "drawing" table: the client judges each request, keeps what it was asked on
// the widget and draws it; the host adds who asked, since the client does not know one extension from another.
//
// A request goes to the client as it comes, at once, with the taint in place: that of the script that led to it, or none. The
// host sets no taint aside around it (lua::AsOwn, ui::Execute) and never looks at the taint itself.
//
// A BLOCKED REQUEST IS NEVER MADE AGAIN HERE. The client answers 1 to any call made without a taint, in combat and on a
// protected frame too, and cannot see that the core asks for what a script was refused. So nothing of a request that was not
// done is kept: Settle, the one place every answer goes through, returns before it writes anything. What is kept, and so all
// the core ever asks by itself (PutBack), is the end of something the client did.
//
// The end of an extension. Its things are marked, wherever that happens: in the middle of a script that is an addon's, of a
// fault, of a combat. The stock state is put back from the client's frame, outside of any script. What the client would refuse
// a script in combat, clipping and levels, waits there for the end of the combat, on every frame, protected or not: without a
// taint the client would do it, and that is no reason to. An extension that asks for the same thing on the same widget
// meanwhile takes the place of the mark: the last one holds.
//
// The end of a level. The ties to the parent come back, and the level stays the one the frame has at that moment. The table
// takes both in one call, so the level is asked just before. That and the combat are asked of the client's own script
// functions, no table having them: two script functions taken as the interface begins, before any addon runs.
//
// What is kept is a few words for each widget something was done to. All of it goes with the interface, and that of widgets
// that ended is dropped each time the count has doubled.

#include "host/Bridges.hpp"

#include "common/Log.hpp"
#include "host/ClientTables.hpp"
#include "host/DrawingSteps.hpp"
#include "runtime/Owners.hpp"
#include "runtime/extensions/Services.hpp"
#include "runtime/script/Interface.hpp"
#include "wxl/abi/Drawing.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace
{
    namespace client  = wxl::host::client;
    namespace cd      = wxl::host::client::drawing;
    namespace lua     = wxl::host::client::lua;
    namespace ui      = wxl::host::client::ui;
    namespace widgets = wxl::host::client::widgets;
    namespace owners  = wxl::runtime::owners;

    // The numbers of the two are the same: they pass through as they are.
    static_assert(client::kDrawDone == WXL_DRAWING_DONE && client::kDrawRefused == WXL_DRAWING_REFUSED &&
                  client::kDrawBlocked == WXL_DRAWING_BLOCKED);
    static_assert(client::kClipChildren == WXL_CLIP_CHILDREN && client::kClipOwn == WXL_CLIP_OWN && client::kClipMouse == WXL_CLIP_MOUSE);
    static_assert(client::kLevelFixed == WXL_LEVEL_FIXED && client::kStrataFixed == WXL_STRATA_FIXED);

    enum class Kind : uint32_t { Clip, Level, SubLevel };
    using Thing = std::pair<WXL_Widget, Kind>;

    /// Something the client did for an extension that is not the stock state.
    struct Held
    {
        owners::Id owner;
        int32_t    level; ///< a level: the one asked for
        bool       ended; ///< its extension is gone: to put back
    };

    // Main thread only, all of it.
    bool                  g_serving = false;
    std::map<Thing, Held> g_held;
    bool                  g_ended   = false; ///< one of them is to be put back
    constexpr size_t      kSweepLeast = 256;
    size_t                g_sweepAt   = kSweepLeast; ///< the count at which those of ended widgets are looked for
    constexpr double      kLevelMost  = 10000;       ///< the highest level the client takes

    // ---- what is asked of the client's own script functions -------------------------------------------------------------

    constexpr int kNumber = 3, kTable = 5; // Lua types

    /// The functions themselves are in DrawingSteps.hpp, in this order.
    enum Step { kLocked, kFrameLevel, kStepCount };
    uint64_t g_steps[kStepCount] = {}; ///< the kept functions of the script state in place
    bool     g_game              = false; ///< the interface in place is the game's: the login screens have no combat

    int KeepSteps(void* state, void*)
    {
        if (!lua::CheckStack(state, 2) || lua::GetGlobal(state, "WXL_DrawingSteps") != kTable) return 0;
        for (int i = 0; i < kStepCount; ++i)
        {
            lua::RawGetI(state, 1, i + 1);
            g_steps[i] = lua::Keep(state, -1);
            lua::SetTop(state, 1);
        }
        return 0;
    }

    /// As the client's own code, before the first file of the interface.
    void MakeSteps()
    {
        std::memset(g_steps, 0, sizeof g_steps);
        void* const state = lua::State();
        if (!state) return;
        ui::Execute(wxl::host::kDrawingSteps, "WXL_DrawingSteps");
        const int top = lua::Top(state);
        lua::Protect(state, 0, &KeepSteps, nullptr);
        lua::SetTop(state, top);
        ui::Execute("WXL_DrawingSteps = nil", "WXL_DrawingSteps");
        if (!g_steps[kLocked] || !g_steps[kFrameLevel])
            WLOG_WARN("drawing: the script functions that tell a combat and a level were not made: the clipping and the levels "
                      "of an extension that ends stay until the interface is loaded again");
    }

    struct Asking
    {
        uint64_t              step;
        WXL_Widget            widget; ///< its argument; 0: none
        std::optional<double> answer;
    };
    /// In a protected call: a script error leaves it by a jump, over nothing that has a destructor.
    int AskBody(void* state, void* user)
    {
        auto* const asking = static_cast<Asking*>(user);
        if (!lua::CheckStack(state, 4)) return 0;
        lua::CreateTable(state, 1, 0);
        if (asking->widget && !widgets::Push(state, asking->widget)) return 0;
        const int ran = lua::Forward(asking->step, nullptr, nullptr, state, 1);
        if (!ran || lua::State() != state) return 0;
        lua::SetTop(state, 1);
        lua::RawGetI(state, 1, 1);
        if (lua::Type(state, -1) == kNumber) asking->answer = lua::ToNumber(state, -1);
        return 0;
    }
    /// The answer of a step; none without a script state, for a step of a state that closed, and when it raised.
    std::optional<double> Ask(Step step, WXL_Widget widget = 0)
    {
        void* const state = lua::State();
        if (!state || !g_steps[step]) return std::nullopt;
        Asking    asking{ g_steps[step], widget, std::nullopt };
        const int top = lua::Top(state);
        lua::Protect(state, 0, &AskBody, &asking);
        if (lua::State() == state) lua::SetTop(state, top);
        return asking.answer;
    }

    /// Whether the client lets a script change its protected frames now. Without an answer it does not.
    bool Unlocked()
    {
        if (!g_game) return true;
        const std::optional<double> locked = Ask(kLocked);
        return locked && *locked == 0;
    }

    // ---- what is kept ---------------------------------------------------------------------------------------------------

    /// The things of widgets that ended, dropped at a count that doubles with what is left: a widget costs one look or two.
    void Sweep()
    {
        if (g_held.size() < g_sweepAt) return;
        const size_t before = g_held.size();
        std::erase_if(g_held, [](const auto& one) { return !widgets::Alive(one.first.first); });
        g_sweepAt = std::max(kSweepLeast, g_held.size() * 2);
        WLOG_DEBUG("drawing: %zu thing(s) of widgets that ended are forgotten, %zu kept", before - g_held.size(), g_held.size());
    }

    void Forget()
    {
        g_held.clear();
        g_ended   = false;
        g_sweepAt = kSweepLeast;
    }

    /// Every answer of the client to a request goes through here. One that is not done is told to the extension and leaves no
    /// trace: no list holds it, so nothing can ever make it again. What was there before it, an end that waits included,
    /// is as it was.
    int Settle(int answer, WXL_Widget widget, Kind kind, bool stock, int32_t level = 0)
    {
        if (answer != client::kDrawDone) return answer == client::kDrawBlocked ? WXL_DRAWING_BLOCKED : WXL_DRAWING_REFUSED;
        const owners::Id owner = owners::Current();
        // Whoever set it before no longer holds it. The core's own code has no end to put anything back at.
        if (stock || owner == owners::kCore) g_held.erase(Thing{ widget, kind });
        else
        {
            Sweep();
            g_held[Thing{ widget, kind }] = Held{ owner, level, false };
        }
        return WXL_DRAWING_DONE;
    }

    // ---- the requests ---------------------------------------------------------------------------------------------------

    /// Whether the call may go on: the service there, the main thread, and an extension that still runs.
    bool Allowed(const char* what)
    {
        if (!wxl::runtime::iface::IsMainThread())
        {
            WLOG_WARN("drawing: %s called by '%s' off the main thread: refused", what, owners::Name(owners::Current()));
            return false;
        }
        return g_serving && owners::Running(owners::Current());
    }

    int __cdecl ApiCan(const char* what)
    {
        if (!Allowed("Can") || !what) return 0;
        for (const char* known : { WXL_DRAWING_CLIPPING, WXL_DRAWING_LEVELS, WXL_DRAWING_SUB_LEVELS })
            if (!std::strcmp(what, known)) return cd::HasOrder() ? 1 : 0;
        return 0;
    }

    // A flag the header does not name is refused here: a later client may know it, and the host would not know what to put back.

    int __cdecl ApiClip(WXL_Widget frame, uint32_t flags)
    {
        if (!Allowed("Clip") || flags & ~(WXL_CLIP_CHILDREN | WXL_CLIP_OWN | WXL_CLIP_MOUSE)) return WXL_DRAWING_REFUSED;
        return Settle(cd::SetClip(frame, flags), frame, Kind::Clip, flags == 0);
    }

    int __cdecl ApiLevel(WXL_Widget frame, int32_t level, uint32_t flags)
    {
        if (!Allowed("Level") || flags & ~(WXL_LEVEL_FIXED | WXL_STRATA_FIXED)) return WXL_DRAWING_REFUSED;
        return Settle(cd::SetLevel(frame, level, flags), frame, Kind::Level, flags == 0, level);
    }

    int __cdecl ApiSubLevel(WXL_Widget region, int32_t subLevel)
    {
        if (!Allowed("SubLevel")) return WXL_DRAWING_REFUSED;
        return Settle(cd::SetSubLevel(region, subLevel), region, Kind::SubLevel, subLevel == 0);
    }

    // ---- the end of an extension ----------------------------------------------------------------------------------------

    uint32_t DropOwner(owners::Id owner)
    {
        uint32_t count = 0;
        for (auto& [thing, held] : g_held)
            if (held.owner == owner && !held.ended) held.ended = true, ++count;
        g_ended |= count != 0;
        return count;
    }

    /// The end of `thing`, still there and still to be put back; null when another extension asked for the same since.
    const Held* Ending(const Thing& thing)
    {
        const auto found = g_held.find(thing);
        return found != g_held.end() && found->second.ended ? &found->second : nullptr;
    }

    /// The stock state of what an extension that ended had set: from the frame, and for clipping and levels outside of a
    /// combat alone. The level is read by a script function, which may be an addon's by now and do anything.
    int PutBack(const Thing& thing, const Held& held)
    {
        const auto [widget, kind] = thing;
        if (kind == Kind::Clip) return cd::SetClip(widget, 0);
        if (kind == Kind::SubLevel) return cd::SetSubLevel(widget, 0);
        const std::optional<double> read = Ask(kFrameLevel, widget);
        if (!Ending(thing)) return client::kDrawRefused;
        // None, or no level: the one that was asked for. Above what the client takes: the highest it does.
        const int32_t level = read && *read >= 0 ? static_cast<int32_t>(std::min(*read, kLevelMost)) : held.level;
        return cd::SetLevel(widget, level, 0);
    }

    void PutBackEnded()
    {
        g_ended = false;
        std::vector<Thing> ended;
        for (const auto& [thing, held] : g_held)
            if (held.ended) ended.push_back(thing);
        std::optional<bool> unlocked;
        for (const Thing& thing : ended)
        {
            if (!Ending(thing)) continue;
            // Asked before the end is looked up: a script runs, and another extension may take the thing or give it back in it.
            if (thing.second != Kind::SubLevel && !unlocked) unlocked = Unlocked();
            const Held* const found = Ending(thing);
            if (!found) continue;
            const Held held = *found;
            // Refused: the widget is gone, and all that was set on it.
            if ((thing.second != Kind::SubLevel && !*unlocked) || PutBack(thing, held) == client::kDrawBlocked) g_ended = true;
            else if (Ending(thing)) g_held.erase(thing);
        }
    }

    const WXL_DrawingApi g_api = {
        sizeof(WXL_DrawingApi), WXL_DRAWING_API_VERSION, &ApiCan, &ApiClip, &ApiLevel, &ApiSubLevel,
    };
}

namespace wxl::host
{
    bool PublishDrawing()
    {
        // The widgets are those of wxl.script, and the end of an extension needs the two script functions.
        if (!client::g_drawing || !client::g_widgets || !client::g_interface || !lua::HasGlobals()) return false;
        g_serving = true;
        owners::OnDisable("drawing requests", &DropOwner);
        runtime::extensions::PublishInterface(WXL_DRAWING_API_NAME, WXL_DRAWING_API_VERSION, const_cast<WXL_DrawingApi*>(&g_api));
        return true;
    }

    void DrawingInterfaceBegins(bool game)
    {
        if (!g_serving) return;
        Forget();
        g_game = game;
        MakeSteps();
    }

    void DrawingFrame()
    {
        if (g_serving && g_ended) PutBackEnded();
    }

    void WithdrawDrawing()
    {
        g_serving = false;
        Forget();
    }
}
