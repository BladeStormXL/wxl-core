// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.dbc service over a 64-bit client's "rows" table: the client gives its rows by the number of a column in the 3.3.5
// file, and the names and the types of the columns are the catalogue's (runtime/dbc). The client reads its tables once, before
// its login screen, and a table, its counts, a place and a text then hold until it ends: they are asked for at the first Open.
//
// Any thread, two at once. A handle reaches another thread after the Open that gave it, which wrote what is held here.

#include "host/Bridges.hpp"

#include "host/ClientTables.hpp"
#include "runtime/dbc/Catalog.hpp"
#include "runtime/dbc/Dbc.hpp"
#include "runtime/extensions/Services.hpp"

#include <mutex>

namespace
{
    namespace client = wxl::host::client;
    namespace cr     = wxl::host::client::rows;
    namespace dbc    = wxl::runtime::dbc;

    static_assert(WXL_DBC_NONE == client::kNoRow);

    struct Table
    {
        const void*    client = nullptr; ///< null until the first Open that found it
        ext_rows_table told   = {};
    };

    std::mutex g_finding;
    Table      g_tables[dbc::kTableCount]; ///< written under g_finding, each once

    dbc::Held Held(uint32_t table)
    {
        std::lock_guard<std::mutex> guard(g_finding);
        Table& held = g_tables[table];
        if (held.client) return cr::Serving() ? dbc::Held::Yes : dbc::Held::NotYet;
        ext_rows_table told  = {};
        const void*    found = cr::Find(dbc::kTables[table].name, told);
        // A client that has read its tables holds Spell.
        if (!found) return cr::Find("Spell", told) ? dbc::Held::No : dbc::Held::NotYet;
        if (told.columns != dbc::kTables[table].columns) return dbc::Held::Other;
        held.told   = told;
        held.client = found;
        return dbc::Held::Yes;
    }

    uint32_t Rows(uint32_t table) { return cr::Serving() ? g_tables[table].told.rows : 0; }

    bool Ends(uint32_t table, int32_t& lowest, int32_t& highest)
    {
        lowest = g_tables[table].told.least_id, highest = g_tables[table].told.most_id;
        return true;
    }

    uint32_t Place(uint32_t table, int32_t id) { return cr::Place(g_tables[table].client, id); }

    bool Id(uint32_t table, uint32_t place, int32_t& id) { return cr::Id(g_tables[table].client, place, id); }

    bool Number(uint32_t table, uint32_t place, const dbc::Column& column, uint32_t& bits)
    {
        return cr::Number(g_tables[table].client, place, column.number, bits);
    }

    const char* Text(uint32_t table, uint32_t place, const dbc::Column& column)
    {
        return cr::Text(g_tables[table].client, place, column.number);
    }

    const dbc::Source g_rows = { &Held, &Rows, &Ends, &Place, &Id, &Number, &Text };
}

namespace wxl::host
{
    bool PublishDbc()
    {
        if (!cr::Serving()) return false;
        dbc::Use(&g_rows);
        runtime::extensions::PublishInterface(WXL_DBC_API_NAME, WXL_DBC_API_VERSION, const_cast<WXL_DbcApi*>(dbc::Api()));
        return true;
    }
}
