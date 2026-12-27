// SPDX-License-Identifier: GPL-3.0-or-later
// The files of the game's tables for the tests of wxl.dbc, read and made here apart from the service: a .dbc file held value
// by value against what the service answers, a file made for each table of the catalogue, and the rules of the service over
// those files, the same for both clients.

#pragma once

#include "runtime/dbc/Catalog.hpp"
#include "wxl/abi/Dbc.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

namespace dbcfiles
{
    using wxl::runtime::dbc::Field;
    using wxl::runtime::dbc::Kind;
    using wxl::runtime::dbc::kTableCount;
    using wxl::runtime::dbc::kTables;
    using wxl::runtime::dbc::Table;

    constexpr uint32_t kHeader = 20; ///< "WDBC", the rows, the columns, the bytes of a row, the bytes of the texts

    inline uint32_t Word(const char* at)
    {
        uint32_t value;
        std::memcpy(&value, at, sizeof value);
        return value;
    }

    /// A file laid over its bytes, which stay with the caller. `fault` says why it is none of this table.
    struct File
    {
        uint32_t    rows = 0, textBytes = 0;
        const char *data = nullptr, *texts = nullptr;
        std::string fault;

        File(const Table& table, const std::string& bytes)
        {
            if (bytes.size() < kHeader || bytes.compare(0, 4, "WDBC")) { fault = "no WDBC file"; return; }
            const char* head = bytes.data();
            if (Word(head + 8) != table.columns || Word(head + 12) != table.rowBytes)
            {
                fault = "a file of " + std::to_string(Word(head + 8)) + " columns and " + std::to_string(Word(head + 12)) + " bytes a row, not " +
                        std::to_string(table.columns) + " and " + std::to_string(table.rowBytes);
                return;
            }
            const uint64_t size = uint64_t(Word(head + 4)) * table.rowBytes;
            if (kHeader + size + Word(head + 16) > bytes.size()) { fault = "a file cut short"; return; }
            rows = Word(head + 4), textBytes = Word(head + 16), data = head + kHeader, texts = data + size;
        }
        const char* Row(const Table& table, uint32_t place) const { return data + size_t(place) * table.rowBytes; }
        /// The number of a row: its first column, or its place.
        int32_t Id(const Table& table, uint32_t place) const { return table.hasId ? int32_t(Word(Row(table, place))) : int32_t(place); }
    };

    /// Where each column is in a row of the file, and its kind.
    struct Place
    {
        uint32_t offset, first; ///< `first`: of its field
        Kind     kind;
    };
    inline std::vector<Place> Places(const Table& table)
    {
        std::vector<Place> places;
        uint32_t           offset = 0;
        for (const Field& field : table.Fields())
            for (uint32_t i = 0, first = offset; i < field.Columns(); ++i)
            {
                places.push_back({ offset, first, field.kind });
                offset += field.kind == Kind::Byte ? 1 : 4;
            }
        return places;
    }

    struct Outcome
    {
        uint32_t    rows = 0, holes = 0;
        uint64_t    values = 0, faults = 0;
        uint64_t    stray = 0; ///< texts the file places past its texts, not compared
        std::string first;     ///< the first fault

        void Fault(const std::string& what)
        {
            if (!faults++) first = what;
        }
    };

