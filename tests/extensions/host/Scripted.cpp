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
#include "wxl/abi/Settings.h"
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

    /// Miscount(n): pushes one value and answers n results.
    int __cdecl Miscount(void* state)
    {
        const int count = static_cast<int>(g_lua->ToNumber(state, 1));
        g_lua->PushString(state, "one");
        return count;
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
        if (size == 5 && std::memcmp(data, "limit", 5) == 0)
        {
            static const uint8_t body[0x7FFC] = {};
            const int            longest = g_net->Send(opcode + 0x10, body, 0x7FFB), longer = g_net->Send(opcode + 0x10, body, 0x7FFC);
            g_api->Log(WXL_LOG_INFO, g_name, "limit: %d, one more: %d", longest, longer);
            return;
        }
        g_net->Send(opcode + 0x10, data, size);
    }

    /// The client is about to ask for a new character: a message goes before its own, with this extension's letter.
    void __cdecl OnCreate(void* user)
    {
        const int status = g_net->Send(0x7F0, user, 1);
        g_api->Log(WXL_LOG_INFO, g_name, "a character is asked for: sent %d", status);
    }

    int g_armed      = 0;    ///< 1: raise the event at the next frame; 2: at the next load notice
    int g_lastSignal = -100; ///< what that Signal answered

    void SignalWhenArmed(int moment)
    {
        if (g_armed != moment || !g_ui) return;
        g_armed      = 0;
        g_lastSignal = g_ui->Signal(g_event, nullptr, nullptr);
    }

    void __cdecl OnLoad(void*, const WXL_InterfaceLoad* load)
    {
        g_api->Log(WXL_LOG_INFO, g_name, "load of %u, moment %u, %s", load->where, load->when, load->toc);
        SignalWhenArmed(2);
    }

    void __cdecl OnUpdate(void*, const void* args)
    {
        SignalWhenArmed(1);
        const auto* update = static_cast<const wxl::events::UpdateArgs*>(args);
        if (++g_ticks <= 2) g_api->Log(WXL_LOG_INFO, g_name, "tick %u, dt %s", g_ticks, update->dt >= 0 ? "ok" : "negative");
    }


    int g_faultIn = 0; ///< 1: fault in the next OnWorldEnter; 2: in the next OnWorldLeave

    void __cdecl OnWorldEnter(void*, const void* args)
    {
        g_api->Log(WXL_LOG_INFO, g_name, "world enter, map %u", static_cast<const wxl::events::WorldEnterArgs*>(args)->mapId);
        if (g_faultIn == 1) *g_null = 1;
    }

    /// The leave of a world: the services must still answer it.
    void __cdecl OnWorldLeave(void*, const void* args)
    {
        Bytes              bytes{};
        const WXL_ByteSink sink{ &bytes, &Keep };
        const int          status = g_files ? g_files->Read("Data\\note.txt", 64, &sink) : WXL_E_NOT_FOUND;
        g_api->Log(WXL_LOG_INFO, g_name, "world leave, map %u, read %d, %s", static_cast<const wxl::events::WorldLeaveArgs*>(args)->mapId,
                   status, bytes.text);
        if (g_faultIn == 2) *g_null = 1;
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

    // ---- a settings set of its own, "ta" for scripted-a.dll ----

    struct Own
    {
        int    flag;
        double scale;
        char   label[256];
        int    keyLength;  ///< of the last key or preset longer than 20 characters
        int    textLength; ///< of the last text set
        int    saved;
        int    available;
    };
    Own                g_own = { 0, 1.0, "plain", 0, 0, 0, 1 };
    char               g_setName[8];
    const char* const  g_keys[] = { "flag", "absent", "scale", nullptr, "label" };
    const char* const  g_replacedKeys[] = { "only", "crash", "never" };
    WXL_SettingsSet    g_set, g_replaced, g_fill[40];
    char               g_fillNames[40][16];

    int __cdecl OwnGet(void*, const char* key, WXL_SettingValue* out)
    {
        if (std::strlen(key) > 20)
        {
            g_own.keyLength = static_cast<int>(std::strlen(key));
            return 0;
        }
        if (!std::strcmp(key, "flag")) out->type = WXL_SETTING_BOOLEAN, out->boolean = g_own.flag;
        else if (!std::strcmp(key, "scale")) out->type = WXL_SETTING_NUMBER, out->number = g_own.scale;
        else if (!std::strcmp(key, "label")) out->type = WXL_SETTING_STRING, out->string = g_own.label;
        else if (!std::strcmp(key, "self")) out->type = WXL_SETTING_NUMBER, out->number = g_api->Self();
        else if (!std::strcmp(key, "keyLength")) out->type = WXL_SETTING_NUMBER, out->number = g_own.keyLength;
        else if (!std::strcmp(key, "textLength")) out->type = WXL_SETTING_NUMBER, out->number = g_own.textLength;
        else if (!std::strcmp(key, "saved")) out->type = WXL_SETTING_NUMBER, out->number = g_own.saved;
        else return 0;
        return 1;
    }

    int __cdecl OwnSet(void*, const char* key, const WXL_SettingValue* value)
    {
        if (std::strlen(key) > 20) g_own.keyLength = static_cast<int>(std::strlen(key));
        if (value->type == WXL_SETTING_STRING) g_own.textLength = static_cast<int>(std::strlen(value->string));
        if (!std::strcmp(key, "crash")) *g_null = 1;
        if (!std::strcmp(key, "flag") && value->type == WXL_SETTING_BOOLEAN) g_own.flag = value->boolean;
        else if (!std::strcmp(key, "scale") && value->type == WXL_SETTING_NUMBER) g_own.scale = value->number;
        else if (!std::strcmp(key, "label") && value->type == WXL_SETTING_STRING) std::snprintf(g_own.label, sizeof g_own.label, "%s", value->string);
        else if (!std::strcmp(key, "available") && value->type == WXL_SETTING_BOOLEAN) g_own.available = value->boolean;
        else return std::strlen(key) > 20;
        return 1;
    }

    int __cdecl OwnPreset(void*, const char* preset)
    {
        if (std::strlen(preset) > 20) g_own.keyLength = static_cast<int>(std::strlen(preset));
        if (std::strcmp(preset, "high") != 0) return 0;
        g_own.scale = 2.0;
        return 1;
    }

    int __cdecl OwnSave(void*) { return ++g_own.saved; }
    int __cdecl OwnAvailable(void*) { return g_own.available; }

    /// The set that takes the place of the first: no callback but Get, and a key whose Get faults.
    int __cdecl ReplacedGet(void*, const char* key, WXL_SettingValue* out)
    {
        if (!std::strcmp(key, "crash")) *g_null = 1;
        out->type   = WXL_SETTING_NUMBER;
        out->number = 7;
        return 1;
    }

    /// Replace(): registers another set under the name of the first.
    int __cdecl Replace(void* state)
    {
        g_replaced = WXL_SettingsSet{ sizeof(WXL_SettingsSet), g_setName, nullptr, g_replacedKeys, 3, &ReplacedGet, nullptr, nullptr, nullptr, nullptr };
        g_lua->PushBoolean(state, g_lua->RegisterSettings(&g_replaced));
        return 1;
    }

    int __cdecl ShadowGet(void*, const char*, WXL_SettingValue* out)
    {
        out->type   = WXL_SETTING_NUMBER;
        out->number = 9;
        return 1;
    }

    /// Shadow(name): registers a set under `name`, another extension's or the core's.
    int __cdecl Shadow(void* state)
    {
        static WXL_SettingsSet shadows[4];
        static char            names[4][32];
        static int             count = 0;
        if (count == 4)
        {
            g_lua->PushBoolean(state, 0);
            return 1;
        }
        std::snprintf(names[count], sizeof names[count], "%s", g_lua->ToString(state, 1));
        shadows[count] = WXL_SettingsSet{ sizeof(WXL_SettingsSet), names[count], nullptr, nullptr, 0, &ShadowGet, nullptr, nullptr, nullptr, nullptr };
        g_lua->PushBoolean(state, g_lua->RegisterSettings(&shadows[count]));
        ++count;
        return 1;
    }

    /// Fill(): registers sets until one is refused; how many were taken.
    int __cdecl Fill(void* state)
    {
        int taken = 0;
        for (int i = 0; i < 40; ++i)
        {
            std::snprintf(g_fillNames[i], sizeof g_fillNames[i], "fill-%c-%d", g_letter, i);
            g_fill[i] = WXL_SettingsSet{ sizeof(WXL_SettingsSet), g_fillNames[i], nullptr, nullptr, 0, &ReplacedGet, nullptr, nullptr, nullptr, nullptr };
            if (!g_lua->RegisterSettings(&g_fill[i])) break;
            ++taken;
        }
        g_lua->PushNumber(state, taken);
        return 1;
    }

    /// Bad(): how many sets that are not sets were taken.
    int __cdecl Bad(void* state)
    {
        static WXL_SettingsSet shorter = { 8, "short", nullptr, nullptr, 0, &ReplacedGet, nullptr, nullptr, nullptr, nullptr };
        static WXL_SettingsSet unnamed = { sizeof(WXL_SettingsSet), "", nullptr, nullptr, 0, &ReplacedGet, nullptr, nullptr, nullptr, nullptr };
        static WXL_SettingsSet nameless = { sizeof(WXL_SettingsSet), nullptr, nullptr, nullptr, 0, &ReplacedGet, nullptr, nullptr, nullptr, nullptr };
        static WXL_SettingsSet mute    = { sizeof(WXL_SettingsSet), "mute", nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, nullptr };
        g_lua->PushNumber(state, g_lua->RegisterSettings(nullptr) + g_lua->RegisterSettings(&shorter) + g_lua->RegisterSettings(&unnamed) +
                                     g_lua->RegisterSettings(&nameless) + g_lua->RegisterSettings(&mute));
        return 1;
    }

    WXL_SettingDecl Decl(const char* key, uint32_t kind, const char* value)
    {
        WXL_SettingDecl d{};
        d.structSize = sizeof d;
        d.section    = "Scripted";
        d.key        = key;
        d.kind       = kind;
        d.value      = value;
        d.doc        = "A setting of the test.";
        d.min        = 0;
        d.max        = -1;
        d.ui         = "";
        return d;
    }
}

