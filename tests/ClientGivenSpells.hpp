// SPDX-License-Identifier: GPL-3.0-or-later
// Modes of the stand-in for a 64-bit client (ClientStandIn.cpp, which includes this file once, after ClientSpells.hpp): the spells that
// extensions give, once the client has read its tables.

#pragma once

#include "wxl/abi/GivenSpells.h"

namespace
{
    /// A spell and an effect with another value in each word, so that a member at another place shows.
    template <class Struct>
    Struct Numbered(uint32_t from)
    {
        Struct one{};
        for (size_t at = 0; at + 4 <= sizeof one; at += 4) std::memcpy(reinterpret_cast<char*>(&one) + at, &from, 4), ++from;
        one.structSize = sizeof one;
        return one;
    }

    /// What one extension of the test does inside its call.
    struct Giver
    {
        std::string           name;
        std::function<void()> does;
    };
    void __cdecl OnGiveCalled(void* user)
    {
        const auto& giver = *static_cast<Giver*>(user);
        g_told.push_back(giver.name + (g_giverRuns ? "" : "?"));
        if (giver.does) giver.does();
    }

    void GivenSpells()
    {
        g_archive["Lists\\Spells.txt"] = "7 8";
        for (const char* name : { "served-a", "served-b", "served-c", "served-d", "served-e" }) StageServed(name);
        StageServed("served-f", "engine");
        CHECK(g_start(&g_api) == 1 && !Logged("host: no wxl.given-spells"));
        const auto* const found = Found<WXL_GivenSpellsApi>(WXL_GIVEN_SPELLS_API_NAME);
        const auto* const files = Found<WXL_FilesApi>(WXL_FILES_API_NAME);
        const auto* const rows  = Found<WXL_DbcApi>(WXL_DBC_API_NAME);
        CHECK(found && files && rows);
        if (!found || !files || !rows) return;
        const WXL_GivenSpellsApi& api = *found;
        CHECK(api.structSize == sizeof api && api.apiVersion == 1 && g_giverSets == 0); // nobody asks: the client is not told
        const auto ask = [&](const char* who, Giver& giver) {
            int said = -1;
            CHECK(As(who, [&] { said = api.OnGive(&OnGiveCalled, &giver); }));
            return said;
        };
        const auto give = [&](int32_t id) {
            WXL_GivenSpell one{};
            one.structSize = sizeof one, one.id = id;
            return api.Give(&one, 1);
        };

        // ---- asked at each stage; refused off the main thread, without a function, and a spell before the time ----
        Giver a{ "a", nullptr }, b{ "b", nullptr }, c{ "c", nullptr }, d{ "d", nullptr }, e{ "e", nullptr }, f{ "f", nullptr };
        CHECK(ask("served-b", b) == WXL_OK && g_giver && g_giverSets == 1);
        CHECK(api.OnGive(nullptr, &a) == WXL_E_INVALID_ARGUMENT && g_giverSets == 1);
        CHECK(OnThread([&] { CHECK(api.OnGive(&OnGiveCalled, &a) == WXL_E_DENIED && give(1) == 0); }) && g_giverSets == 1 && g_giveCalls == 0);
        CHECK(Count("off the main thread: refused") == 2);
        CHECK(As("served-a", [&] { CHECK(give(1) == 0); }) && g_giveCalls == 0);
        CHECK(Logged("given spells: Give called by 'served-a' outside of the call of OnGive: refused"));
        CHECK(ask("served-e", e) == WXL_OK);
        g_stage(1);
        CHECK(ask("served-c", c) == WXL_OK && ask("served-d", d) == WXL_OK);
        g_stage(2);
        CHECK(ask("served-a", a) == WXL_OK && ask("served-f", f) == WXL_OK && ask("served-b", b) == WXL_OK);
        // One that ended before is not called.
        CHECK(!As("served-e", [] { *g_absent = 1; }) && Logged("1 givers of spells"));

        // ---- the client reads its tables, then has them given ----
        auto made = dbcfiles::MakeAll();
        dbcfiles::Plant(made);
        ReadTables(made);
        CHECK(Told().empty());

        // The very bytes, those of the effects too, whatever the step.
        const auto spell  = [] {
            WXL_GivenSpell one = Numbered<WXL_GivenSpell>(1000);
            one.id = 7, one.name = "Seven", one.subtext = "Rank 2", one.description = "d", one.auraDescription = nullptr;
            return one;
        }();
        WXL_GivenSpellEffect effects[2] = { Numbered<WXL_GivenSpellEffect>(3000), Numbered<WXL_GivenSpellEffect>(4000) };
        b.does = [&] {
            if (g_giveCalls) return; // asked twice, called twice
            WXL_GivenSpell two[2] = { spell, spell };
            two[0].effects = effects, two[0].effectCount = 2;
            two[1].id = 8, two[1].effects = nullptr, two[1].effectCount = 0;
            CHECK(api.Give(two, 2) == 2 && g_givenArray == two); // handed on, not copied
            CHECK(g_given.size() == 2 && !std::memcmp(&g_given[0].spell, &two[0], sizeof two[0]) && !std::memcmp(&g_given[1].spell, &two[1], sizeof two[1]));
            CHECK(g_given[0].effects.size() == 2 && !std::memcmp(g_given[0].effects.data(), effects, sizeof effects));
            CHECK(!std::strcmp(g_given[0].spell.name, "Seven") && g_given[0].spell.description_variables == spell.descriptionVariables);
            CHECK(api.Give(nullptr, 1) == 0 && api.Give(two, 0) == 0 && g_giveCalls == 1);
            // What wxl.files and wxl.dbc give is there.
            std::string        list;
            const WXL_ByteSink sink = { &list, [](void* to, const void* from, unsigned size) {
                                           static_cast<std::string*>(to)->assign(static_cast<const char*>(from), size);
                                       } };
            CHECK(files->Read("Lists\\Spells.txt", 64, &sink) == WXL_OK && list == "7 8");
            const WXL_DbcTable table = rows->Open("Spell", nullptr, 0);
            CHECK(table && rows->RowCount(table));
            // From another thread, not even now; and it is too late to ask.
            CHECK(OnThread([&] { CHECK(give(9) == 0); }) && g_giveCalls == 1);
            CHECK(api.OnGive(&OnGiveCalled, &a) == WXL_E_DENIED);
        };
        c.does = [&] {
            CHECK(give(20) == 1);
            *g_absent = 1;
        };
        d.does = [&] {
            CHECK(give(21) == 1);
            RaiseException(0xE06D7363, EXCEPTION_NONCONTINUABLE, 0, nullptr); // what an exception that leaves an extension becomes
        };
        a.does = [&] { CHECK(give(7) == 0 && give(22) == 1); }; // the first one given stays
        // There is no script state yet.
        const auto state = std::exchange(g_lua.state, []() -> void* { return nullptr; });
        CHECK(TellGiver());
        g_lua.state = state;
        CHECK(Told() == All("b", "c", "d", "a", "f", "b") && g_giveCalls == 5);
        std::vector<int32_t> ids;
        for (const auto& one : g_given) ids.push_back(one.spell.id);
        CHECK(ids == std::vector<int32_t>({ 7, 8, 20, 21, 22 }));
        CHECK(Logged("extensions: 'served-c' is disabled: an access violation") && Logged("extensions: 'served-d' is disabled: a C++ exception nothing caught"));

        // ---- once it is over ----
        CHECK(As("served-a", [&] { CHECK(give(23) == 0); }) && g_giveCalls == 5);
        CHECK(ask("served-a", a) == WXL_E_DENIED && Logged("given spells: OnGive called by 'served-a' once the client has begun to read its tables: refused"));
        BuildInterface(1, { "SHOW" }, kGlueToc);
        Frames(2);
        const int sets = g_giverSets;
        g_stage(3);
        CHECK(Told().empty() && g_giverSets == sets);
        PoisonTables();
        CHECK(api.OnGive(&OnGiveCalled, &a) == WXL_E_DENIED && give(24) == 0);
        g_stop();
        CHECK(g_trapped == 0 && FreeLibrary(g_dll));
    }

