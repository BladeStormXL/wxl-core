// SPDX-License-Identifier: GPL-3.0-or-later
// A handle is the address of a slot, one for each table of the catalogue: any other address is no table, and none is read
// through. The columns of a table are laid out at its first Open, once, so that a value costs one look into an array; they
// stay for the process. A handle reaches another thread through the extension that opened it, after the slot was written.

#include "runtime/dbc/Dbc.hpp"

#include "runtime/dbc/Catalog.hpp"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>

namespace wxl::runtime::dbc
{
    namespace
    {
        struct Slot
        {
            std::unique_ptr<Column[]> columns; ///< one for each of the file; null until the first Open
            std::unique_ptr<Kind[]>   kinds;
        };

        Slot                       g_slots[kTableCount];
        std::mutex                 g_opening;
        std::atomic<const Source*> g_source{ nullptr };

        /// ASCII letters alone, whatever the locale of the process.
        char Lower(char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; }

        bool SameName(const char* a, const char* b)
        {
            for (; *a && *b; ++a, ++b)
                if (Lower(*a) != Lower(*b)) return false;
            return *a == *b;
        }

        bool SameText(const char* a, const char* b)
        {
            for (; *a && *b; ++a, ++b)
                if (*a != *b) return false;
            return *a == *b;
        }

        void Lay(Slot& slot, const Table& table)
        {
            auto columns = std::make_unique<Column[]>(table.columns);
            auto kinds   = std::make_unique<Kind[]>(table.columns);
            for (uint32_t f = 0; f < table.fieldCount; ++f)
            {
                const Field& field = table.first[f];
                for (uint32_t i = 0; i < field.Columns(); ++i)
                {
                    const uint32_t at = field.column + i;
                    columns[at]       = { at, uint16_t(f), uint16_t(field.kind == Kind::Localised ? 0 : i), field.kind == Kind::Byte };
                    kinds[at]         = field.kind;
                }
            }
            slot.kinds   = std::move(kinds);
            slot.columns = std::move(columns);
        }

        /// The place of a table by its handle; kTableCount for anything Open did not give.
        uint32_t PlaceOfTable(WXL_DbcTable handle)
        {
            const uintptr_t at = reinterpret_cast<uintptr_t>(handle) - reinterpret_cast<uintptr_t>(&g_slots[0]);
            if (at >= sizeof(g_slots) || at % sizeof(Slot)) return kTableCount;
            const uint32_t table = uint32_t(at / sizeof(Slot));
            return g_slots[table].columns ? table : kTableCount;
        }

        /// The table and the source of one call; false when either is missing.
        struct Call
        {
            const uint32_t      table;
            const Source* const source;
            explicit Call(WXL_DbcTable handle)
                : table(PlaceOfTable(handle)), source(g_source.load(std::memory_order_acquire)) {}
            explicit operator bool() const { return table < kTableCount && source; }
        };

        /// The column of a number, when its kind is one of the two asked for; null otherwise.
        const Column* ColumnOf(uint32_t table, uint32_t number, Kind kind, Kind other)
        {
            if (number >= kTables[table].columns) return nullptr;
            const Kind held = g_slots[table].kinds[number];
            return held == kind || held == other ? &g_slots[table].columns[number] : nullptr;
        }

#if defined(__GNUC__)
        __attribute__((format(printf, 3, 4)))
#endif
        WXL_DbcTable Refuse(char* to, size_t size, const char* format, ...)
        {
            if (!to || !size) return nullptr;
            va_list args;
            va_start(args, format);
            std::vsnprintf(to, size, format, args);
            va_end(args);
            return nullptr;
        }

