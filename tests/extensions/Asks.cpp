// SPDX-License-Identifier: GPL-3.0-or-later
// Test extension with hand-written entry points: asks wxl.net to be called before each new character, sends a message
// from there, and throws an exception nothing catches once the test says so.

#include "wxl/abi/Net.h"
#include "wxl/abi/Plugin.h"

#include <stdexcept>

namespace
{
    const WXL_NetApi* g_net    = nullptr;
    bool              g_throws = false;

    void __cdecl OnCreate(void* user)
    {
        g_net->Send(0x711, user, 2);
        if (g_throws) throw std::runtime_error("a character too many");
    }
}

extern "C" WXL_EXPORT void Test_Throw(void) { g_throws = true; }

extern "C" WXL_EXPORT const WXL_PluginInfo* WXL_CDECL WXL_Query(void)
{
    static const WXL_PluginInfo info = { sizeof(WXL_PluginInfo), WXL_API_VERSION, "wxl-test-asks", 1, WXL_CLIENT_BUILD, WXL_SDK_VERSION };
    return &info;
}

extern "C" WXL_EXPORT int WXL_CDECL WXL_Load(const WXL_Api* api)
{
    static char user[] = "hi";
    g_net = static_cast<const WXL_NetApi*>(api->GetInterface(WXL_NET_API_NAME, WXL_NET_API_VERSION));
    return g_net && g_net->SetCharacterCreate(&OnCreate, user) == WXL_OK;
}
