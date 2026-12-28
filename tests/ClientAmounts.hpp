// SPDX-License-Identifier: GPL-3.0-or-later
// Modes of the stand-in for a 64-bit client (ClientStandIn.cpp, which includes this file once, after ClientItems.hpp, which has the
// client's side): the numbers the client shows.

#pragma once

#include "wxl/abi/Amounts.h"

#include <limits>

namespace
{
    /// The name of an enchantment is written in a tooltip: that of the data unless the function gives another.
    std::string EnchantmentName(uint32_t enchantment, const std::string& name, int32_t value)
    {
        if (!g_amountText) return name;
        const RefusingAll refusing;
        char              out[1200 + 8];
        std::memset(out, '?', sizeof out);
        const int said = g_amountText(enchantment, name.c_str(), value, out, 1200);
        CHECK(std::all_of(out + 1200, std::end(out), [](char one) { return one == '?'; }) && std::memchr(out, 0, 1200));
        return said ? out : name;
    }

    /// A text of a spell reads an effect, or is about to write a number.
    int AskPoints(ext_effect_points& points)
    {
        if (!g_amountPoints) return -1;
        const RefusingAll refusing;
        return g_amountPoints(&points);
    }
    ext_effect_points PointsOf(uint32_t spell, uint32_t stage, float lowest, float highest)
    {
        return { sizeof(ext_effect_points), spell, stage, 1, 6, 3, 1, 12, 0x0000000500000006ull, lowest, highest };
    }

    // ---- the extensions' side ----

    struct Namer
    {
        std::string           text;
        int                   said = 1;
        std::function<void()> does;
    };
    int __cdecl OnEnchantmentName(void* user, uint32_t enchantment, const char* name, int32_t value, char* out, uint32_t size)
    {
        const auto& namer = *static_cast<Namer*>(user);
        CHECK(size == 1200 && std::all_of(out, out + size, [](char one) { return !one; }));
        g_told.push_back(std::to_string(enchantment) + "/" + name + "/" + std::to_string(value));
        std::memcpy(out, namer.text.data(), (std::min)(size_t{ size }, namer.text.size()));
        if (namer.does) namer.does();
        return namer.said;
    }

    struct Pointer
    {
        float                 lowest = 0, highest = 0;
        int                   said = 1;
        std::function<void()> does;
    };
    int __cdecl OnPointsAsked(void* user, WXL_EffectPoints* points)
    {
        const auto& pointer = *static_cast<Pointer*>(user);
        CHECK(points->structSize == sizeof *points && points->effect == 1 && points->effects == 6 && points->stacks == 3 &&
              points->pet == 1 && points->slot == 12 && points->unit == 0x0000000500000006ull);
        g_told.push_back(std::to_string(points->spell) + "/" + std::to_string(points->stage) + "/" + std::to_string(int(points->lowest)) +
                         "/" + std::to_string(int(points->highest)));
        points->lowest = pointer.lowest, points->highest = pointer.highest;
        points->spell = 9, points->stacks = 9, points->unit = 9;
        if (pointer.does) pointer.does();
        return pointer.said;
    }

    WXL_AmountFactors FactorsOf(const std::vector<double>& factors, uint32_t flags = 0, const char* thousands = nullptr,
                                const char* decimal = nullptr)
    {
        return { sizeof(WXL_AmountFactors), flags, factors.data(), uint32_t(factors.size()), 0, thousands, decimal };
    }

