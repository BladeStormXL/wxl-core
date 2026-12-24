// SPDX-License-Identifier: GPL-3.0-or-later
// Test extension with hand-written entry points, for a host that serves wxl.storage. Staged under several folder
// names, its name is its file's. It registers one redirect and one provider, which answer for the names under
// "Stored\<its name>\" and "Stored\shared\", a transform twice, and both again from another thread; one whose name
// ends with "n" registers nothing, one with "m" seventy of each, one with "o" its provider twice, and one with "l"
// faults on a thread of its own before its load returns. It also holds what a disable takes back through the client:
// a table of entities, a message handler, a subscription.

#include "wxl/abi/Ecs.h"
#include "wxl/abi/Files.h"
#include "wxl/abi/Net.h"
#include "wxl/abi/Plugin.h"
#include "wxl/abi/Storage.h"
#include "wxl/Events.hpp"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstring>

namespace
{
    const WXL_Api*        g_api     = nullptr;
    const WXL_StorageApi* g_storage = nullptr;
    const WXL_FilesApi*   g_files   = nullptr;
    const WXL_EcsTable*   g_table   = nullptr;
    char                  g_name[64] = "stored";
    char                  g_letter  = 'x';
    uint32_t              g_self    = 0;
    int* volatile         g_null    = nullptr;

    std::atomic<uint32_t> g_redirects{ 0 }, g_provides{ 0 }, g_handled{ 0 }, g_strays{ 0 };
    std::atomic<int>      g_inside{ 0 }, g_most{ 0 };
    HANDLE                g_entered = nullptr, g_release = nullptr;

