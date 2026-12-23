// SPDX-License-Identifier: GPL-3.0-or-later
// Test extension with hand-written entry points, for a host that serves the script, net and files services. Staged
// under several folder names: the last letter of its file name, upper case, is the prefix of what it registers
// (TA_Add for scripted-a.dll). No object with a destructor lives in its script functions.

#include "wxl/abi/Files.h"
#include "wxl/abi/Interface.h"
#include "wxl/abi/Lua.h"
#include "wxl/abi/LuaValues.h"
#include "wxl/abi/Net.h"
#include "wxl/abi/Plugin.h"
#include "wxl/Events.hpp"
#include "wxl/events/WorldArgs.hpp"

#include <windows.h>

#include <cstdio>
#include <cstring>

namespace
{
    const WXL_Api*          g_api    = nullptr;
    const WXL_LuaApi*       g_lua    = nullptr;
    const WXL_InterfaceApi* g_ui     = nullptr;
    const WXL_LuaValuesApi* g_values = nullptr;
    const WXL_NetApi*       g_net    = nullptr;
    const WXL_FilesApi*     g_files  = nullptr;

    char               g_name[64] = "scripted";
    char               g_letter   = 'X';
    WXL_InterfaceEvent g_event    = 0;
    uint32_t           g_ticks    = 0;
    int* volatile      g_null     = nullptr;

    /// The name of this DLL's file without its extension, and its last letter.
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
        const size_t length = std::strlen(g_name);
        if (length) g_letter = static_cast<char>(g_name[length - 1] - 'a' + 'A');
    }

    void Say(const char* text) { g_api->Log(WXL_LOG_INFO, g_name, "%s", text); }

    int __cdecl Add(void* state)
    {
        g_lua->PushNumber(state, g_lua->ToNumber(state, 1) + g_lua->ToNumber(state, 2));
        return 1;
    }

    int __cdecl Fail(void* state)
    {
        g_lua->Error(state, g_lua->ToString(state, 1));
        return 0;
    }

    int __cdecl Crash(void*)
    {
        *g_null = 1;
        return 0;
    }

    /// The owner the core sees while this function runs.
    int __cdecl Self(void* state)
    {
        g_lua->PushNumber(state, g_api->Self());
        return 1;
    }

    /// The value given, read into a list and pushed again, then whether the caller is the client's own code.
    int __cdecl Echo(void* state)
    {
        const WXL_LuaValue* values = nullptr;
        uint32_t            count  = 0;
        if (g_values->ReadValue(state, 1, 0, 0, &values, &count) != WXL_OK || g_values->PushValue(state, values, count) != WXL_OK)
            g_lua->PushNil(state);
        g_lua->PushBoolean(state, g_values->IsSecure(state));
        return 2;
    }

    int __cdecl PushNumbers(void* user, void* state)
    {
        const int count = *static_cast<const int*>(user);
        if (count < 0) g_lua->Error(state, "no arguments");
        for (int i = 1; i <= count; ++i) g_lua->PushNumber(state, i);
        return count;
    }

    /// Signal(n): raises this extension's event with the numbers 1 to n; a negative n raises a script error in the push.
    int __cdecl Signal(void* state)
    {
        int count = static_cast<int>(g_lua->ToNumber(state, 1));
        g_lua->PushNumber(state, g_ui->Signal(g_event, &PushNumbers, &count));
        return 1;
    }

    int __cdecl Late(void* state)
    {
        g_lua->PushString(state, "late");
        return 1;
    }

    /// Registers one more function, after the load.
    int __cdecl Register(void* state)
    {
        char name[32];
        std::snprintf(name, sizeof name, "T%c_Late", g_letter);
        g_lua->PushBoolean(state, g_lua->RegisterFunction(name, &Late));
        return 1;
    }

    struct Bytes
    {
        char     text[64];
        uint32_t size;
    };
    void __cdecl Keep(void* ctx, const void* data, unsigned int length)
    {
        auto* bytes = static_cast<Bytes*>(ctx);
        bytes->size = length;
        std::snprintf(bytes->text, sizeof bytes->text, "%.*s", static_cast<int>(length), static_cast<const char*>(data));
    }

    /// ReadFile(name, maxSize): the status, then the file's text.
    int __cdecl ReadFile(void* state)
    {
        Bytes              bytes{};
        const WXL_ByteSink sink{ &bytes, &Keep };
        const int status = g_files ? g_files->Read(g_lua->ToString(state, 1), static_cast<uint32_t>(g_lua->ToNumber(state, 2)), &sink)
                                   : WXL_E_NOT_FOUND;
        g_lua->PushNumber(state, status);
        g_lua->PushString(state, bytes.text);
        return 2;
    }

    /// The end of this DLL, where an extension stops: the services must still answer it.
    struct AtUnload
    {
        ~AtUnload()
        {
            if (!g_api || !g_files) return;
            Bytes              bytes{};
            const WXL_ByteSink sink{ &bytes, &Keep };
            const int          status = g_files->Read("Data\\note.txt", 64, &sink);
            g_api->Log(WXL_LOG_INFO, g_name, "unloading: read %d, %s", status, bytes.text);
        }
    } g_atUnload;

    /// A server message: logged, and answered by its own body on the next opcode.
    void __cdecl OnMessage(void*, uint32_t opcode, uint32_t, const uint8_t* data, uint32_t size)
    {
        g_api->Log(WXL_LOG_INFO, g_name, "message 0x%X: %.*s", opcode, static_cast<int>(size), reinterpret_cast<const char*>(data));
        if (size == 5 && std::memcmp(data, "crash", 5) == 0) *g_null = 1;
        g_net->Send(opcode + 0x10, data, size);
    }

    void __cdecl OnLoad(void*, const WXL_InterfaceLoad* load)
    {
        g_api->Log(WXL_LOG_INFO, g_name, "load of %u, moment %u, %s", load->where, load->when, load->toc);
    }

    void __cdecl OnUpdate(void*, const void* args)
    {
        const auto* update = static_cast<const wxl::events::UpdateArgs*>(args);
        if (++g_ticks <= 2) g_api->Log(WXL_LOG_INFO, g_name, "tick %u, dt %s", g_ticks, update->dt >= 0 ? "ok" : "negative");
    }

    template <class Table>
    const Table* Service(const char* name, uint32_t version)
    {
        const auto* table = static_cast<const Table*>(g_api->GetInterface(name, version));
        if (!table) g_api->Log(WXL_LOG_INFO, g_name, "no %s", name);
        return table;
    }

    void Function(const char* what, WXL_LuaFunction fn)
    {
        char name[32];
        std::snprintf(name, sizeof name, "T%c_%s", g_letter, what);
        g_lua->RegisterFunction(name, fn);
    }
}

