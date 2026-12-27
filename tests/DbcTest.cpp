// SPDX-License-Identifier: GPL-3.0-or-later
// wxl.dbc over stores laid out as the 32-bit client lays its own: a file made for each table, the records plain and packed,
// each block ending where the memory ends, so that a read past a record faults. With a folder of the game's files as
// argument, the same over them.

#include "engine/dbc/ClientRows.hpp"
#include "runtime/dbc/Dbc.hpp"
#include "tests/DbcFiles.hpp"

#include <windows.h>

#include <algorithm>
#include <deque>

namespace
{
    int g_failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); ++g_failures; } } while (0)
    void Check(bool right, const char* what)
    {
        if (right) return;
        std::printf("FAIL %s\n", what);
        ++g_failures;
    }

    using namespace dbcfiles;
    using wxl::dbc::kLayouts;
    using wxl::dbc::Store;

    constexpr uint32_t kLanguage = 2;

    /// Memory whose end is the end of a page, the next one unreadable. Never given back.
    void* AtEnd(const void* from, size_t size)
    {
        const size_t pages = (size + 4095) / 4096 * 4096;
        auto* block = static_cast<uint8_t*>(VirtualAlloc(nullptr, pages + 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        DWORD before;
        VirtualProtect(block + pages, 4096, PAGE_NOACCESS, &before);
        if (from) std::memcpy(block + pages - size, from, size);
        return block + pages - size;
    }

    /// A record packed: a byte equal to the one before it is followed by how many more there are, then a byte as it is.
    std::string Pack(const std::string& record)
    {
        std::string out(1, record[0]);
        for (size_t i = 1; i < record.size();)
        {
            const char before = out.back(), byte = record[i++];
            out += byte;
            if (byte != before) continue;
            size_t run = 0;
            while (run < 255 && i < record.size() && record[i] == byte) ++run, ++i;
            out += char(run);
            if (i < record.size()) out += record[i++];
        }
        return out;
    }

    struct Client
    {
        std::deque<Store>         stores;
        std::vector<const Store*> list;

        Client(const std::vector<std::string>& files, bool pack)
        {
            for (uint32_t i = 0; i < kTableCount; ++i)
            {
                stores.push_back(Store{});
                if (!files[i].empty()) Load(i, files[i], pack);
                list.push_back(&stores.back());
            }
        }

        void Load(uint32_t i, const std::string& bytes, bool pack)
        {
            const Table& table  = kTables[i];
            const auto&  layout = kLayouts[i];
            const File   file(table, bytes);
            Store&       store = stores[i];
            if (!file.fault.empty()) { std::printf("FAIL %s: %s\n", table.name, file.fault.c_str()); ++g_failures; return; }
            store      = Store{};
            store.rows = int32_t(file.rows), store.lowest = 0xFFFFFFF;
            if (!file.rows) return; // as the client: never marked
            store.texts = static_cast<const char*>(AtEnd(file.texts, file.textBytes ? file.textBytes : 1));
            std::vector<std::string> records;
            std::vector<size_t>      starts;
            std::string              block;
            for (uint32_t row = 0; row < file.rows; ++row)
            {
                std::string record(layout.recordBytes, '\x5A'); // what no column fills
                uint32_t    from = 0;
                for (uint32_t f = 0; f < table.fieldCount; ++f)
                {
                    const Field& field = table.first[f];
                    const char*  at    = file.Row(table, row) + from;
                    char*        to    = &record[layout.offsets[f]];
                    if (field.kind == Kind::Text || field.kind == Kind::Localised)
                        for (uint32_t e = 0; e < field.count; ++e)
                        {
                            const char* text = store.texts + Word(at + 4 * (field.kind == Kind::Localised ? kLanguage : e));
                            std::memcpy(to + 4 * e, &text, 4);
                        }
                    else std::memcpy(to, at, field.count * (field.kind == Kind::Byte ? 1 : 4));
                    from += field.Columns() * (field.kind == Kind::Byte ? 1 : 4);
                }
                if (!table.hasId) std::memcpy(&record[layout.id], &row, 4);
                starts.push_back(block.size());
                block += layout.rle && pack ? Pack(record) : record;
                const int32_t id = file.Id(table, row);
                store.lowest = (std::min)(store.lowest, id), store.highest = (std::max)(store.highest, id);
            }
            auto* kept = static_cast<uint8_t*>(AtEnd(block.data(), block.size()));
            std::vector<void*> byPlace, byId(size_t(store.highest - store.lowest) + 1);
            for (uint32_t row = 0; row < file.rows; ++row)
            {
                byPlace.push_back(kept + starts[row]);
                byId[size_t(file.Id(table, row) - store.lowest)] = byPlace.back();
            }
            store.byId    = static_cast<void**>(AtEnd(byId.data(), byId.size() * 4));
            store.records = layout.rle ? AtEnd(byPlace.data(), byPlace.size() * 4) : kept;
            store.second  = layout.rle ? kept : nullptr;
            store.loaded  = 1;
        }
    };

    void Unpacked()
    {
        // Runs of every length around a count's limits, at every offset, the end of the record being the end of the memory.
        for (const size_t size : { 4u, 8u, 0x44u, 0x2A8u })
            for (uint32_t kind = 0; kind < 40; ++kind)
            {
                std::string record(size, '\0');
                for (size_t i = 0; i < size; ++i) record[i] = kind == 0 ? 0 : kind == 1 ? char(i) : char((i * 2654435761u >> 16) / (kind * 7 + 1) % 3);
                if (kind > 30) for (size_t i = size / 3; i < size; ++i) record[i] = 9;
                const std::string packed = Pack(record);
                const auto*       from   = static_cast<const uint8_t*>(AtEnd(packed.data(), packed.size()));
                for (uint32_t at = 0; at + 4 <= size; at += 4)
                    if (wxl::dbc::Unpack(from, at, uint32_t(size)) != Word(&record[at]))
                    {
                        std::printf("FAIL unpack: %u bytes, kind %u, at %u\n", unsigned(size), kind, at);
                        ++g_failures;
                        return;
                    }
            }
    }
}

int main(int argc, char** argv)
{
    const WXL_DbcApi& api = *wxl::runtime::dbc::Api();
    char              why[160];
    CHECK(!api.Open("Spell", why, sizeof why) && !std::strcmp(why, "Spell: the client has not read it yet"));
    wxl::runtime::dbc::Use(wxl::dbc::ClientRows());

    // Stores as they are before the client reads its files.
    Client  before(std::vector<std::string>(kTableCount), false);
    int32_t packed = 0;
    wxl::dbc::UseStores(before.list.data(), &packed);
    CHECK(!api.Open("Spell", why, sizeof why) && !std::strcmp(why, "Spell: the client has not read it yet"));
    CHECK(!api.Open("Map", why, sizeof why) && !std::strcmp(why, "Map: the client has not read it yet"));

    // While it reads them: what is read opens, and a table still to be read is not taken for one without rows.
    std::vector<std::string> some(kTableCount);
    some[&Named("Spell") - kTables] = Make(Named("Spell"), 3);
    Client early(some, false);
    wxl::dbc::UseStores(early.list.data(), &packed);
    CHECK(api.RowCount(api.Open("Spell", nullptr, 0)) == 3);
    CHECK(!api.Open("Vehicle", why, sizeof why) && !std::strcmp(why, "Vehicle: the client has not read it yet"));
    CHECK(!api.Open("WorldChunkSounds", why, sizeof why) && !std::strcmp(why, "WorldChunkSounds: the client has not read it yet"));
    // Once the last file is read: one without rows is an empty table, one read at its first use is not there yet.
    some[&Named("SoundFilterElem") - kTables] = Make(Named("SoundFilterElem"), 3);
    Client read(some, false);
    wxl::dbc::UseStores(read.list.data(), &packed);
    CHECK(!api.Open("DeclinedWord", why, sizeof why) && !std::strcmp(why, "DeclinedWord: the client has not read it yet"));
    const WXL_DbcTable chunks = api.Open("WorldChunkSounds", nullptr, 0);
    CHECK(chunks && !api.RowCount(chunks));

    std::vector<std::string> files = MakeAll();
    Plant(files);
    Client plain(files, false), dense(files, true);
    wxl::dbc::UseStores(plain.list.data(), &packed);
    Rules(api, kLanguage, &Check);
    CHECK(CompareAll(api, files, kLanguage, "plain") == kTableCount);
    packed = 1;
    wxl::dbc::UseStores(dense.list.data(), &packed);
    CHECK(CompareAll(api, files, kLanguage, "packed") == kTableCount);
    Unpacked();

    // A packed table whose records something else put there in another order: every id has its row all the same. A pointer
    // that is none of the records has no place.
    {
        const Table&             spells = Named("Spell");
        std::vector<std::string> one(kTableCount);
        one[&spells - kTables] = Make(spells, 50);
        Client             other(one, true);
        Store&             store  = other.stores[&spells - kTables];
        void**             places = static_cast<void**>(store.records);
        const File         file(spells, one[&spells - kTables]);
        const WXL_DbcTable spell  = api.Open("Spell", nullptr, 0);
        wxl::dbc::UseStores(other.list.data(), &packed);
        std::reverse(places, places + 50);
        for (uint32_t row = 3; row < 50; ++row)
        {
            const uint32_t place = api.PlaceOf(spell, file.Id(spells, row));
            int32_t        found = 0;
            CHECK(api.IdAt(spell, place, &found) && found == file.Id(spells, row));
        }
        std::reverse(places, places + 50);
        const int32_t id    = file.Id(spells, 20);
        void*&        there = const_cast<void*&>(store.byId[id - store.lowest]);
        CHECK(api.PlaceOf(spell, id) == 20);
        there = static_cast<uint8_t*>(there) + 1;
        CHECK(api.PlaceOf(spell, id) == WXL_DBC_NONE);
        // The rows as the client leaves them when it lets a table go (Free): still marked, still counted, no longer there.
        store.records = nullptr, store.byId = nullptr, store.texts = nullptr;
        int32_t none = 77;
        CHECK(!api.RowCount(spell) && !api.LowestId(spell) && !api.HighestId(spell) && api.PlaceOf(spell, id) == WXL_DBC_NONE &&
              !api.IdAt(spell, 0, &none) && none == 77 && !api.Value(spell, 0, 0) && !api.Text(spell, 0, api.Column(spell, "Name_lang", 0)));
        wxl::dbc::UseStores(dense.list.data(), &packed);
    }

    // The rows of a table replaced under a handle that is held: a longer file, then a shorter one.
    const Table&       map  = Named("Map");
    const uint32_t     at   = uint32_t(&map - kTables);
    const WXL_DbcTable held = api.Open("Map", nullptr, 0);
    for (const uint32_t rows : { 40u, 2u })
    {
        const std::string other = Make(map, rows);
        dense.Load(at, other, true);
        CHECK(api.RowCount(held) == rows && Compare(api, map, other, kLanguage).faults == 0);
    }
    // An array by id that points outside of the block, as one of a table being replaced may.
    Store& store   = dense.stores[at];
    void*  outside = const_cast<char*>(store.texts);
    store.lowest = store.highest = 1, store.byId = &outside;
    CHECK(api.PlaceOf(held, 1) == WXL_DBC_NONE);
    outside = static_cast<char*>(store.records) + 1;
    CHECK(api.PlaceOf(held, 1) == WXL_DBC_NONE);
    // Rows let go: an empty table, and nothing read.
    store = Store{};
    CHECK(api.RowCount(held) == 0 && !api.Value(held, 0, 0) && !api.Text(held, 0, 1) && api.PlaceOf(held, 1) == WXL_DBC_NONE);

    if (argc > 1 && *argv[1])
    {
        uint32_t                       found = 0;
        const std::vector<std::string> given = ReadAll(argv[1], found);
        Client                         one(given, false), two(given, true);
        packed = 0;
        wxl::dbc::UseStores(one.list.data(), &packed);
        CHECK(found && CompareAll(api, given, kLanguage, "the game's files, plain") == found);
        packed = 1;
        wxl::dbc::UseStores(two.list.data(), &packed);
        CHECK(CompareAll(api, given, kLanguage, "the game's files, packed") == found);
    }
    std::printf("dbc: %d failure(s)\n", g_failures);
    return g_failures ? 1 : 0;
}
