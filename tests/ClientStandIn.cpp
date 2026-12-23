// SPDX-License-Identifier: GPL-3.0-or-later
// wxl-client-stand-in <mode> <ExtensionHost.dll> <built> <current> <scratch> [extension.dll]: stands in for a 64-bit
// client. It loads the real DLL, gives it the table of ext_host_start and the four tables behind `get`, and tells it
// stages, frames, interface loads, messages and the events of its world. Its script state is the stand-in of FakeLua.hpp with a protected call
// whose errors are real jumps (setjmp, longjmp), over the frames of the DLL and of the extension.
//   full     every service, 1000 script errors, a fault, the closing stage then the stop
//   world    OnWorldEnter and OnWorldLeave: a login, a map change, a logout, the world told before the player, the
//            player gone and back, a world left before the player came, a handler that faults in each event
//   world-closing, world-stop, world-left  the client closes from inside the world, with the closing stage or
//            with the stop alone, and after its own leave of the world
//   refused  a start with another abi, one with a short table
//   missing  a client without its "net" table and whose `open` answers null; a stop the closing stage never came before
//   older    a client whose "interface" and "files" tables are of version 1: taken as lacking them
//   settings the script functions of the settings sets and /wxl: arguments, limits, a set replaced, a script error
//            in a push, a callback that faults, the sets of a disabled extension, a value kept in the .ini
//   given    an extension given by path is loaded and answers a handshake; skipped (77) without one

#include "host/ClientTables.hpp"
#include "tests/FakeLua.hpp"
#include "wxl/abi/Plugin.h"

#include <windows.h>

