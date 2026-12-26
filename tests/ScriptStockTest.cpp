// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.script service of the 32-bit core over the client's own Lua: the stock Wow.exe laid at its base, a script
// state made by its lua_newstate (0x00855370) over this test's allocator, and the core's script registry and seams
// linked in. Scripts are compiled by the client's luaL_loadbuffer (0x0084F860) and run in its lua_pcall, with the
// three taint globals set as the client sets them around an addon's code, so the taint of a value, of a closure and
// of a kept function is the client's own doing.
//
// What stands in: the script objects (a block with the client's layout of FrameScript_Object and a table of the
// virtual functions the service calls; registered by the client's own RegisterScriptObject), the hooks (a jump
// written over the client's function, its original run with the jump taken away for the call), the client's check
// of script functions (it would end the process for any function outside the client's image), and the end of the
// script state (the test closes its state where FrameScript_Destroy would). The layout frame of a region is zeroes:
// no rectangle. The client's C runtime is not started in a laid image, and its reading of a number needs it: the
// scripts here write no number, they read the globals n0 to n5 and rounds. The same for the line number in the place
// of an error: luaL_where (0x0084F210) is stood in and says "script: ", and no script raises an error of the
// interpreter's own. Skipped without a Wow.exe.

#include "StockImage.hpp"

#include "engine/hook/Hook.hpp"
#include "engine/script/LuaRegistry.hpp"
#include "engine/script/LuaValuesSeams.hpp"
#include "engine/script/ScriptSeams.hpp"
#include "engine/script/Taint.hpp"
#include "runtime/HookPoints.hpp"
#include "runtime/Owners.hpp"
#include "runtime/script/Interface.hpp"
#include "runtime/script/Script.hpp"
#include "wxl/Core.hpp"
#include "wxl/LuaValues.hpp"
#include "wxl/Script.hpp"
#include "wxl/game/Script.hpp"
#include "wxl/offsets/CScriptObject.hpp"
#include "wxl/offsets/CScriptRegion.hpp"
#include "wxl/offsets/CSimpleFrame.hpp"
#include "wxl/offsets/CSimpleTexture.hpp"
#include "wxl/offsets/FrameScript_Object.hpp"
#include "wxl/offsets/free/F.hpp"
#include "wxl/offsets/free/FrameScript.hpp"
#include "wxl/offsets/free/O.hpp"
#include "wxl/offsets/free/lua.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

// The registry loads the startup profile at the first interface load: not this test's matter.
namespace wxl::script::profiles
{
    void LoadStartupOnce() {}
}

namespace
{
    namespace stock  = wxl::stock;
    namespace gs     = wxl::game::script;
    namespace off    = wxl::offsets;
    namespace taint  = wxl::script::taint;
    namespace script = wxl::runtime::script;
    namespace owners = wxl::runtime::owners;
    using wxl::game::Native;

#define CHECK(cond) stock::Check((cond), #cond)

    // ---- the hooks: a jump over the client's function, the original run with the jump taken away ----------------
    struct Hooked
    {
        uintptr_t address = 0;
        void*     detour  = nullptr;
        void**    original = nullptr;
    };
    std::map<std::string, Hooked> g_hooks;

    void* DetourOf(const char* name) { return g_hooks[name].detour; }

    void __fastcall OrigRegister(void* object, void*, const char* name)
    {
        const Hooked& hook = g_hooks["FrameScript_Object::RegisterScriptObject"];
        stock::Unstub(hook.address);
        Native<void(__thiscall*)(void*, const char*)>(hook.address)(object, name);
        stock::Stub(hook.address, hook.detour);
    }
    void __fastcall OrigUnregister(void* object, void*, const char* name)
    {
        const Hooked& hook = g_hooks["FrameScript_Object::UnregisterScriptObject"];
        stock::Unstub(hook.address);
        Native<void(__thiscall*)(void*, const char*)>(hook.address)(object, name);
        stock::Stub(hook.address, hook.detour);
    }
    void __fastcall  OrigDestroy(void*, void*) {}
    void* __fastcall OrigDelete(void* object, void*, unsigned) { return object; }

    void* g_state   = nullptr;
    int   g_closes  = 0;
    int   g_refused = 0; ///< script functions the client's check would have ended the process for
    int   g_handled = 0; ///< script errors that went to the error handler
    int   g_handlerRef = 0;

    void* __cdecl Allocate(void*, void* block, size_t, size_t size)
    {
        if (size) return std::realloc(block, size);
        std::free(block);
        return nullptr;
    }

    /// Where the client keeps its script state: FrameScript_GetContext (0x00817DB0) is `mov eax, [s_context]; ret`.
    void** ContextCell()
    {
        const auto* code = reinterpret_cast<const uint8_t*>(off::FrameScript_GetContext);
        if (code[0] != 0xA1 || code[5] != 0xC3) return nullptr;
        void** cell;
        std::memcpy(&cell, code + 1, sizeof cell);
        return cell;
    }

    int __cdecl ErrorHandler(void*)
    {
        ++g_handled;
        return 1;
    }

    void Global(const char* name, double value)
    {
        gs::PushString(g_state, name);
        gs::PushNumber(g_state, value);
        gs::RawSet(g_state, gs::kGlobalsIndex);
    }

    void OpenState()
    {
        using NewStateFn = void*(__cdecl*)(void* allocate, void* user, int profile);
        g_state        = Native<NewStateFn>(off::lua_newstate)(reinterpret_cast<void*>(&Allocate), nullptr, 0);
        *ContextCell() = g_state;
        Native<off::lua_pushcclosureFn>(off::lua_pushcclosure)(g_state, reinterpret_cast<void*>(&ErrorHandler), 0);
        g_handlerRef = gs::Ref(g_state, gs::kRegistryIndex);
        for (int i = 0; i <= 5; ++i) Global(("n" + std::to_string(i)).c_str(), i);
    }

    /// In place of FrameScript_Destroy (0x0081A9A0): lua_close, and no state until the next one is made.
    void __cdecl OrigClose()
    {
        ++g_closes;
        Native<void(__cdecl*)(void*)>(off::lua_close)(g_state);
        g_state        = nullptr;
        *ContextCell() = nullptr;
    }

    int __cdecl HandlerRef() { return g_handlerRef; }
    /// In place of luaL_where. It can be made to run the collection steps due before it pushes, as the place of an
    /// error would if a step fell due in it.
    bool g_stepInWhere = false;
    void __cdecl Where(void* state, int)
    {
        if (g_stepInWhere)
        {
            g_stepInWhere = false;
            Native<int(__cdecl*)(void*, int, int)>(off::lua_gc)(state, 5, 0);
            g_stepInWhere = true;
        }
        gs::PushString(state, "script: ");
    }

    void __cdecl OrigValidate(const void* function)
    {
        const auto address = reinterpret_cast<uintptr_t>(function);
        if (address < stock::kBase || address >= stock::kBase + 0x00A00000) ++g_refused;
    }
    int __cdecl OrigCreateFrames(const char*, const char*, void*, void*) { return 1; }
}

namespace wxl::hook
{
    bool Install(const char* name, void* target, void* detour, void** original, int, bool)
    {
        const auto        address = reinterpret_cast<uintptr_t>(target);
        const std::string point   = name;
        g_hooks[point]            = Hooked{ address, detour, original };
        if (point == "FrameScript_Object::RegisterScriptObject") *original = reinterpret_cast<void*>(&OrigRegister);
        else if (point == "FrameScript_Object::UnregisterScriptObject") *original = reinterpret_cast<void*>(&OrigUnregister);
        else if (point == "FrameScript_Object::~FrameScript_Object") *original = reinterpret_cast<void*>(&OrigDestroy);
        else if (point == "FrameScript_Object::~FrameScript_Object (deleting)") *original = reinterpret_cast<void*>(&OrigDelete);
        else if (point == "FrameScript_Destroy") *original = reinterpret_cast<void*>(&OrigClose);
        else return false;
        // The two the client's own code calls here are written over it; the others are called by the test.
        if (point.find("egisterScriptObject") != std::string::npos) stock::Stub(address, detour);
        return true;
    }
}

namespace wxl::runtime::hookpoints
{
    int AttachByName(const char* pointName, void* detour, void** original, int)
    {
        const std::string point = pointName;
        g_hooks[point]          = Hooked{ 0, detour, original };
        if (point == "OsValidateFunctionPointer")
        {
            *original = reinterpret_cast<void*>(&OrigValidate);
            stock::Stub(off::OsValidateFunctionPointer, detour);
        }
        else if (point == "FrameXML_CreateFrames") *original = reinterpret_cast<void*>(&OrigCreateFrames);
        else return 0;
        return 1;
    }
}

namespace
{
    // ---- a script object as the client lays it out ----------------------------------------------------------------
    struct Widget
    {
        void**       vtable = nullptr;
        int32_t      registered = 0;
        int32_t      ref        = -2;
        uint8_t      rest[0x100 - 12] = {};
        const char*  name   = nullptr;
        const char*  type   = "Frame";
        Widget*      parent = nullptr;
        std::vector<uintptr_t> classes; ///< the globals of the class ids it answers to
        int          metatable = 0;

        template <class T>
        void Put(uintptr_t offset, T value) { std::memcpy(reinterpret_cast<uint8_t*>(this) + offset, &value, sizeof value); }
    };

    const char* __fastcall VName(Widget* self, void*) { return self->name; }
    int __fastcall         VMetaTable(Widget* self, void*) { return self->metatable; }
    void* __fastcall       VNone(Widget*, void*) { return nullptr; }
    char __fastcall        VIsAType(Widget* self, void*, int type)
    {
        for (const uintptr_t global : self->classes)
            if (gs::ClassTypeId(global) == type) return 1;
        return 0;
    }
    Widget* __fastcall     VParent(Widget* self, void*) { return self->parent; }
    char __fastcall        VIsAName(Widget* self, void*, const char* name) { return _stricmp(name, self->type) == 0; }
    const char* __fastcall VTypeName(Widget* self, void*) { return self->type; }

    void* g_virtuals[8] = {
        reinterpret_cast<void*>(&VNone),    reinterpret_cast<void*>(&VName),   reinterpret_cast<void*>(&VMetaTable),
        reinterpret_cast<void*>(&VNone),    reinterpret_cast<void*>(&VIsAType), reinterpret_cast<void*>(&VParent),
        reinterpret_cast<void*>(&VIsAName), reinterpret_cast<void*>(&VTypeName),
    };

    static_assert(offsetof(Widget, registered) == 4 && offsetof(Widget, ref) == 8 && offsetof(Widget, name) == 0x100);

    void Make(Widget& widget, const char* name, const char* type, std::vector<uintptr_t> classes, Widget* parent = nullptr)
    {
        widget         = Widget{};
        widget.vtable  = g_virtuals;
        widget.name    = name;
        widget.type    = type;
        widget.parent  = parent;
        widget.classes = std::move(classes);
        Native<off::lua_createtableFn>(off::lua_createtable)(g_state, 0, 0);
        widget.metatable = gs::Ref(g_state, gs::kRegistryIndex);
    }
    void Register(Widget& widget)
    {
        Native<void(__thiscall*)(void*, const char*)>(off::FrameScript_Object::RegisterScriptObject)(&widget, widget.name);
    }
    void Unregister(Widget& widget)
    {
        Native<void(__thiscall*)(void*, const char*)>(off::FrameScript_Object::UnregisterScriptObject)(&widget, widget.name);
    }

    // ---- the extension: functions over the C table --------------------------------------------------------------
    const WXL_ScriptApi* api = nullptr;
    owners::Id           g_owner = 0;
    WXL_Widget           g_widget = 0;
    WXL_KeptFunction     g_kept   = 0;
    int                  g_alive  = 0;
    std::string          g_noted;

    struct Counted
    {
        Counted() { ++g_alive; }
        ~Counted() { --g_alive; }
    };

    WXL_ScriptValue Num(double n)
    {
        WXL_ScriptValue v{};
        v.type   = 3;
        v.number = n;
        return v;
    }
    WXL_ScriptValue Str(const char* s)
    {
        WXL_ScriptValue v{};
        v.type  = 4;
        v.bytes = s;
        v.size  = static_cast<uint32_t>(std::strlen(s));
        return v;
    }
    WXL_ScriptValue Bool(bool b)
    {
        WXL_ScriptValue v{};
        v.type    = 1;
        v.boolean = b;
        return v;
    }
    WXL_ScriptValue Wid(WXL_Widget w)
    {
        WXL_ScriptValue v{};
        v.type   = WXL_SCRIPT_WIDGET;
        v.handle = w;
        return v;
    }

    void __cdecl XDouble(WXL_ScriptCall* call)
    {
        const WXL_ScriptValue v = Num(api->Number(call, 1) * 2);
        api->Return(call, &v, 1);
    }
    void __cdecl XReplaced(WXL_ScriptCall* call)
    {
        const WXL_ScriptValue v = Str("replaced");
        api->Return(call, &v, 1);
    }
    void __cdecl XNothing(WXL_ScriptCall*) {}
    void __cdecl XFail(WXL_ScriptCall* call)
    {
        const Counted     counted;
        const std::string text = "refused with " + std::to_string(g_alive) + " alive";
        api->Fail(call, text.c_str());
    }
    /// No object with a destructor: the script error is a jump out of it.
    void __cdecl XRaise(WXL_ScriptCall* call) { gs::Error(api->State(call), "%s", "raised by hand"); }
    void __cdecl XFault(WXL_ScriptCall*)
    {
        volatile int* nowhere = nullptr;
        *nowhere              = 1;
    }
    void __cdecl XTypes(WXL_ScriptCall* call)
    {
        uint32_t              size = 0;
        const char*           text = api->Text(call, 1, &size);
        const WXL_ScriptValue v[]  = { Num(api->Count(call)),      Num(api->Type(call, 1)), Num(api->Number(call, 1)),
                                       Bool(api->Bool(call, 1)),   Str(text ? text : "-"),  Bool(api->Widget(call, 1) != 0),
                                       Bool(api->Secure(call) != 0) };
        api->Return(call, v, 7);
    }
    void __cdecl XWidget(WXL_ScriptCall* call)
    {
        const WXL_Widget      seen = api->Widget(call, 1);
        const WXL_ScriptValue v    = Bool(seen != 0);
        if (seen) g_widget = seen;
        api->Return(call, &v, 1);
    }
    void __cdecl XInfo(WXL_ScriptCall* call)
    {
        char name[64];
        api->WidgetName(g_widget, name, sizeof name);
        const char*           type  = api->WidgetType(g_widget);
        float                 l, b, w, h;
        const WXL_ScriptValue v[] = { Bool(api->WidgetAlive(g_widget) != 0), Str(name), Str(type ? type : "-"),
                                      Bool(api->WidgetIs(g_widget, "frame") != 0), Bool(api->WidgetShown(g_widget) != 0),
                                      Bool(api->WidgetVisible(g_widget) != 0), Num(api->WidgetScale(g_widget)),
                                      Num(api->WidgetAlpha(g_widget)), Bool(api->WidgetRect(g_widget, &l, &b, &w, &h) != 0),
                                      Wid(api->WidgetParent(g_widget)), Wid(g_widget) };
        api->Return(call, v, 11);
    }
    void __cdecl XKeep(WXL_ScriptCall* call)
    {
        g_kept                  = api->Function(call, 1);
        const WXL_ScriptValue v = Bool(api->FunctionAlive(g_kept) != 0);
        api->Return(call, &v, 1);
    }
    void __cdecl XCall(WXL_ScriptCall* call)
    {
        const Counted         counted;
        const WXL_ScriptValue args[] = { Num(1), Str("two"), Wid(g_widget) };
        const WXL_ScriptValue v[]    = { Bool(api->FunctionCall(g_kept, args, 3) != 0), Bool(api->FunctionAlive(g_kept) != 0) };
        api->Return(call, v, 2);
    }
    void __cdecl XDrop(WXL_ScriptCall*) { api->FunctionDrop(g_kept); }
    WXL_KeptFunction g_keptInner = 0;
    void __cdecl     XKeepInner(WXL_ScriptCall* call) { g_keptInner = api->Function(call, 1); }
    /// Says under which taint it runs, and what it was given.
    void __cdecl XNote(WXL_ScriptCall* call)
    {
        const char* tainted = taint::Now().tainted;
        g_noted = std::string(tainted ? tainted : "clean") + (api->Secure(call) ? "/secure/" : "/tainted/") +
                  std::to_string(api->Count(call)) + (api->Widget(call, 3) == g_widget && g_widget ? "/widget" : "");
    }

