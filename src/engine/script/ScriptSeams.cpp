// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.script service over the 32-bit client's Lua and script objects: the registry (runtime/script/Script.hpp)
// keeps the functions, the calls and the kept functions, this file does what touches the client.
//
// A call. Every added name is one C function, Dispatch, made with the registry's entry as its first upvalue
// (index2adr 0x0084D9C0: the pseudo-index LUA_GLOBALSINDEX - 1, -10003). The client calls it unprotected. Dispatch
// takes the call's record, then runs Trampoline over the same arguments in lua_pcall (0x0084EC50): Trampoline has
// the registry run the extension's function under the owners' guard and pushes what it described. The extension's
// function only reads and describes, so it has returned when a push raises; a function that raises a script error
// by hand jumps from luaD_throw (0x008562E0) to that lua_pcall, over its own frames and the guard, and Dispatch then
// gives the record back, which puts the current owner back, and raises the same error again (lua_error 0x0084EF30).
// An error the function described with Fail is raised by Dispatch itself (luaL_error 0x0084F280), so its place is
// that of the script that called. luaD_pcall (0x00856970) clears lua_taintedclosure on an error, and an error may
// leave a native scope counted in lua_taintexpected: both are put back as found. lua_tainted is left as the call
// left it, as for any script function of the client.
//
// A widget. A script object is a table whose key 0 holds the object as a light userdata, and whose reference in the
// registry the object keeps (FrameScript_Object::RegisterScriptObject 0x00819880; lua_registered at +4,
// lua_objectRef at +8). The table lives from the registration to the last UnregisterScriptObject (0x008199C0),
// which clears key 0 and frees the reference. Both are hooked, and the two forms of the destructor (0x00819850,
// 0x00819E50), so the core knows every object that is registered now. A handle is a slot and a serial: the slot is
// emptied when the object's registration ends and when the script state closes (FrameScript_Destroy 0x0081A9A0),
// and its next object has another serial. A light userdata read from a script's table is looked up in that list and
// never dereferenced otherwise; the table must then be the object's own (lua_rawequal 0x0084DF90 with the registry's
// reference). The read of key 0 puts lua_tainted back as found: it only finds the object.
//
// Reads of a widget are the client's own C++: the virtual functions of CScriptObject (1 GetName, 4 IsA(type),
// 5 GetScriptObjectParent, 6 IsA(name), 7 GetObjectTypeName), asked only of an object that IsA(CScriptObject), which
// every FrameScript_Object has; the fields the script methods read (CSimpleFrame: scale +0xB8, alpha +0xBC, shown
// +0xDC, visible +0xE0, as Script_GetScale 0x0049F7D0, Script_GetAlpha 0x0049F980, Script_IsShown 0x0049FE90,
// Script_IsVisible 0x0049FE30; a texture or a font string: flags +0xCC, 0x10 shown and 0x20 visible, as
// Script_IsShown 0x0048C610 and Script_IsVisible 0x0048C5B0, alpha from CSimpleRegion::GetVertexColor 0x00487AB0 as
// Script_GetAlpha 0x0048C4C0); and the rectangle as Script_GetRect (0x0049CE50) computes it: the CLayoutFrame at
// +0x20 resized when a resize is pending, which may run scripts, then its rectangle scaled by the layout scale
// (+0x7C). No script method is called, so no script error is raised and no method an addon replaced runs.
//
// A kept function. The function is copied to the stack with no taint in place and one scope open: lua_pushvalue
// (0x0084DE50) then leaves the value's own taint in lua_tainted. That taint, or failing it the taint of the code that
// ran, is kept with the reference (luaL_ref 0x0084F6C0 sets the taint globals aside itself). The call sets it, or
// leaves the taint in place when there was none, opens one scope, clears the mark, and runs a function of ours in
// lua_pcall with the client's error handler (FrameScript_GetErrorHandlerReference 0x008192F0): it pushes the
// function and the arguments, inside the protected call, and calls (lua_call 0x0084EBF0). A function an addon wrote
// carries its closure's taint besides, which luaV_execute (0x00857CA0) sets while a scope is open. The three taint
// globals are put back exactly as found. Kept functions and handles end before the state closes.
//
// A kept function called as the client's own (FunctionCallOwn) has no taint in place instead of the caller's: the
// function without a taint and the values pushed for it are then clean. One scope is open and the mark is cleared as for
// any call, so what the function reads of an addon still sets lua_tainted, and a closure of an addon has its own. The
// collector is stopped until it returns: a finalizer of an addon that came due before does not run in it.
//
// A value that can be called is kept as a function is: a table or a userdata whose metatable holds a function under
// "__call". lua_getmetatable (0x0084E730) answers the metatable itself, whatever its __metatable field says, and
// reads no taint; the read of the field (lua_rawget 0x0084E600) tells the taint of what it finds, so lua_tainted is
// put back as found. lua_call finds __call again at each call, and raises as for any value that cannot be called.
// Whether an argument is the value kept is lua_rawequal (0x0084DF90) with the reference, which reads no taint; the
// read of the reference (lua_rawgeti) tells one, and lua_tainted is put back.
//
// The arguments of a call passed on. lua_checkstack (0x0084DAB0) refuses more than 2048 values in one frame, and a
// call with 1900 arguments has no room for their copies in its own. So the copies are made from inside the protected
// call, in the frame of the function lua_pcall runs, which is empty: lua_getstack (0x0084FE40) names the frame of
// the call (the one below on the same state, the running one of a coroutine), and lua_getlocal (0x0084FF30) pushes
// its n-th value (luaA_pushobject 0x0084DA50), for a C function any value between its base and its top. A call made
// by a coroutine has its values pushed on the coroutine's own stack, one at a time, and moved to the state the
// function runs on (lua_xmove 0x0084DB10). Each of these copies is the value with its own taint; one without taint
// takes lua_tainted, and one with a taint sets lua_tainted when a scope is open and no closure is marked. So
// lua_tainted is cleared before each copy: no copy takes the taint of another, and what a copy tells is noted. The
// call then runs under the taint the function was kept with, else under what the last tainted argument told, else
// under the taint in place; the error handler and the function lua_pcall runs are read with no scope open, and tell
// nothing to the call.
//
// The text of a global. The name is pushed (lua_pushlstring 0x0084E300) with no collection step, then lua_rawget
// (0x0084E600) reads LUA_GLOBALSINDEX (index2adr 0x0084D9C0) of the context's own state: the globals of the interface,
// whichever coroutine called and whatever environment its function has. It runs no metamethod and raises nothing. A
// value that has a taint sets lua_tainted to it when a scope is open and no closure is marked: the same three
// conditions and the same write as luaV_gettable (0x00857250), which a script's own read of a global goes through
// (luaV_execute 0x00857CA0). A name nobody wrote is luaO_nilobject, which has no taint. luaV_execute clears the mark
// before it calls a C function, and the code of a marked closure runs with its addon's taint already. So lua_tainted is
// NOT put back here, unlike in the other reads of this file: Dispatch leaves it as the call left it, and luaV_execute
// then goes on with it in code of the client's own, or puts the addon's back in a marked closure. lua_tolstring
// (0x0084E0E0) on a string allocates nothing, and its bytes hold after the pop: the table of the globals holds the
// string, and no step and no script runs until the caller has copied them.
//
// An object. A small userdata whose metatable the core made for its type: __index is the table of the methods,
// each the function Dispatch over its entry, __metatable is false, __gc is Collected. Taint is kept in values, not in
// the blocks: a value pushed takes lua_tainted (lua_newuserdata 0x0084F0F0, lua_rawgeti 0x0084E670), a value stored
// keeps the taint it was pushed with (lua_rawseti 0x0084EA00), and lua_setmetatable (0x0084EA90) reads and writes
// none. So the metatable, the methods and the userdata in the core's tables are made with no taint in place, once
// per script state, and reading them afterwards leaves lua_tainted alone whoever asks. An object is found by the
// address of its userdata in the core's own list, never by its metatable. It is pushed from a table of weak values
// kept in the registry, so the same object is always the same value, and a reference in the registry keeps it while
// its extension holds it. The collector calls the finalizer as any function (GCTM 0x0085B300: luaD_call, with no
// save of lua_tainted; a finalizer stored without taint does not change it), and luaD_precall (0x00856370) passes
// every C function to OsValidateFunctionPointer (0x0086B5A0) first: Dispatch, Collected and the functions lua_pcall
// runs are named to the core's detour of that check. The finalizer only notes the end; the extension hears it from
// the frame. The functions lua_pcall runs are kept in the registry too: a call makes no closure.

