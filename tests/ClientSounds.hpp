// SPDX-License-Identifier: GPL-3.0-or-later
// Modes of the stand-in for a 64-bit client (ClientStandIn.cpp, which includes this file once, after ClientItems.hpp): the sounds an
// extension starts and holds.

#pragma once

#include "wxl/abi/HeldSounds.h"

namespace
{
    // ---- the client's side: 32 held, 8 of them loops, one music, the ends told at the next frame ----

    struct HeldTone
    {
        std::string file;
        uint32_t    channel, flags;
        float       volume, fadeIn;
        bool        leaving = false; ///< it fades out: held until Silence
    };
    std::map<uint64_t, HeldTone> g_tones;
    std::vector<uint64_t>        g_tonesOver;
    uint64_t                     g_lastTone  = 100;
    int                          g_toneCalls = 0, g_toneEndSets = 0;
    bool                         g_noToneEnds = false;
    void (*g_toneEnded)(uint64_t) = nullptr;

    ext_sound_api g_soundApi = {
        sizeof(ext_sound_api), 1,
        [](const ext_sound* what, uint64_t* sound) {
            ++g_toneCalls;
            const std::string file = what->file ? what->file : "#" + std::to_string(what->file_id);
            uint32_t          sounds = 0, loops = 0;
            for (const auto& [number, tone] : g_tones)
                if (what->channel != 2 || tone.channel != 2 || tone.leaving) ++sounds, loops += tone.flags;
            if (what->struct_size != sizeof *what || file == "absent.ogg" || sounds >= 32 || (what->flags && loops >= 8)) return 0;
            if (what->channel == 2)
                for (auto& [number, tone] : g_tones) tone.leaving |= tone.channel == 2;
            g_tones[*sound = ++g_lastTone] = { file, what->channel, what->flags, what->volume, what->fade_in };
            return 1;
        },
        [](uint64_t sound, float fade) {
            ++g_toneCalls;
            const auto found = g_tones.find(sound);
            if (found == g_tones.end()) return 0;
            if (fade > 0) return found->second.leaving = true, 1;
            g_tones.erase(found), g_tonesOver.push_back(sound);
            return 1;
        },
        [](uint64_t sound) { return ++g_toneCalls, g_tones.contains(sound) && !g_tones[sound].leaving ? 1 : 0; },
        [](uint64_t sound, float volume) { return ++g_toneCalls, g_tones.contains(sound) ? (g_tones[sound].volume = volume, 1) : 0; },
        [](void (*fn)(uint64_t)) { return ++g_toneEndSets, g_noToneEnds ? 0 : (g_toneEnded = fn, 1); },
    };

    /// Those that match are silent: over.
    void Silence(std::function<bool(const HeldTone&)> which)
    {
        std::erase_if(g_tones, [&](const auto& one) { return which(one.second) && (g_tonesOver.push_back(one.first), true); });
    }
    /// The start of a frame, then the DLL's own work.
    void ToneFrame()
    {
        for (const uint64_t sound : std::exchange(g_tonesOver, {}))
            if (g_toneEnded) ByClient([&] { g_toneEnded(sound); });
        g_frame();
    }

    void __cdecl OnToneEnded(void* user, WXL_HeldSound sound)
    {
        auto& heard = *static_cast<WidgetHeard*>(user);
        g_told.push_back(heard.name + std::to_string(sound) + (g_taint ? g_taint : ""));
        if (heard.with) heard.with(sound);
    }