    // ---- the value kept compared, and the arguments of a call passed on ------------------------------------------
    WXL_KeptFunction g_heard = 0, g_second = 0;
    bool             g_sameTaint = true; ///< lua_tainted was the same after Function and FunctionIs as before them
    std::string      g_probed;           ///< what L_Probe saw: the taint of each argument, then the taint it ran under

    void __cdecl XHear(WXL_ScriptCall* call)
    {
        const char* const before = taint::Now().tainted;
        api->FunctionDrop(g_heard);
        g_heard = api->Function(call, 1);
        if (taint::Now().tainted != before) g_sameTaint = false;
        const WXL_ScriptValue v = Bool(api->FunctionAlive(g_heard) != 0);
        api->Return(call, &v, 1);
    }
    void __cdecl XHearSecond(WXL_ScriptCall* call) { g_second = api->Function(call, 1); }
    void __cdecl XSame(WXL_ScriptCall* call)
    {
        const char* const     before = taint::Now().tainted;
        const WXL_ScriptValue v[]    = { Bool(api->FunctionIs(g_heard, call, 1) != 0), Bool(api->FunctionIs(g_heard, call, 2) != 0),
                                         Bool(api->FunctionIs(g_heard, call, 0) != 0 || api->FunctionIs(g_heard, call, 9) != 0),
                                         Bool(api->Secure(call) != 0) };
        if (taint::Now().tainted != before) g_sameTaint = false;
        api->Return(call, v, 4);
    }
    /// X_Tell(word, ...): the function kept hears nil and what follows the word, then "again" and the same.
    void __cdecl XTell(WXL_ScriptCall* call)
    {
        const Counted         counted;
        const WXL_ScriptValue nil{}, again = Str("again");
        const bool            once  = api->FunctionForward(g_heard, &nil, 1, call, 2) != 0;
        const bool            twice = api->FunctionForward(g_heard, &again, 1, call, 2) != 0;
        uint32_t              size  = 0;
        const char*           text  = api->Text(call, 1, &size);
        const WXL_ScriptValue v[]   = { Bool(once), Bool(twice), Num(api->Count(call)), Str(text ? text : "-"),
                                        Bool(api->FunctionForward(g_heard, nullptr, 0, call, 0) != 0) };
        api->Return(call, v, 5);
    }
    /// The same arguments to three functions in a row, the one in the middle being another.
    void __cdecl XTellThree(WXL_ScriptCall* call)
    {
        const WXL_ScriptValue v[] = { Bool(api->FunctionForward(g_heard, nullptr, 0, call, 1) != 0),
                                      Bool(api->FunctionForward(g_second, nullptr, 0, call, 1) != 0),
                                      Bool(api->FunctionForward(g_heard, nullptr, 0, call, 1) != 0) };
        api->Return(call, v, 3);
    }
    void __cdecl XPass(WXL_ScriptCall* call) { api->FunctionForward(g_heard, nullptr, 0, call, 1); }
    /// As code of the client's own that holds values an addon made: lua_tainted is cleared before the arguments are
    /// passed on, and must be clear again afterwards.
    void __cdecl XTellClean(WXL_ScriptCall* call)
    {
        const taint::State found = taint::Now();
        taint::Set(taint::State{ nullptr, found.expected, 0 });
        const bool            passed = api->FunctionForward(g_heard, nullptr, 0, call, 2) != 0;
        const WXL_ScriptValue v[]    = { Bool(passed), Bool(taint::Now().tainted == nullptr) };
        taint::Set(found);
        api->Return(call, v, 2);
    }
    /// The interface ends under the call, as the registry hears it; the script state itself is left open.
    void __cdecl XEnd(WXL_ScriptCall* call)
    {
        const bool            passed = api->FunctionForward(g_heard, nullptr, 0, call, 1) != 0;
        uint32_t              size   = 7;
        const WXL_ScriptValue v      = Str("dropped");
        g_noted = std::string(passed ? "passed" : "refused") + "/" + std::to_string(api->Count(call)) + "/" +
                  std::to_string(api->Type(call, 1)) + "/" + (api->Text(call, 1, &size) ? "text" : "none") + "/" +
                  std::to_string(api->FunctionForward(g_heard, nullptr, 0, call, 1)) + std::to_string(api->FunctionIs(g_heard, call, 1)) +
                  std::to_string(api->Function(call, 1));
        api->Return(call, &v, 1);
        api->Fail(call, "not raised");
    }
    void __cdecl XEnded(WXL_ScriptCall*) { script::InterfaceEnded(); }
    /// X_Many(count, how): `count` values to the function kept by a plain call (0), after no argument passed on (1),
    /// or as the results (2).
    void __cdecl XMany(WXL_ScriptCall* call)
    {
        const int                    count = static_cast<int>(api->Number(call, 1)), how = static_cast<int>(api->Number(call, 2));
        std::vector<WXL_ScriptValue> values(static_cast<size_t>(count), Num(2));
        if (how == 2)
        {
            api->Return(call, values.data(), static_cast<uint32_t>(count));
            return;
        }
        const WXL_ScriptValue v = Num(how == 1 ? api->FunctionForward(g_heard, values.data(), static_cast<uint32_t>(count), call, 3)
                                               : api->FunctionCall(g_heard, values.data(), static_cast<uint32_t>(count)));
        api->Return(call, &v, 1);
    }
    /// A call kept by its function and used from another one, reached through the kept function it called.
    WXL_ScriptCall* g_outer = nullptr;
    std::string     g_inner;
    void __cdecl XOuter(WXL_ScriptCall* call)
    {
        g_outer = call;
        api->FunctionCall(g_heard, nullptr, 0);
        g_outer                 = nullptr;
        const WXL_ScriptValue v = Num(api->Count(call));
        api->Return(call, &v, 1);
    }
    void __cdecl XInner(WXL_ScriptCall*)
    {
        uint32_t              size  = 0;
        const WXL_ScriptValue wrong = Str("wrong");
        g_inner = std::to_string(api->Count(g_outer)) + "/" + std::to_string(api->Type(g_outer, 1)) + "/" +
                  (api->Text(g_outer, 1, &size) ? "text" : "none") + "/" + std::to_string(api->FunctionIs(g_second, g_outer, 1)) +
                  std::to_string(api->FunctionForward(g_second, nullptr, 0, g_outer, 1)) + std::to_string(api->Function(g_outer, 1)) +
                  (api->State(g_outer) ? "/state" : "/none");
        api->Return(g_outer, &wrong, 1);
        api->Fail(g_outer, "wrong");
    }
    // ---- tables, and the text of a global -----------------------------------------------------------------------
    WXL_ScriptValue Tab(const WXL_LuaValue* list, uint32_t count)
    {
        WXL_ScriptValue v{};
        v.type  = WXL_SCRIPT_TABLE;
        v.bytes = reinterpret_cast<const char*>(list);
        v.size  = count;
        return v;
    }
    WXL_ScriptValue Tab(const wxl::LuaList& list) { return Tab(list.Data(), list.Size()); }
    WXL_LuaValue Entry(int type, uint32_t pairs = 0, double number = 0)
    {
        WXL_LuaValue v{};
        v.type   = type;
        v.pairs  = pairs;
        v.number = number;
        return v;
    }
    /// {name = "a\0b", ["in"] = {4, 8, deep = {x = true}}}; the strings are the list's own.
    void Nested(wxl::LuaList& list)
    {
        list.BeginTable().Key("name").String(std::string_view("a\0b", 3)).Key("in");
        list.BeginTable().Number(4).Number(8).Key("deep").BeginTable().Key("x").Boolean(true).EndTable().EndTable().EndTable();
    }
    /// A table, a number, an empty table, an array: the lists are gone, and written over, before the function returns.
    void __cdecl XTables(WXL_ScriptCall* call)
    {
        wxl::LuaList first, empty, array;
        Nested(first);
        empty.BeginTable().EndTable();
        array.BeginTable().Number(2).String("two").Number(3).EndTable();
        std::vector<WXL_LuaValue> list(array.Data(), array.Data() + array.Size());
        char                      two[] = "two";
        for (WXL_LuaValue& v : list)
            if (v.type == 4) v.bytes = two;
        const WXL_ScriptValue v[] = { Tab(first), Num(5), Tab(empty), Tab(list.data(), static_cast<uint32_t>(list.size())) };
        api->Return(call, v, 4);
        std::memset(two, '!', 3);
        std::memset(list.data(), 0xFF, list.size() * sizeof list[0]);
    }
    /// X_Refused(n): 1, a list PushValue refuses, 3.
    void __cdecl XRefused(WXL_ScriptCall* call)
    {
        std::vector<WXL_LuaValue> list;
        switch (static_cast<int>(api->Number(call, 1)))
        {
            case 0: list = { Entry(5, 1), Entry(3, 0, 1) }; break;               // a pair cut short
            case 1: list = { Entry(5), Entry(0) }; break;                        // two values
            case 2: list = { Entry(5, 1), Entry(0), Entry(3) }; break;           // a nil key
            case 3: list = { Entry(5, 1), Entry(3, 0, std::nan("")), Entry(3) }; break;
            case 4: list = { Entry(5, 1), Entry(5), Entry(3) }; break;           // a table as a key
            default: list = { Entry(6) }; break;                                 // a function
        }
        const WXL_ScriptValue v[] = { Num(1), Tab(list.data(), static_cast<uint32_t>(list.size())), Num(3) };
        api->Return(call, v, 3);
    }
    /// X_Deep(depth): tables in tables.
    void __cdecl XDeep(WXL_ScriptCall* call)
    {
        const int    depth = static_cast<int>(api->Number(call, 1));
        wxl::LuaList list;
        for (int i = 0; i < depth; ++i) list.BeginTable();
        for (int i = 0; i < depth; ++i) list.EndTable();
        const WXL_ScriptValue v[] = { Tab(list), Bool(true) };
        api->Return(call, v, 2);
    }
    /// X_Wide(count, how): one table of `count` values (0), or `count` tables of one (1).
    void __cdecl XWide(WXL_ScriptCall* call)
    {
        const int    count = static_cast<int>(api->Number(call, 1));
        wxl::LuaList wide, one;
        wide.BeginTable();
        for (int i = 0; i < count; ++i) wide.Number(i);
        wide.EndTable();
        one.BeginTable().Number(2).EndTable();
        const std::vector<WXL_ScriptValue> values(api->Number(call, 2) ? static_cast<size_t>(count) : 1, api->Number(call, 2) ? Tab(one) : Tab(wide));
        api->Return(call, values.data(), static_cast<uint32_t>(values.size()));
    }
    /// The function kept gets a table and a number, by a call, then with the call's own arguments after them.
    void __cdecl XTableTo(WXL_ScriptCall* call)
    {
        wxl::LuaList list;
        Nested(list);
        const WXL_ScriptValue given[] = { Tab(list), Num(5) };
        const WXL_ScriptValue v[]     = { Bool(api->FunctionCall(g_heard, given, 2) != 0), Bool(api->FunctionForward(g_heard, given, 2, call, 1) != 0) };
        api->Return(call, v, 2);
    }
    /// X_Own(text), X_OwnInner(text): the function kept, the caller's security set aside, with the text, a number, the
    /// widget and a table; the lists are gone before it returns.
    template <WXL_KeptFunction* Kept>
    void __cdecl XOwn(WXL_ScriptCall* call)
    {
        const Counted counted;
        wxl::LuaList  list;
        Nested(list);
        uint32_t              size    = 0;
        const char* const     text    = api->Text(call, 1, &size);
        const WXL_ScriptValue given[] = { Str(text ? text : "-"), Num(5), Wid(g_widget), Tab(list) };
        const WXL_ScriptValue v       = Bool(api->FunctionCallOwn(*Kept, given, 4) != 0);
        api->Return(call, &v, 1);
    }
    // ---- a fault in a kept function: each extension has one, which the fault disables -----------------------------
    WXL_KeptFunction g_faulting[10] = {};
    /// Q<N>_Keep(function), Q<N>_Own(), Q<N>_Plain(): kept and called as that extension.
    template <int N>
    void AddFaulting()
    {
        const auto add = [](const char* name, WXL_ScriptFn fn) { CHECK(api->AddFunction(("Q" + std::to_string(N) + name).c_str(), fn) == WXL_OK); };
        add("_Keep", [](WXL_ScriptCall* call) { g_faulting[N] = api->Function(call, 1); });
        add("_Own", [](WXL_ScriptCall*) { api->FunctionCallOwn(g_faulting[N], nullptr, 0); });
        add("_Plain", [](WXL_ScriptCall*) { api->FunctionCall(g_faulting[N], nullptr, 0); });
    }
    /// A plain function of the script state, that no guard stands before.
    int __cdecl Crash(void*)
    {
        volatile int* nowhere = nullptr;
        return *nowhere;
    }
    uint32_t Threshold()
    {
        const auto global = *reinterpret_cast<uintptr_t*>(reinterpret_cast<uintptr_t>(g_state) + 0x14);
        return *reinterpret_cast<uint32_t*>(global + 0x40);
    }
    std::string g_thresholds; ///< what L_Stopped saw: whether the collector is stopped
    int __cdecl Stopped(void*)
    {
        g_thresholds += Threshold() == 0xFFFFFFFD ? "stopped;" : "runs;";
        return 0;
    }
    /// What the client puts back at the end of a protected call: the call that runs, the values, the jump.
    std::vector<uint32_t> Frames()
    {
        const auto word = [](uintptr_t at) { return *reinterpret_cast<uint32_t*>(reinterpret_cast<uintptr_t>(g_state) + at); };
        // The stack (0x24) and the calls (0x2C) move when they grow.
        return { word(0x0C) - word(0x24), word(0x10) - word(0x24), word(0x18) - word(0x2C), word(0x38), word(0x68), word(0x70), word(0x74) };
    }

    void __cdecl XEndTable(WXL_ScriptCall* call)
    {
        wxl::LuaList list;
        Nested(list);
        const WXL_ScriptValue v = Tab(list);
        api->Return(call, &v, 1);
        api->FunctionCall(g_heard, nullptr, 0);
        api->Return(call, &v, 1);
        g_noted = "text " + std::to_string(api->GlobalText(call, "n1", nullptr, 0, nullptr));
    }
    /// X_Text(name, capacity): what GlobalText answers, the text cut to the capacity, the whole size, whether the call
    /// is still the client's own code's.
    void __cdecl XText(WXL_ScriptCall* call)
    {
        char                  buffer[32];
        uint32_t              size = 77, ignored = 0;
        const char*           name = api->Text(call, 1, &ignored);
        std::memset(buffer, '#', sizeof buffer);
        const uint32_t        capacity = api->Count(call) > 1 ? static_cast<uint32_t>(api->Number(call, 2)) : 31;
        const int             answer   = api->GlobalText(call, name, buffer, capacity, &size);
        const bool            whole    = api->GlobalText(call, name, nullptr, 0, nullptr) == answer && buffer[capacity] == '#';
        const WXL_ScriptValue v[]      = { Num(answer), Str(capacity ? buffer : "-"), Num(size), Bool(api->Secure(call) != 0), Bool(whole) };
        api->Return(call, v, 5);
    }
    void __cdecl XTextFail(WXL_ScriptCall* call)
    {
        api->GlobalText(call, "Theirs", nullptr, 0, nullptr);
        api->Fail(call, "after the read");
    }
    void __cdecl XTextOuter(WXL_ScriptCall*)
    {
        char buffer[8] = "#";
        g_inner = std::to_string(api->GlobalText(g_outer, "Theirs", buffer, sizeof buffer, nullptr)) + buffer;
    }

