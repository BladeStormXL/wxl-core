// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.stages service over a 64-bit client's "stages" table: the client keeps the stages and their models for everybody, and tells
// one function what becomes of them; the host knows whose each one is.
//
// The places. The client counts for all, and the host for each: at most half of them for one, and the last ones for those that hold none,
// so that one or two extensions do not leave the others without a stage. A model that leaves with its particles is still counted by
// the client: it stays noted for its owner until the client tells that it is gone. One of before tells nothing: then for the longest time
// it gives such a model, or until its frame is hidden, where it lets go of it. Counted for less, the places the others are promised
// could be taken.
//
// The ends. A stage ends with its frame, which the host asks of the client when it counts, and with the interface. Those of an extension
// that ended are closed from the frame, since it can end inside a call the client is in.
//
// The screen where a character is made has one stage for all, as any frame: the extension that opened it holds it until it closes it or
// ends, or the screen is left, and another is refused. The client ends that stage by itself when the screen is hidden, while the frame
// lives on: it is over here then too. Its two models are the client's: none of the places counts them, and Remove refuses them.
//
// The blur is the client's to keep: it leaves with its stage, so with the extension that asked for it, and a model that is removed leaves
// the list. The host only looks at whose models they are.

#include "host/Bridges.hpp"

#include "common/Log.hpp"
#include "host/ClientTables.hpp"
#include "host/Listeners.hpp"
#include "host/Outfit.hpp"
#include "runtime/Owners.hpp"
#include "runtime/extensions/Services.hpp"
#include "runtime/script/Interface.hpp"
#include "wxl/abi/Stages.h"

#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <map>
#include <set>
#include <vector>

namespace
{
    namespace client = wxl::host::client;
    namespace ct     = wxl::host::client::stages;
    namespace owners = wxl::runtime::owners;

    static_assert(ct::kReady == WXL_STAGE_READY && ct::kNever == WXL_STAGE_NEVER && ct::kEnded == WXL_STAGE_ENDED &&
                  ct::kLetEnd == WXL_STAGE_LET_END && ct::kHidden == WXL_STAGE_HIDDEN && ct::kBlend == WXL_STAGE_BLEND &&
                  ct::kOnce == WXL_STAGE_ONCE && ct::kBackground == WXL_STAGE_BACKGROUND && ct::kCharacter == WXL_STAGE_CHARACTER);
    static_assert(sizeof(WXL_StageClothes::items) == sizeof(ext_stage_clothes::items) && WXL_STAGE_WEAPONS == 3);
    static_assert(ct::kFarthest == WXL_STAGE_FARTHEST && ct::kSmallest == WXL_STAGE_SMALLEST && ct::kLargest == WXL_STAGE_LARGEST);

    /// The part of the places only one that holds none takes.
    constexpr uint32_t kLastPart = 8;

    using ToldFn = void(__cdecl*)(void* user, WXL_StageModel model, uint32_t what, int32_t keyBone);

    struct Stage
    {
        owners::Id owner;
        uint64_t   frame;
        bool       creation; ///< of the screen where a character is made: over once that is hidden
        bool       ended;    ///< its extension did
    };
    struct Model
    {
        owners::Id owner;
        uint64_t   stage;
        uint64_t   parent;   ///< the model it stands on, 0 for none
        bool       ofClient; ///< one the client has by itself: not counted, not to be removed
    };
    /// One the client may still show, whose number is dead for its extension.
    struct Leaving
    {
        owners::Id owner;
        uint64_t   stage;
        uint64_t   removed; ///< the number given to Remove: its own, or that of the one it stood on
        uint64_t   until;   ///< in ms of GetTickCount64
    };

    bool                         g_serving = false, g_toldSet = false, g_close = false;
    std::map<uint64_t, Stage>    g_stages;
    std::map<uint64_t, Model>    g_models;
    std::vector<Leaving>         g_leaving;
    wxl::host::Listeners<ToldFn> g_listeners;
    std::set<owners::Id>         g_noPlace; ///< those the log has said hold their most
    std::set<owners::Id>         g_taken;   ///< those the log has said asked for the frame of another's stage

    bool May(const char* what)
    {
        const char* const why = wxl::runtime::iface::Refusal();
        if (!why) return g_serving && owners::Running(owners::Current());
        WLOG_WARN("stages: %s called by '%s' %s: refused", what, owners::Name(owners::Current()), why);
        return false;
    }

