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
// a script in combat, clipping, levels, the scale of a region and a flat frame, waits there for the end of the combat, on
// every frame, protected or not: without a taint the client would do it, and that is no reason to. Of the looks of a frame the
// flat one alone waits: the rest is put back in the combat, with the flat one told again as it is, and so unchanged. An
// extension that asks for the same thing on the same widget meanwhile takes the place of the mark: the last one holds.
//
// The end of a level. The ties to the parent come back alone, and the level stays the one the frame has at that moment.
//
// The end in the middle of a play. The client gives an animation its class back where it stands, and its target is as before; the
// group plays on. The target of an animation is not kept here: when it ends the client keeps the animation, which changes nothing
// then, and its class still comes back with the end of the extension.
//
// What is kept is a few words for each widget something was done to. All of it goes with the interface, and that of widgets
// that ended is dropped each time the count has doubled.

#include "host/Bridges.hpp"

#include "common/Log.hpp"
#include "host/ClientTables.hpp"
#include "runtime/Owners.hpp"
#include "runtime/extensions/Services.hpp"
#include "runtime/script/Interface.hpp"
#include "wxl/abi/Drawing.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <iterator>
#include <map>
#include <utility>
#include <vector>

namespace
{
    namespace client  = wxl::host::client;
    namespace cd      = wxl::host::client::drawing;
    namespace widgets = wxl::host::client::widgets;
    namespace owners  = wxl::runtime::owners;

    // The numbers of the two are the same: they pass through as they are.
    static_assert(client::kDrawDone == WXL_DRAWING_DONE && client::kDrawRefused == WXL_DRAWING_REFUSED &&
                  client::kDrawBlocked == WXL_DRAWING_BLOCKED);
    static_assert(client::kClipChildren == WXL_CLIP_CHILDREN && client::kClipOwn == WXL_CLIP_OWN && client::kClipMouse == WXL_CLIP_MOUSE);
    static_assert(client::kLevelFixed == WXL_LEVEL_FIXED && client::kStrataFixed == WXL_STRATA_FIXED);
    static_assert(client::kPictureRepeatX == WXL_PICTURE_REPEAT_X && client::kPictureRepeatY == WXL_PICTURE_REPEAT_Y);
    static_assert(client::kMasksMost == WXL_MASKS_MAX && client::kMaskOutsideLast == WXL_MASK_NOTHING_SHOWS);
    static_assert(client::kAnimateAlpha == WXL_ANIMATE_ALPHA && client::kAnimateScale == WXL_ANIMATE_SCALE &&
                  client::kAnimateMove == WXL_ANIMATE_MOVE && client::kAnimateTurn == WXL_ANIMATE_TURN &&
                  client::kAnimateCoordinates == WXL_ANIMATE_COORDINATES && client::kAnimateFrames == WXL_ANIMATE_FRAMES &&
                  client::kAnimateAngles == WXL_ANIMATE_ANGLES && client::kAnimateColour == WXL_ANIMATE_COLOUR);
    static_assert(client::kAnimationAdd == WXL_ANIMATION_ADD && client::kAnimationHoldStart == WXL_ANIMATION_HOLD_START &&
                  client::kGroupKeepAlpha == WXL_GROUP_KEEP_ALPHA && client::kGroupKeepFrames == WXL_GROUP_KEEP_FRAMES);
    static_assert(client::kLookOwnAlpha == WXL_LOOK_OWN_ALPHA && client::kLookFlat == WXL_LOOK_FLAT &&
                  client::kLookWholePixels == WXL_LOOK_WHOLE_PIXELS);

    enum class Kind : uint32_t
    {
        Clip, Level, SubLevel, Picture, Turn, Masks, Effect, OwnDrawing, Animation, GroupEnd, Text, Look, Scale, Corners
    };
    using Thing = std::pair<WXL_Widget, Kind>;

    /// Something the client did for an extension that is not the stock state.
    struct Held
    {
        owners::Id owner;
        bool       ended; ///< its extension is gone: to put back
        uint32_t   look;  ///< of Kind::Look, the flags the client has; 0 for the others
    };

