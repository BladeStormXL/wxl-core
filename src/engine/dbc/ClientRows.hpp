// SPDX-License-Identifier: GPL-3.0-or-later
// The rows of the 32-bit client's tables, read where its stores hold them. Stores.gen.cpp is generated.

#pragma once

#include "runtime/dbc/Catalog.hpp"
#include "runtime/dbc/Dbc.hpp"

#include <cstddef>
#include <cstdint>

namespace wxl::dbc
{
    /// A store of the client, WowClientDB<T> or WowClientDB_RLE<T>: a table once its file is read.
    struct Store
    {
        void*        vtable;
        int32_t      loaded;  ///< 0 also for a file without rows
        int32_t      rows;
        int32_t      highest; ///< of the ids, as `lowest`
        int32_t      lowest;
        const char*  texts;
        void*        second;  ///< a second vtable; in an RLE store the block of its records
        void*        records; ///< the block of the records, one after another; in an RLE store a pointer to each
        void* const* byId;    ///< the record of an id less `lowest`; null where there is none
    };

    /// Where one table of the catalogue is: the generated half that only this client has.
    struct Layout
    {
        uintptr_t       store;
        uint16_t        recordBytes;
        uint16_t        id;      ///< the offset of the number of the row, a member of its own when no column is
        bool            rle;
        bool            late;    ///< read at its first use, not with the others
        const uint16_t* offsets; ///< of the first element of each field of the catalogue
    };
    extern const Layout kLayouts[runtime::dbc::kTableCount];

    /// Over the client's stores.
    const runtime::dbc::Source* ClientRows();

    /// For a test: where the stores are, one for each table of the catalogue, and the flag that says the records of an RLE
    /// store are packed; null for the client's.
    void UseStores(const Store* const* stores, const int32_t* packed);

    /// One 32-bit value of a record packed by the client (CompressRow): `at` and the three bytes after it, in the record of
    /// `size` bytes that starts at `from`. Reads no further than the bytes that make it.
    uint32_t Unpack(const uint8_t* from, uint32_t at, uint32_t size);
}
