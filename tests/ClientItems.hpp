// SPDX-License-Identifier: GPL-3.0-or-later
// Modes of the stand-in for a 64-bit client (ClientStandIn.cpp, which includes this file once, after ClientModels.hpp): items, and a
// client that refuses its functions of the main thread for the time of one call, for ClientAmounts.hpp too.

#pragma once

#include "wxl/Events.hpp"
#include "wxl/abi/Files.h"
#include "wxl/abi/Items.h"
#include "wxl/abi/Lua.h"
#include "wxl/abi/LuaValues.h"
#include "wxl/abi/Net.h"
#include "wxl/abi/Progress.h"
#include "wxl/abi/Settings.h"
#include "wxl/abi/Storage.h"
#include "wxl/abi/Xml.h"

namespace
{
    // ---- the client's side of the items ----

    using ItemAnswerFn = int (*)(uint32_t id, uint32_t what, uint32_t flags, const uint8_t* tail, uint32_t size);
    using ItemLineFn   = int (*)(uint32_t id, char* text, uint32_t size, uint32_t* argb);

    ItemAnswerFn                  g_itemAnswer = nullptr;
    ItemLineFn                    g_itemLine   = nullptr;
    std::pair<uint32_t, uint32_t> g_volatile;
    bool                          g_volatileRefuses = false;
    int                           g_itemAnswerSets = 0, g_volatileSets = 0, g_lineSets = 0;

    ext_items_api g_itemsApi = {
        sizeof(ext_items_api),
        1,
        [](ItemAnswerFn fn) { return ++g_itemAnswerSets, g_itemAnswer = fn, 1; },
        [](uint32_t first, uint32_t last)
        { return ++g_volatileSets, first > last || g_volatileRefuses ? 0 : (g_volatile = { first, last }, 1); },
        [](ItemLineFn fn) { return ++g_lineSets, g_itemLine = fn, 1; },
    };

    /// The server answers: the bytes are the client's own, wiped once told. Whether the item stays off the disk.
    int AnswerItem(uint32_t id, uint32_t what, uint32_t flags, std::vector<uint8_t> tail)
    {
        int said = 0;
        if (!g_itemAnswer) return -1;
        ByClient([&] { said = g_itemAnswer(id, what, flags, tail.empty() ? nullptr : tail.data(), uint32_t(tail.size())); });
        std::fill(tail.begin(), tail.end(), uint8_t(0xDD));
        return said;
    }

    // ---- the client's side of the amounts (ClientAmounts.hpp) ----

    using AmountTextFn   = int (*)(uint32_t enchantment, const char* name, int32_t value, char* out, uint32_t size);
    using AmountPointsFn = int (*)(ext_effect_points* points);

    /// What the client copied of the factors; none, and the numbers are real.
    struct ShownFactors
    {
        std::vector<double> factors;
        uint32_t            flags = 0;
        std::string         separators;
        bool                operator==(const ShownFactors&) const = default;
    };
    ShownFactors   g_shownFactors;
    AmountTextFn   g_amountText   = nullptr;
    AmountPointsFn g_amountPoints = nullptr;
    int            g_factorSets = 0, g_amountTextSets = 0, g_amountPointSets = 0;
    bool           g_amountsRefuse = false;

    ext_amounts_api g_amountsApi = {
        sizeof(ext_amounts_api), 1,
        [](const ext_amount_factors* given) {
            ++g_factorSets;
            if (g_amountsRefuse) return 0;
            g_shownFactors = {};
            if (!given) return 1;
            CHECK(given->struct_size == sizeof *given && given->count == 14 && given->flags < 4 && given->thousands && given->decimal);
            g_shownFactors.factors.assign(given->factors, given->factors + given->count);
            g_shownFactors.flags      = given->flags;
            g_shownFactors.separators = std::string(given->thousands) + "|" + given->decimal;
            return 1;
        },
        [](AmountTextFn fn) { return ++g_amountTextSets, g_amountsRefuse ? 0 : (g_amountText = fn, 1); },
        [](AmountPointsFn fn) { return ++g_amountPointSets, g_amountsRefuse ? 0 : (g_amountPoints = fn, 1); },
    };

    // ---- a client that refuses ----

    std::map<std::string, int> g_refusals; ///< calls that reached a table while it refused

    template <class Table>
    class Refusing
    {
    public:
        Refusing(const char* name, Table& table) : table_(table), kept_(table)
        {
            g_name       = name;
            auto** slots = reinterpret_cast<uintptr_t (**)()>(reinterpret_cast<char*>(&table) + 8);
            for (size_t i = 0; i < (sizeof(Table) - 8) / sizeof(void*); ++i) slots[i] = [] { return ++g_refusals[g_name], uintptr_t{ 0 }; };
        }
        ~Refusing() { table_ = kept_; }

    private:
        inline static const char* g_name = "";
        Table&                    table_;
        const Table               kept_;
    };

    struct ItemRow
    {
        int         said = 0;
        std::string text;
        uint32_t    argb = 0;
        bool        operator==(const ItemRow&) const = default;
    };
    ItemRow Row(int said, const std::string& text, uint32_t argb) { return ItemRow{ said, text, argb }; }

