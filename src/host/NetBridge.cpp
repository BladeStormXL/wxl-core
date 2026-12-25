// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.net service over a 64-bit client's "net" table: the client hands over each whole message past its own
// table, already marked read, sends through its own connection, and tells when it is about to ask for a new character.

#include "host/Bridges.hpp"

#include "host/ClientTables.hpp"
#include "runtime/net/Messages.hpp"
#include "wxl/abi/Plugin.h"

namespace
{
    namespace net = wxl::runtime::net;
    namespace cn  = wxl::host::client::net;

    /// Nonzero: an extension holds the opcode, and the message is handled whatever its handler did.
    int OnReceive(uint32_t opcode, uint32_t time, const uint8_t* body, uint32_t size)
    {
        net::Handler handler;
        if (!net::Taken(opcode, handler)) return 0;
        const net::Message message{ opcode, body, size };
        net::Deliver(handler, message, time);
        return 1;
    }

    bool Connected() { return cn::Connected() != 0; }
    int  Send(uint32_t opcode, const void* data, uint32_t size)
    {
        if (size > cn::kSendMax) return WXL_E_INVALID_ARGUMENT;
        return cn::Send(opcode, data, size) ? WXL_OK : WXL_E_NOT_FOUND;
    }

    const net::Host g_host = { &Connected, &Send };
}

namespace wxl::host
{
    bool PublishNet()
    {
        if (!client::g_net) return false;
        net::SetFirst(cn::FirstOpcode());
        net::Publish(&g_host);
        cn::SetReceive(&OnReceive);
        cn::SetCharacterCreate(&net::CharacterCreating);
        return true;
    }

    void WithdrawNet()
    {
        cn::SetReceive(nullptr);
        cn::SetCharacterCreate(nullptr);
        net::Unbind();
    }
}
