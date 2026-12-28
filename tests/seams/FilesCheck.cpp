// SPDX-License-Identifier: GPL-3.0-or-later
// The files service over stand-ins of the client's file calls: the size checked
// before the read, the handle closed on every path, the one write, and who may call. The open itself, with the flag
// of the client's own loader, is the client's: this test's image holds its own code where the client's file functions are.

#include "tests/seams/Harness.hpp"

#include "engine/storage/FilesService.hpp"
#include "runtime/Owners.hpp"

#include <windows.h>

#include <cstring>
#include <string>
#include <vector>

namespace harness
{
    namespace
    {
        namespace files  = wxl::storage::files;
        namespace owners = wxl::runtime::owners;

        struct FakeFile
        {
            std::string bytes;
            uint32_t    sizeLow  = 0;
            uint32_t    sizeHigh = 0;
            uint32_t    given    = 0; ///< bytes a read hands over
            bool        fails    = false;
        };
        FakeFile*   g_file  = nullptr; ///< what the open finds, if anything
        int         g_opens = 0, g_closes = 0, g_reads = 0, g_sizes = 0;


        std::string g_name;

        int FakeOpen(const char* name, void** result)
        {
            g_name    = name;
            *result   = g_file;
            if (!g_file) return 0;
            ++g_opens;
            return 1;
        }
        /// As the client's for an archive file: the high half is not written.
        uint32_t FakeSize(void* file, uint32_t* high)
        {
            ++g_sizes;
            const auto* f = static_cast<FakeFile*>(file);
            if (f->sizeHigh && high) *high = f->sizeHigh;
            return f->sizeLow;
        }
        int FakeRead(void* file, void* buffer, uint32_t count, uint32_t* read)
        {
            ++g_reads;
            const auto*    f = static_cast<FakeFile*>(file);
            const uint32_t n = f->given < count ? f->given : count;
            std::memcpy(buffer, f->bytes.data(), n);
            if (read) *read = n;
            return f->fails ? 0 : 1;
        }
        void FakeClose(void*)
        {
            ++g_closes;
        }

        struct Got
        {
            std::string bytes;
            int         writes  = 0;
            bool        faults  = false;
            owners::Id  current = 0;
        };
        void __cdecl SinkWrite(void* ctx, const void* data, unsigned int len)
        {
            auto* got = static_cast<Got*>(ctx);
            ++got->writes;
            got->current = owners::Current();
            got->bytes.append(static_cast<const char*>(data), len);
            if (got->faults) *static_cast<volatile int*>(nullptr) = 1;
        }

        FakeFile File(const std::string& bytes)
        {
            FakeFile f;
            f.bytes   = bytes;
            f.sizeLow = static_cast<uint32_t>(bytes.size());
            f.given   = f.sizeLow;
            return f;
        }

        DWORD WINAPI ReadOffThread(LPVOID p)
        {
            Got                got;
            const WXL_ByteSink sink{ &got, &SinkWrite };
            *static_cast<int*>(p) = files::Api()->Read("a.dbc", 100, &sink);
            return 0;
        }
    }

