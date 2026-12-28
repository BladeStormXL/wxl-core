// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.amounts service over a 64-bit client's "amounts" table: the client has one list of factors and asks one function for each of
// two texts. One extension at a time holds each of the three, since a number multiplied or changed for two would be right for neither.
//
// What an extension gives is read and judged here, before the client is entered: a bad pointer is then the extension's fault, and a
// refusal of the client is never one of its arguments.
//
// While the client asks one of the two functions it refuses every function of its main thread, and a text is half worked out: the
// services refuse by themselves for that time, and what an extension that faults there holds is taken back at the next frame. The end
// of any extension only lets go of what it held, and the frame takes it back from the client, unless another holds it by then.

#include "host/Bridges.hpp"

#include "common/Log.hpp"
#include "host/ClientTables.hpp"
#include "host/Listeners.hpp"
#include "runtime/Owners.hpp"
#include "runtime/extensions/Services.hpp"
#include "runtime/script/Interface.hpp"
#include "wxl/abi/Amounts.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>

namespace
{
    namespace client = wxl::host::client;
    namespace ca     = wxl::host::client::amounts;
    namespace owners = wxl::runtime::owners;

    static_assert(ca::kKinds == WXL_AMOUNT_KINDS && ca::kShort == WXL_AMOUNTS_SHORT && ca::kGrouped == WXL_AMOUNTS_GROUPED &&
                  ca::kSeparatorMost == WXL_AMOUNTS_SEPARATOR && ca::kFactorMost == WXL_AMOUNT_FACTOR_MOST);
    static_assert(ca::kRead == WXL_POINTS_READ && ca::kFinished == WXL_POINTS_FINISHED && ca::kNoSlot == WXL_POINTS_NO_SLOT);
    static_assert(sizeof(WXL_EffectPoints) == sizeof(ext_effect_points) &&
                  offsetof(WXL_EffectPoints, slot) == offsetof(ext_effect_points, slot) &&
                  offsetof(WXL_EffectPoints, unit) == offsetof(ext_effect_points, unit) &&
                  offsetof(WXL_EffectPoints, lowest) == offsetof(ext_effect_points, lowest));
    static_assert(WXL_AMOUNTS_EVERY ==
                  (WXL_AMOUNTS_FIGHT | WXL_AMOUNTS_SPELLS | WXL_AMOUNTS_ITEMS | WXL_AMOUNTS_ENCHANTMENTS | WXL_AMOUNTS_POINTS));

    using TextFn   = int(__cdecl*)(void* user, uint32_t enchantment, const char* name, int32_t value, char* out, uint32_t size);
    using PointsFn = int(__cdecl*)(void* user, WXL_EffectPoints* points);

    /// One of the three: who holds it, and whether the client has it still.
    struct Hold
    {
        const char* what;
        bool        held  = false;
        owners::Id  owner = owners::kCore;
        bool        given = false;
    };
    template <class Fn>
    struct Asked : Hold
    {
        Fn    fn   = nullptr;
        void* user = nullptr;
    };

    bool                  g_serving = false;
    std::atomic<uint32_t> g_served{ 0 };
    Hold                  g_factors{ "the factors" };
    Asked<TextFn>         g_text{ { "the names of enchantments" } };
    Asked<PointsFn>       g_points{ { "the points of effects" } };

    /// Whether the caller may go on: the main thread, outside of either function, an extension that runs.
    bool May(const char* what)
    {
        const char* const why = wxl::runtime::iface::Refusal();
        if (!why) return g_serving && owners::Running(owners::Current());
        WLOG_WARN("amounts: %s called by '%s' %s: refused", what, owners::Name(owners::Current()), why);
        return false;
    }

    /// Whether the caller holds it or may. One that was disabled and still waits for its frame holds nothing any more.
    bool Free(const Hold& hold)
    {
        if (!hold.held || hold.owner == owners::Current() || !owners::Running(hold.owner)) return true;
        WLOG_WARN("amounts: '%s' asks for %s, which '%s' holds: refused", owners::Name(owners::Current()), hold.what,
                  owners::Name(hold.owner));
        return false;
    }
    void Take(Hold& hold) { hold.held = true, hold.owner = owners::Current(), hold.given = true; }
    uint32_t LetGo(Hold& hold, owners::Id owner) { return hold.held && hold.owner == owner ? (hold.held = false, 1u) : 0u; }

    /// Takes back from the client what nobody holds.
    void Sync()
    {
        if (!g_factors.held && g_factors.given && ca::SetFactors(nullptr)) g_factors.given = false;
        if (!g_text.held && g_text.given && ca::SetEnchantmentText(nullptr)) g_text.given = false;
        if (!g_points.held && g_points.given && ca::SetEffectPoints(nullptr)) g_points.given = false;
    }

    /// Runs call() as the code of the extension that holds it; false when none does, or it did not return.
    template <class Fn, class Call>
    bool Ask(const Asked<Fn>& asked, const char* what, const char* why, Call&& call)
    {
        if (!g_serving || !asked.held || !owners::Running(asked.owner)) return false;
        using Body = std::remove_reference_t<Call>;
        bool returned = false;
        owners::Hold(why, [&] { returned = wxl::host::Tell(asked.owner, what, [](void* p) { (*static_cast<Body*>(p))(); }, &call); });
        return returned;
    }

    int OnClientText(uint32_t enchantment, const char* name, int32_t value, char* out, uint32_t size)
    {
        if (!out || !size) return 0;
        std::memset(out, 0, size); // one that writes no zero is ended all the same
        int  said = 0;
        auto call = [&, fn = g_text.fn, user = g_text.user] { said = fn(user, enchantment, name ? name : "", value, out, size); };
        if (!Ask(g_text, "WXL_AmountsApi::SetEnchantmentText", "while the name of an enchantment is written", call)) return 0;
        out[size - 1] = 0;
        return said && out[0] ? 1 : 0;
    }