    /// What the client refuses a script in combat, on a protected frame. The rest is a look, set and put back at any time.
    bool Waits(Kind kind, const Held& held)
    {
        return kind == Kind::Clip || kind == Kind::Level || kind == Kind::Scale || (kind == Kind::Look && held.look & WXL_LOOK_FLAT);
    }

    // Main thread only, all of it.
    bool                  g_serving = false;
    std::map<Thing, Held> g_held;
    bool                  g_ended   = false; ///< one of them is to be put back
    constexpr size_t      kSweepLeast = 256;
    size_t                g_sweepAt   = kSweepLeast; ///< the count at which those of ended widgets are looked for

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
    int Settle(int answer, WXL_Widget widget, Kind kind, bool stock, uint32_t look = 0)
    {
        if (answer != client::kDrawDone) return answer == client::kDrawBlocked ? WXL_DRAWING_BLOCKED : WXL_DRAWING_REFUSED;
        const owners::Id owner = owners::Current();
        // Whoever set it before no longer holds it. The core's own code has no end to put anything back at.
        if (stock || owner == owners::kCore) g_held.erase(Thing{ widget, kind });
        else
        {
            Sweep();
            g_held[Thing{ widget, kind }] = Held{ owner, false, look };
        }
        return WXL_DRAWING_DONE;
    }

    // ---- the requests ---------------------------------------------------------------------------------------------------

    /// Whether the call may go on: the service there, the main thread, and an extension that still runs.
    bool Allowed(const char* what)
    {
        if (const char* const why = wxl::runtime::iface::Refusal())
        {
            WLOG_WARN("drawing: %s called by '%s' %s: refused", what, owners::Name(owners::Current()), why);
            return false;
        }
        return g_serving && owners::Running(owners::Current());
    }

    int __cdecl ApiCan(const char* what)
    {
        if (!Allowed("Can") || !what) return 0;
        for (const char* known : { WXL_DRAWING_CLIPPING, WXL_DRAWING_LEVELS, WXL_DRAWING_SUB_LEVELS })
            if (!std::strcmp(what, known)) return cd::HasOrder() ? 1 : 0;
        if (!std::strcmp(what, WXL_DRAWING_PICTURES)) return cd::HasPictures() ? 1 : 0;
        if (!std::strcmp(what, WXL_DRAWING_TURNS)) return cd::HasTurns() ? 1 : 0;
        // Asked of the client each time: its programs come after the start, or never. The calls are served without them too, since
        // the client keeps what it is told and draws it once they are there.
        if (!std::strcmp(what, WXL_DRAWING_MASKS)) return cd::HasMasks() && cd::ProgramReady() ? 1 : 0;
        if (!std::strcmp(what, WXL_DRAWING_EFFECTS)) return cd::HasEffects() && cd::ProgramReady() ? 1 : 0;
        if (!std::strcmp(what, WXL_DRAWING_OWN_DRAWING)) return cd::HasOwnDrawing() ? 1 : 0;
        if (!std::strcmp(what, WXL_DRAWING_ANIMATIONS)) return cd::HasAnimations() ? 1 : 0;
        if (!std::strcmp(what, WXL_DRAWING_ANIMATION_STARTS)) return cd::HasStarts() ? 1 : 0;
        if (!std::strcmp(what, WXL_DRAWING_TEXT)) return cd::HasText() ? 1 : 0;
        if (!std::strcmp(what, WXL_DRAWING_LOOKS)) return cd::HasLooks() ? 1 : 0;
        if (!std::strcmp(what, WXL_DRAWING_SCALE)) return cd::HasScale() ? 1 : 0;
        if (!std::strcmp(what, WXL_DRAWING_CORNERS)) return cd::HasCorners() ? 1 : 0;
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
        return Settle(cd::SetLevel(frame, level, flags), frame, Kind::Level, flags == 0);
    }

    int __cdecl ApiSubLevel(WXL_Widget region, int32_t subLevel)
    {
        if (!Allowed("SubLevel")) return WXL_DRAWING_REFUSED;
        return Settle(cd::SetSubLevel(region, subLevel), region, Kind::SubLevel, subLevel == 0);
    }