    /// The caller's; null for one that is gone or another's.
    Stage* OwnStage(uint64_t number)
    {
        const auto found = g_stages.find(number);
        return found == g_stages.end() || found->second.owner != owners::Current() || found->second.ended ? nullptr : &found->second;
    }
    Model* OwnModel(uint64_t number)
    {
        const auto found = g_models.find(number);
        return found == g_models.end() || found->second.owner != owners::Current() ? nullptr : &found->second;
    }

    /// The stage is gone, with all that was on it.
    void Forget(uint64_t stage)
    {
        std::erase_if(g_models, [stage](const auto& one) { return one.second.stage == stage; });
        std::erase_if(g_leaving, [stage](const Leaving& one) { return one.stage == stage; });
        g_stages.erase(stage);
    }

    /// The client ended them.
    template <class Over>
    void ForgetThose(Over&& over)
    {
        std::vector<uint64_t> gone;
        for (const auto& [number, stage] : g_stages)
            if (over(stage)) gone.push_back(number);
        for (const uint64_t number : gone) Forget(number);
    }
    bool IsLeft(const Stage& stage) { return stage.creation && !client::widgets::Visible(stage.frame); }

    /// The client ended those whose frame is gone, and what left long enough ago.
    void Sweep()
    {
        ForgetThose([](const Stage& stage) { return !client::widgets::Alive(stage.frame) || IsLeft(stage); });
        std::erase_if(g_leaving, [now = GetTickCount64()](const Leaving& one) { return one.until <= now; });
    }

    /// Whether the caller, which holds `own` of `all`, may hold one more of `most`. The client refuses past the last one itself.
    bool HasPlace(const char* of, uint32_t own, uint32_t all, uint32_t most)
    {
        if (!own || (own < most / 2 && all < most - most / kLastPart)) return true;
        const owners::Id owner = owners::Current();
        if (g_noPlace.insert(owner).second)
            WLOG_WARN("stages: '%s' holds %u %s of %u held by all: no place for one more", owners::Name(owner), own, of, all);
        return false;
    }
    template <class List, class OwnerOf>
    uint32_t OwnOf(const List& list, OwnerOf&& ownerOf)
    {
        return static_cast<uint32_t>(std::ranges::count_if(list, [&](const auto& one) { return ownerOf(one) == owners::Current(); }));
    }

    /// A value a later client adds is not handed on: an extension would take it for one it knows.
    void OnClientTold(uint64_t model, uint32_t what, int32_t keyBone)
    {
        // Of the number given to Remove alone, for all that stood on it then.
        if (what == ct::kGone) std::erase_if(g_leaving, [model](const Leaving& one) { return one.removed == model; });
        const auto found = g_models.find(model);
        if (!g_serving || found == g_models.end() || (what != ct::kReady && what != ct::kNever && what != ct::kEnded)) return;
        g_listeners.EachOf(found->second.owner, "WXL_StagesApi::OnTold",
                           [=](ToldFn fn, void* user) { fn(user, model, what, keyBone); });
    }

    /// The log says once who has the stage of the frame that the caller asks for.
    void TellTaken(uint64_t frame)
    {
        const auto held = std::ranges::find_if(g_stages, [frame](const auto& one) { return one.second.frame == frame; });
        if (held == g_stages.end() || held->second.owner == owners::Current() || !g_taken.insert(owners::Current()).second) return;
        WLOG_WARN("stages: '%s' asks for a frame that shows a stage of '%s': refused until that one is closed",
                  owners::Name(owners::Current()), owners::Name(held->second.owner));
    }

    // ---- the service -------------------------------------------------------------------------------------------------
    // What the caller points at is read here, before the client is entered: a bad pointer is the extension's own fault.

