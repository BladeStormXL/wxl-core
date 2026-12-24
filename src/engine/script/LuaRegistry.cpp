// SPDX-License-Identifier: GPL-3.0-or-later
// FrameXML_CreateFrames runs before every interface load (glue, game, each /reload, each addon): the functions go in
// first. LoadAddOn (0x005F80B0) calls it under the addon's taint, and FrameScript_RegisterFunction (0x00817F90) gives
// the function it pushes the taint of that moment (lua_tainted 0x00D4139C): written so, each of these globals would
// taint the client's own code that reads it. What the core writes and runs here is its own (taint::Own). The write
// is raw (lua_rawset 0x0084E970 on the globals table): no __newindex of an addon runs in it. Each registration and
// each chunk has its own scope, so what one leaves behind does not reach the next.
//
// What extensions registered for a load (runtime/script/Interface.hpp) runs around it too: before the load once the
// functions are written, after it once the core's chunks have run; each time the handlers, then the scripts.
//
// The push runs a collection step before it makes the function when one is due (lua_pushcclosure 0x0084E400:
// luaC_step 0x0085B950, then luaF_newCclosure), and the step may run an addon's __gc, after which the collector does
// not put lua_tainted back (GCTM 0x0085B300): the function would be made under that addon's taint, inside the
// scope. Nothing else in the registration sets lua_tainted, so a taint found after it is a finalizer's. The steps
// due are then run at once (lua_gc 0x0084ED50, LUA_GCSTEP with 0: it steps until the threshold is above the bytes in
// use, 1024 bytes above or a new cycle's pause, luaC_step) and the function is written again with no taint: no step
// is due in that push. No step is asked for when no finalizer ran: the collector works at the moments it did.
//
// A function with a value of its own (AddClosure) is written the same way, by hand: the name, the value as a light
// userdata, the function made over it (lua_pushcclosure with one upvalue) and the raw write into the globals table
// (LUA_GLOBALSINDEX, -10002). One C function then serves any number of names, and the client's check of script
// functions knows one address. A name belongs to the list it was given to last: the other one forgets it.
// Such a function is written once per script state, at the first load after the state was made or when it is added,
// and not at the later loads: an addon that hooks or replaces it keeps what it wrote when the next addon loads. Its
// name may be "Table.Name", a field of a global table.

#include "engine/script/LuaRegistry.hpp"

#include "common/Log.hpp"
#include "engine/script/Profiles.hpp"
#include "engine/script/Taint.hpp"
#include "runtime/HookPoints.hpp"
#include "runtime/script/Interface.hpp"
#include "wxl/abi/Script.h"
#include "wxl/game/Script.hpp"
#include "wxl/offsets/free/F.hpp"
#include "wxl/offsets/free/O.hpp"
#include "wxl/offsets/free/lua.hpp"

#include <cstring>
#include <deque>
#include <vector>

namespace
{
    namespace gs = wxl::game::script;
    namespace off = wxl::offsets;

    constexpr int kMaxChunks    = 16;
    constexpr int kMaxCallbacks = 16;

    /// The longest name of AddFunction: what wxl.lua says it takes. AddClosure's is wxl.script's.
    constexpr size_t kLongestLuaName = 63;

    struct Entry
    {
        char            name[WXL_SCRIPT_MAX_NAME + 1];
        WXL_LuaFunction fn;
        void*           value;   ///< the upvalue of a function added with AddClosure
        bool            closure; ///< added with AddClosure: its function is one of the callbacks
        uint32_t        written; ///< added with AddClosure: the script state it was written in, 0 for none
        bool            told;    ///< its table is a global that is no table: said once
    };
    static_assert(sizeof Entry::name > WXL_SCRIPT_MAX_NAME && sizeof Entry::name > kLongestLuaName, "an entry holds the longest name");
    /// No limit of number. An entry never moves.
    std::deque<Entry> g_entries;
    /// The functions of wxl.lua, for the client's check of script functions.
    std::vector<uintptr_t> g_functions;

    /// Script run after each interface load, once its frames exist.
    struct Chunk
    {
        const char* name;
        const char* source;
    };
    Chunk g_chunks[kMaxChunks];
    int   g_chunkCount = 0;

    /// The core's own script callbacks: they pass the client's check, and no global names them.
    uintptr_t g_callbacks[kMaxCallbacks];
    int       g_callbackCount = 0;

    off::OsValidateFunctionPointerFn g_origValidate = nullptr;
    off::FrameXML_CreateFramesFn    g_origLoad     = nullptr;
    bool                           g_hooked       = false;

    using GcFn = int(__cdecl*)(void* state, int what, int data);
    using PushLightFn = void(__cdecl*)(void* state, void* pointer);
    constexpr int kGcStep     = 5; // LUA_GCSTEP
    constexpr int kWriteTries = 3;