    void ShownAmounts()
    {
        Serve("amounts", g_amountsApi);
        Serve("items", g_itemsApi);
        Serve("characters", g_charactersApi);
        Serve("variables", g_variablesApi);
        Serve("spells", g_spellsApi);
        g_draws = true;
        for (const char* name : { "served-a", "served-b", "served-c", "served-d", "served-e", "served-f" }) StageServed(name);
        CHECK(g_start(&g_api) == 1 && g_asked["amounts"] == 1 && !Logged("host: no wxl.amounts"));
        const auto* const found  = Found<WXL_AmountsApi>(WXL_AMOUNTS_API_NAME);
        const auto* const spells = Found<WXL_SpellsApi>(WXL_SPELLS_API_NAME);
        CHECK(found && spells);
        if (!found || !spells) return;
        const WXL_AmountsApi& api = *found;
        CHECK(api.structSize == sizeof api && api.apiVersion == 1 && api.Served() == WXL_AMOUNTS_EVERY);
        const auto ask = [&](const char* who, auto&& call) {
            int said = -1;
            CHECK(As(who, [&] { said = call(); }));
            return said;
        };
        const auto multiply = [&](const char* who, const WXL_AmountFactors& factors)
        { return ask(who, [&] { return api.SetFactors(&factors); }); };
        const auto real     = [&](const char* who) { return ask(who, [&] { return api.SetFactors(nullptr); }); };
        const auto name = [&](const char* who, Namer* namer)
        { return ask(who, [&] { return api.SetEnchantmentText(namer ? &OnEnchantmentName : nullptr, namer); }); };
        const auto change = [&](const char* who, Pointer* pointer)
        { return ask(who, [&] { return api.SetEffectPoints(pointer ? &OnPointsAsked : nullptr, pointer); }); };
        const auto ends     = [](const char* who) { return !As(who, [] { *g_absent = 1; }); };
        const auto shown    = [](std::vector<double> factors, uint32_t flags, const char* separators) {
            factors.resize(14, 1.0);
            return g_shownFactors == ShownFactors{ factors, flags, separators };
        };
        const auto none = [] { return g_shownFactors == ShownFactors{}; };

        // ---- the factors: from the start on, one extension at a time ----
        CHECK(multiply("served-a", FactorsOf({ 100, 50 })) == WXL_OK && shown({ 100, 50 }, 0, ",|.") && g_factorSets == 1);
        g_stage(1);
        g_stage(2);
        BuildInterface(1, { "SHOW" }, kGlueToc);
        Frames(2);
        CHECK(g_factorSets == 1 && multiply("served-b", FactorsOf({ 2 })) == WXL_E_DENIED && shown({ 100, 50 }, 0, ",|.") &&
              g_factorSets == 1);
        CHECK(Logged("amounts: 'served-b' asks for the factors, which 'served-a' holds: refused"));
        CHECK(real("served-b") == WXL_OK && g_factorSets == 1); // it gives up what it does not hold
        CHECK(multiply("served-a", FactorsOf({ 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1e9, -5, 0 }, 3, "\xC2\xA0", "1234567")) == WXL_OK);
        std::vector<double> last(14, 1.0);
        last[13] = 1e9;
        CHECK(shown(last, 3, "\xC2\xA0|1234567"));
        // What is not right changes nothing, and does not reach the client.
        int sets = g_factorSets;
        for (const double bad : { 0.0, -1.0, 1.1e9, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN() })
            CHECK(multiply("served-a", FactorsOf({ 2, bad })) == WXL_E_INVALID_ARGUMENT);
        for (const char* bad : { "", "12345678" })
            CHECK(multiply("served-a", FactorsOf({ 2 }, 0, bad)) == WXL_E_INVALID_ARGUMENT &&
                  multiply("served-a", FactorsOf({ 2 }, 0, nullptr, bad)) == WXL_E_INVALID_ARGUMENT);
        WXL_AmountFactors odd = FactorsOf({});
        odd.structSize        = sizeof odd - 1;
        CHECK(multiply("served-a", odd) == WXL_E_INVALID_ARGUMENT && multiply("served-a", FactorsOf({ 2 }, 4)) == WXL_E_INVALID_ARGUMENT);
        odd = FactorsOf({}), odd.factors = nullptr, odd.count = 1;
        CHECK(multiply("served-a", odd) == WXL_E_INVALID_ARGUMENT && g_factorSets == sets && shown(last, 3, "\xC2\xA0|1234567"));
        odd = FactorsOf({}), odd.reserved = 1;
        CHECK(multiply("served-a", odd) == WXL_E_INVALID_ARGUMENT && g_factorSets == sets && shown(last, 3, "\xC2\xA0|1234567"));
        odd.reserved = 0, odd.count = 0, odd.structSize = sizeof odd + 8;
        CHECK(multiply("served-a", odd) == WXL_OK && shown({}, 0, ",|."));
        // A list that cannot be read is the extension's fault, and the client is not in it.
        odd.factors = reinterpret_cast<const double*>(uintptr_t(16)), odd.count = 3;
        sets        = g_factorSets;
        CHECK(!As("served-f", [&] { api.SetFactors(&odd); }) && g_factorSets == sets &&
              LineWith("extensions: 'served-f' is disabled").find("it held nothing to take back") != std::string::npos);
        // Given up, another may ask at once; refused by the client, it holds nothing.
        CHECK(real("served-a") == WXL_OK && none() && real("served-a") == WXL_OK && g_factorSets == sets + 1);
        g_amountsRefuse = true;
        CHECK(multiply("served-a", FactorsOf({ 7 })) == WXL_E_DENIED);
        g_amountsRefuse = false;
        CHECK(multiply("served-b", FactorsOf({ 2 })) == WXL_OK && shown({ 2 }, 0, ",|.") &&
              multiply("served-a", FactorsOf({ 100 })) == WXL_E_DENIED);
        // The one that holds them ends: gone at the next frame, unless another has them by then.
        CHECK(ends("served-b") &&
              LineWith("extensions: 'served-b' is disabled").find("taken back: 1 amount requests") != std::string::npos &&
              shown({ 2 }, 0, ",|."));
        Frames(1);
        CHECK(none());
        CHECK(multiply("served-e", FactorsOf({ 3 })) == WXL_OK && ends("served-e") && multiply("served-a", FactorsOf({ 4 })) == WXL_OK);
        sets = g_factorSets;
        Frames(2);
        CHECK(shown({ 4 }, 0, ",|.") && g_factorSets == sets);

        // ---- the names of enchantments ----
        Namer a{ "+2000 Strength", 1, nullptr }, c{ "c", 1, nullptr };
        CHECK(EnchantmentName(5, "+20 Strength", 0) == "+20 Strength" && name("served-a", &a) == WXL_OK && g_amountTextSets == 1);
        CHECK(EnchantmentName(5, "+20 Strength", 0) == "+2000 Strength" && EnchantmentName(6, "+$i Strength", -7) == "+2000 Strength" &&
              Told() == All("5/+20 Strength/0", "6/+$i Strength/-7"));
        CHECK(name("served-c", &c) == WXL_E_DENIED &&
              Logged("amounts: 'served-c' asks for the names of enchantments, which 'served-a' holds: refused"));
        a.said = 0;
        CHECK(EnchantmentName(5, "+20 Strength", 0) == "+20 Strength");
        a.said = -1;
        CHECK(EnchantmentName(5, "+20 Strength", 0) == "+2000 Strength");
        a.text.clear();
        CHECK(EnchantmentName(5, "+20 Strength", 0) == "+20 Strength");
        a.text.assign(2000, 'x'); // all of the room, and no zero
        CHECK(EnchantmentName(5, "+20 Strength", 0) == std::string(1199, 'x'));
        Told();
        // It may be another function of the same extension; given up, another has it.
        Namer second{ "second", 1, nullptr };
        CHECK(name("served-a", &second) == WXL_OK && EnchantmentName(5, "", 0) == "second" && g_amountTextSets == 1);
        CHECK(name("served-c", nullptr) == WXL_OK && g_amountText && name("served-a", nullptr) == WXL_OK && !g_amountText &&
              name("served-c", &c) == WXL_OK && EnchantmentName(5, "", 0) == "c");
        Told();

        // ---- the points of effects ----
        Pointer p{ 12.5f, 14, 1, nullptr }, q{ 1, 2, 1, nullptr };
        CHECK(change("served-a", &p) == WXL_OK && change("served-c", &q) == WXL_E_DENIED &&
              Logged("'served-c' asks for the points of effects, which 'served-a' holds: refused"));
        ext_effect_points points = PointsOf(774, 0, 10, 20);
        CHECK(AskPoints(points) == 1 && points.lowest == 12.5f && points.highest == 14 && points.spell == 774 && points.stacks == 3 &&
              points.unit == 0x0000000500000006ull);
        p.said = 2, points = PointsOf(774, 1, 30, 40);
        CHECK(AskPoints(points) == 2 && points.lowest == 12.5f && points.highest == 14 && Told() == All("774/0/10/20", "774/1/30/40"));
        for (const int said : { 0, 3, -1 })
        {
            p.said = said, points = PointsOf(774, 1, 30, 40);
            CHECK(AskPoints(points) == 0 && points.lowest == 30 && points.highest == 40);
        }
        p.said = 1;
        Told();

        // ---- inside one the services refuse by themselves, and Served answers ----
        const auto* const ui        = Found<WXL_InterfaceApi>(WXL_INTERFACE_API_NAME);
        const auto* const variables = Found<WXL_VariablesApi>(WXL_VARIABLES_API_NAME);
        const auto* const net       = Found<WXL_NetApi>(WXL_NET_API_NAME);
        const auto* const items     = Found<WXL_ItemsApi>(WXL_ITEMS_API_NAME);
        CHECK(ui && variables && net && items);
        if (!ui || !variables || !net || !items) return;
        int        inside     = 0;
        const auto everything = [&] {
            ++inside;
            WXL_InterfaceEvent event = 0;
            char               out[16];
            CHECK(ui->AddEvent("LATE_EVENT", WXL_INTERFACE_GLUE, &event) == WXL_E_DENIED && variables->Set("late", "1") == WXL_E_DENIED &&
                  net->Send(1, "x", 1) == WXL_E_DENIED);
            CHECK(spells->Description(133, out, sizeof out) == 0 && items->SetVolatile(1, 2) == WXL_E_DENIED);
            CHECK(api.SetFactors(nullptr) == WXL_E_DENIED && api.SetEnchantmentText(nullptr, nullptr) == WXL_E_DENIED &&
                  api.SetEffectPoints(nullptr, nullptr) == WXL_E_DENIED);
            CHECK(api.Served() == WXL_AMOUNTS_EVERY);
        };
        g_refusals.clear();
        c.does = p.does = everything;
        points          = PointsOf(774, 0, 10, 20);
        CHECK(EnchantmentName(5, "", 0) == "c" && AskPoints(points) == 1 && inside == 2 && shown({ 4 }, 0, ",|."));
        CHECK(g_refusals.size() == 1 && g_refusals["lua"] == 2); // the host asked for the script state alone, and there was none
        for (const char* what : { "interface: AddEvent", "variables: Set", "net: Send of 0x1", "spells: Description", "items: SetVolatile",
                                  "amounts: SetFactors", "amounts: SetEnchantmentText", "amounts: SetEffectPoints" })
        {
            CHECK(Count(std::string(what) + " called by 'served-c' while the name of an enchantment is written: refused") == 1);
            CHECK(Count(std::string(what) + " called by 'served-a' while the text of a spell is written: refused") == 1);
        }
        c.does = p.does = nullptr;
        Told();
        // A text of a spell that an extension asks for leads to the points: they are asked inside its call, and it goes on after it.
        const auto stock          = g_spellsApi.description;
        static bool asked         = false;
        g_spellsApi.description   = [](uint32_t spell, char* out, uint32_t size) {
            ext_effect_points read = PointsOf(spell, 0, 10, 20);
            asked                  = AskPoints(read) == 1;
            return uint32_t(std::snprintf(out, size, "%g", read.lowest));
        };
        char text[32];
        CHECK(As("served-d",
                 [&]
                 {
                     CHECK(spells->Description(774, text, sizeof text) == 4 && !std::strcmp(text, "12.5") &&
                           variables->Declare("after", "0", 1) == WXL_OK);
                 }) &&
              asked);
        g_spellsApi.description = stock;
        Told();

        // ---- a fault: the client writes its own, and what the extension holds waits for the frame ----
        c.does = p.does = [] { *g_absent = 1; };
        CHECK(EnchantmentName(5, "+20 Strength", 0) == "+20 Strength" &&
              LineWith("extensions: 'served-c' is disabled")
                      .find("in WXL_AmountsApi::SetEnchantmentText; what it holds is taken back at the next frame") != std::string::npos);
        CHECK(g_amountText && EnchantmentName(5, "+20 Strength", 0) == "+20 Strength" && Told().size() == 1);
        // Another has it before that frame.
        CHECK(name("served-d", &second) == WXL_OK && EnchantmentName(5, "", 0) == "second");
        points = PointsOf(774, 0, 10, 20);
        CHECK(AskPoints(points) == 0 && points.lowest == 10 && points.highest == 20 && AskPoints(points) == 0);
        CHECK(shown({ 4 }, 0, ",|.") && g_amountPoints);
        Frames(1);
        CHECK(none() && !g_amountPoints && EnchantmentName(5, "", 0) == "second");
        CHECK(Logged("extensions: 'served-a', disabled while the client refused its functions: taken back: 2 amount requests") &&
              Logged("extensions: 'served-c', disabled while the client refused its functions: it held nothing to take back"));
        Told();

        // ---- another thread, the close ----
        const int before = g_factorSets + g_amountTextSets + g_amountPointSets;
        CHECK(OnThread(
                  [&]
                  {
                      CHECK(api.SetFactors(nullptr) == WXL_E_DENIED && api.SetEnchantmentText(&OnEnchantmentName, &a) == WXL_E_DENIED &&
                            api.SetEffectPoints(&OnPointsAsked, &p) == WXL_E_DENIED && api.Served() == WXL_AMOUNTS_EVERY);
                  }) &&
              Count("off the main thread: refused") == 3 && before == g_factorSets + g_amountTextSets + g_amountPointSets);
        p.does = nullptr;
        CHECK(multiply("served-d", FactorsOf({ 5 })) == WXL_OK && change("served-d", &p) == WXL_OK && !none() && g_amountPoints &&
              g_amountText);
        BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc");
        CHECK(shown({ 5 }, 0, ",|.") && g_amountPoints && g_amountText);
        g_stage(3);
        CHECK(none() && !g_amountPoints && !g_amountText && api.Served() == 0);
        PoisonTables();
        CHECK(api.SetFactors(nullptr) == WXL_E_DENIED && api.SetEnchantmentText(&OnEnchantmentName, &a) == WXL_E_DENIED &&
              api.SetEffectPoints(&OnPointsAsked, &p) == WXL_E_DENIED);
        g_stop();
        CHECK(g_trapped == 0 && g_wrongUses == 0 && Told().empty() && FreeLibrary(g_dll));
    }