    void CheckFiles()
    {
        static const files::Client client = { &FakeOpen, &FakeSize, &FakeRead, &FakeClose };
        files::Use(&client);
        const WXL_FilesApi* const api = files::Api();
        CHECK(api->structSize == offsetof(WXL_FilesApi, List) && !api->List && !api->ReadArchived && api->apiVersion == WXL_FILES_API_VERSION);
        Got                got;
        const WXL_ByteSink sink{ &got, &SinkWrite };
        FakeFile           file = File(std::string("WDBC\0\1\2", 7));

        // Before the archives are mounted: not found, and the client is not asked.
        files::Forget();
        g_file = &file;
        CHECK(api->Read("DBFilesClient\\Map.dbc", 100, &sink) == WXL_E_NOT_FOUND && g_opens == 0 && g_name.empty());
        files::ArchivesOpen();

        // One write, the handle closed.
        CHECK(api->Read("DBFilesClient\\Map.dbc", 7, &sink) == WXL_OK);
        CHECK(g_name == "DBFilesClient\\Map.dbc");
        CHECK(got.writes == 1 && got.bytes == file.bytes && got.current == owners::kCore && g_opens == 1 && g_closes == 1 && g_reads == 1);

        // Larger than asked: refused on its size alone, nothing read or written.
        got = Got{};
        CHECK(api->Read("a.dbc", 6, &sink) == WXL_E_DENIED && g_reads == 1 && got.writes == 0 && g_opens == 2 && g_closes == 2);
        file.sizeHigh = 1; // 4 GiB and more
        CHECK(api->Read("a.dbc", 0xFFFFFFFF, &sink) == WXL_E_DENIED && g_reads == 1 && got.writes == 0 && g_closes == 3);
        file.sizeHigh = 0;
        // A size the client cannot tell, a read that fails, a read that comes short.
        file.sizeLow = 0xFFFFFFFF;
        CHECK(api->Read("a.dbc", 0xFFFFFFFF, &sink) == WXL_E_MISMATCH && g_reads == 1 && got.writes == 0 && g_closes == 4);
        file.sizeLow = 7;
        file.fails   = true;
        CHECK(api->Read("a.dbc", 100, &sink) == WXL_E_MISMATCH && g_reads == 2 && got.writes == 0 && g_closes == 5);
        file.fails = false;
        file.given = 6;
        CHECK(api->Read("a.dbc", 100, &sink) == WXL_E_MISMATCH && g_reads == 3 && got.writes == 0 && g_closes == 6);
        // An empty file: found, and nothing to write.
        FakeFile empty = File("");
        g_file         = &empty;
        CHECK(api->Read("a.dbc", 0, &sink) == WXL_OK && g_reads == 3 && got.writes == 0 && g_closes == 7);
        // No such file; null arguments and an empty name do not reach the client.
        g_file = nullptr;
        CHECK(api->Read("a.dbc", 100, &sink) == WXL_E_NOT_FOUND && got.writes == 0 && g_opens == 7 && g_closes == 7);
        g_name.clear();
        const WXL_ByteSink noWrite{ &got, nullptr };
        CHECK(api->Read(nullptr, 100, &sink) == WXL_E_INVALID_ARGUMENT && api->Read("", 100, &sink) == WXL_E_INVALID_ARGUMENT &&
              api->Read("a.dbc", 100, nullptr) == WXL_E_INVALID_ARGUMENT && api->Read("a.dbc", 100, &noWrite) == WXL_E_INVALID_ARGUMENT);
        CHECK(g_name.empty());

        // Another thread: refused, the client not asked.
        file   = File("abc");
        g_file = &file;
        int          answer = -1;
        const HANDLE thread = CreateThread(nullptr, 0, &ReadOffThread, &answer, 0, nullptr);
        CHECK(thread && WaitForSingleObject(thread, 10000) == WAIT_OBJECT_0);
        if (thread) CloseHandle(thread);
        CHECK(answer == WXL_E_DENIED && g_opens == 7);

        // An extension: the write is its own code. One whose sink faults is disabled, the handle closed all the same,
        // and it reads nothing more.
        const owners::Id ext = owners::Add("files-check");
        owners::Run(ext, "read", [&] { answer = api->Read("a.dbc", 100, &sink); });
        CHECK(answer == WXL_OK && got.writes == 1 && got.bytes == "abc" && got.current == ext && g_opens == 8 && g_closes == 8);
        got        = Got{};
        got.faults = true;
        owners::Run(ext, "read", [&] { answer = api->Read("a.dbc", 100, &sink); });
        CHECK(answer == WXL_E_DENIED && got.writes == 1 && g_opens == 9 && g_closes == 9 && !owners::Running(ext));
        got = Got{};
        owners::Run(ext, "read", [&] { answer = api->Read("a.dbc", 100, &sink); });
        CHECK(answer == WXL_E_DENIED && got.writes == 0 && g_opens == 9);
        files::Forget();
        files::Use(nullptr);
    }
}
