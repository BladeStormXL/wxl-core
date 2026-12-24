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
#include "engine/script/ScriptSeams.hpp"
#include "engine/script/Taint.hpp"
#include "runtime/HookPoints.hpp"
#include "runtime/Owners.hpp"
#include "runtime/script/Interface.hpp"
#include "runtime/script/Script.hpp"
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
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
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
    void __cdecl Where(void* state, int) { gs::PushString(state, "script: "); }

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
        v.widget = w;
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
    /// Says under which taint it runs, and what it was given.
    void __cdecl XNote(WXL_ScriptCall* call)
    {
        const char* tainted = taint::Now().tainted;
        g_noted = std::string(tainted ? tainted : "clean") + (api->Secure(call) ? "/secure/" : "/tainted/") +
                  std::to_string(api->Count(call)) + (api->Widget(call, 3) == g_widget && g_widget ? "/widget" : "");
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
        CHECK(added == 611 && script::Added() == 610);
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
        if (status == 0) status = gs::PCall(g_state, 0, -1, 0);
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
    CHECK(wxl::script::InstallSeams() && wxl::script::InstallScriptSeams());
    CHECK(wxl::script::AllowCallback(&ErrorHandler));
    OpenState();
    CHECK(g_state != nullptr && gs::Context() == g_state);
    api     = script::Api();
    g_owner = owners::Add("ext");
    CHECK(owners::Call(g_owner, "start", &Start, nullptr));
    LoadInterface();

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
        const char code[] = "X_Keep(function() X_Note() end)";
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
    }

    // ---- a fault disables the extension alone ----------------------------------------------------------------------
    owners::Run(g_owner, "fault", [] { api->AddFunction("X_Fault", &XFault); });
    CHECK(Run("return X_Fault()") == "error script: X_Fault: its extension faulted and is disabled");
    CHECK(Run("return X_Many0(n1)") == "error script: X_Many0: its extension is disabled" && Run("return X_Both()") == "lua");
    CHECK(owners::Current() == owners::kCore && gs::ArgCount(g_state) == 0);
    return stock::Result();
}
