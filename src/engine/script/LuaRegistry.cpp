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

#include "engine/script/LuaRegistry.hpp"

#include "common/Log.hpp"
#include "engine/script/Profiles.hpp"
#include "engine/script/Taint.hpp"
#include "runtime/HookPoints.hpp"
#include "runtime/script/Interface.hpp"
#include "wxl/game/Script.hpp"
#include "wxl/offsets/free/F.hpp"
#include "wxl/offsets/free/O.hpp"
#include "wxl/offsets/free/lua.hpp"

#include <cstring>

namespace
{
    namespace gs = wxl::game::script;
    namespace off = wxl::offsets;

    constexpr int kMaxFunctions = 256;
    constexpr int kMaxChunks    = 16;
    constexpr int kMaxCallbacks = 8;

    struct Entry
    {
        char            name[64];
        WXL_LuaFunction fn;
    };
    Entry g_entries[kMaxFunctions];
    int   g_count = 0;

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
    constexpr int kGcStep     = 5; // LUA_GCSTEP
    constexpr int kWriteTries = 3;

    /// One function written into the globals as the core's own, see the head of this file.
    void Write(const Entry& entry)
    {
        for (int attempt = 1;; ++attempt)
        {
            const wxl::script::taint::Own own;
            gs::Register(entry.name, reinterpret_cast<gs::Function>(entry.fn));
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
        for (int i = 0; i < g_count; ++i)
            if (reinterpret_cast<uintptr_t>(g_entries[i].fn) == fn) return true;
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
        if (g_count && gs::Context())
        {
            for (int i = 0; i < g_count; ++i) Write(g_entries[i]);
            WLOG_INFO_ONCE("lua: %d extension function(s) registered ahead of the interface load (%s)", g_count,
                           tocPath ? tocPath : "?");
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

    bool AddFunction(const char* name, WXL_LuaFunction fn)
    {
        if (!g_hooked || !name || !*name || !fn || std::strlen(name) >= sizeof g_entries[0].name) return false;
        Entry* e = nullptr;
        for (int i = 0; i < g_count && !e; ++i)
            if (std::strcmp(g_entries[i].name, name) == 0) e = &g_entries[i];
        if (!e)
        {
            if (g_count == kMaxFunctions) return false;
            e = &g_entries[g_count++];
            std::strcpy(e->name, name);
        }
        e->fn = fn;
        // A live context gets it now; every later load gets it again.
        if (gs::Context()) Write(*e);
        WLOG_INFO("lua: %s registered", e->name);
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