/// For the test: the owner the core sees when this DLL is entered without it.
extern "C" WXL_EXPORT uint32_t Test_Self(void) { return g_api ? g_api->Self() : 0xFFFFFFFF; }

extern "C" WXL_EXPORT const WXL_PluginInfo* WXL_CDECL WXL_Query(void)
{
    ReadName();
    static const WXL_PluginInfo info = { sizeof(WXL_PluginInfo), WXL_API_VERSION, g_name, 1, WXL_CLIENT_BUILD, WXL_SDK_VERSION };
    return &info;
}

extern "C" WXL_EXPORT int WXL_CDECL WXL_Load(const WXL_Api* api)
{
    g_api    = api;
    g_lua    = Service<WXL_LuaApi>(WXL_LUA_API_NAME, WXL_LUA_API_VERSION);
    g_ui     = Service<WXL_InterfaceApi>(WXL_INTERFACE_API_NAME, WXL_INTERFACE_API_VERSION);
    g_values = Service<WXL_LuaValuesApi>(WXL_LUA_VALUES_API_NAME, WXL_LUA_VALUES_API_VERSION);
    g_net    = Service<WXL_NetApi>(WXL_NET_API_NAME, WXL_NET_API_VERSION);
    g_files  = Service<WXL_FilesApi>(WXL_FILES_API_NAME, WXL_FILES_API_VERSION);
    if (g_lua)
    {
        Function("Add", &Add);
        Function("Fail", &Fail);
        Function("Crash", &Crash);
        Function("Self", &Self);
        Function("Register", &Register);
        Function("ReadFile", &ReadFile);
        if (g_values) Function("Echo", &Echo);
        if (g_ui) Function("Signal", &Signal);
    }
    if (g_ui)
    {
        char name[32], source[48];
        std::snprintf(name, sizeof name, "TEST_EVENT_%c", g_letter);
        g_ui->AddEvent(name, WXL_INTERFACE_GLUE | WXL_INTERFACE_GAME, &g_event);
        std::snprintf(source, sizeof source, "-- before the game interface, %c", g_letter);
        g_ui->AddScript(g_name, source, WXL_INTERFACE_GAME, WXL_INTERFACE_BEFORE_LOAD);
        g_ui->OnLoad(WXL_INTERFACE_GLUE | WXL_INTERFACE_GAME, &OnLoad, nullptr);
    }
    if (g_net) g_net->SetHandler(0x700 + static_cast<uint32_t>(g_letter - 'A'), &OnMessage, nullptr);
    WXL_Connection connection{};
    api->Connect(static_cast<uint32_t>(wxl::events::Event::OnUpdate), WXL_Handle{}, 0, &OnUpdate, nullptr, nullptr, &connection);
    Say("loaded");
    return 1;
}
