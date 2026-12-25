// SPDX-License-Identifier: GPL-3.0-or-later
// Test extension with hand-written entry points, for a host that serves wxl.character-look. Staged under several folder
// names, its name is its file's. The test gives it what to do, which runs as this extension's code under the core's
// guard. One whose name ends with "-own" publishes a wxl.character-look of its own as well.

#include "wxl/abi/CharacterLook.h"
#include "wxl/abi/Plugin.h"

#include <windows.h>

#include <cstdio>
#include <cstring>

namespace
{
    const WXL_Api*              g_api      = nullptr;
    const WXL_CharacterLookApi* g_looks    = nullptr;
    char                        g_name[64] = "looked";
    uint32_t                    g_self     = 0;

    constexpr uint64_t kPlayer = 0x700000002ull;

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

    /// The service of its own: one that answers 77 to Set and nothing else.
    uint32_t __cdecl OwnSet(uint64_t, const WXL_LookChoice*, uint32_t, const char*) { return 77; }
    WXL_CharacterLookApi g_own = { sizeof(WXL_CharacterLookApi), WXL_CHARACTER_LOOK_API_VERSION, &OwnSet };

    const WXL_PluginInfo g_info = { sizeof(WXL_PluginInfo), WXL_API_VERSION, g_name, 1,
                                    WXL_CLIENT_BUILD,       WXL_SDK_VERSION };
}

extern "C"
{
    /// Runs `fn` as this extension's code; what Run answered.
    WXL_EXPORT int Test_As(void (*fn)(void*), void* context) { return g_api->Run(g_self, fn, context); }
    /// The wxl.character-look found by this extension now.
    WXL_EXPORT const WXL_CharacterLookApi* Test_Looks()
    {
        return static_cast<const WXL_CharacterLookApi*>(
            g_api->GetInterface(WXL_CHARACTER_LOOK_API_NAME, WXL_CHARACTER_LOOK_API_VERSION));
    }

    WXL_EXPORT const WXL_PluginInfo* __cdecl WXL_Query(void)
    {
        ReadName();
        return &g_info;
    }

    WXL_EXPORT int __cdecl WXL_Load(const WXL_Api* api)
    {
        g_api  = api;
        g_self = api->Self();
        const size_t length = std::strlen(g_name);
        if (length > 4 && !std::strcmp(g_name + length - 4, "-own"))
            api->PublishInterface(WXL_CHARACTER_LOOK_API_NAME, WXL_CHARACTER_LOOK_API_VERSION, &g_own);
        g_looks = Test_Looks();
        char line[96];
        // The engine starts: a 64-bit client has not read its tables yet.
        const WXL_LookChoice choice = { 0, 100 };
        std::snprintf(line, sizeof line, g_looks ? "loaded: wxl.character-look answers %u" : "loaded: no wxl.character-look",
                      g_looks ? g_looks->Set(kPlayer, &choice, 1, nullptr) : 0u);
        api->Log(WXL_LOG_INFO, g_name, line);
        return 1;
    }
}

BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_DETACH && g_api && g_looks && g_looks->GetSet)
    {
        char line[64];
        std::snprintf(line, sizeof line, "unloading: %u entries set on the player", g_looks->GetSet(kPlayer, nullptr, 0));
        g_api->Log(WXL_LOG_INFO, g_name, line);
    }
    return TRUE;
}
