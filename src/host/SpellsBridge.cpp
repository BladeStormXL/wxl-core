// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.spells service over a 64-bit client's "spells" table: the client has one list of tools, one switch for the replacements,
// one policy and one function; the host has several extensions share them.
//
// The host keeps what each extension asks, and gives the client all of it together. Scripts run inside the calls for the tools and
// the replacements, and may lead back here or end an extension: so what is asked, and what the client has, are written down before
// the call and put back when the client refuses, which it does before any script runs.
//
// An extension can end inside a call the client is in, where nothing is to be asked of it. So its end only takes its requests off
// the lists, and the frame brings the client to what is left. A fight can refuse that for the replacements: the frame asks again.

#include "host/Bridges.hpp"

#include "common/Log.hpp"
#include "host/ClientTables.hpp"
#include "host/Listeners.hpp"
#include "runtime/Owners.hpp"
#include "runtime/extensions/Services.hpp"
#include "runtime/script/Interface.hpp"
#include "wxl/abi/Spells.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace
{
    namespace client = wxl::host::client;
    namespace cs     = wxl::host::client::spells;
    namespace owners = wxl::runtime::owners;

    static_assert(cs::kKeepAsked == WXL_ATTACK_KEEP_ASKED && cs::kShootMoving == WXL_ATTACK_SHOOT_MOVING &&
                  cs::kShotsFirst == WXL_ATTACK_SHOTS_FIRST);
    static_assert(cs::kToolsMost == WXL_SPELL_MAX_TOOLS && cs::kTextRoom == WXL_SPELL_TEXT);

    using ReplacementsFn = void(__cdecl*)(void* user);
    using Tools          = std::vector<uint32_t>;

    /// What one extension asks; none of it, and it is not on the list.
    struct Asked
    {
        Tools    tools;
        bool     replacements = false;
        uint32_t attack       = 0;

        bool None() const { return tools.empty() && !replacements && !attack; }
    };

    bool                                 g_serving = false;
    std::map<owners::Id, Asked>          g_asked;
    wxl::host::Listeners<ReplacementsFn> g_listeners;

    // What the client has.
    Tools    g_tools;
    bool     g_replacements = false, g_listenerSet = false;
    uint32_t g_attack = 0;

    /// Whether the caller may go on: the main thread, an extension that runs.
    bool May(const char* what)
    {
        const char* const why = wxl::runtime::iface::Refusal();
        if (!why) return g_serving && owners::Running(owners::Current());
        WLOG_WARN("spells: %s called by '%s' %s: refused", what, owners::Name(owners::Current()), why);
        return false;
    }

    /// All the tools asked, each once.
    Tools AllTools()
    {
        std::set<uint32_t> all;
        for (const auto& [owner, asked] : g_asked) all.insert(asked.tools.begin(), asked.tools.end());
        return Tools(all.begin(), all.end());
    }
    bool AnyReplacements()
    {
        return std::any_of(g_asked.begin(), g_asked.end(), [](const auto& one) { return one.second.replacements; });
    }
    uint32_t AllAttack()
    {
        uint32_t flags = 0;
        for (const auto& [owner, asked] : g_asked) flags |= asked.attack;
        return flags;
    }

    // Each brings the client to what is asked now; false when it refuses, and it has then what it had.
    bool SyncTools()
    {
        const Tools wanted = AllTools();
        if (wanted == g_tools) return true;
        const Tools before = std::exchange(g_tools, wanted);
        if (cs::SetHeldTools(wanted.data(), static_cast<uint32_t>(wanted.size()))) return true;
        g_tools = before;
        return false;
    }
    bool SyncReplacements()
    {
        const bool wanted = AnyReplacements();
        if (wanted == g_replacements) return true;
        g_replacements = wanted;
        if (cs::SetReplacements(wanted ? 1 : 0)) return true;
        g_replacements = !wanted;
        return false;
    }
    bool SyncAttack()
    {
        const uint32_t wanted = AllAttack();
        if (wanted != g_attack && !cs::SetAttackPolicy(wanted)) return false;
        g_attack = wanted;
        return true;
    }

    void OnClientChange()
    {
        if (g_serving) g_listeners.Each("WXL_SpellsApi::OnReplacements", [](ReplacementsFn fn, void* user) { fn(user); });
    }

    void Sync()
    {
        SyncTools();
        SyncReplacements();
        SyncAttack();
        if (g_listeners.Any() != g_listenerSet && cs::SetReplacementsChanged(g_listenerSet ? nullptr : &OnClientChange)) g_listenerSet = !g_listenerSet;
    }

    /// Has `owner` ask for `value` in one member, and `sync` tell the client; put back when that refuses.
    template <class T>
    bool Ask(owners::Id owner, T Asked::*member, T value, bool (*sync)())
    {
        std::swap(g_asked[owner].*member, value);
        const bool taken = sync();
        const auto entry = g_asked.find(owner); // a script inside may have ended it
        if (entry == g_asked.end()) return taken;
        if (!taken) entry->second.*member = std::move(value);
        if (entry->second.None()) g_asked.erase(entry);
        return taken;
    }

    uint32_t __cdecl Description(uint32_t spell, char* out, uint32_t size)
    {
        if (!out || !size) return 0;
        *out = 0;
        if (!May("Description")) return 0;
        char           text[cs::kTextRoom];
        const uint32_t length = (std::min)(cs::Description(spell, text, (std::min)(size, cs::kTextRoom)), (std::min)(size, cs::kTextRoom) - 1);
        std::memcpy(out, text, length);
        out[length] = 0;
        return length;
    }

    int __cdecl SetHeldTools(const uint32_t* categories, uint32_t count)
    {
        if ((count && !categories) || count > cs::kToolsMost) return WXL_E_INVALID_ARGUMENT;
        if (!May("SetHeldTools")) return WXL_E_DENIED;
        const owners::Id owner = owners::Current();
        Tools            own(categories, categories + count);
        std::set<uint32_t> all(own.begin(), own.end());
        for (const auto& [other, asked] : g_asked)
            if (other != owner) all.insert(asked.tools.begin(), asked.tools.end());
        if (all.size() > cs::kToolsMost) return WXL_E_DENIED;
        return Ask(owner, &Asked::tools, std::move(own), &SyncTools) ? WXL_OK : WXL_E_INVALID_ARGUMENT;
    }

    int __cdecl SetReplacements(int on)
    {
        if (!May("SetReplacements")) return WXL_E_DENIED;
        return Ask(owners::Current(), &Asked::replacements, on != 0, &SyncReplacements) ? WXL_OK : WXL_E_DENIED;
    }

    uint32_t __cdecl Replacement(uint32_t spell) { return May("Replacement") ? cs::Replacement(spell) : 0; }

    int __cdecl OnReplacements(ReplacementsFn fn, void* user)
    {
        if (!fn) return WXL_E_INVALID_ARGUMENT;
        if (!May("OnReplacements")) return WXL_E_DENIED;
        g_listeners.Add(owners::Current(), fn, user);
        Sync();
        return WXL_OK;
    }

    int __cdecl SetAttackPolicy(uint32_t flags)
    {
        if (flags & ~(cs::kKeepAsked | cs::kShootMoving | cs::kShotsFirst)) return WXL_E_INVALID_ARGUMENT;
        if (!May("SetAttackPolicy")) return WXL_E_DENIED;
        // On the main thread the client refuses only a flag it does not know: one the caller just added, for the others were taken.
        return Ask(owners::Current(), &Asked::attack, flags, &SyncAttack) ? WXL_OK : WXL_E_UNSUPPORTED;
    }

    const WXL_SpellsApi g_api = { sizeof(WXL_SpellsApi), WXL_SPELLS_API_VERSION, &Description, &SetHeldTools, &SetReplacements, &Replacement,
                                  &OnReplacements, &SetAttackPolicy };
}

namespace wxl::host
{
    bool PublishSpells()
    {
        if (!client::g_spells) return false;
        g_serving = true;
        owners::OnDisable("spell requests", [](owners::Id owner) { return static_cast<uint32_t>(g_asked.erase(owner)); });
        owners::OnDisable("spell listeners", [](owners::Id owner) { return g_listeners.Drop(owner); });
        runtime::extensions::PublishInterface(WXL_SPELLS_API_NAME, WXL_SPELLS_API_VERSION, const_cast<WXL_SpellsApi*>(&g_api));
        return true;
    }

    void SpellsFrame()
    {
        if (g_serving) Sync();
    }

    void WithdrawSpells()
    {
        if (!g_serving) return;
        g_listeners.Clear();
        g_asked.clear();
        Sync();
        g_serving = false;
    }
}
