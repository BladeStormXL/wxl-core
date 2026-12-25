// SPDX-License-Identifier: GPL-3.0-or-later
// wxl-net-test.exe: the opcodes past the client's table, their owners, the messages' split and frame, and the functions
// the extensions have called before a new character is asked for, one of an extension's own DLL among them.

#include "runtime/extensions/Services.hpp"
#include "runtime/net/Messages.hpp"

#include "wxl/abi/Plugin.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>

namespace
{
    int g_failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); ++g_failures; } } while (0)

    namespace net    = wxl::runtime::net;
    namespace owners = wxl::runtime::owners;

    void __cdecl HandlerA(void*, uint32_t, uint32_t, const uint8_t*, uint32_t) {}
    void __cdecl HandlerB(void*, uint32_t, uint32_t, const uint8_t*, uint32_t) {}

    // ---- the functions called before a new character ----

    bool              g_connected = true;
    std::string       g_order;  ///< the first letter of each function called and of each message sent
    const WXL_NetApi* g_api = nullptr;

    bool FakeConnected() { return g_connected; }
    int  FakeSend(uint32_t opcode, const void* data, uint32_t size)
    {
        g_order += std::to_string(opcode & 0xFF) + "(" + std::string(static_cast<const char*>(data), size) + ")";
        return WXL_OK;
    }

    /// What the functions below do beside leaving their letter: the owner that faults, and whom one gives back.
    char       g_faulting = 0;
    int* volatile g_null  = nullptr;
    owners::Id g_seen     = 0;
    void __cdecl OnCreate(void* user)
    {
        const char letter = *static_cast<const char*>(user);
        g_order += letter;
        g_seen = owners::Current();
        if (letter == g_faulting) *g_null = 1;
    }
    void __cdecl OnCreateOnce(void*)
    {
        g_order += 'o';
        CHECK(g_api->SetCharacterCreate(nullptr, nullptr) == WXL_OK);
    }

    int Ask(owners::Id owner, WXL_NetCreateHandler handler, const char* user)
    {
        int status = -1;
        owners::Run(owner, "a test", [&] { status = g_api->SetCharacterCreate(handler, const_cast<char*>(user)); });
        return status;
    }

    /// What was called and sent for one new character.
    std::string Create()
    {
        g_order.clear();
        net::CharacterCreating();
        return g_order;
    }

    void Creations(const char* dll)
    {
        // The list by itself: one for each owner, in the order they first asked.
        net::CreateHandlers list;
        net::CreateHandler  found;
        int                 userA = 0, userB = 0;
        CHECK(list.Set(1, nullptr, nullptr) == WXL_E_NOT_FOUND && list.Owners().empty() && !list.Find(1, found));
        CHECK(list.Set(2, &OnCreate, &userA) == WXL_OK && list.Set(1, &OnCreate, &userA) == WXL_OK);
        CHECK(list.Set(2, &OnCreateOnce, &userB) == WXL_OK);
        CHECK(list.Owners() == std::vector<owners::Id>({ 2, 1 }));
        CHECK(list.Find(2, found) && found.owner == 2 && found.fn == &OnCreateOnce && found.user == &userB);
        CHECK(list.DropOwner(2) == 1 && list.DropOwner(2) == 0 && list.Owners() == std::vector<owners::Id>({ 1 }));
        CHECK(list.Set(1, nullptr, nullptr) == WXL_OK && list.Owners().empty());

        // The service: found by its name, the member inside its size.
        const net::Host host = { &FakeConnected, &FakeSend };
        net::Publish(&host);
        g_api = static_cast<const WXL_NetApi*>(wxl::runtime::extensions::GetInterface(WXL_NET_API_NAME, WXL_NET_API_VERSION));
        CHECK(g_api && g_api->structSize >= offsetof(WXL_NetApi, SetCharacterCreate) + sizeof g_api->SetCharacterCreate);
        if (!g_api) return;
        CHECK(Create().empty());

        const owners::Id a = owners::Add("a"), b = owners::Add("b"), c = owners::Add("c");
        CHECK(Ask(a, nullptr, nullptr) == WXL_E_NOT_FOUND);
        CHECK(Ask(a, &OnCreate, "a") == WXL_OK && Ask(b, &OnCreate, "b") == WXL_OK && Ask(c, &OnCreate, "c") == WXL_OK);
        CHECK(Create() == "abc" && g_seen == c && owners::Current() == owners::kCore);
        // Again: the caller's own, in its place. Not connected: called all the same.
        g_connected = false;
        CHECK(Ask(b, &OnCreate, "B") == WXL_OK && Create() == "aBc");
        g_connected = true;
        // Given back from inside the call, and not called again.
        CHECK(Ask(b, &OnCreateOnce, nullptr) == WXL_OK && Create() == "aoc" && Create() == "ac" && owners::Running(b));

        // A fault: its extension disabled, the next one called, and the one that faulted never again.
        g_faulting = 'a';
        CHECK(Create() == "ac" && !owners::Running(a) && owners::Running(c) && owners::Current() == owners::kCore);
        CHECK(Create() == "c");

        // The same for an exception that leaves the function of an extension's own DLL; what it sends goes at once.
        HMODULE module = LoadLibraryA(dll);
        CHECK(module != nullptr);
        if (!module) return;
        const auto load   = reinterpret_cast<int(__cdecl*)(const WXL_Api*)>(reinterpret_cast<void*>(GetProcAddress(module, "WXL_Load")));
        const auto throws = reinterpret_cast<void (*)()>(reinterpret_cast<void*>(GetProcAddress(module, "Test_Throw")));
        static WXL_Api api{};
        api.structSize   = sizeof api;
        api.apiVersion   = WXL_API_VERSION;
        api.GetInterface = [](const char* name, uint32_t version) { return wxl::runtime::extensions::GetInterface(name, version); };
        const owners::Id d = owners::Add("d"), e = owners::Add("e");
        int              loaded = 0;
        CHECK(owners::Run(d, "WXL_Load", [&] { loaded = load(&api); }) && loaded == 1);
        CHECK(Ask(e, &OnCreate, "e") == WXL_OK && Create() == "c17(hi)e" && owners::Running(d));
        throws();
        CHECK(Create() == "c17(hi)e" && !owners::Running(d) && owners::Running(e) && owners::Current() == owners::kCore);
        CHECK(Create() == "ce");

        // An extension unloaded gives its own back.
        owners::Retire(c);
        CHECK(Create() == "e");
        net::Unbind();
        CHECK(Ask(e, nullptr, nullptr) == WXL_OK && Create().empty());
    }
}

