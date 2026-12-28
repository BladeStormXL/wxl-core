// SPDX-License-Identifier: GPL-3.0-or-later
// Modes of the stand-in for a 64-bit client (ClientStandIn.cpp, which includes this file once, after ClientLogin.hpp): the list of
// characters, its order and its limit, the answers of the server, the look and the name of a new character.

#pragma once

#include "wxl/abi/Characters.h"

namespace
{
    // ---- the client's side ----

    void (*g_listFn)(const ext_character_list*)      = nullptr;
    int (*g_answerFn)(const ext_character_answer*)   = nullptr;
    int                      g_listSets = 0, g_answerSets = 0, g_limitSets = 0, g_lookSets = 0;
    std::vector<uint64_t>    g_order;
    uint32_t                 g_limit = 10, g_lookMask = 0;
    std::array<uint8_t, 5>   g_lookBytes{};
    bool                     g_realmJoined = false;

    // The login, as far as its end goes: what the client is doing, and an end put off to its next frame.
    enum class Joined { None, Joining, World };
    Joined g_login = Joined::None;
    bool  g_inWork = false, g_endAsked = false;
    int   g_ends = 0, g_endCalls = 0; ///< done, and asked by the host
    void  TellList(uint32_t state, const std::vector<std::pair<uint64_t, std::string>>& characters = {}, int32_t code = 0);
    int   TellAnswer(uint32_t what, uint32_t result, int32_t code = 50, const char* token = nullptr);
    void  EndJoining()
    {
        g_login = Joined::None, ++g_ends;
        TellAnswer(WXL_CHARACTER_CREATION, WXL_CHARACTER_ENDED, -1);
        TellList(WXL_CHARACTERS_FAILED, {}, WXL_CHARACTERS_CANCELLED);
        TellList(WXL_CHARACTERS_EMPTIED);
        g_login = Joined::None; // begun inside
    }
    int EndConnection()
    {
        ++g_endCalls;
        if (g_login != Joined::Joining) return 0;
        if (g_inWork) g_endAsked = true;
        else EndJoining();
        return 1;
    }
    void LoginFrame()
    {
        if (std::exchange(g_endAsked, false) && g_login == Joined::Joining) EndJoining();
        g_frame();
    }

    ext_characters_api g_charactersApi = {
        sizeof(ext_characters_api), 1,
        [](void (*fn)(const ext_character_list*)) { return ++g_listSets, g_listFn = fn, 1; },
        [](const uint64_t* guids, uint32_t count) { return g_order.assign(guids, guids + count), 1; },
        [](uint32_t most) { return ++g_limitSets, g_limit = most, 1; },
        [](int (*fn)(const ext_character_answer*)) { return ++g_answerSets, g_answerFn = fn, 1; },
        [](const uint8_t* look, uint32_t mask) {
            ++g_lookSets, g_lookMask = mask;
            if (mask) std::copy_n(look, 5, g_lookBytes.begin());
            return 1;
        },
        [](const char* name, uint32_t* code, const char** token) {
            if (!g_realmJoined) return 0;
            const bool good = std::strlen(name) > 2;
            *code = good ? 87 : 89, *token = good ? "CHAR_NAME_SUCCESS" : "CHAR_NAME_TOO_SHORT";
            return 1;
        },
        &EndConnection,
    };

    /// Calls `fn` as the client calls a function it was given: its own code, and nothing lets a script error out.
    template <class F>
    void ByClient(F&& fn)
    {
        using Fn           = std::remove_reference_t<F>;
        const size_t depth = g.stack.size();
        const bool   work  = std::exchange(g_inWork, true);
        const int    answer = Protect(&g_state, 0, [](void*, void* user) { AsOwn([](void* p) { (*static_cast<Fn*>(p))(); }, user); return 0; }, &fn);
        g_inWork = work;
        CHECK(answer == 0 && g.stack.size() == depth);
        if (answer < 0) g.stack.pop_back();
    }

