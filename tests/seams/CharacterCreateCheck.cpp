// SPDX-License-Identifier: GPL-3.0-or-later
// The client's request for a new character: each extension that asked is called first, then the client's own function
// with what it was given, also after a fault, and as before once nobody asks.

#include "tests/seams/Harness.hpp"

#include "runtime/Owners.hpp"
#include "runtime/extensions/Services.hpp"
#include "runtime/net/Messages.hpp"
#include "wxl/abi/Plugin.h"

namespace harness
{
    namespace
    {
        namespace owners = wxl::runtime::owners;
        namespace net    = wxl::runtime::net;

        using RequestFn = void(__fastcall*)(void*, void*, const void*);

        std::string g_order;
        void*       g_self = nullptr;
        const void* g_info = nullptr;
        void __fastcall FakeRequest(void* self, void*, const void* info)
        {
            g_order += "client";
            g_self = self;
            g_info = info;
        }

        int* volatile g_null = nullptr;
        void __cdecl First(void*) { g_order += "first "; }
        void __cdecl Faults(void*)
        {
            g_order += "faults ";
            *g_null = 1;
        }
    }

    void CheckCharacterCreate()
    {
        static const net::Host host = { [] { return false; }, [](uint32_t, const void*, uint32_t) { return int(WXL_OK); } };
        net::Publish(&host);
        const auto* api = static_cast<const WXL_NetApi*>(wxl::runtime::extensions::GetInterface(WXL_NET_API_NAME, WXL_NET_API_VERSION));
        CHECK(api != nullptr);
        const auto request = Detour<RequestFn>("ClientConnection::RequestCharacterCreate", &FakeRequest);
        if (!api || !request) return;
        int  connection = 0, info = 0;
        auto Request = [&] {
            g_order.clear();
            g_self = nullptr, g_info = nullptr;
            request(&connection, nullptr, &info);
            return g_order;
        };

        CHECK(Request() == "client" && g_self == &connection && g_info == &info);
        const owners::Id one = owners::Add("create-one"), two = owners::Add("create-two");
        owners::Run(one, "a test", [&] { CHECK(api->SetCharacterCreate(&First, nullptr) == WXL_OK); });
        owners::Run(two, "a test", [&] { CHECK(api->SetCharacterCreate(&Faults, nullptr) == WXL_OK); });
        CHECK(Request() == "first faults client" && g_self == &connection && g_info == &info);
        CHECK(owners::Running(one) && !owners::Running(two));
        CHECK(Request() == "first client");
        owners::Disable(one, "the test ends");
        CHECK(Request() == "client" && g_self == &connection && g_info == &info);
    }
}
