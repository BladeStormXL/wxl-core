// SPDX-License-Identifier: GPL-3.0-or-later
// Test extension with hand-written entry points, for a host that serves a service of the core. Staged under several folder names,
// its name is its file's. The test gives it what to do, which runs as this extension's code under the core's guard.

#include "wxl/abi/Plugin.h"

#include <windows.h>

#include <cstdio>
#include <cstring>

namespace
{
    const WXL_Api* g_api      = nullptr;
    char           g_name[64] = "served";
    char           g_language[8] = ""; ///< the client's, when this extension loaded
    uint32_t       g_self     = 0;

    void ReadName()
    {
        HMODULE module         = nullptr;
        char    path[MAX_PATH] = {};
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(&ReadName), &module);
        GetModuleFileNameA(module, path, MAX_PATH);
        const char* file = std::strrchr(path, '\\');
        std::snprintf(g_name, sizeof g_name, "%s", file ? file + 1 : path);
        if (char* dot = std::strrchr(g_name, '.')) *dot = 0;
    }

    const WXL_PluginInfo g_info = { sizeof(WXL_PluginInfo), WXL_API_VERSION, g_name, 1, WXL_CLIENT_BUILD, WXL_SDK_VERSION };
}

extern "C"
{
    /// Runs `fn` as this extension's code; what Run answered.
    WXL_EXPORT int Test_As(void (*fn)(void*), void* context) { return g_api->Run(g_self, fn, context); }
    /// The table of the core, which stays good once this extension is gone.
    WXL_EXPORT const WXL_Api* Test_Api() { return g_api; }
    /// Whose code runs.
    WXL_EXPORT uint32_t Test_Self() { return g_api->Self(); }
    /// Hears `event` for this extension.
    WXL_EXPORT int Test_Connect(uint32_t event, WXL_EventFn fn, void* user)
    {
        WXL_Connection made{};
        return g_api->Connect(event, WXL_Handle{}, 0, fn, user, nullptr, &made);
    }
    /// The language of the client as it was at the load, or as it is now.
    WXL_EXPORT const char* Test_Language(int atLoad) { return atLoad ? g_language : g_api->Language(); }
    /// Logs a line as this extension.
    WXL_EXPORT void Test_Log(int level, const char* text) { g_api->Log(level, g_name, "%s", text); }
    /// A service as this extension finds it.
    WXL_EXPORT const void* Test_Find(const char* name, uint32_t version) { return g_api->GetInterface(name, version); }

    WXL_EXPORT const WXL_PluginInfo* __cdecl WXL_Query(void)
    {
        ReadName();
        return &g_info;
    }
    WXL_EXPORT int __cdecl WXL_Load(const WXL_Api* api)
    {
        g_api  = api;
        g_self = api->Self();
        std::snprintf(g_language, sizeof g_language, "%s", api->Language());
        return 1;
    }
}