namespace
{
    struct OffThread
    {
        void* state;
        int   wrong;
    };

    void __cdecl Ignore(void*, const void*, unsigned int) {}
    int __cdecl  PushNone(void*, void*) { return 0; }

    /// Every call of the script and files services, from a thread that is not the client's: how many were not refused.
    DWORD WINAPI CallOffThread(LPVOID context)
    {
        auto*               off    = static_cast<OffThread*>(context);
        WXL_InterfaceEvent  event  = 0;
        const WXL_LuaValue* values = nullptr;
        uint32_t            count  = 0;
        WXL_LuaValue        one{};
        const WXL_ByteSink  sink{ nullptr, &Ignore };
        if (g_ui)
        {
            off->wrong += g_ui->AddEvent("TEST_EVENT_OFF_THREAD", WXL_INTERFACE_GAME, &event) != WXL_E_DENIED;
            off->wrong += g_ui->EventReady(g_event) != 0;
            off->wrong += g_ui->Signal(g_event, &PushNone, nullptr) != WXL_E_DENIED;
            off->wrong += g_ui->AddScript("off-thread", "", WXL_INTERFACE_GAME, WXL_INTERFACE_AFTER_LOAD) != WXL_E_DENIED;
            off->wrong += g_ui->OnLoad(WXL_INTERFACE_GAME, &OnLoad, nullptr) != WXL_E_DENIED;
        }
        if (g_values)
        {
            off->wrong += g_values->ReadValue(off->state, 1, 0, 0, &values, &count) != WXL_E_DENIED;
            off->wrong += g_values->PushValue(off->state, &one, 1) != WXL_E_DENIED;
            off->wrong += g_values->IsSecure(off->state) != 0;
        }
        if (g_files) off->wrong += g_files->Read("Data\\note.txt", 64, &sink) != WXL_E_DENIED;
        return 0;
    }
}

