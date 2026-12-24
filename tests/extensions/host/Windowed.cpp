// SPDX-License-Identifier: GPL-3.0-or-later
// Test extension with hand-written entry points, for a host that serves wxl.progress. Staged under several folder
// names, its name is its file's. It opens nothing by itself: the test asks through the exports, each of which runs
// as this extension's code under the core's guard, on whatever thread calls it.

#include "wxl/abi/Plugin.h"
#include "wxl/abi/Progress.h"

#include <windows.h>

#include <cstdio>
#include <cstring>

namespace
{
    const WXL_Api*         g_api      = nullptr;
    const WXL_ProgressApi* g_progress = nullptr;
    char                   g_name[64] = "windowed";
    uint32_t               g_self     = 0;
    char                   g_title[]  = "Title";
    char                   g_long[9001];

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
    }

    /// An address no text is at.
    const char* Nowhere() { return reinterpret_cast<const char*>(uintptr_t(16)); }

    struct Opening
    {
        int      how;
        int      answer;
        uint64_t id;
    };

    void __cdecl Open(void* context)
    {
        auto*              o = static_cast<Opening*>(context);
        WXL_ProgressDesc   desc = { sizeof(WXL_ProgressDesc), WXL_PROGRESS_ALLOW_CANCEL, g_title, "one\ntwo",
                                    "&Stop && go", 10 };
        WXL_ProgressHandle out{ 77 };
        switch (o->how)
        {
            case 1: desc.titleUtf8 = desc.messageUtf8 = desc.cancelLabelUtf8 = nullptr, desc.flags = 0, desc.total = 0; break;
            case 2: desc.titleUtf8 = desc.messageUtf8 = desc.cancelLabelUtf8 = ""; break;
            case 3: desc.flags = 0x10 | WXL_PROGRESS_INDETERMINATE; break;
            case 4: desc.structSize = sizeof(WXL_ProgressDesc) - 1; break;
            case 6: desc.titleUtf8 = Nowhere(); break;
            case 7: desc.titleUtf8 = desc.messageUtf8 = desc.cancelLabelUtf8 = g_long; break;
            case 10: desc.cancelLabelUtf8 = Nowhere(); break;
            default: break;
        }
        if (o->how == 9)
        {
            o->answer = g_progress->Open(&desc, nullptr);
            o->id     = 0;
            return;
        }
        o->answer = g_progress->Open(o->how == 5 ? nullptr : &desc, &out);
        o->id     = out.id;
    }

    struct Updating
    {
        uint64_t id;
        uint32_t current, total;
        int      message;
    };

    void __cdecl Update(void* context)
    {
        const auto* u = static_cast<const Updating*>(context);
        g_progress->Update(WXL_ProgressHandle{ u->id }, u->current, u->total,
                           u->message == 0 ? nullptr : u->message == 1 ? "text" : u->message == 2 ? "" : Nowhere());
    }

    struct Asking
    {
        uint64_t id;
        int      answer;
    };
    void __cdecl Cancelled(void* context)
    {
        auto* a   = static_cast<Asking*>(context);
        a->answer = g_progress->IsCancelled(WXL_ProgressHandle{ a->id });
    }
    void __cdecl Close(void* context) { g_progress->Close(WXL_ProgressHandle{ *static_cast<const uint64_t*>(context) }); }

    const WXL_PluginInfo g_info = { sizeof(WXL_PluginInfo), WXL_API_VERSION, g_name, 1,
                                    WXL_CLIENT_BUILD,       WXL_SDK_VERSION };
}

extern "C"
{
    /// Opens a window as this extension's code and answers its number; `answer`, when given, gets what Open
    /// answered, or -1 when the call did not return. 0: every text, a cancel button, a total; 1: no text, no flag,
    /// no total; 2: empty texts; 3: a flag the service does not name; 4: a description too short; 5: none; 6: a
    /// title that cannot be read; 7: texts of 9000 bytes; 9: nowhere to write the handle; 10: a label that cannot
    /// be read.
    WXL_EXPORT uint64_t Test_Open(int how, int* answer)
    {
        Opening o{ how, -1, 0 };
        g_api->Run(g_self, &Open, &o);
        if (answer) *answer = o.answer;
        return o.id;
    }
    /// The same outside any extension's code: the window is nobody's.
    WXL_EXPORT uint64_t Test_OpenAsNone()
    {
        Opening o{ 0, -1, 0 };
        Open(&o);
        return o.id;
    }
    /// `message` 0: none; 1: "text"; 2: empty; 3: one that cannot be read. What Run answered.
    WXL_EXPORT int Test_Update(uint64_t id, uint32_t current, uint32_t total, int message)
    {
        Updating u{ id, current, total, message };
        return g_api->Run(g_self, &Update, &u);
    }
    WXL_EXPORT int Test_Cancelled(uint64_t id)
    {
        Asking a{ id, -1 };
        g_api->Run(g_self, &Cancelled, &a);
        return a.answer;
    }
    WXL_EXPORT void Test_Close(uint64_t id) { g_api->Run(g_self, &Close, &id); }
    /// Where this extension keeps its title.
    WXL_EXPORT const char* Test_Title() { return g_title; }

    WXL_EXPORT const WXL_PluginInfo* __cdecl WXL_Query(void)
    {
        ReadName();
        return &g_info;
    }

    WXL_EXPORT int __cdecl WXL_Load(const WXL_Api* api)
    {
        g_api  = api;
        g_self = api->Self();
        std::memset(g_long, 'x', sizeof g_long - 1);
        g_progress = static_cast<const WXL_ProgressApi*>(api->GetInterface(WXL_PROGRESS_API_NAME, WXL_PROGRESS_API_VERSION));
        api->Log(WXL_LOG_INFO, g_name, g_progress ? "loaded: wxl.progress answers" : "loaded: no wxl.progress");
        return 1;
    }
}