    /// A client whose table ends before set_enchantment_text, or before set_effect_points alone: what is there is served, and said.
    void ShownAmountsFirst(bool items)
    {
        Serve("amounts", g_amountsApi);
        const size_t size    = items ? offsetof(ext_amounts_api, set_effect_points) : offsetof(ext_amounts_api, set_enchantment_text);
        void (*const trap)() = &Trap;
        for (size_t at = size; at < sizeof g_amountsApi; at += sizeof trap)
            std::memcpy(reinterpret_cast<char*>(&g_amountsApi) + at, &trap, sizeof trap);
        g_amountsApi.struct_size = uint32_t(size);
        StageServed("served-a");
        CHECK(g_start(&g_api) == 1);
        const auto* const api = Found<WXL_AmountsApi>(WXL_AMOUNTS_API_NAME);
        CHECK(api && api->structSize == sizeof *api &&
              api->Served() == (WXL_AMOUNTS_FIGHT | WXL_AMOUNTS_SPELLS | (items ? WXL_AMOUNTS_ITEMS | WXL_AMOUNTS_ENCHANTMENTS : 0u)));
        if (!api) return;
        g_stage(1);
        g_stage(2);
        Namer             a{ "a", 1, nullptr };
        Pointer           p{ 1, 2, 1, nullptr };
        const std::vector two{ 2.0 };
        const auto        factors = FactorsOf(two);
        CHECK(As("served-a",
                 [&]
                 {
                     CHECK(api->SetFactors(&factors) == WXL_OK &&
                           api->SetEnchantmentText(&OnEnchantmentName, &a) == (items ? WXL_OK : WXL_E_UNSUPPORTED));
                     CHECK(api->SetEffectPoints(&OnPointsAsked, &p) == WXL_E_UNSUPPORTED &&
                           api->SetEffectPoints(nullptr, nullptr) == WXL_E_UNSUPPORTED);
                 }));
        BuildInterface(1, { "SHOW" }, kGlueToc);
        Frames(2);
        CHECK(g_shownFactors.factors[0] == 2 && !g_amountText == !items);
        g_stage(3);
        CHECK(g_shownFactors.factors.empty() && !g_amountText);
        PoisonTables();
        g_stop();
        CHECK(g_trapped == 0 && FreeLibrary(g_dll));
    }

    /// A client without the table, or with one that ends before its first function: no service, one line that is no warning.
    void ShownAmountsNone(bool shorter)
    {
        if (shorter) Serve("amounts", g_amountsApi), g_amountsApi.struct_size = offsetof(ext_amounts_api, set_factors);
        StageServed("served-a");
        CHECK(g_start(&g_api) == 1 && !Found<WXL_AmountsApi>(WXL_AMOUNTS_API_NAME));
        CHECK(Count("host: no wxl.amounts: the client lacks the \"amounts\" table") == 1);
        g_stage(1);
        g_stage(2);
        BuildInterface(1, { "SHOW" }, kGlueToc);
        Frames(2);
        g_stage(3);
        PoisonTables();
        g_stop();
        CHECK(g_factorSets + g_amountTextSets + g_amountPointSets == 0 && g_trapped == 0 && FreeLibrary(g_dll));
    }
}