    /// While one is there every table refuses but "rows" and "progress".
    struct RefusingAll
    {
        Refusing<decltype(g_lua)>           a{ "lua", g_lua };
        Refusing<decltype(g_interface)>     b{ "interface", g_interface };
        Refusing<decltype(g_net)>           c{ "net", g_net };
        Refusing<decltype(g_files)>         d{ "files", g_files };
        Refusing<decltype(g_widgets)>       e{ "widgets", g_widgets };
        Refusing<decltype(g_objectsApi)>    f{ "objects", g_objectsApi };
        Refusing<decltype(g_xmlApi)>        h{ "xml", g_xmlApi };
        Refusing<decltype(g_looksApi)>      i{ "looks", g_looksApi };
        Refusing<decltype(g_drawingApi)>    j{ "drawing", g_drawingApi };
        Refusing<decltype(g_charactersApi)> k{ "characters", g_charactersApi };
        Refusing<decltype(g_variablesApi)>  l{ "variables", g_variablesApi };
        Refusing<decltype(g_spellsApi)>     m{ "spells", g_spellsApi };
        Refusing<decltype(g_itemsApi)>      n{ "items", g_itemsApi };
        Refusing<decltype(g_amountsApi)>    o{ "amounts", g_amountsApi };

        RefusingAll()
        {
            g_lua.type    = [](void*, int) { return -1; };
            g_lua.protect = [](void*, int, ext_lua_fn, void*) { return -1; };
        }
    };

    /// The tooltip of an item is written.
    ItemRow TooltipOf(uint32_t id)
    {
        ItemRow line;
        if (!g_itemLine) return line;
        const RefusingAll refusing;
        char text[1024 + 8];
        std::memset(text, '?', sizeof text);
        text[0]   = 0;
        line.argb = 0xFFFFFFFFu;
        line.said = g_itemLine(id, text, 1024, &line.argb);
        CHECK(std::all_of(text + 1024, std::end(text), [](char one) { return one == '?'; }) && std::memchr(text, 0, 1024));
        text[1023] = 0;
        line.text  = text;
        return line;
    }

    // ---- the extensions' side ----

    struct ItemHeard : Heard
    {
        int                                        keepOff = 0;
        std::function<void(const WXL_ItemAnswer&)> with;
    };
    int __cdecl OnItemAnswer(void* user, const WXL_ItemAnswer* answer)
    {
        auto&       heard = *static_cast<ItemHeard*>(user);
        std::string bytes;
        for (uint32_t i = 0; i < answer->size; ++i) bytes += char('0' + answer->tail[i]);
        g_told.push_back(heard.name + std::to_string(answer->id) + "/" + std::to_string(answer->what) + "/" +
                         std::to_string(answer->flags) + "/" + bytes + (g_taint ? g_taint : ""));
        CHECK(answer->structSize == sizeof *answer && answer->reserved == 0 && !answer->tail == !answer->size);
        if (heard.with) heard.with(*answer);
        if (heard.does) heard.does();
        return heard.keepOff;
    }

    struct Liner
    {
        std::string           text;
        uint32_t              argb = 0; ///< 0: the colour is left as it came
        int                   said = 1;
        std::function<void()> does;
    };
    int __cdecl OnItemLine(void* user, uint32_t id, char* text, uint32_t size, uint32_t* argb)
    {
        const auto& liner = *static_cast<Liner*>(user);
        CHECK(size == WXL_ITEM_LINE_TEXT && *argb == 0xFFFFFFFFu && std::all_of(text, text + size, [](char one) { return !one; }));
        if (id == 7) return 0;
        // One that is too long fills all of its room, and leaves out the zero.
        std::memcpy(text, liner.text.data(), (std::min)(size_t{ size }, liner.text.size()));
        if (liner.argb) *argb = liner.argb;
        if (liner.does) liner.does();
        return liner.said;
    }