    /// The sizes of the structs in the first version: what a caller left out of them since would be stock.
    constexpr uint32_t kPictureFirst   = offsetof(WXL_DrawingPicture, reserved) + sizeof(uint32_t);
    constexpr uint32_t kMaskFirst      = offsetof(WXL_DrawingMask, texture) + sizeof(WXL_Widget);
    constexpr uint32_t kEffectFirst    = offsetof(WXL_DrawingEffect, softBottom) + sizeof(float);
    constexpr uint32_t kAnimationFirst = offsetof(WXL_DrawingAnimation, frames) + sizeof(uint32_t);
    constexpr uint32_t kTextFirst      = offsetof(WXL_DrawingText, flags) + sizeof(uint32_t);

    int __cdecl ApiPicture(WXL_Widget texture, const WXL_DrawingPicture* picture)
    {
        if (!Allowed("Picture")) return WXL_DRAWING_REFUSED;
        if (!picture) return Settle(cd::SetPicture(texture, nullptr), texture, Kind::Picture, true);
        if (picture->structSize < kPictureFirst || picture->flags & ~(WXL_PICTURE_REPEAT_X | WXL_PICTURE_REPEAT_Y)) return WXL_DRAWING_REFUSED;
        const ext_drawing_picture asked = {
            sizeof(ext_drawing_picture), picture->flags, picture->left, picture->top, picture->right, picture->bottom,
            picture->marginLeft, picture->marginTop, picture->marginRight, picture->marginBottom, picture->scale, picture->reserved,
        };
        return Settle(cd::SetPicture(texture, &asked), texture, Kind::Picture, false);
    }

    int __cdecl ApiTurn(WXL_Widget texture, float turns, float originX, float originY)
    {
        if (!Allowed("Turn")) return WXL_DRAWING_REFUSED;
        return Settle(cd::SetTurn(texture, turns, originX, originY), texture, Kind::Turn, turns == std::floor(turns));
    }

    int __cdecl ApiMasks(WXL_Widget texture, const WXL_DrawingMask* masks, uint32_t count)
    {
        if (!Allowed("Masks") || count > WXL_MASKS_MAX || (count && !masks)) return WXL_DRAWING_REFUSED;
        ext_drawing_mask asked[WXL_MASKS_MAX] = {};
        for (uint32_t i = 0; i < count; ++i)
        {
            // The caller's own size is the step from one to the next.
            const uint32_t  step = masks->structSize;
            WXL_DrawingMask mask;
            if (step < kMaskFirst) return WXL_DRAWING_REFUSED;
            std::memcpy(&mask, reinterpret_cast<const char*>(masks) + size_t(i) * step, kMaskFirst);
            if (mask.structSize != step || mask.reserved || mask.outsideX > WXL_MASK_NOTHING_SHOWS || mask.outsideY > WXL_MASK_NOTHING_SHOWS)
                return WXL_DRAWING_REFUSED;
            asked[i] = ext_drawing_mask{ mask.texture, mask.outsideX, mask.outsideY };
        }
        return Settle(cd::SetMasks(texture, count ? asked : nullptr, count), texture, Kind::Masks, count == 0);
    }

    int __cdecl ApiEffect(WXL_Widget texture, const WXL_DrawingEffect* effect)
    {
        if (!Allowed("Effect")) return WXL_DRAWING_REFUSED;
        if (!effect) return Settle(cd::SetEffect(texture, nullptr), texture, Kind::Effect, true);
        if (effect->structSize < kEffectFirst || effect->flags) return WXL_DRAWING_REFUSED;
        const ext_drawing_effect asked = {
            sizeof(ext_drawing_effect), effect->flags, effect->grey, effect->sharp, effect->angleFrom, effect->angleTo,
            effect->angleSoft, effect->reserved, effect->softLeft, effect->softTop, effect->softRight, effect->softBottom,
        };
        return Settle(cd::SetEffect(texture, &asked), texture, Kind::Effect, false);
    }