    void ReadName()
    {
        HMODULE module = nullptr;
        char    path[MAX_PATH] = {};
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(&ReadName), &module);
        GetModuleFileNameA(module, path, MAX_PATH);
        const char* file = std::strrchr(path, '\\');
        std::snprintf(g_name, sizeof g_name, "%s", file ? file + 1 : path);
        if (char* dot = std::strrchr(g_name, '.')) *dot = 0;
        const size_t length = std::strlen(g_name);
        if (length) g_letter = g_name[length - 1];
    }

    /// What follows "Stored\<folder>\" in `name`, or null.
    const char* Under(const char* name, const char* folder)
    {
        char         prefix[96];
        const size_t length = size_t(std::snprintf(prefix, sizeof prefix, "Stored\\%s\\", folder));
        return std::strncmp(name, prefix, length) == 0 ? name + length : nullptr;
    }
    bool Is(const char* tail, const char* file) { return tail && std::strcmp(tail, file) == 0; }

    int __cdecl Redirect(const char* name, char* out, uint32_t capacity);
    int __cdecl Provide(const char* name, const WXL_ByteSink* sink);

    int ToOwn(char* out, uint32_t capacity)
    {
        std::snprintf(out, capacity, "Stored\\%s\\to.txt", g_name);
        return 1;
    }

    /// What follows "<folder>\<its name>-" in `name`, or null.
    const char* Code(const char* name, const char* folder)
    {
        char         prefix[96];
        const size_t length = size_t(std::snprintf(prefix, sizeof prefix, "%s\\%s-", folder, g_name));
        return std::strncmp(name, prefix, length) == 0 ? name + length : nullptr;
    }

    int __cdecl Redirect(const char* name, char* out, uint32_t capacity)
    {
        ++g_redirects;
        const char* own    = Under(name, g_name);
        const char* shared = Under(name, "shared");
        // The code of the interface: to another file of it, to a file that is not, and from outside into it.
        if (Is(Code(name, "Interface\\FrameXML"), "asked.lua"))
        {
            std::snprintf(out, capacity, "Interface\\GlueXML\\%s-given.lua", g_name);
            return 1;
        }
        if (Is(Code(name, "Interface\\FrameXML"), "out.lua")) return ToOwn(out, capacity);
        if (Is(own, "into-code.txt"))
        {
            std::snprintf(out, capacity, "Interface\\FrameXML\\%s-inside.lua", g_name);
            return 1;
        }
        if (Is(own, "from.txt") || Is(shared, "from.txt")) return ToOwn(out, capacity);
        if (Is(own, "fault-redirect.txt"))
        {
            ToOwn(out, capacity);
            *g_null = 1;
        }
        if (Is(own, "register.txt"))
        {
            // Refused from inside a redirect.
            g_storage->RegisterClientRedirect(&Redirect);
            g_storage->RegisterClientProvider(&Provide);
        }
        // A claim with an empty name is a decline: the next one is asked.
        if (Is(shared, "empty-name.txt"))
        {
            if (g_letter != 'a') return ToOwn(out, capacity);
            out[0] = 0;
            return 1;
        }
        return 0;
    }

    void Write(const WXL_ByteSink* sink, const char* text) { sink->Write(sink->ctx, text, unsigned(std::strlen(text))); }

    int __cdecl Provide(const char* name, const WXL_ByteSink* sink)
    {
        ++g_provides;
        const char* own    = Under(name, g_name);
        const char* shared = Under(name, "shared");
        // Never asked for the code of the interface: it would claim it.
        if (Code(name, "Interface\\FrameXML") || Code(name, "Interface\\GlueXML"))
        {
            Write(sink, "provided");
            return 1;
        }
        if (Is(own, "to.txt"))
        {
            Write(sink, "to of ");
            Write(sink, g_name);
            return 1;
        }
        if (Is(own, "empty.txt")) return 1;
        if (Is(own, "fault-provider.txt"))
        {
            Write(sink, "partial");
            *g_null = 1;
        }
        if (Is(own, "throw.txt"))
        {
            Write(sink, "partial");
            throw 7;
        }
        // Through wxl.files, which answers on the main thread alone.
        if (Is(own, "copy.txt")) return g_files && g_files->Read("Data\\note.txt", 64, sink) == WXL_OK;
        if (Is(own, "hold.txt"))
        {
            SetEvent(g_entered);
            WaitForSingleObject(g_release, 10000);
            Write(sink, "held");
            // Faults once it is let go, with the client's thread still inside it.
            *g_null = 1;
        }
        // Waits for a second thread to be inside with it.
        if (Is(own, "slow.txt"))
        {
            const int inside = ++g_inside;
            if (inside > g_most.load()) g_most.store(inside);
            for (int waited = 0; waited < 5000 && g_most.load() < 2; ++waited) Sleep(1);
            --g_inside;
            Write(sink, "slow");
            return 1;
        }
        if (Is(shared, "file.txt"))
        {
            Write(sink, g_name);
            return 1;
        }
        // What one wrote before it declined is not the next one's.
        if (Is(shared, "second.txt"))
        {
            Write(sink, g_letter == 'a' ? "junk" : g_name);
            return g_letter != 'a';
        }
        return 0;
    }

    int __cdecl Transform(const char*, const uint8_t*, uint32_t, const WXL_ByteSink*)
    {
        ++g_strays;
        return 0;
    }
    int __cdecl StrayRedirect(const char*, char*, uint32_t)
    {
        ++g_strays;
        return 0;
    }
    int __cdecl StrayProvide(const char*, const WXL_ByteSink*)
    {
        ++g_strays;
        return 0;
    }

    void __cdecl Fault(void*) { *g_null = 1; }
    DWORD WINAPI FaultThread(void* status)
    {
        *static_cast<int*>(status) = g_api->Run(g_self, &Fault, nullptr);
        return 0;
    }
    /// A fault in this extension's code on a thread of its own, under the core's guard; what Run answered.
    int FaultOnThread()
    {
        int          status = -1;
        const HANDLE thread = CreateThread(nullptr, 0, &FaultThread, &status, 0, nullptr);
        if (!thread) return -1;
        WaitForSingleObject(thread, 10000);
        CloseHandle(thread);
        return status;
    }

    DWORD WINAPI RegisterThread(void*)
    {
        g_storage->RegisterClientRedirect(&StrayRedirect);
        g_storage->RegisterClientProvider(&StrayProvide);
        return 0;
    }

    void __cdecl OnMessage(void*, uint32_t, uint32_t, const uint8_t*, uint32_t) { ++g_handled; }

    struct Text
    {
        char   bytes[64];
        size_t size;
    };
    void __cdecl TextWrite(void* context, const void* data, unsigned int length)
    {
        auto* text = static_cast<Text*>(context);
        text->size = length < sizeof text->bytes - 1 ? length : sizeof text->bytes - 1;
        std::memcpy(text->bytes, data, text->size);
    }

    /// The services still answer at the leave of the world: its own file, through the redirect and the provider.
    void __cdecl OnWorldLeave(void*, const void*)
    {
        char name[96];
        std::snprintf(name, sizeof name, "Stored\\%s\\from.txt", g_name);
        Text               text{};
        const WXL_ByteSink sink{ &text, &TextWrite };
        const int          status = g_files ? g_files->Read(name, 64, &sink) : -1;
        g_api->Log(WXL_LOG_INFO, g_name, "world leave: read %d, %s", status, text.bytes);
    }

    const WXL_PluginInfo g_info = { sizeof(WXL_PluginInfo), WXL_API_VERSION, g_name, 1,
                                    WXL_CLIENT_BUILD,       WXL_SDK_VERSION };
}

