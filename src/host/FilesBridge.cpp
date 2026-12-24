// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.files service over a 64-bit client's "files" table: the client reads the whole file, the copy it would open
// itself, and hands its bytes over in one call, which goes to the caller's sink as the caller's code. A fault in the
// sink is caught before any frame of the client is left. The client is in the middle of its read then: nothing here
// calls a function of its tables or raises a script error. What a fault takes back from the extension is the core's own
// lists, and its table of entities, which the client closes from inside any of its calls.

#include "host/Bridges.hpp"

#include "common/Log.hpp"
#include "host/ClientTables.hpp"
#include "runtime/Owners.hpp"
#include "runtime/extensions/Services.hpp"
#include "wxl/abi/Files.h"

#include <windows.h>

namespace
{
    namespace cf     = wxl::host::client::files;
    namespace owners = wxl::runtime::owners;

    DWORD g_thread = 0; ///< the client's main thread; 0 before the archives are open

    struct Reading
    {
        owners::Id          owner;
        const WXL_ByteSink* sink;
        const void*         bytes;
        uint32_t            size;
        bool                faulted;
    };

    void CallSink(void* context)
    {
        auto* r = static_cast<Reading*>(context);
        r->sink->Write(r->sink->ctx, r->bytes, r->size);
    }

    void Write(void* user, const void* bytes, uint32_t size)
    {
        auto* r  = static_cast<Reading*>(user);
        r->bytes = bytes;
        r->size  = size;
        if (!owners::Call(r->owner, "WXL_ByteSink::Write", &CallSink, r)) r->faulted = true;
    }

    int __cdecl Read(const char* name, uint32_t maxSize, const WXL_ByteSink* sink)
    {
        if (!name || !*name || !sink || !sink->Write) return WXL_E_INVALID_ARGUMENT;
        if (!g_thread) return WXL_E_NOT_FOUND;
        const owners::Id owner = owners::Current();
        if (GetCurrentThreadId() != g_thread)
        {
            WLOG_WARN("files: Read of '%s' called by '%s' off the main thread: refused", name, owners::Name(owner));
            return WXL_E_DENIED;
        }
        if (!owners::Running(owner)) return WXL_E_DENIED;
        Reading r{ owner, sink, nullptr, 0, false };
        switch (cf::Read(name, 0, maxSize, &Write, &r))
        {
            case cf::kOk:       return r.faulted ? WXL_E_DENIED : WXL_OK;
            case cf::kNotFound: return WXL_E_NOT_FOUND;
            case cf::kTooLarge: return WXL_E_DENIED;
            default:            return WXL_E_MISMATCH;
        }
    }

    const WXL_FilesApi g_api = { sizeof(WXL_FilesApi), WXL_FILES_API_VERSION, &Read };
}

namespace wxl::host
{
    bool PublishFiles()
    {
        if (!client::g_files) return false;
        runtime::extensions::PublishInterface(WXL_FILES_API_NAME, WXL_FILES_API_VERSION, const_cast<WXL_FilesApi*>(&g_api));
        return true;
    }

    void ArchivesOpen() { g_thread = GetCurrentThreadId(); }

    void ArchivesClosed() { g_thread = 0; }
}
