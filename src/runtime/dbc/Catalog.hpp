// SPDX-License-Identifier: GPL-3.0-or-later
// The catalogue of wxl.dbc: the tables of the 3.3.5a client and the columns of their files, by name. One for both
// clients; Catalog.gen.cpp is generated.

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace wxl::runtime::dbc
{
    /// What a column holds. A byte is a column of one byte in the file, the others of four. A localised text has a column
    /// for each language and one for its flags.
    enum class Kind : uint8_t { Number, Float, Byte, Text, Localised };

    constexpr uint32_t kLanguages       = 16;             ///< of a localised text
    constexpr uint32_t kLanguageColumns = kLanguages + 1; ///< the columns of a localised text
    constexpr uint32_t kTableCount      = 236;

    struct Field
    {
        const char* name;
        uint16_t    column; ///< the place of its first element in the file
        uint16_t    count;  ///< its elements; 1 for a localised text
        Kind        kind;

        /// Its columns in the file.
        constexpr uint32_t Columns() const { return kind == Kind::Localised ? kLanguageColumns : count; }
    };

    struct Table
    {
        const char*  name;
        const Field* first;
        uint32_t     fieldCount;
        uint32_t     columns;  ///< in the file
        uint32_t     rowBytes; ///< in the file
        bool         hasId;    ///< whether a column numbers the rows; else a row's number is its place

        std::span<const Field> Fields() const { return { first, fieldCount }; }
    };

    extern const Table kTables[kTableCount];

    /// The place in kTables of a table, its name in either case; kTableCount when there is none.
    uint32_t FindTable(const char* name);
}