#include "engine/script/ScriptSeams.hpp"

#include "engine/script/Collector.hpp"

#include "common/Log.hpp"
#include "engine/hook/Hook.hpp"
#include "engine/script/LuaRegistry.hpp"
#include "engine/script/Taint.hpp"
#include "runtime/Owners.hpp"
#include "runtime/script/Interface.hpp"
#include "runtime/script/Script.hpp"
#include "wxl/game/Binding.hpp"
#include "wxl/game/Script.hpp"
#include "wxl/offsets/CLayoutFrame.hpp"
#include "wxl/offsets/CScriptObject.hpp"
#include "wxl/offsets/CScriptRegion.hpp"
#include "wxl/offsets/CSimpleFontString.hpp"
#include "wxl/offsets/CSimpleFrame.hpp"
#include "wxl/offsets/CSimpleRegion.hpp"
#include "wxl/offsets/CSimpleTexture.hpp"
#include "wxl/offsets/FrameScript_Object.hpp"
#include "wxl/offsets/free/C.hpp"
#include "wxl/offsets/free/D.hpp"
#include "wxl/offsets/free/FrameScript.hpp"
#include "wxl/offsets/free/lua.hpp"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <optional>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace
{
    namespace gs     = wxl::game::script;
    namespace off    = wxl::offsets;
    namespace taint  = wxl::script::taint;
    namespace collector = wxl::script::collector;
    namespace script = wxl::runtime::script;
    using wxl::game::Native;
    using wxl::game::Read;

    constexpr int kUpvalue1      = gs::kGlobalsIndex - 1;
    constexpr int kAllResults    = -1; // LUA_MULTRET
    constexpr int kTypeLightData = 2;  // LUA_TLIGHTUSERDATA
    constexpr int kTypeString    = 4;  // LUA_TSTRING

    // FrameScript_Object and the classes over it, as the client lays them out.
    constexpr uintptr_t kRegistered  = 0x04; // FrameScript_Object::lua_registered
    constexpr uintptr_t kObjectRef   = 0x08; // FrameScript_Object::lua_objectRef
    constexpr uintptr_t kLayout      = 0x20; // the CLayoutFrame of a CScriptRegion
    constexpr uintptr_t kLayoutScale = 0x7C;
    constexpr uintptr_t kFrameScale  = 0xB8;
    constexpr uintptr_t kFrameAlpha  = 0xBC;
    constexpr uintptr_t kRegionFlags = 0xCC;
    constexpr uintptr_t kFrameShown  = 0xDC;
    constexpr uintptr_t kFrameVisible = 0xE0;
    constexpr uint32_t  kRegionShown = 0x10, kRegionVisible = 0x20;
    enum Virtual { kGetName = 1, kIsAType = 4, kGetParent = 5, kIsAName = 6, kGetTypeName = 7 };

    using PushLightFn   = void(__cdecl*)(void* state, void* pointer);
    using IndexFn       = void(__cdecl*)(void* state, int index);
    using StateFn       = int(__cdecl*)(void* state);
    using WhereFn       = void(__cdecl*)(void* state, int level);
    using CallFn        = void(__cdecl*)(void* state, int args, int results);
    using RawEqualFn    = int(__cdecl*)(void* state, int a, int b);
    using CheckStackFn  = int(__cdecl*)(void* state, int extra);
    using HandlerRefFn  = int(__cdecl*)();
    using MetatableFn   = int(__cdecl*)(void* state, int index);
    using GetStackFn    = int(__cdecl*)(void* state, int level, void* debug);
    using GetLocalFn    = const char*(__cdecl*)(void* state, const void* debug, int n);
    using MoveFn        = void(__cdecl*)(void* from, void* to, int n);
    using NameFn        = const char*(__thiscall*)(void* object);
    using IsATypeFn     = char(__thiscall*)(void* object, int type);
    using IsANameFn     = char(__thiscall*)(void* object, const char* name);
    using ParentFn      = void*(__thiscall*)(void* object);
    using RegisterFn    = void(__thiscall*)(void* object, const char* name);
    using DestroyFn     = void(__thiscall*)(void* object);
    using DeleteFn      = void*(__thiscall*)(void* object, unsigned flags);
    using PendingFn     = unsigned(__thiscall*)(void* layout);
    using ResizeFn      = void(__thiscall*)(void* layout, int force);
    using GetRectFn     = int(__thiscall*)(void* layout, float* rect);
    using VertexColorFn = void(__thiscall*)(void* region, uint32_t* color);
    using AspectFn      = float(__cdecl*)();
    using WidthFn       = float(__cdecl*)(float);

    // ---- the script objects registered now ----------------------------------------------------------------------

    struct Slot
    {
        void*    object = nullptr; ///< null: free
        uint32_t serial = 0;
    };
    std::vector<Slot>                   g_slots;
    std::vector<uint32_t>               g_freeSlots;
    std::unordered_map<void*, uint32_t> g_slotOf;
    uint32_t                            g_lastSerial = 0;

    uint64_t HandleOfSlot(uint32_t slot) { return (uint64_t(slot) + 1) << 32 | g_slots[slot].serial; }

    /// The handle of a registered object; 0 for any other pointer, which is not read.
    uint64_t HandleOf(void* object)
    {
        const auto found = g_slotOf.find(object);
        return found == g_slotOf.end() ? 0 : HandleOfSlot(found->second);
    }

    /// The object of a handle that still answers.
    void* ObjectOf(uint64_t handle)
    {
        const uint64_t slot = (handle >> 32) - 1;
        if (!(handle >> 32) || slot >= g_slots.size()) return nullptr;
        const Slot& held = g_slots[static_cast<size_t>(slot)];
        return held.object && held.serial == static_cast<uint32_t>(handle) ? held.object : nullptr;
    }

    void Began(void* object)
    {
        if (g_slotOf.count(object)) return;
        uint32_t slot;
        if (!g_freeSlots.empty())
        {
            slot = g_freeSlots.back();
            g_freeSlots.pop_back();
        }
        else
        {
            slot = static_cast<uint32_t>(g_slots.size());
            g_slots.emplace_back();
        }
        if (++g_lastSerial == 0) ++g_lastSerial;
        g_slots[slot] = Slot{ object, g_lastSerial };
        g_slotOf.emplace(object, slot);
    }

    void Ended(void* object)
    {
        const auto found = g_slotOf.find(object);
        if (found == g_slotOf.end()) return;
        g_slots[found->second].object = nullptr;
        g_freeSlots.push_back(found->second);
        g_slotOf.erase(found);
    }

    void (*g_objectGone)(void* object) = nullptr;
    void (*g_stateEnded)()             = nullptr;

    RegisterFn             g_origRegister   = nullptr;
    RegisterFn             g_origUnregister = nullptr;
    DestroyFn              g_origDestroy    = nullptr;
    DeleteFn               g_origDelete     = nullptr;
    off::FrameScript_DestroyFn g_origClose  = nullptr;

    void __fastcall RegisterDetour(void* object, void*, const char* name)
    {
        g_origRegister(object, name);
        if (Read<int32_t>(reinterpret_cast<uintptr_t>(object) + kRegistered) > 0) Began(object);
    }

    void __fastcall UnregisterDetour(void* object, void*, const char* name)
    {
        g_origUnregister(object, name);
        if (Read<int32_t>(reinterpret_cast<uintptr_t>(object) + kRegistered) <= 0) Ended(object);
    }

    void __fastcall DestroyDetour(void* object, void*)
    {
        if (g_objectGone) g_objectGone(object);
        Ended(object);
        g_origDestroy(object);
    }

    void* __fastcall DeleteDetour(void* object, void*, unsigned flags)
    {
        if (g_objectGone) g_objectGone(object);
        Ended(object);
        return g_origDelete(object, flags);
    }

    // ---- kept functions -----------------------------------------------------------------------------------------

    struct KeptFn
    {
        int         ref;
        const char* taint; ///< the taint it runs under; null: the one in place at the call
    };
    std::unordered_map<uint32_t, KeptFn> g_kept;
    uint32_t                             g_lastKept = 0;
    uint32_t                             g_state    = 1; ///< one more each time the script state closes

    // ---- what the core keeps in each script state, and the objects ----------------------------------------------

    using NewUserDataFn  = void*(__cdecl*)(void* state, size_t size);
    using SetMetaFn      = int(__cdecl*)(void* state, int index);
    using RawSetIFn      = void(__cdecl*)(void* state, int index, int n);
    constexpr int kTypeUserData = 7; // LUA_TUSERDATA
    /// The bytes of an object's userdata. Nothing is kept in them: they are what the collector paces itself by. It works
    /// a fixed amount for each 1024 bytes allocated (luaC_step 0x0085B950), and an object costs it a finalizer: with
    /// one byte each, a script that makes objects in a loop makes them faster than they are collected, until the table
    /// of the objects is refused (luaM_toobig 0x0085D6D0). From 32 bytes on the collector keeps up.
    constexpr size_t kObjectBytes = 64;

    int __cdecl Trampoline(void* state);
    int __cdecl KeptTrampoline(void* state);
    int __cdecl ForwardTrampoline(void* state);
    int __cdecl Dispatch(void* state);
    int __cdecl Collected(void* state);
    int __cdecl CreateTrampoline(void* state);
    int __cdecl AsideTrampoline(void* state);

    /// Made once per script state, with no taint, and kept in the registry: the two functions lua_pcall runs, so a
    /// call makes no closure, and the table of the objects by number, whose values are weak.
    uint32_t g_madeFor     = 0; ///< the g_state these were made in; 0: none yet
    int      g_trampoline  = 0;
    int      g_keptTramp   = 0;
    int      g_forwardTramp = 0;
    int      g_weak        = 0;
    int      g_createTramp = 0;
    int      g_asideTramp  = 0;

    struct ObjectType
    {
        std::string                                name;
        std::vector<std::pair<std::string, void*>> methods; ///< a name, and the registry's entry
        uint32_t                                   madeFor = 0;
        int                                        meta    = 0; ///< its metatable in the registry
    };
    struct Object
    {
        uint32_t type;
        void*    address; ///< the userdata's block
        int      strong;  ///< its reference in the registry while it is held; 0: none
    };
    std::deque<ObjectType>               g_types; ///< a type's number is its place plus one
    std::unordered_map<uint32_t, Object> g_objects;
    std::unordered_map<void*, uint32_t>  g_objectAt; ///< the userdata that are objects now, by address
    uint32_t                             g_lastObject = 0;

    /// Runs `make`, which pushes values, writes tables and takes references, with no taint in place and with no
    /// collection step (collector::NoStep): no finalizer of a script runs in it, so nothing raises but Lua's memory
    /// error, nothing enters the core again, and nothing sets lua_tainted. What is made is the core's own.
    template <class Make>
    void MakeClean(void* state, Make make)
    {
        const collector::NoStep quiet(state);
        const taint::Own        own;
        make();
    }

    /// An object was made in the call of an added function that runs now: its bytes were counted with no step run.
    bool g_stepOwed = false;

    void PushFunction(void* state, int (__cdecl* fn)(void*))
    {
        Native<off::lua_pushcclosureFn>(off::lua_pushcclosure)(state, reinterpret_cast<void*>(fn), 0);
    }

    /// What this script state holds for the core, made at the first need of it.
    bool Prepare(void* state)
    {
        if (g_madeFor == g_state) return true;
        if (!Native<CheckStackFn>(off::lua_checkstack)(state, 8)) return false;
        MakeClean(state, [state] {
            PushFunction(state, &Trampoline);
            PushFunction(state, &KeptTrampoline);
            PushFunction(state, &ForwardTrampoline);
            PushFunction(state, &CreateTrampoline);
            PushFunction(state, &AsideTrampoline);
            Native<off::lua_createtableFn>(off::lua_createtable)(state, 0, 0);
            Native<off::lua_createtableFn>(off::lua_createtable)(state, 0, 1);
            gs::PushString(state, "__mode");
            gs::PushString(state, "v");
            gs::RawSet(state, -3);
            Native<SetMetaFn>(off::lua_setmetatable)(state, -2);
            // luaL_ref (0x0084F6C0) sets the taint globals aside itself: the values keep the taint they were pushed with.
            g_weak       = gs::Ref(state, gs::kRegistryIndex);
            g_asideTramp = gs::Ref(state, gs::kRegistryIndex);
            g_createTramp = gs::Ref(state, gs::kRegistryIndex);
            g_forwardTramp = gs::Ref(state, gs::kRegistryIndex);
            g_keptTramp  = gs::Ref(state, gs::kRegistryIndex);
            g_trampoline = gs::Ref(state, gs::kRegistryIndex);
            g_madeFor    = g_state;
        });
        return true;
    }

    /// The metatable of a type in this script state: __index is the table of its methods, each the function Dispatch
    /// over its entry; __metatable is false, which getmetatable answers and setmetatable refuses; __gc notes the end.
    bool PrepareType(void* state, ObjectType& type)
    {
        if (type.madeFor == g_state) return true;
        if (!Prepare(state) || !Native<CheckStackFn>(off::lua_checkstack)(state, 8)) return false;
        MakeClean(state, [state, &type] {
            Native<off::lua_createtableFn>(off::lua_createtable)(state, 0, 3);
            gs::PushString(state, "__index");
            Native<off::lua_createtableFn>(off::lua_createtable)(state, 0, static_cast<int>(type.methods.size()));
            for (const auto& [name, entry] : type.methods)
            {
                gs::PushString(state, name.c_str());
                Native<PushLightFn>(off::lua_pushlightuserdata)(state, entry);
                Native<off::lua_pushcclosureFn>(off::lua_pushcclosure)(state, reinterpret_cast<void*>(&Dispatch), 1);
                gs::RawSet(state, -3);
            }
            gs::RawSet(state, -3);
            gs::PushString(state, "__metatable");
            gs::PushBoolean(state, false);
            gs::RawSet(state, -3);
            gs::PushString(state, "__gc");
            PushFunction(state, &Collected);
            gs::RawSet(state, -3);
            type.meta    = gs::Ref(state, gs::kRegistryIndex);
            type.madeFor = g_state;
        });
        return true;
    }

    uint64_t ObjectId(uint32_t number) { return uint64_t(g_state) << 32 | number; }

    Object* ObjectOfId(uint64_t object)
    {
        if (static_cast<uint32_t>(object >> 32) != g_state) return nullptr;
        const auto found = g_objects.find(static_cast<uint32_t>(object));
        return found == g_objects.end() ? nullptr : &found->second;
    }

    /// The finalizer of an object's userdata: the collector calls it (GCTM 0x0085B300, luaD_call) once nothing holds
    /// the userdata, or lua_close does for every userdata left. It reads its argument's address and notes the end:
    /// it calls nothing of Lua that allocates or runs a script, and nothing of an extension. An address the core does
    /// not know is not an object, or was forgotten when the state began to close.
    int __cdecl Collected(void* state)
    {
        const auto found = g_objectAt.find(gs::ToUserData(state, 1));
        if (found == g_objectAt.end()) return 0;
        const uint32_t number = found->second;
        g_objectAt.erase(found);
        g_objects.erase(number);
        script::ObjectEnded(ObjectId(number));
        return 0;
    }

    bool TakesTables() { return true; }

    uint32_t TypeAdd(const char* name, const script::HostMethod* methods, uint32_t count)
    {
        ObjectType& type = g_types.emplace_back();
        type.name        = name;
        for (uint32_t i = 0; i < count; ++i) type.methods.emplace_back(methods[i].name, methods[i].entry);
        return static_cast<uint32_t>(g_types.size());
    }

    /// Pushes the object's userdata from the table of weak values; 0, with nothing pushed, once the collector has
    /// taken it: the table loses a userdata when it is picked for its finalizer, before the finalizer runs.
    int ObjectPush(void* state, uint64_t object)
    {
        if (!ObjectOfId(object) || g_madeFor != g_state) return 0;
        gs::RawGetI(state, gs::kRegistryIndex, g_weak);
        gs::RawGetI(state, -1, static_cast<int>(static_cast<uint32_t>(object)));
        Native<IndexFn>(off::lua_remove)(state, -2);
        if (gs::Type(state, -1) == kTypeUserData) return 1;
        gs::SetTop(state, -2);
        return 0;
    }

    /// One object being made; a creation from inside another (a finalizer run by the step) has its own.
    struct Creating
    {
        uint32_t type, number;
        int      strong;
    };
    Creating* g_creating = nullptr;

    /// What lua_pcall runs to make an object: everything that allocates in Lua is here, so a memory error is the
    /// protected call's and jumps over no frame of an extension. lua_newuserdata (0x0084F0F0) runs the collection
    /// step that is due, which the caller keeps from falling due, then gives the value lua_tainted as its taint;
    /// lua_setmetatable (0x0084EA90) and the block
    /// itself carry none. The reference keeps the userdata from the collector while the object is held.
    int __cdecl CreateTrampoline(void* state)
    {
        Creating* const c = g_creating;
        Native<NewUserDataFn>(off::lua_newuserdata)(state, kObjectBytes);
        gs::RawGetI(state, gs::kRegistryIndex, g_types[c->type - 1].meta);
        Native<SetMetaFn>(off::lua_setmetatable)(state, -2);
        gs::RawGetI(state, gs::kRegistryIndex, g_weak);
        gs::PushValue(state, -2);
        Native<RawSetIFn>(off::lua_rawseti)(state, -2, static_cast<int>(c->number));
        gs::SetTop(state, -2);
        gs::PushValue(state, -1);
        c->strong = gs::Ref(state, gs::kRegistryIndex);
        return 1;
    }

    uint64_t ObjectCreate(uint32_t type)
    {
        void* const state = gs::Context();
        if (!state || !type || type > g_types.size() || !PrepareType(state, g_types[type - 1])) return 0;
        if (!Native<CheckStackFn>(off::lua_checkstack)(state, 4)) return 0;
        if (++g_lastObject == 0) ++g_lastObject;
        Creating        creating{ type, g_lastObject, 0 };
        Creating* const outer = g_creating;
        const int       base  = gs::ArgCount(state);
        int             status = 0;
        // No step in the making, and so no finalizer: the collector does that work at the script's next allocation.
        MakeClean(state, [state, &creating, &status] {
            creating.strong = 0;
            g_creating      = &creating;
            gs::RawGetI(state, gs::kRegistryIndex, g_createTramp);
            status = gs::PCall(state, 0, 1, 0);
        });
        g_creating = outer;
        void* const address = status == 0 ? gs::ToUserData(state, -1) : nullptr;
        gs::SetTop(state, base);
        if (!address)
        {
            static bool told = false;
            if (!told) WLOG_WARN("script: an object could not be made: the script state refused the memory");
            told = true;
            return 0;
        }
        g_objects[creating.number] = Object{ type, address, creating.strong };
        g_objectAt[address]        = creating.number;
        g_stepOwed                 = true;
        return ObjectId(creating.number);
    }

    /// The object a userdata is: its address is one the core made and still knows. No metatable is trusted, and
    /// nothing of the block is read.
    uint64_t ObjectAt(void* state, int index, uint32_t type)
    {
        if (gs::Type(state, index) != kTypeUserData) return 0;
        const auto found = g_objectAt.find(gs::ToUserData(state, index));
        if (found == g_objectAt.end()) return 0;
        const auto object = g_objects.find(found->second);
        return object != g_objects.end() && object->second.type == type ? ObjectId(found->second) : 0;
    }

    int ObjectAlive(uint64_t object)
    {
        const Object* held  = ObjectOfId(object);
        void* const   state = gs::Context();
        if (!held || !state) return 0;
        if (held->strong) return 1;
        if (!Native<CheckStackFn>(off::lua_checkstack)(state, 2)) return 0;
        const char* const tainted = taint::Now().tainted;
        const int         there   = ObjectPush(state, object);
        if (there) gs::SetTop(state, -2);
        wxl::game::Write<const char*>(off::lua_tainted, tainted);
        return there;
    }

    int ObjectHold(uint64_t object)
    {
        Object* const held  = ObjectOfId(object);
        void* const   state = gs::Context();
        if (!held || !state) return 0;
        if (held->strong) return 1;
        if (!Native<CheckStackFn>(off::lua_checkstack)(state, 2)) return 0;
        const taint::Own own;
        if (!ObjectPush(state, object)) return 0;
        held->strong = gs::Ref(state, gs::kRegistryIndex);
        return 1;
    }

    void ObjectRelease(uint64_t object)
    {
        Object* const held  = ObjectOfId(object);
        void* const   state = gs::Context();
        if (!held || !held->strong) return;
        if (state) gs::Unref(state, gs::kRegistryIndex, held->strong);
        held->strong = 0;
    }

    /// Nothing kept from the script state is called or let go again, and no handle answers.
    void ForgetState()
    {
        script::InterfaceEnded();
        if (g_stateEnded) g_stateEnded();
        // Every object ends with its script state, held or not: the userdata left are not objects any more.
        for (const auto& [number, object] : g_objects) script::ObjectEnded(uint64_t(g_state) << 32 | number);
        g_objects.clear();
        g_objectAt.clear();
        g_kept.clear();
        if (++g_state == 0) ++g_state;
        for (uint32_t slot = 0; slot < g_slots.size(); ++slot)
            if (g_slots[slot].object)
            {
                g_slots[slot].object = nullptr;
                g_freeSlots.push_back(slot);
            }
        g_slotOf.clear();
    }

    /// The script state closes. lua_close runs the finalizers of the scripts, and one may still have a function kept:
    /// its reference would name another value of the next state. So everything is forgotten again after it.
    void __cdecl CloseDetour()
    {
        collector::Settle();
        ForgetState();
        g_origClose();
        ForgetState();
        collector::Forget();
        wxl::script::StateClosed();
    }

    KeptFn* KeptOf(uint64_t kept)
    {
        if (static_cast<uint32_t>(kept >> 32) != g_state) return nullptr;
        const auto found = g_kept.find(static_cast<uint32_t>(kept));
        return found == g_kept.end() ? nullptr : &found->second;
    }

    /// Whether the table or userdata at `index` can be called: its metatable, read raw, holds a function under
    /// "__call". The key is a string Lua may have to make: no collection step runs in it, and lua_tainted is put back.
    bool Callable(void* state, int index)
    {
        const int type = gs::Type(state, index);
        if ((type != gs::kTypeTable && type != kTypeUserData) || !Native<CheckStackFn>(off::lua_checkstack)(state, 3)) return false;
        const collector::NoStep quiet(state);
        const char* const       tainted  = taint::Now().tainted;
        bool                    callable = false;
        if (Native<MetatableFn>(off::lua_getmetatable)(state, index))
        {
            gs::PushString(state, "__call");
            gs::RawGet(state, -2);
            callable = gs::Type(state, -1) == gs::kTypeFunction;
            gs::SetTop(state, -3);
        }
        wxl::game::Write<const char*>(off::lua_tainted, tainted);
        return callable;
    }

    uint64_t Keep(void* state, int index)
    {
        if (gs::Type(state, index) != gs::kTypeFunction && !Callable(state, index)) return 0;
        const taint::State found = taint::Now();
        // No taint, one scope open, no mark: the copy tells the value's own taint, and the reference keeps it.
        taint::Set(taint::State{ nullptr, found.expected + 1, 0 });
        gs::PushValue(state, index);
        const char* const own = taint::Now().tainted;
        const int         ref = gs::Ref(state, gs::kRegistryIndex);
        taint::Set(found);
        if (ref <= 0) return 0;
        if (++g_lastKept == 0) ++g_lastKept;
        g_kept[g_lastKept] = KeptFn{ ref, own ? own : found.tainted };
        return uint64_t(g_state) << 32 | g_lastKept;
    }

    void Drop(uint64_t kept)
    {
        const KeptFn* held  = KeptOf(kept);
        void* const   state = gs::Context();
        if (!held) return;
        if (state) gs::Unref(state, gs::kRegistryIndex, held->ref);
        g_kept.erase(static_cast<uint32_t>(kept));
    }

    /// One call of a kept function in progress; one made from inside another has its own.
    struct KeptCall
    {
        int ref;
        int (*push)(void* state, void* user);
        void* user;
        bool  refused; ///< the stack has no room for the arguments: the function was not called
    };
    KeptCall* g_keptCall = nullptr;

    /// What lua_pcall calls for a kept function. A script error leaves it by a jump: no object with a destructor here.
    int __cdecl KeptTrampoline(void* state)
    {
        KeptCall* const call = g_keptCall;
        gs::RawGetI(state, gs::kRegistryIndex, call->ref);
        // `push` asks for the room of its values before the first one (lua_checkstack 0x0084DAB0): this frame is sure
        // of 20 slots, and the stack may have been shrunk by the collector since it last held more.
        const int args = call->push(state, call->user);
        if (args < 0)
        {
            call->refused = true;
            return 0;
        }
        Native<CallFn>(off::lua_call)(state, args, 0);
        return 0;
    }

    int CallKept(uint64_t kept, int (*push)(void* state, void* user), void* user, bool own)
    {
        collector::Settle();
        const KeptFn* held  = KeptOf(kept);
        void* const   state = gs::Context();
        if (!held || !state || !Native<CheckStackFn>(off::lua_checkstack)(state, 3) || !Prepare(state)) return 0;
        const KeptFn       fn    = *held;
        const taint::State found = taint::Now();
        const int          base  = gs::ArgCount(state);
        // The error handler is only found here: its read does not taint the call.
        gs::RawGetI(state, gs::kRegistryIndex, Native<HandlerRefFn>(off::FrameScript_GetErrorHandlerReference)());
        taint::Set(taint::State{ fn.taint ? fn.taint : own ? nullptr : found.tainted, found.expected + 1, 0 });
        // The function lua_pcall runs is the one kept in the registry: it is clean, so the read leaves lua_tainted
        // alone (lua_rawgeti 0x0084E670), and no closure is made.
        gs::RawGetI(state, gs::kRegistryIndex, g_keptTramp);
        std::optional<collector::Stopped> quiet;
        if (own) quiet.emplace(state);
        KeptCall        call{ fn.ref, push, user, false };
        KeptCall* const outer = g_keptCall;
        g_keptCall            = &call;
        const int status      = gs::PCall(state, 0, 0, base + 1);
        g_keptCall            = outer;
        // The function may have closed the state: the stack is then another one's.
        const bool alive = gs::Context() == state && static_cast<uint32_t>(kept >> 32) == g_state;
        if (alive) gs::SetTop(state, base);
        if (quiet) quiet->End(alive);
        taint::Set(found);
        return status == 0 && !call.refused ? 1 : 0;
    }
    int CallKeptAsFound(uint64_t kept, int (*push)(void* state, void* user), void* user) { return CallKept(kept, push, user, false); }
    int CallKeptOwn(uint64_t kept, int (*push)(void* state, void* user), void* user) { return CallKept(kept, push, user, true); }

    // ---- after a fault ------------------------------------------------------------------------------------------

    // A fault caught by the guard of an extension unwinds over whatever stood between: lua_pcall, the functions above,
    // a script. None of them puts anything back. So what the client had is noted as each call of an extension begins, and
    // is put back by the guard. In a lua_State (luaD_pcall 0x00856970 puts these same words back after an error, and
    // luaD_rawrunprotected 0x00855AF0 the jump): top 0x0C, base 0x10, ci 0x18, savedpc 0x1C, stack 0x24, base_ci 0x2C,
    // nCcalls 0x38, allowhook 0x3B, errorJmp 0x70, errfunc 0x74. The stack and the calls may have moved: their places are
    // counted from their beginnings, and the base is that of the call.
    constexpr uintptr_t kTop = 0x0C, kBase = 0x10, kCall = 0x18, kSavedPc = 0x1C, kStack = 0x24, kBaseCall = 0x2C, kCcalls = 0x38,
                        kErrorJump = 0x70, kErrorFunction = 0x74;
    using CloseFn = void(__cdecl*)(void* state, void* level);
    struct Noted
    {
        taint::State    security;
        void*           state;     ///< null: another thread, or no script state
        uint32_t        made;      ///< g_state
        uint32_t        threshold;
        collector::Open open;
        uintptr_t       top, call, savedPc, errorJump, errorFunction;
        uint32_t        counts;    ///< nCcalls, then hookmask and allowhook
        bool            taken;     ///< on the main thread
    };
    static_assert(sizeof(Noted) <= sizeof(wxl::runtime::owners::Place) && std::is_trivially_copyable_v<Noted>);

    void NotePlace(wxl::runtime::owners::Place& place)
    {
        Noted noted{};
        if (wxl::runtime::iface::IsMainThread())
        {
            noted.taken    = true;
            noted.security = taint::Now();
            noted.made     = g_state;
            noted.open     = collector::g_open;
            if (void* const state = gs::Context())
            {
                const auto at       = reinterpret_cast<uintptr_t>(state);
                noted.state         = state;
                noted.threshold     = *collector::ThresholdOf(state);
                noted.top           = Read<uintptr_t>(at + kTop) - Read<uintptr_t>(at + kStack);
                noted.call          = Read<uintptr_t>(at + kCall) - Read<uintptr_t>(at + kBaseCall);
                noted.savedPc       = Read<uintptr_t>(at + kSavedPc);
                noted.errorJump     = Read<uintptr_t>(at + kErrorJump);
                noted.errorFunction = Read<uintptr_t>(at + kErrorFunction);
                noted.counts        = Read<uint32_t>(at + kCcalls);
            }
        }
        std::memcpy(place.words, &noted, sizeof noted);
    }

    /// `damaged`: the state could not be read or written; the security and the core's own record are all that is put back.
    void PutPlaceBack(const wxl::runtime::owners::Place& place, bool damaged)
    {
        using wxl::game::Write;
        Noted noted;
        std::memcpy(&noted, place.words, sizeof noted);
        if (!noted.taken) return;
        taint::Set(noted.security);
        // Another state was made meanwhile: nothing of the one noted is left.
        if (damaged && noted.state && noted.made == g_state) collector::g_open = noted.open;
        if (damaged || !noted.state || gs::Context() != noted.state || noted.made != g_state) return;
        const auto at = reinterpret_cast<uintptr_t>(noted.state);
        // Out of reach now and not then: a scope that stopped the collector is gone. Any other value is the collector's own.
        uint32_t* const threshold = collector::ThresholdOf(noted.state);
        if (*threshold == collector::kOutOfReach) *threshold = noted.threshold;
        collector::g_open = noted.open;
        void* const     top  = reinterpret_cast<void*>(Read<uintptr_t>(at + kStack) + noted.top);
        const uintptr_t call = Read<uintptr_t>(at + kBaseCall) + noted.call;
        Write<void*>(at + kTop, top);
        Write<uintptr_t>(at + kCall, call);
        Write<uintptr_t>(at + kBase, Read<uintptr_t>(call));
        Write<uintptr_t>(at + kSavedPc, noted.savedPc);
        Write<uint32_t>(at + kCcalls, noted.counts);
        Write<uintptr_t>(at + kErrorJump, noted.errorJump);
        Write<uintptr_t>(at + kErrorFunction, noted.errorFunction);
        // The variables that functions of the scripts share live on after the frames they were in. The copy of one an addon
        // wrote makes the code that runs that addon's (0x0085CF1C): with no scope open it does not, and the security noted
        // comes last.
        taint::Set(taint::State{ nullptr, 0, 0 });
        Native<CloseFn>(off::luaF_close)(noted.state, top);
        taint::Set(noted.security);
    }

    /// One function called aside in progress; one made from inside another has its own.
    struct AsideCall
    {
        void (*fn)(void* context);
        void* context;
    };
    AsideCall* g_aside = nullptr;

    /// What lua_pcall calls for it. A script error leaves it by a jump: no object with a destructor here.
    int __cdecl AsideTrampoline(void*)
    {
        AsideCall* const call = g_aside;
        call->fn(call->context);
        return 0;
    }

    /// Whether the value at `index` is the one kept. The reference is read only to be compared.
    int Is(uint64_t kept, void* state, int index)
    {
        const KeptFn* held = KeptOf(kept);
        if (!held || !Native<CheckStackFn>(off::lua_checkstack)(state, 1)) return 0;
        const char* const tainted = taint::Now().tainted;
        gs::RawGetI(state, gs::kRegistryIndex, held->ref);
        const int same = Native<RawEqualFn>(off::lua_rawequal)(state, index, -1) ? 1 : 0;
        gs::SetTop(state, -2);
        wxl::game::Write<const char*>(off::lua_tainted, tainted);
        return same;
    }

    /// One call of a kept function with the arguments of another call; one made from inside another has its own.
    struct ForwardCall
    {
        int ref;
        int (*push)(void* state, void* user);
        void*       user;
        void*       from;   ///< the state of the call whose arguments are passed on
        int         first, last;
        const char* kept;   ///< the taint the function was kept with; null: none
        bool        refused; ///< the arguments could not all be passed: the function was not called
    };
    ForwardCall* g_forward = nullptr;

    /// What lua_pcall calls to pass a call's arguments on. Its frame is empty, so there is room for 2000 values. A
    /// script error leaves it by a jump: no object with a destructor here.
    int __cdecl ForwardTrampoline(void* state)
    {
        ForwardCall* const call = g_forward;
        gs::RawGetI(state, gs::kRegistryIndex, call->ref);
        const int pushed = call->push(state, call->user);
        if (pushed < 0)
        {
            call->refused = true;
            return 0;
        }
        const int count = call->last >= call->first ? call->last - call->first + 1 : 0;
        // lua_Debug: only its i_ci is written and read, by the client; 100 bytes in Lua 5.1.
        uint32_t debug[64];
        // The frame of the call: the one below this function's on the same state, the running one of a coroutine.
        if (!Native<CheckStackFn>(off::lua_checkstack)(state, count + 2) ||
            (count && !Native<GetStackFn>(off::lua_getstack)(call->from, call->from == state ? 1 : 0, debug)))
        {
            call->refused = true;
            return 0;
        }
        // What the values just pushed told stays, as in a plain call; each copy then tells its own.
        const char* told = taint::Now().tainted;
        for (int i = call->first; i <= call->last; ++i)
        {
            wxl::game::Write<const char*>(off::lua_tainted, nullptr);
            if (!Native<GetLocalFn>(off::lua_getlocal)(call->from, debug, i))
            {
                call->refused = true;
                return 0;
            }
            if (call->from != state) Native<MoveFn>(off::lua_xmove)(call->from, state, 1);
            if (const char* const own = taint::Now().tainted) told = own;
        }
        wxl::game::Write<const char*>(off::lua_tainted, call->kept ? call->kept : told);
        Native<CallFn>(off::lua_call)(state, pushed + count, 0);
        return 0;
    }

    int Forward(uint64_t kept, int (*push)(void* state, void* user), void* user, void* from, int first)
    {
        collector::Settle();
        const KeptFn* held  = KeptOf(kept);
        void* const   state = gs::Context();
        if (!held || !state || !from || first < 1) return 0;
        // A coroutine of the same script context only, with room for the one value in transit.
        if (from != state && (Read<uintptr_t>(reinterpret_cast<uintptr_t>(from) + collector::kGlobalState) !=
                                  Read<uintptr_t>(reinterpret_cast<uintptr_t>(state) + collector::kGlobalState) ||
                              !Native<CheckStackFn>(off::lua_checkstack)(from, 1)))
            return 0;
        if (!Native<CheckStackFn>(off::lua_checkstack)(state, 3) || !Prepare(state)) return 0;
        const KeptFn       fn    = *held;
        const taint::State found = taint::Now();
        const int          base  = gs::ArgCount(state);
        ForwardCall        call{ fn.ref, push, user, from, first, gs::ArgCount(from), fn.taint, false };
        // The error handler and the function lua_pcall runs are only found: with no scope open their reads tell no taint.
        taint::Set(taint::State{ nullptr, 0, 0 });
        gs::RawGetI(state, gs::kRegistryIndex, Native<HandlerRefFn>(off::FrameScript_GetErrorHandlerReference)());
        gs::RawGetI(state, gs::kRegistryIndex, g_forwardTramp);
        // The values the core pushes are pushed under the taint a plain call of the function runs under.
        taint::Set(taint::State{ fn.taint ? fn.taint : found.tainted, found.expected + 1, 0 });
        ForwardCall* const outer = g_forward;
        g_forward                = &call;
        const int status         = gs::PCall(state, 0, 0, base + 1);
        g_forward                = outer;
        // The function may have closed the state: the stack is then another one's.
        if (gs::Context() == state && static_cast<uint32_t>(kept >> 32) == g_state) gs::SetTop(state, base);
        taint::Set(found);
        return status == 0 && !call.refused ? 1 : 0;
    }

    // ---- a call of an added function ------------------------------------------------------------------------------

    struct Calling
    {
        script::Call* call;
        bool          refused; ///< the function did not return a result: Dispatch raises its message
    };
    Calling* g_calling = nullptr;

    /// What lua_pcall calls for an added function. A script error leaves it by a jump: no object with a destructor.
    int __cdecl Trampoline(void* state)
    {
        Calling* const c = g_calling;
        script::Run(c->call);
        // The function closed the script state: nothing of it is touched again.
        if (script::Ended(c->call)) return 0;
        if (script::OutcomeOf(c->call) != script::Outcome::Returned)
        {
            c->refused = true;
            return 0;
        }
        if (g_stepOwed)
        {
            // The function made an object, whose bytes were counted with no step run. It has returned: the step that
            // came due runs here, as at any allocation of a script function (lua_pushlstring 0x0084E300 runs it
            // before it finds the empty string, which is always there), and a finalizer's error is this call's.
            g_stepOwed = false;
            gs::PushLString(state, "", 0);
            gs::SetTop(state, -2);
        }
        return script::Results(c->call, state);
    }

    /// Every added name: the entry is the first upvalue.
    int __cdecl Dispatch(void* state)
    {
        collector::Settle();
        void* const entry = gs::ToUserData(state, kUpvalue1);
        if (!entry) return 0;
        const int          args  = gs::ArgCount(state);
        const taint::State found = taint::Now();
        if (!Prepare(state)) return 0;
        gs::RawGetI(state, gs::kRegistryIndex, g_trampoline);
        Native<IndexFn>(off::lua_insert)(state, 1);
        Calling        c{ script::Open(entry, state), false };
        Calling* const outer = g_calling;
        g_calling            = &c;
        const int status     = gs::PCall(state, args, kAllResults, 0);
        g_calling            = outer;
        taint::Set(taint::State{ taint::Now().tainted, found.expected, found.closure });
        if (script::Ended(c.call))
        {
            // The function closed the script state this call was made on: its stack is not read, and nothing is raised.
            script::End(c.call);
            return 0;
        }
        if (status != 0)
        {
            // Raised by hand in the function, or by a push of the results: the same error, raised again.
            script::End(c.call);
            return Native<StateFn>(off::lua_error)(state);
        }
        if (c.refused)
        {
            // The error is the place of the calling script and the text, as luaL_error (0x0084F280) makes it. The text
            // is the record's until it is a Lua string: both pushes and the join run with no collection step, so no
            // finalizer runs an added function that would take the record. Then the threshold is put back, the record
            // given back, and the error raised.
            {
                const char* const message = script::Message(c.call);
                collector::NoStep quiet(state);
                Native<WhereFn>(off::luaL_where)(state, 1);
                gs::PushLString(state, message, std::strlen(message));
                Native<IndexFn>(off::lua_concat)(state, 2);
            }
            script::End(c.call);
            return Native<StateFn>(off::lua_error)(state);
        }
        script::End(c.call);
        return gs::ArgCount(state);
    }

    bool Register(const char* name, void* entry)
    {
        return wxl::script::AddClosure(name, reinterpret_cast<WXL_LuaFunction>(&Dispatch), entry);
    }

    // ---- the reads of a call ------------------------------------------------------------------------------------

    int         Top(void* state) { return gs::ArgCount(state); }
    int         Type(void* state, int index) { return gs::Type(state, index); }
    double      Number(void* state, int index) { return gs::ToNumber(state, index); }
    int         Boolean(void* state, int index) { return gs::ToBoolean(state, index) ? 1 : 0; }
    const char* Text(void* state, int index, size_t* size)
    {
        return Native<off::lua_tolstringFn>(off::lua_tolstring)(state, index, size);
    }
    int  Secure(void*) { return taint::Now().tainted == nullptr ? 1 : 0; }
    int  Room(void* state, int extra) { return Native<CheckStackFn>(off::lua_checkstack)(state, extra); }
    void PushNil(void* state) { gs::PushNil(state); }
    void PushBoolean(void* state, int value) { gs::PushBoolean(state, value != 0); }
    void PushNumber(void* state, double value) { gs::PushNumber(state, value); }
    void PushText(void* state, const char* bytes, size_t size) { gs::PushLString(state, bytes, size); }

    /// A global read raw, for its text. lua_tainted is left as the read left it: the script that called is then running
    /// as if it had read the value itself.
    const char* Global(void*, const char* name, size_t nameSize, size_t* size)
    {
        void* const state = gs::Context();
        if (!state || !Native<CheckStackFn>(off::lua_checkstack)(state, 1)) return nullptr;
        const collector::NoStep quiet(state);
        gs::PushLString(state, name, nameSize);
        gs::RawGet(state, gs::kGlobalsIndex);
        const char* const bytes = gs::Type(state, -1) == kTypeString ? Text(state, -1, size) : nullptr;
        gs::SetTop(state, -2);
        return bytes;
    }

    int32_t RefOf(void* object) { return Read<int32_t>(reinterpret_cast<uintptr_t>(object) + kObjectRef); }

    /// The widget a table of a script is: its key 0 names an object registered now, and it is that object's table.
    uint64_t WidgetAt(void* state, int index)
    {
        const char* const tainted = taint::Now().tainted;
        gs::RawGetI(state, index, 0);
        void* const object = gs::Type(state, -1) == kTypeLightData ? gs::ToUserData(state, -1) : nullptr;
        gs::SetTop(state, -2);
        uint64_t handle = object ? HandleOf(object) : 0;
        if (handle)
        {
            gs::RawGetI(state, gs::kRegistryIndex, RefOf(object));
            if (!Native<RawEqualFn>(off::lua_rawequal)(state, index, -1)) handle = 0;
            gs::SetTop(state, -2);
        }
        wxl::game::Write<const char*>(off::lua_tainted, tainted);
        return handle;
    }

    int PushWidget(void* state, uint64_t widget)
    {
        void* const object = ObjectOf(widget);
        if (!object) return 0;
        gs::RawGetI(state, gs::kRegistryIndex, RefOf(object));
        return 1;
    }

    // ---- the reads of a widget ----------------------------------------------------------------------------------

    template <class Fn>
    Fn VirtualOf(void* object, Virtual slot)
    {
        return reinterpret_cast<Fn>((*static_cast<void***>(object))[slot]);
    }

    template <class T>
    T Field(void* object, uintptr_t offset) { return Read<T>(reinterpret_cast<uintptr_t>(object) + offset); }

    bool Is(void* object, uintptr_t typeGlobal)
    {
        return VirtualOf<IsATypeFn>(object, kIsAType)(object, gs::ClassTypeId(typeGlobal)) != 0;
    }

    /// The object of a handle that answers and is a CScriptObject: the others have no such virtual functions.
    void* ScriptObjectOf(uint64_t widget)
    {
        void* const object = ObjectOf(widget);
        return object && Is(object, off::CScriptObject::s_objectType) ? object : nullptr;
    }
    bool IsFrame(void* object) { return Is(object, off::CSimpleFrame::s_objectType); }
    bool IsDrawn(void* object)
    {
        return Is(object, off::CSimpleTexture::s_objectType) || Is(object, off::CSimpleFontString::s_objectType);
    }

    int WidgetAlive(uint64_t widget) { return ObjectOf(widget) ? 1 : 0; }

    const char* WidgetType(uint64_t widget)
    {
        void* const object = ScriptObjectOf(widget);
        return object ? VirtualOf<NameFn>(object, kGetTypeName)(object) : nullptr;
    }

    int WidgetIs(uint64_t widget, const char* type)
    {
        void* const object = ScriptObjectOf(widget);
        return object && VirtualOf<IsANameFn>(object, kIsAName)(object, type) ? 1 : 0;
    }

    const char* WidgetName(uint64_t widget)
    {
        void* const object = ScriptObjectOf(widget);
        return object ? VirtualOf<NameFn>(object, kGetName)(object) : nullptr;
    }

    uint64_t WidgetParent(uint64_t widget)
    {
        void* const object = ScriptObjectOf(widget);
        void* const parent = object ? VirtualOf<ParentFn>(object, kGetParent)(object) : nullptr;
        if (!parent) return 0;
        // A parent no script has seen yet gets its table as the client's GetParent gives it one.
        // The registration makes a table and a reference: no step, so no finalizer of a script, runs in it.
        if (Field<int32_t>(parent, kRegistered) == 0 && gs::Context())
        {
            const collector::NoStep quiet(gs::Context());
            Native<RegisterFn>(off::FrameScript_Object::RegisterScriptObject)(parent, nullptr);
        }
        return HandleOf(parent);
    }

    int WidgetShown(uint64_t widget)
    {
        void* const object = ScriptObjectOf(widget);
        if (!object) return 0;
        if (IsFrame(object)) return Field<int32_t>(object, kFrameShown) != 0;
        return IsDrawn(object) && (Field<uint32_t>(object, kRegionFlags) & kRegionShown) ? 1 : 0;
    }

    int WidgetVisible(uint64_t widget)
    {
        void* const object = ScriptObjectOf(widget);
        if (!object) return 0;
        if (IsFrame(object)) return Field<int32_t>(object, kFrameVisible) != 0;
        return IsDrawn(object) && (Field<uint32_t>(object, kRegionFlags) & kRegionVisible) ? 1 : 0;
    }

    int WidgetRect(uint64_t widget, float* left, float* bottom, float* width, float* height)
    {
        void* object = ScriptObjectOf(widget);
        if (!object || !Is(object, off::CScriptRegion::s_objectType)) return 0;
        void* const layout = reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(object) + kLayout);
        if (Native<PendingFn>(off::CLayoutFrame::IsResizePending)(layout))
        {
            // The resize may run scripts, which may end any widget: this one is asked again.
            Native<ResizeFn>(off::CLayoutFrame::Resize)(layout, 1);
            if (ObjectOf(widget) != object) return 0;
        }
        float rect[4] = {}; // minY, minX, maxY, maxX
        if (!Native<GetRectFn>(off::CLayoutFrame::GetRect)(layout, rect)) return 0;
        const float scale = 1.0f / Field<float>(object, kLayoutScale);
        const auto  units = [scale](float value) {
            return Native<WidthFn>(off::DDCToNDCWidth)(Native<AspectFn>(off::CoordinateGetAspectCompensation)() * 1024.0f *
                                                       scale * value);
        };
        *left   = units(rect[1]);
        *bottom = units(rect[0]);
        *width  = units(rect[3] - rect[1]);
        *height = units(rect[2] - rect[0]);
        return 1;
    }

    float WidgetScale(uint64_t widget)
    {
        void* const object = ScriptObjectOf(widget);
        return object && IsFrame(object) ? Field<float>(object, kFrameScale) : 0.0f;
    }

    float WidgetAlpha(uint64_t widget)
    {
        void* const object = ScriptObjectOf(widget);
        if (!object) return 0.0f;
        if (IsFrame(object)) return static_cast<float>(Field<uint8_t>(object, kFrameAlpha)) / 255.0f;
        if (!IsDrawn(object)) return 0.0f;
        uint32_t color = 0;
        Native<VertexColorFn>(off::CSimpleRegion::GetVertexColor)(object, &color);
        return static_cast<float>(color >> 24) / 255.0f;
    }

    const script::Host g_host = {
        &Register,    &Top,          &Type,         &Number,      &Boolean,     &Text,       &WidgetAt,    &Keep,        &Secure,
        &PushNil,     &PushBoolean,  &PushNumber,   &PushText,    &PushWidget,  &WidgetAlive, &WidgetType, &WidgetIs,    &WidgetName,
        &WidgetParent, &WidgetShown, &WidgetVisible, &WidgetRect, &WidgetScale, &WidgetAlpha, &CallKeptAsFound, &Drop,
        &TakesTables, &TypeAdd,     &ObjectCreate, &ObjectAt,    &ObjectPush,  &ObjectAlive, &ObjectHold, &ObjectRelease,
        &Is,          &Forward,     &Room,         &Global,      &CallKeptOwn,
    };

    template <class Detour, class Original>
    bool Hook(const char* name, uintptr_t address, Detour detour, Original* original)
    {
        return wxl::hook::Install(name, address, reinterpret_cast<void*>(detour), reinterpret_cast<void**>(original));
    }
}

