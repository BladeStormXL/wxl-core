// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.held-sounds service over a 64-bit client's "sound" table: the client holds so many sounds for everybody and tells the end of
// each to one function; the host knows whose each one is.
//
// The places. The client counts for all, and the host for each: at most half of them for one, and the last ones for those that hold none,
// so that one or two extensions do not leave the others without a sound. A music takes the place of the one before, so the one it
// replaces is not counted. The interface that closes ends every sound: they are told at the next frame, but take no place in the meantime.
//
// The ends. Those of an extension that ended are asked of the client from the frame, since it can end inside a call the client is
// in. Its sounds stay noted until the client tells their end, which nobody hears.

#include "host/Bridges.hpp"

#include "common/Log.hpp"
#include "host/ClientTables.hpp"
#include "host/Listeners.hpp"
#include "runtime/Owners.hpp"
#include "runtime/extensions/Services.hpp"
#include "runtime/script/Interface.hpp"
#include "wxl/abi/HeldSounds.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <map>
#include <set>
#include <vector>

namespace
{
    namespace client = wxl::host::client;
    namespace cs     = wxl::host::client::sounds;
    namespace owners = wxl::runtime::owners;

    static_assert(cs::kMaster == WXL_SOUND_CHANNEL_MASTER && cs::kEffects == WXL_SOUND_CHANNEL_EFFECTS &&
                  cs::kMusic == WXL_SOUND_CHANNEL_MUSIC && cs::kAmbience == WXL_SOUND_CHANNEL_AMBIENCE && cs::kLoop == WXL_SOUND_PLAY_LOOP);
    static_assert(cs::kMost == 2 * WXL_HELD_SOUNDS_OWN && cs::kLoopsMost == 2 * WXL_HELD_SOUND_LOOPS_OWN);

    /// The places only one that holds none takes.
    constexpr uint32_t kLast = 4, kLoopsLast = 2;

    using EndedFn = void(__cdecl*)(void* user, WXL_HeldSound sound);

    struct Held
    {
        owners::Id owner;
        bool       loop;
        bool       music;    ///< the one that has the place
        bool       replaced; ///< another music took it: it fades out, and its number does nothing any more
        bool       over;     ///< the interface closed: it takes no place
        bool       ended;    ///< its extension did
    };

    bool                          g_serving = false, g_endedSet = false;
    std::map<uint64_t, Held>      g_held; ///< by the client's numbers, until it tells the end
    wxl::host::Listeners<EndedFn> g_listeners;
    std::set<owners::Id>          g_told;         ///< those the log has said hold their most
    bool                          g_stop = false; ///< whether some are to be stopped

    bool May(const char* what)
    {
        const char* const why = wxl::runtime::iface::Refusal();
        if (!why) return g_serving && owners::Running(owners::Current());
        WLOG_WARN("sounds: %s called by '%s' %s: refused", what, owners::Name(owners::Current()), why);
        return false;
    }

    /// The caller's sound; null for one that is over, that another music replaced, or another's.
    Held* Own(uint64_t sound)
    {
        const auto found = g_held.find(sound);
        if (found == g_held.end()) return nullptr;
        Held& held = found->second;
        return held.owner != owners::Current() || held.ended || held.replaced ? nullptr : &held;
    }

    void OnClientEnded(uint64_t sound)
    {
        const auto found = g_held.find(sound);
        if (found == g_held.end()) return;
        const Held held = found->second;
        g_held.erase(found);
        if (g_serving && !held.ended)
            g_listeners.EachOf(held.owner, "WXL_HeldSoundsApi::OnEnded", [sound](EndedFn fn, void* user) { fn(user, sound); });
    }

    /// Whether the caller may hold one more.
    bool HasPlace(bool loop, bool music)
    {
        const owners::Id owner = owners::Current();
        uint32_t         own = 0, all = 0, ownLoops = 0, allLoops = 0;
        for (const auto& [sound, held] : g_held)
        {
            if (held.over || (music && held.music)) continue;
            ++all, allLoops += held.loop;
            if (held.owner == owner) ++own, ownLoops += held.loop;
        }
        const auto free = [](uint32_t mine, uint32_t of, uint32_t most, uint32_t last)
        { return mine ? mine < most / 2 && of < most - last : of < most; };
        if (free(own, all, cs::kMost, kLast) && (!loop || free(ownLoops, allLoops, cs::kLoopsMost, kLoopsLast))) return true;
        if (g_told.insert(owner).second)
            WLOG_WARN("sounds: '%s' holds %u sounds, %u of them loops, of %u and %u held by all: no place for one more",
                      owners::Name(owner), own, ownLoops, all, allLoops);
        return false;
    }