    /// One more for each script state: at its end (StateClosed), and when a load finds another state than the last.
    uint32_t g_stateCount = 1;
    void*    g_stateSeen  = nullptr;

    /// A function with a value of its own, "Name" or "Table.Name", written raw as the core's own. For a table: the
    /// global is read raw, made and written when absent, left alone when it is no table. The read of a table an addon
    /// wrote raises lua_tainted (lua_rawget 0x0084E600), which is set back at once: what follows is made clean, and a
    /// taint found at the end is a finalizer's. False when a table made here must be made again.
    void WriteClosure(Entry& entry, void* state, bool& madeTable)
    {
        using IndexFn = void(__cdecl*)(void* state, int index);
        const char* const dot = std::strchr(entry.name, '.');
        if (!dot)
        {
            gs::PushString(state, entry.name);
            wxl::game::Native<PushLightFn>(off::lua_pushlightuserdata)(state, entry.value);
            wxl::game::Native<off::lua_pushcclosureFn>(off::lua_pushcclosure)(state, reinterpret_cast<void*>(entry.fn), 1);
            gs::RawSet(state, gs::kGlobalsIndex);
            return;
        }
        const size_t length = static_cast<size_t>(dot - entry.name);
        gs::PushLString(state, entry.name, length);
        gs::RawGet(state, gs::kGlobalsIndex);
        wxl::game::Write<const char*>(off::lua_tainted, nullptr);
        const int found = gs::Type(state, -1);
        if (found != 5 && found != 0)
        {
            gs::SetTop(state, -2);
            if (!entry.told) WLOG_WARN("lua: %s is not written: the global %.*s is no table", entry.name, static_cast<int>(length), entry.name);
            entry.told = true;
            return;
        }
        if (found == 0 || madeTable)
        {
            gs::SetTop(state, -2);
            wxl::game::Native<off::lua_createtableFn>(off::lua_createtable)(state, 0, 1);
            gs::PushLString(state, entry.name, length);
            gs::PushValue(state, -2);
            gs::RawSet(state, gs::kGlobalsIndex);
            madeTable = true;
        }
        gs::PushString(state, dot + 1);
        wxl::game::Native<PushLightFn>(off::lua_pushlightuserdata)(state, entry.value);
        wxl::game::Native<off::lua_pushcclosureFn>(off::lua_pushcclosure)(state, reinterpret_cast<void*>(entry.fn), 1);
        gs::RawSet(state, -3);
        gs::SetTop(state, -2);
    }

    /// One function written into the globals as the core's own, see the head of this file.
    void Write(Entry& entry)
    {
        bool madeTable = false;
        entry.written  = g_stateCount;
        for (int attempt = 1;; ++attempt)
        {
            const wxl::script::taint::Own own;
            if (!entry.closure) gs::Register(entry.name, reinterpret_cast<gs::Function>(entry.fn));
            else WriteClosure(entry, gs::Context(), madeTable);
            if (!wxl::script::taint::Now().tainted) return;
            if (attempt == kWriteTries)
            {
                WLOG_WARN("lua: %s is written under the taint a finalizer left, after %d tries", entry.name, attempt);
                return;
            }
            wxl::game::Native<GcFn>(off::lua_gc)(gs::Context(), kGcStep, 0);
        }
    }

    bool Registered(uintptr_t fn)
    {
        for (const uintptr_t known : g_functions)
            if (known == fn) return true;
        for (int i = 0; i < g_callbackCount; ++i)
            if (g_callbacks[i] == fn) return true;
        return false;
    }

    /// The client refuses, fatally, any callback outside Wow.exe: ours pass, every other one is the
    /// original's to judge.
    void __cdecl ValidateDetour(const void* function)
    {
        if (Registered(reinterpret_cast<uintptr_t>(function))) return;
        g_origValidate(function);
    }

    /// Which interface a load is of. The client loads Interface\GlueXML\GlueXML.toc (CGlueMgr::Resume 0x004DA5F0) and
    /// Interface\FrameXML\FrameXML.toc (CGGameUI::InitializeFrameXML 0x0052A980) with no addon name, and an addon's
    /// .toc with its name (LoadAddOn 0x005F80B0).
    uint32_t InterfaceOf(const char* tocPath, const char* addOnName)
    {
        if (addOnName) return WXL_INTERFACE_ADDON;
        const char* file = tocPath ? tocPath : "";
        for (const char* at = file; *at; ++at)
            if (*at == '\\' || *at == '/') file = at + 1;
        return _stricmp(file, "GlueXML.toc") == 0 ? WXL_INTERFACE_GLUE : WXL_INTERFACE_GAME;
    }