    /// The client tells a state: the characters a step apart that is not their size, all of it wiped once told.
    void TellList(uint32_t state, const std::vector<std::pair<uint64_t, std::string>>& characters, int32_t code)
    {
        if (!g_listFn) return;
        struct Longer
        {
            ext_character known;
            uint64_t      later[2];
        };
        std::vector<Longer> held(characters.size());
        std::deque<std::string> names;
        for (size_t i = 0; i < held.size(); ++i)
        {
            names.push_back(characters[i].second);
            held[i] = Longer{ ext_character{ sizeof(Longer), 571, characters[i].first, names.back().c_str(), 2, 3, 4, 5, 6, 7, 1, uint8_t(80 + i), 1, { 1, 2, 3, 4, 5 }, {} }, { ~0ull, ~0ull } };
        }
        char               account[] = "ACCOUNT";
        ext_character_list list      = { sizeof list, state, held.empty() ? nullptr : &held[0].known, uint32_t(held.size()), sizeof(Longer), code, 11, 12, 13, account };
        ByClient([&] { g_listFn(&list); });
        for (std::string& name : names) std::fill(name.begin(), name.end(), '?');
        std::fill_n(account, 7, '?');
        for (Longer& one : held) std::memset(&one, 0xCD, sizeof one);
        std::memset(&list, 0xCD, sizeof list);
    }
    int TellAnswer(uint32_t what, uint32_t result, int32_t code, const char* token)
    {
        if (!g_answerFn) return 0;
        const ext_character_answer answer = { sizeof answer, what, what == 1 ? 0 : 0x77ull, token, code, result };
        int                        said   = 0;
        ByClient([&] { said = g_answerFn(&answer); });
        return said;
    }

    // ---- the extensions' side ----

    struct ListHeard : Heard
    {
        std::vector<uint64_t> guids;
        std::string           all; ///< every field of the last one
    };
    void __cdecl OnListTold(void* user, const WXL_CharacterList* list)
    {
        auto& heard = *static_cast<ListHeard*>(user);
        g_told.push_back(heard.name + std::to_string(list->state) + (g_taint ? g_taint : ""));
        CHECK(list->structSize == sizeof *list && list->characterSize == sizeof(WXL_Character) && !list->characters == !list->count);
        std::ostringstream all;
        all << list->code << ' ' << list->region << ' ' << list->battlegroup << ' ' << list->realm << ' ' << list->account;
        heard.guids.clear();
        for (uint32_t i = 0; i < list->count; ++i)
        {
            const WXL_Character& c = list->characters[i];
            CHECK(c.structSize == sizeof c);
            heard.guids.push_back(c.guid);
            all << '|' << c.name << ' ' << c.map << ' ' << c.zone << ' ' << c.guild << ' ' << c.flags << ' ' << c.customize << ' ' << int(c.race) << ' '
                << int(c.classId) << ' ' << int(c.sex) << ' ' << int(c.level) << ' ' << int(c.firstLogin);
            for (const uint8_t byte : c.look) all << ' ' << int(byte);
        }
        heard.all = all.str();
        if (heard.does) heard.does();
        heard.all += "."; // reached
    }
    struct AnswerHeard : Heard
    {
        int                 shows = 0;
        WXL_CharacterAnswer last{};
    };
    int __cdecl OnAnswerTold(void* user, const WXL_CharacterAnswer* answer)
    {
        auto& heard = *static_cast<AnswerHeard*>(user);
        heard.last  = *answer;
        g_told.push_back(heard.name + std::to_string(answer->what) + std::to_string(answer->result));
        const_cast<WXL_CharacterAnswer*>(answer)->what = 99; // told to no one else
        if (heard.does) heard.does();
        return heard.shows;
    }