    /// A plain C function of the script state: the taint each of its arguments carries, which a copy with a scope
    /// open tells (lua_pushvalue 0x0084DE50), then the taint it was entered under.
    int __cdecl Probe(void* state)
    {
        const taint::State found = taint::Now();
        const int          top   = gs::ArgCount(state);
        g_probed.clear();
        for (int i = 1; i <= top; ++i)
        {
            taint::Set(taint::State{ nullptr, 1, 0 });
            gs::PushValue(state, i);
            const char* const own = taint::Now().tainted;
            g_probed += std::string(own ? own : "clean") + ",";
        }
        gs::SetTop(state, top);
        taint::Set(found);
        g_probed += std::string("under ") + (found.tainted ? found.tainted : "clean");
        return 0;
    }

    // ---- objects: two types, an object held, its end counted ----------------------------------------------------
    WXL_ObjectType g_timer = 0, g_otherType = 0;
    WXL_Object     g_object = 0;
    int            g_ends   = 0;
    int            g_endsInScript = 0; ///< ends told while a script or a collection ran
    bool           g_inScript = false;
    void*          g_endSelf = nullptr;

    WXL_ScriptValue Obj(WXL_Object o)
    {
        WXL_ScriptValue v{};
        v.type   = WXL_SCRIPT_OBJECT;
        v.handle = o;
        return v;
    }
    void __cdecl OEnd(void* self)
    {
        ++g_ends;
        if (g_inScript) ++g_endsInScript;
        g_endSelf = self;
    }
    void __cdecl XNew(WXL_ScriptCall* call)
    {
        g_object                  = api->ObjectNew(g_timer, &g_ends);
        const WXL_ScriptValue v[] = { Obj(g_object), Obj(g_object) };
        api->Return(call, v, 2);
    }
    void __cdecl XNewOther(WXL_ScriptCall* call)
    {
        const WXL_Object      made = api->ObjectNew(g_otherType, &g_ends);
        const WXL_ScriptValue v    = Obj(made);
        api->Return(call, &v, 1);
        api->ObjectRelease(made);
    }
    void __cdecl XIs(WXL_ScriptCall* call)
    {
        const WXL_Object      seen = api->Object(call, 1, g_timer);
        const WXL_ScriptValue v[]  = { Bool(seen != 0 && seen == g_object), Bool(seen != 0), Bool(api->Object(call, 1, g_otherType) != 0),
                                       Obj(g_object) };
        api->Return(call, v, 4);
    }
    void __cdecl XLet(WXL_ScriptCall*) { api->ObjectRelease(g_object); }
    void __cdecl MValue(WXL_ScriptCall* call)
    {
        const char*           tainted = taint::Now().tainted;
        const WXL_Object      self    = api->Object(call, 1, g_timer);
        const WXL_ScriptValue v[]     = { Num(api->Count(call)), Bool(self != 0 && api->ObjectSelf(self, g_timer) == &g_ends),
                                          Str(tainted ? tainted : "clean") };
        api->Return(call, v, 3);
    }
    void __cdecl MDrop(WXL_ScriptCall* call)
    {
        const Counted counted;
        api->ObjectRelease(api->Object(call, 1, g_timer));
        api->Fail(call, "dropped");
    }
    void __cdecl XAfter(WXL_ScriptCall* call)
    {
        const WXL_ScriptValue v = Str("after");
        api->Return(call, &v, 1);
    }
    // The longest names: a function's with its table and the dot, and a type's.
    const std::string g_longest     = "C_Test." + std::string(WXL_SCRIPT_MAX_NAME - 7, 'n');
    const std::string g_longestType = std::string(WXL_SCRIPT_MAX_NAME, 't');
    WXL_ObjectType    g_longType    = 0;
    void __cdecl XNewLong(WXL_ScriptCall* call)
    {
        const WXL_Object      made = api->ObjectNew(g_longType, &g_ends);
        const WXL_ScriptValue v    = Obj(made);
        api->Return(call, &v, 1);
        api->ObjectRelease(made);
    }
    int __cdecl FromLua(void* state)
    {
        gs::PushString(state, "lua");
        return 1;
    }

    void Start(void*)
    {
        int  added = 0;
        auto add   = [&added](const char* name, WXL_ScriptFn fn) {
            if (api->AddFunction(name, fn) == WXL_OK) ++added;
        };
        for (int i = 0; i < 600; ++i) add(("X_Many" + std::to_string(i)).c_str(), &XDouble);
        add("X_Many7", &XReplaced);
        add("X_Nothing", &XNothing);
        add("X_Fail", &XFail);
        add("X_Raise", &XRaise);
        add("X_Types", &XTypes);
        add("X_Widget", &XWidget);
        add("X_Info", &XInfo);
        add("X_Keep", &XKeep);
        add("X_Call", &XCall);
        add("X_Drop", &XDrop);
        add("X_Note", &XNote);
        const WXL_ScriptMethod methods[] = { { "Value", &MValue }, { "Drop", &MDrop } };
        g_timer                          = api->ObjectType("timer", methods, 2, &OEnd);
        g_otherType                      = api->ObjectType("other", methods, 1, &OEnd);
        const WXL_ScriptMethod twice[]   = { { "Value", &MValue }, { "Value", &MDrop } };
        CHECK(g_timer && g_otherType && g_timer != g_otherType && !api->ObjectType("timer", methods, 2, &OEnd) &&
              !api->ObjectType("twice", twice, 2, &OEnd) && !api->ObjectType("", methods, 1, &OEnd));
        add("X_New", &XNew);
        add("X_NewOther", &XNewOther);
        add("X_Is", &XIs);
        add("X_Let", &XLet);
        // A function in a table: the table absent, the table present, a global that is no table.
        add("C_Test.After", &XAfter);
        add("Present.After", &XAfter);
        add("NotTable.After", &XAfter);
        CHECK(api->AddFunction("A.B.C", &XAfter) == WXL_E_INVALID_ARGUMENT && api->AddFunction(".B", &XAfter) == WXL_E_INVALID_ARGUMENT &&
              api->AddFunction("A.", &XAfter) == WXL_E_INVALID_ARGUMENT);
        add(g_longest.c_str(), &XAfter);
        add("X_NewLong", &XNewLong);
        CHECK(g_longest.size() == 127 && api->AddFunction((g_longest + "n").c_str(), &XAfter) == WXL_E_INVALID_ARGUMENT);
        g_longType = api->ObjectType(g_longestType.c_str(), methods, 1, &OEnd);
        CHECK(g_longType && !api->ObjectType((g_longestType + "t").c_str(), methods, 1, &OEnd));
        CHECK(added == 620 && script::Added() == 619);
    }

    // ---- scripts ------------------------------------------------------------------------------------------------
    const taint::State kClean{ nullptr, 0, 0 };

    /// Runs `code` as the client runs a script: one scope open, under `addon`'s taint when it is one's. The results
    /// printed, or "error <message>"; the taint globals are then as the script left them (LeftTaint) and set clean.
    taint::State g_left;
    std::string  Run(const std::string& code, const char* addon = nullptr)
    {
        using LoadFn = int(__cdecl*)(void* state, const char* buffer, size_t size, const char* name);
        taint::Set(taint::State{ addon, 1, 0 });
        std::string out;
        int         status = Native<LoadFn>(off::luaL_loadbuffer)(g_state, code.data(), code.size(), "=test");
        g_inScript = true;
        if (status == 0) status = gs::PCall(g_state, 0, -1, 0);
        g_inScript = false;
        if (status != 0) out = "error ";
        const int top = gs::ArgCount(g_state);
        for (int i = 1; i <= top; ++i)
        {
            if (i > 1) out += ",";
            char number[40];
            switch (gs::Type(g_state, i))
            {
                case 0: out += "nil"; break;
                case 1: out += gs::ToBoolean(g_state, i) ? "true" : "false"; break;
                case 3:
                    std::snprintf(number, sizeof number, "%g", gs::ToNumber(g_state, i));
                    out += number;
                    break;
                case 4: out += gs::ToString(g_state, i); break;
                case 5: out += "table"; break;
                default: out += "?"; break;
            }
        }
        g_left = taint::Now();
        gs::SetTop(g_state, 0);
        taint::Set(kClean);
        return out;
    }

    bool Same(const taint::State& a, const taint::State& b)
    {
        return a.tainted == b.tainted && a.expected == b.expected && a.closure == b.closure;
    }

    /// An interface load, as the registry's detour of FrameXML_CreateFrames sees it.
    void LoadInterface()
    {
        Native<off::FrameXML_CreateFramesFn>(reinterpret_cast<uintptr_t>(DetourOf("FrameXML_CreateFrames")))(
            "Interface\\FrameXML\\FrameXML.toc", nullptr, nullptr, nullptr);
    }

    /// A reload: the state closes where the client's does, another is made, the interface loads.
    void Reload()
    {
        Native<off::FrameScript_DestroyFn>(reinterpret_cast<uintptr_t>(DetourOf("FrameScript_Destroy")))();
        OpenState();
        LoadInterface();
    }

    // ---- a C++ exception out of what the SDK's C++ names give the core ------------------------------------------
    // A value of T: its constructor throws a negative number, its end throws when told to.
    int g_inThrowing = 0; ///< objects alive in the functions that throw
    struct Passing
    {
        Passing() { ++g_inThrowing; }
        ~Passing() { --g_inThrowing; }
    };
    template <int N>
    struct Bomb
    {
        bool ends = false;
        explicit Bomb(int fuse)
        {
            if (fuse < 0) throw fuse;
        }
        ~Bomb() noexcept(false)
        {
            if (ends) throw std::runtime_error("the end");
        }
    };
    template <int N>
    wxl::ScriptType<Bomb<N>> g_bombs;

    /// The functions of extension `N`, named after it: C1_Throw.
    template <int N>
    void AddThrowing()
    {
        namespace sdk            = wxl::detail;
        const std::string prefix = "C" + std::to_string(N) + "_";
        const auto        add    = [&prefix](const char* name, auto f) { CHECK(sdk::AddScriptFunction((prefix + name).c_str(), f).HasValue()); };
        g_bombs<N> = sdk::AddScriptType<Bomb<N>>((prefix + "bomb").c_str(),
                                                 wxl::ScriptMethod("Throw", [](Bomb<N>&, wxl::ScriptCall&) -> wxl::ScriptResult {
                                                     const Passing passing;
                                                     throw 7;
                                                 }));
        CHECK(bool(g_bombs<N>));
        add("One", [](wxl::ScriptCall& call) { return call.Return(1); });
        add("Nothing", [](wxl::ScriptCall& call) { return call.Return(); });
        add("Throw", [](wxl::ScriptCall& call) -> wxl::ScriptResult {
            const Passing passing;
            (void)call.Return("described before");
            throw std::runtime_error("nothing catches it");
        });
        add("New", [](wxl::ScriptCall& call) {
            const Passing passing;
            const auto    made = g_bombs<N>.New(static_cast<int>(call.Number(1)));
            made->ends         = call.Bool(2);
            return call.Return(made);
        });
        add("Raise", [](wxl::ScriptCall& call) -> wxl::ScriptResult {
            gs::Error(call.State(), "%s", "raised by hand");
            return call.Return();
        });
    }

    double Nanoseconds(const std::string& body, int rounds)
    {
        Global("rounds", rounds);
        const std::string code = "for i = n1, rounds do " + body + " end";
        double            best = 1e30;
        for (int pass = 0; pass < 5; ++pass)
        {
            const auto from = std::chrono::steady_clock::now();
            Run(code);
            const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - from).count();
            if (ns < best) best = ns;
        }
        return best / rounds;
    }
}