    void Items()
    {
        Serve("items", g_itemsApi);
        Serve("characters", g_charactersApi);
        Serve("variables", g_variablesApi);
        Serve("spells", g_spellsApi);
        g_draws = true;
        for (const char* name : { "served-a", "served-b", "served-c", "served-d", "served-e", "served-f" }) StageServed(name);
        CHECK(g_start(&g_api) == 1 && g_asked["items"] == 1 && !Logged("host: no wxl.items"));
        const auto* const found = Found<WXL_ItemsApi>(WXL_ITEMS_API_NAME);
        CHECK(found);
        if (!found) return;
        const WXL_ItemsApi& api = *found;
        CHECK(api.structSize == sizeof api && api.apiVersion == 1);
        const auto ask = [&](const char* who, auto&& call) {
            int said = -1;
            CHECK(As(who, [&] { said = call(); }));
            return said;
        };
        const auto range = [&](const char* who, uint32_t first, uint32_t last)
        { return ask(who, [&] { return api.SetVolatile(first, last); }); };
        const auto hear  = [&](const char* who, ItemHeard& heard) { return ask(who, [&] { return api.OnAnswer(&OnItemAnswer, &heard); }); };
        const auto write = [&](const char* who, Liner& liner) { return ask(who, [&] { return api.OnNameLine(&OnItemLine, &liner); }); };
        const auto holds = [](uint32_t first, uint32_t last) { return g_volatile == std::pair(first, last); };
        const auto ends  = [](const char* who) { return !As(who, [] { *g_absent = 1; }); };

        // ---- the range: asked at the start, before the client reads its file ----
        CHECK(range("served-a", 2000000, 2999999) == WXL_OK && holds(2000000, 2999999) && g_volatileSets == 1);
        g_stage(1);
        g_stage(2);
        BuildInterface(1, { "SHOW" }, kGlueToc);
        Frames(2);
        CHECK(range("served-a", 2000000, 2999999) == WXL_OK && g_volatileSets == 1 && range("served-a", 5, 4) == WXL_E_INVALID_ARGUMENT &&
              g_volatileSets == 1);
        // One more that touches it, one inside, one that would leave a gap: the client has one range, with all of them.
        CHECK(range("served-b", 3000000, 3000010) == WXL_OK && holds(2000000, 3000010));
        CHECK(range("served-c", 2500000, 2500000) == WXL_OK && holds(2000000, 3000010) && g_volatileSets == 2);
        CHECK(range("served-c", 3000012, 3000020) == WXL_E_DENIED && holds(2000000, 3000010) && g_volatileSets == 2);
        CHECK(Logged("items: the range 3000012 to 3000020 of 'served-c' would leave a gap in 2000000 to 3000020, that of all the "
                     "extensions: refused"));
        CHECK(range("served-c", 1, 1999998) == WXL_E_DENIED && range("served-c", 3000011, 0xFFFFFFFFu) == WXL_OK &&
              holds(2000000, 0xFFFFFFFFu));
        CHECK(range("served-d", 1, 5) == WXL_E_DENIED && range("served-d", 0, 1999999) == WXL_OK && holds(0, 0xFFFFFFFFu));
        CHECK(range("served-d", 0, 0) == WXL_OK && range("served-d", 0, 0) == WXL_OK && holds(2000000, 0xFFFFFFFFu));
        // What was refused is not kept: the one before holds.
        CHECK(range("served-c", 3000011, 3000020) == WXL_OK && holds(2000000, 3000020) &&
              range("served-c", 5000000, 5000001) == WXL_E_DENIED && holds(2000000, 3000020));
        g_volatileRefuses = true;
        CHECK(range("served-d", 0, 1999999) == WXL_E_DENIED);
        g_volatileRefuses = false;
        Frames(1);
        CHECK(holds(2000000, 3000020));
        // The middle one ends: told from the frame, and the range goes on over the gap; one that fills it again is taken.
        int sets = g_volatileSets;
        CHECK(ends("served-b") && LineWith("extensions: 'served-b' is disabled").find("taken back: 1 item ranges") != std::string::npos &&
              g_volatileSets == sets);
        Frames(3);
        CHECK(holds(2000000, 3000020) && g_volatileSets == sets &&
              Count("items: the range 2000000 to 3000020 goes on over the numbers an extension no longer asks for") == 1);
        CHECK(range("served-a", 1999999, 2999999) == WXL_E_DENIED && range("served-d", 3000000, 3000010) == WXL_OK &&
              holds(2000000, 3000020));
        CHECK(range("served-d", 0, 0) == WXL_OK && Count("goes on over the numbers") == 2);
        // The last one: its end is told from the frame.
        CHECK(range("served-c", 0, 0) == WXL_OK && holds(2000000, 2999999) && range("served-c", 2999999, 3000001) == WXL_OK);

        // ---- the answers ----
        ItemHeard a{ { "a", nullptr }, 0, nullptr }, c{ { "c", nullptr }, 0, nullptr }, d{ { "d", nullptr }, 0, nullptr };
        CHECK(!g_itemAnswer && hear("served-a", a) == WXL_OK && hear("served-c", c) == WXL_OK && hear("served-d", d) == WXL_OK &&
              g_itemAnswerSets == 1 && g_itemAnswer);
        CHECK(ask("served-a", [&] { return api.OnAnswer(nullptr, &a); }) == WXL_E_INVALID_ARGUMENT);
        CHECK(AnswerItem(25, 1, 0x40, { 1, 2, 3 }) == 0 && Told() == All("a25/1/64/123", "c25/1/64/123", "d25/1/64/123"));
        CHECK(AnswerItem(2000001, 2, 0, {}) == 0 && Told() == All("a2000001/2/0/", "c2000001/2/0/", "d2000001/2/0/"));
        // One says so, and the item stays off the disk, whichever it is and however it says it.
        for (ItemHeard* one : { &a, &c, &d })
        {
            one->keepOff = one == &c ? 0x100 : -1;
            CHECK(AnswerItem(25, 1, 0, {}) == 1 && Told().size() == 3);
            one->keepOff = 0;
        }
        // One changes what it was handed, one lets a script error out with a taint in place: nothing of it for the next.
        a.with = [](const WXL_ItemAnswer& answer) { const_cast<WXL_ItemAnswer&>(answer).id = 99; };
        c.does = [] { g_taint = "Addon", Error(nullptr, "from an answer"); };
        d.keepOff = 1;
        CHECK(AnswerItem(26, 1, 0, { 4 }) == 1 && Told() == All("a26/1/0/4", "c26/1/0/4", "d26/1/0/4") && !g_taint);
        CHECK(Logged("WXL_ItemsApi::OnAnswer: 'served-c' let a script error out: Test.lua:7: from an answer"));
        // One that hears an answer while it hears another, and fails in one of the two each time: said once, until a whole run goes well.
        {
            const auto lines = [] { return Count("WXL_ItemsApi::OnAnswer: 'served-c' let a script error out: Test.lua:7: from an answer"); };
            static int fails, deep;
            deep   = 0;
            c.does = [] {
                const int run = ++deep; // 1 the outer, 2 the inner
                if (run == 1) AnswerItem(26, 1, 0, {});
                deep = run - 1;
                if (fails == run) Error(nullptr, "from an answer");
            };
            const auto told = [&](int which, int times) {
                for (fails = which; times--;) AnswerItem(26, 1, 0, {});
                return lines();
            };
            const auto before = lines();
            CHECK(told(1, 3) == before && told(2, 3) == before && told(0, 1) == before && told(2, 3) == before + 1 && told(1, 2) == before + 1);
            Told();
        }
        // It may ask of the client there, as anywhere: the range, a line, one more that hears the next answer.
        ItemHeard late{ { "l", nullptr }, 0, nullptr };
        a.with = nullptr;
        a.does = [&] { CHECK(api.SetVolatile(1999990, 2999999) == WXL_OK && api.OnAnswer(&OnItemAnswer, &late) == WXL_OK); };
        c.does = nullptr;
        CHECK(AnswerItem(27, 1, 0, {}) == 1 && holds(1999990, 3000001) && Told() == All("a27/1/0/", "c27/1/0/", "d27/1/0/"));
        a.does = nullptr;
        // A fault: that one alone is stopped, and the others hear the same answer.
        c.does = [] { *g_absent = 1; };
        CHECK(AnswerItem(28, 1, 0, {}) == 1 && Told() == All("a28/1/0/", "c28/1/0/", "d28/1/0/", "l28/1/0/"));
        CHECK(LineWith("extensions: 'served-c' is disabled").find("taken back: 1 item ranges, 1 item listeners") != std::string::npos &&
              holds(1999990, 3000001));
        Frames(1);
        CHECK(holds(1999990, 2999999) && g_itemAnswerSets == 1 && AnswerItem(28, 1, 0, {}) == 1 &&
              Told() == All("a28/1/0/", "d28/1/0/", "l28/1/0/"));

        // ---- the lines ----
        Liner first{ "Rare", 0xFF1EFF00u, 1, nullptr }, second{ "Item Level 200", 0xFFFFD100u, 1, nullptr }, third{ "Best", 0, 1, nullptr };
        CHECK(!g_itemLine && write("served-a", first) == WXL_OK && g_itemLine && TooltipOf(25) == Row(1, "Rare", 0xFF1EFF00u) &&
              TooltipOf(7) == Row(0, "", 0xFFFFFFFFu));
        CHECK(write("served-d", second) == WXL_OK && write("served-e", third) == WXL_OK && g_lineSets == 1);
        CHECK(ask("served-a", [&] { return api.OnNameLine(nullptr, &a); }) == WXL_E_INVALID_ARGUMENT);
        CHECK(TooltipOf(25) == Row(1, "Rare\n|cFFFFD100Item Level 200|r\n|cFFFFFFFFBest|r", 0xFF1EFF00u));
        // One that has none, one that says no: the first of those left gives the colour.
        first.said = 0;
        CHECK(TooltipOf(25) == Row(1, "Item Level 200\n|cFFFFFFFFBest|r", 0xFFFFD100u));
        second.text.clear();
        CHECK(TooltipOf(25) == Row(1, "Best", 0xFFFFFFFFu));
        third.said = 0;
        CHECK(TooltipOf(25) == Row(0, "", 0xFFFFFFFFu));
        first.said = third.said = -1;
        // The room: 1023 bytes for all, and the row with its codes has to fit whole.
        first.text.assign(2000, 'x');
        CHECK(TooltipOf(25) == Row(1, std::string(1023, 'x'), 0xFF1EFF00u) && Count("has no room under those before it: left out") == 1 &&
              Logged("items: the line of 'served-e' for item 25"));
        const std::string row = "\n|cFFFFFFFFBest|r";
        first.text.assign(1023 - row.size(), 'x');
        CHECK(TooltipOf(25).text == first.text + row);
        first.text += 'x';
        CHECK(TooltipOf(25).text == first.text && Count("left out") == 1);
        first.text = "Rare", second.text = "Item Level 200";
        CHECK(g_refusals.size() == 1 && g_refusals["lua"] > 0); // the host asked for the script state alone, and there was none

        // ---- inside a line every service refuses by itself, but for those of any thread ----
        g_refusals.clear();
        const auto* const ui         = Found<WXL_InterfaceApi>(WXL_INTERFACE_API_NAME);
        const auto* const script     = Found<WXL_ScriptApi>(WXL_SCRIPT_API_NAME);
        const auto* const values     = Found<WXL_LuaValuesApi>(WXL_LUA_VALUES_API_NAME);
        const auto* const words      = Found<WXL_XmlApi>(WXL_XML_API_NAME);
        const auto* const net        = Found<WXL_NetApi>(WXL_NET_API_NAME);
        const auto* const files      = Found<WXL_FilesApi>(WXL_FILES_API_NAME);
        const auto* const storage    = Found<WXL_StorageApi>("wxl.storage");
        const auto* const looks      = Found<WXL_CharacterLookApi>(WXL_CHARACTER_LOOK_API_NAME);
        const auto* const drawing    = Found<WXL_DrawingApi>(WXL_DRAWING_API_NAME);
        const auto* const characters = Found<WXL_CharactersApi>(WXL_CHARACTERS_API_NAME);
        const auto* const variables  = Found<WXL_VariablesApi>(WXL_VARIABLES_API_NAME);
        const auto* const spells     = Found<WXL_SpellsApi>(WXL_SPELLS_API_NAME);
        const auto* const ecs        = Found<WXL_EcsApi>(WXL_ECS_API_NAME);
        const auto* const progress   = Found<WXL_ProgressApi>(WXL_PROGRESS_API_NAME);
        const bool all = ui && script && values && words && net && files && storage && looks && drawing && characters && variables &&
                         spells && ecs && progress;
        CHECK(all);
        if (!all) return;
        CHECK(!Logged("while the tooltip of an item is written"));
        bool inside = false;
        const auto everything = [&] {
            inside = true;
            const WXL_ByteSink  sink{ nullptr, [](void*, const void*, unsigned) {} };
            WXL_InterfaceEvent  event = 0;
            const WXL_LuaValue* read  = nullptr;
            uint32_t            count = 0;
            char                out[16];
            const char*         token = nullptr;
            const WXL_EcsTable* table = nullptr;
            uint32_t            code  = 0;
            const uint32_t      tool  = 2;
            const WXL_LookChoice choice{};
            CHECK(ui->AddEvent("LATE_EVENT", WXL_INTERFACE_GLUE, &event) == WXL_E_DENIED &&
                  ui->AddScript("late", "x", 1, 1) == WXL_E_DENIED);
            CHECK(ui->LoadFiles(nullptr, 0, nullptr, nullptr) != WXL_OK && !ui->EventReady(1));
            CHECK(script->AddFunction("Late", [](WXL_ScriptCall*) {}) == WXL_E_DENIED && !script->WidgetAlive(1) &&
                  !script->FunctionAlive(1) && !script->MouseFocus());
            CHECK(!script->FunctionCall(1, nullptr, 0) && script->ModelDisplay(1, 1) != WXL_OK);
            CHECK(values->ReadValue(&g_state, 1, 1, 1, &read, &count) != WXL_OK && !values->IsSecure(&g_state));
            CHECK(!words->NodeName(nullptr));
            CHECK(net->Send(1, "x", 1) == WXL_E_DENIED && files->Read("Data\\note.txt", 100, &sink) == WXL_E_DENIED);
            CHECK(files->List("Interface", [](void*, const char*, int) {}, nullptr) == WXL_E_DENIED);
            storage->RegisterClientRedirect([](const char*, char*, uint32_t) { return 0; });
            CHECK(looks->Set(1, &choice, 1, "late") == 0 && drawing->Clip(1, 1) == 0 && !drawing->Can(WXL_DRAWING_CLIPPING));
            CHECK(characters->SetLimit(WXL_CHARACTERS_MAX) == WXL_E_DENIED && characters->CheckName("Late", &code, &token) == WXL_E_DENIED);
            CHECK(variables->Get("late", out, sizeof out) == 0 && variables->Set("late", "1") == WXL_E_DENIED);
            CHECK(spells->SetHeldTools(&tool, 1) == WXL_E_DENIED && spells->Replacement(133) == 0);
            CHECK(ecs->Open(&table) == WXL_E_DENIED && !table);
            CHECK(api.SetVolatile(1, 2) == WXL_E_DENIED && api.OnAnswer(&OnItemAnswer, &a) == WXL_E_DENIED &&
                  api.OnNameLine(&OnItemLine, &first) == WXL_E_DENIED);
            WXL_ProgressDesc   desc{ sizeof(WXL_ProgressDesc) };
            WXL_ProgressHandle handle{};
            desc.titleUtf8 = "Late";
            CHECK(progress->Open(&desc, &handle) == 1);
            progress->Close(handle);
        };
        first.does = everything;
        CHECK(TooltipOf(25).said == 1 && inside);
        for (const auto& [name, calls] : g_refusals) std::printf("  reached \"%s\" %d time(s) while it refused\n", name.c_str(), calls);
        CHECK(g_refusals.size() == 1 && g_refusals["lua"] == 3);
        for (const char* line :
             { "interface: AddEvent called by 'served-a' while the", "interface: LoadFiles called by 'served-a' while the",
               "net: Send of 0x1 called by 'served-a' while the", "files: Read of 'Data\\note.txt' called by 'served-a' while the",
               "storage: a redirect registered while the", "lua-values: ReadValue called by 'served-a' while the",
               "looks: Set called by 'served-a' while the", "drawing: Clip called by 'served-a' while the",
               "characters: SetLimit called by 'served-a' while the", "variables: Set called by 'served-a' while the",
               "spells: SetHeldTools called by 'served-a' while the", "items: SetVolatile called by 'served-a' while the" })
            if (!static_cast<bool>(Logged(std::string(line) + " tooltip of an item is written"))) std::printf("FAIL no line \"%s\"\n", line), ++g_failures;
        CHECK(!Logged("off the main thread") && !Logged("is disabled: an access violation in WXL_ItemsApi::OnNameLine"));
        first.does = nullptr;
        // Once it is written they serve again.
        CHECK(ask("served-a", [&] { return variables->Declare("late", "0", 1); }) == WXL_OK &&
              ask("served-a", [&] { return api.SetVolatile(2000000, 2999999); }) == WXL_OK);

        // ---- a fault in a line: the others are shown, and what it holds waits for the frame ----
        CHECK(range("served-d", 3000000, 3000005) == WXL_OK && holds(2000000, 3000005));
        second.does = [] { *g_absent = 1; };
        g_refusals.clear();
        CHECK(TooltipOf(25) == Row(1, "Rare\n|cFFFFFFFFBest|r", 0xFF1EFF00u));
        CHECK(LineWith("extensions: 'served-d' is disabled")
                  .find("in WXL_ItemsApi::OnNameLine; what it holds is taken back at the next frame") != std::string::npos);
        CHECK(!Logged("disabled while the client refused its functions") && holds(2000000, 3000005) && g_refusals.size() == 1);
        CHECK(TooltipOf(25) == Row(1, "Rare\n|cFFFFFFFFBest|r", 0xFF1EFF00u) && AnswerItem(30, 1, 0, {}) == 0 &&
              Told() == All("a30/1/0/", "l30/1/0/"));
        Frames(1);
        CHECK(Logged(
                  "extensions: 'served-d', disabled while the client refused its functions: taken back: 1 item ranges, 2 item listeners") &&
              holds(2000000, 2999999));
        CHECK(!Logged("disabled on another thread"));

        // ---- another thread ----
        const int before = g_itemAnswerSets + g_volatileSets + g_lineSets;
        CHECK(OnThread(
                  [&]
                  {
                      CHECK(api.OnAnswer(&OnItemAnswer, &a) == WXL_E_DENIED && api.SetVolatile(1, 2) == WXL_E_DENIED &&
                            api.OnNameLine(&OnItemLine, &first) == WXL_E_DENIED);
                  }) &&
              Count("off the main thread: refused") == 3 && before == g_itemAnswerSets + g_volatileSets + g_lineSets);

        // ---- the ends: the functions go from the frame, with the last that listens ----
        CHECK(ends("served-e") && g_itemLine && TooltipOf(25) == Row(1, "Rare", 0xFF1EFF00u));
        CHECK(ends("served-a") && g_itemLine && g_itemAnswer && holds(2000000, 2999999) && TooltipOf(25).said == 0 &&
              AnswerItem(31, 1, 0, {}) == 0 && Told().empty());
        Frames(2);
        CHECK(!g_itemLine && !g_itemAnswer && holds(0, 0) && g_lineSets == 2 && g_itemAnswerSets == 2);
        // One that is left when the client closes.
        ItemHeard f{ { "f", nullptr }, 0, nullptr };
        CHECK(range("served-f", 10, 20) == WXL_OK && hear("served-f", f) == WXL_OK && write("served-f", first) == WXL_OK && g_itemLine &&
              g_itemAnswer && holds(10, 20));
        g_stage(3);
        CHECK(!g_itemLine && !g_itemAnswer && holds(0, 0) && Told().empty());
        PoisonTables();
        CHECK(api.OnAnswer(&OnItemAnswer, &a) == WXL_E_DENIED && api.SetVolatile(1, 2) == WXL_E_DENIED &&
              api.OnNameLine(&OnItemLine, &first) == WXL_E_DENIED);
        g_stop();
        CHECK(g_trapped == 0 && g_wrongUses == 0 && FreeLibrary(g_dll));
    }