    /// A table of the service against its file: the count, the ends, each id there is and those between that are not, each
    /// value of each row, and nothing for another type, past the last row and past the last column.
    inline Outcome Compare(const WXL_DbcApi& api, const Table& table, const std::string& bytes, uint32_t language)
    {
        Outcome    out;
        const File file(table, bytes);
        if (!file.fault.empty()) { out.Fault(file.fault); return out; }
        char               why[160] = "";
        const WXL_DbcTable held     = api.Open(table.name, why, sizeof why);
        if (!held) { out.Fault(std::string("not opened: ") + why); return out; }
        if (*why) out.Fault("opened, with a reason");
        out.rows = file.rows;
        if (api.RowCount(held) != file.rows)
        {
            out.Fault(std::to_string(api.RowCount(held)) + " rows, the file has " + std::to_string(file.rows));
            return out;
        }

        // The ids: the last row of each.
        std::unordered_map<int32_t, uint32_t> last;
        int32_t lowest = 0, highest = 0;
        for (uint32_t row = 0; row < file.rows; ++row)
        {
            const int32_t id = file.Id(table, row);
            if (!row || id < lowest) lowest = id;
            if (!row || id > highest) highest = id;
            last[id] = row;
        }
        if (api.LowestId(held) != lowest || api.HighestId(held) != highest)
            out.Fault("ids " + std::to_string(api.LowestId(held)) + " to " + std::to_string(api.HighestId(held)) + ", the file has " +
                      std::to_string(lowest) + " to " + std::to_string(highest));
        const auto place = [&](int64_t id) {
            const auto     found = last.find(int32_t(id));
            const uint32_t want  = found == last.end() ? WXL_DBC_NONE : found->second;
            if (api.PlaceOf(held, int32_t(id)) != want) out.Fault("the place of " + std::to_string(id) + " is " + std::to_string(api.PlaceOf(held, int32_t(id))));
            if (want == WXL_DBC_NONE) ++out.holes;
        };
        for (const auto& [id, row] : last) place(id);
        for (int64_t id = int64_t(lowest) - 1, to = int64_t(highest) + 1; id <= to && id < int64_t(lowest) + 2000000; ++id)
            if (!last.count(int32_t(id)) && int64_t(int32_t(id)) == id) place(id);
        place(INT32_MIN), place(INT32_MAX);

        const std::vector<Place> places = Places(table);
        for (uint32_t row = 0; row < file.rows; ++row)
        {
            const char* from = file.Row(table, row);
            int32_t     id   = 0;
            if (!api.IdAt(held, row, &id) || id != file.Id(table, row)) out.Fault("the id at " + std::to_string(row) + " is " + std::to_string(id));
            for (uint32_t column = 0; column < places.size(); ++column)
            {
                const Place& at    = places[column];
                bool         right = false;
                ++out.values;
                if (at.kind == Kind::Number) right = api.Value(held, row, column) == Word(from + at.offset);
                else if (at.kind == Kind::Byte) right = api.Value(held, row, column) == uint8_t(from[at.offset]);
                else if (at.kind == Kind::Float)
                {
                    const uint32_t want = Word(from + at.offset);
                    const float    got  = api.Float(held, row, column);
                    float          asked;
                    std::memcpy(&asked, &want, sizeof asked);
                    // Bit for bit, but for a NaN, which a 32-bit function's return may quieten.
                    right = std::memcmp(&got, &want, sizeof got) == 0 || (std::isnan(got) && std::isnan(asked));
                }
                else
                {
                    const uint32_t text = Word(from + (at.kind == Kind::Localised ? at.first + 4 * language : at.offset));
                    const char*    got  = api.Text(held, row, column);
                    if (text >= file.textBytes && text) { ++out.stray; continue; }
                    right = got && std::strcmp(got, file.textBytes ? file.texts + text : "") == 0;
                }
                if (!right) out.Fault("row " + std::to_string(row) + ", column " + std::to_string(column) + " differs");
            }
        }

        // Nothing for another type, on the first row and the last.
        for (uint32_t row = 0; file.rows && row < 2; ++row)
            for (uint32_t column = 0; column < places.size(); ++column)
            {
                const uint32_t at     = row ? file.rows - 1 : 0;
                const Kind     kind   = places[column].kind;
                const bool     number = kind == Kind::Number || kind == Kind::Byte, text = kind == Kind::Text || kind == Kind::Localised;
                if ((!number && api.Value(held, at, column)) || (kind != Kind::Float && api.Float(held, at, column) != 0.0f) ||
                    (!text && api.Text(held, at, column)))
                    out.Fault("column " + std::to_string(column) + " answers as another type");
            }
        // Nor past an end.
        const uint32_t columns = uint32_t(places.size());
        for (const auto& [row, column] : { std::pair{ file.rows, 0u }, { WXL_DBC_NONE, 0u }, { 0u, columns }, { 0u, WXL_DBC_NONE }, { 0x7FFFFFFFu, columns - 1 } })
        {
            int32_t id = 77;
            if (api.Value(held, row, column) || api.Float(held, row, column) != 0.0f || api.Text(held, row, column) ||
                (row >= file.rows && (api.IdAt(held, row, &id) || id != 77)))
                out.Fault("an answer past an end");
        }
        for (uint32_t column = 0; column < columns; ++column)
            if (api.Value(held, file.rows, column) || api.Float(held, file.rows, column) != 0.0f || api.Text(held, file.rows, column))
                out.Fault("an answer past the last row");
        return out;
    }