    int __cdecl Open(WXL_Widget frame, WXL_Stage* stage)
    {
        if (!stage) return WXL_E_INVALID_ARGUMENT;
        *stage = 0;
        if (!May("Open")) return WXL_E_DENIED;
        Sweep();
        const auto ownerOf = [](const auto& one) { return one.second.owner; };
        if (!HasPlace("stages", OwnOf(g_stages, ownerOf), static_cast<uint32_t>(g_stages.size()), ct::kMost)) return WXL_E_DENIED;
        if (!g_toldSet && !(g_toldSet = ct::SetTold(&OnClientTold) != 0)) return WXL_E_DENIED;
        uint64_t number = 0;
        if (!ct::Open(frame, &number)) return TellTaken(frame), WXL_E_DENIED;
        // A screen that was hidden and shown again since the last look: the client ended the one of before.
        ForgetThose([frame](const Stage& stage) { return stage.frame == frame; });
        // Of the kinds of frames the client takes the type Model alone, but for that screen, which has one of its own.
        const char* const type = client::widgets::Type(frame);
        g_stages[number]       = Stage{ owners::Current(), frame, type && std::strcmp(type, "Model") != 0, false };
        *stage           = number;
        return WXL_OK;
    }

    int __cdecl Close(WXL_Stage stage)
    {
        if (!May("Close") || !OwnStage(stage)) return WXL_E_DENIED;
        Forget(stage);
        return ct::Close(stage) ? WXL_OK : WXL_E_DENIED;
    }

    int __cdecl SetCamera(WXL_Stage stage, const WXL_StageCamera* camera)
    {
        if (!camera || camera->structSize < offsetof(WXL_StageCamera, farClip) + sizeof camera->farClip) return WXL_E_INVALID_ARGUMENT;
        const WXL_StageCamera  c = *camera;
        const ext_stage_camera given{ sizeof given, c.x,    c.y,           c.z,        c.targetX, c.targetY,
                                      c.targetZ,    c.roll, c.fieldOfView, c.nearClip, c.farClip };
        return May("SetCamera") && OwnStage(stage) && ct::SetCamera(stage, &given) ? WXL_OK : WXL_E_DENIED;
    }

    int __cdecl Add(WXL_Stage stage, const WXL_StageAdd* what, WXL_StageModel* model)
    {
        if (!what || !model) return WXL_E_INVALID_ARGUMENT;
        *model = 0;
        if (what->structSize < offsetof(WXL_StageAdd, reserved) + sizeof what->reserved) return WXL_E_INVALID_ARGUMENT;
        const WXL_StageAdd asked = *what;
        char               file[ct::kFileSize];
        if (asked.file)
        {
            const size_t length = strnlen(asked.file, sizeof file);
            if (length == sizeof file) return WXL_E_DENIED;
            std::memcpy(file, asked.file, length);
            file[length] = '\0';
        }
        ext_model_outfit outfit{};
        if (asked.outfit && !wxl::host::ReadOutfit(*asked.outfit, outfit)) return WXL_E_INVALID_ARGUMENT;
        if (!May("Add") || !OwnStage(stage)) return WXL_E_DENIED;
        Sweep();
        if (!OwnStage(stage)) return WXL_E_DENIED; // its frame is gone
        uint32_t all = static_cast<uint32_t>(g_leaving.size()), own = OwnOf(g_leaving, [](const Leaving& one) { return one.owner; });
        for (const auto& [number, one] : g_models)
            if (!one.ofClient) ++all, own += one.owner == owners::Current();
        if (!HasPlace("models", own, all, ct::kModelsMost)) return WXL_E_DENIED;
        const ext_stage_model given{ sizeof given,  asked.fileId, asked.file ? file : nullptr, asked.outfit ? &outfit : nullptr,
                                     asked.display, asked.reserved };
        uint64_t              number = 0;
        if (!ct::Add(stage, &given, &number)) return WXL_E_DENIED;
        g_models[number] = Model{ owners::Current(), stage, 0, false };
        *model           = number;
        return WXL_OK;
    }

    int __cdecl Place(WXL_StageModel model, const WXL_StagePlace* place)
    {
        if (!place || place->structSize < offsetof(WXL_StagePlace, reserved) + sizeof place->reserved) return WXL_E_INVALID_ARGUMENT;
        const WXL_StagePlace  p = *place;
        const ext_stage_place given{ sizeof given, p.flags, p.parent, p.point, p.x,     p.y,       p.z,
                                     p.yaw,        p.pitch, p.roll,   p.scale, p.alpha, p.reserved };
        Model* const          own = May("Place") ? OwnModel(model) : nullptr;
        if (!own || !ct::Place(model, &given)) return WXL_E_DENIED;
        own->parent = p.parent;
        return WXL_OK;
    }

