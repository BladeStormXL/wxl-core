// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.given-spells service over the last functions of a 64-bit client's "rows" table: the client has one giver, which it calls once
// when it has read its tables; the host has several extensions share it, one after the other.
//
// The structs of the SDK are the client's, member for member: an array of an extension goes to the client as it is. So is the moment:
// whether it is too late is the client's to say, at each OnGive.
//
// There is no script state yet when the client calls: the listeners are then told under the owners' guard alone.

#include "host/Bridges.hpp"

#include "common/Log.hpp"
#include "host/ClientTables.hpp"
#include "host/Listeners.hpp"
#include "runtime/Owners.hpp"
#include "runtime/extensions/Services.hpp"
#include "runtime/script/Interface.hpp"
#include "wxl/abi/GivenSpells.h"

#include <cstddef>
#include <type_traits>

namespace
{
    namespace cr     = wxl::host::client::rows;
    namespace owners = wxl::runtime::owners;

    // ---- the two structs of the SDK are the client's ----

    /// A member in the SDK's struct and in the client's.
    struct Member
    {
        size_t place, size, clientPlace;
        bool   sameType;
    };
    /// Whether the members, in the order of the struct, are the client's, and all of them: each starts where the one before ends.
    template <size_t N>
    constexpr bool Same(const Member (&members)[N], size_t size, size_t clientSize)
    {
        size_t end = 0;
        for (const Member& one : members)
        {
            if (one.place != end || one.clientPlace != end || !one.sameType) return false;
            end += one.size;
        }
        return end == size && end == clientSize;
    }

#define EFFECT(own, its)                                                                                                            \
    Member { offsetof(WXL_GivenSpellEffect, own), sizeof(WXL_GivenSpellEffect::own), offsetof(ext_spell_effect, its),               \
             std::is_same_v<decltype(WXL_GivenSpellEffect::own), decltype(ext_spell_effect::its)> }
#define SPELL(own, its)                                                                                                             \
    Member { offsetof(WXL_GivenSpell, own), sizeof(WXL_GivenSpell::own), offsetof(ext_spell, its),                                  \
             std::is_same_v<decltype(WXL_GivenSpell::own), decltype(ext_spell::its)> }

    constexpr Member kEffect[] = {
        EFFECT(structSize, struct_size), EFFECT(index, index), EFFECT(has, has), EFFECT(effect, effect), EFFECT(aura, aura),
        EFFECT(basePoints, base_points), EFFECT(dieSides, die_sides), EFFECT(pointsPerLevel, points_per_level),
        EFFECT(pointsPerCombo, points_per_combo), EFFECT(bonusCoefficient, bonus_coefficient), EFFECT(targetA, target_a),
        EFFECT(targetB, target_b), EFFECT(radius, radius), EFFECT(radiusPerLevel, radius_per_level),
        EFFECT(radiusMost, radius_most), EFFECT(chainTargets, chain_targets), EFFECT(chainAmplitude, chain_amplitude),
        EFFECT(auraPeriod, aura_period), EFFECT(amplitude, amplitude), EFFECT(mechanic, mechanic), EFFECT(miscValue, misc_value),
        EFFECT(miscValueB, misc_value_b), EFFECT(item, item), EFFECT(triggerSpell, trigger_spell), EFFECT(classMask, class_mask),
    };
    constexpr Member kSpell[] = {
        SPELL(structSize, struct_size), SPELL(id, id), SPELL(name, name), SPELL(subtext, subtext),
        SPELL(description, description), SPELL(auraDescription, aura_description),
        Member { offsetof(WXL_GivenSpell, effects), sizeof(WXL_GivenSpell::effects), offsetof(ext_spell, effects),
                 std::is_same_v<decltype(WXL_GivenSpell::effects), const WXL_GivenSpellEffect*> },
        SPELL(effectCount, effect_count), SPELL(has, has), SPELL(schoolMask, school_mask), SPELL(category, category),
        SPELL(dispelType, dispel_type), SPELL(mechanic, mechanic), SPELL(defenseType, defense_type),
        SPELL(preventionType, prevention_type), SPELL(attributes, attributes), SPELL(classSet, class_set),
        SPELL(classMask, class_mask), SPELL(difficulty, difficulty), SPELL(castTime, cast_time),
        SPELL(castTimePerLevel, cast_time_per_level), SPELL(castTimeLeast, cast_time_least), SPELL(duration, duration),
        SPELL(durationPerLevel, duration_per_level), SPELL(durationMost, duration_most), SPELL(recoveryTime, recovery_time),
        SPELL(categoryRecoveryTime, category_recovery_time), SPELL(startRecoveryCategory, start_recovery_category),
        SPELL(startRecoveryTime, start_recovery_time), SPELL(rangeLeast, range_least), SPELL(rangeMost, range_most),
        SPELL(rangeLeastFriend, range_least_friend), SPELL(rangeMostFriend, range_most_friend), SPELL(rangeFlags, range_flags),
        SPELL(speed, speed), SPELL(missile, missile), SPELL(powerType, power_type), SPELL(powerCost, power_cost),
        SPELL(powerCostPerLevel, power_cost_per_level), SPELL(powerCostPercent, power_cost_percent),
        SPELL(powerPerSecond, power_per_second), SPELL(powerPerSecondPerLevel, power_per_second_per_level),
        SPELL(runeCost, rune_cost), SPELL(powerDisplay, power_display), SPELL(baseLevel, base_level),
        SPELL(spellLevel, spell_level), SPELL(maxLevel, max_level), SPELL(maxTargetLevel, max_target_level),
        SPELL(interruptFlags, interrupt_flags), SPELL(auraInterruptFlags, aura_interrupt_flags),
        SPELL(channelInterruptFlags, channel_interrupt_flags), SPELL(procFlags, proc_flags), SPELL(procChance, proc_chance),
        SPELL(procCharges, proc_charges), SPELL(stacks, stacks), SPELL(shapeshiftMask, shapeshift_mask),
        SPELL(shapeshiftExclude, shapeshift_exclude), SPELL(casterAuraState, caster_aura_state),
        SPELL(casterAuraStateExclude, caster_aura_state_exclude), SPELL(casterAuraSpell, caster_aura_spell),
        SPELL(casterAuraSpellExclude, caster_aura_spell_exclude), SPELL(facingFlags, facing_flags),
        SPELL(spellFocus, spell_focus), SPELL(areas, areas), SPELL(minFaction, min_faction), SPELL(minReputation, min_reputation),
        SPELL(requiredAuraVision, required_aura_vision), SPELL(targetFlags, target_flags),
        SPELL(targetCreatureTypes, target_creature_types), SPELL(targetAuraState, target_aura_state),
        SPELL(targetAuraStateExclude, target_aura_state_exclude), SPELL(targetAuraSpell, target_aura_spell),
        SPELL(targetAuraSpellExclude, target_aura_spell_exclude), SPELL(maxTargets, max_targets), SPELL(totem, totem),
        SPELL(totemCategory, totem_category), SPELL(reagent, reagent), SPELL(reagentCount, reagent_count),
        SPELL(equippedItemClass, equipped_item_class), SPELL(equippedItemSubclasses, equipped_item_subclasses),
        SPELL(equippedItemSlots, equipped_item_slots), SPELL(visual, visual), SPELL(icon, icon), SPELL(iconFile, icon_file),
        SPELL(activeIcon, active_icon), SPELL(activeIconFile, active_icon_file), SPELL(priority, priority),
        SPELL(stanceBarOrder, stance_bar_order), SPELL(modalNextSpell, modal_next_spell),
        SPELL(descriptionVariables, description_variables),
    };
#undef EFFECT
#undef SPELL