#include <csetjmp>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace
{
    int g_failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); ++g_failures; } } while (0)

    using fakelua::g;
    using fakelua::Value;

    std::string g_root;

    std::string ReadFile(const std::string& path)
    {
        std::ifstream     f(path, std::ios::binary);
        std::stringstream s;
        s << f.rdbuf();
        return s.str();
    }
    std::string Log() { return ReadFile(g_root + "\\Logs\\wxl-core.log"); }
    bool        Logged(const std::string& text) { return Log().find(text) != std::string::npos; }
    /// Whether `first` comes before `second` in the log, both present.
    bool LoggedInOrder(const std::string& first, const std::string& second)
    {
        const std::string log = Log();
        const size_t      a = log.find(first), b = log.find(second);
        return a != std::string::npos && b != std::string::npos && a < b;
    }
    size_t Count(const std::string& text)
    {
        const std::string log = Log();
        size_t            n   = 0;
        for (size_t at = log.find(text); at != std::string::npos; at = log.find(text, at + 1)) ++n;
        return n;
    }

    void Stage(const std::string& name, const std::string& dll, const std::string& manifest)
    {
        const std::string dir = g_root + "\\Extensions\\" + name;
        CreateDirectoryA(dir.c_str(), nullptr);
        CHECK(CopyFileA(dll.c_str(), (dir + "\\" + name + ".dll").c_str(), FALSE));
        std::ofstream f(dir + "\\wxl.json", std::ios::binary | std::ios::trunc);
        f << manifest;
    }
    /// The manifest a build wrote, with `load` as its stage when given.
    std::string ManifestOf(const std::string& path, const char* load = nullptr)
    {
        std::string text = ReadFile(path);
        const size_t at  = text.find("\"arch\"");
        if (load && at != std::string::npos) text.insert(at, std::string("\"load\" : \"") + load + "\", ");
        return text;
    }

    // ---- the script state: FakeLua's stack, and a protected call whose errors jump ----

    int         g_state;            ///< its address is the state
    const char* g_taint = nullptr;  ///< whose code runs; null for the client's own
    jmp_buf*    g_jump  = nullptr;  ///< the innermost protected call
    int         g_trapped = 0;      ///< calls of a table after it was let go
    const char* g_where = "Test.lua:7:";
    int         g_wrongUses = 0;    ///< calls of protect without a function or with arguments the stack does not hold

    struct Registered
    {
        std::string name;
        ext_lua_fn  fn;
        void*       user;
    };
    std::vector<Registered> g_functions; ///< what register_function was given: in every context, built again or not
    int                     g_contexts = 0;

    void* LuaState() { return &g_state; }
    void  SetField(void* s, int index, const char* key)
    {
        const Value table = *fakelua::Slot(index);
        const Value value = g.stack.back();
        g.stack.pop_back();
        fakelua::Set(table, fakelua::String(key), value);
        (void)s;
    }
    /// Raises: the message with the position of the calling script, then the jump to the protected call.
    void Error(void*, const char* message)
    {
        if (!g_jump)
        {
            std::printf("FATAL a script error outside a protected call: %s\n", message);
            ExitProcess(86);
        }
        {
            const std::string text = std::string(g_where) + " " + message;
            g.stack.push_back(fakelua::String(text));
        }
        longjmp(*g_jump, 1);
    }
    void RaiseMemory() { Error(nullptr, "not enough memory"); }

    struct Frame
    {
        size_t      base, newBase;
        jmp_buf*    jump;
        const char* taint;
    };
    int Protect(void* s, int args, ext_lua_fn fn, void* user)
    {
        static Frame frames[64];
        static int   depth = 0;
        // A wrong use: a message on top, nothing called.
        if (!fn || args < 0 || static_cast<size_t>(args) > g.stack.size() - g.base)
        {
            ++g_wrongUses;
            g.stack.push_back(fakelua::String("protect: no function, or arguments the stack does not hold"));
            return -1;
        }
        Frame&       frame = frames[depth++];
        frame              = Frame{ g.base, g.stack.size() - static_cast<size_t>(args), g_jump, g_taint };
        jmp_buf here;
        int     answer;
        if (setjmp(here) == 0)
        {
            g_jump = &here;
            g.base = frame.newBase;
            answer = fn(s, user);
            const size_t held = g.stack.size() - frame.newBase;
            if (answer == -1)
            {
                // The value on top is the error.
                const Value error = held ? g.stack.back() : fakelua::Nil();
                g.stack.resize(frame.newBase);
                g.stack.push_back(error);
            }
            else if (answer < 0 || static_cast<size_t>(answer) > held)
            {
                g.stack.resize(frame.newBase);
                g.stack.push_back(fakelua::String("a function answered more results than its stack holds"));
                answer = -1;
            }
            else
            {
                // The results, from the top, take the place of the arguments.
                const size_t first = g.stack.size() - static_cast<size_t>(answer);
                g.stack.erase(g.stack.begin() + static_cast<ptrdiff_t>(frame.newBase), g.stack.begin() + static_cast<ptrdiff_t>(first));
            }
        }
        else
        {
            const Value error = g.stack.back();
            g.stack.resize(frame.newBase);
            g.stack.push_back(error);
            answer = -1;
        }
        g.base  = frame.base;
        g_jump  = frame.jump;
        g_taint = frame.taint;
        --depth;
        return answer;
    }
    int  IsSecure(void*) { return g_taint == nullptr; }
    void AsOwn(void (*fn)(void*), void* user)
    {
        const char* found = g_taint;
        g_taint           = nullptr;
        fn(user);
        g_taint = found;
    }

    ext_lua_api g_lua = {
        sizeof(ext_lua_api), 1, &LuaState, &fakelua::GetTop, &fakelua::SetTop, &fakelua::CheckStack, &fakelua::Type,
        &fakelua::ToBoolean, &fakelua::ToNumber, &fakelua::ToLString, &fakelua::Next, &fakelua::RawGetI, &fakelua::RawSet,
        &SetField, &fakelua::PushNil, &fakelua::PushBoolean, &fakelua::PushNumber, &fakelua::PushLString,
        &fakelua::CreateTable, &Error, &Protect, &IsSecure, &AsOwn,
    };

    // ---- the interface ----

    void (*g_eventNames)(uint32_t, const char* const**, uint32_t*)    = nullptr;
    void (*g_load)(uint32_t, int, const char*, const char*)           = nullptr;
    std::vector<std::string> g_events;   ///< the event table in place
    std::vector<std::string> g_signals;  ///< "NAME(arg,arg)" for each event raised
    std::vector<std::string> g_executed; ///< "name|source" for each script run
    bool                     g_stopped = false;
    int                      g_refusedTables = 0; ///< tables of event names that moved one of the client's

    int RegisterFunction(const char* name, ext_lua_fn fn, void* user)
    {
        for (Registered& known : g_functions)
            if (known.name == name)
            {
                known.fn   = fn;
                known.user = user;
                return 1;
            }
        g_functions.push_back(Registered{ name, fn, user });
        return 1;
    }
    void    SetEventNames(void (*fn)(uint32_t, const char* const**, uint32_t*)) { g_eventNames = fn; }
    int32_t EventIndex(const char* name, int32_t hint)
    {
        if (hint >= 0 && static_cast<size_t>(hint) < g_events.size() && _stricmp(g_events[hint].c_str(), name) == 0) return hint;
        for (size_t i = 0; i < g_events.size(); ++i)
            if (_stricmp(g_events[i].c_str(), name) == 0) return static_cast<int32_t>(i);
        return -1;
    }
    void SignalEvent(void*, uint32_t index, int count)
    {
        std::string line = (index < g_events.size() ? g_events[index] : "?") + "(";
        for (int i = count - 1; i >= 1; --i) line += fakelua::Print(g.stack[g.stack.size() - static_cast<size_t>(i)]) + (i > 1 ? "," : "");
        g_signals.push_back(line + ")");
        // The name comes first.
        CHECK(count >= 1 && fakelua::Print(g.stack[g.stack.size() - static_cast<size_t>(count)]) == "'" + g_events[index] + "'");
    }
    void SetLoad(void (*fn)(uint32_t, int, const char*, const char*)) { g_load = fn; }
    void Execute(const char* source, const char* name) { g_executed.push_back(std::string(name) + "|" + source); }

    ext_interface_api g_interface = { sizeof(ext_interface_api), 2, &RegisterFunction, &SetEventNames, &EventIndex,
                                      &SignalEvent, &SetLoad, &Execute };

    /// A script context built again: the event table from the client's names and what the DLL adds, then the load.
    void BuildInterface(uint32_t where, std::vector<const char*> own, const char* toc)
    {
        ++g_contexts;
        g.stack.clear();
        g.base = 0;
        const char* const* names = own.data();
        uint32_t           count = static_cast<uint32_t>(own.size());
        if (g_eventNames) g_eventNames(where, &names, &count);
        // A table that is shorter, or whose first names are not the client's own pointers, is refused whole.
        bool followed = names && count >= own.size();
        for (size_t i = 0; followed && i < own.size(); ++i) followed = names[i] == own[i];
        if (!followed)
        {
            ++g_refusedTables;
            names = own.data();
            count = static_cast<uint32_t>(own.size());
        }
        g_events.assign(names, names + count);
        if (g_load) g_load(where, 0, toc, nullptr);
        if (g_load) g_load(where, 1, toc, nullptr);
    }

    /// A script calls a global function: what the client's own script function does with the function registered.
    /// The results, or the script error raised.
    struct Outcome
    {
        bool               raised = false;
        std::string        error;
        std::vector<Value> results;
        std::string        Printed() const
        {
            std::string out;
            for (const Value& v : results) out += (out.empty() ? "" : ",") + fakelua::Print(v);
            return raised ? "error " + error : out;
        }
    };
    Outcome Call(const char* name, const std::vector<Value>& args = {})
    {
        Outcome out;
        for (const Registered& known : g_functions)
        {
            if (known.name != name) continue;
            if (g_stopped)
            {
                out.raised = true;
                out.error  = "the extension host has stopped";
                return out;
            }
            const size_t base = g.base, size = g.stack.size();
            g.base = size;
            for (const Value& v : args) g.stack.push_back(v);
            const int answer = known.fn(&g_state, known.user);
            if (answer < 0)
            {
                out.raised = true;
                out.error  = g.stack.size() > size && g.stack.back().type == 4 ? *g.stack.back().text : "?";
            }
            else
                out.results.assign(g.stack.end() - answer, g.stack.end());
            g.stack.resize(size);
            g.base = base;
            return out;
        }
        out.raised = true;
        out.error  = "attempt to call a nil value";
        return out;
    }

    // ---- the network and the files ----

    int (*g_receive)(uint32_t, uint32_t, const uint8_t*, uint32_t) = nullptr;
    bool g_connected = false;
    struct Sent
    {
        uint32_t    opcode;
        std::string body;
    };
    std::vector<Sent> g_sent;

    uint32_t FirstOpcode() { return 0x51F; }
    void     SetReceive(int (*fn)(uint32_t, uint32_t, const uint8_t*, uint32_t)) { g_receive = fn; }
    int      Connected() { return g_connected; }
    int      Send(uint32_t opcode, const void* body, uint32_t size)
    {
        if (!g_connected || size > 0x7FFB) return 0;
        g_sent.push_back(Sent{ opcode, std::string(static_cast<const char*>(body), size) });
        return 1;
    }
    void SetCharacterCreate(void (*)(void)) {}
    ext_net_api g_net = { sizeof(ext_net_api), 1, &FirstOpcode, &SetReceive, &Connected, &Send, &SetCharacterCreate };

    int Receive(uint32_t opcode, const std::string& body)
    {
        return g_receive ? g_receive(opcode, 1234, reinterpret_cast<const uint8_t*>(body.data()), static_cast<uint32_t>(body.size())) : 0;
    }

    std::map<std::string, std::string> g_archive;
    std::vector<uint32_t> g_readFlags; ///< the flags of each read
    bool                  g_reading = false; ///< inside a read: the client holds the file
    int                   g_calledBack = 0;  ///< calls of a table made from inside the write of a read
    int ReadArchive(const char* name, uint32_t flags, uint32_t maxSize, void (*write)(void*, const void*, uint32_t), void* user)
    {
        g_readFlags.push_back(flags);
        if (g_reading) ++g_calledBack;
        const auto found = g_archive.find(name);
        if (found == g_archive.end()) return 1;
        if (found->second.size() > maxSize) return 2;
        g_reading = true;
        if (!found->second.empty()) write(user, found->second.data(), static_cast<uint32_t>(found->second.size()));
        g_reading = false;
        return 0;
    }
    int  FileExists(const char* name, uint32_t) { return g_archive.count(name) ? 1 : 0; }
    int  g_resolvers = 0;
    void SetResolver(ext_file_resolver) { ++g_resolvers; }
    ext_files_api g_files = { sizeof(ext_files_api), 2, &ReadArchive, &FileExists, &SetResolver };

    // ---- the table of ext_host_start ----

    void (*g_frame)(void)                                         = nullptr;
    void (*g_stage)(uint32_t)                                     = nullptr;
    void (*g_log)(const ext_api*, const char*, int32_t, const char*) = nullptr;
    std::string g_lacks; ///< a table this client does not have
    int         g_opened = 0, g_setCalls = 0;

    // The world of entities: one table, the one the DLL opens for itself, and the life events as a client gives
    // them. A world is told to a table at the first frame it exists, then the entities complete in it; a watch counts
    // from the frame after it was made; a table closed gets no call, before or after.
    constexpr uint32_t kUnit = 1u << 3, kPlayer = 1u << 4;
    constexpr uint64_t kSelf = 500, kOtherPlayer = 501, kCreature = 600; ///< entities; the kind of one is IsPlayer

    struct Watch
    {
        uint32_t kinds;
        void (*fn)(const ext_life*);
        void* user;
        bool  active;
    };
    struct WorldTable
    {
        ext_api            api{};
        std::string        name;
        std::vector<Watch> watches;
        bool               open = false, inWorld = false;
    };
    WorldTable            g_table;
    bool                  g_noTables = false;     ///< a client whose `open` answers null
    bool                  g_worldPresent = false;
    uint32_t              g_mapId = 0;
    std::vector<uint64_t> g_announced;            ///< the entities the tables were told
    int                   g_inCallback = 0;       ///< calls of a watch on the stack
    int                   g_closed = 0, g_closedInside = 0, g_setupInside = 0, g_wrongSlots = 0, g_callGuards = 0;
    void (*g_lastWatch)(const ext_life*) = nullptr; ///< kept past the close of its table

    bool     IsPlayer(uint64_t entity) { return entity < kCreature; }
    void     WrongSlot() { ++g_wrongSlots; }
    uint64_t TableSelf(const ext_api* api)
    {
        if (api != &g_table.api || !g_table.open || !g_table.inWorld) return 0;
        for (const uint64_t entity : g_announced)
            if (entity == kSelf) return kSelf;
        return 0;
    }
    int32_t TableOnLife(const ext_api* api, uint32_t kinds, void (*fn)(const ext_life*), void* user)
    {
        if (api != &g_table.api || !g_table.open) return -2;
        if (g_inCallback)
        {
            ++g_setupInside;
            return -2;
        }
        if (!fn) return -1;
        g_table.watches.push_back(Watch{ kinds, fn, user, false });
        g_lastWatch = fn;
        return 0;
    }

    void SendLife(uint32_t event, const std::vector<uint64_t>& entities)
    {
        if (!g_table.open) return;
        const bool world = event == 1 || event == 4;
        for (size_t i = 0; g_table.open && i < g_table.watches.size(); ++i)
        {
            const Watch           watch = g_table.watches[i];
            std::vector<uint64_t> batch;
            for (const uint64_t entity : entities)
                if ((IsPlayer(entity) ? kPlayer : kUnit) & watch.kinds) batch.push_back(entity);
            if (!watch.active || (!world && batch.empty())) continue;
            const ext_life life = { sizeof(ext_life), event, world ? 0 : static_cast<uint32_t>(batch.size()), g_mapId,
                                    world ? nullptr : batch.data(), watch.user, &g_table.api };
            ++g_inCallback;
            watch.fn(&life);
            --g_inCallback;
        }
    }

    void WorldEnter(uint32_t mapId) { g_worldPresent = true, g_mapId = mapId; }
    /// The entities leave, then the world, for a table that was told it.
    void WorldLeave()
    {
        if (!g_worldPresent) return;
        if (g_table.inWorld)
        {
            SendLife(3, g_announced);
            SendLife(4, {});
            g_table.inWorld = false;
        }
        g_announced.clear();
        g_worldPresent = false;
    }
    /// Entities that go while the world stays.
    void Leave(const std::vector<uint64_t>& entities)
    {
        if (g_table.inWorld) SendLife(3, entities);
        for (const uint64_t entity : entities)
            for (size_t i = 0; i < g_announced.size(); ++i)
                if (g_announced[i] == entity) g_announced.erase(g_announced.begin() + static_cast<ptrdiff_t>(i--));
    }
    /// One frame: the watches made since the last one count, the DLL's frame, then the world to a table that was not
    /// told it, with everything in it, and to the others the entities that became complete.
    void Frame(const std::vector<uint64_t>& entered = {})
    {
        for (Watch& watch : g_table.watches) watch.active = true;
        if (g_frame) g_frame();
        if (!g_worldPresent) return;
        g_announced.insert(g_announced.end(), entered.begin(), entered.end());
        if (!g_table.open) return;
        if (!g_table.inWorld)
        {
            g_table.inWorld = true;
            SendLife(1, {});
            SendLife(2, g_announced);
        }
        else
            SendLife(2, entered);
    }

    const ext_api* Open(const char* name)
    {
        ++g_opened;
        if (g_noTables || g_table.open || !name) return nullptr;
        g_table.name = name;
        g_table.watches.clear();
        g_table.open = true, g_table.inWorld = false;
        ext_api& api    = g_table.api;
        api.abi         = 1;
        api.struct_size = sizeof(ext_api);
        api.host        = &g_table;
        for (void*& slot : api.setup) slot = reinterpret_cast<void*>(&WrongSlot);
        for (void*& slot : api.rest) slot = reinterpret_cast<void*>(&WrongSlot);
        api.on_field = reinterpret_cast<void*>(&WrongSlot);
        api.on_life  = &TableOnLife;
        api.self     = &TableSelf;
        return &api;
    }
    void Close(const ext_api* table)
    {
        if (table != &g_table.api || !g_table.open) return;
        ++g_closed;
        if (g_inCallback) ++g_closedInside;
        g_table.open = false;
    }
    int32_t        IsRunning(const ext_api* table) { return table == &g_table.api && g_table.open; }
    void           SetCall(int32_t (*)(const ext_api*, void (*)(void*), void*)) { ++g_setCalls, ++g_callGuards; }
    void           SetLog(void (*fn)(const ext_api*, const char*, int32_t, const char*)) { g_log = fn; ++g_setCalls; }
    void           SetFrame(void (*fn)(void)) { g_frame = fn; ++g_setCalls; }
    int32_t        InHostCode() { return 0; }
    void           SetStage(void (*fn)(uint32_t)) { g_stage = fn; ++g_setCalls; }
    bool           g_older = false; ///< a client of before: its tables are given whatever the version asked for
    std::map<std::string, uint32_t> g_asked; ///< the version each table was asked with
    const void*    Get(const char* name, uint32_t version)
    {
        g_asked[name] = version;
        if (g_lacks == name) return nullptr;
        const void*    table = nullptr;
        uint32_t       has   = 0;
        if (!std::strcmp(name, "lua")) table = &g_lua, has = g_lua.version;
        if (!std::strcmp(name, "interface")) table = &g_interface, has = g_interface.version;
        if (!std::strcmp(name, "net")) table = &g_net, has = g_net.version;
        if (!std::strcmp(name, "files")) table = &g_files, has = g_files.version;
        return g_older || version == has ? table : nullptr;
    }
    ext_host_api g_api = { sizeof(ext_host_api), 1, &Open, &Close, &IsRunning, &SetCall, &SetLog, &SetFrame, &InHostCode, &SetStage, &Get };

    /// After the closing stage the tables behind `get` are gone: every function of theirs becomes this one.
    void Trap() { ++g_trapped; }
    template <class Table>
    void Poison(Table& table)
    {
        auto** slots = reinterpret_cast<void (**)()>(reinterpret_cast<char*>(&table) + 8);
        for (size_t i = 0; i < (sizeof(Table) - 8) / sizeof(void*); ++i) slots[i] = &Trap;
    }
    void PoisonTables()
    {
        Poison(g_lua);
        Poison(g_interface);
        Poison(g_net);
        Poison(g_files);
    }

    HMODULE g_dll = nullptr;
    int32_t (*g_start)(const ext_host_api*) = nullptr;
    void (*g_stop)(void)                    = nullptr;

    uint32_t SelfOf(const char* module)
    {
        const auto self = reinterpret_cast<uint32_t (*)(void)>(GetProcAddress(GetModuleHandleA(module), "Test_Self"));
        return self ? self() : 0xFFFFFFFF;
    }

    std::string g_built, g_current;

    void StageScripted(const char* name)
    {
        Stage(name, g_built + "\\wxl-test-scripted\\wxl-test-scripted.dll", ManifestOf(g_built + "\\wxl-test-scripted\\wxl.json"));
    }

    // ---- full ----

    void Full()
    {
        const std::string current = g_current + "\\wxl-test-current.dll", manifest = g_current + "\\wxl.json";
        Stage("early", current, ManifestOf(manifest, "startup"));
        Stage("middle", current, ManifestOf(manifest, "before-archives"));
        StageScripted("scripted-a");
        StageScripted("scripted-b");
        g_archive["Data\\note.txt"]  = "hello";
        g_archive["Data\\large.txt"] = std::string(100, 'x');
        g_archive["Data\\empty.txt"] = "";

        // The start: the startup stage loads inside it; the DLL asks for the stages, the frames and the log lines.
        CHECK(g_start(&g_api) == 1);
        CHECK(g_stage && g_frame && g_log);
        // One table of the world of entities, its own, with one watch on the players; no call guard is given.
        CHECK(g_opened == 1 && g_table.open && g_table.name == "wxl-core" && g_table.watches.size() == 1 && g_table.watches[0].kinds == kPlayer &&
              g_callGuards == 0);
        CHECK(Logged("extensions: 1 loaded at startup") && !Logged("before the archives"));
        CHECK(g_start(&g_api) == 0); // once
        g_stage(1);
        CHECK(Logged("extensions: 1 loaded before the archives") && !Logged("at engine start"));
        g_stage(99); // a stage of a later client
        g_stage(2);
        CHECK(Logged("extensions: 2 loaded at engine start"));
        CHECK(LoggedInOrder("loaded at startup", "loaded before the archives") && LoggedInOrder("loaded before the archives", "loaded at engine start"));
        g_stage(2);
        CHECK(Count("loaded at engine start") == 1);
        CHECK(Logged("scripted-a: loaded") && Logged("scripted-b: loaded") && !Logged("scripted-a: no wxl."));
        CHECK(g_functions.size() >= 16 && g_eventNames && g_load && g_receive);
        // Each table was asked for with its own version.
        CHECK(g_asked["lua"] == 1 && g_asked["interface"] == 2 && g_asked["net"] == 1 && g_asked["files"] == 2 && g_resolvers == 0);

        // The main thread is the one that called the start: before any table of names or load, the services refuse
        // another thread.
        {
            const auto off = reinterpret_cast<int (*)(void*)>(GetProcAddress(GetModuleHandleA("scripted-a.dll"), "Test_OffThread"));
            CHECK(off && off(&g_state) == 0);
            CHECK(Logged("interface: AddEvent called by 'core' from thread") && Logged("lua-values: ReadValue called by 'core' off the main thread") &&
                  Logged("files: Read of 'Data\\note.txt' called by 'core' off the main thread"));
        }

        // The glue screens: the declared events after the client's own, a load told to the handlers.
        BuildInterface(1, { "SHOW", "HIDE", "UPDATE" }, "Interface\\GlueXML\\GlueXML.toc");
        CHECK(g_events.size() == 5 && g_events[0] == "SHOW" && g_events[3] == "TEST_EVENT_A" && g_events[4] == "TEST_EVENT_B");
        CHECK(Logged("scripted-a: load of 1, moment 1, Interface\\GlueXML\\GlueXML.toc") && Logged("scripted-a: load of 1, moment 2"));
        CHECK(g_executed.empty());

        // A function call, and whose code the core sees inside and outside it.
        CHECK(Call("TA_Add", { fakelua::Number(2), fakelua::Number(3) }).Printed() == "5.0");
        // A count of results that is not one of the values pushed: a script error that names the function.
        CHECK(Call("TA_Miscount", { fakelua::Number(1) }).Printed() == "'one'" && Call("TA_Miscount", { fakelua::Number(2) }).Printed() == "2.0,'one'");
        CHECK(Call("TA_Miscount", { fakelua::Number(-1) }).Printed() == "error Test.lua:7: TA_Miscount: it answered -1 result(s) with 2 value(s) on its stack");
        CHECK(Call("TA_Miscount", { fakelua::Number(3) }).Printed() == "error Test.lua:7: TA_Miscount: it answered 3 result(s) with 2 value(s) on its stack");
        CHECK(SelfOf("scripted-a.dll") == 0 && !g_jump && g.stack.empty());
        const std::string a = Call("TA_Self").Printed(), b = Call("TB_Self").Printed();
        CHECK(a != b && a != "0.0" && b != "0.0");
        CHECK(SelfOf("scripted-a.dll") == 0);

        // A script error: the message with the script's position, and nothing left behind. 1000 times, then under
        // an addon's taint.
        CHECK(Call("TA_Fail", { fakelua::String("boom") }).Printed() == "error Test.lua:7: boom");
        for (int pass = 0; pass < 2; ++pass)
        {
            g_taint            = pass ? "SomeAddon" : nullptr;
            const size_t stack = g.stack.size(), base = g.base;
            int          wrong = 0;
            for (int i = 0; i < 1000; ++i)
            {
                const Outcome out = Call(i % 2 ? "TA_Fail" : "TB_Fail", { fakelua::String("again") });
                if (!out.raised || out.error != "Test.lua:7: again") ++wrong;
                if (SelfOf("scripted-a.dll") != 0 || g.stack.size() != stack || g.base != base || g_jump) ++wrong;
                if (g_taint != (pass ? "SomeAddon" : nullptr)) ++wrong;
            }
            CHECK(wrong == 0);
        }
        g_taint = nullptr;
        // An allocation that fails inside a push of the extension is a script error like another.
        g.raise  = &RaiseMemory;
        g.failAt = g.allocations + 1;
        CHECK(Call("TA_ReadFile", { fakelua::String("Data\\note.txt"), fakelua::Number(64) }).Printed() == "error Test.lua:7: not enough memory");
        g.failAt = 0;
        CHECK(SelfOf("scripted-a.dll") == 0 && !g_jump);

        // Values: a table in a table read and pushed again; the caller's taint seen.
        Value inner = fakelua::NewTable(), outer = fakelua::NewTable();
        fakelua::Set(inner, fakelua::String("k"), fakelua::Boolean(true));
        fakelua::Set(outer, fakelua::Number(1), fakelua::String("one"));
        fakelua::Set(outer, fakelua::String("in"), inner);
        CHECK(Call("TA_Echo", { outer }).Printed() == fakelua::Print(outer) + ",true");
        g_taint = "SomeAddon";
        const Outcome tainted = Call("TA_Echo", { fakelua::Number(4) });
        CHECK(tainted.results.size() == 2 && !tainted.results[1].boolean);
        g_taint = nullptr;

        // An event: its arguments pushed by the extension; a script error in the push raises nothing.
        CHECK(Call("TA_Signal", { fakelua::Number(2) }).Printed() == "0.0" && g_signals.size() == 1 && g_signals[0] == "TEST_EVENT_A(1.0,2.0)");
        CHECK(Call("TA_Signal", { fakelua::Number(-1) }).Printed() != "0.0" && g_signals.size() == 1);
        CHECK(Logged("interface: event TEST_EVENT_A is not raised, 'scripted-a' raised a script error in its arguments: Test.lua:7: no arguments"));
        // A script error while the event's name is pushed, outside any script function: from a frame, then during
        // a load notice under an addon's taint. It comes back as a status; nothing is raised, and the stack, the
        // taint and the current owner are as before. Then the same event goes through.
        {
            const HMODULE module = GetModuleHandleA("scripted-a.dll");
            const auto    arm    = reinterpret_cast<void (*)(int)>(GetProcAddress(module, "Test_Arm"));
            const auto    last   = reinterpret_cast<int (*)(void)>(GetProcAddress(module, "Test_LastSignal"));
            CHECK(arm && last);
            const std::vector<const char*> glue = { "SHOW", "HIDE", "UPDATE" };
            for (int moment = 1; arm && last && moment <= 2; ++moment)
            {
                const char* const taint = moment == 2 ? "SomeAddon" : nullptr;
                for (int pass = 0; pass < 2; ++pass)
                {
                    const size_t signals = g_signals.size();
                    arm(moment);
                    g_taint = taint;
                    if (pass == 0) g.failAt = g.allocations + 1;
                    if (moment == 1) g_frame();
                    else BuildInterface(1, glue, "Interface\\GlueXML\\GlueXML.toc");
                    g.failAt = 0;
                    CHECK(last() == (pass == 0 ? WXL_E_INVALID_ARGUMENT : WXL_OK) && g_signals.size() == signals + static_cast<size_t>(pass));
                    CHECK(!g_jump && g_taint == taint && g.stack.empty() && g.base == 0 && SelfOf("scripted-a.dll") == 0);
                    g_taint = nullptr;
                }
            }
            CHECK(Count("interface: event TEST_EVENT_A is not raised, a script error was raised while it was pushed: Test.lua:7: not enough memory") == 2);
        }
        CHECK(g.stack.empty());

        // A file: read whole, refused above the limit, absent, empty.
        CHECK(Call("TA_ReadFile", { fakelua::String("Data\\note.txt"), fakelua::Number(64) }).Printed() == "0.0,'hello'");
        CHECK(Call("TA_ReadFile", { fakelua::String("Data\\large.txt"), fakelua::Number(64) }).Printed() == fakelua::Print(fakelua::Number(WXL_E_DENIED)) + ",''");
        CHECK(Call("TA_ReadFile", { fakelua::String("Data\\none.txt"), fakelua::Number(64) }).Printed() == fakelua::Print(fakelua::Number(WXL_E_NOT_FOUND)) + ",''");
        CHECK(Call("TA_ReadFile", { fakelua::String("Data\\empty.txt"), fakelua::Number(64) }).Printed() == "0.0,''");
        // Every read asked for the copy the client would open, and nothing of the client was called from inside one.
        CHECK(!g_readFlags.empty() && g_calledBack == 0);
        for (const uint32_t flags : g_readFlags) CHECK(flags == 0);

        // A message received by the one that took its opcode, and sent back; one nobody took is left to the client.
        g_connected = true;
        CHECK(Receive(0x700, "ping") == 1 && Logged("scripted-a: message 0x700: ping"));
        CHECK(g_sent.size() == 1 && g_sent[0].opcode == 0x710 && g_sent[0].body == "ping");
        CHECK(Receive(0x7FF, "nobody") == 0 && Receive(0x10, "stock") == 0);
        // The longest message goes, one byte more is refused as a bad argument, not as a lost connection.
        g_sent.clear();
        CHECK(Receive(0x700, "limit") == 1 && g_sent.size() == 1 && g_sent[0].body.size() == 0x7FFB);
        CHECK(Logged("scripted-a: limit: " + std::to_string(WXL_OK) + ", one more: " + std::to_string(WXL_E_INVALID_ARGUMENT)));

        // The frames: OnUpdate. Two were told above, for the event raised from a frame.
        g_frame();
        g_frame();
        CHECK(Logged("scripted-a: tick 1, dt ok") && Logged("scripted-b: tick 2, dt ok") && Count("wxl-test-current: tick") == 8);

        // A fault in a script function: a script error, that extension alone disabled, the owner and the stack as before.
        {
            const size_t  stack = g.stack.size();
            const Outcome out   = Call("TB_Crash");
            CHECK(out.raised && out.error == "Test.lua:7: TB_Crash: its extension faulted and is disabled");
            CHECK(Logged("extensions: 'scripted-b' is disabled: an access violation writing 0x00000000 at 0x") && Logged("(scripted-b.dll+0x"));
            CHECK(Logged(" in TB_Crash; taken back:"));
            CHECK(SelfOf("scripted-a.dll") == 0 && g.stack.size() == stack && !g_jump);
            CHECK(Call("TB_Add", { fakelua::Number(1), fakelua::Number(1) }).Printed() == "error Test.lua:7: TB_Add: its extension is disabled");
            CHECK(Receive(0x701, "ping") == 0); // its opcode was taken back
            int wrong = 0;
            for (int i = 0; i < 1000; ++i)
                if (Call("TA_Fail", { fakelua::String("after") }).Printed() != "error Test.lua:7: after" || SelfOf("scripted-a.dll") != 0) ++wrong;
            CHECK(wrong == 0);
            CHECK(Call("TA_Add", { fakelua::Number(20), fakelua::Number(22) }).Printed() == "42.0");
        }

        // The game interface: a context built again. The functions are the client's to write again; the events get
        // other indexes; the script of the load runs; a function registered now is there, and one registered twice
        // is one function.
        const size_t functions = g_functions.size();
        BuildInterface(2, { "A", "B", "C", "D", "E" }, "Interface\\FrameXML\\FrameXML.toc");
        CHECK(g_events.size() == 7 && g_events[5] == "TEST_EVENT_A");
        // The script of /wxl runs after the load.
        CHECK(g_executed.size() == 2 && g_executed[0] == "scripted-a|-- before the game interface, A" &&
              g_executed[1].rfind("WarcraftXL /wxl|", 0) == 0);
        CHECK(Call("TA_Signal", { fakelua::Number(1) }).Printed() == "0.0" && g_signals.back() == "TEST_EVENT_A(1.0)");
        CHECK(Call("TA_Late").raised);
        CHECK(Call("TA_Register").Printed() == "true" && Call("TA_Late").Printed() == "'late'");
        CHECK(Call("TA_Register").Printed() == "true" && g_functions.size() == functions + 1);
        BuildInterface(2, { "A", "B", "C", "D", "E" }, "Interface\\FrameXML\\FrameXML.toc"); // a reload
        CHECK(Call("TA_Late").Printed() == "'late'" && g_executed.size() == 4);

        // A handler that faults: the message counts as handled, the next one goes to the client.
        CHECK(Receive(0x700, "crash") == 1 && Logged("'scripted-a' is disabled: an access violation") && Logged(" in a message handler"));
        CHECK(Receive(0x700, "ping") == 0);

        // The log lines of the client's extension tables: two threads at once, a table that is only an address.
        {
            const auto* table = reinterpret_cast<const ext_api*>(static_cast<uintptr_t>(0x10));
            std::thread one([&] { for (int i = 0; i < 500; ++i) g_log(table, "one", 0, "a line of the first thread"); });
            std::thread two([&] { for (int i = 0; i < 500; ++i) g_log(nullptr, "two", 1, "a line of the second thread"); });
            one.join();
            two.join();
            CHECK(Count("one: a line of the first thread\n") + Count("one: a line of the first thread\r\n") == 500);
            CHECK(Count("two: a line of the second thread") == 500);
        }

        // The closing stage: the extensions unloaded once, the last loaded first, while the tables still answer. Then
        // the tables are gone: nothing of them is called again, a registered function answers nothing.
        CHECK(GetModuleHandleA("scripted-a.dll") && GetModuleHandleA("early.dll"));
        g_stage(3);
        CHECK(Logged("extensions: 4 unloaded") && !GetModuleHandleA("scripted-a.dll") && !GetModuleHandleA("scripted-b.dll") &&
              !GetModuleHandleA("early.dll") && !GetModuleHandleA("middle.dll"));
        CHECK(Count("extensions: 'wxl-test-current' ends; it held nothing to take back") == 2);
        // Both were disabled by their faults: refused to the end.
        CHECK(Logged("scripted-b: unloading: read 10, ") && Logged("scripted-a: unloading: read 10, "));
        CHECK(!g_eventNames && !g_load && !g_receive && g_frame && g_stage);
        PoisonTables();
        const Outcome late = Call("TA_Add", { fakelua::Number(1), fakelua::Number(1) });
        CHECK(!late.raised && late.results.empty());
        g_frame();
        g_log(nullptr, "late", 0, "a line after the tables were closed");
        CHECK(Logged("late: a line after the tables were closed"));
        CHECK(g_trapped == 0 && g_wrongUses == 0 && g_refusedTables == 0);
        g_stage(3);
        g_stop();
        CHECK(Count("unloaded, the last loaded first") == 1 && Logged("wxl-core stopped"));
        CHECK(!g_frame && !g_stage && !g_log && g_trapped == 0 && g_opened == 1 && g_closed == 1 && g_closedInside == 0 && g_wrongSlots == 0);
        g_stop(); // twice: nothing
        g_stopped = true;
        CHECK(Call("TA_Add").Printed() == "error the extension host has stopped");
        CHECK(FreeLibrary(g_dll));
    }

    // ---- the world ----

    size_t Enters(const char* name, uint32_t map) { return Count(std::string(name) + ": world enter, map " + std::to_string(map)); }
    size_t Enters(const char* name) { return Count(std::string(name) + ": world enter, map "); }
    size_t Leaves(const char* name, uint32_t map) { return Count(std::string(name) + ": world leave, map " + std::to_string(map) + ", read 0, hello"); }
    size_t Leaves(const char* name) { return Count(std::string(name) + ": world leave, map "); }
    void   FaultInWorld(const char* module, int event)
    {
        const auto arm = reinterpret_cast<void (*)(int)>(GetProcAddress(GetModuleHandleA(module), "Test_FaultInWorld"));
        CHECK(arm);
        if (arm) arm(event);
    }

    void StartInWorld(uint32_t map)
    {
        g_archive["Data\\note.txt"] = "hello";
        StageScripted("scripted-a");
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        Frame();
        WorldEnter(map);
        Frame();
        Frame({ kOtherPlayer, kSelf });
        CHECK(Enters("scripted-a", map) == 1 && Enters("scripted-a") == 1 && Leaves("scripted-a") == 0);
    }

    void World()
    {
        g_archive["Data\\note.txt"] = "hello";
        StageScripted("scripted-a");
        StageScripted("scripted-b");
        StageScripted("scripted-c");
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        CHECK(g_opened == 1 && g_table.open && g_table.watches.size() == 1 && g_callGuards == 0);
        CHECK(!Logged("host: OnWorldEnter and OnWorldLeave are not raised"));
        Frame();
        Frame();

        // A login. The world is told frames before the player of this client is complete in it; another player and a
        // creature come first. OnWorldEnter waits for the player itself, and is raised once.
        WorldEnter(0);
        Frame();
        Frame();
        Frame({ kCreature });
        Frame({ kOtherPlayer });
        CHECK(g_table.inWorld && Enters("scripted-a") == 0 && Enters("scripted-c") == 0);
        Frame({ kSelf });
        CHECK(Enters("scripted-a", 0) == 1 && Enters("scripted-b", 0) == 1 && Enters("scripted-c", 0) == 1);
        Frame();
        Frame({ kCreature + 1 });
        // The player goes and comes back inside the same world, as others do: nothing.
        Leave({ kOtherPlayer });
        Leave({ kSelf });
        Frame();
        Frame({ kSelf, kOtherPlayer });
        Leave({ kSelf });
        Frame({ kSelf });
        CHECK(Enters("scripted-a") == 1 && Leaves("scripted-a") == 0 && Leaves("scripted-c") == 0);

        // A map change: the leave of the first map while the services answer, then the second world, entered when
        // the player is in it.
        WorldLeave();
        CHECK(Leaves("scripted-a", 0) == 1 && Leaves("scripted-b", 0) == 1 && Leaves("scripted-a") == 1 && Enters("scripted-a") == 1);
        WorldEnter(571);
        Frame();
        Frame({ kOtherPlayer });
        CHECK(Enters("scripted-a") == 1);
        Frame({ kSelf });
        CHECK(Enters("scripted-a", 571) == 1 && Enters("scripted-a") == 2 && Leaves("scripted-a") == 1);

        // A logout, then frames at the character selection.
        WorldLeave();
        WorldLeave();
        Frame();
        CHECK(Leaves("scripted-a", 571) == 1 && Leaves("scripted-a") == 2 && Enters("scripted-a") == 2);

        // A world left before the player came: no enter, and no leave without one.
        WorldEnter(1);
        Frame();
        Frame({ kOtherPlayer });
        WorldLeave();
        Frame();
        CHECK(Enters("scripted-a") == 2 && Leaves("scripted-a") == 2);

        // A second login, the player complete in the first frame of the world.
        WorldEnter(1);
        Frame({ kSelf });
        CHECK(Enters("scripted-a", 1) == 1 && Enters("scripted-a") == 3 && Enters("scripted-c") == 3);
        WorldLeave();
        CHECK(Leaves("scripted-a", 1) == 1 && Leaves("scripted-a") == 3 && Leaves("scripted-c") == 3);

        // A handler that faults in OnWorldEnter: that extension alone is disabled, the others are told, and its
        // leave does not come. One that faults in OnWorldLeave: the same, and the next world is told as before.
        FaultInWorld("scripted-a.dll", 1);
        WorldEnter(530);
        Frame({ kSelf });
        CHECK(Logged("extensions: 'scripted-a' is disabled: an access violation") && Logged(" in OnWorldEnter; taken back:"));
        CHECK(Enters("scripted-a", 530) == 1 && Enters("scripted-b", 530) == 1 && Enters("scripted-c", 530) == 1);
        FaultInWorld("scripted-b.dll", 2);
        WorldLeave();
        CHECK(Logged("extensions: 'scripted-b' is disabled: an access violation") && Logged(" in OnWorldLeave; taken back:"));
        CHECK(Leaves("scripted-a") == 3 && Leaves("scripted-b", 530) == 1 && Leaves("scripted-c", 530) == 1);
        CHECK(g_table.open && SelfOf("scripted-c.dll") == 0);
        WorldEnter(37);
        Frame();
        Frame({ kSelf });
        WorldLeave();
        CHECK(Enters("scripted-c", 37) == 1 && Leaves("scripted-c", 37) == 1 && Enters("scripted-c") == 5 && Leaves("scripted-c") == 5);
        CHECK(Enters("scripted-a") == 4 && Enters("scripted-b") == 4 && Leaves("scripted-b") == 4);

        // The client closes after a normal leave: no leave more. The table is closed outside its callbacks.
        g_stage(3);
        CHECK(Logged("extensions: 3 unloaded") && Leaves("scripted-c") == 5 && !g_table.open && g_closed == 1);
        WorldLeave();
        g_stop();
        CHECK(Leaves("scripted-c") == 5 && g_closedInside == 0 && g_setupInside == 0 && g_wrongSlots == 0 && g_callGuards == 0 && g_opened == 1);
        CHECK(FreeLibrary(g_dll));
    }

    /// The client closes from inside the world. `stage`: the closing stage is told, else the stop comes alone.
    void WorldClosing(bool stage)
    {
        StartInWorld(571);
        // One leave, with the map entered, before the extension is unloaded and while the services answer it.
        if (stage) g_stage(3);
        else g_stop();
        CHECK(Leaves("scripted-a", 571) == 1 && Leaves("scripted-a") == 1 && !GetModuleHandleA("scripted-a.dll"));
        CHECK(LoggedInOrder("scripted-a: world leave, map 571, read 0, hello", "scripted-a: unloading: read 0, hello"));
        CHECK(LoggedInOrder("scripted-a: world leave, map 571", "unloaded, the last loaded first"));
        CHECK(!g_table.open && g_closed == 1 && g_closedInside == 0);
        PoisonTables();
        // The client's own leave of the world comes after it, then another world would: nothing more is raised, even
        // by a client that still calls the watch of the closed table.
        WorldLeave();
        WorldEnter(1);
        Frame({ kSelf });
        WorldLeave();
        if (g_lastWatch)
        {
            const uint64_t self = kSelf;
            const ext_life enter = { sizeof(ext_life), 2, 1, 1, &self, nullptr, &g_table.api };
            const ext_life leave = { sizeof(ext_life), 4, 0, 1, nullptr, nullptr, &g_table.api };
            g_lastWatch(&enter);
            g_lastWatch(&leave);
        }
        if (stage) g_stop();
        g_stop();
        CHECK(Enters("scripted-a") == 1 && Leaves("scripted-a") == 1 && Count("unloaded, the last loaded first") == 1);
        CHECK(g_trapped == 0 && g_wrongSlots == 0 && g_setupInside == 0 && g_closed == 1 && Logged("wxl-core stopped"));
        CHECK(FreeLibrary(g_dll));
    }

    /// The world leave of the client comes first, in the same frame as the closing stage.
    void WorldLeftThenClosing()
    {
        StartInWorld(571);
        WorldLeave();
        CHECK(Leaves("scripted-a", 571) == 1);
        g_stage(3);
        WorldLeave();
        g_stop();
        CHECK(Enters("scripted-a") == 1 && Leaves("scripted-a") == 1 && g_closed == 1 && g_closedInside == 0 && g_wrongSlots == 0);
        CHECK(FreeLibrary(g_dll));
    }

    // ---- refused ----

    void Refused()
    {
        StageScripted("scripted-a");
        ext_host_api other = g_api;
        other.abi          = 2;
        CHECK(g_start(&other) == 0);
        ext_host_api shorter = g_api;
        shorter.struct_size  = static_cast<uint32_t>(offsetof(ext_host_api, get));
        CHECK(g_start(&shorter) == 0);
        CHECK(g_start(nullptr) == 0);
        // Nothing was asked of the client, nothing loaded, no file opened, no thread left: the DLL goes at once.
        CHECK(g_setCalls == 0 && g_opened == 0 && !g_stage && !g_frame && !g_log);
        CHECK(!GetModuleHandleA("scripted-a.dll") && GetFileAttributesA("Logs\\wxl-core.log") == INVALID_FILE_ATTRIBUTES);
        g_stop(); // a stop that no start came before
        CHECK(FreeLibrary(g_dll) && !GetModuleHandleA("ExtensionHost.dll"));
        // A longer table of the same abi is taken.
        g_dll   = LoadLibraryA("ExtensionHost.dll");
        g_start = reinterpret_cast<int32_t (*)(const ext_host_api*)>(GetProcAddress(g_dll, "ext_host_start"));
        g_stop  = reinterpret_cast<void (*)(void)>(GetProcAddress(g_dll, "ext_host_stop"));
        struct Longer
        {
            ext_host_api api;
            void*        more[2];
        } longer{ g_api, {} };
        longer.api.struct_size = sizeof longer;
        CHECK(g_start && g_start(&longer.api) == 1 && g_stage);
        g_stop();
    }

    // ---- missing ----

    void MissingTable()
    {
        g_noTables = true; // and its `open` answers null: one line, the rest as before
        g_lacks = "net";
        g_archive["Data\\note.txt"] = "hello";
        StageScripted("scripted-a");
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        CHECK(Count("host: wxl.net is not published: the client lacks the \"net\" table") == 1 && !Logged("host: wxl.lua "));
        CHECK(Logged("scripted-a: no wxl.net") && !Logged("scripted-a: no wxl.lua") && Logged("scripted-a: loaded"));
        CHECK(!g_receive);
        CHECK(g_opened == 1 && Count("host: OnWorldEnter and OnWorldLeave are not raised: the client gave no table of its world of entities") == 1);
        BuildInterface(1, { "SHOW" }, "Interface\\GlueXML\\GlueXML.toc");
        CHECK(Call("TA_Add", { fakelua::Number(2), fakelua::Number(3) }).Printed() == "5.0");
        CHECK(Call("TA_Signal", { fakelua::Number(0) }).Printed() == "0.0" && g_signals.size() == 1);
        g_frame();
        // The client gives up without telling that it closes: the stop unloads, once, while the tables answer.
        CHECK(GetModuleHandleA("scripted-a.dll") != nullptr);
        g_stop();
        CHECK(Count("unloaded, the last loaded first") == 1 && !GetModuleHandleA("scripted-a.dll"));
        // It ran to its end: the services answered it, then what it had not given back was taken.
        CHECK(Logged("scripted-a: unloading: read 0, hello") && Logged("extensions: 'scripted-a' ends; taken back: 3 subscriptions, "));
        // The set it registered went with it; the one made of its declared settings is the core's.
        CHECK(Logged("lua: settings set \"ta\" registered (5 key(s))") && Logged(", 1 settings sets"));
        CHECK(!g_eventNames && !g_load && !g_frame && !g_stage && !g_log);
        PoisonTables();
        g_stop();
        CHECK(g_trapped == 0 && FreeLibrary(g_dll));
    }

    // ---- a client of before ----

    void Older()
    {
        // Its "interface" and "files" tables carry version 1, and it gives them whatever the version asked for.
        g_older             = true;
        g_interface.version = 1;
        g_files.version     = 1;
        g_archive["Data\\note.txt"] = "hello";
        StageScripted("scripted-a");
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        CHECK(Count("host: wxl.interface is not published") == 1 && Count("host: wxl.files is not published") == 1 &&
              Count("host: wxl.lua is not published") == 1 && !Logged("host: wxl.net "));
        CHECK(Logged("scripted-a: no wxl.interface") && Logged("scripted-a: no wxl.files") && Logged("scripted-a: no wxl.lua") &&
              !Logged("scripted-a: no wxl.net") && Logged("scripted-a: loaded"));
        // Nothing of the two tables was called: no function registered, no callback given, no file read.
        CHECK(g_functions.empty() && !g_eventNames && !g_load && g_readFlags.empty() && g_receive);
        g_frame();
        g_stage(3);
        g_stop();
        CHECK(!GetModuleHandleA("scripted-a.dll") && FreeLibrary(g_dll));
    }

    // ---- the settings ----

    Value S(const std::string& text) { return fakelua::String(text); }
    std::string Ask(const char* function, const std::vector<Value>& args = {}) { return Call(function, args).Printed(); }

    void Settings()
    {
        StageScripted("scripted-a");
        StageScripted("scripted-b");
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        CHECK(Logged("lua: WXL_Settings_Get registered by 'core'") && Logged("lua: WXL_Command registered by 'core'"));

        // /wxl: its script runs after each load of the game interface, a reload included, and not for the glue screens.
        const std::vector<const char*> names = { "SHOW" };
        BuildInterface(1, names, "Interface\\GlueXML\\GlueXML.toc");
        CHECK(g_executed.empty());
        BuildInterface(2, names, "Interface\\FrameXML\\FrameXML.toc");
        CHECK(g_executed.size() == 3 && g_executed[2].rfind("WarcraftXL /wxl|if SlashCmdList then SLASH_WXL1 = '/wxl'", 0) == 0);
        BuildInterface(2, names, "Interface\\FrameXML\\FrameXML.toc");
        CHECK(g_executed.size() == 6 && g_executed[5] == g_executed[2]);

        // The sets, in registration order: each extension's declared settings under its name, then its own.
        CHECK(Ask("WXL_Settings_List") == "{1.0='scripted-a',2.0='ta',3.0='scripted-b',4.0='tb',}");
        CHECK(Ask("WXL_Settings_List", { fakelua::Number(1), S("ta") }) == Ask("WXL_Settings_List"));

        // Get, Set, GetAll, ApplyPreset, Save, IsAvailable of an extension's own set.
        CHECK(Ask("WXL_Settings_Get", { S("ta"), S("flag") }) == "false" && Ask("WXL_Settings_Get", { S("ta"), S("scale") }) == "1.0" &&
              Ask("WXL_Settings_Get", { S("ta"), S("label") }) == "'plain'");
        CHECK(Ask("WXL_Settings_Set", { S("ta"), S("flag"), fakelua::Boolean(true) }) == "true" &&
              Ask("WXL_Settings_Set", { S("ta"), S("scale"), fakelua::Number(1.5) }) == "true" &&
              Ask("WXL_Settings_Set", { S("ta"), S("label"), S("bold") }) == "true");
        // A key the set does not know is left out, and a null one skipped.
        CHECK(Ask("WXL_Settings_GetAll", { S("ta") }) == "{'flag'=true,'scale'=1.5,'label'='bold',}");
        CHECK(Ask("WXL_Settings_ApplyPreset", { S("ta"), S("high") }) == "true" && Ask("WXL_Settings_ApplyPreset", { S("ta"), S("low") }) == "false" &&
              Ask("WXL_Settings_Get", { S("ta"), S("scale") }) == "2.0");
        CHECK(Ask("WXL_Settings_Save", { S("ta") }) == "true" && Ask("WXL_Settings_Get", { S("ta"), S("saved") }) == "1.0");
        CHECK(Ask("WXL_Settings_IsAvailable", { S("ta") }) == "true" &&
              Ask("WXL_Settings_Set", { S("ta"), S("available"), fakelua::Boolean(false) }) == "true" &&
              Ask("WXL_Settings_IsAvailable", { S("ta") }) == "false" &&
              Ask("WXL_Settings_Set", { S("ta"), S("available"), fakelua::Boolean(true) }) == "true");
        // A callback runs as the extension that registered the set, and the core is back after it.
        CHECK(Ask("WXL_Settings_Get", { S("ta"), S("self") }) == Ask("TA_Self") && Ask("WXL_Settings_Get", { S("tb"), S("self") }) == Ask("TB_Self") &&
              Ask("TA_Self") != Ask("TB_Self") && SelfOf("scripted-a.dll") == 0);

        // Arguments that are not what a function takes: nil or false, never a script error.
        const Value table = fakelua::NewTable();
        CHECK(Ask("WXL_Settings_Get") == "nil" && Ask("WXL_Settings_Get", { S("ta") }) == "nil" &&
              Ask("WXL_Settings_Get", { S("none"), S("flag") }) == "nil" && Ask("WXL_Settings_Get", { S("ta"), S("none") }) == "nil" &&
              Ask("WXL_Settings_Get", { fakelua::Number(1), S("flag") }) == "nil" && Ask("WXL_Settings_Get", { S("ta"), fakelua::Number(1) }) == "nil" &&
              Ask("WXL_Settings_Get", { S("ta"), table }) == "nil");
        CHECK(Ask("WXL_Settings_Set") == "false" && Ask("WXL_Settings_Set", { S("ta"), S("flag") }) == "false" &&
              Ask("WXL_Settings_Set", { S("none"), S("flag"), fakelua::Boolean(true) }) == "false" &&
              Ask("WXL_Settings_Set", { S("ta"), fakelua::Number(1), fakelua::Boolean(true) }) == "false" &&
              Ask("WXL_Settings_Set", { S("ta"), S("flag"), table }) == "false" && Ask("WXL_Settings_Set", { S("ta"), S("flag"), fakelua::Nil() }) == "false" &&
              Ask("WXL_Settings_Set", { S("ta"), S("flag"), fakelua::Number(1) }) == "false" && // the set refuses the type
              Ask("WXL_Settings_Set", { S("ta"), S("none"), fakelua::Boolean(true) }) == "false");
        CHECK(Ask("WXL_Settings_GetAll") == "nil" && Ask("WXL_Settings_GetAll", { S("none") }) == "nil" && Ask("WXL_Settings_GetAll", { table }) == "nil");
        CHECK(Ask("WXL_Settings_ApplyPreset") == "false" && Ask("WXL_Settings_ApplyPreset", { S("ta") }) == "false" &&
              Ask("WXL_Settings_ApplyPreset", { S("ta"), fakelua::Number(1) }) == "false" && Ask("WXL_Settings_ApplyPreset", { S("none"), S("high") }) == "false");
        CHECK(Ask("WXL_Settings_Save") == "false" && Ask("WXL_Settings_Save", { S("none") }) == "false" && Ask("WXL_Settings_Save", { fakelua::Boolean(true) }) == "false");
        CHECK(Ask("WXL_Settings_IsAvailable") == "false" && Ask("WXL_Settings_IsAvailable", { S("none") }) == "false");
        CHECK(Ask("WXL_Settings_Get", { S("ta"), S("flag") }) == "true" && g.conversions == 0);

        // The limits: a key and a preset are cut to 63 characters, a text to 127.
        CHECK(Ask("WXL_Settings_Set", { S("ta"), S(std::string(70, 'k')), S(std::string(200, 'x')) }) == "true" &&
              Ask("WXL_Settings_Get", { S("ta"), S("keyLength") }) == "63.0" && Ask("WXL_Settings_Get", { S("ta"), S("textLength") }) == "127.0");
        CHECK(Ask("WXL_Settings_Set", { S("ta"), S(std::string(63, 'k')), S(std::string(127, 'x')) }) == "true" &&
              Ask("WXL_Settings_Get", { S("ta"), S("keyLength") }) == "63.0" && Ask("WXL_Settings_Get", { S("ta"), S("textLength") }) == "127.0");
        CHECK(Ask("WXL_Settings_Set", { S("ta"), S(std::string(30, 'k')), S("") }) == "true" && Ask("WXL_Settings_Get", { S("ta"), S("keyLength") }) == "30.0");
        CHECK(Ask("WXL_Settings_Get", { S("ta"), S(std::string(90, 'k')) }) == "nil" && Ask("WXL_Settings_Get", { S("ta"), S("keyLength") }) == "63.0");
        CHECK(Ask("WXL_Settings_Set", { S("ta"), S(std::string(30, 'k')), S("") }) == "true" &&
              Ask("WXL_Settings_ApplyPreset", { S("ta"), S(std::string(90, 'p')) }) == "false" && Ask("WXL_Settings_Get", { S("ta"), S("keyLength") }) == "63.0");
        // A text a set hands out is not cut.
        CHECK(Ask("WXL_Settings_Set", { S("ta"), S("label"), S(std::string(127, 'y')) }) == "true" &&
              Ask("WXL_Settings_Get", { S("ta"), S("label") }) == "'" + std::string(127, 'y') + "'");
        CHECK(Ask("WXL_Settings_Set", { S("ta"), S("label"), S("bold") }) == "true");

        // The declared settings, through their set and through /wxl; a value changed is kept in the .ini.
        const std::string ini = g_root + "\\Extensions\\scripted-a\\scripted-a.ini";
        CHECK(Ask("WXL_Settings_GetAll", { S("scripted-a") }) == "{'Greeting'='hi','Times'=1.0,'Enabled'=true,}");
        CHECK(ReadFile(ini).find("Greeting = hi") != std::string::npos);
        CHECK(Ask("WXL_Settings_Set", { S("scripted-a"), S("Greeting"), S("bonjour") }) == "true" &&
              Ask("WXL_Settings_Set", { S("scripted-a"), S("Enabled"), fakelua::Boolean(false) }) == "true" &&
              Ask("WXL_Settings_Set", { S("scripted-a"), S("Times"), S("many") }) == "false" &&
              Ask("WXL_Settings_Set", { S("scripted-a"), S("None"), fakelua::Number(1) }) == "false");
        CHECK(ReadFile(ini).find("Greeting = bonjour") != std::string::npos && ReadFile(ini).find("Enabled = false") != std::string::npos);
        CHECK(Ask("WXL_Settings_Get", { S("scripted-a"), S("Greeting") }) == "'bonjour'" && Ask("WXL_Settings_Get", { S("scripted-a"), S("Enabled") }) == "false");
        CHECK(Ask("WXL_Settings_IsAvailable", { S("scripted-a") }) == "true" && Ask("WXL_Settings_Save", { S("scripted-a") }) == "false" &&
              Ask("WXL_Settings_ApplyPreset", { S("scripted-a"), S("high") }) == "false");
        CHECK(Ask("WXL_Command", { S("set scripted-a.Times 5") }) == "'scripted-a.Times = 5'" && ReadFile(ini).find("Times = 5") != std::string::npos &&
              Ask("WXL_Settings_Get", { S("scripted-a"), S("Times") }) == "5.0");
        CHECK(Ask("WXL_Command", { S("get scripted-a") }) == "'scripted-a.Greeting = bonjour','scripted-a.Times = 5','scripted-a.Enabled = false'");
        const std::string listed = "'scripted-a: 3 setting(s); /wxl get scripted-a','scripted-b: 3 setting(s); /wxl get scripted-b'";
        CHECK(Ask("WXL_Command", { S("get") }) == listed);
        CHECK(Ask("WXL_Command") == Ask("WXL_Command", { S("") }) && Ask("WXL_Command", { table }) == Ask("WXL_Command") &&
              Ask("WXL_Command").rfind("'/wxl get [", 0) == 0);

        // A script error while an answer is pushed: the error goes to the script, the stack, the jump and the owner
        // are as before, and the same call then answers whole. Every push of each answer in turn.
        g.raise = &RaiseMemory;
        struct Case
        {
            const char*        function;
            std::vector<Value> args;
            std::string        answer;
        };
        const Case cases[] = { { "WXL_Command", { S("get") }, listed },
                               { "WXL_Command", { S("get scripted-a") }, Ask("WXL_Command", { S("get scripted-a") }) },
                               { "WXL_Settings_Get", { S("ta"), S("label") }, "'bold'" },
                               { "WXL_Settings_Get", { S("scripted-a"), S("Greeting") }, "'bonjour'" },
                               { "WXL_Settings_GetAll", { S("ta") }, "{'flag'=true,'scale'=2.0,'label'='bold',}" },
                               { "WXL_Settings_List", {}, Ask("WXL_Settings_List") } };
        for (const Case& one : cases)
        {
            int raised = 0, wrong = 0;
            for (long at = 1; at < 40; ++at)
            {
                g.failAt             = g.allocations + at;
                const Outcome failed = Call(one.function, one.args);
                const bool    spent  = g.allocations >= g.failAt;
                g.failAt             = 0;
                if (failed.raised != spent) ++wrong;
                if (failed.raised && failed.error != "Test.lua:7: not enough memory") ++wrong;
                if (!failed.raised && failed.Printed() != one.answer) ++wrong;
                if (g_jump || !g.stack.empty() || g.base != 0 || SelfOf("scripted-a.dll") != 0) ++wrong;
                if (Ask(one.function, one.args) != one.answer) ++wrong;
                if (failed.raised) ++raised;
                else break;
            }
            CHECK(wrong == 0 && raised >= 1);
        }

        // Sets that are not sets are refused; 32 at most, and one of a name already there is still replaced.
        CHECK(Ask("TA_Bad") == "0.0" && Ask("TB_Fill") == "28.0" && Ask("TA_Fill") == "0.0" && Ask("TB_Fill") == "28.0");
        const Outcome full = Call("WXL_Settings_List");
        CHECK(full.results.size() == 1 && full.results[0].type == 5 && full.results[0].table->pairs.size() == 32);
        // A set replaced by one of the same name: its place kept, the new callbacks, those it lacks answered false.
        CHECK(Ask("TA_Replace") == "true" && Call("WXL_Settings_List").Printed().rfind("{1.0='scripted-a',2.0='ta',3.0='scripted-b',4.0='tb',5.0='fill-B-0',", 0) == 0);
        CHECK(Ask("WXL_Settings_Get", { S("ta"), S("only") }) == "7.0" && Ask("WXL_Settings_Set", { S("ta"), S("flag"), fakelua::Boolean(true) }) == "false" &&
              Ask("WXL_Settings_ApplyPreset", { S("ta"), S("high") }) == "false" && Ask("WXL_Settings_Save", { S("ta") }) == "false" &&
              Ask("WXL_Settings_IsAvailable", { S("ta") }) == "true");

        // A callback that faults: false, that extension alone disabled, its sets gone, nothing of it called again.
        // The set made of its declared settings is the core's and stays, as its lines of /wxl do.
        {
            CHECK(Ask("WXL_Settings_Set", { S("tb"), S("crash"), fakelua::Boolean(true) }) == "false");
            CHECK(Logged("extensions: 'scripted-b' is disabled: an access violation writing 0x00000000 at 0x") &&
                  Logged(" in WXL_SettingsSet::Set; taken back:") && Logged(", 29 settings sets"));
            CHECK(SelfOf("scripted-a.dll") == 0 && g.stack.empty() && !g_jump);
            CHECK(Ask("WXL_Settings_List") == "{1.0='scripted-a',2.0='ta',3.0='scripted-b',}");
            CHECK(Ask("WXL_Settings_Get", { S("tb"), S("flag") }) == "nil" && Ask("WXL_Settings_IsAvailable", { S("tb") }) == "false" &&
                  Ask("WXL_Settings_Set", { S("tb"), S("flag"), fakelua::Boolean(true) }) == "false" && Ask("WXL_Settings_GetAll", { S("tb") }) == "nil" &&
                  Ask("WXL_Settings_Save", { S("tb") }) == "false" && Ask("WXL_Settings_Get", { S("fill-B-3"), S("any") }) == "nil");
            CHECK(Ask("TB_Fill") == "error Test.lua:7: TB_Fill: its extension is disabled" && Count("is disabled: ") == 1);
            CHECK(Ask("WXL_Settings_Get", { S("scripted-b"), S("Times") }) == "1.0" &&
                  Ask("WXL_Settings_Set", { S("scripted-b"), S("Times"), fakelua::Number(2) }) == "true" &&
                  Ask("WXL_Command", { S("get scripted-b.Times") }).find("'scripted-b.Times = 2 (default 1") != std::string::npos && Ask("WXL_Command", { S("get") }) == listed);
            // The room it held is free again.
            CHECK(Ask("TA_Fill") == "29.0");
        }
        // A fault in the middle of GetAll: nil, and the rest of the set is not read.
        CHECK(Ask("WXL_Settings_GetAll", { S("ta") }) == "nil" && Logged("'scripted-a' is disabled: an access violation") &&
              Logged(" in WXL_SettingsSet::Get; taken back:") && Logged(", 30 settings sets"));
        CHECK(Ask("WXL_Settings_List") == "{1.0='scripted-a',2.0='scripted-b',}" && Ask("WXL_Settings_Get", { S("ta"), S("only") }) == "nil");
        CHECK(Ask("WXL_Settings_GetAll", { S("scripted-a") }) == "{'Greeting'='bonjour','Times'=5.0,'Enabled'=false,}");
        CHECK(SelfOf("scripted-a.dll") == 0 && g.stack.empty() && !g_jump && g.conversions == 0);

        g_stage(3);
        CHECK(Logged("extensions: 2 unloaded") && !GetModuleHandleA("scripted-a.dll") && !GetModuleHandleA("scripted-b.dll"));
        PoisonTables();
        const Outcome late = Call("WXL_Settings_List");
        CHECK(!late.raised && late.results.empty());
        g_stop();
        CHECK(g_trapped == 0 && g_wrongUses == 0 && FreeLibrary(g_dll));
    }

    // ---- an extension given by path ----

    int Given(const std::string& path)
    {
        if (path.empty() || GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES)
        {
            std::printf("no extension given: skipped\n");
            return 77;
        }
        const size_t slash = path.find_last_of("\\/");
        const std::string folder = path.substr(0, slash), name = path.substr(slash + 1, path.size() - slash - 5);
        Stage(name, path, ReadFile(folder + "\\wxl.json"));
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        CHECK(Logged("extensions: loaded '" + name + "'"));
        BuildInterface(1, { "SHOW", "HIDE" }, "Interface\\GlueXML\\GlueXML.toc");
        g_frame();
        CHECK(g_sent.empty()); // nothing before the server speaks
        // The server's handshake on opcode 0x600, channel 0: an 8-byte header (channel, version 1, flags 1, request 0),
        // then a MessagePack map { op = 1, proto = 1, channels = {}, data = 0 }.
        g_connected = true;
        static const char bytes[] = "\x00\x00\x01\x01\x00\x00\x00\x00" "\x84" "\xA2op\x01" "\xA5proto\x01" "\xA8" "channels\x90" "\xA4" "data\x00";
        const std::string hello(bytes, sizeof bytes - 1);
        CHECK(Receive(0x600, hello) == 1);
        g_frame();
        // Its answer: one message on 0x601, channel 0, a map that says its own op and proto.
        CHECK(g_sent.size() == 1);
        if (g_sent.size() == 1)
        {
            const std::string& body = g_sent[0].body;
            CHECK(g_sent[0].opcode == 0x601 && body.size() > 8 && body[0] == 0 && body[1] == 0);
            CHECK(body.find("\xA2op\x01") != std::string::npos && body.find("\xA5proto\x01") != std::string::npos);
            std::printf("handshake answered: %zu bytes on 0x%X\n", body.size(), g_sent[0].opcode);
        }
        CHECK(!Logged("is disabled"));
        g_stage(3);
        CHECK(!GetModuleHandleA((name + ".dll").c_str()));
        g_stop();
        return 0;
    }
}