    int OnClientPoints(ext_effect_points* points)
    {
        if (!points) return 0;
        // A copy: what a function wrote before it faulted, or beside the two numbers, does not reach the client.
        WXL_EffectPoints given{ sizeof(WXL_EffectPoints), points->spell, points->stage, points->effect, points->effects, points->stacks,
                                points->pet,              points->slot,  points->unit,  points->lowest, points->highest };
        int  said = WXL_POINTS_KEPT;
        auto call = [&, fn = g_points.fn, user = g_points.user] { said = fn(user, &given); };
        if (!Ask(g_points, "WXL_AmountsApi::SetEffectPoints", "while the text of a spell is written", call)) return 0;
        if (said != WXL_POINTS_CHANGED && said != WXL_POINTS_STACKED) return 0;
        points->lowest  = given.lowest;
        points->highest = given.highest;
        return said;
    }

    /// `given` in `out`, or false for one that is empty or too long; null leaves what is there.
    bool Separator(const char* given, char (&out)[ca::kSeparatorMost + 1])
    {
        if (!given) return true;
        const size_t length = strnlen(given, sizeof out);
        if (!length || length == sizeof out) return false;
        std::memcpy(out, given, length);
        out[length] = 0;
        return true;
    }

    uint32_t __cdecl Served() { return g_served.load(std::memory_order_acquire); }

    int __cdecl SetFactors(const WXL_AmountFactors* given)
    {
        std::array<double, ca::kKinds> factors;
        char                           thousands[ca::kSeparatorMost + 1] = ",", decimal[ca::kSeparatorMost + 1] = ".";
        uint32_t                       flags = 0;
        factors.fill(1.0);
        if (given)
        {
            if (given->structSize < sizeof *given || (given->flags & ~(ca::kShort | ca::kGrouped)) || given->reserved ||
                (given->count && !given->factors))
                return WXL_E_INVALID_ARGUMENT;
            for (uint32_t i = 0; i < (std::min)(given->count, ca::kKinds); ++i)
            {
                factors[i] = given->factors[i];
                if (!(factors[i] > 0.0 && factors[i] <= ca::kFactorMost)) return WXL_E_INVALID_ARGUMENT;
            }
            if (!Separator(given->thousands, thousands) || !Separator(given->decimal, decimal)) return WXL_E_INVALID_ARGUMENT;
            flags = given->flags;
        }
        if (!May("SetFactors")) return WXL_E_DENIED;
        if (!given)
        {
            LetGo(g_factors, owners::Current());
            Sync();
            return WXL_OK;
        }
        if (!Free(g_factors)) return WXL_E_DENIED;
        const ext_amount_factors all{ sizeof(ext_amount_factors), flags, factors.data(), ca::kKinds, thousands, decimal };
        if (!ca::SetFactors(&all)) return WXL_E_DENIED;
        Take(g_factors);
        return WXL_OK;
    }

    /// `set` gives the client the host's function, once: which extension it asks is the host's to know.
    template <class Fn, class Set>
    int Give(Asked<Fn>& asked, const char* what, bool there, Fn fn, void* user, Set&& set)
    {
        if (!May(what)) return WXL_E_DENIED;
        if (!there) return WXL_E_UNSUPPORTED;
        if (!fn)
        {
            LetGo(asked, owners::Current());
            Sync();
            return WXL_OK;
        }
        if (!Free(asked)) return WXL_E_DENIED;
        if (!asked.given && !set()) return WXL_E_DENIED;
        asked.fn = fn, asked.user = user;
        Take(asked);
        return WXL_OK;
    }

    int __cdecl SetEnchantmentText(TextFn fn, void* user)
    {
        return Give(g_text, "SetEnchantmentText", ca::HasItems(), fn, user, [] { return ca::SetEnchantmentText(&OnClientText); });
    }

    int __cdecl SetEffectPoints(PointsFn fn, void* user)
    {
        return Give(g_points, "SetEffectPoints", ca::HasPoints(), fn, user, [] { return ca::SetEffectPoints(&OnClientPoints); });
    }

    const WXL_AmountsApi g_api = { sizeof(WXL_AmountsApi), WXL_AMOUNTS_API_VERSION, &Served, &SetFactors,
                                   &SetEnchantmentText,    &SetEffectPoints };
}

namespace wxl::host
{
    bool PublishAmounts()
    {
        if (!client::g_amounts) return false;
        g_serving = true;
        g_served.store(WXL_AMOUNTS_FIGHT | WXL_AMOUNTS_SPELLS | (ca::HasItems() ? WXL_AMOUNTS_ITEMS | WXL_AMOUNTS_ENCHANTMENTS : 0) |
                           (ca::HasPoints() ? WXL_AMOUNTS_POINTS : 0),
                       std::memory_order_release);
        owners::OnDisable("amount requests",
                          [](owners::Id owner) { return LetGo(g_factors, owner) + LetGo(g_text, owner) + LetGo(g_points, owner); });
        runtime::extensions::PublishInterface(WXL_AMOUNTS_API_NAME, WXL_AMOUNTS_API_VERSION, const_cast<WXL_AmountsApi*>(&g_api));
        return true;
    }

    void AmountsFrame()
    {
        if (g_serving) Sync();
    }

    void WithdrawAmounts()
    {
        if (!g_serving) return;
        g_factors.held = g_text.held = g_points.held = false;
        Sync();
        g_served.store(0, std::memory_order_release);
        g_serving = false;
    }
}