    /// The end of a login: done inside the call with all that is told of it, put off, refused, and after a fault.
    void EndOfLogin(const WXL_CharactersApi& api)
    {
        const auto end = [&](const char* who) {
            int said = -1;
            CHECK(As(who, [&] { said = api.EndConnection(); }));
            return said;
        };
        ListHeard   a, b, c;
        AnswerHeard answers;
        a.name = "a", b.name = "b", c.name = "c", answers.name = "a";
        for (const auto& [who, heard] : { std::pair("served-h", &a), std::pair("served-j", &c), std::pair("served-i", &b) })
            CHECK(As(who, [&, heard = heard] { CHECK(api.OnList(&OnListTold, heard) == WXL_OK); }));
        CHECK(As("served-h", [&] { CHECK(api.OnAnswer(&OnAnswerTold, &answers) == WXL_OK); }));

        CHECK(end("served-i") == WXL_E_DENIED && g_endCalls == 1 && g_ends == 0 && Told().empty()); // no login begun
        g_login = Joined::World;
        CHECK(end("served-i") == WXL_E_DENIED && g_login == Joined::World && g_ends == 0 && Told().empty());

        // A realm being joined: over as the call returns, all told inside it. One that asks again there changes nothing.
        g_login = Joined::Joining;
        b.does  = [&] { CHECK(api.EndConnection() == WXL_E_DENIED); };
        CHECK(end("served-i") == WXL_OK && g_login == Joined::None && g_ends == 1 && g_whoRuns() == 0);
        CHECK(Told() == All("a12", "a3", "c3", "b3", "a5", "c5", "b5") && b.all == "0 11 12 13 ACCOUNT." && !g_endAsked);
        b.does = nullptr;

        // From a function the client calls: done at its next frame, once however often it was asked.
        g_login = Joined::Joining;
        a.does  = [&] { CHECK(api.EndConnection() == WXL_OK && api.EndConnection() == WXL_OK && g_login == Joined::Joining); };
        TellList(WXL_CHARACTERS_ASKED);
        CHECK(Told() == All("a1", "c1", "b1") && g_ends == 1);
        a.does = nullptr;
        LoginFrame(), LoginFrame();
        CHECK(Told() == All("a12", "a3", "c3", "b3", "a5", "c5", "b5") && g_ends == 2 && g_login == Joined::None);
        // The way into the world began before that frame: dropped.
        g_login = Joined::Joining;
        a.does  = [&] { CHECK(api.EndConnection() == WXL_OK); };
        TellList(WXL_CHARACTERS_ASKED);
        a.does  = nullptr;
        g_login = Joined::World;
        LoginFrame();
        CHECK(Told() == All("a1", "c1", "b1") && g_ends == 2 && g_login == Joined::World);

        // A script error of one and a fault of another inside: the end is whole, the others are told, and who asked goes on.
        g_login = Joined::Joining;
        a.does  = [] { Error(nullptr, "from the end"); };
        c.does  = [] { *g_absent = 1; };
        CHECK(end("served-i") == WXL_OK && g_login == Joined::None && g_whoRuns() == 0);
        CHECK(Told() == All("a12", "a3", "c3", "b3", "a5", "b5") && Logged("extensions: 'served-j' is disabled: an access violation"));
        a.does = nullptr;
        // The one that asks faults in its own function: its call ends the login all the same.
        g_login = Joined::Joining;
        b.does  = [] { *g_absent = 1; };
        CHECK(end("served-i") == WXL_OK && g_login == Joined::None && Told() == All("a12", "a3", "b3", "a5"));
        g_login = Joined::Joining;
        CHECK(!As("served-i", [&] { api.EndConnection(); }) && g_login == Joined::Joining); // it is disabled
        const int calls = g_endCalls;
        CHECK(OnThread([&] { CHECK(api.EndConnection() == WXL_E_DENIED); }) && Logged("characters: EndConnection called by") && g_endCalls == calls);
        CHECK(end("served-h") == WXL_OK && g_login == Joined::None);
        CHECK(!As("served-h", [] { *g_absent = 1; }));
        Told();
        LoginFrame();
        CHECK(!g_listFn && !g_answerFn);
    }