        WXL_DbcTable __cdecl ApiOpen(const char* name, char* error, size_t size)
        {
            if (error && size) *error = '\0';
            if (!name || !*name) return Refuse(error, size, "no name");
            const uint32_t table = FindTable(name);
            if (table == kTableCount) return Refuse(error, size, "no table named '%.64s'", name);
            const Source* source = g_source.load(std::memory_order_acquire);
            switch (source ? source->held(table) : Held::NotYet)
            {
                case Held::Yes: break;
                case Held::NotYet: return Refuse(error, size, "%s: the client has not read it yet", kTables[table].name);
                case Held::No: return Refuse(error, size, "%s: this client does not hold it", kTables[table].name);
                case Held::Other: return Refuse(error, size, "%s: this client holds it with other columns", kTables[table].name);
            }
            std::lock_guard<std::mutex> guard(g_opening);
            Slot& slot = g_slots[table];
            if (!slot.columns) Lay(slot, kTables[table]);
            return reinterpret_cast<WXL_DbcTable>(&slot);
        }

        uint32_t __cdecl ApiRowCount(WXL_DbcTable handle)
        {
            const Call call(handle);
            return call ? call.source->rows(call.table) : 0;
        }

        int32_t End(WXL_DbcTable handle, bool highest)
        {
            const Call call(handle);
            int32_t    ends[2] = {};
            if (!call || !call.source->rows(call.table) || !call.source->ends(call.table, ends[0], ends[1])) return 0;
            return ends[highest];
        }
        int32_t __cdecl ApiLowestId(WXL_DbcTable handle) { return End(handle, false); }
        int32_t __cdecl ApiHighestId(WXL_DbcTable handle) { return End(handle, true); }

        uint32_t __cdecl ApiPlaceOf(WXL_DbcTable handle, int32_t id)
        {
            const Call call(handle);
            return call ? call.source->place(call.table, id) : WXL_DBC_NONE;
        }

        int __cdecl ApiIdAt(WXL_DbcTable handle, uint32_t place, int32_t* id)
        {
            const Call call(handle);
            int32_t    found = 0;
            if (!id || !call || !call.source->id(call.table, place, found)) return 0;
            *id = found;
            return 1;
        }

        uint32_t __cdecl ApiColumn(WXL_DbcTable handle, const char* name, uint32_t element)
        {
            const uint32_t table = PlaceOfTable(handle);
            if (table == kTableCount || !name) return WXL_DBC_NONE;
            for (const Field& field : kTables[table].Fields())
                if (SameText(field.name, name)) return element < field.count ? field.column + element : WXL_DBC_NONE;
            return WXL_DBC_NONE;
        }

        uint32_t __cdecl ApiValue(WXL_DbcTable handle, uint32_t place, uint32_t number)
        {
            const Call call(handle);
            if (!call) return 0;
            const Column* column = ColumnOf(call.table, number, Kind::Number, Kind::Byte);
            uint32_t      bits   = 0;
            return column && call.source->number(call.table, place, *column, bits) ? bits : 0;
        }

        float __cdecl ApiFloat(WXL_DbcTable handle, uint32_t place, uint32_t number)
        {
            const Call call(handle);
            if (!call) return 0.0f;
            const Column* column = ColumnOf(call.table, number, Kind::Float, Kind::Float);
            uint32_t      bits   = 0;
            if (!column || !call.source->number(call.table, place, *column, bits)) return 0.0f;
            float value;
            static_assert(sizeof value == sizeof bits);
            std::memcpy(&value, &bits, sizeof value);
            return value;
        }

        const char* __cdecl ApiText(WXL_DbcTable handle, uint32_t place, uint32_t number)
        {
            const Call call(handle);
            if (!call) return nullptr;
            const Column* column = ColumnOf(call.table, number, Kind::Text, Kind::Localised);
            return column ? call.source->text(call.table, place, *column) : nullptr;
        }

        const WXL_DbcApi g_api = {
            sizeof(WXL_DbcApi), WXL_DBC_API_VERSION, &ApiOpen,   &ApiRowCount, &ApiLowestId, &ApiHighestId,
            &ApiPlaceOf,        &ApiIdAt,            &ApiColumn, &ApiValue,    &ApiFloat,    &ApiText,
        };
    }

    uint32_t FindTable(const char* name)
    {
        for (uint32_t i = 0; i < kTableCount; ++i)
            if (SameName(kTables[i].name, name)) return i;
        return kTableCount;
    }

    const WXL_DbcApi* Api() { return &g_api; }

    void Use(const Source* source) { g_source.store(source, std::memory_order_release); }
}
