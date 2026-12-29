// SPDX-License-Identifier: GPL-3.0-or-later
// Modes of the stand-in for a 64-bit client (ClientStandIn.cpp, which includes this file once, after ClientAddons.hpp): the stages an
// extension opens in the frames of the interface, and their models.

#pragma once

#include "wxl/abi/Stages.h"

#include <limits>

namespace
{
    // ---- the client's side: 256 stages, 64 models of all of them, the notices told at the next frame ----

    struct ShownStage
    {
        uint64_t         frame;
        ext_stage_camera camera{};
        float            blur = 0;
    };
    struct ShownModel
    {
        uint64_t                        stage;
        std::string                     what; ///< the display, the file or its number
        std::optional<ext_model_outfit> worn;
        ext_stage_place                 place{};
        ext_stage_animation             plays{};
        bool                            ready    = false;
        uint32_t                        ofClient = 0; ///< 1: the background, 2: the character of the creation screen
        bool                            asked    = false;
        std::optional<ext_stage_clothes> clothes{};
        bool                            behind   = false; ///< blurred, with the strength of the stage
    };
    std::map<uint64_t, ShownStage>                        g_shownStages;
    std::map<uint64_t, ShownModel>                        g_shownModels;
    std::vector<uint64_t>                                 g_shownLeaving; ///< the stages of those that leave with their particles
    std::vector<std::tuple<uint64_t, uint32_t, int32_t>>  g_stageNotices;
    uint64_t                                              g_lastStage = 1000;
    int                                                   g_stageCalls = 0, g_stageToldSets = 0;
    bool                                                  g_noStageTold = false;
    bool                                                  g_noPointScale = false; ///< a client that does not tell the scale of a point
    uint64_t                                              g_creation = 0; ///< the frame of the screen where a character is made
    void (*g_stageTold)(uint64_t, uint32_t, int32_t)      = nullptr;

    /// The client drops a stage whose frame is gone before it does anything else, and that of the creation screen once it is hidden.
    void SweepShown()
    {
        ++g_stageCalls;
        std::erase_if(g_shownStages, [](const auto& one) {
            return !WidgetOf(one.second.frame) || (one.second.frame == g_creation && !WidgetVisible(g_creation));
        });
        std::erase_if(g_shownModels, [](const auto& one) { return !g_shownStages.contains(one.second.stage); });
        std::erase_if(g_shownLeaving, [](uint64_t stage) { return !g_shownStages.contains(stage); });
    }
    ShownModel* ShownAt(uint64_t model)
    {
        SweepShown();
        const auto found = g_shownModels.find(model);
        return found == g_shownModels.end() ? nullptr : &found->second;
    }
    bool StandsOn(uint64_t model, uint64_t on)
    {
        for (; model; model = g_shownModels.at(model).place.parent)
            if (model == on) return true;
        return false;
    }

    /// The models that are drawn blurred now, in their order.
    std::vector<uint64_t> Blurred(uint64_t stage)
    {
        std::vector<uint64_t> numbers;
        if (g_shownStages.contains(stage) && g_shownStages[stage].blur > 0)
            for (const auto& [number, shown] : g_shownModels)
                if (shown.stage == stage && shown.behind) numbers.push_back(number);
        return numbers;
    }

    ext_stages_api g_stagesApi = {
        sizeof(ext_stages_api), 1,
        [](uint64_t frame, uint64_t* stage) {
            SweepShown();
            const WidgetObject* const widget = WidgetOf(frame);
            const bool creation = frame && frame == g_creation && WidgetVisible(frame);
            if (!widget || (widget->type != "Model" && !creation) || g_shownStages.size() == 256) return 0;
            for (const auto& [number, shown] : g_shownStages)
                if (shown.frame == frame) return 0;
            g_shownStages[*stage = ++g_lastStage] = { frame };
            if (!creation) return 1;
            g_shownModels[++g_lastStage] = { *stage, "background" }, g_shownModels[g_lastStage].ofClient = 1;
            g_shownModels[++g_lastStage] = { *stage, "character" }, g_shownModels[g_lastStage].ofClient = 2;
            g_shownModels[g_lastStage].place.parent = g_lastStage - 1;
            return 1;
        },
        [](uint64_t stage) { return SweepShown(), g_shownStages.erase(stage) ? (SweepShown(), 1) : 0; },
        [](uint64_t stage, const ext_stage_camera* camera) {
            SweepShown();
            if (!g_shownStages.contains(stage) || camera->struct_size != sizeof *camera || !(camera->field_of_view <= 3)) return 0;
            return g_shownStages[stage].camera = *camera, 1;
        },
        [](uint64_t stage, const ext_stage_model* what, uint64_t* model) {
            SweepShown();
            const std::string text = what->display   ? "display " + std::to_string(what->display)
                                     : what->file    ? what->file
                                     : what->file_id ? "#" + std::to_string(what->file_id)
                                                     : "";
            if (!g_shownStages.contains(stage) || what->struct_size != sizeof *what || what->reserved || text.empty() ||
                std::ranges::count_if(g_shownModels, [](const auto& one) { return !one.second.ofClient; }) + g_shownLeaving.size() >= 64 ||
                (what->outfit && what->outfit->display != what->display) || text == "#404") // a number no file has
                return 0;
            ShownModel& shown = g_shownModels[*model = ++g_lastStage] = { stage, text };
            if (what->outfit) shown.worn = *what->outfit;
            return 1;
        },
        [](uint64_t model, const ext_stage_place* place) {
            ShownModel* const shown = ShownAt(model);
            if (!shown || place->struct_size != sizeof *place || !(place->scale > 0)) return 0;
            if (place->parent && (!g_shownModels.contains(place->parent) || g_shownModels[place->parent].stage != shown->stage ||
                                  StandsOn(place->parent, model)))
                return 0;
            return shown->place = *place, 1;
        },
        [](uint64_t model, const ext_stage_animation* what) {
            ShownModel* const shown = ShownAt(model);
            if (!shown || what->struct_size != sizeof *what || (what->animation == -1 && what->key_bone == -1)) return 0;
            return shown->plays = *what, 1;
        },
        [](uint64_t model, uint32_t flags) {
            const ShownModel* const shown = ShownAt(model);
            if (!shown || flags > 1 || shown->ofClient) return 0;
            for (auto& [number, other] : g_shownModels)
                if (other.ofClient == 2 && StandsOn(number, model)) other.place.parent = number - 1;
            const bool            stays = flags && shown->ready;
            std::vector<uint64_t> gone;
            for (const auto& [number, other] : g_shownModels)
                if (StandsOn(number, model)) gone.push_back(number);
            for (const uint64_t number : gone)
            {
                if (stays && g_shownModels[number].ready) g_shownLeaving.push_back(g_shownModels[number].stage);
                g_shownModels.erase(number);
            }
            return 1;
        },
        [](void (*fn)(uint64_t, uint32_t, int32_t)) { return ++g_stageToldSets, g_noStageTold ? 0 : (g_stageTold = fn, 1); },
        [](uint64_t model, uint32_t index, ext_stage_camera* out) {
            const ShownModel* const shown = ShownAt(model);
            if (!shown || !shown->ready || index || out->struct_size != sizeof *out) return 0;
            return *out = { sizeof *out, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 }, 1;
        },
        [](uint64_t model, uint32_t attachment, ext_stage_point* out) {
            const ShownModel* const shown = ShownAt(model);
            if (!shown || !shown->ready || attachment != 1 || out->struct_size < offsetof(ext_stage_point, scale)) return 0;
            const ext_stage_point full{ out->struct_size, 1, 2, 3, 4, 5, 6, 7, 8, 9, 2.5f };
            std::memcpy(out, &full, g_noPointScale ? offsetof(ext_stage_point, scale) : sizeof full);
            return 1;
        },
        [](uint64_t model, uint32_t animation, int32_t variation, uint32_t* ms) {
            const ShownModel* const shown = ShownAt(model);
            return shown && shown->ready && animation == 4 ? (*ms = 1000 + uint32_t(variation), 1) : 0;
        },
        [](uint64_t model, uint32_t keyBone) {
            const ShownModel* const shown = ShownAt(model);
            return shown && shown->ready && keyBone == 26 ? 1 : 0;
        },
        [](uint64_t stage, uint32_t which, uint64_t* model) {
            SweepShown();
            for (auto& [number, shown] : g_shownModels)
                if (shown.stage == stage && shown.ofClient && shown.ofClient == which) return shown.asked = true, *model = number, 1;
            return 0;
        },
        [](uint64_t model, const ext_stage_clothes* clothes) {
            ShownModel* const shown = ShownAt(model);
            if (!shown || (shown->ofClient != 2 && !shown->what.starts_with("display"))) return 0;
            if (clothes && (clothes->struct_size != sizeof *clothes || clothes->weapons[0].inventory_type == 14)) return 0;
            return shown->clothes = clothes ? std::optional(*clothes) : std::nullopt, 1;
        },
        [](uint64_t stage, const uint64_t* behind, uint32_t count, float strength) {
            SweepShown();
            const auto isOfStage = [stage](uint64_t model) { return g_shownModels.contains(model) && g_shownModels[model].stage == stage; };
            if (!g_shownStages.contains(stage) || !(strength >= 0) || !std::all_of(behind, behind + count, isOfStage)) return 0;
            for (auto& [number, shown] : g_shownModels)
                if (shown.stage == stage) shown.behind = std::find(behind, behind + count, number) != behind + count;
            return g_shownStages[stage].blur = std::min(strength, 1.0f), 1;
        },
    };

