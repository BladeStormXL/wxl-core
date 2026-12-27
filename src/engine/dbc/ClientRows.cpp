// SPDX-License-Identifier: GPL-3.0-or-later
// The client reads each file once, at its start (StaticDBLoadAll 0x006337D0, in ClientDBInitialize 0x00634E00; the declined
// words at the first one asked for, DeclinedWordsInitialize 0x007E08E0), into a store: a block of records, one for each row in
// the order of the file, and an array of pointers to them by id. An extension may put others in their place, so nothing of a
// store is kept: its header is read at each call, and every place, and every pointer taken from the array by id, is held
// against the block as it is then.
//
// Four stores are of another class (WowClientDB_RLE<T>): their records are reached through an array of pointers, and are packed
// when g_clientDbPerformCompress (0x00C5DEA0) is set, which is what the client does unless the setting dbCompress is 0. A packed
// record is unpacked as far as the value that is asked for, by the client's rule (DecompressRow 0x004CFBB0), into nothing: no
// buffer, no state between two calls.

#include "engine/dbc/ClientRows.hpp"

#include <wxl/offsets/free/G.hpp>

#include <cstring>

namespace wxl::dbc
{
    namespace
    {
        namespace off = wxl::offsets;
        namespace svc = wxl::runtime::dbc;

        static_assert(sizeof(Store) == 0x24 && offsetof(Store, loaded) == 0x4 && offsetof(Store, lowest) == 0x10 &&
                      offsetof(Store, second) == 0x18 && offsetof(Store, byId) == 0x20);

        const Store* const* g_stores = nullptr; ///< a test's
        const int32_t*      g_packed = nullptr;

        const Store& At(uint32_t table)
        {
            return g_stores ? *g_stores[table] : *reinterpret_cast<const Store*>(kLayouts[table].store);
        }

        bool Packed()
        {
            return *(g_packed ? g_packed : reinterpret_cast<const int32_t*>(off::g_clientDbPerformCompress)) != 0;
        }

        uint32_t Rows(uint32_t table)
        {
            const Store& store = At(table);
            return store.loaded && store.records && store.rows > 0 ? uint32_t(store.rows) : 0;
        }

        /// The record at a place; null past the last. Packed in an RLE store when Packed says so.
        const uint8_t* Record(uint32_t table, uint32_t place)
        {
            if (place >= Rows(table)) return nullptr;
            const void* records = At(table).records;
            return kLayouts[table].rle ? static_cast<const uint8_t* const*>(records)[place]
                                       : static_cast<const uint8_t*>(records) + size_t(place) * kLayouts[table].recordBytes;
        }

        /// The four bytes at an offset of a record.
        uint32_t Word(uint32_t table, const uint8_t* record, uint32_t offset)
        {
            if (kLayouts[table].rle && Packed()) return Unpack(record, offset, kLayouts[table].recordBytes);
            uint32_t bits;
            std::memcpy(&bits, record + offset, sizeof bits);
            return bits;
        }

        svc::Held Held(uint32_t table)
        {
            if (At(table).loaded) return svc::Held::Yes;
            if (kLayouts[table].late) return svc::Held::NotYet;
            // A store whose file has no row is never marked. It is empty once the client has read the last file of its order
            // (StaticDBLoadAll 0x006337D0), which has rows; before that, nothing tells it from one that is still to be read.
            return At(svc::FindTable("SoundFilterElem")).loaded ? svc::Held::Yes : svc::Held::NotYet;
        }

        bool Ends(uint32_t table, int32_t& lowest, int32_t& highest)
        {
            const Store& store = At(table);
            lowest = store.lowest, highest = store.highest;
            return true;
        }

        uint32_t Place(uint32_t table, int32_t id)
        {
            const Store&   store = At(table);
            const uint32_t rows  = Rows(table);
            if (!rows || !store.byId || id < store.lowest || id > store.highest) return WXL_DBC_NONE;
            const auto* record = static_cast<const uint8_t*>(store.byId[uint32_t(id) - uint32_t(store.lowest)]);
            if (!record) return WXL_DBC_NONE;
            const uintptr_t at = reinterpret_cast<uintptr_t>(record);
            if (!kLayouts[table].rle)
            {
                const uintptr_t from = at - reinterpret_cast<uintptr_t>(store.records);
                const uint32_t  size = kLayouts[table].recordBytes;
                return from / size < rows && from % size == 0 ? uint32_t(from / size) : WXL_DBC_NONE;
            }
            // The client lays the records of an RLE store one after another in its block, so the pointers to them grow. Rows
            // that something else put there may be in any order: what the first search misses is looked for one by one.
            const auto* records = static_cast<const uint8_t* const*>(store.records);
            uint32_t    low = 0, high = rows;
            while (low < high)
            {
                const uint32_t middle = low + (high - low) / 2;
                if (reinterpret_cast<uintptr_t>(records[middle]) < at) low = middle + 1;
                else high = middle;
            }
            if (low < rows && records[low] == record) return low;
            for (uint32_t i = 0; i < rows; ++i)
                if (records[i] == record) return i;
            return WXL_DBC_NONE;
        }

        bool Id(uint32_t table, uint32_t place, int32_t& id)
        {
            const uint8_t* record = Record(table, place);
            if (!record) return false;
            id = int32_t(Word(table, record, kLayouts[table].id));
            return true;
        }

        bool Number(uint32_t table, uint32_t place, const svc::Column& column, uint32_t& bits)
        {
            const uint8_t* record = Record(table, place);
            if (!record) return false;
            const uint32_t offset = kLayouts[table].offsets[column.field] + column.element * (column.byte ? 1u : 4u);
            bits                  = column.byte ? record[offset] : Word(table, record, offset); // no byte in an RLE store
            return true;
        }

        const char* Text(uint32_t table, uint32_t place, const svc::Column& column)
        {
            const uint8_t* record = Record(table, place);
            if (!record) return nullptr;
            const uint32_t offset = kLayouts[table].offsets[column.field] + column.element * 4u;
            const auto*    text   = reinterpret_cast<const char*>(uintptr_t(Word(table, record, offset)));
            return text ? text : "";
        }

        const svc::Source g_rows = { &Held, &Rows, &Ends, &Place, &Id, &Number, &Text };
    }

    uint32_t Unpack(const uint8_t* from, uint32_t at, uint32_t size)
    {
        // A byte equal to the one before it is followed by how many more there are of it, then by a byte that is taken as it
        // is. `made` counts the bytes of the record made so far; those from `at` on are the answer.
        uint32_t   bits = 0, made = 0;
        const auto take = [&](uint8_t byte) {
            if (made >= at && made < at + 4) bits |= uint32_t(byte) << (8 * (made - at));
            ++made;
        };
        const uint32_t end = at + 4 < size ? at + 4 : size;
        take(*from);
        uint8_t before = *from++;
        while (made < end)
        {
            const uint8_t byte = *from++;
            take(byte);
            if (byte != before)
            {
                before = byte;
                continue;
            }
            uint32_t run = *from++;
            const uint32_t skipped = made < at ? (run < at - made ? run : at - made) : 0;
            made += skipped, run -= skipped;
            for (; run && made < end; --run) take(byte);
            if (made >= end) break;
            before = *from++;
            take(before);
        }
        return bits;
    }

    const svc::Source* ClientRows() { return &g_rows; }

    void UseStores(const Store* const* stores, const int32_t* packed) { g_stores = stores, g_packed = packed; }
}