int main(int argc, char** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    if (argc < 6)
    {
        std::printf("usage: wxl-client-stand-in <full|world|world-closing|world-stop|world-left|refused|missing|older|settings|given> <ExtensionHost.dll> <built> <current> <scratch> [extension.dll]\n");
        return 2;
    }
    const std::string mode = argv[1];
    std::string       dll = argv[2], given = argc > 6 ? argv[6] : "";
    g_built   = argv[3];
    g_current = argv[4];
    g_root    = argv[5];
    for (std::string* s : { &dll, &g_built, &g_current, &g_root, &given })
        for (char& c : *s)
            if (c == '/') c = '\\';

    // The client's folder, made anew: its executable's DLL, Extensions\ and Logs\ under it.
    for (const char* sub : { "", "\\Extensions", "\\Logs" }) CreateDirectoryA((g_root + sub).c_str(), nullptr);
    CHECK(SetCurrentDirectoryA(g_root.c_str()));
    DeleteFileA("Logs\\wxl-core.log");
    WIN32_FIND_DATAA entry{};
    for (HANDLE search = FindFirstFileA("Extensions\\*", &entry); search != INVALID_HANDLE_VALUE;)
    {
        if (entry.cFileName[0] != '.')
        {
            const std::string dir = std::string("Extensions\\") + entry.cFileName;
            for (const char* file : { ".dll", ".ini" }) DeleteFileA((dir + "\\" + entry.cFileName + file).c_str());
            DeleteFileA((dir + "\\wxl.json").c_str());
            RemoveDirectoryA(dir.c_str());
        }
        if (!FindNextFileA(search, &entry))
        {
            FindClose(search);
            break;
        }
    }
    CHECK(CopyFileA(dll.c_str(), "ExtensionHost.dll", FALSE));
    g.tainted = &g_taint;

    g_dll   = LoadLibraryA("ExtensionHost.dll");
    g_start = g_dll ? reinterpret_cast<int32_t (*)(const ext_host_api*)>(GetProcAddress(g_dll, "ext_host_start")) : nullptr;
    g_stop  = g_dll ? reinterpret_cast<void (*)(void)>(GetProcAddress(g_dll, "ext_host_stop")) : nullptr;
    if (!g_start || !g_stop)
    {
        std::printf("FAIL the DLL does not load or lacks an export (error %lu)\n", GetLastError());
        return 1;
    }
    int skipped = 0;
    if (mode == "full") Full();
    else if (mode == "world") World();
    else if (mode == "world-closing") WorldClosing(true);
    else if (mode == "world-stop") WorldClosing(false);
    else if (mode == "world-left") WorldLeftThenClosing();
    else if (mode == "refused") Refused();
    else if (mode == "missing") MissingTable();
    else if (mode == "older") Older();
    else if (mode == "settings") Settings();
    else if (mode == "given") skipped = Given(given);
    else return 2;
    if (skipped) return skipped;
    std::printf("%s: %d failure(s)\n", mode.c_str(), g_failures);
    // Without this process's static destructors, as a client that exits.
    ExitProcess(g_failures == 0 ? 0 : 1);
}
