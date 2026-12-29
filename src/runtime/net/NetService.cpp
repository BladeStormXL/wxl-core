// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.net service's table: who holds which opcode and who is called before a character is asked for, the lines of
// its log, what a disabled extension gives back.
// The connection itself is the host's (Host).

#include "runtime/net/Messages.hpp"

#include "common/Log.hpp"
#include "runtime/extensions/Services.hpp"
#include "wxl/Core.hpp"
#include "wxl/abi/Plugin.h"

namespace wxl::runtime::net
{
    namespace
    {
        Handlers       g_handlers;
        CreateHandlers g_createHandlers;
        const Host*    g_host = nullptr;

        struct Delivery
        {
            const Handler* handler;
            const Message* message;
            uint32_t       time;
        };

        void CallHandler(void* context)
        {
            auto* d = static_cast<Delivery*>(context);
            d->handler->fn(d->handler->user, d->message->opcode, d->time, d->message->body, d->message->size);
        }

        /// An exception ends here and goes on as the fault the owners' guard catches: the function is the
        /// extension's bare one.
        void CallCreateHandler(void* context)
        {
            const auto& held = *static_cast<const CreateHandler*>(context);
            wxl::detail::Boundary([&held] { held.fn(held.user); });
        }

        uint32_t __cdecl ApiFirstOpcode() { return g_handlers.First(); }

        int __cdecl ApiSetHandler(uint32_t opcode, WXL_NetHandler handler, void* user)
        {
            if (owners::RefusedHere("net: SetHandler")) return WXL_E_DENIED;
            const owners::Id owner  = owners::Current();
            const int        status = g_handlers.Set(owner, opcode, handler, user);
            if (status == WXL_OK) WLOG_INFO("net: opcode 0x%X handled by %s", opcode, owners::Name(owner));
            else if (status == WXL_E_DENIED)
            {
                Handler held;
                g_handlers.Find(opcode, held);
                WLOG_WARN("net: %s asked for opcode 0x%X, which %s holds", owners::Name(owner), opcode, owners::Name(held.owner));
            }
            else WLOG_WARN("net: %s asked for opcode 0x%X: not one past the client's table (0x%X..0x%X)", owners::Name(owner),
                           opcode, g_handlers.First(), WXL_NET_MAX_SERVER_OPCODE);
            return status;
        }

        int __cdecl ApiClearHandler(uint32_t opcode)
        {
            if (owners::RefusedHere("net: ClearHandler")) return WXL_E_DENIED;
            return g_handlers.Clear(owners::Current(), opcode);
        }

        int __cdecl ApiConnected() { return !owners::RefusedHere("net: Connected") && g_host && g_host->connected() ? 1 : 0; }

        int __cdecl ApiSend(uint32_t opcode, const void* data, uint32_t size)
        {
            if (size && !data) return WXL_E_INVALID_ARGUMENT;
            if (const char* const why = owners::Held())
            {
                WLOG_WARN("net: Send of 0x%X called by '%s' %s: refused", opcode, owners::Name(owners::Current()), why);
                return WXL_E_DENIED;
            }
            if (!g_host || !g_host->connected()) return WXL_E_NOT_FOUND;
            return g_host->send(opcode, data, size);
        }

        int __cdecl ApiSetCharacterCreate(WXL_NetCreateHandler handler, void* user)
        {
            if (owners::RefusedHere("net: SetCharacterCreate")) return WXL_E_DENIED;
            const owners::Id owner  = owners::Current();
            const int        status = g_createHandlers.Set(owner, handler, user);
            if (status == WXL_OK)
                WLOG_INFO("net: %s is %s before each new character asked of the server", owners::Name(owner),
                          handler ? "called" : "no longer called");
            return status;
        }

        const WXL_NetApi g_api = { sizeof(WXL_NetApi), WXL_NET_API_VERSION, &ApiFirstOpcode, &ApiSetHandler,
                                   &ApiClearHandler, &ApiConnected, &ApiSend, &ApiSetCharacterCreate };
    }

    void SetFirst(uint32_t first) { g_handlers.SetFirst(first); }

    bool Taken(uint32_t opcode, Handler& out) { return opcode >= g_handlers.First() && g_handlers.Find(opcode, out); }

    void Deliver(const Handler& handler, const Message& message, uint32_t timeReceived)
    {
        Delivery d{ &handler, &message, timeReceived };
        owners::Call(handler.owner, "a message handler", &CallHandler, &d, { reinterpret_cast<const void*>(handler.fn), handler.user });
        WLOG_INFO_ONCE("net: first message past the client's table (0x%X) handled", message.opcode);
    }

    void CharacterCreating()
    {
        for (const owners::Id owner : g_createHandlers.Owners())
        {
            CreateHandler held;
            if (g_createHandlers.Find(owner, held)) owners::Call(owner, "a character creation handler", &CallCreateHandler, &held, { reinterpret_cast<const void*>(held.fn), held.user });
        }
    }

    void Unbind() { g_host = nullptr; }

    void Publish(const Host* host)
    {
        g_host = host;
        owners::OnDisable("message handlers", [](owners::Id owner) { return g_handlers.DropOwner(owner); });
        owners::OnDisable("character creation handlers", [](owners::Id owner) { return g_createHandlers.DropOwner(owner); });
        extensions::PublishInterface(WXL_NET_API_NAME, WXL_NET_API_VERSION, const_cast<WXL_NetApi*>(&g_api));
    }
}
