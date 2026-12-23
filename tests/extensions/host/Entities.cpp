// SPDX-License-Identifier: GPL-3.0-or-later
// Test extension with hand-written entry points, for a host that serves wxl.ecs: it asks for its table of entities
// twice, registers a component, a life handler, a field handler and a system through the C table, and counts what
// it is told. Staged under several folder names, its name is its file's; one whose name ends with "r" declines its
// load once it has its table.

#include "wxl/abi/Ecs.h"
#include "wxl/abi/Plugin.h"

#include <windows.h>

#include <cstdio>
#include <cstring>

namespace
{
    const WXL_Api*      g_api   = nullptr;
    const WXL_EcsApi*   g_ecs   = nullptr;
    const WXL_EcsTable* g_table = nullptr;
    char                g_name[64] = "entities";
    int* volatile       g_null  = nullptr;

    struct Seen
    {
        uint32_t frames;
        uint32_t changes;
    };
    WXL_EcsComponent g_seen = 0, g_guid = 0;

    int g_faultIn = 0; ///< 1: fault in the next life handler; 2: field handler; 3: system; 4: read a component there
    bool     g_over    = false; ///< it faults or declines: its table is closed before it stops
    uint32_t g_lives = 0, g_fields = 0, g_runs = 0, g_lines = 0;
    uint32_t g_owner = 0; ///< the owner the core sees while this extension loads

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

    void __cdecl OnLife(const WXL_EcsLife* life)
    {
        ++g_lives;
        if (g_lines++ < 40)
            g_api->Log(WXL_LOG_INFO, g_name, "life %u, %u entities, map %u, owner %u", life->event, life->count,
                       life->mapId, g_api->Self());
        if (g_faultIn == 1) g_over = true, *g_null = 1;
        // A read through the table: when the client faults in it, the fault is the client's.
        if (g_faultIn == 4 && life->count) life->table->Get(life->table, life->entities[0], g_guid);
    }

    void __cdecl OnField(const WXL_EcsFieldChanges* changes)
    {
        ++g_fields;
        for (uint32_t i = 0; i < changes->count && g_lines++ < 40; ++i)
            g_api->Log(WXL_LOG_INFO, g_name, "field %u of %llu: %u to %u", changes->changes[i].field,
                       static_cast<unsigned long long>(changes->changes[i].entity), changes->changes[i].before,
                       changes->changes[i].now);
        if (g_faultIn == 2) g_over = true, *g_null = 1;
    }

    void __cdecl OnRows(const WXL_EcsRows* rows)
    {
        ++g_runs;
        for (uint32_t i = 0; i < rows->count; ++i)
        {
            const WXL_EcsColumn& seen = rows->columns[0];
            auto* value = static_cast<Seen*>(seen.stride ? static_cast<char*>(seen.base) + size_t(seen.stride) * i
                                                         : static_cast<void**>(seen.base)[i]);
            ++value->frames;
        }
        if (g_faultIn == 3) g_over = true, *g_null = 1;
    }

    struct AtUnload
    {
        ~AtUnload()
        {
            if (!g_api || !g_table || g_over) return;
            // The table still answers an extension that stops.
            g_api->Log(WXL_LOG_INFO, g_name, "stopping: the table %s",
                       g_table->Phase(g_table, "Update") ? "answers" : "is closed");
        }
    } g_atUnload;

    DWORD WINAPI LogThread(void* text)
    {
        g_table->Log(g_table, WXL_ECS_LOG_INFO, static_cast<const char*>(text));
        return 0;
    }

    DWORD WINAPI OpenThread(void* status)
    {
        const WXL_EcsTable* table = nullptr;
        *static_cast<int*>(status) = g_ecs->Open(&table);
        return 0;
    }

    int OnThread(LPTHREAD_START_ROUTINE fn, void* context)
    {
        const HANDLE thread = CreateThread(nullptr, 0, fn, context, 0, nullptr);
        if (!thread) return 0;
        const bool ended = WaitForSingleObject(thread, 10000) == WAIT_OBJECT_0;
        CloseHandle(thread);
        return ended;
    }

