// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.dbc service: names, columns and types, the same for both clients. The rows are read by a Source, which each
// client has its own of: engine/dbc/ClientRows.cpp and host/DbcBridge.cpp.

#pragma once

#include "wxl/abi/Dbc.h"

#include <cstdint>

namespace wxl::runtime::dbc
{
    /// What stands between a table of the catalogue and its rows.
    enum class Held : uint8_t
    {
        Yes,
        NotYet, ///< the client has not read its tables, or has let them go
        No,     ///< this client does not hold the table
        Other,  ///< it does, with other columns than those of the catalogue
    };

    /// A column of a table, as a Source reads it.
    struct Column
    {
        uint32_t number;
        uint16_t field;   ///< in the table's fields
        uint16_t element; ///< of the field; 0 for a localised text
        bool     byte;
    };

    /// The rows of a client. `table` is a place in kTables. `held` is asked at each Open; the others only for a table it
    /// answered Yes for, any time after. A place is held against the rows there are at the moment of the call: past them each
    /// answers false, null or WXL_DBC_NONE and writes nothing.
    struct Source
    {
        Held (*held)(uint32_t table);
        uint32_t (*rows)(uint32_t table);
        /// The smallest and the largest number of a row; not asked when there is none.
        bool (*ends)(uint32_t table, int32_t& lowest, int32_t& highest);
        uint32_t (*place)(uint32_t table, int32_t id);
        bool (*id)(uint32_t table, uint32_t place, int32_t& id);
        bool (*number)(uint32_t table, uint32_t place, const Column& column, uint32_t& bits);
        const char* (*text)(uint32_t table, uint32_t place, const Column& column);
    };

    /// The service's table over `source`, which stays for the process. Null: it answers nothing, as before the first call.
    const WXL_DbcApi* Api();
    void              Use(const Source* source);
}