    static_assert(Same(kEffect, sizeof(WXL_GivenSpellEffect), sizeof(ext_spell_effect)));
    static_assert(Same(kSpell, sizeof(WXL_GivenSpell), sizeof(ext_spell)));
    static_assert(cr::kEffectRadius == WXL_GIVEN_EFFECT_RADIUS && cr::kSpellCastTime == WXL_GIVEN_SPELL_CAST_TIME &&
                  cr::kSpellDuration == WXL_GIVEN_SPELL_DURATION && cr::kSpellRange == WXL_GIVEN_SPELL_RANGE &&
                  cr::kSpellIdMost == WXL_GIVEN_SPELL_ID_MOST);

    // ---- the givers ----

    using GiveFn = void(__cdecl*)(void* user);

    bool                         g_serving = false, g_giverSet = false;
    bool                         g_giving = false; ///< the client's call stands
    wxl::host::Listeners<GiveFn> g_listeners;

    /// Whether the caller may go on: the main thread, an extension that runs.
    bool May(const char* what)
    {
        const char* const why = wxl::runtime::iface::Refusal();
        if (!why) return g_serving && owners::Running(owners::Current());
        WLOG_WARN("given spells: %s called by '%s' %s: refused", what, owners::Name(owners::Current()), why);
        return false;
    }

    void OnClientGive()
    {
        g_giverSet = false; // the client has forgotten it
        if (!g_serving) return;
        g_giving = true;
        g_listeners.Each("WXL_GivenSpellsApi::OnGive", [](GiveFn fn, void* user) { fn(user); });
        g_giving = false;
        g_listeners.Clear(); // it is called once
    }

    int __cdecl OnGive(GiveFn fn, void* user)
    {
        if (!fn) return WXL_E_INVALID_ARGUMENT;
        if (!May("OnGive")) return WXL_E_DENIED;
        if (!cr::SetGiver(&OnClientGive))
        {
            WLOG_WARN("given spells: OnGive called by '%s' once the client has begun to read its tables: refused", owners::Name(owners::Current()));
            return WXL_E_DENIED;
        }
        g_giverSet = true;
        g_listeners.Add(owners::Current(), fn, user);
        return WXL_OK;
    }

    uint32_t __cdecl Give(const WXL_GivenSpell* spells, uint32_t count)
    {
        if (!spells || !count || !May("Give")) return 0;
        if (g_giving) return cr::GiveSpells(reinterpret_cast<const ext_spell*>(spells), count);
        WLOG_WARN("given spells: Give called by '%s' outside of the call of OnGive: refused", owners::Name(owners::Current()));
        return 0;
    }

    const WXL_GivenSpellsApi g_api = { sizeof(WXL_GivenSpellsApi), WXL_GIVEN_SPELLS_API_VERSION, &OnGive, &Give };
}

namespace wxl::host
{
    bool PublishGivenSpells()
    {
        if (!cr::TakesSpells()) return false;
        g_serving = true;
        owners::OnDisable("givers of spells", [](owners::Id owner) { return g_listeners.Drop(owner); });
        runtime::extensions::PublishInterface(WXL_GIVEN_SPELLS_API_NAME, WXL_GIVEN_SPELLS_API_VERSION, const_cast<WXL_GivenSpellsApi*>(&g_api));
        return true;
    }

    void WithdrawGivenSpells()
    {
        if (!g_serving) return;
        g_serving = false;
        g_listeners.Clear();
        if (g_giverSet) cr::SetGiver(nullptr);
        g_giverSet = false;
    }
}
