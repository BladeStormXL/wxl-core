// SPDX-License-Identifier: GPL-3.0-or-later
// A read is SFile::OpenEx (0x00424B50) with no archive named and the flag 0x20000, as the client's database loader
// opens a .dbc (WowClientDB_Common<T>::Load): the open goes through the client's search (System_SFile2::FindFile
// 0x00424780), so the copy found is the one the client would use, and through the detours of the open, so a redirect,
// a provider or a transform of an extension answers as it does for the client. With 0x20000 the client reads the
// whole file into a buffer of its own inside the open: the size is then asked of the handle (SFileGetFileSize
// 0x004218C0) and checked against the caller's limit before any buffer is made here, and the bytes are copied out of
// the client's buffer by one SFileReadFile (0x00422530). The limit therefore bounds what the caller is given and what
// is allocated here, not what the client itself read to open the file.
//
// SFileGetFileSize answers 0xFFFFFFFF for an archive file whose size it cannot tell, and writes the high half only
// for a plain file: it is set to zero before the call.
//
// Before the archives are mounted the client's search finds no archive file (it answers file not found; a loose
// file or an extension's provider could still answer). The service does not ask the client then: it answers
// WXL_E_NOT_FOUND until the stage that follows the mount, and is told of it by ArchivesOpen.

#include "engine/storage/FilesService.hpp"

#include "common/Log.hpp"
#include "runtime/Owners.hpp"
#include "wxl/game/Io.hpp"

#include <windows.h>

#include <cstddef>
#include <new>
#include <vector>

namespace wxl::storage::files
{
    namespace
    {
        namespace io     = wxl::game::io;
        namespace owners = wxl::runtime::owners;

        /// What SFileGetFileSize answers when it cannot tell the size.
        constexpr uint32_t kSizeUnknown = 0xFFFFFFFF;

        DWORD g_thread = 0; ///< the client's main thread; 0 before the archives are mounted

        int Open(const char* name, void** handle) { return io::FileOpen(name, io::kOpenWholeFile, handle); }
        uint32_t Size(void* handle, uint32_t* high) { return io::FileSize(handle, high); }
        int ReadBytes(void* handle, void* to, uint32_t count, uint32_t* got) { return io::FileRead(handle, to, count, got); }
        void Close(void* handle) { io::FileClose(handle); }
        const Client  g_clients = { &Open, &Size, &ReadBytes, &Close };
        const Client* g_client  = &g_clients;

        struct Written
        {
            const WXL_ByteSink* sink;
            const uint8_t*      bytes;
            uint32_t            size;
        };

        void Write(void* context)
        {
            auto* w = static_cast<Written*>(context);
            w->sink->Write(w->sink->ctx, w->bytes, w->size);
        }

        /// The file's bytes into `bytes`; the handle is closed on every path.
        int ReadWhole(const char* name, uint32_t maxSize, std::vector<uint8_t>& bytes)
        {
            void* handle = nullptr;
            if (!g_client->open(name, &handle) || !handle) return WXL_E_NOT_FOUND;
            uint32_t       high   = 0;
            const uint32_t size   = g_client->size(handle, &high);
            int            answer = WXL_OK;
            if (size == kSizeUnknown)
                answer = WXL_E_MISMATCH;
            else if (high || size > maxSize)
                answer = WXL_E_DENIED;
            else if (size)
            {
                try
                {
                    bytes.resize(size);
                }
                catch (const std::bad_alloc&)
                {
                    answer = WXL_E_MISMATCH;
                }
                uint32_t got = 0;
                if (answer == WXL_OK && (!g_client->read(handle, bytes.data(), size, &got) || got != size)) answer = WXL_E_MISMATCH;
            }
            g_client->close(handle);
            return answer;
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

            std::vector<uint8_t> bytes;
            const int            answer = ReadWhole(name, maxSize, bytes);
            if (answer != WXL_OK || bytes.empty()) return answer;
            // The sink is the caller's code: a fault in it disables the caller and nothing more.
            Written w{ sink, bytes.data(), static_cast<uint32_t>(bytes.size()) };
            return owners::Call(owner, "WXL_ByteSink::Write", &Write, &w) ? WXL_OK : WXL_E_DENIED;
        }

        /// It ends before List: this client lists no folder.
        const WXL_FilesApi g_api = { offsetof(WXL_FilesApi, List), WXL_FILES_API_VERSION, &Read, nullptr, nullptr };
    }

    const WXL_FilesApi* Api() { return &g_api; }

    void ArchivesOpen() { g_thread = GetCurrentThreadId(); }

    void Use(const Client* client) { g_client = client ? client : &g_clients; }

    void Forget() { g_thread = 0; }
}