    int g_releases = 0; ///< of an object, that reached the client

    /// Inside a line: the settings, the messages, a table of entities, what a script gave, the ranges of those that no longer run.
    void ItemsHeld()
    {
        using Connect = int (*)(uint32_t, WXL_EventFn, void*);
        static const WXL_ScriptApi*          s_script = nullptr;
        static std::vector<WXL_KeptFunction> s_kept;
        static const auto                    s_release = g_objectsApi.release;
        g_objectsApi.release                           = [](uint64_t object) { ++g_releases, s_release(object); };
        const char* const names[]                      = { "served-a", "served-b", "served-c", "served-d" };
        Serve("items", g_itemsApi);
        for (const char* name : names) StageServed(name);
        CHECK(g_start(&g_api) == 1);
        const auto* const items    = Found<WXL_ItemsApi>(WXL_ITEMS_API_NAME);
        const auto* const settings = Found<WXL_SettingsApi>(WXL_SETTINGS_API_NAME);
        const auto* const net      = Found<WXL_NetApi>(WXL_NET_API_NAME);
        const auto* const ecs      = Found<WXL_EcsApi>(WXL_ECS_API_NAME);
        const auto* const lua      = Found<WXL_LuaApi>(WXL_LUA_API_NAME);
        const auto        connect  = Export<Connect>("served-b", "Test_Connect");
        s_script                   = Found<WXL_ScriptApi>(WXL_SCRIPT_API_NAME);
        CHECK(items && settings && net && ecs && lua && connect && s_script);
        if (!items || !settings || !net || !ecs || !lua || !connect || !s_script) return;

        int                 changes = 0, messages = 0, creations = 0, ended = 0;
        const WXL_EcsTable* table = nullptr;
        WXL_ObjectType      type  = 0;
        Liner               lines[4];
        WXL_SettingDecl     size{ sizeof(WXL_SettingDecl), "Text", "size", WXL_SETTING_KIND_INTEGER, "3", "", 0, -1, 0, "input" };
        const auto          told  = [](void* user, const void*) { ++*static_cast<int*>(user); };
        const auto          heard = [](void* user, uint32_t, uint32_t, const uint8_t*, uint32_t) { ++*static_cast<int*>(user); };
        const auto          made  = [](void* user) { ++*static_cast<int*>(user); };
        const auto          keep  = [](WXL_ScriptCall* call) { s_kept.push_back(s_script->Function(call, 1)); };
        g_connected               = true;
        CHECK(connect(uint32_t(wxl::events::Event::OnSettingChanged), told, &changes) == WXL_OK);
        for (int i = 0; i < 4; ++i) CHECK(As(names[i], [&] { CHECK(items->OnNameLine(&OnItemLine, &lines[i]) == WXL_OK); }));
        CHECK(As("served-a", [&] {
            CHECK(settings->Declare(&size, 1) == WXL_OK && net->SetHandler(0x600, heard, &messages) == WXL_OK);
            CHECK(net->SetCharacterCreate(made, &creations) == WXL_OK && s_script->AddFunction("Held_Keep", keep) == WXL_OK);
            type = s_script->ObjectType("Held", nullptr, 0, [](void* self) { ++*static_cast<int*>(self); });
        }) && type);
        WXL_ObjectType typeToo = 0;
        CHECK(As("served-b", [&] {
            CHECK(s_script->AddFunction("Held_KeepToo", keep) == WXL_OK);
            typeToo = s_script->ObjectType("HeldToo", nullptr, 0, nullptr);
        }) && typeToo);
        g_stage(1);
        g_stage(2);
        const auto load = [] { BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc"); };
        load();
        Frames(2);
        CHECK(As("served-a", [&] { CHECK(ecs->Open(&table) == WXL_OK && settings->Set("size", "4") == WXL_OK); }) && table);
        if (!table) return;
        const int first = changes;
        CHECK(first > 0);
        // What one of them does in its line.
        const auto within = [&](int who, const std::function<void()>& does) {
            bool ran        = false;
            lines[who].does = [&] { ran = true, does(); };
            TooltipOf(25);
            lines[who].does = nullptr;
            CHECK(ran);
        };
        const auto refused = [](const char* what) {
            const std::string said = std::string(what) + " called by 'served-a' while the tooltip of an item is written: refused";
            if (Count(said) != 1) std::printf("FAIL no line, or more than one: \"%s\"\n", said.c_str()), ++g_failures;
        };

        // ---- the settings read, and nothing changes: no other extension runs there ----
        char     out[16] = {};
        uint32_t length  = 0;
        within(0, [&] {
            CHECK(settings->Declare(&size, 1) == WXL_E_DENIED && settings->Set("size", "5") == WXL_E_DENIED);
            CHECK(settings->SetOf("served-a", "size", "5") == WXL_E_DENIED && settings->Get("size", out, sizeof out, &length) == WXL_OK);
            int seen = 0;
            CHECK(settings->Visit([](void* user, const char*, const WXL_SettingDecl*) { ++*static_cast<int*>(user); }, &seen) == WXL_OK &&
                  seen);
        });
        CHECK(changes == first && !std::strcmp(out, "4"));
        for (const char* what : { "settings: Declare", "settings: Set", "settings: SetOf" }) refused(what);
        CHECK(As("served-a", [&] { CHECK(settings->Set("size", "5") == WXL_OK); }) && changes == first + 1);

        // ---- the messages: what was asked before holds, and the client is asked nothing ----
        g_refusals.clear();
        within(0, [&] {
            CHECK(net->SetHandler(0x601, heard, &messages) == WXL_E_DENIED && net->ClearHandler(0x600) == WXL_E_DENIED);
            CHECK(net->SetCharacterCreate(nullptr, nullptr) == WXL_E_DENIED && net->Connected() == 0 && net->FirstOpcode() == 0x51F);
            CHECK(lua->RegisterFunction("Held_Late", [](void*) { return 0; }) == 0 && lua->RegisterSettings(nullptr) == 0);
        });
        for (const char* what :
             { "net: SetHandler", "net: ClearHandler", "net: SetCharacterCreate", "net: Connected", "lua: RegisterFunction" })
            refused(what);
        CHECK(!g_refusals.count("net") && Receive(0x600, "x") == 1 && Receive(0x601, "x") == 0 && messages == 1 && net->Connected() == 1);
        g_create();
        CHECK(creations == 1);

        // ---- a table of entities opened before answers; another thread is refused as ever ----
        within(0, [&] {
            CHECK(table->Self(table) == 0 && !table->IsAlive(table, 1) && table->KindOf(table, 1) == 0);
            const WXL_EcsTable* more = nullptr;
            CHECK(ecs->Open(&more) == WXL_E_DENIED && !more);
            CHECK(OnThread([&] { CHECK(items->SetVolatile(1, 2) == WXL_E_DENIED && !s_script->FunctionAlive(1)); }));
        });
        CHECK(Count("items: SetVolatile called by 'core' off the main thread: refused") == 1);

        // ---- a function and an object dropped there go at the next frame, once, and those of another stay ----
        const auto hold = [&] {
            s_kept.clear();
            CHECK(!Call("Held_Keep", { Noting() }).raised && !Call("Held_KeepToo", { Noting() }).raised && s_kept.size() == 2 &&
                  Kept() == 2);
            WXL_Object object = 0;
            CHECK(As("served-a", [&] { object = s_script->ObjectNew(type, &ended); }) && object);
            g_releases = 0;
            return object;
        };
        WXL_Object object = hold();
        const auto drop   = [&] {
            s_script->FunctionDrop(s_kept[0]);
            s_script->FunctionDrop(s_kept[0]);
            s_script->FunctionDrop(s_kept[1]);
            s_script->ObjectRelease(object);
            s_script->ObjectRelease(object);
        };
        within(1, [&] { s_script->ObjectRelease(object), s_script->FunctionDrop(s_kept[0]); });
        Frames(1);
        CHECK(Kept() == 2 && !g_releases);
        within(0, drop);
        CHECK(Kept() == 2 && !g_releases && As("served-a", [&] { CHECK(!s_script->FunctionAlive(s_kept[0])); }));
        CHECK(As("served-a", [&] { CHECK(!s_script->FunctionCall(s_kept[0], nullptr, 0) && s_script->ObjectAlive(object)); }) &&
              g_ranFns == 0);
        Frames(1);
        CHECK(Kept() == 1 && g_releases == 1 && !g_dropsOfUnknown && CollectObjects() == 1);
        Frames(2);
        CHECK(ended == 1 && Kept() == 1 && g_releases == 1);
        CHECK(As("served-b", [&] { CHECK(s_script->FunctionAlive(s_kept[1])); s_script->FunctionDrop(s_kept[1]); }) && Kept() == 0);
        // Held again before that frame: the object stays.
        object = hold();
        within(0, drop);
        CHECK(As("served-a", [&] { CHECK(s_script->ObjectHold(object)); }));
        Frames(1);
        CHECK(g_releases == 1 && CollectObjects() == 0 && As("served-a", [&] { s_script->ObjectRelease(object); }) &&
              CollectObjects() == 1);
        CHECK(As("served-b", [&] { s_script->FunctionDrop(s_kept[1]); }) && Kept() == 0);
        Frames(1);
        CHECK(ended == 2);
        // Dropped in a line that its own call led to: it goes when the call returns.
        s_kept.clear();
        CHECK(!Call("Held_Keep", { FunctionValue([&](const std::vector<Value>&)
                                                 { return within(0, [&] { s_script->FunctionDrop(s_kept[0]); }), true; }) })
                   .raised);
        CHECK(As("served-a", [&] { CHECK(s_script->FunctionCall(s_kept[0], nullptr, 0)); }) && Kept() == 0);
        Frames(1);
        // The interface ends before that frame, and what it held with it.
        object = hold();
        within(0, drop);
        load();
        Frames(1);
        CHECK(!g_dropsOfUnknown && Kept() == 0);

        // ---- the ranges: one disabled in its line no longer counts, though its frame has not come ----
        const auto range = [&](const char* who, uint32_t from, uint32_t to) {
            int said = -1;
            CHECK(As(who, [&] { said = items->SetVolatile(from, to); }));
            return said;
        };
        CHECK(range("served-b", 1, 10) == WXL_OK && range("served-c", 11, 20) == WXL_OK && range("served-d", 21, 30) == WXL_OK);
        within(2, [] { *g_absent = 1; });
        CHECK(Logged("extensions: 'served-c' is disabled") && !Logged("taken back: 1 item ranges"));
        CHECK(range("served-b", 1, 9) == WXL_E_DENIED && g_volatile == std::pair(1u, 30u));
        CHECK(range("served-d", 0, 0) == WXL_OK && g_volatile == std::pair(1u, 10u));
        Frames(1);
        CHECK(Logged("taken back: 1 item ranges") && g_volatile == std::pair(1u, 10u));

        // ---- one that is disabled in the line where it drops: let go once ----
        object = hold();
        within(0, [&] { drop(), *g_absent = 1; });
        CHECK(Kept() == 2 && !g_releases);
        Frames(2);
        CHECK(Kept() == 1 && g_releases == 1 && !g_dropsOfUnknown);
        // The client closes before the frame: let go all the same.
        CHECK(As("served-b", [&] { object = s_script->ObjectNew(typeToo, &ended); }) && object);
        within(1, [&] { s_script->ObjectRelease(object), s_script->FunctionDrop(s_kept[1]); });
        CHECK(Kept() == 1 && g_releases == 1);
        g_stage(3);
        CHECK(Kept() == 0 && g_releases == 2 && !g_dropsOfUnknown);
        PoisonTables();
        g_stop();
        CHECK(g_trapped == 0 && g_wrongUses == 0 && FreeLibrary(g_dll));
    }

    /// A client without the table, or with a shorter one: no service, one line that is no warning.
    void ItemsNone(bool shorter)
    {
        if (shorter) Serve("items", g_itemsApi), g_itemsApi.struct_size = offsetof(ext_items_api, set_name_line);
        StageServed("served-a");
        CHECK(g_start(&g_api) == 1 && !Found<WXL_ItemsApi>(WXL_ITEMS_API_NAME));
        CHECK(Count("host: no wxl.items: the client lacks the \"items\" table") == 1);
        g_stage(1);
        g_stage(2);
        BuildInterface(1, { "SHOW" }, kGlueToc);
        Frames(2);
        g_stage(3);
        PoisonTables();
        g_stop();
        CHECK(g_itemAnswerSets + g_volatileSets + g_lineSets == 0 && g_trapped == 0 && FreeLibrary(g_dll));
    }
}