    /// A file of `rows` rows: ids with holes, out of order, one of them twice; numbers whose bytes repeat or do not; an empty
    /// text here and there, another in each language.
    inline std::string Make(const Table& table, uint32_t rows)
    {
        const std::vector<Place> places = Places(table);
        std::string              data(size_t(rows) * table.rowBytes, '\0'), texts(1, '\0');
        const auto               put = [&](char* to, uint32_t value) { std::memcpy(to, &value, 4); };
        for (uint32_t row = 0; row < rows; ++row)
            for (uint32_t column = 0; column < places.size(); ++column)
            {
                char*          to   = &data[size_t(row) * table.rowBytes + places[column].offset];
                const uint32_t seed = (row + 1) * 2654435761u ^ (column + 1) * 40503u * uint32_t(&table - kTables + 1);
                const Kind     kind = places[column].kind;
                if (kind == Kind::Byte) *to = char(row == rows - 1 ? 0xF0 + column % 16 : seed >> 24);
                else if (kind == Kind::Float)
                {
                    const float value = (int32_t(seed) >> 12) / 64.0f;
                    std::memcpy(to, &value, 4);
                }
                else if (kind == Kind::Number)
                    put(to, seed % 4 == 0 ? 0 : seed % 4 == 1 ? 0xFFFFFFFFu : seed % 4 == 2 ? 0x01010100u * (seed % 5) : seed);
                else if (seed % 3) // a text; else the empty one
                {
                    put(to, uint32_t(texts.size()));
                    texts += std::string(table.name) + " " + std::to_string(row) + "." + std::to_string(column);
                    texts += '\0';
                }
                if (!column && table.hasId)
                    put(to, row == 0 ? 9 : row == 1 ? 4 : row == 2 ? 9 : 10 + (rows - row) * (row % 3 + 1));
            }
        std::string file = "WDBC";
        for (const uint32_t word : { rows, table.columns, table.rowBytes, uint32_t(texts.size()) }) file.append(reinterpret_cast<const char*>(&word), 4);
        return file + data + texts;
    }

    /// A file for each table of the catalogue; one without rows, Startup_Strings.
    inline std::vector<std::string> MakeAll()
    {
        std::vector<std::string> files;
        for (const Table& table : kTables)
            files.push_back(Make(table, !std::strcmp(table.name, "Startup_Strings") ? 0 : !std::strcmp(table.name, "Spell") ? 300 : 7));
        return files;
    }

    /// The files of a folder, "<name>.dbc", an empty one for each that is not there.
    inline std::vector<std::string> ReadAll(const std::string& folder, uint32_t& found)
    {
        std::vector<std::string> files(kTableCount);
        found = 0;
        for (uint32_t i = 0; i < kTableCount; ++i)
        {
            std::FILE* file = std::fopen((folder + "/" + kTables[i].name + ".dbc").c_str(), "rb");
            if (!file) continue;
            char buffer[65536];
            for (size_t got; (got = std::fread(buffer, 1, sizeof buffer, file)) != 0;) files[i].append(buffer, got);
            std::fclose(file);
            ++found;
        }
        return files;
    }

    /// Every table against its file; how many are the same whole. Prints those that are not.
    inline uint32_t CompareAll(const WXL_DbcApi& api, const std::vector<std::string>& files, uint32_t language, const char* what)
    {
        uint32_t same = 0, tables = 0;
        uint64_t rows = 0, values = 0, stray = 0;
        for (uint32_t i = 0; i < kTableCount; ++i)
        {
            if (files[i].empty()) continue;
            ++tables;
            const Outcome out = Compare(api, kTables[i], files[i], language);
            rows += out.rows, values += out.values, stray += out.stray;
            if (!out.faults) ++same;
            else std::printf("FAIL %s: %s: %llu faults, the first: %s\n", what, kTables[i].name, (unsigned long long)out.faults, out.first.c_str());
        }
        std::printf("%s: %u tables of %u the same as their files: %llu rows, %llu values, %llu stray texts\n", what, same, tables,
                    (unsigned long long)rows, (unsigned long long)values, (unsigned long long)stray);
        return same;
    }

    // ---- the rules ----

    /// A file made of rows given as words, the texts apart.
    inline std::string Words(const Table& table, const std::vector<std::string>& rows, const std::string& texts)
    {
        std::string file = "WDBC";
        for (const uint32_t word : { uint32_t(rows.size()), table.columns, table.rowBytes, uint32_t(texts.size()) })
            file.append(reinterpret_cast<const char*>(&word), 4);
        for (const std::string& row : rows) file += row + std::string(table.rowBytes - row.size(), '\0');
        return file + texts;
    }
    inline const Table& Named(const char* name)
    {
        for (const Table& table : kTables)
            if (!std::strcmp(table.name, name)) return table;
        return kTables[0];
    }

