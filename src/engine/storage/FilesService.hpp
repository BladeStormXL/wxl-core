// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.files service: a file read whole through the client's own open.

#pragma once

#include "wxl/abi/Files.h"

namespace wxl::storage::files
{
    /// The service's table.
    const WXL_FilesApi* Api();

    /// The client has mounted its archives and the calling thread is its main thread: reads are answered from here
    /// on, on this thread.
    void ArchivesOpen();

    /// The client's file calls, as the service makes them.
    struct Client
    {
        int (*open)(const char* name, void** handle);                          ///< nonzero when found
        uint32_t (*size)(void* handle, uint32_t* high);                        ///< the low half; 0xFFFFFFFF: unknown
        int (*read)(void* handle, void* to, uint32_t count, uint32_t* got);    ///< nonzero when it read
        void (*close)(void* handle);
    };

    /// Other calls than the client's, null for the client's: for a test, whose image holds its own code where the
    /// client's file functions are.
    void Use(const Client* client);

    /// Back to before ArchivesOpen: for a test.
    void Forget();
}