    int __cdecl ApiOwnDrawing(WXL_Widget frame, int on)
    {
        if (!Allowed("OwnDrawing")) return WXL_DRAWING_REFUSED;
        return Settle(cd::SetOwnDrawing(frame, on != 0), frame, Kind::OwnDrawing, on != 0);
    }

    int __cdecl ApiAnimation(WXL_Widget animation, const WXL_DrawingAnimation* change)
    {
        if (!Allowed("Animation")) return WXL_DRAWING_REFUSED;
        if (!change) return Settle(cd::SetAnimation(animation, nullptr), animation, Kind::Animation, true);
        // A property of a later client is refused as a flag of one.
        if (change->structSize < kAnimationFirst || change->property < WXL_ANIMATE_ALPHA || change->property > WXL_ANIMATE_COLOUR ||
            change->flags & ~(WXL_ANIMATION_ADD | WXL_ANIMATION_HOLD_START))
            return WXL_DRAWING_REFUSED;
        const float (&from)[4] = change->from, (&to)[4] = change->to;
        const ext_drawing_animation asked = {
            sizeof(ext_drawing_animation), change->property, change->target, { from[0], from[1], from[2], from[3] },
            { to[0], to[1], to[2], to[3] }, change->originX, change->originY, change->flags, change->columns, change->rows, change->frames,
        };
        return Settle(cd::SetAnimation(animation, &asked), animation, Kind::Animation, false);
    }

    int __cdecl ApiGroupEnd(WXL_Widget group, uint32_t flags)
    {
        if (!Allowed("GroupEnd") || flags & ~(WXL_GROUP_KEEP_ALPHA | WXL_GROUP_KEEP_FRAMES)) return WXL_DRAWING_REFUSED;
        return Settle(cd::SetGroupEnd(group, flags), group, Kind::GroupEnd, flags == 0);
    }

    int __cdecl ApiText(WXL_Widget string, const WXL_DrawingText* text)
    {
        if (!Allowed("Text")) return WXL_DRAWING_REFUSED;
        if (!text) return Settle(cd::SetText(string, nullptr), string, Kind::Text, true);
        if (text->structSize < kTextFirst || text->flags) return WXL_DRAWING_REFUSED;
        const ext_drawing_text asked = {
            sizeof(ext_drawing_text), text->maxLines, text->scale, text->fadeStart, text->fadeLength, text->flags,
        };
        return Settle(cd::SetText(string, &asked), string, Kind::Text, false);
    }

    int __cdecl ApiLook(WXL_Widget widget, uint32_t flags)
    {
        if (!Allowed("Look") || flags & ~(WXL_LOOK_OWN_ALPHA | WXL_LOOK_FLAT | WXL_LOOK_WHOLE_PIXELS)) return WXL_DRAWING_REFUSED;
        return Settle(cd::SetLook(widget, flags), widget, Kind::Look, flags == 0, flags);
    }

    int __cdecl ApiScale(WXL_Widget region, float scale)
    {
        if (!Allowed("Scale")) return WXL_DRAWING_REFUSED;
        return Settle(cd::SetScale(region, scale), region, Kind::Scale, scale == 1.0f);
    }

    /// Scripts run inside: this extension may have ended when it returns. A group that plays is nothing to put back.
    int __cdecl ApiPlayFrom(WXL_Widget group, float seconds)
    {
        if (!Allowed("PlayFrom")) return WXL_DRAWING_REFUSED;
        return cd::PlayFrom(group, seconds) == client::kDrawDone ? WXL_DRAWING_DONE : WXL_DRAWING_REFUSED;
    }