int main(int argc, char** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0); // what was checked is told even when a check ends the process
    const char* exe = stock::ExePath(argc, argv);
    if (!exe)
    {
        std::printf("no Wow.exe (argument or WXL_WOW_EXE): skipped\n");
        return stock::kSkipped;
    }
    std::string why;
    if (!stock::Map(exe, why))
    {
        stock::Check(false, ("Wow.exe laid at 0x00400000: " + why).c_str());
        return stock::Result();
    }
    if (!ContextCell())
    {
        stock::Check(false, "FrameScript_GetContext reads the script state from one cell");
        return stock::Result();
    }
    stock::Stub(off::FrameScript_GetErrorHandlerReference, reinterpret_cast<const void*>(&HandlerRef));
    stock::Stub(off::luaL_where, reinterpret_cast<const void*>(&Where));
    wxl::runtime::iface::MainThread();
    // The seams first: the client checks every function it runs protected (luaD_rawrunprotected 0x00855AF0), the
    // one that opens a state included, and its own check ends the process here.
    CHECK(wxl::script::InstallSeams() && wxl::script::InstallLuaValuesSeams() && wxl::script::InstallScriptSeams());
    CHECK(wxl::script::AllowCallback(&ErrorHandler));
    OpenState();
    CHECK(g_state != nullptr && gs::Context() == g_state);
    api     = script::Api();
    g_owner = owners::Add("ext");
    Native<off::lua_createtableFn>(off::lua_createtable)(g_state, 0, 0);
    gs::PushString(g_state, "Present");
    Native<void(__cdecl*)(void*, int)>(off::lua_insert)(g_state, -2);
    gs::RawSet(g_state, gs::kGlobalsIndex);
    Global("NotTable", 5);
    CHECK(owners::Call(g_owner, "start", &Start, nullptr));
    LoadInterface();
    // A function in a table that was absent, in one that was there, and a global that is no table, left alone.
    CHECK(Run("return C_Test.After(), Present.After(), NotTable") == "after,after,5");
    CHECK(Run("return " + g_longest + "()") == "after");
    // A name of wxl.lua keeps the limit of its header.
    CHECK(wxl::script::AddFunction(std::string(63, 'L').c_str(), &FromLua) && Run("return " + std::string(63, 'L') + "()") == "lua");
    CHECK(!wxl::script::AddFunction(std::string(64, 'L').c_str(), &FromLua) && Run("return " + std::string(64, 'L')) == "nil");

    // ---- functions: 600 of one C function, one replaced, a description raised, wrong types -----------------------
    CHECK(Run("return X_Many0(n4), X_Many599(n5), X_Many7(n4)") == "8,10,replaced");
    CHECK(Run("return X_Nothing()") == "" && g_refused == 0);
    CHECK(Run("return X_Fail()") == "error script: refused with 1 alive" && g_alive == 0);
    CHECK(Run("return X_Types('3')") == "1,4,0,false,3,false,true");
    CHECK(Run("return X_Types(n3)") == "1,3,3,false,-,false,true" && Run("return X_Types()") == "0,-1,0,false,-,false,true");
    CHECK(Run("return X_Types(true)", "AnAddon") == "1,1,0,true,-,false,false");
    CHECK(g_left.tainted && std::string(g_left.tainted) == "AnAddon");
    CHECK(Run("return (function() return X_Fail() end)()") == "error script: refused with 1 alive");

    // ---- a script error raised by hand: the script gets it, the owner and the records are as before --------------
    {
        int wrong = 0;
        for (int i = 0; i < 1000; ++i)
            if (Run("return X_Raise()") != "error script: raised by hand" || owners::Current() != owners::kCore ||
                !Same(g_left, taint::State{ nullptr, 1, 0 }))
                ++wrong;
        CHECK(wrong == 0);
        CHECK(Run("return X_Many0(n1), X_Many7()") == "2,replaced");
        // Under an addon's taint, from a function of that addon: the mark and the scopes are as found too.
        CHECK(Run("return (function() return X_Raise() end)()", "AnAddon") == "error script: raised by hand");
        CHECK(owners::Current() == owners::kCore);
    }

    // ---- one name in both registries: the last one stays, also after the next load -------------------------------
    CHECK(wxl::script::AddFunction("X_Both", &FromLua) && Run("return X_Both()") == "lua");
    CHECK(owners::Run(g_owner, "take", [] { api->AddFunction("X_Both", &XReplaced); }) && Run("return X_Both()") == "replaced");
    LoadInterface();
    CHECK(Run("return X_Both()") == "replaced");
    CHECK(wxl::script::AddFunction("X_Both", &FromLua) && Run("return X_Both()") == "lua");
    LoadInterface();
    CHECK(Run("return X_Both()") == "lua" && g_refused == 0);

    // ---- widgets ---------------------------------------------------------------------------------------------------
    static Widget parent, button, texture, other;
    Make(parent, "Parent", "Frame", { off::CScriptObject::s_objectType, off::CScriptRegion::s_objectType, off::CSimpleFrame::s_objectType });
    Make(button, "Button1", "Button", { off::CScriptObject::s_objectType, off::CScriptRegion::s_objectType, off::CSimpleFrame::s_objectType }, &parent);
    Make(texture, "Texture1", "Texture", { off::CScriptObject::s_objectType, off::CScriptRegion::s_objectType, off::CSimpleTexture::s_objectType }, &button);
    Make(other, "Other", "Other", {});
    button.Put<float>(0xB8, 0.5f);
    button.Put<uint8_t>(0xBC, 255);
    button.Put<int32_t>(0xDC, 1);
    texture.Put<uint32_t>(0xCC, 0x10);
    Register(button);
    Register(texture);
    Register(other);
    CHECK(button.registered == 1 && button.ref > 0 && parent.registered == 0);
    // The object's own table, and nothing else: a number, an empty table, a table whose key 0 is another value, a
    // copy of the key 0 in another table, a light userdata of an address no object is at.
    CHECK(Run("return X_Widget(Button1)") == "true");
    const WXL_Widget first = g_widget;
    CHECK(Run("return X_Widget(n5), X_Widget({}), X_Widget({[n0] = n5}), X_Widget({[n0] = Button1[n0]}), X_Widget(nil)") ==
          "false,false,false,false,false");
    {
        Native<off::lua_createtableFn>(off::lua_createtable)(g_state, 0, 0);
        gs::PushNumber(g_state, 0);
        Native<void(__cdecl*)(void*, void*)>(off::lua_pushlightuserdata)(g_state, reinterpret_cast<void*>(uintptr_t(8)));
        gs::RawSet(g_state, -3);
        gs::PushString(g_state, "Forged");
        Native<void(__cdecl*)(void*, int)>(off::lua_insert)(g_state, -2);
        gs::RawSet(g_state, gs::kGlobalsIndex);
        CHECK(Run("return X_Widget(Forged)") == "false");
    }
    CHECK(g_widget == first);
    // The reads; the parent gets its table as the client's GetParent gives it one, and comes back as that table.
    CHECK(Run("local a, n, t, f, s, v, sc, al, r, p, w = X_Info() return a, n, t, f, s, v, sc, al, r, X_Widget(p), w == Button1") ==
          "true,Button1,Button,false,true,false,0.5,1,false,true,true");
    CHECK(parent.registered == 1 && Run("local a, n, t = X_Info() return a, n, t") == "true,Parent,Frame");
    CHECK(Run("X_Widget(Texture1) local a, n, t, f, s, v, sc, al, r, p = X_Info() return a, n, t, s, v, sc, r, p == Button1") ==
          "true,Texture1,Texture,true,false,0,false,true");
    // An object that is not a CScriptObject: alive, and no read of the virtual functions it does not have.
    CHECK(Run("X_Widget(Other) local a, n, t, f, s, v, sc, al, r, p = X_Info() return a, n, t, s, p") == "true,,-,false,nil");
    // A read of a widget an addon holds does not taint the caller beyond the addon's own code.
    CHECK(Run("return X_Widget(Button1)", "AnAddon") == "true" && g_left.tainted && std::string(g_left.tainted) == "AnAddon");
    // Destroyed, then its address used again by another object: the old handle answers nothing.
    const WXL_Widget old = g_widget;
    CHECK(old == first);
    Unregister(button);
    CHECK(button.registered == 0 && api->WidgetAlive(old) == 0 && api->WidgetType(old) == nullptr);
    CHECK(Run("local a, n = X_Info() return a, n") == "false,");
    Make(button, "Button2", "CheckButton", { off::CScriptObject::s_objectType, off::CScriptRegion::s_objectType, off::CSimpleFrame::s_objectType });
    Register(button);
    CHECK(api->WidgetAlive(old) == 0 && Run("local a, n = X_Info() return a, n") == "false,");
    CHECK(Run("return X_Widget(Button2)") == "true" && g_widget != old && Run("local a, n, t = X_Info() return a, n, t") == "true,Button2,CheckButton");
    // Ended by its destructor alone, without the last UnregisterScriptObject.
    const WXL_Widget byDestructor = g_widget;
    Native<void(__thiscall*)(void*)>(reinterpret_cast<uintptr_t>(DetourOf("FrameScript_Object::~FrameScript_Object")))(&button);
    CHECK(api->WidgetAlive(byDestructor) == 0 && Run("return X_Widget(Button2)") == "false");
    Run("X_Widget(Texture1)");
    const WXL_Widget textureHandle = g_widget;

    // ---- kept functions, each with its security ------------------------------------------------------------------
    // What an addon wrote, called from clean code: it runs as the addon's, and the taint is back.
    CHECK(Run("return X_Keep(function(...) X_Note(...) end)", "Addon") == "true");
    CHECK(Run("return X_Call()") == "true,true" && g_noted == "Addon/tainted/3/widget" && Same(g_left, taint::State{ nullptr, 1, 0 }));
    {
        // From outside any script and any call of the core's: the taint globals exactly as found.
        const WXL_ScriptValue args[] = { Str("frame") };
        g_noted.clear();
        taint::Set(kClean);
        CHECK(api->FunctionCall(g_kept, args, 1) == 1 && g_noted == "Addon/tainted/1" && Same(taint::Now(), kClean));
        CHECK(gs::ArgCount(g_state) == 0);
    }
    // A clean function kept from clean code: the taint in place at the call stays, an addon's or none.
    CHECK(Run("return X_Keep(function(...) X_Note(...) end)") == "true");
    CHECK(Run("return X_Call()", "Other") == "true,true" && g_noted == "Other/tainted/3/widget" && g_left.tainted &&
          std::string(g_left.tainted) == "Other");
    CHECK(Run("return X_Call()") == "true,true" && g_noted == "clean/secure/3/widget");
    // A clean function an addon hands over is the addon's.
    Run("Clean = function(...) X_Note(...) end");
    CHECK(Run("return X_Keep(Clean)", "Handing") == "true");
    CHECK(Run("return X_Call()") == "true,true" && g_noted == "Handing/tainted/3/widget" && Same(g_left, taint::State{ nullptr, 1, 0 }));
    {
        g_noted.clear();
        taint::Set(kClean);
        CHECK(api->FunctionCall(g_kept, nullptr, 0) == 1 && g_noted == "Handing/tainted/0" && Same(taint::Now(), kClean));
    }
    // One that raises: the error goes to the error handler, the answer is false, the taint is back, no object lost.
    CHECK(Run("return X_Keep(function() X_Fail() end)", "Addon") == "true");
    CHECK(Run("return X_Call()", "Other") == "false,true" && g_handled == 1 && g_alive == 0 && g_left.tainted &&
          std::string(g_left.tainted) == "Other" && g_left.expected == 1 && g_left.closure == 0);
    // Kept, dropped, called; one that drops itself while it runs goes on to its end.
    CHECK(Run("X_Drop() return X_Call()") == "false,false");
    CHECK(Run("Ran = n0 return X_Keep(function() X_Drop() Ran = Ran + n1 end)") == "true");
    CHECK(Run("return X_Call()") == "true,false" && Run("return Ran, X_Call()") == "1,false,false");
    // Kept by one extension, asked by another: refused.
    CHECK(Run("return X_Keep(function() X_Note() end)") == "true");
    {
        const owners::Id another = owners::Add("another");
        int              answer  = -1;
        owners::Run(another, "ask", [&answer] { answer = api->FunctionCall(g_kept, nullptr, 0) + api->FunctionAlive(g_kept); });
        CHECK(answer == 0 && api->FunctionAlive(g_kept) == 1);
    }

    // ---- a reload: the functions are there again, the handles and the kept functions answer nothing --------------
    const WXL_KeptFunction before = g_kept;
    // An object of a script whose finalizer keeps a function while the state closes.
    Native<void*(__cdecl*)(void*, size_t)>(off::lua_newuserdata)(g_state, 4);
    Native<off::lua_createtableFn>(off::lua_createtable)(g_state, 0, 0);
    gs::PushString(g_state, "__gc");
    {
        const char code[] = "X_Keep(function() X_Note() end) X_New()";
        CHECK(Native<int(__cdecl*)(void*, const char*, size_t, const char*)>(off::luaL_loadbuffer)(g_state, code, sizeof code - 1, "=gc") == 0);
    }
    gs::RawSet(g_state, -3);
    Native<int(__cdecl*)(void*, int)>(off::lua_setmetatable)(g_state, -2);
    CHECK(gs::Ref(g_state, gs::kRegistryIndex) > 0);
    Reload();
    const WXL_KeptFunction whileClosing = g_kept;
    CHECK(whileClosing != 0 && whileClosing != before && api->FunctionAlive(whileClosing) == 0 &&
          api->FunctionCall(whileClosing, nullptr, 0) == 0);
    CHECK(g_closes == 1 && Run("return X_Many0(n4), X_Both()") == "8,lua");
    CHECK(api->WidgetAlive(textureHandle) == 0 && api->FunctionAlive(before) == 0 && api->FunctionCall(before, nullptr, 0) == 0);
    api->FunctionDrop(before);
    CHECK(Run("return X_Call()") == "false,false");
    // The same object registered in the new state is another widget.
    texture.registered = 0;
    Make(texture, "Texture1", "Texture", { off::CScriptObject::s_objectType, off::CScriptRegion::s_objectType, off::CSimpleTexture::s_objectType });
    Register(texture);
    CHECK(Run("return X_Widget(Texture1)") == "true" && g_widget != textureHandle && api->WidgetAlive(textureHandle) == 0);
    CHECK(g_refused == 0 && owners::Current() == owners::kCore && owners::Running(g_owner));

    // ---- functions in a table, and names written once per script state -------------------------------------------
    // type, pcall, getmetatable, setfenv, newproxy: the client's own base library, from here on.
    const auto openBase = [] {
        Native<int(__cdecl*)(void*)>(off::luaopen_base)(g_state);
        gs::SetTop(g_state, 0);
    };
    openBase();
    // In a new state the two globals of before are absent: both tables are made.
    CHECK(Run("return C_Test.After(), Present.After(), type(NotTable)") == "after,after,table" && Same(g_left, taint::State{ nullptr, 1, 0 }));
    CHECK(Run("return " + g_longest + "()") == "after");
    // What an addon put in place of a name, in a table or not, is still there after the load of the next addon.
    Run("C_Test.After = function() return 'hooked' end X_Nothing = function() return 'mine' end", "Addon");
    LoadInterface();
    LoadInterface();
    CHECK(Run("return C_Test.After(), X_Nothing()") == "hooked,mine");
    Reload();
    openBase();
    CHECK(Run("return C_Test.After(), X_Nothing(), Present") == "after,nil,table" && Same(g_left, taint::State{ nullptr, 1, 0 }));
    for (int i = 0; i <= 5; ++i) Global(("n" + std::to_string(i)).c_str(), i);

    // ---- objects ---------------------------------------------------------------------------------------------------
    using GcFn = int(__cdecl*)(void* state, int what, int data);
    const auto collect = [] {
        g_inScript = true;
        Native<GcFn>(off::lua_gc)(g_state, 2, 0); // LUA_GCCOLLECT
        Native<GcFn>(off::lua_gc)(g_state, 2, 0);
        g_inScript = false;
    };
    // An addon is the first to use the type: the object, its metatable and its methods carry no taint afterwards.
    CHECK(Run("A = X_New() local n, me, who = A:Value(n5) return n, me, who", "Addon") == "2,true,Addon");
    const WXL_Object byAddon = g_object;
    CHECK(Run("local is, timer, other, o = X_Is(n1) local n, me, who = o:Value() return is, timer, o == o, n, me, who") ==
          "false,false,true,1,true,clean" && Same(g_left, taint::State{ nullptr, 1, 0 }));
    CHECK(Run("local a, b = X_New() local n, me, who = a:Value() return a == b, type(a), getmetatable(a), who") ==
          "true,userdata,false,clean" && Same(g_left, taint::State{ nullptr, 1, 0 }));
    api->ObjectRelease(byAddon);
    // A method on another type, on a table, on nothing, on a plain userdata: the usage, and the extension is not entered.
    CHECK(Run("O = X_New() U = newproxy and newproxy() return type(O.Value), O.Missing") == "function,nil");
    CHECK(Run("return pcall(O.Value, X_NewOther())") == "false,script: Usage: timer:Value()");
    CHECK(Run("return pcall(O.Value, {})") == "false,script: Usage: timer:Value()" && Run("return pcall(O.Value)") == "false,script: Usage: timer:Value()");
    CHECK(Run("return pcall(O.Value, U)") == "false,script: Usage: timer:Value()" && Run("return X_Is(U)") == "false,false,false,?");
    // The longest type name, whole in the message.
    CHECK(Run("return X_NewLong():Value()") == "1,false,clean");
    CHECK(Run("return pcall(X_NewLong().Value, {})") == "false,script: Usage: " + g_longestType + ":Value()");
    CHECK(Run("return X_Is(O)") == "true,true,false,?" && Run("return X_Is(X_NewOther())") == "false,false,true,?");
    // A method is a C function: its environment cannot be changed.
    CHECK(Run("return pcall(setfenv, O.Value, {})") == "false,script: 'setfenv' cannot change environment of given object");
    // A method that lets go of its own object and fails with a destructor alive: the object lives on, the script holds it.
    CHECK(Run("return pcall(O.Drop, O)") == "false,script: dropped" && g_alive == 0 && api->ObjectAlive(g_object) == 1);
    CHECK(Run("return O:Value()") == "1,true,clean");
    // Held by a script alone it survives the collections; dropped by it, it ends once, and not inside the collection.
    const WXL_Object dropped = g_object;
    script::Frame(); // what ended with the state of before is heard here
    const int        ends    = g_ends;
    collect();
    CHECK(api->ObjectAlive(dropped) == 1 && g_ends == ends);
    Run("O = nil");
    collect();
    CHECK(api->ObjectAlive(dropped) == 0 && api->ObjectSelf(dropped, g_timer) == &g_ends && g_ends == ends && g_endsInScript == 0);
    script::Frame();
    script::Frame();
    CHECK(g_ends == ends + 5 && g_endsInScript == 0 && g_endSelf == &g_ends && api->ObjectSelf(dropped, g_timer) == nullptr);
    // Held by the extension alone it survives; the address of one that ended, used again by other userdata, is no object.
    CHECK(Run("X_New()") == "" && g_object != dropped);
    collect();
    CHECK(api->ObjectAlive(g_object) == 1 && Run("local is, timer, other, o = X_Is(n1) return o:Value()") == "1,true,clean");
    Run("X_Let()");
    collect();
    script::Frame();
    CHECK(api->ObjectAlive(g_object) == 0 && g_ends == ends + 6);
    Native<off::lua_createtableFn>(off::lua_createtable)(g_state, 0, 0);
    for (int i = 1; i <= 400; ++i)
    {
        Native<void*(__cdecl*)(void*, size_t)>(off::lua_newuserdata)(g_state, 1);
        Native<void(__cdecl*)(void*, int, int)>(off::lua_rawseti)(g_state, -2, i);
    }
    gs::PushString(g_state, "Plain");
    Native<void(__cdecl*)(void*, int)>(off::lua_insert)(g_state, -2);
    gs::RawSet(g_state, gs::kGlobalsIndex);
    Global("rounds", 400);
    CHECK(Run("local bad = n0 for i = n1, rounds do local is, timer, other = X_Is(Plain[i]) if is or timer or other or "
              "pcall(A.Value, Plain[i]) then bad = bad + n1 end end return bad") == "0");

    // ---- Lua memory: a call that does nothing, a kept function called with numbers, a method ----------------------
    {
        const auto bytes = [] {
            return Native<GcFn>(off::lua_gc)(g_state, 3, 0) * 1024 + Native<GcFn>(off::lua_gc)(g_state, 4, 0); // COUNT, COUNTB
        };
        // The same script run for 10 and for 1010 rounds: what the calls take is the difference.
        const auto perCall = [&bytes](const std::string& body) {
            Run("for i = n1, n5 do " + body + " end"); // what the first calls grow, the stack and the call records, is not theirs
            int taken[2];
            for (int pass = 0; pass < 2; ++pass)
            {
                Global("rounds", pass ? 1010 : 10);
                const int before = bytes();
                Run("for i = n1, rounds do " + body + " end");
                taken[pass] = bytes() - before;
            }
            return (taken[1] - taken[0]) / 1000.0;
        };
        Run("X_Keep(function(a, b) end) M = X_New()");
        Native<GcFn>(off::lua_gc)(g_state, 0, 0); // LUA_GCSTOP: nothing is given back while the bytes are counted
        const int before = bytes();
        for (int i = 0; i < 1000; ++i)
        {
            Native<off::lua_pushcclosureFn>(off::lua_pushcclosure)(g_state, reinterpret_cast<void*>(&ErrorHandler), 0);
            gs::SetTop(g_state, 0);
        }
        const double closure = (bytes() - before) / 1000.0;
        const double nothing = perCall("X_Nothing()"), kept = perCall("X_Call()"), method = perCall("M:Value()");
        std::printf("Lua memory per call, bytes: a function that does nothing %.1f, a kept function %.1f, a method %.1f; one C "
                    "closure, which each of the first two made at every call before, %.1f\n",
                    nothing, kept, method, closure);
        CHECK(nothing == 0 && kept == 0 && method == 0 && closure > 0);
        Native<GcFn>(off::lua_gc)(g_state, 1, 0); // LUA_GCRESTART
        Run("X_Drop() X_Let() M = nil");
    }

    // ---- a reload with objects held; one made by a finalizer while the state closes; a hold of a number of before --
    {
        CHECK(Run("H = X_New() return H:Value()") == "1,true,clean");
        const WXL_Object held = g_object;
        collect();
        script::Frame();
        const int      before  = g_ends;
        const uint32_t objects = script::Objects();
        Native<void*(__cdecl*)(void*, size_t)>(off::lua_newuserdata)(g_state, 4);
        Native<off::lua_createtableFn>(off::lua_createtable)(g_state, 0, 0);
        gs::PushString(g_state, "__gc");
        const char code[] = "X_New()";
        CHECK(Native<int(__cdecl*)(void*, const char*, size_t, const char*)>(off::luaL_loadbuffer)(g_state, code, sizeof code - 1, "=gc") == 0);
        gs::RawSet(g_state, -3);
        Native<int(__cdecl*)(void*, int)>(off::lua_setmetatable)(g_state, -2);
        CHECK(gs::Ref(g_state, gs::kRegistryIndex) > 0);
        g_inScript = true;
        Reload();
        g_inScript = false;
        const WXL_Object whileClosing = g_object;
        CHECK(objects >= 1 && whileClosing != held && api->ObjectAlive(held) == 0 && api->ObjectAlive(whileClosing) == 0 &&
              api->ObjectHold(held) == 0 && g_ends == before && api->ObjectSelf(held, g_timer) == &g_ends);
        script::Frame();
        CHECK(g_ends == before + static_cast<int>(objects) + 1 && g_endsInScript == 0 && script::Objects() == 0);
        for (int i = 0; i <= 5; ++i) Global(("n" + std::to_string(i)).c_str(), i);
        openBase();
        // The type holds across the reload: a new object, the same methods.
        CHECK(Run("local o = X_New() X_Let() return getmetatable(o), o:Value()") == "false,1,true,clean" && g_refused == 0);
        // The widget of the checks below, in this state.
        texture.registered = 0;
        Make(texture, "Texture1", "Texture", { off::CScriptObject::s_objectType, off::CScriptRegion::s_objectType, off::CSimpleTexture::s_objectType });
        Register(texture);
    }

    // ---- the cost of a call, against a function of wxl.lua -------------------------------------------------------
    {
        wxl::script::AddFunction("L_Nothing", [](void*) -> int { return 0; });
        wxl::script::AddFunction("L_Widget", [](void* state) -> int {
            gs::RawGetI(state, 1, 0);
            void* const object = gs::ToUserData(state, -1);
            gs::PushNumber(state, object ? 1 : 0);
            return 1;
        });
        owners::Run(g_owner, "cost", [] {
            api->AddFunction("X_WidgetNumber", [](WXL_ScriptCall* call) {
                const WXL_ScriptValue v = Num(api->WidgetAlive(api->Widget(call, 1)));
                api->Return(call, &v, 1);
            });
        });
        const int rounds = 200000;
        std::printf("cost per call, ns: empty loop %.0f; nothing: wxl.lua %.0f, wxl.script %.0f; a widget to a number: wxl.lua %.0f, "
                    "wxl.script %.0f\n",
                    Nanoseconds("", rounds), Nanoseconds("L_Nothing()", rounds), Nanoseconds("X_Nothing()", rounds),
                    Nanoseconds("L_Widget(Texture1)", rounds), Nanoseconds("X_WidgetNumber(Texture1)", rounds));
        CHECK(Run("return X_WidgetNumber(Texture1), L_Widget(Texture1)") == "1,1");
        Run("M = X_New()");
        std::printf("cost, ns: a method call %.0f; an object made, let go and collected %.0f\n", Nanoseconds("M:Value()", rounds),
                    Nanoseconds("X_New() X_Let()", rounds));
        // The collector kept up with that loop, without a full collection: a million objects were made.
        const int kilobytes = Native<GcFn>(off::lua_gc)(g_state, 3, 0); // LUA_GCCOUNT
        CHECK(kilobytes < 4096);
        collect();
        script::Frame();
        CHECK(g_endsInScript == 0 && script::Objects() <= 2 && Run("local o = X_New() X_Let() return type(o)") == "userdata");
    }

    // ---- a fault disables the extension alone ----------------------------------------------------------------------

    // ---- finalizers of an addon due while the core makes its own values ------------------------------------------
    {
        static int made = 0;
        const auto gc        = [](int what) { return Native<GcFn>(off::lua_gc)(g_state, what, 0); };
        const auto threshold = [] {
            // lua_State::l_G at 0x14, global_State::GCthreshold at 0x40 (lua_gc 0x0084ED50).
            const auto global = *reinterpret_cast<uintptr_t*>(reinterpret_cast<uintptr_t>(g_state) + 0x14);
            return *reinterpret_cast<uint32_t*>(global + 0x40);
        };
        owners::Run(g_owner, "finalizers", [] {
            api->AddFunction("X_NewC", [](WXL_ScriptCall* call) {
                const Counted         counted;
                const WXL_Object      object = api->ObjectNew(g_timer, &g_ends);
                const WXL_ScriptValue v      = Bool(object != 0);
                if (object) ++made;
                api->Return(call, &v, 1);
                if (object) api->ObjectRelease(object);
            });
            api->AddFunction("X_ParentC", [](WXL_ScriptCall* call) {
                const Counted         counted;
                const WXL_ScriptValue v = Bool(api->WidgetParent(g_widget) != 0);
                api->Return(call, &v, 1);
            });
            api->AddFunction("X_FailA", [](WXL_ScriptCall* call) { api->Fail(call, std::string(40, 'A').c_str()); });
            api->AddFunction("X_FailB", [](WXL_ScriptCall* call) { api->Fail(call, std::string(60, 'B').c_str()); });
            api->AddFunction("X_FailC", [](WXL_ScriptCall* call) { api->Fail(call, std::string(3000, 'C').c_str()); });
        });
        // A new script state in which no added function has run yet, with proxies of an addon that nothing holds,
        // brought to the phase where each collection step runs their finalizer; `body` is what it does when armed.
        const auto ready = [&gc](const std::string& body, bool fresh = true) {
            if (fresh)
            {
                Reload();
                Native<int(__cdecl*)(void*)>(off::luaopen_base)(g_state);
                gs::SetTop(g_state, 0);
            }
            gc(2);
            gc(2);
            Global("rounds", 5000);
            Run("Fin = n0 Armed = false local function fin() Fin = Fin + n1 if Armed then " + body + " end end "
                "for i = n1, rounds do local p = newproxy(true) getmetatable(p).__gc = fin end", "Addon");
            for (int i = 0; i < 1000000; ++i)
            {
                gc(1); // LUA_GCRESTART: a step is due at the next allocation
                gs::PushString(g_state, "a");
                gs::SetTop(g_state, 0);
                if (i % 4 == 0 && Run("return Fin") != "0") break;
            }
        };
        const std::string as(40, 'A'), bs(60, 'B');

        // A finalizer that raises, due at the first object of a state and of a type: it does not run while the
        // extension's function is on the stack. Its error is the call's once the function has returned, its
        // destructors run.
        ready("error('boom')");
        int before = g_alive, count = made;
        std::string out = Run("collectgarbage('restart') Armed = true local ok, why = pcall(X_NewC) Armed = false return ok, why");
        CHECK(g_alive == before && made == count + 1 && (out == "true,true" || out == "false,script: boom"));
        // And at each of a thousand more.
        Global("rounds", 1000);
        count = made;
        Run("for i = n1, rounds do collectgarbage('restart') Armed = true pcall(X_NewC) Armed = false end");
        CHECK(g_alive == before && made == count + 1000);

        {
            ready("X_Note()", false);
            Run("Armed = true", "Addon");
            g_noted = "none";
            gc(1);
            taint::Set(kClean);
            // Outside any script, with a step due each time: no finalizer runs in ObjectNew, and the collector's
            // threshold is as it was found.
            int wrong = 0;
            for (int i = 0; i < 200; ++i)
            {
                gc(1);
                const uint32_t found = threshold();
                owners::Run(g_owner, "frame", [] { api->ObjectRelease(api->ObjectNew(g_timer, &g_ends)); });
                if (g_noted != "none" || threshold() != found || !Same(taint::Now(), kClean)) ++wrong;
            }
            CHECK(wrong == 0);
            // The same steps run at the next allocations of a script, here stock pushes.
            for (int i = 0; i < 100000 && g_noted == "none"; ++i)
            {
                gc(1);
                gs::PushString(g_state, "a stock push");
                gs::SetTop(g_state, 0);
            }
            CHECK(g_noted != "none");
            taint::Set(kClean);

            // Steps due in a function called with the caller's security set aside, which makes values of its own: none
            // runs before it returns, and the threshold is as it was found. In a plain call they do run.
            ready("X_Note()", false);
            Run("X_Keep(function() for i = n1, rounds do local t = {} end end)");
            const auto steps = [&](int (*call)(WXL_KeptFunction, const WXL_ScriptValue*, uint32_t)) {
                Run("Armed = true", "Addon");
                g_noted = "none";
                gc(1);
                const uint32_t found = threshold();
                CHECK(call(g_kept, nullptr, 0) == 1 && Same(taint::Now(), kClean));
                return g_noted == "none" && threshold() == found;
            };
            wrong = 0;
            for (int i = 0; i < 20; ++i)
                if (!steps(api->FunctionCallOwn)) ++wrong;
            CHECK(wrong == 0);
            CHECK(!steps(api->FunctionCall) && g_noted != "none");
            // After an error too; a collection it asks for is run, and the threshold is then the collector's.
            Run("X_Keep(function() local t = {} X_Fail() end)");
            g_noted = "none";
            gc(1);
            {
                const uint32_t found = threshold();
                CHECK(api->FunctionCallOwn(g_kept, nullptr, 0) == 0 && threshold() == found && g_noted == "none" && Same(taint::Now(), kClean));
            }
            Run("X_Keep(function() collectgarbage() end)");
            CHECK(api->FunctionCallOwn(g_kept, nullptr, 0) == 1 && threshold() < 0x80000000u && Same(taint::Now(), kClean));
            Run("Armed = false");
        }

        // WidgetParent registers a parent no script has seen: a raising finalizer due there does not run in it.
        {
            static Widget lone, child;
            ready("error('boom')");
            Make(lone, "Lone", "Frame", { off::CScriptObject::s_objectType, off::CScriptRegion::s_objectType, off::CSimpleFrame::s_objectType });
            Make(child, "Child", "Frame", { off::CScriptObject::s_objectType, off::CScriptRegion::s_objectType, off::CSimpleFrame::s_objectType }, &lone);
            Register(child);
            CHECK(Run("return X_Widget(Child)") == "true" && lone.registered == 0);
            before = g_alive;
            out    = Run("collectgarbage('restart') Armed = true local ok, why = pcall(X_ParentC) Armed = false return ok, why");
            CHECK(g_alive == before && lone.registered == 1 && out == "true,true");
            // From outside any script, where an error would end the process.
            lone.registered = 0;
            Make(lone, "Lone", "Frame", { off::CScriptObject::s_objectType, off::CScriptRegion::s_objectType, off::CSimpleFrame::s_objectType });
            Run("Armed = true");
            gc(1);
            const uint32_t found = threshold();
            taint::Set(kClean);
            CHECK(api->WidgetParent(g_widget) != 0 && lone.registered == 1 && threshold() == found);
            Run("Armed = false");
        }

        // A finalizer that calls an added function which fails, while another call's failure is being raised: each
        // script gets its own text. The stood-in luaL_where runs the steps due, the worst a real one could do.
        ready("Seen, Why = pcall(X_FailB)");
        Run("pcall(X_FailC)");
        g_stepInWhere = true;
        out = Run("local ok, why, f0 for i = n1, rounds do f0 = Fin Armed = true ok, why = pcall(X_FailA) Armed = false "
                  "if Fin ~= f0 then break end end return ok, why, Fin ~= f0, Seen, Why");
        g_stepInWhere = false;
        CHECK(out == "false,script: " + as + ",true,false,script: " + bs);
        ready("pcall(X_FailC)");
        g_stepInWhere = true;
        out = Run("local ok, why, f0 for i = n1, rounds do f0 = Fin Armed = true ok, why = pcall(X_FailA) Armed = false "
                  "if Fin ~= f0 then break end end return ok, why, Fin ~= f0");
        g_stepInWhere = false;
        CHECK(out == "false,script: " + as + ",true");
        // Without the stand-in's steps, a Fail with a step due a thousand times: the text is always the call's.
        ready("Seen, Why = pcall(X_FailB)");
        Global("rounds", 1000);
        CHECK(Run("local bad = n0 for i = n1, rounds do collectgarbage('restart') Armed = true local ok, why = pcall(X_FailA) "
                  "Armed = false if ok or why ~= Expect then bad = bad + n1 end end return bad") != "0");
        gs::PushString(g_state, "Expect");
        gs::PushString(g_state, ("script: " + as).c_str());
        gs::RawSet(g_state, gs::kGlobalsIndex);
        CHECK(Run("local bad = n0 for i = n1, rounds do collectgarbage('restart') Armed = true local ok, why = pcall(X_FailA) "
                  "Armed = false if ok or why ~= Expect then bad = bad + n1 end end return bad") == "0");

        // A table made for a result while a finalizer calls another added function that answers one: each script gets
        // its own, whole. A finalizer that raises in the middle of it leaves nil in the table's place, and the value
        // after it keeps its own.
        owners::Run(g_owner, "tables", [] {
            api->AddFunction("X_TabA", [](WXL_ScriptCall* call) {
                const Counted counted;
                wxl::LuaList  list;
                list.BeginTable();
                for (int i = 0; i < 40; ++i) list.BeginTable().Key("who").String("first " + std::to_string(i)).EndTable();
                list.EndTable();
                const WXL_ScriptValue v[] = { Tab(list), Str("after") };
                api->Return(call, v, 2);
                // A step is due some bytes further (GCthreshold, totalbytes): past the closure of the protected call, in the table.
                char* const global = *reinterpret_cast<char**>(static_cast<char*>(g_state) + 0x14);
                *reinterpret_cast<uint32_t*>(global + 0x40) = *reinterpret_cast<uint32_t*>(global + 0x44) + 200;
            });
            api->AddFunction("X_TabB", [](WXL_ScriptCall* call) {
                wxl::LuaList list;
                list.BeginTable().Key("who").String("second").EndTable();
                const WXL_ScriptValue v[] = { Tab(list), Str("later") };
                api->Return(call, v, 2);
            });
        });
        const std::string loop = "local whole, none, raised, bad = n0, n0, n0, n0 for i = n1, rounds do collectgarbage('stop') Armed = true "
                                 "local ok, t, after = pcall(X_TabA) Armed = false "
                                 "if not ok then raised = raised + n1 elseif after ~= 'after' then bad = bad + n1 "
                                 "elseif t == nil then none = none + n1 elseif #t == some and t[some].who == 'first 39' then whole = whole + n1 "
                                 "else bad = bad + n1 end end return ";
        ready("local t, l = X_TabB() Seen = t.who .. l Times = (Times or n0) + n1");
        Global("some", 40);
        Global("rounds", 300);
        CHECK(Run(loop + "whole, none, raised, bad, Seen, Times > n5") == "300,0,0,0,secondlater,true" && g_alive == 0);
        ready("error('boom')");
        Global("some", 40);
        Global("rounds", 300);
        CHECK(Run(loop + "bad, raised, none > n5, whole + none") == "0,0,true,300" && g_alive == 0 && gs::ArgCount(g_state) == 0 && owners::Current() == owners::kCore);

        // A finalizer that makes an object, due in the first call of a state: what the core keeps in the state is
        // made once, and the object answers.
        ready("if not Got then Got = X_New() end");
        out = Run("local made for i = n1, rounds do collectgarbage('restart') Armed = true made = X_NewC() local t = {} "
                  "Armed = false if Got then break end end if not Got then return made end "
                  "local is, timer = X_Is(Got) return made, type(Got), is, timer, Got:Value()");
        CHECK(out == "true,userdata,true,true,1,true,Addon" && api->ObjectAlive(g_object) == 1);
        Run("X_Let() Got = nil");
        Reload();
        Native<int(__cdecl*)(void*)>(off::luaopen_base)(g_state);
        gs::SetTop(g_state, 0);
        texture.registered = 0;
        Make(texture, "Texture1", "Texture", { off::CScriptObject::s_objectType, off::CScriptRegion::s_objectType, off::CSimpleTexture::s_objectType });
        Register(texture);
        script::Frame();
    }
    // ---- a value that can be called, the value kept compared, the arguments of a call passed on ------------------
    {
        const taint::State clean1{ nullptr, 1, 0 };
        // Added here and not at the start: the checks of the finalizers above count on the names a new state holds.
        owners::Run(g_owner, "passing on", [] {
            const auto add = [](const char* name, WXL_ScriptFn fn) { CHECK(api->AddFunction(name, fn) == WXL_OK); };
            add("X_Hear", &XHear);
            add("X_HearSecond", &XHearSecond);
            add("X_Same", &XSame);
            add("X_Tell", &XTell);
            add("X_TellThree", &XTellThree);
            add("X_Pass", &XPass);
            add("X_TellClean", &XTellClean);
            add("X_End", &XEnd);
            add("X_Ended", &XEnded);
            add("X_Many", &XMany);
            add("X_Outer", &XOuter);
            add("X_Inner", &XInner);
        });
        const auto         gc = [](int what) { return Native<GcFn>(off::lua_gc)(g_state, what, 0); };
        Run("T = {} F = function(...) Got = select('#', ...) G1, G2, G3, G4 = ... if Got > n0 then Last = select(Got, ...) end X_Note(...) end");
        // The same function, another function, two closures of the same code, no argument there.
        CHECK(Run("return X_Hear(F), X_Same(F, function() end)") == "true,true,false,false,true" && Same(g_left, clean1));
        CHECK(Run("local function make() return function() end end local a, b = make(), make() X_Hear(a) return X_Same(a, b)") ==
              "true,false,false,true");
        // A table and a userdata that can be called, the same metatable on another, a table that cannot, a `__call`
        // that is no function; the metatable is found behind __metatable.
        CHECK(Run("local mt = {__call = function(self, ...) Got = select('#', ...) G1, G2 = ... Self = self end, __metatable = false} "
                  "Box = setmetatable({}, mt) Twin = setmetatable({}, mt) "
                  "return X_Hear({}), X_Hear(setmetatable({}, {__call = {}})), X_Hear(n1), X_Hear('text'), X_Hear(Box), X_Same(Box, Twin)") ==
              "false,false,false,false,true,true,false,false,true");
        CHECK(Run("local a, b, c = X_Tell('w', n3) return a, b, c, Got, G1, G2, Self == Box") == "true,true,2,2,again,3,true");
        CHECK(Run("P = newproxy(true) getmetatable(P).__call = function(self, a, b) Got = b end "
                  "X_Hear(P) local same, other = X_Same(P, newproxy(P)) local a, b, c, d, e = X_Tell('w', n4) return same, other, Got, a, b, c, d, e") ==
              "true,false,4,true,true,2,w,false");
        // Its `__call` gone at the call: a script error as any other, to the error handler.
        {
            const int handled = g_handled;
            CHECK(Run("getmetatable(P).__call = nil return X_Tell('w')") == "false,false,1,w,false" && g_handled == handled + 2);
        }

        // An addon's value kept, compared by the client's own code with a value of its own: still secure afterwards.
        g_sameTaint = true;
        Run("X_Hear(function() end)", "Addon");
        CHECK(Run("return X_Same(function() end, function() end)") == "false,false,false,true" && Same(g_left, clean1) && g_sameTaint);
        // The reverse: a value of the client's own code compared by an addon's: the addon's taint as it was.
        CHECK(Run("return X_Hear(F)") == "true");
        CHECK(Run("return X_Same(F, T)", "Addon") == "true,false,false,false" && g_left.tainted &&
              std::string(g_left.tainted) == "Addon" && g_sameTaint);
        // A `__call` an addon wrote into a metatable of the client's own code: the search does not taint the caller.
        Run("Mt = {}");
        Run("Mt.__call = function() end", "Addon");
        CHECK(Run("return X_Hear(setmetatable({}, Mt))") == "true" && Same(g_left, clean1) && g_sameTaint);

        // 0, 1, 20 and 1900 arguments, nil in the middle and at the end, a table that arrives as the same table; the
        // call's own arguments are as they were.
        CHECK(Run("return X_Hear(F)") == "true");
        CHECK(Run("local a, b, c, d, e = X_Tell('w') return a, b, c, d, e, Got, G1") == "true,true,1,w,false,1,again");
        CHECK(Run("X_Tell('w', n1) return Got, G1, G2") == "2,again,1");
        CHECK(Run("local a, b, c = X_Tell('w', n1, nil, T, nil) return a, b, c, Got, G1, G2, G3 == nil, G4 == T, Last == nil") ==
              "true,true,5,5,again,1,true,true,true" && g_noted == "clean/secure/5");
        {
            std::string twenty = "X_Tell('w'";
            for (int i = 0; i < 20; ++i) twenty += i == 19 ? ", n5" : ", n2";
            CHECK(Run(twenty + ") return Got, G2, Last") == "21,2,5");
        }
        Global("rounds", 1900);
        CHECK(Run("local t = {} for i = n1, rounds do t[i] = i end local a, b, c = X_Tell('w', unpack(t)) return a, b, c, Got, G2, Last") ==
              "true,true,1901,1901,1,1900" && gs::ArgCount(g_state) == 0);
        // Past the last argument: none is passed, and the function is called.
        CHECK(Run("Got = nil X_Pass() return Got") == "0");

        // Two in a row with one that raises between them: each has its answer, the error goes to the error handler,
        // the taint and the stack are as before.
        {
            const int handled = g_handled;
            Run("X_HearSecond(function() X_Fail() end)");
            CHECK(Run("Got = nil local a, b, c = X_TellThree(n1, n2) return a, b, c, Got") == "true,false,true,2" && g_handled == handled + 1 && g_alive == 0 &&
                  Same(g_left, clean1));
            CHECK(Run("return X_TellThree(n1)", "Other") == "true,false,true" && g_left.tainted && std::string(g_left.tainted) == "Other" &&
                  g_left.expected == 1 && g_left.closure == 0 && g_noted == "Other/tainted/1");
        }

        // Values an addon made in the hands of the client's own code: each copy tells its own taint to the function,
        // the copy of a clean value beside it stays clean, and the caller is as it was. The arguments are pushed
        // from here, as the client pushes those of an event: a script cannot hold both kinds.
        CHECK(wxl::script::AddFunction("L_Probe", &Probe));
        const auto mixed = [](const char* kept) {
            Run(std::string("X_Hear(L_Probe)"), kept);
            taint::Set(taint::State{ nullptr, 1, 0 });
            gs::PushString(g_state, "X_TellClean");
            gs::RawGet(g_state, gs::kGlobalsIndex);
            gs::PushString(g_state, "w");
            taint::Set(taint::State{ "Their", 0, 0 });
            gs::PushString(g_state, "theirs");
            taint::Set(taint::State{ nullptr, 1, 0 });
            gs::PushNumber(g_state, 2);
            gs::PushBoolean(g_state, true);
            g_probed.clear();
            const int         status = gs::PCall(g_state, 4, -1, 0);
            const std::string out = status == 0 && gs::ArgCount(g_state) == 2
                                        ? std::string(gs::ToBoolean(g_state, 1) ? "passed" : "refused") +
                                              (gs::ToBoolean(g_state, 2) ? ", caller clean: " : ", caller tainted: ") + g_probed
                                        : std::string("error");
            gs::SetTop(g_state, 0);
            taint::Set(kClean);
            return out;
        };
        CHECK(mixed(nullptr) == "passed, caller clean: Their,clean,clean,under Their");
        // A function kept with a taint of its own runs under it whatever the arguments tell.
        CHECK(mixed("Keeper") == "passed, caller clean: Their,clean,clean,under Keeper");

        // A call made by a coroutine: the function runs on the interface in place, with the coroutine's arguments.
        Run("X_Hear(F)");
        CHECK(Run("local co = coroutine.create(function(...) local a, b, c = X_Tell('w', n1, T, ...) return a, b, c, X_Same(F, T) end) "
                  "local ok, a, b, c, same, other = coroutine.resume(co, n4) return ok, a, b, c, same, other, Got, G2, G3 == T, G4") ==
              "true,true,true,4,true,false,4,1,true,4" && Same(g_left, clean1));
        CHECK(Run("local t = {} for i = n1, rounds do t[i] = i end local co = coroutine.create(function() return X_Tell('w', unpack(t)) end) "
                  "local ok, a, b = coroutine.resume(co) return ok, a, b, Got, Last") == "true,true,true,1901,1900");
        // Kept inside a coroutine, called from outside it.
        CHECK(Run("coroutine.resume(coroutine.create(function() X_Hear(function(...) Got = 'inner' end) end)) X_Pass() return Got") == "inner");

        // The interface ends under a call: it reads as a call without arguments, nothing more is passed on, and what
        // it describes, a result or an error, is dropped.
        Run("X_Hear(function() X_Ended() end)");
        g_noted.clear();
        CHECK(Run("return pcall(X_End, 'text', n1)") == "true" && g_noted == "passed/0/-1/none/000" && g_alive == 0);
        CHECK(api->FunctionAlive(g_heard) == 0 && Run("return X_Hear(F), X_Tell('w')") == "true,true,true,1,w,false");

        // Kept by one extension, asked by another: refused.
        {
            const owners::Id third = owners::Add("third");
            owners::Run(third, "start", [] {
                api->AddFunction("Y_Tell", [](WXL_ScriptCall* call) {
                    const WXL_ScriptValue v[] = { Bool(api->FunctionForward(g_heard, nullptr, 0, call, 1) != 0),
                                                  Bool(api->FunctionIs(g_heard, call, 1) != 0) };
                    api->Return(call, v, 2);
                });
            });
            CHECK(Run("Got = nil local passed, same = Y_Tell(F) return passed, same, Got, X_Same(F)") == "false,false,nil,true,false,false,true");
        }

        // A call that is not the innermost one reads as a call without arguments, passes nothing on, and what is
        // described on it is dropped; it answers again once the nested function has returned.
        Run("X_HearSecond(function(...) Got = select('#', ...) G1 = ... end) X_Hear(function() X_Inner('inner', 'more') end)");
        g_inner.clear();
        CHECK(Run("Got, G1 = nil, nil local a, b = X_Outer(F, n1, n2) return a, b, Got, G1") == "3,nil,nil,nil" && g_inner == "0/-1/none/000/none");

        // More values than a function the client calls is sure of (20 slots), right after full collections, which give
        // back the stack a wider call grew: the room is asked before the first push. 300 values pass; 5000 do not, and
        // then the function is not called, or the call that returned them raises.
        {
            Run("X_Hear(function(...) Got = select('#', ...) Last = select(Got, ...) end)");
            const auto wide = [&gc](const std::string& code) {
                Global("rounds", 1900);
                Run("local t = {} for i = n1, rounds do t[i] = i end X_Nothing(unpack(t))");
                for (int i = 0; i < 12; ++i) gc(2);
                return Run(code);
            };
            Global("some", 300);
            Global("most", 5000);
            CHECK(wide("Got, Last = nil, nil return X_Many(some, n0), Got, Last") == "1,300,2");
            CHECK(wide("Got, Last = nil, nil return X_Many(some, n1), Got, Last") == "1,300,2");
            CHECK(wide("return select('#', X_Many(some, n2))") == "300");
            const int handled = g_handled;
            CHECK(wide("Got = nil return X_Many(most, n0), Got") == "0,nil" && wide("Got = nil return X_Many(most, n1), Got") == "0,nil");
            CHECK(wide("return pcall(X_Many, most, n2)") == "false,script: X_Many: more values returned than the script stack takes");
            CHECK(g_handled == handled && g_alive == 0 && gs::ArgCount(g_state) == 0 && owners::Running(g_owner));
        }

        // Lua memory: 100000 calls passed on with three arguments take none.
        {
            const auto bytes = [&gc] { return gc(3) * 1024 + gc(4); }; // COUNT, COUNTB
            Run("X_Hear(function(a, b, c) end)");
            Run("for i = n1, n5 do X_Pass(n1, n2, n3) end");
            gc(0); // LUA_GCSTOP
            int taken[2];
            for (int pass = 0; pass < 2; ++pass)
            {
                Global("rounds", pass ? 100010 : 10);
                const int before = bytes();
                Run("for i = n1, rounds do X_Pass(n1, n2, n3) end");
                taken[pass] = bytes() - before;
            }
            gc(1); // LUA_GCRESTART
            std::printf("Lua memory of 100000 calls passed on with three arguments: %d bytes\n", taken[1] - taken[0]);
            CHECK(taken[1] == taken[0]);
            const double passed = Nanoseconds("X_Pass(n1, n2, n3)", 200000), alone = Nanoseconds("X_Nothing(n1, n2, n3)", 200000);
            Run("X_Keep(function(a, b, c) end)");
            std::printf("cost per call, ns: three arguments passed on to an empty function %.0f; the added function alone %.0f; "
                        "a kept function called with three values %.0f\n",
                        passed, alone, Nanoseconds("X_Call()", 200000));
            Run("X_Drop()");
        }
        Run("X_Hear(F)");
        CHECK(g_refused == 0 && owners::Current() == owners::kCore);
    }

    // ---- a table as a value, and the text of a global --------------------------------------------------------------
    {
        const taint::State clean1{ nullptr, 1, 0 };
        owners::Run(g_owner, "tables and texts", [] {
            const auto add = [](const char* name, WXL_ScriptFn fn) { CHECK(api->AddFunction(name, fn) == WXL_OK); };
            add("X_Tables", &XTables);
            add("X_Refused", &XRefused);
            add("X_Deep", &XDeep);
            add("X_Wide", &XWide);
            add("X_TableTo", &XTableTo);
            add("X_EndTable", &XEndTable);
            add("X_Text", &XText);
            add("X_TextFail", &XTextFail);
            add("X_TextOuter", &XTextOuter);
            add("X_KeepInner", &XKeepInner);
            add("X_Own", &XOwn<&g_kept>);
            add("X_OwnInner", &XOwn<&g_keptInner>);
        });
        gs::PushString(g_state, "Zero");
        gs::PushLString(g_state, "a\0b", 3);
        gs::RawSet(g_state, gs::kGlobalsIndex);
        const std::string nested = "t.name == Zero, #t['in'], t['in'][n1], t['in'][n2], t['in'].deep.x";
        CHECK(Run("local t, five, none, list, more = X_Tables() return " + nested + ", five, next(none), #list, list[n2], list[n3], more") ==
                  "true,2,4,8,true,5,nil,3,two,3,nil" &&
              Same(g_left, clean1));
        CHECK(Run("return select('#', X_Tables())") == "4" && Run("return X_Tables() == X_Tables()") == "false");
        for (int i = 0; i <= 5; ++i) CHECK(Run("return X_Refused(n" + std::to_string(i) + ")") == "1,nil,3");
        // As deep as a list may be, and one more.
        Global("some", WXL_LUA_VALUES_MAX_DEPTH);
        Global("most", WXL_LUA_VALUES_MAX_DEPTH + 1);
        CHECK(Run("local t, after = X_Deep(some) local depth = n0 while t do depth = depth + n1 t = t[n1] end return depth, after") == "64,true");
        CHECK(Run("return X_Deep(most)") == "nil,true");
        // 2000 values in one table; 300 tables from a stack that was shrunk; more than the stack takes.
        Global("some", 2000);
        CHECK(Run("local t = X_Wide(some, n0) return #t, t[some]") == "2000,1999");
        Global("rounds", 1900);
        Run("local t = {} for i = n1, rounds do t[i] = i end X_Nothing(unpack(t))");
        for (int i = 0; i < 12; ++i) Native<GcFn>(off::lua_gc)(g_state, 2, 0);
        Global("some", 300);
        CHECK(Run("local list = {X_Wide(some, n1)} return #list, list[n1][n1], list[some][n1], list[n1] == list[n2]") == "300,2,2,false");
        Global("some", 2000);
        CHECK(Run("return select('#', X_Wide(some, n1))") == "2000");
        Global("some", 5000);
        CHECK(Run("return pcall(X_Wide, some, n1)") == "false,script: X_Wide: more values returned than the script stack takes");

        // To a kept function, by a call and with arguments passed on after it.
        Run("Heard = {} X_Hear(function(...) Heard[#Heard + n1] = {...} end)");
        CHECK(Run("local a, b = X_TableTo('more', T) local t, u = Heard[n1][n1], Heard[n2][n1] return a, b, #Heard, " + nested +
                  ", Heard[n1][n2], #Heard[n1], u.name == Zero, u == t, Heard[n2][n3], Heard[n2][n4] == T") ==
              "true,true,2,true,2,4,8,true,5,2,true,false,more,true");
        // The interface ends in the function: what it returned before and after is dropped.
        Run("X_Hear(function() X_Ended() end)");
        CHECK(Run("return pcall(X_EndTable)") == "true" && g_noted == "text 0" && gs::ArgCount(g_state) == 0);

        // The taint a value carries, found from a global and the keys under it.
        const auto taintOf = [](const std::vector<const char*>& path) {
            taint::Set(kClean);
            const char* own = nullptr;
            for (size_t i = 0; i < path.size(); ++i)
            {
                gs::PushString(g_state, path[i]);
                taint::Set(taint::State{ nullptr, 1, 0 });
                gs::RawGet(g_state, i ? -2 : gs::kGlobalsIndex);
                own = taint::Now().tainted;
                taint::Set(kClean);
            }
            gs::SetTop(g_state, 0);
            return std::string(own ? own : "clean");
        };
        // The table and all it holds are the calling code's.
        Run("Made = X_Tables()");
        CHECK(taintOf({ "Made" }) == "clean" && taintOf({ "Made", "name" }) == "clean" && taintOf({ "Made", "in", "deep", "x" }) == "clean");
        Run("Made = X_Tables()", "Addon");
        CHECK(taintOf({ "Made" }) == "Addon" && taintOf({ "Made", "name" }) == "Addon" && taintOf({ "Made", "in" }) == "Addon" &&
              taintOf({ "Made", "in", "deep" }) == "Addon" && taintOf({ "Made", "in", "deep", "x" }) == "Addon");

        // ---- the text of a global: a string, an empty one, one with a zero byte, absent, other types, cut
        Run("Ours = 'there' Empty = ''");
        CHECK(Run("return X_Text('Ours')") == "1,there,5,true,true" && Same(g_left, clean1));
        CHECK(Run("return X_Text('Empty')") == "1,,0,true,true" && Run("return X_Text('Zero')") == "1,a,3,true,true");
        CHECK(Run("return X_Text('Nobody')") == "0,,0,true,true" && Run("return X_Text('n1')") == "0,,0,true,true" &&
              Run("return X_Text('T')") == "0,,0,true,true" && Same(g_left, clean1));
        CHECK(Run("return X_Text('Ours', n3)") == "1,th,5,true,true" && Run("return X_Text('Ours', n1)") == "1,,5,true,true" &&
              Run("return X_Text('Ours', n0)") == "1,-,5,true,true");
        // No metamethod, and no error of one.
        Run("setmetatable(_G, {__index = function(t, k) if k == 'Nobody' then error('asked') end end})");
        CHECK(Run("return X_Text('Nobody')") == "0,,0,true,true");
        Run("setmetatable(_G, nil)");
        // From a coroutine, and from a function whose environment is another table.
        CHECK(Run("return coroutine.resume(coroutine.create(function() return X_Text('Ours') end))") == "true,1,there,5,true,true");
        CHECK(Run("return setfenv(function() return X_Text('Ours') end, {X_Text = X_Text, Ours = 'wrong'})()") == "1,there,5,true,true");

        // ---- its security: the call ends as if the script had read the global itself
        Run("Theirs = ',' TheirNumber = n3 TheirTable = {} Gone = 'was' Gone = nil", "Addon");
        CHECK(taintOf({ "Theirs" }) == "Addon" && taintOf({ "Ours" }) == "clean");
        CHECK(Run("return X_Text('Theirs')") == "1,,,1,false,true" && g_left.tainted && std::string(g_left.tainted) == "Addon" && g_left.expected == 1 &&
              g_left.closure == 0);
        // What the client's own code does next is the addon's: a global it writes. Before the read it was its own.
        Run("Before = 'x' X_Text('Theirs') After = 'x'");
        CHECK(taintOf({ "Before" }) == "clean" && taintOf({ "After" }) == "Addon");
        Run("Before = 'x' X_Text('Ours') AfterOurs = 'x'");
        CHECK(taintOf({ "AfterOurs" }) == "clean");
        // Every kind of global, from code of the client's own, of the same addon and of another: the taint left by the
        // function is the one left by a read of the script's.
        for (const char* name : { "Ours", "Empty", "Theirs", "TheirNumber", "TheirTable", "Gone", "Nobody", "n1" })
            for (const char* caller : { static_cast<const char*>(nullptr), "Addon", "Other" })
            {
                Run(std::string("local read = ") + name, caller);
                const taint::State read = g_left;
                Run(std::string("X_Text('") + name + "')", caller);
                const bool same = Same(g_left, read);
                Run(std::string("local read = (function() return ") + name + " end)()", caller);
                const taint::State inner = g_left;
                Run(std::string("(function() X_Text('") + name + "') end)()", caller);
                if (!same || !Same(g_left, inner)) std::printf("the taint after %s, called by %s, is not a read's\n", name, caller ? caller : "clean code");
                CHECK(same && Same(g_left, inner));
            }
        // A script error after the read keeps it, and a function called from the core's own calls takes nothing out.
        CHECK(Run("local ok, why = pcall(X_TextFail) After = why return ok, why") == "false,script: after the read" && taintOf({ "After" }) == "Addon");
        Run("X_Hear(function() X_Text('Theirs') Inside = 'x' end) X_Pass() Outside = 'x'");
        CHECK(taintOf({ "Inside" }) == "Addon" && taintOf({ "Outside" }) == "clean" && Same(g_left, clean1));
        // Asked on a call that is not the innermost one: nothing is read, and nothing is told.
        Run("X_Hear(function() X_TextOuter() Inside = 'x' end)");
        CHECK(Run("return X_Outer()") == "0" && g_inner == "0" && taintOf({ "Inside" }) == "clean" && Same(g_left, clean1));
        CHECK(g_refused == 0 && owners::Current() == owners::kCore && owners::Running(g_owner) && gs::ArgCount(g_state) == 0);
        std::printf("cost per call, ns: the text of a global %.0f; a table of three tables %.0f\n",
                    Nanoseconds("X_Text('Ours')", 200000), Nanoseconds("X_Tables()", 50000));

        // ---- a kept function called with the security of the caller set aside --------------------------------------
        static Widget ours, theirs;
        for (Widget* widget : { &ours, &theirs })
            Make(*widget, widget == &ours ? "OurFrame" : "TheirFrame", "Frame",
                 { off::CScriptObject::s_objectType, off::CScriptRegion::s_objectType, off::CSimpleFrame::s_objectType });
        Register(ours);
        taint::Set(taint::State{ "Maker", 1, 0 }); // a frame an addon makes
        Register(theirs);
        taint::Set(kClean);
        Run("TheirFrame.text = 'theirs'", "Maker");
        CHECK(Run("return X_Widget(OurFrame)") == "true");
        const auto as = [](const char* addon) { return addon ? taint::State{ addon, 1, 0 } : taint::State{ nullptr, 1, 0 }; };
        const auto left = [&as](const char* addon) {
            const taint::State expected = as(addon);
            return g_left.expected == expected.expected && g_left.closure == expected.closure &&
                   std::string(g_left.tainted ? g_left.tainted : "clean") == (addon ? addon : "clean");
        };
        // Kept from the client's own code: clean whoever calls, and so is each value, the text an addon gave included.
        // The caller goes on under its own security.
        CHECK(Run("return X_Keep(L_Probe)") == "true");
        for (const char* caller : { static_cast<const char*>(nullptr), "Addon", "Other" })
        {
            const std::string code = "local a = X_Own('given') After = 'x' return a";
            g_probed.clear();
            CHECK(Run(code, caller) == "true" && g_probed == "clean,clean,clean,clean,under clean" && left(caller) &&
                  taintOf({ "After" }) == (caller ? caller : "clean"));
        }
        // A plain call beside it: the addon's.
        CHECK(Run("return X_Call()", "Addon") == "true,true" && g_probed == "Addon,Addon,Addon,under Addon" && left("Addon"));
        // What it writes is the client's own: a global, the values given, the table and what it holds.
        Run("X_Keep(function(text, number, frame, t) OwnText, OwnNumber, OwnFrame, OwnTable = text, number, frame, t OwnNew = {'x'} X_Note() end)");
        CHECK(Run("return X_Own('given')", "Addon") == "true" && g_noted == "clean/secure/0" && left("Addon"));
        for (const char* name : { "OwnText", "OwnNumber", "OwnFrame", "OwnTable", "OwnNew" }) CHECK(taintOf({ name }) == "clean");
        CHECK(taintOf({ "OwnTable", "name" }) == "clean" && taintOf({ "OwnTable", "in", "deep", "x" }) == "clean");
        CHECK(Run("local t = OwnTable return OwnText, OwnNumber, OwnFrame == OurFrame, " + nested) == "given,5,true,true,2,4,8,true" && left(nullptr));
        // A frame is passed as itself, one an addon made too, and the client makes the table of any frame its own: only what
        // an addon wrote on it has the function go on as that addon's, from where it reads it.
        CHECK(Run("return X_Widget(TheirFrame)") == "true" && Run("return X_Keep(L_Probe)") == "true");
        CHECK(Run("return X_Own('given')", "Other") == "true" && g_probed == "clean,clean,clean,clean,under clean" && left("Other"));
        CHECK(Run("return X_Keep(function(text, number, frame) First = 'x' Read = frame.text Second = 'x' end)") == "true");
        CHECK(Run("return X_Own('given')", "Other") == "true" && taintOf({ "First" }) == "clean" && taintOf({ "Read" }) == "Maker" &&
              taintOf({ "Second" }) == "Maker" && left("Other"));
        CHECK(Run("return X_Widget(OurFrame)") == "true");
        // One an addon wrote, and a clean one an addon handed over: that addon's, from clean code and from another's.
        Run("Clean = function() X_Note() end Theirs = nil");
        Run("function Written() X_Note() end", "Writer");
        for (const auto& [code, keeper] : { std::pair{ "return X_Keep(Written)", "Writer" }, std::pair{ "return X_Keep(Clean)", "Handing" } })
        {
            CHECK(Run(code, keeper) == "true");
            for (const char* caller : { static_cast<const char*>(nullptr), "Other" })
            {
                g_noted.clear();
                CHECK(Run("return X_Own('given')", caller) == "true" && g_noted == std::string(keeper) + "/tainted/0" && left(caller));
            }
        }
        // An addon's function the client's own code keeps: its read told, so it is kept as the addon's.
        CHECK(Run("return X_Keep(Written)") == "true" && Run("return X_Own('given')") == "true" && g_noted == "Writer/tainted/0" && left(nullptr));
        // A table that can be called, kept from the client's own code, its `__call` changed by an addon afterwards: whatever
        // function that addon chose, one of the client's own too, runs as the addon's. It is so when the client's own code
        // calls the table itself, and what is written there has the same security both ways.
        Run("Called = {__call = function() X_Note() Wrote = 'mine' end} Callable = setmetatable({}, Called) "
            "Chosen = function(self, text) X_Note() Wrote = text WroteToo = 'chosen' end");
        CHECK(Run("return X_Keep(Callable)") == "true" && Run("return X_Own('given')", "Other") == "true" && g_noted == "clean/secure/0" &&
              taintOf({ "Wrote" }) == "clean" && left("Other"));
        for (const char* change : { "Called.__call = Chosen", "Called.__call = function() X_Note() Wrote, WroteToo = 'theirs', 'theirs' end" })
        {
            Run(change, "Changer");
            g_noted.clear();
            Run("local none = Callable('given')");
            const std::string wrote = taintOf({ "Wrote" }), too = taintOf({ "WroteToo" });
            CHECK(g_noted == "Changer/tainted/0" && too == "Changer");
            for (const char* caller : { static_cast<const char*>(nullptr), "Other" })
            {
                g_noted.clear();
                Run("Wrote, WroteToo = nil, nil");
                CHECK(Run("return X_Own('given')", caller) == "true" && g_noted == "Changer/tainted/0" && taintOf({ "Wrote" }) == wrote &&
                      taintOf({ "WroteToo" }) == too && left(caller));
            }
        }
        Run("Called.__call = L_Probe", "Changer");
        g_probed.clear();
        CHECK(Run("return X_Own('given')", "Other") == "true" && g_probed == "clean,clean,clean,clean,clean,under Changer" && left("Other"));
        // A script error: to the error handler, and the security of the caller is back.
        CHECK(Run("return X_Keep(function() X_Fail() end)") == "true");
        for (const char* caller : { static_cast<const char*>(nullptr), "Other" })
        {
            const int handled = g_handled;
            CHECK(Run("local a = X_Own('given') return a", caller) == "false" && g_handled == handled + 1 && g_alive == 0 && left(caller));
        }
        CHECK(Run("return X_Keep(function() error('boom') end)") == "true" && Run("return X_Own('given')", "Other") == "false" && left("Other"));
        // One inside another. The outer reads an addon's global and goes on as that addon's; the inner is clean all the
        // same, reads another's; the outer goes on as before, and so does whoever called it.
        Run("FromA = 'a'", "AddonA");
        Run("FromB = 'b'", "AddonB");
        Run("X_KeepInner(function() In1 = 'x' local b = FromB In2 = 'x' end)");
        Run("X_Keep(function() Out1 = 'x' local a = FromA Out2 = 'x' X_OwnInner('x') Out3 = 'x' end)");
        CHECK(Run("X_Own('given') After = 'x'", "Other").empty() && left("Other") && taintOf({ "After" }) == "Other");
        CHECK(taintOf({ "Out1" }) == "clean" && taintOf({ "Out2" }) == "AddonA" && taintOf({ "In1" }) == "clean" &&
              taintOf({ "In2" }) == "AddonB" && taintOf({ "Out3" }) == "AddonA");
        // The inner one raises: the same.
        Run("X_KeepInner(function() In1 = 'x' local b = FromB X_Fail() end)");
        CHECK(Run("X_Own('given') After = 'x'", "Other").empty() && left("Other") && taintOf({ "Out3" }) == "AddonA");
        // The error of the outer after the inner returned.
        Run("X_KeepInner(function() In1 = 'x' end)");
        Run("X_Keep(function() X_OwnInner('x') Out3 = 'x' X_Fail() end)");
        CHECK(Run("return X_Own('given')", "Other") == "false" && left("Other") && taintOf({ "Out3" }) == "clean");
        // From a coroutine of an addon's.
        Run("X_Keep(Clean)");
        CHECK(Run("return coroutine.resume(coroutine.create(function() return X_Own('given') end))", "Other") == "true,true" &&
              g_noted == "clean/secure/0" && left("Other"));
        // From outside any script; dropped, unknown, and asked by another extension.
        taint::Set(kClean);
        g_noted.clear();
        CHECK(api->FunctionCallOwn(g_kept, nullptr, 0) == 1 && g_noted == "clean/secure/0" && Same(taint::Now(), kClean));
        {
            const owners::Id other  = owners::Add("another caller");
            int              answer = -1;
            g_noted.clear();
            owners::Run(other, "ask", [&answer] { answer = api->FunctionCallOwn(g_kept, nullptr, 0); });
            CHECK(answer == 0 && g_noted.empty() && api->FunctionAlive(g_kept) == 1);
        }
        const WXL_KeptFunction dropped = g_kept;
        api->FunctionDrop(g_kept);
        CHECK(api->FunctionCallOwn(dropped, nullptr, 0) == 0 && api->FunctionCallOwn(0, nullptr, 0) == 0 && g_noted.empty());
        CHECK(g_refused == 0 && owners::Current() == owners::kCore && owners::Running(g_owner) && gs::ArgCount(g_state) == 0);

        // A memory fault in what the kept function reaches: the extension that called is disabled, and everything of the
        // client is as it was when that extension was entered: whose code runs, the pace of the collector, the calls of Lua.
        {
            owners::Id q[5];
            for (int i = 0; i < 5; ++i) q[i] = owners::Add(("faulting" + std::to_string(i)).c_str());
            owners::Run(q[0], "start", [] { AddFaulting<0>(); });
            owners::Run(q[1], "start", [] { AddFaulting<1>(); });
            owners::Run(q[2], "start", [] { AddFaulting<2>(); });
            owners::Run(q[3], "start", [] { AddFaulting<3>(); });
            owners::Run(q[4], "start", [] { AddFaulting<4>(); });
            CHECK(wxl::script::AddFunction("L_Crash", &Crash) && wxl::script::AddFunction("L_Stopped", &Stopped));
            // With values, calls and a shared variable left open under it.
            Run("Shared = nil function Faults() local kept = 'kept' Shared = function() return kept end local function deep(n, ...) if n == n0 then L_Crash() end "
                "return n + deep(n - n1, n, ...) end return deep(n5) end");
            for (int i = 0; i < 5; ++i) CHECK(Run("Q" + std::to_string(i) + "_Keep(Faults)").empty());

            // From C++, an addon's code around it.
            const taint::State around{ "Other", 1, 0 };
            const auto         outside = Frames();
            const uint32_t     pace = Threshold();
            taint::Set(around);
            const auto fault = [](owners::Id owner, int (*call)(WXL_KeptFunction, const WXL_ScriptValue*, uint32_t), WXL_KeptFunction& kept) {
                std::pair<decltype(call), WXL_KeptFunction*> given{ call, &kept };
                return !owners::Call(owner, "outside", [](void* p) {
                    auto& [fn, which] = *static_cast<decltype(given)*>(p);
                    fn(*which, nullptr, 0);
                }, &given);
            };
            CHECK(fault(q[0], api->FunctionCallOwn, g_faulting[0]) && !owners::Running(q[0]));
            CHECK(Same(taint::Now(), around) && Threshold() == pace && Frames() == outside);
            CHECK(fault(q[1], api->FunctionCall, g_faulting[1]) && !owners::Running(q[1]));
            CHECK(Same(taint::Now(), around) && Threshold() != 0xFFFFFFFD && Frames() == outside);
            taint::Set(kClean);
            CHECK(Run("return Shared()") == "kept");
            // From an addon's script, which goes on as that addon's.
            CHECK(Run("local ok, why = pcall(Q2_Own) After = 'x' L_Stopped() return ok, why", "Other") ==
                      "false,script: Q2_Own: its extension faulted and is disabled" &&
                  left("Other") && taintOf({ "After" }) == "Other" && Threshold() != 0xFFFFFFFD && std::exchange(g_thresholds, "") == "runs;");
            // Inside another call that has the caller's security set aside: that one goes on as it was, clean and with the
            // collector stopped, and its own caller is as before.
            Run("X_Keep(function() local ok = pcall(Q3_Own) L_Stopped() local a = FromA Out1 = 'x' ok = pcall(Q4_Own) L_Stopped() Out2 = 'x' end)");
            Run("X_KeepInner(function() pcall(X_Own, 'x') L_Stopped() Out3 = 'x' end)");
            CHECK(Run("L_Stopped() local ran = X_OwnInner('x') L_Stopped() After = 'x' return ran", "Other") == "true" && left("Other"));
            CHECK(g_thresholds == "runs;stopped;stopped;stopped;runs;" && taintOf({ "Out1" }) == "AddonA" && taintOf({ "Out2" }) == "AddonA" &&
                  taintOf({ "Out3" }) == "clean" && taintOf({ "After" }) == "Other" && !owners::Running(q[3]) && !owners::Running(q[4]));
            CHECK(owners::Running(g_owner) && owners::Current() == owners::kCore && gs::ArgCount(g_state) == 0 && Frames() == outside);

            // With a local an addon wrote, that a function which lives on shares: it is copied out of the frame that is gone, and
            // whoever called is still who it was, the client's own code or another addon's. The value is the addon's as before.
            owners::Id r[5];
            for (int i = 0; i < 5; ++i) r[i] = owners::Add(("sharing" + std::to_string(i)).c_str());
            owners::Run(r[0], "start", [] { AddFaulting<5>(); });
            owners::Run(r[1], "start", [] { AddFaulting<6>(); });
            owners::Run(r[2], "start", [] { AddFaulting<7>(); });
            owners::Run(r[3], "start", [] { AddFaulting<8>(); });
            owners::Run(r[4], "start", [] { AddFaulting<9>(); });
            Run("function Shares() local held = FromA Shared = function() return held end L_Crash() end");
            for (int i = 5; i < 10; ++i) CHECK(Run("Q" + std::to_string(i) + "_Keep(Shares)").empty());
            int next = 5;
            for (const char* caller : { static_cast<const char*>(nullptr), "Other" })
            {
                const taint::State in = as(caller);
                taint::Set(in);
                CHECK(fault(r[next - 5], api->FunctionCallOwn, g_faulting[next]) && Same(taint::Now(), in) && Frames() == outside);
                taint::Set(kClean);
                CHECK(Run("return Shared()") == "a" && g_left.tainted && std::string(g_left.tainted) == "AddonA");
                ++next;
                CHECK(Run("pcall(Q" + std::to_string(next) + "_Own) After = 'x'", caller).empty() && left(caller) &&
                      taintOf({ "After" }) == (caller ? caller : "clean") && !owners::Running(r[next - 5]));
                ++next;
            }
            // The list of the shared variables damaged by whoever faulted: the rest is put back all the same, and the extension
            // is disabled as any other.
            static uint32_t shared = 0;
            CHECK(wxl::script::AddFunction("L_Damage", +[](void* state) -> int {
                uint32_t& list = *reinterpret_cast<uint32_t*>(reinterpret_cast<uintptr_t>(state) + 0x68);
                shared         = std::exchange(list, 0x10u);
                return Crash(state);
            }));
            Run("function Shares() L_Damage() end Q9_Keep(Shares)");
            taint::Set(around);
            CHECK(fault(r[4], api->FunctionCallOwn, g_faulting[9]) && !owners::Running(r[4]) && Same(taint::Now(), around) && Threshold() != 0xFFFFFFFD);
            *reinterpret_cast<uint32_t*>(reinterpret_cast<uintptr_t>(g_state) + 0x68) = shared;
            CHECK(Frames() == outside);
            taint::Set(kClean);
        }
        Run("X_Hear(F)");
    }

    // ---- a C++ exception out of a function, a method, a constructor, the end of an object: the extension alone is
    // disabled, the script gets an error, the others and the process go on ------------------------------------------
    {
        static WXL_Api link{};
        link.structSize   = sizeof link;
        link.apiVersion   = WXL_API_VERSION;
        link.GetInterface = [](const char* name, uint32_t) -> void* {
            return std::strcmp(name, WXL_SCRIPT_API_NAME) ? nullptr : const_cast<WXL_ScriptApi*>(api);
        };
        CHECK(wxl::Bind(&link, "throwing", "1.0.0"));
        owners::Id throwing[4];
        for (owners::Id& owner : throwing) owner = owners::Add(("throwing" + std::to_string(&owner - throwing)).c_str());
        owners::Run(throwing[0], "start", [] { AddThrowing<0>(); });
        owners::Run(throwing[1], "start", [] { AddThrowing<1>(); });
        owners::Run(throwing[2], "start", [] { AddThrowing<2>(); });
        owners::Run(throwing[3], "start", [] { AddThrowing<3>(); });
        std::printf("cost of a call, ns: a function of the C table %.0f, one of the C++ names %.0f\n",
                    Nanoseconds("X_Nothing()", 1000000), Nanoseconds("C0_Nothing()", 1000000));
        // Raised by hand, a script error leaves by a jump over the same frames: no exception, and nothing is disabled.
        int wrong = 0;
        for (int i = 0; i < 1000; ++i) wrong += Run("return C0_Raise()") != "error script: raised by hand";
        CHECK(wrong == 0 && owners::Running(throwing[0]) && Run("return C0_One()") == "1");

        const std::string gone = ": its extension faulted and is disabled", off_ = ": its extension is disabled";
        // The one that threw is not entered any more, those after it and the first extension answer, nothing is left.
        const auto after = [&](int which) {
            const std::string name = "C" + std::to_string(which) + "_One";
            CHECK(!owners::Running(throwing[which]) && Run("return " + name + "()") == "error script: " + name + off_);
            for (int i = which + 1; i < 4; ++i) CHECK(owners::Running(throwing[i]) && Run("return C" + std::to_string(i) + "_One()") == "1");
            CHECK(Run("return X_Many0(n4)") == "8" && g_inThrowing == 0 && owners::Current() == owners::kCore && gs::ArgCount(g_state) == 0 &&
                  Same(g_left, taint::State{ nullptr, 1, 0 }));
        };
        CHECK(Run("return C0_Throw()") == "error script: C0_Throw" + gone && Run("return C0_Throw()") == "error script: C0_Throw" + off_);
        after(0);
        CHECK(Run("return pcall(function() C1_New(n1):Throw() end)") == "false,script: C1_bomb:Throw" + gone);
        after(1);
        Global("Negative", -1);
        CHECK(Run("return C2_New(n1), pcall(C2_New, Negative)") == "?,false,script: C2_New" + gone);
        after(2);
        // The end of an object, told in the frame: a second one due after it is the disabled extension's, and is dropped.
        Run("local a, b = C3_New(n1, true), C3_New(n1)");
        Native<int(__cdecl*)(void*, int, int)>(off::lua_gc)(g_state, 2, 0);
        CHECK(Run("return C3_One()") == "1");
        script::Frame();
        after(3);
        script::Frame();
        CHECK(owners::Running(g_owner));
    }

    CHECK(Run("X_New()") == "" && api->ObjectAlive(g_object) == 1);
    owners::Run(g_owner, "fault", [] { api->AddFunction("X_Fault", &XFault); });
    CHECK(Run("return X_Fault()") == "error script: X_Fault: its extension faulted and is disabled");
    CHECK(Run("return X_Many0(n1)") == "error script: X_Many0: its extension is disabled" && Run("return X_Both()") == "lua");
    // A disabled extension passes nothing on, and its kept functions are let go.
    CHECK(Run("return X_Tell('w')") == "error script: X_Tell: its extension is disabled" && api->FunctionAlive(g_heard) == 0);
    CHECK(owners::Current() == owners::kCore && gs::ArgCount(g_state) == 0);
    // A disabled extension does not hear the end of its objects.
    {
        const int before = g_ends;
        Reload();
        script::Frame();
        CHECK(g_ends == before && script::Objects() == 0 && g_endsInScript == 0);
    }
    return stock::Result();
}