    void CharacterScreens()
    {
        Serve("characters", g_charactersApi);
        for (const char* name : { "served-a", "served-b", "served-c", "served-d", "served-e", "served-f", "served-g" }) StageServed(name);
        CHECK(g_start(&g_api) == 1 && g_asked["characters"] == 1 && !Logged("host: no wxl.characters"));
        const auto* const found = Found<WXL_CharactersApi>(WXL_CHARACTERS_API_NAME);
        CHECK(found);
        if (!found) return;
        const WXL_CharactersApi& api = *found;
        CHECK(api.structSize == sizeof api && api.apiVersion == 1);
        g_whoRuns = Export<uint32_t (*)()>("served-a", "Test_Self");
        g_stage(1);
        g_stage(2);
        BuildInterface(1, { "SHOW" }, kGlueToc);
        Frames(2);
        // Nobody listens: the client is given nothing, since it would change an event of the scripts.
        CHECK(g_listSets == 0 && g_answerSets == 0 && g_limitSets == 0 && g_lookSets == 0);

        // ---- the list: all of it, to each ----
        ListHeard a, b, c, late;
        a.name = "a", b.name = "b", c.name = "c", late.name = "l";
        const auto listen = [&](const char* who, ListHeard& heard) { CHECK(As(who, [&] { CHECK(api.OnList(&OnListTold, &heard) == WXL_OK); })); };
        listen("served-a", a), listen("served-c", c), listen("served-b", b);
        CHECK(g_listFn && g_listSets == 1 && api.OnList(nullptr, &a) == WXL_E_INVALID_ARGUMENT);
        TellList(WXL_CHARACTERS_ARRIVED, { { 0x700000002ull, "One" }, { 5, "Two" } });
        CHECK(Told() == All("a2", "c2", "b2") && a.guids == std::vector<uint64_t>({ 0x700000002ull, 5 }));
        CHECK(a.all == "0 11 12 13 ACCOUNT|One 571 2 3 4 5 6 7 1 80 1 1 2 3 4 5|Two 571 2 3 4 5 6 7 1 81 1 1 2 3 4 5." && b.all == a.all && c.all == a.all);
        TellList(WXL_CHARACTERS_FAILED, {}, WXL_CHARACTERS_WRONG_LIST);
        CHECK(Told() == All("a3", "c3", "b3") && b.all == "45 11 12 13 ACCOUNT.");

        // One asks again inside: the next state comes to all after the one before, with the characters of its own.
        a.does = [&] {
            if (a.guids.empty()) return;
            TellList(WXL_CHARACTERS_ASKED), TellList(WXL_CHARACTERS_ARRIVED);
            CHECK(a.all.find("Two 571") != std::string::npos);
        };
        b.does = [&] { g_told.push_back(std::to_string(b.guids.size())); };
        TellList(WXL_CHARACTERS_ARRIVED, { { 1, "One" }, { 5, "Two" } });
        CHECK(Told() == All("a2", "c2", "b2", "2", "a1", "c1", "b1", "0", "a2", "c2", "b2", "0"));
        b.does = nullptr;
        // One that asks at each failure is stopped, and the next call is told as usual.
        a.does = [&] { TellList(WXL_CHARACTERS_FAILED, {}, 4); };
        TellList(WXL_CHARACTERS_FAILED, {}, 4);
        CHECK(Told().size() == 3 * 8 && Count("characters: the list is asked for again and again") == 1);
        // A script error of one, a fault of another and one that comes meanwhile: the rest is told, the last one from the next on.
        a.does = [&] {
            CHECK(As("served-d", [&] { CHECK(api.OnList(&OnListTold, &late) == WXL_OK); }));
            g_taint = "Addon";
            Error(nullptr, "from the list");
        };
        c.does = [] { *g_absent = 1; };
        TellList(WXL_CHARACTERS_SHOWN, { { 5, "Two" } });
        CHECK(Told() == All("a6", "c6", "b6") && g_whoRuns() == 0 && !g_taint);
        CHECK(Logged("WXL_CharacterListFn: 'served-a' let a script error out: Test.lua:7: from the list"));
        CHECK(Logged("extensions: 'served-c' is disabled: an access violation") && Logged("1 character list listeners"));
        a.does = nullptr;
        TellList(WXL_CHARACTERS_EMPTIED);
        CHECK(Told() == All("a5", "b5", "l5") && g_listSets == 1);

        // ---- the order and the limit: the last one, the largest; both stay ----
        const uint64_t two[] = { 5, 0x700000002ull };
        CHECK(As("served-e", [&] { CHECK(api.SetOrder(two, 2) == WXL_OK && api.SetLimit(60) == WXL_OK); }));
        CHECK(g_order == std::vector<uint64_t>({ 5, 0x700000002ull }) && g_limit == 60);
        CHECK(api.SetOrder(nullptr, 1) == WXL_E_INVALID_ARGUMENT && api.SetOrder(two, 256) == WXL_E_INVALID_ARGUMENT && g_order.size() == 2);
        for (const uint32_t wrong : { 0u, 9u, 256u }) CHECK(api.SetLimit(wrong) == WXL_E_INVALID_ARGUMENT);
        CHECK(As("served-b", [&] { CHECK(api.SetLimit(20) == WXL_OK && api.SetLimit(10) == WXL_OK); }) && g_limit == 60 && g_limitSets == 1);
        CHECK(!As("served-e", [&] { api.SetOrder(reinterpret_cast<const uint64_t*>(uintptr_t(16)), 2); })); // its fault, not the client's
        Frames(2);
        CHECK(Logged("extensions: 'served-e' is disabled: an access violation") && g_order.size() == 2 && g_limit == 60);
        CHECK(As("served-b", [&] { CHECK(api.SetLimit(255) == WXL_OK && api.SetOrder(two, 1) == WXL_OK); }) && g_limit == 255 && g_order.size() == 1);
        CHECK(As("served-a", [&] { CHECK(api.SetOrder(nullptr, 0) == WXL_OK); }) && g_order.empty());

        // ---- the answers ----
        AnswerHeard aa, ab, ad;
        aa.name = "a", ab.name = "b", ad.name = "d";
        for (const auto& [who, heard] : { std::pair("served-a", &aa), std::pair("served-d", &ad), std::pair("served-b", &ab) })
            CHECK(As(who, [&, heard = heard] { CHECK(api.OnAnswer(&OnAnswerTold, heard) == WXL_OK); }));
        CHECK(g_answerFn && g_answerSets == 1 && api.OnAnswer(nullptr, &aa) == WXL_E_INVALID_ARGUMENT);
        CHECK(TellAnswer(WXL_CHARACTER_CREATION, WXL_CHARACTER_REFUSED, 50, "CHAR_CREATE_NAME_IN_USE") == 0 && Told() == All("a10", "d10", "b10"));
        CHECK(ab.last.structSize == sizeof ab.last && ab.last.guid == 0 && ab.last.code == 50 && !std::strcmp(ab.last.token, "CHAR_CREATE_NAME_IN_USE"));
        ad.shows = 7; // one of them is enough, and the others hear it all the same
        CHECK(TellAnswer(WXL_CHARACTER_DELETION, WXL_CHARACTER_REFUSED) == 1 && Told() == All("a20", "d20", "b20") && ab.last.guid == 0x77 && !ab.last.token);
        // The end of another request and a state of the list inside one: straight on.
        aa.does = [&] {
            aa.does = nullptr;
            CHECK(TellAnswer(WXL_CHARACTER_FACTION, WXL_CHARACTER_ENDED, -1) == 1);
            TellList(WXL_CHARACTERS_ASKED);
        };
        TellAnswer(WXL_CHARACTER_RACE, WXL_CHARACTER_DONE);
        CHECK(Told() == All("a41", "a52", "d52", "b52", "a1", "b1", "l1", "d41", "b41") && ab.last.what == WXL_CHARACTER_RACE);
        // A script error is no answer; a fault neither, and the next one is asked.
        ad.does = [] { Error(nullptr, "from the answer"); };
        CHECK(TellAnswer(WXL_CHARACTER_CREATION, WXL_CHARACTER_REFUSED) == 0 && Told() == All("a10", "d10", "b10"));
        CHECK(Logged("WXL_CharacterAnswerFn: 'served-d' let a script error out") && g_whoRuns() == 0);
        ad.does  = [] { *g_absent = 1; };
        ab.shows = 1;
        CHECK(TellAnswer(WXL_CHARACTER_CREATION, WXL_CHARACTER_REFUSED) == 1 && Told() == All("a10", "d10", "b10"));
        CHECK(Logged("extensions: 'served-d' is disabled: an access violation") && Logged("1 character list listeners, 1 character answer listeners"));

        // ---- the look: the last one holds, another one's end or word changes nothing ----
        const uint8_t la[] = { 1, 2, 3, 4, 5 }, lb[] = { 6, 7, 8, 9, 10 };
        const auto    look = [&](const char* who, const uint8_t* bytes, uint32_t mask) {
            int said = -1;
            CHECK(As(who, [&] { said = api.SetCreationLook(bytes, mask); }));
            return said;
        };
        CHECK(look("served-a", nullptr, 0) == WXL_OK && g_lookSets == 0);
        CHECK(look("served-a", la, 3) == WXL_OK && g_lookMask == 3 && g_lookBytes[4] == 5);
        CHECK(look("served-b", nullptr, 0) == WXL_OK && g_lookMask == 3);
        CHECK(look("served-b", lb, 31) == WXL_OK && g_lookMask == 31 && g_lookBytes[0] == 6 && look("served-a", nullptr, 0) == WXL_OK && g_lookMask == 31);
        CHECK(look("served-b", nullptr, 1) == WXL_E_INVALID_ARGUMENT && look("served-b", lb, 32) == WXL_E_INVALID_ARGUMENT && g_lookMask == 31);
        CHECK(look("served-b", nullptr, 0) == WXL_OK && g_lookMask == 0 && look("served-b", lb, 4) == WXL_OK);
        // The end of one whose look holds, and another's look before the next frame: that one stays.
        CHECK(look("served-f", la, 3) == WXL_OK && !As("served-f", [] { *g_absent = 1; }) && g_lookMask == 3 && look("served-b", lb, 4) == WXL_OK);
        Frames(2);
        CHECK(g_lookMask == 4 && g_lookBytes[0] == 6);
        // The end of one whose look another's has replaced.
        CHECK(look("served-g", la, 3) == WXL_OK && look("served-b", lb, 4) == WXL_OK && !As("served-g", [] { *g_absent = 1; }));
        Frames(2);
        CHECK(g_lookMask == 4 && g_lookBytes[0] == 6 && Count("1 looks of a creation") == 1);

        // ---- the name ----
        uint32_t    code  = 7;
        const char* token = nullptr;
        CHECK(api.CheckName("Good", &code, &token) == WXL_E_NOT_FOUND && code == 7 && !token && api.CheckName(nullptr, &code, &token) == WXL_E_INVALID_ARGUMENT);
        g_realmJoined = true;
        CHECK(api.CheckName("Good", &code, &token) == WXL_OK && code == WXL_CHARACTER_NAME_GOOD);
        CHECK(api.CheckName("x", nullptr, &token) == WXL_OK && !std::strcmp(token, "CHAR_NAME_TOO_SHORT") && api.CheckName("x", &code, nullptr) == WXL_OK && code == 89);

        // ---- another thread ----
        CHECK(OnThread([&] {
            CHECK(api.OnList(&OnListTold, &a) == WXL_E_DENIED && api.OnAnswer(&OnAnswerTold, &aa) == WXL_E_DENIED && api.SetOrder(two, 2) == WXL_E_DENIED &&
                  api.SetLimit(30) == WXL_E_DENIED && api.SetCreationLook(la, 1) == WXL_E_DENIED && api.CheckName("Good", &code, &token) == WXL_E_DENIED);
        }) && Count("off the main thread: refused") == 6);

        // ---- the ends: the client is told from the frame, and only of what no one needs any more ----
        const int lookSets = g_lookSets;
        CHECK(!As("served-b", [] { *g_absent = 1; }) && g_lookMask == 4 && g_lookSets == lookSets);
        CHECK(Logged("1 character list listeners, 1 character answer listeners, 1 looks of a creation"));
        Frames(2);
        CHECK(g_lookMask == 0 && g_lookSets == lookSets + 1 && g_listFn && g_answerFn);
        CHECK(!As("served-a", [] { *g_absent = 1; }) && g_listFn && g_answerFn);
        TellList(WXL_CHARACTERS_ASKED);
        CHECK(Told().empty() && TellAnswer(WXL_CHARACTER_CREATION, WXL_CHARACTER_REFUSED) == 0);
        Frames(2);
        CHECK(!g_listFn && !g_answerFn && g_listSets == 2 && g_answerSets == 2 && g_limit == 255);
        CHECK(As("served-a", [&] { api.SetLimit(30); }) == false && api.SetLimit(30) == WXL_OK);

        CHECK(api.OnList(&OnListTold, &a) == WXL_OK && g_listFn && api.SetCreationLook(la, 1) == WXL_OK);
        g_stage(3);
        CHECK(!g_listFn && !g_answerFn && g_lookMask == 0 && Told().empty());
        PoisonTables();
        CHECK(api.SetOrder(two, 2) == WXL_E_DENIED && api.CheckName("Good", &code, &token) == WXL_E_DENIED && api.OnList(&OnListTold, &a) == WXL_E_DENIED &&
              api.EndConnection() == WXL_E_DENIED);
        g_stop();
        CHECK(g_trapped == 0 && g_wrongUses == 0 && FreeLibrary(g_dll));
    }