    int __cdecl Animate(WXL_StageModel model, const WXL_StageAnimation* what)
    {
        if (!what || what->structSize < offsetof(WXL_StageAnimation, flags) + sizeof what->flags) return WXL_E_INVALID_ARGUMENT;
        const WXL_StageAnimation  a = *what;
        const ext_stage_animation given{ sizeof given, a.animation, a.variation, a.keyBone, a.start, a.speed, a.flags };
        return May("Animate") && OwnModel(model) && ct::Animate(model, &given) ? WXL_OK : WXL_E_DENIED;
    }

    int __cdecl Remove(WXL_StageModel model, uint32_t flags)
    {
        const Model* const own = May("Remove") ? OwnModel(model) : nullptr;
        if (!own || own->ofClient) return WXL_E_DENIED;
        if (!ct::Remove(model, flags)) return WXL_E_DENIED;
        // With what stands on it, one on the other, but for the character of the client: it goes back to its background, with all it
        // holds. The client lets go at once of those it cannot draw yet, but tells which can be drawn later than it knows it: they are
        // noted as the others.
        const uint64_t        until = GetTickCount64() + ct::kLeaveMost;
        std::vector<uint64_t> gone{ model };
        for (size_t i = 0; i < gone.size(); ++i)
        {
            for (auto& [number, other] : g_models)
            {
                if (other.parent != gone[i]) continue;
                if (other.ofClient)
                    other.parent = 0;
                else
                    gone.push_back(number);
            }
            const Model& one = g_models.at(gone[i]);
            if (flags & ct::kLetEnd) g_leaving.push_back(Leaving{ one.owner, one.stage, model, until });
        }
        for (const uint64_t number : gone) g_models.erase(number);
        return WXL_OK;
    }

    int __cdecl ClientModel(WXL_Stage stage, uint32_t which, WXL_StageModel* model)
    {
        if (!model) return WXL_E_INVALID_ARGUMENT;
        *model = 0;
        if (!May("ClientModel") || !OwnStage(stage)) return WXL_E_DENIED;
        if (!ct::HasClientModels()) return WXL_E_UNSUPPORTED;
        uint64_t number = 0;
        if (!ct::ClientModel(stage, which, &number)) return WXL_E_DENIED;
        g_models.try_emplace(number, Model{ owners::Current(), stage, 0, true }); // the same each time: what it stands on is known
        *model = number;
        return WXL_OK;
    }

    int __cdecl Wear(WXL_StageModel model, const WXL_StageClothes* clothes)
    {
        ext_stage_clothes given{ sizeof given, {}, {} };
        if (clothes)
        {
            if (clothes->structSize < offsetof(WXL_StageClothes, weapons) + sizeof clothes->weapons) return WXL_E_INVALID_ARGUMENT;
            std::ranges::copy(clothes->items, given.items);
            for (size_t i = 0; i < WXL_STAGE_WEAPONS; ++i)
                given.weapons[i] = { clothes->weapons[i].display, clothes->weapons[i].inventoryType };
        }
        if (!May("Wear") || !OwnModel(model)) return WXL_E_DENIED;
        if (!ct::HasClientModels()) return WXL_E_UNSUPPORTED;
        return ct::Wear(model, clothes ? &given : nullptr) ? WXL_OK : WXL_E_DENIED;
    }

    int __cdecl SetBlur(WXL_Stage stage, const WXL_StageModel* behind, uint32_t count, float strength)
    {
        if (count && !behind) return WXL_E_INVALID_ARGUMENT;
        if (!May("SetBlur") || !OwnStage(stage)) return WXL_E_DENIED;
        if (!ct::HasBlur()) return WXL_E_UNSUPPORTED;
        const auto isOfStage = [stage](WXL_StageModel number) {
            const Model* const own = OwnModel(number);
            return own && own->stage == stage;
        };
        if (!(strength >= 0) || !std::all_of(behind, behind + count, isOfStage)) return WXL_E_DENIED;
        return ct::SetBlur(stage, behind, count, strength) ? WXL_OK : WXL_E_DENIED;
    }

    int __cdecl OnTold(ToldFn fn, void* user)
    {
        if (!fn) return WXL_E_INVALID_ARGUMENT;
        if (!May("OnTold")) return WXL_E_DENIED;
        g_listeners.Add(owners::Current(), fn, user);
        return WXL_OK;
    }

    // ---- the readers: the answer is written once the client is left -------------------------------------------------------