    /// WXL_PROFILE loads here: every extension has registered its settings by the first interface load.
    int __cdecl InterfaceLoadDetour(const char* tocPath, const char* addOnName, void* md5Context, void* status)
    {
        namespace iface      = wxl::runtime::iface;
        const uint32_t where = InterfaceOf(tocPath, addOnName);
        wxl::script::profiles::LoadStartupOnce();
        if (!g_entries.empty() && gs::Context())
        {
            if (gs::Context() != g_stateSeen)
            {
                g_stateSeen = gs::Context();
                ++g_stateCount;
            }
            // The functions of wxl.lua at every load, as ever. The ones with a value of their own (wxl.script) once
            // per script state, before its first file: what an addon wrote over one, a hook or a replacement, is
            // still there after the load of the next addon.
            for (Entry& entry : g_entries)
                if (!entry.closure || entry.written != g_stateCount) Write(entry);
            WLOG_INFO_ONCE("lua: %d extension function(s) registered ahead of the interface load (%s)",
                           static_cast<int>(g_entries.size()), tocPath ? tocPath : "?");
        }
        // What the extensions run before the load: the functions above are there for it.
        iface::Load(where, WXL_INTERFACE_BEFORE_LOAD, tocPath, addOnName);
        // The load itself runs under the taint its caller set.
        const int loaded = g_origLoad(tocPath, addOnName, md5Context, status);
        if (g_chunkCount && gs::Context())
        {
            for (int i = 0; i < g_chunkCount; ++i)
            {
                const wxl::script::taint::Own own;
                gs::Execute(g_chunks[i].source, g_chunks[i].name);
            }
        }
        iface::Load(where, WXL_INTERFACE_AFTER_LOAD, tocPath, addOnName);
        return loaded;
    }
}

namespace wxl::script
{
    bool InstallSeams()
    {
        const bool validate = wxl::runtime::hookpoints::Attach("OsValidateFunctionPointer", &ValidateDetour, &g_origValidate);
        const bool load     = wxl::runtime::hookpoints::Attach("FrameXML_CreateFrames", &InterfaceLoadDetour, &g_origLoad);
        g_hooked = validate && load;
        if (!g_hooked)
            WLOG_WARN("lua: the script seams could not be hooked (validate %s, interface load %s)",
                      validate ? "ok" : "failed", load ? "ok" : "failed");
        return g_hooked;
    }

    namespace
    {
        /// The entry of `name`, made when the name is new; null for a name of more than `longest` characters.
        Entry* EntryOf(const char* name, size_t longest)
        {
            if (!g_hooked || !name || !*name || std::strlen(name) > longest) return nullptr;
            for (Entry& held : g_entries)
                if (std::strcmp(held.name, name) == 0) return &held;
            Entry& made = g_entries.emplace_back();
            std::strcpy(made.name, name);
            return &made;
        }
    }

    bool AddFunction(const char* name, WXL_LuaFunction fn)
    {
        Entry* e = fn ? EntryOf(name, kLongestLuaName) : nullptr;
        if (!e) return false;
        e->fn      = fn;
        e->value   = nullptr;
        e->closure = false;
        e->written = 0;
        if (!Registered(reinterpret_cast<uintptr_t>(fn))) g_functions.push_back(reinterpret_cast<uintptr_t>(fn));
        // A live context gets it now; every later load gets it again.
        if (gs::Context()) Write(*e);
        WLOG_INFO("lua: %s registered", e->name);
        return true;
    }

    bool AddClosure(const char* name, WXL_LuaFunction fn, void* value)
    {
        if (!fn || !AllowCallback(fn)) return false;
        Entry* e = EntryOf(name, WXL_SCRIPT_MAX_NAME);
        if (!e) return false;
        e->fn      = fn;
        e->value   = value;
        e->closure = true;
        e->written = 0;
        e->told    = false;
        if (gs::Context()) Write(*e);
        return true;
    }

    bool AllowCallback(WXL_LuaFunction fn)
    {
        if (!g_hooked || !fn) return false;
        if (Registered(reinterpret_cast<uintptr_t>(fn))) return true;
        if (g_callbackCount == kMaxCallbacks) return false;
        g_callbacks[g_callbackCount++] = reinterpret_cast<uintptr_t>(fn);
        return true;
    }

    bool AddChunk(const char* name, const char* source)
    {
        if (!g_hooked || !name || !source || g_chunkCount == kMaxChunks) return false;
        g_chunks[g_chunkCount++] = Chunk{ name, source };
        if (gs::Context())
        {
            const taint::Own own;
            gs::Execute(source, name);
        }
        return true;
    }
}

namespace wxl::script
{
    void StateClosed()
    {
        ++g_stateCount;
        g_stateSeen = nullptr;
    }
}