/// For the test: how many calls of the services another thread was not refused; -1 when the thread did not run.
extern "C" WXL_EXPORT int Test_OffThread(void* state)
{
    OffThread    off{ state, 0 };
    const HANDLE thread = CreateThread(nullptr, 0, &CallOffThread, &off, 0, nullptr);
    if (!thread) return -1;
    const bool ended = WaitForSingleObject(thread, 10000) == WAIT_OBJECT_0;
    CloseHandle(thread);
    return ended ? off.wrong : -1;
}

/// For the test: raises this extension's event outside any script function, at the next frame (1) or load notice (2).
extern "C" WXL_EXPORT void Test_Arm(int moment) { g_armed = moment, g_lastSignal = -100; }
extern "C" WXL_EXPORT int  Test_LastSignal(void) { return g_lastSignal; }

/// For the test: a fault in this extension's next OnWorldEnter (1) or OnWorldLeave (2).
extern "C" WXL_EXPORT void Test_FaultInWorld(int event) { g_faultIn = event; }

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
        Function("Miscount", &Miscount);
        Function("Fail", &Fail);
        Function("Crash", &Crash);
        Function("Self", &Self);
        Function("Register", &Register);
        Function("ReadFile", &ReadFile);
        if (g_values) Function("Echo", &Echo);
        if (g_ui) Function("Signal", &Signal);
        Function("Replace", &Replace);
        Function("Fill", &Fill);
        Function("Shadow", &Shadow);
        Function("Bad", &Bad);
    }
    // Its declared settings first, then a set of its own.
    if (const auto* settings = static_cast<const WXL_SettingsApi*>(api->GetInterface(WXL_SETTINGS_API_NAME, WXL_SETTINGS_API_VERSION)))
    {
        const WXL_SettingDecl decls[] = { Decl("Greeting", WXL_SETTING_KIND_TEXT, "hi"), Decl("Times", WXL_SETTING_KIND_INTEGER, "1"),
                                          Decl("Enabled", WXL_SETTING_KIND_BOOL, "true") };
        settings->Declare(decls, 3);
    }
    if (g_lua)
    {
        std::snprintf(g_setName, sizeof g_setName, "t%c", static_cast<char>(g_letter - 'A' + 'a'));
        g_set = WXL_SettingsSet{ sizeof(WXL_SettingsSet), g_setName, nullptr, g_keys, 5, &OwnGet, &OwnSet, &OwnPreset, &OwnSave, &OwnAvailable };
        g_lua->RegisterSettings(&g_set);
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
    if (g_net)
    {
        g_net->SetHandler(0x700 + static_cast<uint32_t>(g_letter - 'A'), &OnMessage, nullptr);
        g_net->SetCharacterCreate(&OnCreate, &g_letter);
    }
    WXL_Connection connection{};
    api->Connect(static_cast<uint32_t>(wxl::events::Event::OnUpdate), WXL_Handle{}, 0, &OnUpdate, nullptr, nullptr, &connection);
    api->Connect(static_cast<uint32_t>(wxl::events::Event::OnWorldEnter), WXL_Handle{}, 0, &OnWorldEnter, nullptr, nullptr, &connection);
    api->Connect(static_cast<uint32_t>(wxl::events::Event::OnWorldLeave), WXL_Handle{}, 0, &OnWorldLeave, nullptr, nullptr, &connection);
    Say("loaded");
    return 1;
}