namespace wxl::script
{
    uint64_t WidgetOf(void* object)
    {
        if (!object) return 0;
        // The registration makes a table and a reference: no step, so no finalizer of a script, runs in it.
        if (Field<int32_t>(object, kRegistered) == 0 && gs::Context())
        {
            const collector::NoStep quiet(gs::Context());
            Native<RegisterFn>(off::FrameScript_Object::RegisterScriptObject)(object, nullptr);
        }
        return HandleOf(object);
    }

    void* ObjectOfWidget(uint64_t widget) { return ObjectOf(widget); }

    bool PushWidgetTable(void* state, uint64_t widget) { return PushWidget(state, widget) != 0; }

    uint64_t WidgetAtIndex(void* state, int index) { return gs::Type(state, index) == gs::kTypeTable ? WidgetAt(state, index) : 0; }

    void OnObjectGone(void (*gone)(void* object)) { g_objectGone = gone; }
    void OnStateEnded(void (*ended)()) { g_stateEnded = ended; }

    bool RunAside(void (*fn)(void* context), void* context, char* error, size_t size)
    {
        collector::Settle();
        void* const        state = gs::Context();
        const taint::State found = taint::Now();
        if (!state || !Native<CheckStackFn>(off::lua_checkstack)(state, 1) || !Prepare(state))
        {
            taint::Set(taint::State{ nullptr, found.expected + 1, 0 });
            fn(context);
            taint::Set(found);
            return true;
        }
        const uint32_t made = g_state;
        const int      base = gs::ArgCount(state);
        // One scope open, as in any function of the client: what the code reads of an addon by hand tells its taint, so
        // nothing an addon wrote is run as the client's own from here.
        taint::Set(taint::State{ nullptr, found.expected + 1, 0 });
        gs::RawGetI(state, gs::kRegistryIndex, g_asideTramp);
        collector::Stopped quiet(state);
        AsideCall          call{ fn, context };
        AsideCall* const   outer  = g_aside;
        g_aside                   = &call;
        const int          status = gs::PCall(state, 0, 0, 0);
        g_aside                   = outer;
        const bool alive          = gs::Context() == state && made == g_state;
        if (status != 0 && size)
        {
            const char* const text = alive && gs::Type(state, -1) == kTypeString ? gs::ToString(state, -1) : nullptr;
            std::snprintf(error, size, "%s", text ? text : "?");
        }
        if (alive) gs::SetTop(state, base);
        quiet.End(alive);
        taint::Set(found);
        return status == 0;
    }