    /// The client closes before it has read its tables: its giver is taken back.
    void GivenSpellsClosing()
    {
        StageServed("served-a");
        CHECK(g_start(&g_api) == 1);
        const auto* const api = Found<WXL_GivenSpellsApi>(WXL_GIVEN_SPELLS_API_NAME);
        Giver             a{ "a", nullptr };
        CHECK(api && As("served-a", [&] { CHECK(api->OnGive(&OnGiveCalled, &a) == WXL_OK); }) && g_giver);
        g_stage(1);
        g_stage(3);
        CHECK(!g_giver && g_giverSets == 2 && Told().empty());
        PoisonTables();
        g_stop();
        CHECK(g_trapped == 0 && FreeLibrary(g_dll));
    }

    /// A client without the table, or with that of before, which ends with `text` or before `give_spells`: no service, one line that is no
    /// warning. wxl.dbc is there with the shorter one.
    void GivenSpellsNone(size_t size)
    {
        if (!size) g_lacks = "rows";
        void (*const trap)() = &Trap;
        for (size_t at = size; size && at < sizeof g_rowsApi; at += sizeof trap) std::memcpy(reinterpret_cast<char*>(&g_rowsApi) + at, &trap, sizeof trap);
        if (size) g_rowsApi.struct_size = uint32_t(size);
        StageServed("served-a");
        CHECK(g_start(&g_api) == 1 && !Found<WXL_GivenSpellsApi>(WXL_GIVEN_SPELLS_API_NAME) && !Found<WXL_DbcApi>(WXL_DBC_API_NAME) == !size);
        CHECK(Count("host: no wxl.given-spells: the client lacks the \"rows\" table, or takes no spells with it") == 1);
        g_stage(1);
        g_stage(2);
        BuildInterface(1, { "SHOW" }, kGlueToc);
        Frames(2);
        g_stage(3);
        PoisonTables();
        g_stop();
        CHECK(g_giverSets + g_giveCalls == 0 && g_trapped == 0 && FreeLibrary(g_dll));
    }
}