    /// The files of all that wait are read.
    void ReadShown()
    {
        for (auto& [number, shown] : g_shownModels)
            if (!shown.ready && shown.what != "absent.m2" && shown.what != "404" && (!shown.ofClient || shown.asked))
                shown.ready = true, g_stageNotices.push_back({ number, 1, -1 });
    }
    /// The start of a frame, then the DLL's own work.
    void StageFrame()
    {
        SweepShown();
        for (const auto& [model, what, keyBone] : std::exchange(g_stageNotices, {}))
            if (g_stageTold && (what == 4 || g_shownModels.contains(model))) ByClient([&] { g_stageTold(model, what, keyBone); });
        g_frame();
    }

    /// The clock of the DLL, in its table of imports: `ms` later than it is.
    uint64_t g_later = 0;
    ULONGLONG WINAPI LaterTicks() { return GetTickCount64() + g_later; }
    bool MoveClock()
    {
        auto* const       base    = reinterpret_cast<uint8_t*>(g_dll);
        const auto* const headers =
            reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
        const auto&       table   = headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        for (auto* from = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + table.VirtualAddress); from->Name; ++from)
        {
            const auto* name = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + from->OriginalFirstThunk);
            for (auto* slot = reinterpret_cast<IMAGE_THUNK_DATA*>(base + from->FirstThunk); slot->u1.Function; ++slot, ++name)
            {
                if (IMAGE_SNAP_BY_ORDINAL(name->u1.Ordinal)) continue;
                if (std::strcmp(reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + name->u1.AddressOfData)->Name, "GetTickCount64"))
                    continue;
                DWORD before = 0;
                if (!VirtualProtect(&slot->u1.Function, sizeof slot->u1.Function, PAGE_READWRITE, &before)) return false;
                slot->u1.Function = reinterpret_cast<ULONGLONG>(&LaterTicks);
                return VirtualProtect(&slot->u1.Function, sizeof slot->u1.Function, before, &before) != 0;
            }
        }
        return false;
    }

    // ---- an extension's side ----

    struct StageHeard
    {
        std::string                                  who;
        std::function<void(uint64_t, uint32_t, int)> with;
    };
    void __cdecl OnStageTold(void* user, WXL_StageModel model, uint32_t what, int32_t keyBone)
    {
        auto& heard = *static_cast<StageHeard*>(user);
        g_told.push_back(heard.who + std::to_string(model) + "/" + std::to_string(what) + "/" + std::to_string(keyBone) +
                         (g_taint ? g_taint : ""));
        if (heard.with) heard.with(model, what, keyBone);
    }

    void StagesServed()
    {
        Serve("stages", g_stagesApi);
        for (const char* name : { "served-a", "served-b", "served-c", "served-d", "served-e", "served-f" }) StageServed(name);
        CHECK(g_start(&g_api) == 1 && !Logged("host: no wxl.stages") && MoveClock());
        const auto* const found = Found<WXL_StagesApi>(WXL_STAGES_API_NAME);
        CHECK(found && found->structSize == sizeof *found && found->apiVersion == 1);
        if (!found) return;
        const WXL_StagesApi& api = *found;
        g_stage(1);
        g_stage(2);
        BuildInterface(1, { "SHOW" }, kGlueToc);
        Frames(2);
        CHECK(g_stageCalls + g_stageToldSets == 0); // nothing is asked of a client whose extensions have no stage

        const auto ask = [&](const char* who, auto&& call) {
            int said = -1;
            CHECK(As(who, [&] { said = call(); }));
            return said;
        };
        // The numbers, or 0 when it was refused as it should be.
        const auto open = [&](const char* who, uint64_t frame) {
            WXL_Stage stage = 77;
            const int said  = ask(who, [&] { return api.Open(frame, &stage); });
            CHECK(said == (stage ? WXL_OK : WXL_E_DENIED) && stage != 77);
            return stage;
        };
        const auto window = [&] { return MakeWidget("", "Model"); };
        const auto put    = [&](const char* who, uint64_t stage, const char* file = "a.m2") {
            const WXL_StageAdd what  = { sizeof what, 0, file, nullptr, 0, 0 };
            WXL_StageModel     model = 77;
            const int          said  = ask(who, [&] { return api.Add(stage, &what, &model); });
            CHECK(said == (model ? WXL_OK : WXL_E_DENIED) && model != 77);
            return model;
        };
        const auto many = [&](const char* who, uint64_t stage, int count) {
            int held = 0;
            for (int i = 0; i < count; ++i) held += put(who, stage) != 0;
            return held;
        };
        const auto on = [&](const char* who, uint64_t model, uint64_t parent, float x = 0) {
            const WXL_StagePlace place = { sizeof place, 0, parent, 1, x, 0, 0, 0, 0, 0, 1, 1, 0 };
            return ask(who, [&] { return api.Place(model, &place); });
        };
        const auto remove = [&](const char* who, uint64_t model, uint32_t flags = 0)
        { return ask(who, [&] { return api.Remove(model, flags); }); };
        const auto close = [&](const char* who, uint64_t stage) { return ask(who, [&] { return api.Close(stage); }); };
        const auto kill  = [&](const char* who) {
            CHECK(!As(who, [] { *g_absent = 1; }));
            return LineWith(std::string("extensions: '") + who + "' is disabled");
        };

        // ---- the notices are not taken: nothing opens ----
        const uint64_t frame = window();
        g_noStageTold        = true;
        CHECK(!open("served-a", frame) && g_shownStages.empty());
        g_noStageTold = false;

        // ---- a stage, and every number at its place ----
        const uint64_t shop = open("served-a", frame);
        CHECK(shop && g_shownStages[shop].frame == frame && g_stageTold && g_stageToldSets == 2);
        CHECK(!open("served-a", frame) && !open("served-b", frame) && !open("served-a", 0) && !open("served-a", MakeWidget("", "Frame")));
        const WXL_StageCamera camera = { sizeof camera, 1, 2, 3, 4, 5, 6, 7, 0.8f, 9, 10 };
        CHECK(ask("served-a", [&] { return api.SetCamera(shop, &camera); }) == WXL_OK &&
              !std::memcmp(&g_shownStages[shop].camera, &camera, sizeof camera));
        WXL_ModelOutfit worn = { sizeof worn, 49, 1, 2, 3, 4, 5, 6, 7, 8, {} };
        for (uint32_t i = 0; i < WXL_OUTFIT_ITEMS; ++i) worn.items[i] = 100 + i;
        WXL_StageAdd   what = { sizeof what, 0, nullptr, &worn, 49, 0 };
        WXL_StageModel body = 0;
        CHECK(ask("served-a", [&] { return api.Add(shop, &what, &body); }) == WXL_OK && g_shownModels[body].what == "display 49" &&
              g_shownModels[body].worn && !std::memcmp(&*g_shownModels[body].worn, &worn, sizeof worn));
        const uint64_t sword = put("served-a", shop, "sword.m2"), missing = put("served-a", shop, "absent.m2");
        WXL_StageModel numbered = 0;
        what                    = { sizeof what, 567, nullptr, nullptr, 0, 0 };
        CHECK(ask("served-a", [&] { return api.Add(shop, &what, &numbered); }) == WXL_OK && g_shownModels[numbered].what == "#567" &&
              !g_shownModels[numbered].worn && g_shownModels[sword].what == "sword.m2" && missing);
        // A `fileId` that no file has is refused at once. The same number in digits is a path: it goes over as it is, is added, and told.
        WXL_StageModel unknown = 77;
        what                   = { sizeof what, 404, nullptr, nullptr, 0, 0 };
        CHECK(ask("served-a", [&] { return api.Add(shop, &what, &unknown); }) == WXL_E_DENIED && !unknown);
        const uint64_t digits = put("served-a", shop, "404");
        CHECK(digits && g_shownModels[digits].what == "404");
        const WXL_StagePlace place = { sizeof place, WXL_STAGE_HIDDEN, body, 1, 2, 3, 4, 5, 6, 7, 8, 0.9f, 0 };
        CHECK(ask("served-a", [&] { return api.Place(sword, &place); }) == WXL_OK &&
              !std::memcmp(&g_shownModels[sword].place, &place, sizeof place));
        const WXL_StageAnimation pose = { sizeof pose, 4, 1, 26, 300, 0.5f, WXL_STAGE_BLEND | WXL_STAGE_ONCE };
        CHECK(ask("served-a", [&] { return api.Animate(body, &pose); }) == WXL_OK &&
              !std::memcmp(&g_shownModels[body].plays, &pose, sizeof pose));

        // ---- what is told: to its extension, once, in order ----
        StageHeard a{ "a", nullptr }, second{ "A", nullptr }, b{ "b", nullptr };
        const auto listen = [&](const char* who, StageHeard& heard) { return ask(who, [&] { return api.OnTold(&OnStageTold, &heard); }); };
        const auto text   = [](const char* who, uint64_t model, int notice, int keyBone = -1)
        { return who + std::to_string(model) + "/" + std::to_string(notice) + "/" + std::to_string(keyBone); };
        CHECK(listen("served-a", a) == WXL_OK && listen("served-a", second) == WXL_OK && listen("served-b", b) == WXL_OK &&
              g_stageToldSets == 2);
        CHECK(ask("served-a", [&] { return api.HasBone(body, 26); }) == 0); // not ready
        ReadShown();
        g_stageNotices.push_back({ missing, WXL_STAGE_NEVER, -1 }), g_stageNotices.push_back({ digits, WXL_STAGE_NEVER, -1 });
        g_stageNotices.push_back({ body, WXL_STAGE_ENDED, 26 });
        a.with = [&](uint64_t model, uint32_t notice, int) {
            if (model == numbered) g_taint = "Addon", Error(nullptr, "from the notice");
            if (notice == WXL_STAGE_ENDED) CHECK(api.Remove(sword, 0) == WXL_OK && api.HasBone(body, 26));
        };
        StageFrame();
        CHECK(Told() == All(text("a", body, 1), text("A", body, 1), text("a", sword, 1), text("A", sword, 1), text("a", numbered, 1),
                            text("A", numbered, 1), text("a", missing, 2), text("A", missing, 2), text("a", digits, 2),
                            text("A", digits, 2), text("a", body, 3, 26), text("A", body, 3, 26)) &&
              !g_taint && !g_shownModels.contains(sword));
        CHECK(Logged("WXL_StagesApi::OnTold: 'served-a' let a script error out: Test.lua:7: from the notice"));
        a.with = nullptr;

        // ---- the readers ----
        {
            WXL_StageCamera seen  = { sizeof seen };
            WXL_StagePoint  point = { sizeof point };
            uint32_t        ms    = 7;
            CHECK(ask("served-a", [&] { return api.Camera(body, 0, &seen); }) == 1 && seen.structSize == sizeof seen && seen.x == 1 &&
                  seen.y == 2 && seen.z == 3 && seen.targetX == 4 && seen.targetY == 5 && seen.targetZ == 6 && seen.roll == 7 &&
                  seen.fieldOfView == 8 && seen.nearClip == 9 && seen.farClip == 10);
            CHECK(ask("served-a", [&] { return api.Point(body, 1, &point); }) == 1 && point.structSize == sizeof point && point.x == 1 &&
                  point.y == 2 && point.z == 3 && point.forwardX == 4 && point.forwardY == 5 && point.forwardZ == 6 && point.upX == 7 &&
                  point.upY == 8 && point.upZ == 9 && point.scale == 2.5f);
            // The scale: 0 from a client that does not tell it, and nothing written behind the room of one built without it.
            g_noPointScale = true;
            CHECK(ask("served-a", [&] { return api.Point(body, 1, &point); }) == 1 && point.upZ == 9 && point.scale == 0);
            g_noPointScale   = false;
            point            = { offsetof(WXL_StagePoint, scale) };
            point.scale      = 77;
            CHECK(ask("served-a", [&] { return api.Point(body, 1, &point); }) == 1 && point.upZ == 9 && point.scale == 77 &&
                  point.structSize == offsetof(WXL_StagePoint, scale));
            CHECK(ask("served-a", [&] { return api.Sequence(body, 5, -1, &ms); }) == 0 && ms == 7 &&
                  ask("served-a", [&] { return api.Sequence(body, 4, 2, &ms); }) == 1 && ms == 1002 &&
                  ask("served-a", [&] { return api.HasBone(body, 26); }) == 1 &&
                  ask("served-a", [&] { return api.HasBone(body, 27); }) == 0);
            seen.x = point.x = 55, ms = 55;
            CHECK(ask("served-a", [&] { return api.Camera(body, 1, &seen); }) == 0 &&
                  ask("served-a", [&] { return api.Point(body, 2, &point); }) == 0 &&
                  ask("served-a", [&] { return api.Camera(missing, 0, &seen); }) == 0);
            // Nothing of it for another, nor for a room too small.
            CHECK(ask("served-b",
                      [&]
                      {
                          return api.Camera(body, 0, &seen) + api.Point(body, 1, &point) + api.Sequence(body, 4, 0, &ms) +
                                 api.HasBone(body, 26);
                      }) == 0);
            --seen.structSize, --point.structSize;
            CHECK(ask("served-a",
                      [&]
                      {
                          return api.Camera(body, 0, &seen) + api.Point(body, 1, &point) + api.Camera(body, 0, nullptr) +
                                 api.Point(body, 1, nullptr) + api.Sequence(body, 4, 0, nullptr);
                      }) == 0 &&
                  seen.x == 55 && point.x == 55 && ms == 55);
        }

        // ---- the numbers of another do nothing, and the client is not asked ----
        {
            const uint64_t theirs = open("served-b", window()), other = put("served-b", theirs);
            const int      calls  = g_stageCalls;
            CHECK(theirs && other && close("served-b", shop) == WXL_E_DENIED &&
                  ask("served-b", [&] { return api.SetCamera(shop, &camera); }) == WXL_E_DENIED && !put("served-b", shop) &&
                  on("served-b", body, 0) == WXL_E_DENIED && remove("served-b", body) == WXL_E_DENIED &&
                  ask("served-b", [&] { return api.Animate(body, &pose); }) == WXL_E_DENIED && g_stageCalls == calls);
            CHECK(on("served-a", body, other) == WXL_E_DENIED && close("served-b", theirs) == WXL_OK &&
                  close("served-b", theirs) == WXL_E_DENIED && remove("served-b", other) == WXL_E_DENIED && g_shownStages.size() == 1);
        }

        // ---- what is wrong never reaches the client; what only the client can tell is denied ----
        {
            const int      calls = g_stageCalls;
            WXL_Stage      stage = 77;
            WXL_StageModel model = 77;
            const auto     wrong = [&](auto&& call) { return ask("served-a", call) == WXL_E_INVALID_ARGUMENT; };
            WXL_StageCamera    shortCamera = camera;
            WXL_StagePlace     shortPlace  = place;
            WXL_StageAnimation shortPose   = pose;
            WXL_StageAdd       shortAdd    = what;
            WXL_ModelOutfit    shortWorn   = worn;
            --shortCamera.structSize, --shortPlace.structSize, --shortPose.structSize, --shortAdd.structSize, --shortWorn.structSize;
            const WXL_StageAdd badlyWorn = { sizeof badlyWorn, 0, nullptr, &shortWorn, 49, 0 };
            CHECK(wrong([&] { return api.Open(frame, nullptr); }) && wrong([&] { return api.SetCamera(shop, nullptr); }) &&
                  wrong([&] { return api.SetCamera(shop, &shortCamera); }) && wrong([&] { return api.Place(body, nullptr); }) &&
                  wrong([&] { return api.Place(body, &shortPlace); }) && wrong([&] { return api.Animate(body, nullptr); }) &&
                  wrong([&] { return api.Animate(body, &shortPose); }) && wrong([&] { return api.Add(shop, nullptr, &model); }) &&
                  wrong([&] { return api.Add(shop, &what, nullptr); }) && wrong([&] { return api.Add(shop, &shortAdd, &model); }) &&
                  !model && wrong([&] { return api.Add(shop, &badlyWorn, &model); }) &&
                  wrong([&] { return api.OnTold(nullptr, nullptr); }));
            const std::string longest(259, 'x'), longer(260, 'x');
            CHECK(!put("served-a", shop, longer.c_str()));
            CHECK(OnThread([&] {
                WXL_StageCamera seen = { sizeof seen };
                CHECK(api.Open(frame, &stage) == WXL_E_DENIED && !stage && api.Close(shop) == WXL_E_DENIED &&
                      api.SetCamera(shop, &camera) == WXL_E_DENIED && api.Add(shop, &what, &model) == WXL_E_DENIED &&
                      api.Place(body, &place) == WXL_E_DENIED && api.Animate(body, &pose) == WXL_E_DENIED &&
                      api.Remove(body, 0) == WXL_E_DENIED && !api.Camera(body, 0, &seen) && !api.HasBone(body, 26) &&
                      api.OnTold(&OnStageTold, nullptr) == WXL_E_DENIED);
            }));
            CHECK(Logged("stages: Open called by 'core' off the main thread: refused"));
            CHECK(!As("served-f", [&] {
                const WXL_StageAdd bad = { sizeof bad, 0, reinterpret_cast<const char*>(uintptr_t(16)), nullptr, 0, 0 };
                api.Add(shop, &bad, &model);
            }));
            CHECK(g_stageCalls == calls);
            const uint64_t named = put("served-a", shop, longest.c_str());
            CHECK(named && g_shownModels[named].what == longest && remove("served-a", named) == WXL_OK && !put("served-a", shop, nullptr) &&
                  remove("served-a", body, 2) == WXL_E_DENIED && g_shownModels.contains(body));
        }

        // ---- the places: half for one, the last ones for those that hold none ----
        CHECK(remove("served-a", missing) == WXL_OK && remove("served-a", digits) == WXL_OK &&
              remove("served-a", numbered) == WXL_OK && g_shownModels.size() == 1);
        CHECK(many("served-a", shop, 40) == 31 &&
              Count("stages: 'served-a' holds 32 models of 32 held by all: no place for one more") == 1 && !put("served-a", shop));
        const uint64_t theirs = open("served-b", window()), third = open("served-c", window());
        CHECK(many("served-b", theirs, 40) == 24 && many("served-c", third, 3) == 1 &&
              many("served-d", open("served-d", window()), 3) == 1);
        CHECK(Count("no place for one more") == 4);
        // A stage that closes gives them back; one whose frame is gone, too.
        CHECK(close("served-b", theirs) == WXL_OK && many("served-c", third, 40) == 22);
        EndWidget(frame);
        CHECK(!put("served-a", shop) && ask("served-a", [&] { return api.SetCamera(shop, &camera); }) == WXL_E_DENIED &&
              remove("served-a", body) == WXL_E_DENIED);
        const uint64_t again = open("served-a", window());
        CHECK(again && many("served-a", again, 40) == 32 && close("served-c", third) == WXL_OK);

        // ---- those that leave with their particles count for their extension, 30 seconds at most ----
        {
            CHECK(close("served-a", again) == WXL_OK);
            const uint64_t stage = open("served-a", window()), base = put("served-a", stage), held = put("served-a", stage),
                           tip = put("served-a", stage), alone = put("served-a", stage);
            CHECK(on("served-a", held, base) == WXL_OK && on("served-a", tip, held) == WXL_OK && on("served-a", base, tip) == WXL_E_DENIED);
            ReadShown();
            StageFrame();
            Told();
            const uint64_t unread = put("served-a", stage);
            CHECK(on("served-a", unread, base) == WXL_OK && many("served-a", stage, 40) == 27);
            // Three leave, with one that is not read and goes at once, which nobody tells; none of the numbers is good.
            CHECK(remove("served-a", base, WXL_STAGE_LET_END) == WXL_OK && g_shownLeaving.size() == 3 && !g_shownModels.contains(unread));
            for (const uint64_t gone : { base, held, tip, unread }) CHECK(on("served-a", gone, 0) == WXL_E_DENIED);
            CHECK(!put("served-a", stage));
            g_shownLeaving.clear(); // the client has let them go: it does not tell
            CHECK(!put("served-a", stage));
            g_later = 29000;
            CHECK(!put("served-a", stage));
            g_later = 30001;
            CHECK(many("served-a", stage, 9) == 4);
            // In a frame that is hidden the client lets go of them at once.
            ReadShown();
            StageFrame();
            const uint64_t shown = g_shownModels.rbegin()->first;
            CHECK(remove("served-a", shown, WXL_STAGE_LET_END) == WXL_OK && !put("served-a", stage));
            StageFrame();
            CHECK(!put("served-a", stage));
            WidgetOf(g_shownStages[stage].frame)->shown = false, g_shownLeaving.clear();
            StageFrame();
            CHECK(put("served-a", stage));
            Told();
            // Moved to the stage it stands by itself: it does not go with the one it stood on.
            CHECK(on("served-a", alone, 0) == WXL_OK && remove("served-a", alone) == WXL_OK && put("served-a", stage));
            CHECK(close("served-a", stage) == WXL_OK && g_shownModels.size() == 1);
        }

        // A client that tells when they are gone, by the number that was removed: the whole branch gives its places back, once each.
        {
            const uint64_t stage = open("served-a", window()), base = put("served-a", stage), held = put("served-a", stage),
                           tip = put("served-a", stage), other = put("served-a", stage);
            CHECK(on("served-a", held, base) == WXL_OK && on("served-a", tip, held) == WXL_OK && many("served-a", stage, 40) == 28);
            ReadShown();
            StageFrame();
            Told();
            CHECK(remove("served-a", tip, WXL_STAGE_LET_END) == WXL_OK && remove("served-a", base, WXL_STAGE_LET_END) == WXL_OK &&
                  remove("served-a", other, WXL_STAGE_LET_END) == WXL_OK && !put("served-a", stage));
            g_shownLeaving.clear();
            g_stageNotices.push_back({ held, 4, -1 }); // not removed by itself: nothing is freed by its number
            StageFrame();
            CHECK(!put("served-a", stage));
            g_stageNotices.push_back({ base, 4, -1 });
            StageFrame();
            CHECK(many("served-a", stage, 9) == 2);
            g_stageNotices.push_back({ tip, 4, -1 }), g_stageNotices.push_back({ other, 4, -1 });
            // What a later client may add is told to nobody.
            const uint64_t last = g_shownModels.rbegin()->first;
            g_stageNotices.push_back({ last, 5, -1 }), g_stageNotices.push_back({ last, 0, -1 }), g_stageNotices.push_back({ last, 4, -1 });
            StageFrame();
            CHECK(many("served-a", stage, 9) == 2 && Told().empty() && close("served-a", stage) == WXL_OK);
        }
        // One that is ready, though that is told after the other's notice where it is taken away.
        {
            const uint64_t stage = open("served-a", window()), one = put("served-a", stage), two = put("served-a", stage);
            ReadShown();
            a.with = [&](uint64_t model, uint32_t, int) {
                if (model == one && g_shownModels.contains(two)) CHECK(api.Remove(two, WXL_STAGE_LET_END) == WXL_OK);
            };
            StageFrame();
            a.with = nullptr;
            CHECK(g_shownLeaving.size() == 1 && many("served-a", stage, 40) == 30 && close("served-a", stage) == WXL_OK);
            Told();
        }

        // ---- the stages have their places too ----
        const auto windows = [&](const char* who, int count) {
            int held = 0;
            for (int i = 0; i < count; ++i) held += open(who, window()) != 0;
            return held;
        };
        CHECK(windows("served-a", 130) == 128 && windows("served-b", 130) == 95 && windows("served-c", 2) == 1);
        CHECK(Logged("stages: 'served-b' holds 95 stages of 224 held by all: no place for one more") == (Count("'served-b' holds") == 2));

        // ---- the interface that closes ends them all: what is opened from there is of the new one ----
        g_shownStages.clear(), g_shownModels.clear();
        {
            const auto* const script = Found<WXL_ScriptApi>(WXL_SCRIPT_API_NAME);
            const uint64_t     dies  = window();
            static uint64_t    s_open;
            static const auto* s_api = &api;
            CHECK(ask("served-d",
                      [&]
                      {
                          return script->OnWidgetEnd(
                              [](void*, WXL_Widget)
                              {
                                  if (!s_open) (void)s_api->Open(MakeWidget("", "Model"), &s_open);
                              },
                              nullptr);
                      }) == WXL_OK);
            Frames(1);
            EndWidget(dies);
            BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc");
            CHECK(s_open && put("served-d", s_open) && close("served-d", s_open) == WXL_OK);
        }
        CHECK(windows("served-a", 2) == 2 && g_shownStages.size() == 2);

        // ---- the end of an extension: its stages close at the next frame, nobody is told ----
        const uint64_t last = open("served-b", window()), model = put("served-b", last);
        const uint64_t lost = put("served-a", g_shownStages.begin()->first);
        ReadShown();
        Told();
        // Its code further out may still run then: it reads nothing any more.
        CHECK(As("served-a", [&] { CHECK(api.HasBone(lost, 26) && Has(kill("served-a"), "2 stages") && !api.HasBone(lost, 26)); }));
        CHECK(g_shownStages.size() == 3);
        StageFrame();
        CHECK(Told() == All(text("b", model, 1)) && g_shownStages.size() == 1 && g_shownStages.contains(last));
        // Inside its own notice.
        b.with = [](uint64_t, uint32_t, int) { *g_absent = 1; };
        g_stageNotices.push_back({ model, WXL_STAGE_ENDED, -1 });
        const uint64_t late = open("served-c", window());
        StageFrame();
        CHECK(Told() == All(text("b", model, 3)) && Has(LineWith("extensions: 'served-b' is disabled"), "1 stages") &&
              g_shownStages.size() == 1);

        g_stage(3);
        CHECK(!g_stageTold);
        PoisonTables();
        WXL_Stage stage = 77;
        CHECK(api.Open(frame, &stage) == WXL_E_DENIED && !stage && api.Close(late) == WXL_E_DENIED && !api.HasBone(model, 26) &&
              api.OnTold(&OnStageTold, &b) == WXL_E_DENIED);
        g_stop();
        CHECK(g_trapped == 0 && g_wrongUses == 0 && FreeLibrary(g_dll));
    }

    /// The screen where a character is made: its two models, who holds it, and what is left of it. `older`: a client that has the stages
    /// without that.
    void StagesCreation(bool older)
    {
        Serve("stages", g_stagesApi);
        if (older) g_stagesApi.struct_size = offsetof(ext_stages_api, client_model);
        for (const char* name : { "served-a", "served-b", "served-c" }) StageServed(name);
        CHECK(g_start(&g_api) == 1);
        const auto* const found = Found<WXL_StagesApi>(WXL_STAGES_API_NAME);
        CHECK(found);
        if (!found) return;
        const WXL_StagesApi& api = *found;
        g_stage(1);
        g_stage(2);
        BuildInterface(1, { "SHOW" }, kGlueToc);
        const uint64_t screen = MakeWidget("CharacterCreate", "ModelFFX");
        const auto     ask    = [&](const char* who, auto&& call) {
            int said = -1;
            CHECK(As(who, [&] { said = call(); }));
            return said;
        };
        const auto open = [&](const char* who, uint64_t frame) {
            WXL_Stage stage = 77;
            const int said  = ask(who, [&] { return api.Open(frame, &stage); });
            CHECK(said == (stage ? WXL_OK : WXL_E_DENIED) && stage != 77);
            return stage;
        };
        const auto put = [&](const char* who, uint64_t stage, uint32_t display = 0) {
            const WXL_StageAdd what  = { sizeof what, 0, "a.m2", nullptr, display, 0 };
            WXL_StageModel     model = 77;
            CHECK(ask(who, [&] { return api.Add(stage, &what, &model); }) == (model ? WXL_OK : WXL_E_DENIED) && model != 77);
            return model;
        };
        const auto on = [&](const char* who, uint64_t model, uint64_t parent) {
            const WXL_StagePlace place = { sizeof place, 0, parent, 1, 0, 0, 0, 0, 0, 0, 1, 1, 0 };
            return ask(who, [&] { return api.Place(model, &place); });
        };
        const auto own = [&](const char* who, uint64_t stage, uint32_t which, int as = WXL_OK) {
            WXL_StageModel model = 77;
            CHECK(ask(who, [&] { return api.ClientModel(stage, which, &model); }) == as && (as == WXL_OK) == (model != 0));
            return model;
        };
        const auto wear   = [&](const char* who, uint64_t model, const WXL_StageClothes* clothes)
        { return ask(who, [&] { return api.Wear(model, clothes); }); };
        const auto remove = [&](const char* who, uint64_t model, uint32_t flags)
        { return ask(who, [&] { return api.Remove(model, flags); }); };
        const auto text = [](const char* who, uint64_t model, int notice)
        { return who + std::to_string(model) + "/" + std::to_string(notice) + "/-1"; };
        StageHeard a{ "a", nullptr }, b{ "b", nullptr };
        CHECK(ask("served-a", [&] { return api.OnTold(&OnStageTold, &a); }) == WXL_OK &&
              ask("served-b", [&] { return api.OnTold(&OnStageTold, &b); }) == WXL_OK);
        WXL_StageClothes clothes = { sizeof clothes, {}, {} };
        for (uint32_t i = 0; i < WXL_OUTFIT_ITEMS; ++i) clothes.items[i] = 100 + i;
        for (uint32_t i = 0; i < WXL_STAGE_WEAPONS; ++i) clothes.weapons[i] = { 200 + i, 300 + i };

        if (older)
        {
            // It refuses the screen by itself, and has nobody wear other clothes.
            CHECK(!open("served-a", screen));
            const uint64_t shop = open("served-a", MakeWidget("", "Model")), body = put("served-a", shop, 49);
            CHECK(shop && body && !own("served-a", shop, WXL_STAGE_CHARACTER, WXL_E_UNSUPPORTED) &&
                  wear("served-a", body, &clothes) == WXL_E_UNSUPPORTED && wear("served-a", body, nullptr) == WXL_E_UNSUPPORTED &&
                  !g_shownModels[body].clothes);
            g_stage(3);
            PoisonTables();
            g_stop();
            CHECK(g_trapped == 0 && g_wrongUses == 0 && FreeLibrary(g_dll));
            return;
        }
        g_creation = screen;

        // ---- one stage for all: the first that opens it holds it ----
        WidgetOf(screen)->shown = false;
        CHECK(!open("served-a", screen) && !Logged("asks for a frame"));
        WidgetOf(screen)->shown = true;
        const uint64_t stage = open("served-a", screen);
        CHECK(stage && !open("served-b", screen) && !open("served-b", screen) && !open("served-a", screen));
        CHECK(Count("stages: 'served-b' asks for a frame that shows a stage of 'served-a': refused until that one is closed") == 1 &&
              Count("asks for a frame") == 1);

        // ---- its two models: told of once asked for, to the one that holds them, and again for each new body ----
        ReadShown();
        StageFrame();
        CHECK(Told().empty());
        const uint64_t background = own("served-a", stage, WXL_STAGE_BACKGROUND), character = own("served-a", stage, WXL_STAGE_CHARACTER);
        CHECK(background != character && own("served-a", stage, WXL_STAGE_CHARACTER) == character &&
              g_shownModels[character].ofClient == 2 && g_shownModels[background].ofClient == 1);
        CHECK(!own("served-a", stage, 0, WXL_E_DENIED) && !own("served-a", stage, 3, WXL_E_DENIED) &&
              !own("served-b", stage, WXL_STAGE_CHARACTER, WXL_E_DENIED) &&
              ask("served-a", [&] { return api.ClientModel(stage, 1, nullptr); }) == WXL_E_INVALID_ARGUMENT);
        const uint64_t shop = open("served-a", MakeWidget("", "Model"));
        CHECK(!own("served-a", shop, WXL_STAGE_CHARACTER, WXL_E_DENIED) && ask("served-a", [&] { return api.Close(shop); }) == WXL_OK);
        ReadShown();
        StageFrame();
        CHECK(Told() == All(text("a", background, 1), text("a", character, 1)));
        for (int body = 0; body < 2; ++body)
        {
            g_shownModels[character].ready = false;
            CHECK(ask("served-a", [&] { return api.HasBone(character, 26); }) == 0);
            ReadShown();
            StageFrame();
            CHECK(Told() == All(text("a", character, 1)) && ask("served-a", [&] { return api.HasBone(character, 26); }) == 1);
        }

        // ---- they take no place, and are not removed: the client is not asked ----
        const int calls = g_stageCalls;
        CHECK(remove("served-a", character, 0) == WXL_E_DENIED && remove("served-a", background, WXL_STAGE_LET_END) == WXL_E_DENIED &&
              g_stageCalls == calls);
        std::vector<uint64_t> added;
        while (const uint64_t model = put("served-a", stage)) added.push_back(model);
        CHECK(added.size() == 32 && Logged("'served-a' holds 32 models of 32 held by all"));

        // ---- the character goes back to its background when what it stands on is taken off, with what it holds ----
        const uint64_t base = added[0], seat = added[1], held = added[2];
        CHECK(on("served-a", seat, base) == WXL_OK && on("served-a", character, seat) == WXL_OK &&
              on("served-a", held, character) == WXL_OK && own("served-a", stage, WXL_STAGE_CHARACTER) == character &&
              remove("served-a", base, 0) == WXL_OK);
        CHECK(on("served-a", seat, 0) == WXL_E_DENIED && on("served-a", held, character) == WXL_OK &&
              g_shownModels[character].place.parent == background && g_shownModels.size() == 32);
        CHECK(put("served-a", stage) && put("served-a", stage) && !put("served-a", stage));

        // ---- clothes: every number at its place, and none ----
        CHECK(wear("served-a", character, &clothes) == WXL_OK && g_shownModels[character].clothes &&
              !std::memcmp(&*g_shownModels[character].clothes, &clothes, sizeof clothes));
        WXL_StageClothes wrong = clothes;
        --wrong.structSize;
        CHECK(wear("served-a", character, &wrong) == WXL_E_INVALID_ARGUMENT);
        wrong = clothes, wrong.weapons[0].inventoryType = 14;
        CHECK(wear("served-a", character, &wrong) == WXL_E_DENIED && wear("served-b", character, &clothes) == WXL_E_DENIED &&
              wear("served-a", held, &clothes) == WXL_E_DENIED && g_shownModels[character].clothes);
        CHECK(wear("served-a", character, nullptr) == WXL_OK && !g_shownModels[character].clothes);
        CHECK(OnThread([&] {
            WXL_StageModel model = 77;
            CHECK(api.ClientModel(stage, 1, &model) == WXL_E_DENIED && !model && api.Wear(character, nullptr) == WXL_E_DENIED);
        }));

        // ---- the screen is left: all of it is over, the places are given back, and the frame is free for another ----
        WidgetOf(screen)->shown = false;
        StageFrame();
        WidgetOf(screen)->shown = true;
        const int after = g_stageCalls;
        CHECK(on("served-a", character, 0) == WXL_E_DENIED && wear("served-a", character, nullptr) == WXL_E_DENIED &&
              !own("served-a", stage, WXL_STAGE_CHARACTER, WXL_E_DENIED) && g_stageCalls == after);
        const uint64_t second = open("served-b", screen);
        CHECK(second && own("served-b", second, WXL_STAGE_CHARACTER) != character && !open("served-a", screen) &&
              Logged("stages: 'served-a' asks for a frame that shows a stage of 'served-b'"));
        const uint64_t window = open("served-a", MakeWidget("", "Model"));
        int            free   = 0;
        while (put("served-a", window)) ++free;
        CHECK(free == 32 && ask("served-a", [&] { return api.Close(window); }) == WXL_OK);
        // Left and entered again between two frames: the stage of before is over for the host too, once another is open.
        std::erase_if(g_shownStages, [&](const auto& one) { return one.first == second; });
        const uint64_t third = open("served-a", screen);
        const int then = g_stageCalls;
        CHECK(third && ask("served-b", [&] { return api.Close(second); }) == WXL_E_DENIED && g_stageCalls == then);

        // ---- the extension that holds it ends inside its own notice: free at the next frame ----
        const uint64_t last = own("served-a", third, WXL_STAGE_CHARACTER);
        Told();
        a.with = [](uint64_t, uint32_t, int) { *g_absent = 1; };
        ReadShown();
        CHECK(wear("served-a", last, &clothes) == WXL_OK);
        for (const auto& [model, what, keyBone] : std::exchange(g_stageNotices, {})) ByClient([&] { g_stageTold(model, what, keyBone); });
        CHECK(Told() == All(text("a", last, 1)) && Has(LineWith("extensions: 'served-a' is disabled"), "1 stages") &&
              !open("served-b", screen) && g_shownStages.contains(third));
        StageFrame();
        CHECK(!g_shownStages.contains(third) && open("served-b", screen) && g_shownStages.size() == 1);

        g_stage(3);
        PoisonTables();
        WXL_StageModel model = 77;
        CHECK(api.ClientModel(third, 1, &model) == WXL_E_DENIED && !model && api.Wear(last, nullptr) == WXL_E_DENIED);
        g_stop();
        CHECK(g_trapped == 0 && g_wrongUses == 0 && FreeLibrary(g_dll));
    }

    /// The models an extension has blurred behind the others. `has`: whether the client can.
    void StagesBlur(bool has)
    {
        Serve("stages", g_stagesApi);
        if (!has) g_stagesApi.struct_size = offsetof(ext_stages_api, set_blur);
        for (const char* name : { "served-a", "served-b" }) StageServed(name);
        CHECK(g_start(&g_api) == 1);
        const auto* const found = Found<WXL_StagesApi>(WXL_STAGES_API_NAME);
        CHECK(found && found->structSize == (has ? sizeof *found : offsetof(WXL_StagesApi, SetBlur)));
        if (!found) return;
        const WXL_StagesApi& api = *found;
        g_stage(1);
        g_stage(2);
        BuildInterface(1, { "SHOW" }, kGlueToc);
        const uint64_t screen = g_creation = MakeWidget("CharacterCreate", "ModelFFX");
        const auto     ask    = [&](const char* who, auto&& call) {
            int said = -1;
            CHECK(As(who, [&] { said = call(); }));
            return said;
        };
        const auto open = [&](const char* who, uint64_t frame) {
            WXL_Stage stage = 0;
            CHECK(ask(who, [&] { return api.Open(frame, &stage); }) == WXL_OK && stage);
            return stage;
        };
        const auto put = [&](const char* who, uint64_t stage) {
            const WXL_StageAdd what  = { sizeof what, 0, "a.m2", nullptr, 0, 0 };
            WXL_StageModel     model = 0;
            CHECK(ask(who, [&] { return api.Add(stage, &what, &model); }) == WXL_OK && model);
            return model;
        };
        const auto blur = [&](const char* who, uint64_t stage, const std::vector<uint64_t>& behind, float strength)
        { return ask(who, [&] { return api.SetBlur(stage, behind.data(), static_cast<uint32_t>(behind.size()), strength); }); };
        const auto shows = [](uint64_t stage, const std::vector<uint64_t>& behind, float strength)
        { return Blurred(stage) == behind && g_shownStages[stage].blur == strength; };
        const auto remove = [&](uint64_t model, uint32_t flags) { return ask("served-a", [&] { return api.Remove(model, flags); }); };

        const uint64_t shop = open("served-a", MakeWidget("", "Model")), theirs = open("served-b", MakeWidget("", "Model"));
        const uint64_t one = put("served-a", shop), two = put("served-a", shop), three = put("served-a", shop),
                       other = put("served-b", theirs);
        if (!has)
        {
            // The rest of the service goes on.
            WXL_Stage      creation = open("served-a", screen);
            WXL_StageModel model    = 0;
            const int      calls    = g_stageCalls;
            CHECK(blur("served-a", shop, { one }, 0.01f) == WXL_E_UNSUPPORTED && blur("served-a", shop, {}, 0) == WXL_E_UNSUPPORTED &&
                  blur("served-b", shop, { one }, 0.01f) == WXL_E_DENIED && g_stageCalls == calls);
            CHECK(ask("served-a", [&] { return api.ClientModel(creation, WXL_STAGE_CHARACTER, &model); }) == WXL_OK && model &&
                  ask("served-a", [&] { return api.Wear(model, nullptr); }) == WXL_OK);
            g_stage(3);
            PoisonTables();
            g_stop();
            CHECK(g_trapped == 0 && g_wrongUses == 0 && FreeLibrary(g_dll));
            return;
        }

        // ---- a list takes the place of the last one; none, or a strength of 0, puts it off ----
        CHECK(blur("served-a", shop, { one, two }, 0.01f) == WXL_OK && shows(shop, { one, two }, 0.01f) && Blurred(theirs).empty());
        CHECK(blur("served-a", shop, { three }, 5) == WXL_OK && shows(shop, { three }, 1));
        CHECK(blur("served-a", shop, { three, one, one }, 0) == WXL_OK && Blurred(shop).empty());
        CHECK(blur("served-a", shop, { one }, 0.5f) == WXL_OK && shows(shop, { one }, 0.5f) &&
              ask("served-a", [&] { return api.SetBlur(shop, nullptr, 0, 0.5f); }) == WXL_OK && Blurred(shop).empty());

        // ---- what is refused changes nothing, and never reaches the client ----
        CHECK(blur("served-a", shop, { one, two }, 0.02f) == WXL_OK);
        {
            const uint64_t second = open("served-a", MakeWidget("", "Model")), elsewhere = put("served-a", second);
            const int      calls  = g_stageCalls;
            const float    none   = std::numeric_limits<float>::quiet_NaN();
            CHECK(blur("served-a", shop, { one, other }, 0.1f) == WXL_E_DENIED &&
                  blur("served-a", shop, { elsewhere }, 0.1f) == WXL_E_DENIED && blur("served-a", shop, { 0 }, 0.1f) == WXL_E_DENIED &&
                  blur("served-a", shop, { one, shop }, 0.1f) == WXL_E_DENIED &&
                  blur("served-b", shop, { one }, 0.1f) == WXL_E_DENIED && blur("served-b", theirs, { one }, 0.1f) == WXL_E_DENIED &&
                  blur("served-a", theirs, {}, 0) == WXL_E_DENIED && blur("served-a", 0, {}, 0) == WXL_E_DENIED);
            CHECK(blur("served-a", shop, { three }, -0.01f) == WXL_E_DENIED && blur("served-a", shop, { three }, none) == WXL_E_DENIED &&
                  blur("served-a", shop, {}, none) == WXL_E_DENIED &&
                  blur("served-a", shop, { three }, -std::numeric_limits<float>::infinity()) == WXL_E_DENIED &&
                  ask("served-a", [&] { return api.SetBlur(shop, nullptr, 1, 0.1f); }) == WXL_E_INVALID_ARGUMENT);
            CHECK(OnThread([&] { CHECK(api.SetBlur(shop, &three, 1, 0.1f) == WXL_E_DENIED); }));
            CHECK(g_stageCalls == calls && shows(shop, { one, two }, 0.02f) && ask("served-a", [&] { return api.Close(second); }) == WXL_OK);
            CHECK(blur("served-a", second, {}, 0) == WXL_E_DENIED);
        }

        // ---- one that is removed leaves the list, and is refused in the next; the others stay ----
        for (const uint32_t flags : { 0u, WXL_STAGE_LET_END })
        {
            const uint64_t gone = put("served-a", shop);
            ReadShown();
            CHECK(blur("served-a", shop, { one, gone }, 0.03f) == WXL_OK && remove(gone, flags) == WXL_OK && shows(shop, { one }, 0.03f));
            const int calls = g_stageCalls;
            CHECK(blur("served-a", shop, { two, gone }, 0.1f) == WXL_E_DENIED && g_stageCalls == calls && shows(shop, { one }, 0.03f));
        }
        CHECK(remove(one, 0) == WXL_OK && Blurred(shop).empty() && blur("served-a", shop, { two }, 0.04f) == WXL_OK);

        // ---- the background of the client: named once asked for, also after the client made it again ----
        const uint64_t creation = open("served-a", screen), added = put("served-a", creation);
        const auto     own      = [&](uint32_t which) {
            WXL_StageModel model = 0;
            CHECK(ask("served-a", [&] { return api.ClientModel(creation, which, &model); }) == WXL_OK && model);
            return model;
        };
        CHECK(blur("served-a", creation, { added - 2 }, 0.01f) == WXL_E_DENIED); // its number, which nobody was given
        const uint64_t background = own(WXL_STAGE_BACKGROUND), character = own(WXL_STAGE_CHARACTER);
        CHECK(background == added - 2 && character == added - 1 && blur("served-a", creation, { background }, 0.01f) == WXL_OK &&
              shows(creation, { background }, 0.01f));
        ReadShown();
        StageFrame();
        g_shownModels[background].ready = false;
        ReadShown();
        StageFrame();
        CHECK(own(WXL_STAGE_BACKGROUND) == background && shows(creation, { background }, 0.01f) &&
              blur("served-a", creation, { background, added }, 0.02f) == WXL_OK && shows(creation, { background, added }, 0.02f));
        // The screen is left: another stage of it is sharp.
        WidgetOf(screen)->shown = false;
        StageFrame();
        WidgetOf(screen)->shown = true;
        CHECK(blur("served-a", creation, {}, 0) == WXL_E_DENIED);
        const uint64_t again = open("served-a", screen);
        CHECK(Blurred(again).empty() && blur("served-a", again, { background }, 0.01f) == WXL_E_DENIED);

        // ---- the extension that asked for it ends: at the next frame there is no blur left, and another's stays ----
        WXL_StageModel last = 0;
        CHECK(ask("served-a", [&] { return api.ClientModel(again, WXL_STAGE_BACKGROUND, &last); }) == WXL_OK &&
              blur("served-a", again, { last }, 0.01f) == WXL_OK && blur("served-b", theirs, { other }, 0.02f) == WXL_OK);
        CHECK(As("served-a", [&] {
            CHECK(!As("served-a", [] { *g_absent = 1; }) && api.SetBlur(again, &last, 1, 0.5f) == WXL_E_DENIED);
        }));
        StageFrame();
        CHECK(!g_shownStages.contains(shop) && !g_shownStages.contains(again) && shows(theirs, { other }, 0.02f));
        const uint64_t next = open("served-b", screen);
        CHECK(Blurred(next).empty());

        g_stage(3);
        PoisonTables();
        CHECK(api.SetBlur(theirs, &other, 1, 0.1f) == WXL_E_DENIED);
        g_stop();
        CHECK(g_trapped == 0 && g_wrongUses == 0 && FreeLibrary(g_dll));
    }

    /// A client without the table, or with one that ends before its last function: no service, one line that is no warning.
    void StagesNone(bool shorter)
    {
        if (shorter) Serve("stages", g_stagesApi), g_stagesApi.struct_size = offsetof(ext_stages_api, has_bone);
        StageServed("served-a");
        CHECK(g_start(&g_api) == 1 && !Found<WXL_StagesApi>(WXL_STAGES_API_NAME));
        CHECK(Count("host: no wxl.stages: the client lacks the \"stages\" table") == 1);
        g_stage(1);
        g_stage(2);
        BuildInterface(1, { "SHOW" }, kGlueToc);
        Frames(2);
        g_stage(3);
        PoisonTables();
        g_stop();
        CHECK(g_stageCalls + g_stageToldSets == 0 && g_trapped == 0 && FreeLibrary(g_dll));
    }
}