extern "C"
{
    /// 1: calls of its redirect; 2: of its provider; 3: of its message handler; 4: the most threads inside its
    /// provider at once; 5: calls of what was never to be registered.
    WXL_EXPORT uint32_t Test_Count(int what)
    {
        return what == 1 ? g_redirects.load() : what == 2 ? g_provides.load() : what == 3 ? g_handled.load()
               : what == 4 ? uint32_t(g_most.load()) : g_strays.load();
    }
    /// Whose code runs on the calling thread, as the core sees it.
    WXL_EXPORT uint32_t Test_Self() { return g_api ? g_api->Self() : 0xFFFFFFFF; }
    /// 1 once a thread is inside the provider for hold.txt.
    WXL_EXPORT int Test_Entered() { return WaitForSingleObject(g_entered, 10000) == WAIT_OBJECT_0; }
    WXL_EXPORT void Test_Release() { SetEvent(g_release); }
    WXL_EXPORT int Test_FaultOnThread() { return FaultOnThread(); }

    WXL_EXPORT const WXL_PluginInfo* __cdecl WXL_Query(void)
    {
        ReadName();
        return &g_info;
    }

    WXL_EXPORT int __cdecl WXL_Load(const WXL_Api* api)
    {
        g_api     = api;
        g_self    = api->Self();
        g_entered = CreateEventA(nullptr, TRUE, FALSE, nullptr);
        g_release = CreateEventA(nullptr, TRUE, FALSE, nullptr);
        g_storage = static_cast<const WXL_StorageApi*>(api->GetInterface("wxl.storage", WXL_STORAGE_API_VERSION));
        g_files   = static_cast<const WXL_FilesApi*>(api->GetInterface(WXL_FILES_API_NAME, WXL_FILES_API_VERSION));
        if (!g_storage)
        {
            api->Log(WXL_LOG_INFO, g_name, "no wxl.storage, wxl.files %s", g_files ? "answers" : "is missing");
            return 1;
        }
        if (const auto* ecs = static_cast<const WXL_EcsApi*>(api->GetInterface(WXL_ECS_API_NAME, WXL_ECS_API_VERSION)))
            ecs->Open(&g_table);
        if (const auto* net = static_cast<const WXL_NetApi*>(api->GetInterface(WXL_NET_API_NAME, WXL_NET_API_VERSION)))
            net->SetHandler(0x700 + uint32_t(g_letter - 'a'), &OnMessage, nullptr);
        WXL_Connection connection{};
        api->Connect(static_cast<uint32_t>(wxl::events::Event::OnWorldLeave), WXL_Handle{}, 0, &OnWorldLeave, nullptr,
                     nullptr, &connection);

        g_storage->RegisterClientTransform(".blp", &Transform);
        g_storage->RegisterClientTransform(".m2", &Transform);
        const int times = g_letter == 'n' ? 0 : g_letter == 'm' ? 70 : 1;
        for (int i = 0; i < times; ++i)
        {
            g_storage->RegisterClientRedirect(&Redirect);
            g_storage->RegisterClientProvider(&Provide);
        }
        if (g_letter == 'o') g_storage->RegisterClientProvider(&Provide);
        // From a thread of its own: refused.
        if (const HANDLE thread = CreateThread(nullptr, 0, &RegisterThread, nullptr, 0, nullptr))
        {
            WaitForSingleObject(thread, 10000);
            CloseHandle(thread);
        }
        api->Log(WXL_LOG_INFO, g_name, "loaded: %d of each registered, a table of entities %s", times,
                 g_table ? "open" : "not open");
        if (g_letter == 'l') FaultOnThread();
        return 1;
    }
}
