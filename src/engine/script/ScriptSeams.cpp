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

#include "engine/script/ScriptSeams.hpp"

#include "common/Log.hpp"
#include "engine/hook/Hook.hpp"
#include "engine/script/LuaRegistry.hpp"
#include "engine/script/Taint.hpp"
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
#include <unordered_map>
#include <vector>

namespace
{
    namespace gs     = wxl::game::script;
    namespace off    = wxl::offsets;
    namespace taint  = wxl::script::taint;
    namespace script = wxl::runtime::script;
    using wxl::game::Native;
    using wxl::game::Read;

    constexpr int kUpvalue1      = gs::kGlobalsIndex - 1;
    constexpr int kAllResults    = -1; // LUA_MULTRET
    constexpr int kTypeLightData = 2;  // LUA_TLIGHTUSERDATA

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
    using CallFn        = void(__cdecl*)(void* state, int args, int results);
    using RawEqualFn    = int(__cdecl*)(void* state, int a, int b);
    using CheckStackFn  = int(__cdecl*)(void* state, int extra);
    using HandlerRefFn  = int(__cdecl*)();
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
        Ended(object);
        g_origDestroy(object);
    }

    void* __fastcall DeleteDetour(void* object, void*, unsigned flags)
    {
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

    /// Nothing kept from the script state is called or let go again, and no handle answers.
    void ForgetState()
    {
        script::InterfaceEnded();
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
        ForgetState();
        g_origClose();
        ForgetState();
    }

    KeptFn* KeptOf(uint64_t kept)
    {
        if (static_cast<uint32_t>(kept >> 32) != g_state) return nullptr;
        const auto found = g_kept.find(static_cast<uint32_t>(kept));
        return found == g_kept.end() ? nullptr : &found->second;
    }

    uint64_t Keep(void* state, int index)
    {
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
    };
    KeptCall* g_keptCall = nullptr;

    /// What lua_pcall calls for a kept function. A script error leaves it by a jump: no object with a destructor here.
    int __cdecl KeptTrampoline(void* state)
    {
        const KeptCall* const call = g_keptCall;
        gs::RawGetI(state, gs::kRegistryIndex, call->ref);
        const int args = call->push(state, call->user);
        Native<CallFn>(off::lua_call)(state, args, 0);
        return 0;
    }

    int CallKept(uint64_t kept, int (*push)(void* state, void* user), void* user)
    {
        const KeptFn* held  = KeptOf(kept);
        void* const   state = gs::Context();
        if (!held || !state || !Native<CheckStackFn>(off::lua_checkstack)(state, 3)) return 0;
        const KeptFn       fn    = *held;
        const taint::State found = taint::Now();
        const int          base  = gs::ArgCount(state);
        // The error handler is only found here: its read does not taint the call.
        gs::RawGetI(state, gs::kRegistryIndex, Native<HandlerRefFn>(off::FrameScript_GetErrorHandlerReference)());
        taint::Set(taint::State{ fn.taint ? fn.taint : found.tainted, found.expected + 1, 0 });
        Native<off::lua_pushcclosureFn>(off::lua_pushcclosure)(state, reinterpret_cast<void*>(&KeptTrampoline), 0);
        KeptCall        call{ fn.ref, push, user };
        KeptCall* const outer = g_keptCall;
        g_keptCall            = &call;
        const int status      = gs::PCall(state, 0, 0, base + 1);
        g_keptCall            = outer;
        // The function may have closed the state: the stack is then another one's.
        if (gs::Context() == state && static_cast<uint32_t>(kept >> 32) == g_state) gs::SetTop(state, base);
        taint::Set(found);
        return status == 0 ? 1 : 0;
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
        if (script::OutcomeOf(c->call) != script::Outcome::Returned)
        {
            c->refused = true;
            return 0;
        }
        return script::Results(c->call, state);
    }

    /// Every added name: the entry is the first upvalue.
    int __cdecl Dispatch(void* state)
    {
        void* const entry = gs::ToUserData(state, kUpvalue1);
        if (!entry) return 0;
        const int          args  = gs::ArgCount(state);
        const taint::State found = taint::Now();
        Native<off::lua_pushcclosureFn>(off::lua_pushcclosure)(state, reinterpret_cast<void*>(&Trampoline), 0);
        Native<IndexFn>(off::lua_insert)(state, 1);
        Calling        c{ script::Open(entry, state), false };
        Calling* const outer = g_calling;
        g_calling            = &c;
        const int status     = gs::PCall(state, args, kAllResults, 0);
        g_calling            = outer;
        taint::Set(taint::State{ taint::Now().tainted, found.expected, found.closure });
        if (status != 0)
        {
            // Raised by hand in the function, or by a push of the results: the same error, raised again.
            script::End(c.call);
            return Native<StateFn>(off::lua_error)(state);
        }
        if (c.refused)
        {
            // The message outlives the record until the next call, and luaL_error copies it at once.
            const char* const message = script::Message(c.call);
            script::End(c.call);
            gs::Error(state, "%s", message);
            return 0;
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
    void PushNil(void* state) { gs::PushNil(state); }
    void PushBoolean(void* state, int value) { gs::PushBoolean(state, value != 0); }
    void PushNumber(void* state, double value) { gs::PushNumber(state, value); }
    void PushText(void* state, const char* bytes, size_t size) { gs::PushLString(state, bytes, size); }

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
        if (Field<int32_t>(parent, kRegistered) == 0 && gs::Context())
            Native<RegisterFn>(off::FrameScript_Object::RegisterScriptObject)(parent, nullptr);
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
        &WidgetParent, &WidgetShown, &WidgetVisible, &WidgetRect, &WidgetScale, &WidgetAlpha, &CallKept,   &Drop,
    };

    template <class Detour, class Original>
    bool Hook(const char* name, uintptr_t address, Detour detour, Original* original)
    {
        return wxl::hook::Install(name, address, reinterpret_cast<void*>(detour), reinterpret_cast<void**>(original));
    }
}

namespace wxl::script
{
    bool InstallScriptSeams()
    {
        static_assert(off::FrameScript_Object::RegisterScriptObject == 0x00819880 &&
                      off::FrameScript_Object::UnregisterScriptObject == 0x008199C0 &&
                      off::FrameScript_Object::dtor == 0x00819850 && off::FrameScript_Object::dtor_819E50 == 0x00819E50 &&
                      off::FrameScript_Destroy == 0x0081A9A0 && off::lua_error == 0x0084EF30 && off::lua_call == 0x0084EBF0);
        const bool allowed = AllowCallback(reinterpret_cast<WXL_LuaFunction>(&Dispatch)) &&
                             AllowCallback(reinterpret_cast<WXL_LuaFunction>(&Trampoline)) &&
                             AllowCallback(reinterpret_cast<WXL_LuaFunction>(&KeptTrampoline));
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
        return true;
    }
}
