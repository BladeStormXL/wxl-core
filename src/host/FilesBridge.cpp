// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.files service over a 64-bit client's "files" table: the client reads the whole file, the copy it would open
// itself, and hands its bytes over in one call, which goes to the caller's sink as the caller's code. A fault in the
// sink is caught before any frame of the client is left. The client is in the middle of its read then: nothing here
// calls a function of its tables or raises a script error. What a fault takes back from the extension is the core's own
// lists, and its table of entities, which the client closes from inside any of its calls.
//
// The names of a folder are kept here while the client reads its archives, and told once it is done: the extension may then call
// what it likes, and read one of the files.
//
// The number of a file is the one question of any thread, as it is for the client. A name goes to the client as it was given: whether digits
// alone are a file by its number is the client's to say.

#include "host/Bridges.hpp"

#include "common/Log.hpp"
#include "host/ClientTables.hpp"
#include "runtime/Owners.hpp"
#include "runtime/extensions/Services.hpp"
#include "wxl/abi/Files.h"

#include <windows.h>

#include <atomic>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace
{
    namespace cf     = wxl::host::client::files;
    namespace owners = wxl::runtime::owners;

    std::atomic<DWORD> g_thread{ 0 }; ///< the client's main thread; 0 before the archives are open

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

    /// WXL_OK when the caller may go on: the archives are open, the main thread, an extension that runs.
    int May(const char* what, const char* name)
    {
        if (!g_thread) return WXL_E_NOT_FOUND;
        const char* const why = GetCurrentThreadId() != g_thread ? "off the main thread" : owners::Held();
        if (!why) return owners::Running(owners::Current()) ? WXL_OK : WXL_E_DENIED;
        WLOG_WARN("files: %s of '%s' called by '%s' %s: refused", what, name, owners::Name(owners::Current()), why);
        return WXL_E_DENIED;
    }

    int ReadWith(const char* what, const char* name, uint32_t flags, uint32_t maxSize, const WXL_ByteSink* sink)
    {
        if (!name || !*name || !sink || !sink->Write) return WXL_E_INVALID_ARGUMENT;
        if (const int may = May(what, name); may != WXL_OK) return may;
        Reading r{ owners::Current(), sink, nullptr, 0, false };
        switch (cf::Read(name, flags, maxSize, &Write, &r))
        {
            case cf::kOk:       return r.faulted ? WXL_E_DENIED : WXL_OK;
            case cf::kNotFound: return WXL_E_NOT_FOUND;
            case cf::kTooLarge: return WXL_E_DENIED;
            default:            return WXL_E_MISMATCH;
        }
    }

    int __cdecl Read(const char* name, uint32_t maxSize, const WXL_ByteSink* sink) { return ReadWith("Read", name, 0, maxSize, sink); }
    int __cdecl ReadArchived(const char* name, uint32_t maxSize, const WXL_ByteSink* sink)
    {
        return ReadWith("ReadArchived", name, cf::kArchives, maxSize, sink);
    }

    /// Any thread, also while the client refuses what is for its main thread alone.
    uint32_t __cdecl Number(const char* name)
    {
        return name && *name && g_thread && owners::Running(owners::Current()) ? cf::Number(name) : 0;
    }

    struct Listing
    {
        WXL_FileListFn                           fn;
        void*                                    user;
        std::vector<std::pair<std::string, int>> names;
    };

    void CallList(void* context)
    {
        const auto* l = static_cast<const Listing*>(context);
        for (const auto& [name, folder] : l->names) l->fn(l->user, name.c_str(), folder);
    }

    int __cdecl List(const char* folder, WXL_FileListFn fn, void* user)
    {
        if (!folder || !fn) return WXL_E_INVALID_ARGUMENT;
        if (const int may = May("List", folder); may != WXL_OK) return may;
        Listing    l{ fn, user, {} };
        const auto note = [](void* context, const char* name, int isFolder) {
            static_cast<Listing*>(context)->names.emplace_back(name, isFolder ? 1 : 0);
        };
        if (!cf::List(folder, note, &l)) return WXL_E_INVALID_ARGUMENT;
        return owners::Call(owners::Current(), "WXL_FileListFn", &CallList, &l) ? WXL_OK : WXL_E_DENIED;
    }
}

namespace wxl::host
{
    bool PublishFiles()
    {
        if (!client::g_files) return false;
        // A client that lists no folder: the table ends before List. One that does not know files by their numbers: before Number.
        static WXL_FilesApi table = { offsetof(WXL_FilesApi, List), WXL_FILES_API_VERSION, &Read, nullptr, nullptr, nullptr };
        if (cf::HasList())
        {
            table.structSize   = offsetof(WXL_FilesApi, Number);
            table.List         = &List;
            table.ReadArchived = &ReadArchived;
        }
        if (cf::HasNumber())
        {
            table.structSize = sizeof table;
            table.Number     = &Number;
        }
        runtime::extensions::PublishInterface(WXL_FILES_API_NAME, WXL_FILES_API_VERSION, &table);
        return true;
    }

    void ArchivesOpen() { g_thread = GetCurrentThreadId(); }

    void ArchivesClosed() { g_thread = 0; }
}