    bool Reads(uint64_t model)
    {
        return wxl::runtime::iface::IsMainThread() && g_serving && owners::Running(owners::Current()) && OwnModel(model);
    }

    int __cdecl Camera(WXL_StageModel model, uint32_t index, WXL_StageCamera* camera)
    {
        ext_stage_camera c{ sizeof c };
        if (!camera || camera->structSize < offsetof(WXL_StageCamera, farClip) + sizeof camera->farClip || !Reads(model) ||
            !ct::Camera(model, index, &c))
            return 0;
        *camera = WXL_StageCamera{ camera->structSize, c.x,    c.y,             c.z,         c.target_x, c.target_y,
                                   c.target_z,         c.roll, c.field_of_view, c.near_clip, c.far_clip };
        return 1;
    }

    int __cdecl Point(WXL_StageModel model, uint32_t attachment, WXL_StagePoint* point)
    {
        ext_stage_point p{ sizeof p };
        if (!point || point->structSize < offsetof(WXL_StagePoint, upZ) + sizeof point->upZ || !Reads(model) ||
            !ct::Point(model, attachment, &p))
            return 0;
        const WXL_StagePoint full = { point->structSize, p.x,    p.y,    p.z,    p.forward_x, p.forward_y,
                                      p.forward_z,       p.up_x, p.up_y, p.up_z, p.scale };
        // One built before `scale` has no room for it.
        std::memcpy(point, &full, point->structSize < sizeof full ? offsetof(WXL_StagePoint, scale) : sizeof full);
        return 1;
    }

    int __cdecl Sequence(WXL_StageModel model, uint32_t animation, int32_t variation, uint32_t* ms)
    {
        uint32_t length = 0;
        if (!ms || !Reads(model) || !ct::Sequence(model, animation, variation, &length)) return 0;
        *ms = length;
        return 1;
    }

    int __cdecl HasBone(WXL_StageModel model, uint32_t keyBone) { return Reads(model) && ct::HasBone(model, keyBone) ? 1 : 0; }

    // ---- the end of an extension: the note alone, the client is asked from the frame --------------------------------------------------

    uint32_t DropStages(owners::Id owner)
    {
        uint32_t count = 0;
        for (auto& [number, stage] : g_stages)
            if (stage.owner == owner && !stage.ended) stage.ended = true, ++count;
        g_close |= count != 0;
        return count;
    }

    const WXL_StagesApi g_api = {
        sizeof(WXL_StagesApi), WXL_STAGES_API_VERSION, &Open, &Close, &SetCamera, &Add, &Place, &Animate, &Remove, &OnTold, &Camera, &Point,
        &Sequence, &HasBone, &ClientModel, &Wear, &SetBlur,
    };
}

namespace wxl::host
{
    bool PublishStages()
    {
        if (!client::g_stages || !client::g_widgets) return false;
        g_serving = true;
        owners::OnDisable("stages", &DropStages);
        owners::OnDisable("stage listeners", [](owners::Id owner) { return g_listeners.Drop(owner); });
        // It ends before SetBlur for a client that has it not: what an extension asks at its start.
        static WXL_StagesApi table = g_api;
        if (!ct::HasBlur()) table.structSize = offsetof(WXL_StagesApi, SetBlur);
        runtime::extensions::PublishInterface(WXL_STAGES_API_NAME, WXL_STAGES_API_VERSION, &table);
        return true;
    }

    void StagesInterfaceBegins()
    {
        g_stages.clear();
        g_models.clear();
        g_leaving.clear();
        g_close = false;
    }

    void StagesFrame()
    {
        ForgetThose(IsLeft);
        std::erase_if(g_leaving, [](const Leaving& one) { return !client::widgets::Visible(g_stages.at(one.stage).frame); });
        if (!g_close) return;
        g_close = false;
        std::vector<uint64_t> ended;
        for (const auto& [number, stage] : g_stages)
            if (stage.ended) ended.push_back(number);
        for (const uint64_t number : ended) ct::Close(number), Forget(number);
    }

    void WithdrawStages()
    {
        if (!g_serving) return;
        g_serving = false;
        StagesFrame(); // the others end with this DLL
        if (g_toldSet) ct::SetTold(nullptr);
        g_toldSet = false;
        g_listeners.Clear();
        StagesInterfaceBegins();
        g_noPlace.clear();
        g_taken.clear();
    }
}