    int __cdecl Play(const WXL_SoundPlay* what, WXL_HeldSound* sound)
    {
        if (!what || !sound) return WXL_E_INVALID_ARGUMENT;
        *sound = 0;
        if (what->structSize < offsetof(WXL_SoundPlay, fadeIn) + sizeof what->fadeIn) return WXL_E_INVALID_ARGUMENT;
        // Read here, before the client is entered: a bad pointer is the extension's own fault.
        const WXL_SoundPlay asked = *what;
        char                file[cs::kFileSize];
        if (asked.file)
        {
            const size_t length = strnlen(asked.file, sizeof file);
            if (!length || length == sizeof file) return WXL_E_INVALID_ARGUMENT;
            std::memcpy(file, asked.file, length);
            file[length] = '\0';
        }
        else if (!asked.fileId) return WXL_E_INVALID_ARGUMENT;
        if (asked.channel > cs::kAmbience || (asked.flags & ~cs::kLoop) || !std::isfinite(asked.volume) || !std::isfinite(asked.fadeIn))
            return WXL_E_INVALID_ARGUMENT;
        if (!May("Play")) return WXL_E_DENIED;
        const bool loop = (asked.flags & cs::kLoop) != 0, music = asked.channel == cs::kMusic;
        if (!HasPlace(loop, music)) return WXL_E_DENIED;
        // No sound is started whose end would not be told: its place would never be free again.
        if (!g_endedSet && !(g_endedSet = cs::SetEnded(&OnClientEnded) != 0)) return WXL_E_DENIED;

        const ext_sound given{ sizeof given, asked.fileId, asked.file ? file : nullptr, asked.channel, asked.flags,
                                       asked.volume, asked.fadeIn };
        uint64_t                number = 0;
        if (!cs::Play(&given, &number)) return WXL_E_DENIED;
        if (music)
            for (auto& [other, held] : g_held)
                if (held.music) held.music = false, held.replaced = true;
        g_held[number] = Held{ owners::Current(), loop, music, false, false, false };
        *sound         = number;
        return WXL_OK;
    }

    int __cdecl Stop(WXL_HeldSound sound, float fade)
    {
        if (!std::isfinite(fade)) return WXL_E_INVALID_ARGUMENT;
        if (!May("Stop")) return WXL_E_DENIED;
        Held* const held = Own(sound);
        if (!held || !cs::Stop(sound, fade)) return WXL_E_DENIED;
        if (fade <= 0) held->over = true; // the client has freed its place, and tells the end at the next frame
        held->music = false;              // it leaves its place
        return WXL_OK;
    }

    int __cdecl Playing(WXL_HeldSound sound)
    {
        return wxl::runtime::iface::IsMainThread() && Own(sound) && cs::Playing(sound) ? 1 : 0;
    }

    int __cdecl SetVolume(WXL_HeldSound sound, float volume)
    {
        if (!std::isfinite(volume)) return WXL_E_INVALID_ARGUMENT;
        return May("SetVolume") && Own(sound) && cs::SetVolume(sound, volume) ? WXL_OK : WXL_E_DENIED;
    }

    int __cdecl OnEnded(EndedFn fn, void* user)
    {
        if (!fn) return WXL_E_INVALID_ARGUMENT;
        if (!May("OnEnded")) return WXL_E_DENIED;
        g_listeners.Add(owners::Current(), fn, user);
        return WXL_OK;
    }

    /// The extension is over: the note alone.
    uint32_t DropHeld(owners::Id owner)
    {
        uint32_t count = 0;
        for (auto& [sound, held] : g_held)
            if (held.owner == owner && !held.ended) held.ended = true, ++count;
        g_stop |= count != 0;
        return count;
    }

    const WXL_HeldSoundsApi g_api = {
        sizeof(WXL_HeldSoundsApi), WXL_HELD_SOUNDS_API_VERSION, &Play, &Stop, &Playing, &SetVolume, &OnEnded,
    };
}

namespace wxl::host
{
    bool PublishSounds()
    {
        if (!client::g_sound) return false;
        g_serving = true;
        owners::OnDisable("held sounds", &DropHeld);
        owners::OnDisable("sound listeners", [](owners::Id owner) { return g_listeners.Drop(owner); });
        runtime::extensions::PublishInterface(WXL_HELD_SOUNDS_API_NAME, WXL_HELD_SOUNDS_API_VERSION,
                                              const_cast<WXL_HeldSoundsApi*>(&g_api));
        return true;
    }

    void SoundsInterfaceBegins()
    {
        for (auto& [sound, held] : g_held) held.over = true;
    }

    void SoundsFrame()
    {
        if (!g_stop) return;
        g_stop = false;
        std::vector<uint64_t> ended;
        for (const auto& [sound, held] : g_held)
            if (held.ended) ended.push_back(sound);
        for (const uint64_t sound : ended) cs::Stop(sound, 0);
    }

    void WithdrawSounds()
    {
        if (!g_serving) return;
        g_serving = false;
        SoundsFrame(); // the others stop with this DLL
        if (g_endedSet) cs::SetEnded(nullptr);
        g_endedSet = false;
        g_listeners.Clear();
        g_held.clear();
        g_told.clear();
    }
}