    const WXL_PluginInfo g_info = { sizeof(WXL_PluginInfo), WXL_API_VERSION, g_name, 1,
                                    WXL_CLIENT_BUILD,       WXL_SDK_VERSION };
}

extern "C"
{
    WXL_EXPORT void Test_FaultIn(int what) { g_faultIn = what; }
    WXL_EXPORT uint32_t Test_Count(int what) { return what == 1 ? g_lives : what == 2 ? g_fields : g_runs; }
    WXL_EXPORT const void* Test_Table() { return g_table; }
    WXL_EXPORT uint32_t Test_Owner() { return g_owner; }
    /// Asks for the table as whoever calls this does: the stand-in for the client, so the core's own code.
    WXL_EXPORT int Test_Open()
    {
        const WXL_EcsTable* table = nullptr;
        return g_ecs ? g_ecs->Open(&table) : -1;
    }
    WXL_EXPORT int Test_OpenOnThread()
    {
        int status = -1;
        return g_ecs && OnThread(&OpenThread, &status) ? status : -1;
    }
    /// One line through the table from another thread; 1 once that thread has ended.
    WXL_EXPORT int Test_LogOnThread(const char* text)
    { return g_table ? OnThread(&LogThread, const_cast<char*>(text)) : 0; }

    WXL_EXPORT const WXL_PluginInfo* __cdecl WXL_Query(void)
    {
        ReadName();
        return &g_info;
    }

    WXL_EXPORT int __cdecl WXL_Load(const WXL_Api* api)
    {
        g_api   = api;
        g_owner = api->Self();
        g_ecs   = static_cast<const WXL_EcsApi*>(api->GetInterface(WXL_ECS_API_NAME, WXL_ECS_API_VERSION));
        if (!g_ecs)
        {
            api->Log(WXL_LOG_INFO, g_name, "no wxl.ecs");
            return 1;
        }
        const WXL_EcsTable* again  = nullptr;
        const int           status = g_ecs->Open(&g_table), second = g_ecs->Open(&again);
        if (status != WXL_OK || !g_table)
        {
            api->Log(WXL_LOG_INFO, g_name, "no table: status %d, again %d, pointers %s", status, second,
                     !g_table && !again ? "null" : "set");
            g_table = nullptr;
            return 1;
        }
        const WXL_EcsTable* t = g_table;
        api->Log(WXL_LOG_INFO, g_name, "table of abi %u, %u bytes, again %s", t->abi, t->structSize,
                 second == WXL_OK && again == t ? "the same" : "another");

        char component[80];
        std::snprintf(component, sizeof component, "%s.Seen", g_name);
        const uint32_t living = WXL_ECS_KIND_UNIT | WXL_ECS_KIND_PLAYER;
        g_seen = t->RegisterComponent(t, component, sizeof(Seen), alignof(Seen), living);
        g_guid = t->FindComponent(t, WXL_ECS_GUID_NAME);
        const WXL_EcsTerm terms[2] = { { g_seen, WXL_ECS_WRITE, 0 }, { g_guid, WXL_ECS_READ, 0 } };
        const int32_t life = t->OnLife(t, living, &OnLife, nullptr),
                      field = t->OnField(t, living, 24, 1, &OnField, nullptr),
                      system = t->CreateSystem(t, "count", t->Phase(t, "Update"), terms, 2, &OnRows, nullptr);
        api->Log(WXL_LOG_INFO, g_name, "registered: component %d, guid %d, life %d, field %d, system %d, find_table %s",
                 g_seen != 0, g_guid != 0, life, field, system, t->FindTable(t, "anything", 1) ? "set" : "null");
        const size_t length = std::strlen(g_name);
        g_over = length && g_name[length - 1] == 'r';
        return g_over ? 0 : 1;
    }
}