    /// Two files whose every byte is written here, for the rules that say what is answered: an enchantment's condition, which
    /// has columns of one byte, and an item's subclass, whose rows have no id.
    inline void Plant(std::vector<std::string>& files)
    {
        const std::string condition("\x05\0\0\0" "\x01\x02\x03\x04\xFF" "\x0A\0\0\0\x0B\0\0\0\x0C\0\0\0\x0D\0\0\0\xFE\xFF\xFF\xFF"
                                    "\x11\x12\x13\x14\x15" "\x21\x22\x23\x24\x80", 4 + 5 + 20 + 5 + 5);
        files[&Named("SpellItemEnchantmentCondition") - kTables] = Words(Named("SpellItemEnchantmentCondition"), { condition }, std::string(1, '\0'));
        std::string first(Named("ItemSubClass").rowBytes, '\0'), second = first;
        first[0] = 2, second[0] = 4;
        first[4] = 7, second[4] = 7;
        const std::vector<Place> places = Places(Named("ItemSubClass"));
        for (uint32_t column = 0; column < places.size(); ++column)
            if (places[column].kind == Kind::Localised) // a text for each language: "a0" to "p0", "a1"...
            {
                const uint32_t language = (places[column].offset - places[column].first) / 4;
                if (language < 16) second[places[column].offset] = char(1 + language * 2);
                if (language == 0) first[places[column].offset] = 1; // a text in the first language alone
                if (language == 16) second[places[column].offset] = 0x7F;
            }
        std::string texts(1, '\0');
        for (char c = 'a'; c < 'a' + 16; ++c) texts += c, texts += '\0';
        files[&Named("ItemSubClass") - kTables] = Words(Named("ItemSubClass"), { first, second }, texts);
    }