    void HeldSoundsServed()
    {
        Serve("sound", g_soundApi);
        for (const char* name : { "served-a", "served-b", "served-c", "served-d", "served-e", "served-f" }) StageServed(name);
        CHECK(g_start(&g_api) == 1 && !Logged("host: no wxl.held-sounds"));
        const auto* const found = Found<WXL_HeldSoundsApi>(WXL_HELD_SOUNDS_API_NAME);
        CHECK(found && found->structSize == sizeof *found && found->apiVersion == 1);
        if (!found) return;
        const WXL_HeldSoundsApi& api = *found;
        g_stage(1);
        g_stage(2);
        BuildInterface(1, { "SHOW" }, kGlueToc);
        CHECK(g_toneCalls + g_toneEndSets == 0);
        const auto ask = [&](const char* who, auto&& call) {
            int said = -1;
            CHECK(As(who, [&] { said = call(); }));
            return said;
        };
        // The number, or 0 when it was refused as it should be.
        const auto play = [&](const char* who, uint32_t channel = 1, uint32_t flags = 0, const char* file = "a.ogg") {
            const WXL_SoundPlay what  = { sizeof what, 0, file, channel, flags, 1, 0 };
            WXL_HeldSound       sound = 77;
            const int           said  = ask(who, [&] { return api.Play(&what, &sound); });
            CHECK(said == (sound ? WXL_OK : WXL_E_DENIED) && sound != 77);
            return sound;
        };
        const auto stop = [&](const char* who, uint64_t sound, float fade = 0) { return ask(who, [&] { return api.Stop(sound, fade); }); };
        const auto playing = [&](const char* who, uint64_t sound) { return ask(who, [&] { return api.Playing(sound); }); };
        const auto kill    = [&](const char* who) {
            CHECK(!As(who, [] { *g_absent = 1; }));
            return LineWith(std::string("extensions: '") + who + "' is disabled");
        };

        // ---- the ends are not taken: nothing starts ----
        g_noToneEnds = true;
        CHECK(!play("served-a") && g_toneCalls == 0);
        g_noToneEnds = false;

        // ---- every number goes over, and each has its own ----
        WXL_SoundPlay what  = { sizeof what, 0, "Sound\\wind.ogg", 3, WXL_SOUND_PLAY_LOOP, 0.5f, 2 };
        WXL_HeldSound wind  = 0;
        CHECK(ask("served-a", [&] { return api.Play(&what, &wind); }) == WXL_OK && wind && g_toneEnded);
        CHECK(g_tones[wind].file == "Sound\\wind.ogg" && g_tones[wind].channel == 3 && g_tones[wind].flags == 1 &&
              g_tones[wind].volume == 0.5f && g_tones[wind].fadeIn == 2);
        WXL_HeldSound numbered = 0;
        const WXL_SoundPlay byNumber = { sizeof byNumber, 567, nullptr, 0, 0, 1, 0 };
        CHECK(ask("served-a", [&] { return api.Play(&byNumber, &numbered); }) == WXL_OK && g_tones[numbered].file == "#567");
        // Digits are a path: they go over as they are.
        const uint64_t digits = play("served-a", 1, 0, "568");
        CHECK(digits && g_tones[digits].file == "568" && stop("served-a", digits) == WXL_OK);
        ToneFrame(); // its end is told while nobody hears
        CHECK(playing("served-a", wind) == 1 && playing("served-b", wind) == 0 && stop("served-b", wind) == WXL_E_DENIED &&
              ask("served-b", [&] { return api.SetVolume(wind, 1); }) == WXL_E_DENIED && g_tones[wind].volume == 0.5f);
        CHECK(ask("served-a", [&] { return api.SetVolume(wind, 0.25f); }) == WXL_OK && g_tones[wind].volume == 0.25f);

        // ---- what is wrong never reaches the client ----
        {
            const int   calls = g_toneCalls;
            const float nan   = std::nanf(""), inf = HUGE_VALF;
            const auto  wrong = [&](auto&& change) {
                WXL_SoundPlay one   = what;
                WXL_HeldSound sound = 77;
                change(one);
                return ask("served-a", [&] { return api.Play(&one, &sound); }) == WXL_E_INVALID_ARGUMENT && !sound;
            };
            const std::string longest(259, 'x'), longer(260, 'x');
            CHECK(wrong([](auto& w) { w.structSize -= 1; }) && wrong([](auto& w) { w.channel = 4; }) &&
                  wrong([](auto& w) { w.flags = 3; }) && wrong([&](auto& w) { w.volume = nan; }) &&
                  wrong([&](auto& w) { w.fadeIn = inf; }) && wrong([](auto& w) { w.file = nullptr; }) &&
                  wrong([](auto& w) { w.file = "", w.fileId = 5; }) && wrong([&](auto& w) { w.file = longer.c_str(); }));
            CHECK(ask("served-a", [&] { return api.Play(nullptr, &wind); }) == WXL_E_INVALID_ARGUMENT &&
                  ask("served-a", [&] { return api.Play(&what, nullptr); }) == WXL_E_INVALID_ARGUMENT &&
                  ask("served-a", [&] { return api.Stop(wind, nan); }) == WXL_E_INVALID_ARGUMENT &&
                  ask("served-a", [&] { return api.SetVolume(wind, inf); }) == WXL_E_INVALID_ARGUMENT &&
                  ask("served-a", [&] { return api.OnEnded(nullptr, nullptr); }) == WXL_E_INVALID_ARGUMENT);
            CHECK(OnThread([&] {
                WXL_HeldSound sound = 77;
                CHECK(api.Play(&what, &sound) == WXL_E_DENIED && !sound && api.Stop(wind, 0) == WXL_E_DENIED && !api.Playing(wind) &&
                      api.SetVolume(wind, 1) == WXL_E_DENIED && api.OnEnded(&OnToneEnded, nullptr) == WXL_E_DENIED);
            }));
            CHECK(!As("served-f", [&] {
                what.file = reinterpret_cast<const char*>(uintptr_t(16));
                WXL_HeldSound sound = 0;
                api.Play(&what, &sound);
            }));
            CHECK(g_toneCalls == calls && play("served-a", 1, 0, longest.c_str()) && !play("served-a", 1, 0, "absent.ogg"));
        }

        // ---- the ends: each to its own, whatever ended it, one that plays the next ----
        WidgetHeard a{ { "a", nullptr }, nullptr }, second{ { "A", nullptr }, nullptr }, b{ { "b", nullptr }, nullptr };
        CHECK(ask("served-a", [&] { return api.OnEnded(&OnToneEnded, &a); }) == WXL_OK &&
              ask("served-a", [&] { return api.OnEnded(&OnToneEnded, &second); }) == WXL_OK &&
              ask("served-b", [&] { return api.OnEnded(&OnToneEnded, &b); }) == WXL_OK && g_toneEndSets == 2);
        const uint64_t mine = play("served-b"), quiet = play("served-c");
        CHECK(mine && quiet && stop("served-a", wind, 1) == WXL_OK && !playing("served-a", wind) && stop("served-b", mine) == WXL_OK &&
              Told().empty());
        Silence([](const HeldTone& tone) { return tone.leaving || tone.file == "#567"; });
        uint64_t next = 0;
        a.with = [&](uint64_t sound) {
            const WXL_SoundPlay again = { sizeof again, 0, "next.ogg", 1, 0, 1, 0 };
            if (sound == wind) CHECK(api.Play(&again, &next) == WXL_OK && !api.Playing(wind));
            if (sound == numbered) g_taint = "Addon", Error(nullptr, "from the end");
        };
        CHECK(stop("served-c", quiet) == WXL_OK);
        ToneFrame();
        const auto text = [](const char* who, uint64_t sound) { return who + std::to_string(sound); };
        CHECK(Told() == All(text("b", mine), text("a", wind), text("A", wind), text("a", numbered), text("A", numbered)) &&
              g_tones.contains(next) && !g_taint);
        CHECK(Logged("WXL_HeldSoundsApi::OnEnded: 'served-a' let a script error out: Test.lua:7: from the end"));
        a.with = nullptr;
        CHECK(stop("served-a", wind) == WXL_E_DENIED && ask("served-a", [&] { return api.SetVolume(wind, 1); }) == WXL_E_DENIED);
        ToneFrame();
        CHECK(Told().empty());

        // ---- one music for all: the last one ----
        const uint64_t song = play("served-a", 2), other = play("served-b", 2, 1);
        CHECK(song && other && !playing("served-a", song) && playing("served-b", other));
        {
            // The number of the one replaced does nothing, to either of them, and the client is not asked.
            const int calls = g_toneCalls;
            CHECK(stop("served-a", song) == WXL_E_DENIED && stop("served-a", song, 3) == WXL_E_DENIED &&
                  stop("served-a", other) == WXL_E_DENIED && ask("served-a", [&] { return api.SetVolume(song, 0.1f); }) == WXL_E_DENIED &&
                  g_toneCalls == calls);
            CHECK(g_tones.contains(song) && g_tones[song].leaving && g_tones[song].volume == 1 && !g_tones[other].leaving);
            ToneFrame();
            CHECK(Told().empty()); // it is told once silent
        }
        Silence([](const HeldTone& tone) { return tone.leaving; });
        ToneFrame();
        CHECK(Told() == All(text("a", song), text("A", song)));

        // One that fades out by itself is no more the music: it is not replaced, and its number stays good.
        {
            const uint64_t fading = play("served-a", 2);
            CHECK(fading && stop("served-a", fading, 5) == WXL_OK && play("served-b", 2) && g_tones[fading].leaving &&
                  ask("served-a", [&] { return api.SetVolume(fading, 0.5f); }) == WXL_OK && stop("served-a", fading) == WXL_OK &&
                  !g_tones.contains(fading));
        }

        // ---- the places: half for one, the last ones for those that hold none ----
        Silence([](const HeldTone&) { return true; });
        ToneFrame();
        Told();
        // One stopped at once leaves its place at once, one that fades out does not; the end is told as always.
        {
            uint64_t loops[4] = {};
            for (uint64_t& one : loops) one = play("served-c", 1, 1);
            CHECK(loops[3] && stop("served-c", loops[0], 2) == WXL_OK && !play("served-c", 1, 1));
            CHECK(stop("served-c", loops[0]) == WXL_OK && play("served-c", 1, 1) && !play("served-c", 1, 1));
            CHECK(stop("served-c", loops[1], -1) == WXL_OK && play("served-c", 1, 1) && g_tones.size() == 4);
            // With the 16 of one, too.
            uint64_t last = 0;
            for (int i = 0; i < 12; ++i) last = play("served-c");
            CHECK(last && !play("served-c") && stop("served-c", last) == WXL_OK && play("served-c") && !play("served-c"));
            Silence([](const HeldTone&) { return true; });
            ToneFrame();
        }
        const auto many = [&](const char* who, int count, uint32_t channel, uint32_t flags) {
            int held = 0;
            for (int i = 0; i < count; ++i) held += play(who, channel, flags) != 0;
            return held;
        };
        CHECK(many("served-a", 20, 1, 1) == 4 &&
              Count("sounds: 'served-a' holds 4 sounds, 4 of them loops, of 4 and 4 held by all: no place for one more") == 1);
        // The music it takes the place of is not counted, but only for a music.
        CHECK(play("served-a", 2) && many("served-a", 20, 1, 0) == 11 && play("served-a", 2) && !play("served-a", 1));
        Silence([](const HeldTone& tone) { return tone.leaving; });
        CHECK(many("served-b", 9, 1, 1) == 2 && many("served-c", 2, 1, 1) == 1 && many("served-d", 2, 1, 1) == 1 &&
              !play("served-e", 1, 1));
        ToneFrame();
        CHECK(many("served-b", 20, 1, 0) == 8 && g_tones.size() == 28 && many("served-e", 2, 1, 0) == 1 &&
              Count("no place for one more") == 5);
        // The interface that closes frees them all, before they are told.
        for (const auto& [number, tone] : g_tones) g_tonesOver.push_back(number);
        g_tones.clear();
        Told();
        // What is started while the ends of the old widgets are told is of the new one: it has its place.
        const auto* const script = Found<WXL_ScriptApi>(WXL_SCRIPT_API_NAME);
        WidgetHeard       d{ { "d", nullptr }, nullptr };
        int               begun = 0;
        d.with                  = [&](uint64_t) {
            const WXL_SoundPlay early = { sizeof early, 0, "early.ogg", 1, WXL_SOUND_PLAY_LOOP, 1, 0 };
            WXL_HeldSound       sound = 0;
            while (begun < 9 && api.Play(&early, &sound) == WXL_OK) ++begun;
        };
        CHECK(ask("served-d", [&] { return script->OnWidgetEnd(&OnWidgetTold, &d); }) == WXL_OK);
        const uint64_t frame = MakeWidget("", "Frame");
        Frames(1);
        EndWidget(frame);
        BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc");
        CHECK(begun == 4 && Told() == All("d" + std::to_string(frame)) && many("served-d", 1, 1, 1) == 0);
        Silence([](const HeldTone& tone) { return tone.file == "early.ogg"; });
        CHECK(many("served-a", 20, 1, 0) == 16);
        ToneFrame();
        CHECK(Told().size() == 16 * 2 + 10 && g_tones.size() == 16);

        // ---- the end of an extension: its sounds stop at the next frame, nobody is told ----
        const uint64_t stays = play("served-b");
        CHECK(Has(kill("served-a"), "16 held sounds") && g_tones.size() == 17);
        ToneFrame();
        CHECK(g_tones.size() == 1 && g_tones.contains(stays));
        ToneFrame();
        CHECK(Told().empty() && many("served-b", 20, 1, 0) == 15);
        // Inside its own notice: the rest of its functions are not called.
        b.with = [](uint64_t) { *g_absent = 1; };
        CHECK(stop("served-b", stays) == WXL_OK);
        const uint64_t late = play("served-c");
        ToneFrame();
        CHECK(Told() == All(text("b", stays)) && Has(LineWith("extensions: 'served-b' is disabled"), "15 held sounds") &&
              g_tones.size() == 1);

        g_stage(3);
        CHECK(!g_toneEnded);
        PoisonTables();
        WXL_HeldSound sound = 77;
        CHECK(api.Play(&byNumber, &sound) == WXL_E_DENIED && !sound && api.Stop(late, 0) == WXL_E_DENIED && !api.Playing(late) &&
              api.OnEnded(&OnToneEnded, &b) == WXL_E_DENIED);
        g_stop();
        CHECK(g_trapped == 0 && g_wrongUses == 0 && FreeLibrary(g_dll));
    }

    /// A client without the table, or with one that ends before its last function: no service, one line that is no warning.
    void HeldSoundsNone(bool shorter)
    {
        if (shorter) Serve("sound", g_soundApi), g_soundApi.struct_size = offsetof(ext_sound_api, set_ended);
        StageServed("served-a");
        CHECK(g_start(&g_api) == 1 && !Found<WXL_HeldSoundsApi>(WXL_HELD_SOUNDS_API_NAME));
        CHECK(Count("host: no wxl.held-sounds: the client lacks the \"sound\" table") == 1);
        g_stage(1);
        g_stage(2);
        BuildInterface(1, { "SHOW" }, kGlueToc);
        Frames(2);
        g_stage(3);
        PoisonTables();
        g_stop();
        CHECK(g_toneCalls + g_toneEndSets == 0 && g_trapped == 0 && FreeLibrary(g_dll));
    }
}