int main(int argc, char** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc != 2)
    {
        std::printf("usage: wxl-net-test <wxl-test-asks.dll>\n");
        return 2;
    }
    net::Handlers handlers;
    int           userA = 0, userB = 0;
    net::Handler  found;

    // The range: past the client's table, at most two bytes.
    CHECK(handlers.First() == 0x51F);
    CHECK(handlers.Set(1, 0x51E, &HandlerA, &userA) == WXL_E_INVALID_ARGUMENT);
    CHECK(handlers.Set(1, 0x10000, &HandlerA, &userA) == WXL_E_INVALID_ARGUMENT);
    CHECK(handlers.Set(1, 0x521, nullptr, &userA) == WXL_E_INVALID_ARGUMENT);
    CHECK(handlers.Set(1, 0x521, &HandlerA, &userA) == WXL_OK);
    CHECK(handlers.Set(1, 0xFFFF, &HandlerA, &userA) == WXL_OK);
    CHECK(handlers.Count() == 2);

    // One owner per opcode; the owner's own is replaced.
    CHECK(handlers.Set(2, 0x521, &HandlerB, &userB) == WXL_E_DENIED);
    CHECK(handlers.Find(0x521, found) && found.owner == 1 && found.fn == &HandlerA && found.user == &userA);
    CHECK(handlers.Set(1, 0x521, &HandlerB, &userB) == WXL_OK);
    CHECK(handlers.Find(0x521, found) && found.fn == &HandlerB && found.user == &userB);
    CHECK(!handlers.Find(0x522, found));
    CHECK(!handlers.Find(0x100, found));

    // Clear is the owner's; a disable takes back all of an owner's opcodes.
    CHECK(handlers.Clear(2, 0x521) == WXL_E_NOT_FOUND);
    CHECK(handlers.Set(2, 0x522, &HandlerB, &userB) == WXL_OK);
    CHECK(handlers.DropOwner(1) == 2);
    CHECK(!handlers.Find(0x521, found) && handlers.Count() == 1);
    CHECK(handlers.Clear(2, 0x522) == WXL_OK && handlers.Count() == 0);

    // A client that moved its bound: opcodes under it are the client's.
    net::Handlers patched(0x600);
    CHECK(patched.Set(1, 0x521, &HandlerA, nullptr) == WXL_E_INVALID_ARGUMENT);
    CHECK(patched.Set(1, 0x600, &HandlerA, nullptr) == WXL_OK);
    patched.SetFirst(0x700);
    CHECK(!patched.Find(0x600, found));

    // The split: opcode then body, from the store's read position; too short is no message.
    const uint8_t stream[] = { 0x21, 0x05, 0x00, 0x00, 0x80, 0x3F, 0xAA };
    net::Message  message;
    CHECK(net::Split(stream, 0, 0, sizeof stream, message));
    CHECK(message.opcode == 0x521 && message.body == stream + 2 && message.size == 5);
    CHECK(net::Split(stream + 2, 2, 2, sizeof stream, message) && message.opcode == 0);
    CHECK(net::Split(stream, 0, 5, sizeof stream, message) && message.size == 0);
    CHECK(!net::Split(stream, 0, 6, sizeof stream, message));
    CHECK(!net::Split(stream, 0, 8, sizeof stream, message));
    CHECK(!net::Split(stream, 4, 2, sizeof stream, message));
    CHECK(!net::Split(nullptr, 0, 0, 4, message));

    // The frame: four opcode bytes, then the body.
    const uint8_t body[] = { 1, 2, 3 };
    const auto    frame  = net::Frame(0x522, body, sizeof body);
    const uint8_t want[] = { 0x22, 0x05, 0x00, 0x00, 1, 2, 3 };
    CHECK(frame.size() == sizeof want && std::memcmp(frame.data(), want, sizeof want) == 0);
    CHECK(net::Frame(0x523, nullptr, 0).size() == 4);

    Creations(argv[1]);

    if (g_failures) return 1;
    std::printf("net: ok\n");
    return 0;
}