    /// The rules over MakeAll with Plant. `check` is called with each and what it is. No table may have been opened before.
    template <class Check>
    void Rules(const WXL_DbcApi& api, uint32_t language, Check check)
    {
        check(api.structSize == sizeof(WXL_DbcApi) && api.apiVersion == 1, "the size and the version");
        // Handles that Open did not give: none, an address in the middle, the next table's before it was opened.
        char               why[200] = "x";
        const WXL_DbcTable achievement = api.Open("Achievement", why, sizeof why);
        check(achievement && !*why, "a table opened leaves no reason");
        int32_t local = 5;
        const auto* bytes = reinterpret_cast<const char*>(achievement);
        for (const void* handle : { static_cast<const void*>(nullptr), static_cast<const void*>(&local), static_cast<const void*>(bytes + 1),
                                    static_cast<const void*>(bytes + 2 * sizeof(void*)), static_cast<const void*>(bytes - 2 * sizeof(void*)),
                                    reinterpret_cast<const void*>(~uintptr_t(0)) })
        {
            const auto table = static_cast<WXL_DbcTable>(handle);
            check(!api.RowCount(table) && !api.LowestId(table) && !api.HighestId(table) && api.PlaceOf(table, 9) == WXL_DBC_NONE &&
                      !api.IdAt(table, 0, &local) && local == 5 && api.Column(table, "ID", 0) == WXL_DBC_NONE && !api.Value(table, 0, 0) &&
                      api.Float(table, 0, 0) == 0.0f && !api.Text(table, 0, 0),
                  "a handle that is none");
        }
        check(!api.IdAt(achievement, 0, nullptr), "no place for the id");

        // Names.
        check(!api.Open(nullptr, why, sizeof why) && !std::strcmp(why, "no name"), "no name");
        check(!api.Open("", why, sizeof why) && !std::strcmp(why, "no name"), "an empty name");
        check(!api.Open("NoSuchTable", why, sizeof why) && !std::strcmp(why, "no table named 'NoSuchTable'"), "an unknown name");
        check(!api.Open("NoSuchTable", nullptr, 0) && !api.Open("NoSuchTable", why, 0), "an unknown name, no reason asked");
        char small[6] = "xxxxx";
        check(!api.Open("NoSuchTable", small, 5) && !std::strcmp(small, "no t") && small[5] == 0, "a reason cut to its place");
        check(!api.Open("Emotes", why, sizeof why) && !api.Open("Light", why, sizeof why), "a table left out");
        check(!api.Open("Spell.dbc", why, sizeof why), "a name with its ending");
        const WXL_DbcTable spell = api.Open("Spell", why, sizeof why);
        check(spell && api.Open("sPELL", nullptr, 0) == spell && api.Open("Spell", nullptr, 0) == spell, "a name in any case, the same handle");
        check(api.Column(spell, "ID", 0) == 0 && api.Column(spell, "id", 0) == WXL_DBC_NONE && api.Column(spell, "", 0) == WXL_DBC_NONE &&
                  api.Column(spell, nullptr, 0) == WXL_DBC_NONE && api.Column(spell, "ID", 1) == WXL_DBC_NONE,
              "the names of columns");
        const uint32_t reagent = api.Column(spell, "Reagent", 0), name = api.Column(spell, "Name_lang", 0);
        check(reagent != WXL_DBC_NONE && api.Column(spell, "Reagent", 7) == reagent + 7 && api.Column(spell, "Reagent", 8) == WXL_DBC_NONE &&
                  api.Column(spell, "Reagent", WXL_DBC_NONE) == WXL_DBC_NONE,
              "an array and its end");
        check(name != WXL_DBC_NONE && api.Column(spell, "Name_lang", 1) == WXL_DBC_NONE, "a localised text is one column by its name");

        // A seat of a vehicle, whose columns the catalogue names itself: the bones and the vector of the camera.
        const WXL_DbcTable seat = api.Open("VehicleSeat", nullptr, 0);
        check(api.Column(seat, "VehicleRideAnimLoop", 0) == 35 && api.Column(seat, "VehicleEnterAnimBone", 0) == 36 &&
                  api.Column(seat, "VehicleExitAnimBone", 0) == 37 && api.Column(seat, "VehicleRideAnimLoopBone", 0) == 38 &&
                  api.Column(seat, "VehicleEnterAnimDelay", 0) == 39,
              "the bones of a seat");
        check(api.Column(seat, "CameraExitingDuration", 0) == 49 && api.Column(seat, "CameraOffset", 0) == 50 && api.Column(seat, "CameraOffset", 2) == 52 &&
                  api.Column(seat, "CameraOffset", 3) == WXL_DBC_NONE && api.Column(seat, "CameraPosChaseRate", 0) == 53,
              "the camera of a seat");

        // The rows of the condition, every value as written in Plant.
        const WXL_DbcTable condition = api.Open("SpellItemEnchantmentCondition", nullptr, 0);
        const auto value = [&](const char* column, uint32_t element) { return api.Value(condition, 0, api.Column(condition, column, element)); };
        check(api.RowCount(condition) == 1 && api.LowestId(condition) == 5 && api.HighestId(condition) == 5 && api.PlaceOf(condition, 5) == 0,
              "one row");
        check(value("Lt_operandType", 0) == 1 && value("Lt_operandType", 4) == 0xFF && value("Operator", 0) == 0x11 && value("Operator", 4) == 0x15 &&
                  value("Rt_operandType", 4) == 0x80 && value("Logic", 0) == 0,
              "a byte is widened without its sign, each element its own");
        check(value("Lt_operand", 0) == 10 && int32_t(value("Lt_operand", 4)) == -2, "a whole number after bytes, with its sign");
        // The subclass: no id, a text in the client's language by any of its columns.
        const WXL_DbcTable sub  = api.Open("ItemSubClass", nullptr, 0);
        const uint32_t     text = api.Column(sub, "DisplayName_lang", 0);
        int32_t            id   = 77;
        check(api.RowCount(sub) == 2 && api.LowestId(sub) == 0 && api.HighestId(sub) == 1 && api.PlaceOf(sub, 1) == 1 && api.PlaceOf(sub, 4) == WXL_DBC_NONE &&
                  api.IdAt(sub, 1, &id) && id == 1 && !api.IdAt(sub, 2, &id) && id == 1,
              "rows without an id are numbered by their place");
        check(api.Value(sub, 1, 0) == 4 && api.Value(sub, 1, 1) == 7 && !std::strcmp(api.Text(sub, 0, text), ""), "their columns, and no text in the language of the client");
        const char want[2] = { char('a' + language), 0 };
        for (uint32_t i = 0; i < 17; ++i) check(!std::strcmp(api.Text(sub, 1, text + i), want), "a localised text");
        check(!api.Value(sub, 1, text + 16), "the flags of a localised text are no number");
        // A file without rows.
        const WXL_DbcTable empty = api.Open("Startup_Strings", why, sizeof why);
        check(empty && !*why && !api.RowCount(empty) && !api.LowestId(empty) && !api.HighestId(empty) && api.PlaceOf(empty, 0) == WXL_DBC_NONE &&
                  !api.IdAt(empty, 0, &id) && !api.Text(empty, 0, 1) && api.Column(empty, "ID", 0) == 0,
              "a table without rows");
    }
}
