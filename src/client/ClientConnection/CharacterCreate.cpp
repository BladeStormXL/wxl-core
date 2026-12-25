// SPDX-License-Identifier: GPL-3.0-or-later
// The functions the extensions gave wxl.net for the moment before a character is asked for, called from the client's
// own request.

#include "common/Log.hpp"
#include "engine/hook/Hook.hpp"
#include "engine/hook/Registry.hpp"
#include "runtime/net/Messages.hpp"
#include "wxl/offsets/ClientConnection.hpp"

namespace
{
    namespace cc = wxl::offsets::ClientConnection;

    /// ClientConnection::RequestCharacterCreate (0x006B1620), a thiscall (ret 4) of the character asked for. It starts
    /// the request, gives up when the client is not connected (0x006B168D), and only then builds CMSG_CHAR_CREATE and
    /// sends it.
    using RequestCharacterCreateFn = void(__fastcall*)(void* self, void* edx, const void* info);
    RequestCharacterCreateFn g_origRequest = nullptr;

    void __fastcall RequestDetour(void* self, void* edx, const void* info)
    {
        wxl::runtime::net::CharacterCreating();
        g_origRequest(self, edx, info);
    }

    /// Put in place with the core's other hooks whether an extension asked by then or not: writing a detour suspends
    /// every thread of the client, which an extension that asks in the middle of a session must not cause.
    bool InstallCharacterCreate()
    {
        if (wxl::hook::Install("ClientConnection::RequestCharacterCreate", cc::RequestCharacterCreate,
                               reinterpret_cast<void*>(&RequestDetour), reinterpret_cast<void**>(&g_origRequest)))
            return true;
        WLOG_WARN("net: ClientConnection::RequestCharacterCreate could not be hooked: no extension is called before a new "
                  "character is asked of the server");
        return false;
    }
}

WXL_REGISTER_FEATURE("character-create", true, InstallCharacterCreate)