    bool InstallScriptSeams()
    {
        static_assert(off::FrameScript_Object::RegisterScriptObject == 0x00819880 &&
                      off::FrameScript_Object::UnregisterScriptObject == 0x008199C0 &&
                      off::FrameScript_Object::dtor == 0x00819850 && off::FrameScript_Object::dtor_819E50 == 0x00819E50 &&
                      off::FrameScript_Destroy == 0x0081A9A0 && off::lua_error == 0x0084EF30 && off::lua_call == 0x0084EBF0);
        const bool allowed = AllowCallback(reinterpret_cast<WXL_LuaFunction>(&Dispatch)) &&
                             AllowCallback(reinterpret_cast<WXL_LuaFunction>(&Trampoline)) &&
                             AllowCallback(reinterpret_cast<WXL_LuaFunction>(&KeptTrampoline)) &&
                             AllowCallback(reinterpret_cast<WXL_LuaFunction>(&ForwardTrampoline)) &&
                             AllowCallback(reinterpret_cast<WXL_LuaFunction>(&Collected)) &&
                             AllowCallback(reinterpret_cast<WXL_LuaFunction>(&CreateTrampoline)) &&
                             AllowCallback(reinterpret_cast<WXL_LuaFunction>(&AsideTrampoline));
        const bool hooked =
            allowed &&
            Hook("FrameScript_Object::RegisterScriptObject", off::FrameScript_Object::RegisterScriptObject, &RegisterDetour,
                 &g_origRegister) &&
            Hook("FrameScript_Object::UnregisterScriptObject", off::FrameScript_Object::UnregisterScriptObject,
                 &UnregisterDetour, &g_origUnregister) &&
            Hook("FrameScript_Object::~FrameScript_Object", off::FrameScript_Object::dtor, &DestroyDetour, &g_origDestroy) &&
            Hook("FrameScript_Object::~FrameScript_Object (deleting)", off::FrameScript_Object::dtor_819E50, &DeleteDetour,
                 &g_origDelete) &&
            Hook("FrameScript_Destroy", off::FrameScript_Destroy, &CloseDetour, &g_origClose);
        if (!hooked)
        {
            WLOG_WARN("script: the script objects and the end of the script state could not be hooked (callbacks %s): no "
                      "script service",
                      allowed ? "ok" : "refused");
            return false;
        }
        wxl::runtime::script::Bind(&g_host);
        wxl::runtime::owners::SetPlace(&NotePlace, &PutPlaceBack);
        return true;
    }
}