    /// The end of a login, and a client from before it: the service is there, its table ends before that member, the rest is as it was.
    void CharacterScreensEnd(bool older)
    {
        Serve("characters", g_charactersApi);
        if (older) g_charactersApi.struct_size = offsetof(ext_characters_api, end_connection);
        for (const char* name : { "served-a", "served-h", "served-i", "served-j" }) StageServed(name);
        CHECK(g_start(&g_api) == 1 && !Logged("host: no wxl.characters"));
        const auto* const api = Found<WXL_CharactersApi>(WXL_CHARACTERS_API_NAME);
        CHECK(api && api->structSize == (older ? offsetof(WXL_CharactersApi, EndConnection) : sizeof *api));
        if (!api) return;
        g_whoRuns = Export<uint32_t (*)()>("served-a", "Test_Self");
        g_stage(1);
        g_stage(2);
        BuildInterface(1, { "SHOW" }, kGlueToc);
        Frames(2);
        if (older)
        {
            g_login = Joined::Joining;
            CHECK(api->EndConnection() == WXL_E_UNSUPPORTED && api->SetLimit(60) == WXL_OK && g_limit == 60 && g_login == Joined::Joining);
        }
        else EndOfLogin(*api);
        g_stage(3);
        PoisonTables();
        CHECK(api->EndConnection() == WXL_E_DENIED);
        g_stop();
        CHECK((!older || g_endCalls == 0) && g_trapped == 0 && g_wrongUses == 0 && FreeLibrary(g_dll));
    }

    /// A client without the table, or with a shorter one: no service, one line that is no warning.
    void CharacterScreensNone(bool shorter)
    {
        if (shorter) Serve("characters", g_charactersApi), g_charactersApi.struct_size = offsetof(ext_characters_api, check_name);
        StageServed("served-a");
        CHECK(g_start(&g_api) == 1 && !Found<WXL_CharactersApi>(WXL_CHARACTERS_API_NAME));
        CHECK(Count("host: no wxl.characters: the client lacks the \"characters\" table") == 1 && Count("] WARN: ") == 1 /* the name of served-a */);
        g_stage(1);
        g_stage(2);
        BuildInterface(1, { "SHOW" }, kGlueToc);
        Frames(2);
        g_stage(3);
        PoisonTables();
        g_stop();
        CHECK(g_listSets + g_answerSets + g_limitSets + g_lookSets == 0 && g_trapped == 0 && FreeLibrary(g_dll));
    }
}