    int __cdecl ApiCorners(WXL_Widget texture, const float* offsets)
    {
        if (!Allowed("Corners")) return WXL_DRAWING_REFUSED;
        if (!offsets) return Settle(cd::SetCorners(texture, nullptr), texture, Kind::Corners, true);
        // Read here: what cannot be read is the fault of the caller, and the client is not asked.
        float asked[WXL_CORNER_LOWER_RIGHT * 2 + 2];
        std::memcpy(asked, offsets, sizeof asked);
        const bool stock = std::all_of(std::begin(asked), std::end(asked), [](float one) { return one == 0; });
        return Settle(cd::SetCorners(texture, asked), texture, Kind::Corners, stock);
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

    /// Whether the end of `thing` is still to be put back: another extension may have asked for the same since.
    bool Ending(const Thing& thing)
    {
        const auto found = g_held.find(thing);
        return found != g_held.end() && found->second.ended;
    }

    /// The stock state of what an extension that ended had set: from the frame, and for what waits outside of a combat alone.
    int PutBack(const Thing& thing)
    {
        const auto [widget, kind] = thing;
        switch (kind)
        {
            case Kind::Clip: return cd::SetClip(widget, 0);
            case Kind::Level: return cd::KeepLevel(widget, 0);
            case Kind::SubLevel: return cd::SetSubLevel(widget, 0);
            case Kind::Picture: return cd::SetPicture(widget, nullptr);
            case Kind::Turn: return cd::SetTurn(widget, 0, 0, 0);
            case Kind::Masks: return cd::SetMasks(widget, nullptr, 0);
            case Kind::Effect: return cd::SetEffect(widget, nullptr);
            case Kind::OwnDrawing: return cd::SetOwnDrawing(widget, true);
            case Kind::Animation: return cd::SetAnimation(widget, nullptr);
            case Kind::GroupEnd: return cd::SetGroupEnd(widget, 0);
            case Kind::Text: return cd::SetText(widget, nullptr);
            case Kind::Look: return cd::SetLook(widget, 0);
            case Kind::Scale: return cd::SetScale(widget, 1);
            case Kind::Corners: return cd::SetCorners(widget, nullptr);
        }
        return client::kDrawRefused;
    }

    /// What of `thing` need not wait for the end of the combat: the look of a flat frame, but for that. False: its widget is gone.
    bool PutBackLook(const Thing& thing)
    {
        const auto found = g_held.find(thing);
        if (thing.second != Kind::Look || found->second.look == WXL_LOOK_FLAT) return true;
        if (cd::SetLook(thing.first, WXL_LOOK_FLAT) != client::kDrawDone) return false;
        found->second.look = WXL_LOOK_FLAT;
        return true;
    }

    void PutBackEnded()
    {
        g_ended         = false;
        const bool held = cd::ProtectedHeld();
        std::vector<Thing> ended;
        for (const auto& [thing, one] : g_held)
            if (one.ended) ended.push_back(thing);
        for (const Thing& thing : ended)
        {
            if (!Ending(thing)) continue;
            // Refused: the widget is gone, and all that was set on it.
            const bool waits = held && Waits(thing.second, g_held.at(thing));
            if (waits ? PutBackLook(thing) : PutBack(thing) == client::kDrawBlocked) g_ended = true;
            else if (Ending(thing)) g_held.erase(thing);
        }
    }

    const WXL_DrawingApi g_api = {
        sizeof(WXL_DrawingApi), WXL_DRAWING_API_VERSION, &ApiCan, &ApiClip, &ApiLevel, &ApiSubLevel, &ApiPicture, &ApiTurn,
        &ApiMasks, &ApiEffect, &ApiOwnDrawing, &ApiAnimation, &ApiGroupEnd,
        &ApiText, &ApiLook, &ApiScale, &ApiPlayFrom, &ApiCorners,
    };
}

namespace wxl::host
{
    bool PublishDrawing()
    {
        // The widgets are those of wxl.script; an interface that is loaded tells that those of the one before are gone.
        if (!client::g_drawing || !client::g_widgets || !client::g_interface) return false;
        g_serving = true;
        owners::OnDisable("drawing requests", &DropOwner);
        runtime::extensions::PublishInterface(WXL_DRAWING_API_NAME, WXL_DRAWING_API_VERSION, const_cast<WXL_DrawingApi*>(&g_api));
        return true;
    }

    void DrawingInterfaceBegins()
    {
        if (g_serving) Forget();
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
