// SPDX-License-Identifier: GPL-3.0-or-later
// The net service ("wxl.net"): server messages past the client's handler table, given to the extensions, and the
// functions they have called before the client asks for a new character.

#pragma once

#include "runtime/Owners.hpp"
#include "wxl/abi/Net.h"

#include <atomic>
#include <cstdint>
#include <map>
#include <mutex>
#include <vector>

namespace wxl::runtime::net
{
    /// The client's own bound: NetClient::ProcessMessage drops every opcode from there on (12340).
    constexpr uint32_t kStockOpcodes = 0x51F;

    /// One opcode's handler and its owner.
    struct Handler
    {
        owners::Id     owner = owners::kCore;
        WXL_NetHandler fn    = nullptr;
        void*          user  = nullptr;
    };

    /// The opcodes the extensions took, from the first one past the client's table up. Set and Clear come
    /// from any thread, Find from the client's message dispatch.
    class Handlers
    {
    public:
        explicit Handlers(uint32_t first = kStockOpcodes) : m_first(first) {}

        /// The client's bound as read from its code, once known.
        void SetFirst(uint32_t first);
        uint32_t First() const { return m_first.load(std::memory_order_relaxed); }

        /// WXL_OK, WXL_E_INVALID_ARGUMENT or WXL_E_DENIED (another owner holds it); the owner's own is replaced.
        int Set(owners::Id owner, uint32_t opcode, WXL_NetHandler fn, void* user);
        /// WXL_OK, or WXL_E_NOT_FOUND when the owner holds no handler for it.
        int Clear(owners::Id owner, uint32_t opcode);
        /// Takes back an owner's opcodes; answers how many.
        uint32_t DropOwner(owners::Id owner);

        /// The handler of `opcode`, copied out; false when none.
        bool Find(uint32_t opcode, Handler& out) const;
        size_t Count() const;

    private:
        std::atomic<uint32_t>       m_first;
        mutable std::mutex          m_lock;
        std::map<uint32_t, Handler> m_handlers;
    };

    /// What an extension has called when the client is about to ask for a new character.
    struct CreateHandler
    {
        owners::Id           owner = owners::kCore;
        WXL_NetCreateHandler fn    = nullptr;
        void*                user  = nullptr;
    };

    /// One of those for each extension that asked, in the order they first did. Set comes from any thread, the reads
    /// from the client's main one.
    class CreateHandlers
    {
    public:
        /// The owner's own is replaced in its place, or given back by a null `fn`. WXL_OK, or WXL_E_NOT_FOUND when
        /// there is none to give back.
        int Set(owners::Id owner, WXL_NetCreateHandler fn, void* user);
        uint32_t DropOwner(owners::Id owner);

        std::vector<owners::Id> Owners() const;
        /// The owner's, copied out; false when it has none.
        bool Find(owners::Id owner, CreateHandler& out) const;

    private:
        mutable std::mutex         m_lock;
        std::vector<CreateHandler> m_handlers;
    };

    /// A received message as the dispatch reads it: its opcode, then its body.
    struct Message
    {
        uint32_t       opcode = 0;
        const uint8_t* body   = nullptr;
        uint32_t       size   = 0;
    };

    /// The opcode and body of a CDataStore's unread bytes (`data` holds bytes `base` on, `read` and `size`
    /// count from the stream's start); false when fewer than the two opcode bytes are left.
    bool Split(const uint8_t* data, uint32_t base, uint32_t read, uint32_t size, Message& out);

    /// What NetClient::Send is handed: the opcode as four bytes, then the body.
    std::vector<uint8_t> Frame(uint32_t opcode, const void* data, uint32_t size);

    /// The host's connection to a world server. Both are called on the main thread.
    struct Host
    {
        bool (*connected)();
        /// Sends the four bytes of `opcode` then the body, while connected; a WXL_* code.
        int (*send)(uint32_t opcode, const void* data, uint32_t size);
    };

    /// The host's bound, once known: the first opcode an extension may take.
    void SetFirst(uint32_t first);

    /// The handler an extension holds for `opcode`, copied out; false when none, or under the bound.
    bool Taken(uint32_t opcode, Handler& out);

    /// Gives a received message to its handler as its owner's code, under the owners' guard: a fault there disables
    /// the extension, and the message counts as handled.
    void Deliver(const Handler& handler, const Message& message, uint32_t timeReceived);

    /// The client is about to ask for a new character and has built nothing of its message: calls each extension's
    /// function as its own code, under the owners' guard. A fault or an exception there disables that extension, and
    /// the next one is called. A function given back by one called before it is not called.
    void CharacterCreating();

    /// Publishes wxl.net over `host` and registers its take-back.
    void Publish(const Host* host);

    /// The host's connection is gone: Connected answers 0 and Send WXL_E_NOT_FOUND from here on.
    void Unbind();

    /// The same over the 32-bit client's connection; its dispatch hook is the "net" feature, the one that calls
    /// CharacterCreating the "character-create" feature (client/ClientConnection/CharacterCreate.cpp).
    void Publish();
}
