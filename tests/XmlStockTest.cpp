// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.xml service of the 32-bit core over the client's own Lua: the stock Wow.exe laid at its base, a script
// state made by its lua_newstate, the registry of words, the script registry and their seams linked in. The words
// are declared with the SDK's C++ names, as an extension does.
//
// What the client's loader does is checked in two ways. Its code is read where it stands: the calls each function
// makes and their order (the template read, the taint put back, the template given back), who calls the functions
// the core hooks, the layout of a node through the client's own XMLNode::GetAttributeByName. And a loader of this
// test makes the same calls in the same order through the core's detours, on script objects that stand in (a block
// with the client's layout of FrameScript_Object, registered by the client's own RegisterScriptObject): frames,
// textures, templates, child frames, OnLoad. No frame of the client is made here: its classes need a screen.
//
// The files are parsed, changed and freed by the client's own code: XMLTree_Load (0x00814D90) with the parser and the pool of
// nodes behind it, XMLTree_Free (0x00814D60). What it reads a file with, and the two functions around it, stand in.
// Skipped without a Wow.exe.

#include "StockImage.hpp"
#include "tests/XmlFileRules.hpp"

#include "engine/hook/Hook.hpp"
#include "engine/script/LuaRegistry.hpp"
#include "engine/script/ScriptSeams.hpp"
#include "engine/script/Taint.hpp"
#include "engine/script/XmlSeams.hpp"
#include "host/DrawingSteps.hpp"
#include "host/XmlSteps.hpp"
#include "common/Log.hpp"
#include "runtime/HookPoints.hpp"
#include "runtime/Owners.hpp"
#include "runtime/script/Interface.hpp"
#include "runtime/script/Script.hpp"
#include "runtime/xml/Xml.hpp"
#include "wxl/Core.hpp"
#include "wxl/Xml.hpp"
#include "wxl/game/Script.hpp"
#include "wxl/offsets/CScriptRegion.hpp"
#include "wxl/offsets/CSimpleAnim.hpp"
#include "wxl/offsets/CSimpleAnimGroup.hpp"
#include "wxl/offsets/CSimpleFontString.hpp"
#include "wxl/offsets/CSimpleFrame.hpp"
#include "wxl/offsets/CSimplePathAnim.hpp"
#include "wxl/offsets/CSimpleTexture.hpp"
#include "wxl/offsets/FrameScript_Object.hpp"
#include "wxl/offsets/XMLNode.hpp"
#include "wxl/offsets/free/F.hpp"
#include "wxl/offsets/free/S.hpp"
#include "wxl/offsets/free/X.hpp"
#include "wxl/offsets/free/FrameScript.hpp"
#include "wxl/offsets/free/L.hpp"
#include "wxl/offsets/free/O.hpp"
#include "wxl/offsets/free/lua.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <string>
#include <vector>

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
    namespace xml    = wxl::runtime::xml;
    namespace owners = wxl::runtime::owners;
    using wxl::game::Native;

#define CHECK(cond) stock::Check((cond), #cond)

    // ---- the hooks ------------------------------------------------------------------------------------------------
    /// One party on a function, and all of them: the lower priority first, the equal ones as they came, the client's own after.
    struct Party
    {
        void*      detour;
        void**     original;
        int        priority;
        owners::Id owner;
    };
    struct Hooked
    {
        uintptr_t          address  = 0;
        void*              detour   = nullptr; ///< the first one
        void**             original = nullptr; ///< of the first one
        std::vector<Party> parties;
        void*              client = nullptr;
    };
    std::map<std::string, Hooked> g_hooks;

    void Relink(Hooked& hook)
    {
        for (size_t i = 0; i < hook.parties.size(); ++i)
            *hook.parties[i].original = i + 1 < hook.parties.size() ? hook.parties[i + 1].detour : hook.client;
        hook.detour   = hook.parties.empty() ? hook.client : hook.parties.front().detour;
        hook.original = hook.parties.empty() ? nullptr : hook.parties.front().original;
    }
    uint32_t DropOwner(owners::Id owner)
    {
        uint32_t dropped = 0;
        for (auto& [name, hook] : g_hooks)
            if (const size_t gone = std::erase_if(hook.parties, [&](const Party& one) { return one.owner == owner; }))
            {
                dropped += static_cast<uint32_t>(gone);
                Relink(hook);
            }
        return dropped;
    }

    template <class Fn>
    Fn Detour(const char* name) { return reinterpret_cast<Fn>(g_hooks[name].detour); }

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

    void* g_state      = nullptr;
    int   g_handled    = 0;
    int   g_handlerRef = 0;

    void* __cdecl Allocate(void*, void* block, size_t, size_t size)
    {
        if (size) return std::realloc(block, size);
        std::free(block);
        return nullptr;
    }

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

    void OpenState()
    {
        using NewStateFn = void*(__cdecl*)(void* allocate, void* user, int profile);
        g_state        = Native<NewStateFn>(off::lua_newstate)(reinterpret_cast<void*>(&Allocate), nullptr, 0);
        *ContextCell() = g_state;
        Native<off::lua_pushcclosureFn>(off::lua_pushcclosure)(g_state, reinterpret_cast<void*>(&ErrorHandler), 0);
        g_handlerRef = gs::Ref(g_state, gs::kRegistryIndex);
        for (int i = 0; i <= 5; ++i)
        {
            gs::PushString(g_state, ("n" + std::to_string(i)).c_str());
            gs::PushNumber(g_state, i);
            gs::RawSet(g_state, gs::kGlobalsIndex);
        }
    }

    void __cdecl OrigClose()
    {
        Native<void(__cdecl*)(void*)>(off::lua_close)(g_state);
        g_state        = nullptr;
        *ContextCell() = nullptr;
    }
    int __cdecl  HandlerRef() { return g_handlerRef; }
    void __cdecl Where(void* state, int) { gs::PushString(state, "script: "); }
    void __cdecl OrigValidate(const void*) {}
    int __cdecl  OrigCreateFrames(const char*, const char*, void*, void*) { return 1; }

    // ---- the loader's own functions, stood in: declared here, written after the objects --------------------------
    void __fastcall  OrigRegionLoad(void* region, void*, void* node, void* status);
    void __fastcall  OrigNothing(void*, void*, void*, void*) {}
    void __fastcall  OrigFramePost(void* frame, void*, void* node, void* status);
    void __fastcall  OrigGroupLoad(void* group, void*, void* node, void* status);
    void __fastcall  OrigAnimLoad(void* anim, void*, void* node, void* status);
    void __fastcall  OrigGroupPost(void* group, void*, void* node, void* status);
    void* __cdecl    OrigAcquire(const char* name, const char** tainted, char* locked);
    void __cdecl     OrigRelease(const char* name);
    void* __cdecl    OrigCreate(void* node, void* parent, void* status);
    void __cdecl     OrigProcess(const char* file, void* wrapper, void* checksum, void* status);
    void* __cdecl    OrigLoad(const char* file, void* checksum, void* status);
    int __cdecl      OrigFile(const char* file, void* wrapper, void* checksum, void* status);
    int __cdecl      OrigBuffer(const char* text, size_t size, const char* name, void* status, void* wrapper);

    std::string g_refusedHook; ///< the hook of this name is refused
    int         g_enabled = 0;
    int         g_unenabled = 0; ///< so many enables fail, for a hook of somebody else
}

namespace wxl::hook
{
    bool Install(const char* name, void* target, void* detour, void** out, int priority, bool)
    {
        void*             client   = nullptr;
        void** const      original = &client;
        const auto        address  = reinterpret_cast<uintptr_t>(target);
        const std::string point    = name;
        if (point == g_refusedHook) return false;
        if (point == "FrameScript_Object::RegisterScriptObject") *original = reinterpret_cast<void*>(&OrigRegister);
        else if (point == "FrameScript_Object::UnregisterScriptObject") *original = reinterpret_cast<void*>(&OrigUnregister);
        else if (point == "FrameScript_Object::~FrameScript_Object") *original = reinterpret_cast<void*>(&OrigDestroy);
        else if (point == "FrameScript_Object::~FrameScript_Object (deleting)") *original = reinterpret_cast<void*>(&OrigDelete);
        else if (point == "FrameScript_Destroy") *original = reinterpret_cast<void*>(&OrigClose);
        else if (point == "CScriptRegion::LoadXML") *original = reinterpret_cast<void*>(&OrigRegionLoad);
        else if (point == "CSimpleFrame::PostLoadXML") *original = reinterpret_cast<void*>(&OrigFramePost);
        else if (point == "FrameXML_AcquireHashNode") *original = reinterpret_cast<void*>(&OrigAcquire);
        else if (point == "FrameXML_ReleaseHashNode") *original = reinterpret_cast<void*>(&OrigRelease);
        else if (point == "FrameXML_CreateFrame") *original = reinterpret_cast<void*>(&OrigCreate);
        else if (point == "CSimpleAnimGroup::LoadXML") *original = reinterpret_cast<void*>(&OrigGroupLoad);
        else if (point == "CSimpleAnim::LoadXML") *original = reinterpret_cast<void*>(&OrigAnimLoad);
        else if (point == "CSimpleAnimGroup::PostLoadXML") *original = reinterpret_cast<void*>(&OrigGroupPost);
        else if (point == "FrameXML_ProcessFile") *original = reinterpret_cast<void*>(&OrigProcess);
        else if (point == "FrameXML_LoadXML") *original = reinterpret_cast<void*>(&OrigLoad);
        else if (point == "FrameScript_ExecuteFile") *original = reinterpret_cast<void*>(&OrigFile);
        else if (point == "FrameScript_ExecuteBuffer") *original = reinterpret_cast<void*>(&OrigBuffer);
        else if (point.find("LoadXML") != std::string::npos) *original = reinterpret_cast<void*>(&OrigNothing);
        else return false;
        Hooked& hook  = g_hooks[point];
        hook.address  = address;
        hook.client   = client;
        const auto at = std::find_if(hook.parties.begin(), hook.parties.end(), [&](const Party& one) { return one.priority > priority; });
        hook.parties.insert(at, Party{ detour, out, priority, owners::Current() });
        Relink(hook);
        if (point.find("egisterScriptObject") != std::string::npos) stock::Stub(address, detour);
        return true;
    }
    bool EnableAll()
    {
        ++g_enabled;
        return !g_unenabled || !g_unenabled--;
    }
}

namespace wxl::runtime::hookpoints
{
    int AttachByName(const char* pointName, void* detour, void** original, int)
    {
        const std::string point = pointName;
        g_hooks[point].detour   = detour;
        g_hooks[point].original = original;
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
    // ---- a node as the client lays it out -------------------------------------------------------------------------
    struct Attribute
    {
        uint32_t    before[2];
        const char* name;
        uint32_t    between[2];
        const char* value;
    };
    struct Node
    {
        void*       userData;
        Node*       parent;
        Node*       child;
        uint32_t    nameHead[2];
        const char* name;
        const char* text;
        uint32_t    textSize;
        uint32_t    room;
        uint32_t    count;
        Attribute*  attributes;
        uint32_t    chunk;
        uint32_t    offset;
        Node*       next;
    };
    static_assert(sizeof(Attribute) == 0x18 && offsetof(Attribute, name) == 0x08 && offsetof(Attribute, value) == 0x14);
    static_assert(offsetof(Node, parent) == 0x04 && offsetof(Node, child) == 0x08 && offsetof(Node, name) == 0x14 &&
                  offsetof(Node, text) == 0x18 && offsetof(Node, count) == 0x24 && offsetof(Node, attributes) == 0x28 &&
                  offsetof(Node, next) == 0x34);

    std::deque<Node>                   g_nodes;
    std::deque<std::vector<Attribute>> g_attributes;

    using Pairs = std::vector<std::pair<const char*, const char*>>;

    Node* El(const char* name, const Pairs& attributes = {}, const std::vector<Node*>& children = {})
    {
        Node& node = g_nodes.emplace_back();
        node       = Node{};
        node.name  = name;
        auto& list = g_attributes.emplace_back();
        for (const auto& [key, value] : attributes) list.push_back(Attribute{ {}, key, {}, value });
        node.count      = static_cast<uint32_t>(list.size());
        node.attributes = list.data();
        Node* last      = nullptr;
        for (Node* child : children)
        {
            child->parent = &node;
            (last ? last->next : node.child) = child;
            last = child;
        }
        return &node;
    }

    const char* Said(Node* node, const char* name)
    {
        return Native<off::XMLNode::GetAttributeByNameFn>(off::XMLNode::GetAttributeByName)(node, nullptr, name);
    }
    Node* Child(Node* node, const char* name)
    {
        for (Node* child = node->child; child; child = child->next)
            if (_stricmp(child->name, name) == 0) return child;
        return nullptr;
    }

    // ---- a script object as the client lays it out ----------------------------------------------------------------
    struct Widget
    {
        void**       vtable     = nullptr;
        int32_t      registered = 0;
        int32_t      ref        = -2;
        uint8_t      rest[0x100 - 12] = {};
        const char*  name   = nullptr;
        const char*  type   = "Frame";
        Widget*      parent = nullptr;
        int          metatable = 0;
        std::string  onLoad; ///< what its <Scripts> would run
        std::vector<Widget*> parts; ///< a group: its animations
    };
    static_assert(offsetof(Widget, registered) == 4 && offsetof(Widget, ref) == 8);

    const char* __fastcall VName(Widget* self, void*) { return self->name; }
    int __fastcall         VMetaTable(Widget* self, void*) { return self->metatable; }
    void* __fastcall       VNone(Widget*, void*) { return nullptr; }
    char __fastcall        VIsAType(Widget*, void*, int) { return 1; }
    Widget* __fastcall     VParent(Widget* self, void*) { return self->parent; }
    /// As the client's IsA(name): the type, "Region" for a frame, a button, a texture, and "Object".
    char __fastcall VIsAName(Widget* self, void*, const char* name)
    {
        if (_stricmp(name, self->type) == 0 || _stricmp(name, "Object") == 0) return 1;
        if (_stricmp(self->type, "AnimationGroup") == 0) return 0;
        if (_stricmp(self->type, "Alpha") == 0 || _stricmp(self->type, "Translation") == 0) return _stricmp(name, "Animation") == 0;
        if (_stricmp(name, "Region") == 0) return 1;
        return _stricmp(self->type, "Button") == 0 && _stricmp(name, "Frame") == 0;
    }
    const char* __fastcall VTypeName(Widget* self, void*) { return self->type; }

    /// One table of virtual functions for each class: the core tells the classes apart by it.
    struct Class
    {
        const char* type;
        void*       virtuals[8];
    };
#define WXL_TEST_CLASS(name)                                                                                          \
    { name,                                                                                                           \
      { reinterpret_cast<void*>(&VNone), reinterpret_cast<void*>(&VName), reinterpret_cast<void*>(&VMetaTable),       \
        reinterpret_cast<void*>(&VNone), reinterpret_cast<void*>(&VIsAType), reinterpret_cast<void*>(&VParent),       \
        reinterpret_cast<void*>(&VIsAName), reinterpret_cast<void*>(&VTypeName) } }
    Class g_classes[] = { WXL_TEST_CLASS("Frame"), WXL_TEST_CLASS("Button"), WXL_TEST_CLASS("Texture"),
                          WXL_TEST_CLASS("FontString"), WXL_TEST_CLASS("AnimationGroup"), WXL_TEST_CLASS("Alpha"),
                          WXL_TEST_CLASS("Translation") };

    std::deque<Widget> g_widgets;
    int                g_methods = 0; ///< the table of the methods of every type here, in the registry

    Widget& New(const char* type, Widget* parent, bool withTable = true)
    {
        Widget& widget = g_widgets.emplace_back();
        widget.type    = "Frame";
        for (Class& known : g_classes)
            if (_stricmp(known.type, type) == 0)
            {
                widget.vtable = known.virtuals;
                widget.type   = known.type;
            }
        if (!widget.vtable) widget.vtable = g_classes[0].virtuals;
        widget.parent    = parent;
        widget.metatable = g_methods;
        (void)withTable;
        return widget;
    }

    // ---- scripts ------------------------------------------------------------------------------------------------
    const taint::State kClean{ nullptr, 0, 0 };
    std::string        g_order; ///< what ran, in order
    std::string        g_ranAs; ///< the taint T_Note ran under

    /// Runs `code` with one scope open, under `addon`'s taint when it is one's; the taint globals are then put back
    /// as found. "ok", or "error".
    std::string Run(const std::string& code, const char* addon = nullptr, bool keepTaint = false)
    {
        using LoadFn = int(__cdecl*)(void* state, const char* buffer, size_t size, const char* name);
        const taint::State found = taint::Now();
        const int          base  = gs::ArgCount(g_state);
        if (!keepTaint) taint::Set(taint::State{ addon, 1, 0 });
        int status = Native<LoadFn>(off::luaL_loadbuffer)(g_state, code.data(), code.size(), "=test");
        if (status == 0) status = gs::PCall(g_state, 0, 0, 0);
        gs::SetTop(g_state, base);
        if (!keepTaint) taint::Set(found);
        return status == 0 ? "ok" : "error";
    }

    /// The taint of widget[key], as a script's read would tell it: "clean", the addon, or "absent".
    std::string TaintOf(Widget& widget, const char* key)
    {
        const taint::State found = taint::Now();
        taint::Set(kClean);
        gs::RawGetI(g_state, gs::kRegistryIndex, widget.ref);
        gs::PushString(g_state, key);
        taint::Set(taint::State{ nullptr, 1, 0 });
        gs::RawGet(g_state, -2);
        const char* const told   = taint::Now().tainted;
        const bool        absent = gs::Type(g_state, -1) == gs::kTypeNil;
        gs::SetTop(g_state, -3);
        taint::Set(found);
        return absent ? "absent" : told ? told : "clean";
    }

    /// widget[key] as text: a string, a number, "true", "widget", "table", "function" or "nil".
    std::string Field(Widget& widget, const char* key)
    {
        const taint::State found = taint::Now();
        taint::Set(kClean);
        gs::RawGetI(g_state, gs::kRegistryIndex, widget.ref);
        gs::PushString(g_state, key);
        gs::RawGet(g_state, -2);
        std::string out;
        char        number[40];
        switch (gs::Type(g_state, -1))
        {
            case 0: out = "nil"; break;
            case 1: out = gs::ToBoolean(g_state, -1) ? "true" : "false"; break;
            case 3:
                std::snprintf(number, sizeof number, "%g", gs::ToNumber(g_state, -1));
                out = number;
                break;
            case 4: out = gs::ToString(g_state, -1); break;
            case 5: out = wxl::script::WidgetAtIndex(g_state, gs::ArgCount(g_state)) ? "widget" : "table"; break;
            case 6: out = "function"; break;
            default: out = "?"; break;
        }
        gs::SetTop(g_state, -3);
        taint::Set(found);
        return out;
    }

    // ---- the loader, in the order of the client's ------------------------------------------------------------------
    struct Template
    {
        Node*       node;
        const char* tainted;
        bool        busy;
    };
    std::map<std::string, Template> g_templates;

    void* __cdecl OrigAcquire(const char* name, const char** tainted, char* locked)
    {
        const auto found = g_templates.find(name);
        if (found == g_templates.end()) return nullptr;
        *locked            = found->second.busy ? 1 : 0;
        *tainted           = found->second.tainted;
        found->second.busy = true;
        return found->second.node;
    }
    void __cdecl OrigRelease(const char* name) { g_templates[name].busy = false; }

    using LoadDetourFn    = void(__fastcall*)(void* self, void* edx, void* node, void* status);
    using AcquireDetourFn = void*(__cdecl*)(const char* name, const char** tainted, char* locked);
    using ReleaseDetourFn = void(__cdecl*)(const char* name);
    using CreateDetourFn  = void*(__cdecl*)(void* node, void* parent, void* status);

    /// A handler of another extension, before the core's in the chain of both functions: it keeps some templates
    /// under a name of its own and turns the name asked into it.
    std::string Renamed(const char* name)
    {
        const std::string kept = std::string("Kept_") + (name ? name : "");
        return g_templates.count(kept) ? kept : std::string(name ? name : "");
    }
    void* __cdecl RenamingAcquire(const char* name, const char** tainted, char* locked)
    {
        return Detour<AcquireDetourFn>("FrameXML_AcquireHashNode")(Renamed(name).c_str(), tainted, locked);
    }
    void __cdecl RenamingRelease(const char* name) { Detour<ReleaseDetourFn>("FrameXML_ReleaseHashNode")(Renamed(name).c_str()); }

    /// The client's two functions, called at their address as the client calls them: the whole chain runs.
    Node* Acquire(const char* name, const char** tainted, char* locked)
    {
        return static_cast<Node*>(Native<AcquireDetourFn>(off::FrameXML_AcquireHashNode)(name, tainted, locked));
    }
    void Release(const char* name) { Native<ReleaseDetourFn>(off::FrameXML_ReleaseHashNode)(name); }
    void RegionLoad(Widget& widget, Node* node)
    {
        Detour<LoadDetourFn>("CScriptRegion::LoadXML")(reinterpret_cast<uint8_t*>(&widget) + 0x20, nullptr, node, nullptr);
    }

    void MakeGroup(Node* node, Widget* region);

    /// CScriptRegion::LoadXML (0x00488670): parentKey, written as the client writes it, then the animations.
    void __fastcall OrigRegionLoad(void* region, void*, void* node, void*)
    {
        auto* const widget = reinterpret_cast<Widget*>(static_cast<uint8_t*>(region) - 0x20);
        auto* const level  = static_cast<Node*>(node);
        if (const char* code = Said(level, "onLoad")) widget->onLoad = code;
        const char*    key  = Said(level, "parentKey");
        const bool     keyed = key && g_state && widget->parent;
        if (Said(level, "raises"))
        {
            // What the write of a `parentKey` does when the `__newindex` of the parent's table raises: lua_error jumps to the
            // lua_pcall around the loader, over every function of it.
            gs::PushString(g_state, Said(level, "raises"));
            Native<int(__cdecl*)(void*)>(off::lua_error)(g_state);
        }
        const uint64_t self = keyed ? wxl::script::WidgetOf(widget) : 0, parent = keyed ? wxl::script::WidgetOf(widget->parent) : 0;
        if (self && parent)
        {
            wxl::script::PushWidgetTable(g_state, parent);
            gs::PushString(g_state, key);
            wxl::script::PushWidgetTable(g_state, self);
            gs::RawSet(g_state, -3);
            gs::SetTop(g_state, -2);
        }
        for (Node* child = level->child; child; child = child->next)
            if (_stricmp(child->name, "Animations") == 0)
                for (Node* group = child->child; group; group = group->next) MakeGroup(group, widget);
    }

    /// The names of an `inherits`, as CSimpleFrame::LoadXML cuts them (SStrTokenize with " ,").
    std::vector<std::string> Names(const char* list)
    {
        std::vector<std::string> names;
        std::string              one;
        for (const char* at = list ? list : "";; ++at)
        {
            if (*at && *at != ' ' && *at != ',')
            {
                one += *at;
                continue;
            }
            if (!one.empty()) names.push_back(one);
            one.clear();
            if (!*at) break;
        }
        return names;
    }

    /// Around a template's level of a frame, as CSimpleFrame::LoadXML (0x00493359 to 0x004933C2) and
    /// CSimpleFrame::LoadXMLInheritance do.
    template <class Body>
    void UnderTaint(const char* tainted, Body body)
    {
        taint::State now = taint::Now();
        const char*  saved = now.tainted;
        ++now.expected;
        if (now.expected && !now.closure) now.tainted = tainted;
        taint::Set(now);
        body();
        now = taint::Now();
        if (now.expected && !now.closure) now.tainted = saved;
        if (--now.expected <= 0) now.expected = 0;
        taint::Set(now);
    }

    /// CSimpleTexture::LoadXML (0x00485F40): one template, read with the taint in place, then the level.
    void TextureLoad(Widget& texture, Node* node)
    {
        if (const char* inherits = Said(node, "inherits"))
        {
            const char* tainted = nullptr;
            char        locked  = 0;
            Node*       base    = Acquire(inherits, &tainted, &locked);
            if (base && !locked)
            {
                TextureLoad(texture, base);
                Release(inherits);
            }
        }
        RegionLoad(texture, node);
    }
    /// LoadXML_Texture (0x00815F40) and LoadXML_String: the two read a level the same way.
    Widget* MakeTexture(Node* node, Widget* frame)
    {
        const bool string  = _stricmp(node->name, "FontString") == 0;
        Widget&    texture = New(string ? "FontString" : "Texture", frame);
        TextureLoad(texture, node);
        Detour<LoadDetourFn>(string ? "CSimpleFontString::PostLoadXML" : "CSimpleTexture::PostLoadXML")(&texture, nullptr, node, nullptr);
        return &texture;
    }

    /// CSimpleAnimGroup::LoadXML (0x0049A060): its template by calling itself, with the taint in place, then the
    /// animations of the level. The client takes `inherits` as one name: the first one is given here, as an extension
    /// that reads a list gives it.
    void __fastcall OrigGroupLoad(void* object, void*, void* node, void*)
    {
        auto* const group = static_cast<Widget*>(object);
        auto* const level = static_cast<Node*>(node);
        const std::vector<std::string> names = Names(Said(level, "inherits"));
        if (!names.empty())
        {
            const char* tainted = nullptr;
            char        locked  = 0;
            Node*       base    = Acquire(names[0].c_str(), &tainted, &locked);
            if (base && !locked)
            {
                Detour<LoadDetourFn>("CSimpleAnimGroup::LoadXML")(group, nullptr, base, nullptr);
                Release(names[0].c_str());
            }
        }
        if (const char* code = Said(level, "onLoad")) group->onLoad = code;
        for (Node* child = level->child; child; child = child->next)
        {
            if (_stricmp(child->name, "Alpha") != 0 && _stricmp(child->name, "Translation") != 0) continue;
            Widget& anim = New(child->name, group);
            group->parts.push_back(&anim);
            Detour<LoadDetourFn>("CSimpleAnim::LoadXML")(&anim, nullptr, child, nullptr);
        }
    }
    /// CSimpleAnim::LoadXML (0x0049B810): its template through the object's own LoadXML, which calls this one first.
    void __fastcall OrigAnimLoad(void* object, void*, void* node, void*)
    {
        auto* const level = static_cast<Node*>(node);
        if (const char* inherits = Said(level, "inherits"))
        {
            const char* tainted = nullptr;
            char        locked  = 0;
            Node*       base    = Acquire(inherits, &tainted, &locked);
            if (base && !locked)
            {
                Detour<LoadDetourFn>("CSimpleAnim::LoadXML")(object, nullptr, base, nullptr);
                Release(inherits);
            }
        }
    }
    /// CSimpleAnimGroup::PostLoadXML (0x0049C2A0): the PostLoadXML of its animations, then its OnLoad.
    void __fastcall OrigGroupPost(void* object, void*, void*, void*)
    {
        auto* const group = static_cast<Widget*>(object);
        for (Widget* anim : group->parts) Detour<LoadDetourFn>("CSimpleAnim::PostLoadXML")(anim, nullptr, nullptr, nullptr);
        if (!group->onLoad.empty()) Run(group->onLoad, nullptr, true);
    }
    /// LoadXML_AnimGroup (0x00816041, 0x0081604A): the object, LoadXML, PostLoadXML.
    void MakeGroup(Node* node, Widget* region)
    {
        Widget& group = New("AnimationGroup", region);
        Detour<LoadDetourFn>("CSimpleAnimGroup::LoadXML")(&group, nullptr, node, nullptr);
        Detour<LoadDetourFn>("CSimpleAnimGroup::PostLoadXML")(&group, nullptr, node, nullptr);
    }

    /// CSimpleFrame::LoadXML (0x004932C0), with the part of the class: the layers.
    void FrameLoad(Widget& frame, Node* node)
    {
        for (const std::string& name : Names(Said(node, "inherits")))
        {
            const char* tainted = nullptr;
            char        locked  = 0;
            Node*       base    = Acquire(name.c_str(), &tainted, &locked);
            if (!base || locked) continue;
            UnderTaint(tainted, [&] { FrameLoad(frame, base); });
            Release(name.c_str());
        }
        RegionLoad(frame, node);
        if (Node* layers = Child(node, "Layers"))
            for (Node* layer = layers->child; layer; layer = layer->next)
                for (Node* region = layer->child; region; region = region->next) MakeTexture(region, &frame);
    }

    /// CSimpleFrame::LoadXMLInheritance (0x0048F400): the child frames of each level, templates first.
    void FrameChildren(Widget& frame, Node* node)
    {
        for (const std::string& name : Names(Said(node, "inherits")))
        {
            const char* tainted = nullptr;
            char        locked  = 0;
            Node*       base    = Acquire(name.c_str(), &tainted, &locked);
            if (!base || locked) continue;
            UnderTaint(tainted, [&] { FrameChildren(frame, base); });
            Release(name.c_str());
        }
        if (Node* frames = Child(node, "Frames"))
            for (Node* child = frames->child; child; child = child->next)
                Detour<CreateDetourFn>("FrameXML_CreateFrame")(child, &frame, nullptr);
    }

    /// CSimpleFrame::PostLoadXML (0x00490410): the child frames, then OnLoad.
    void __fastcall OrigFramePost(void* frame, void*, void* node, void*)
    {
        auto* const widget = static_cast<Widget*>(frame);
        FrameChildren(*widget, static_cast<Node*>(node));
        if (!widget->onLoad.empty()) Run(widget->onLoad, nullptr, true);
    }

    /// FrameXML_CreateFrame (0x00812FA0): the object, LoadXML, PostLoadXML.
    void* __cdecl OrigCreate(void* node, void* parent, void*)
    {
        auto* const level = static_cast<Node*>(node);
        Widget&     frame = New(level->name, static_cast<Widget*>(parent));
        frame.name = Said(level, "name");
        FrameLoad(frame, level);
        Detour<LoadDetourFn>("CSimpleFrame::PostLoadXML")(&frame, nullptr, node, nullptr);
        return &frame;
    }

    /// An element at the top of a file: the client's, or an addon's.
    Widget& Create(Node* node, const taint::State& in = kClean)
    {
        taint::Set(in);
        return *static_cast<Widget*>(Detour<CreateDetourFn>("FrameXML_CreateFrame")(node, nullptr, nullptr));
    }

    // ---- the code of the client, read where it stands ----------------------------------------------------------
    uintptr_t CallTarget(uintptr_t site)
    {
        const auto* code = reinterpret_cast<const uint8_t*>(site);
        if (code[0] != 0xE8) return 0;
        int32_t relative;
        std::memcpy(&relative, code + 1, sizeof relative);
        return site + 5 + static_cast<uintptr_t>(relative);
    }
    /// Every direct call of `target` in the code of the client.
    std::vector<uintptr_t> CallersOf(uintptr_t target)
    {
        std::vector<uintptr_t> sites;
        for (uintptr_t at = 0x00401000; at < 0x009DE000; ++at)
            if (*reinterpret_cast<const uint8_t*>(at) == 0xE8 && CallTarget(at) == target) sites.push_back(at);
        return sites;
    }
    bool Calls(uintptr_t target, std::vector<uintptr_t> sites) { return CallersOf(target) == sites; }
    /// Whether the code from `from` to `to` writes or reads the cell at `address` by its address.
    bool Names(uintptr_t from, uintptr_t to, uint32_t address)
    {
        for (uintptr_t at = from; at + 4 <= to; ++at)
            if (std::memcmp(reinterpret_cast<const void*>(at), &address, 4) == 0) return true;
        return false;
    }

    void CheckClient()
    {
        // A level of a frame, a texture, a font string: only their three LoadXML call CScriptRegion::LoadXML.
        CHECK(Calls(off::CScriptRegion::LoadXML, { 0x00485FC7, 0x00487484, 0x0049341E }));
        // CSimpleFrame::LoadXML: the template found, read through the object's virtual LoadXML (call edx), the taint
        // found put back, then the template given back; the level's own part comes after.
        CHECK(CallTarget(0x00493338) == off::FrameXML_AcquireHashNode && CallTarget(0x004933D3) == off::FrameXML_ReleaseHashNode);
        CHECK(std::memcmp(reinterpret_cast<const void*>(0x00493393), "\xFF\xD2", 2) == 0);
        CHECK(Names(0x00493370, 0x00493393, off::lua_tainted) && Names(0x004933A4, 0x004933B6, off::lua_tainted));
        // A texture and a font string read their template by calling themselves, with the taint in place: nothing of
        // their code up to the level's own read names lua_tainted.
        CHECK(CallTarget(0x00485F72) == off::FrameXML_AcquireHashNode && CallTarget(0x00485F91) == off::FrameXML_ReleaseHashNode &&
              !Names(off::CSimpleTexture::LoadXML, 0x00485FC7, off::lua_tainted));
        CHECK(CallTarget(0x00487434) == off::FrameXML_AcquireHashNode && CallTarget(0x00487455) == off::FrameXML_ReleaseHashNode &&
              !Names(off::CSimpleFontString::LoadXML, 0x00487484, off::lua_tainted));
        // An animation group calls itself for its template; an animation's five classes call CSimpleAnim::LoadXML,
        // which reads its template through the virtual one: it has no call of itself.
        CHECK(Calls(off::CSimpleAnimGroup::LoadXML, { 0x0049A0AF, 0x0049E4A6, 0x00816041 }) &&
              CallTarget(0x0049A0B5) == off::FrameXML_ReleaseHashNode);
        CHECK(Calls(off::CSimpleAnim::LoadXML, { 0x0049BB13, 0x0049BC20, 0x0049BD33, 0x0049BF13, 0x0049C180 }) &&
              CallTarget(0x0049B863) == off::FrameXML_ReleaseHashNode);
        // Every release of a template in the client: the five readers of a level, the child frames, a control point,
        // and the script functions that make an object from a template.
        CHECK(Calls(off::FrameXML_ReleaseHashNode, { 0x00485F91, 0x00487455, 0x0048F501, 0x004933D3, 0x0049882F, 0x0049A0B5,
                                                     0x0049B863, 0x0049E4C2, 0x004A21B7, 0x004A240F, 0x004A7D60, 0x004A811B,
                                                     0x0081BCA5 }));
        // PostLoadXML: a frame's is called by name from the two classes that have their own, first thing; a texture's
        // and a font string's from the loader of a layer and from the script function, each right after LoadXML and
        // before the release; an animation's only through its table of virtual functions.
        CHECK(Calls(off::CSimpleFrame::PostLoadXML, { 0x0057BEB0, 0x0061FB46 }));
        CHECK(Calls(off::CSimpleTexture::PostLoadXML, { 0x004A21A7, 0x00815F92 }) &&
              Calls(off::CSimpleFontString::PostLoadXML, { 0x004A23FF, 0x00815FF2 }) &&
              Calls(off::CSimpleAnimGroup::PostLoadXML, { 0x0049E4B2, 0x0081604A }) &&
              Calls(off::CSimpleAnim::PostLoadXML, {}) && Calls(off::CSimplePathAnim::PostLoadXML, {}));
        // Who makes a frame: the child frames of a level, a file, the script function, a scroll frame's child.
        CHECK(Calls(off::FrameXML_CreateFrame, { 0x0048F536, 0x008142CA, 0x0081BDDD, 0x0096B952 }));
        // The child frames are made by CSimpleFrame::LoadXMLInheritance, which calls itself for the templates and which
        // PostLoadXML calls (0x00490493) before its two runs of a script, OnLoad then OnShow (0x0049055E, 0x0049058B).
        CHECK(Calls(off::CSimpleFrame::LoadXMLInheritance, { 0x0048F4BE, 0x00490493 }) && CallTarget(0x0049055E) != 0 &&
              CallTarget(0x0049055E) == CallTarget(0x0049058B));
        // DressUpModel and TabardModel are made from PlayerModel: the three names are given to the table of frame
        // types with the function that makes each (0x0052108B to 0x005210B5), which calls the constructor of its
        // class (0x005142DC, 0x0051432C, 0x0051437C), and the two constructors call PlayerModel's first.
        CHECK(std::strcmp(reinterpret_cast<const char*>(0x00A02A9C), "PlayerModel") == 0 &&
              std::strcmp(reinterpret_cast<const char*>(0x00A02A8C), "DressUpModel") == 0 &&
              std::strcmp(reinterpret_cast<const char*>(0x00A02A80), "TabardModel") == 0);
        CHECK(Names(0x00521084, 0x00521095, 0x005142B0) && Names(0x00521084, 0x00521095, 0x00A02A9C) &&
              Names(0x00521095, 0x005210A6, 0x00514300) && Names(0x00521095, 0x005210A6, 0x00A02A8C) &&
              Names(0x005210A9, 0x005210BA, 0x00514350) && Names(0x005210A9, 0x005210BA, 0x00A02A80));
        CHECK(CallTarget(0x005142DC) == 0x00597370 && CallTarget(0x0051432C) == 0x00597B50 && CallTarget(0x0051437C) == 0x00598F50);
        CHECK(CallTarget(0x00597B5A) == 0x00597370 && CallTarget(0x00598F5A) == 0x00597370);
    }
}

// ---- the extension: the four words, written with the SDK's names --------------------------------------------------
namespace
{
    using wxl::XmlCall;
    using wxl::XmlNode;

    wxl::Xml g_xml;
    int      g_linked = 0; ///< levels at Whole or Done that said a parent or a next element
    int      g_radius = 0, g_tries = 0, g_last = 0, g_refused = 0, g_taken = 0, g_denied = 0;
    std::string g_radiusSaid, g_doneAs;

    std::vector<std::string> Split(std::string_view list, const char* cuts)
    {
        std::vector<std::string> parts;
        std::string              one;
        for (const char c : list)
        {
            if (!std::strchr(cuts, c))
            {
                one += c;
                continue;
            }
            if (!one.empty()) parts.push_back(one);
            one.clear();
        }
        if (!one.empty()) parts.push_back(one);
        return parts;
    }

    /// "$parent" is the parent, any other name a field that is a widget.
    wxl::Widget Follow(XmlCall& call, wxl::Widget from, std::string_view path)
    {
        for (const std::string& step : Split(path, "."))
        {
            from = step == "$parent" ? from.Parent() : call.Field(from, step);
            if (!from) break;
        }
        return from;
    }

    void DeclareWords()
    {
        // Declared before the word it runs after: the order is still mixin, then KeyValues.
        CHECK(g_xml.Block("Object", "KeyValues", [](XmlCall& call, XmlNode block) {
            g_order += "keys;";
            for (XmlNode pair : block.Children())
            {
                const std::string_view key = pair.Attribute("key"), value = pair.Attribute("value"), type = pair.Attribute("type");
                if (key.empty()) continue;
                // The scope is the first name that is a table: none is called Missing, and Other is a text.
                const char* const scope = "Missing, Other ,Scope";
                const auto        set   = [&](const auto& name) {
                    bool written = false;
                    if (type == "global") written = call.Set(call.Self(), name, wxl::Global(value), scope);
                    else if (type == "number") written = call.Set(call.Self(), name, std::atof(std::string(value).c_str()), scope);
                    else if (type == "boolean") written = call.Set(call.Self(), name, value == "true", scope);
                    else written = call.Set(call.Self(), name, value, scope);
                    if (!written) ++g_refused;
                };
                if (pair.Attribute("keyType") == "global") set(wxl::Global(key));
                else set(key);
            }
        }, wxl::After("mixin")).HasValue());
        CHECK(g_xml.Attribute("Object", "mixin", [](XmlCall& call, std::string_view value) {
            g_order += "mixin;";
            for (const std::string& name : Split(value, ", ")) call.Mixin(call.Self(), name);
            call.Set(call.Self(), "afterMixin", true);
        }).HasValue());
        CHECK(g_xml.Attribute("Region", "parentArray", [](XmlCall& call, std::string_view value) {
            call.Append(call.Self().Parent(), value, call.Self(), XmlCall::Once);
        }).HasValue());
        CHECK(g_xml.Attribute("Region", "Anchors/Anchor", "relativeKey", [](XmlCall& call, std::string_view value) -> bool {
            ++g_tries;
            if (call.Last()) ++g_last;
            const wxl::Widget target = Follow(call, call.Self(), value);
            if (!target) return false;
            g_order += "anchor;";
            const char* tainted = taint::Now().tainted;
            g_doneAs            = tainted ? tainted : "clean";
            const std::string point(call.Node().Attribute("point"));
            call.Call(call.Self(), "SetPoint", point, target, point, 0, 0);
            return true;
        }, wxl::When::Done, wxl::Early()).HasValue());
        CHECK(g_xml.Attribute("Frame", "radius", [](XmlCall& call, std::string_view value) {
            ++g_radius;
            g_linked += call.Level().Parent() || call.Level().Next() ? 1 : 0;
            g_radiusSaid = std::string(value) + (call.Secure() ? "/secure" : "/tainted");
            g_order += "radius;";
        }, wxl::When::Whole).HasValue());
        CHECK(g_xml.Attribute("Frame", "settled", [](XmlCall& call, std::string_view) {
            const char* tainted = taint::Now().tainted;
            g_order += std::string("settled:") + (tainted ? tainted : "clean") + ";";
            g_linked += call.Level().Parent() || call.Level().Next() ? 1 : 0;
        }, wxl::When::Done).HasValue());

        // The moments of one level: a region made in the level finds what the frame's words at Base wrote.
        CHECK(g_xml.Attribute("Texture", "probe", [](XmlCall& call, std::string_view) {
            g_order += call.Field(call.Self().Parent(), "Marked") ? "probe:found;" : "probe:early;";
        }).HasValue());
        CHECK(g_xml.Attribute("Frame", "marks", [](XmlCall& call, std::string_view) {
            g_order += "marks;";
            call.Set(call.Self(), "Marked", call.Self());
        }, wxl::When::Base).HasValue());
        CHECK(g_xml.Attribute("Frame", "late", [](XmlCall&, std::string_view) { g_order += "late;"; }, wxl::When::After).HasValue());
        // The method of the type, whatever the widget has under its name.
        CHECK(g_xml.Attribute("Region", "typed", [](XmlCall& call, std::string_view point) {
            call.CallOfType(call.Self(), "SetPoint", point, call.Self().Parent());
        }, wxl::When::Done).HasValue());
        // The same with the error in the log alone; what the word writes after it says whose code raised.
        CHECK(g_xml.Attribute("Region", "logged", [](XmlCall& call, std::string_view point) {
            const bool returned = point == "own" ? call.Call(wxl::Logged(), call.Self(), "Own")
                                                 : call.CallOfType(wxl::Logged(), call.Self(), "SetPoint", point, call.Self().Parent());
            call.Set(call.Self(), "afterCall", returned);
        }, wxl::When::Done).HasValue());
        // The names of an `inherits` after the first, which the client is not given.
        CHECK(g_xml.Attribute("AnimationGroup", "inherits", [](XmlCall& call, std::string_view list) {
            const std::vector<std::string> names = Split(list, ", ");
            for (size_t i = 1; i < names.size(); ++i) (call.Template(names[i]) ? g_taken : g_denied) += 1;
        }, wxl::TakesOver()).HasValue());
        CHECK(g_xml.Attribute("Object", "lateTemplate", [](XmlCall& call, std::string_view name) {
            if (!call.Template(name)) ++g_denied;
        }, wxl::When::Done).HasValue());
        CHECK(g_xml.Attribute("Object", "extraTemplate", [](XmlCall& call, std::string_view name) {
            (call.Template(name) ? g_taken : g_denied) += 1;
        }).HasValue());

        // Refused: the same word on a base and on a type made from it, a word of the client, a loop, Early elsewhere.
        const auto nothing = [](XmlCall&, std::string_view) {};
        CHECK(g_xml.Attribute("Frame", "mixin", nothing).Code() == wxl::Error::Denied);
        CHECK(g_xml.Attribute("Button", "RADIUS", nothing).Code() == wxl::Error::Denied);
        CHECK(g_xml.Attribute("Texture", "radius", nothing).HasValue()); // no base of the other: both hold
        CHECK(g_xml.Attribute("Region", "parentKey", nothing).Code() == wxl::Error::Denied);
        CHECK(g_xml.Attribute("Region", "parentKey", nothing, wxl::TakesOver()).HasValue());
        CHECK(g_xml.Attribute("Frame", "first", nothing, wxl::After("second")).HasValue());
        CHECK(g_xml.Attribute("Frame", "second", nothing, wxl::After("first")).Code() == wxl::Error::InvalidArgument);
        CHECK(g_xml.Attribute("Frame", "early", nothing, wxl::Early()).Code() == wxl::Error::InvalidArgument);
        CHECK(g_xml.Attribute("Frame", "Bad//Path", "x", nothing).Code() == wxl::Error::InvalidArgument);
    }

    void __cdecl TNote(WXL_ScriptCall*)
    {
        const char* tainted = taint::Now().tainted;
        g_ranAs             = tainted ? tainted : "clean";
    }
    bool g_is = false;
    void __cdecl TIs(WXL_ScriptCall* call) { g_is = wxl::runtime::script::Api()->Bool(call, 1) != 0; }
    void __cdecl TFail(WXL_ScriptCall* call) { wxl::runtime::script::Api()->Fail(call, "refused"); }
    void __cdecl TMark(WXL_ScriptCall* call)
    {
        uint32_t    size = 0;
        const char* text = wxl::runtime::script::Api()->Text(call, 1, &size);
        g_order += std::string(text ? text : "?") + ";";
    }

    std::function<void()> g_inner; ///< what T_Inner does
    void __cdecl TInner(WXL_ScriptCall*) { g_inner(); }

    std::function<void()> g_protected;
    int __cdecl           RunProtected(void*)
    {
        g_protected();
        return 0;
    }
    /// Runs `body` in a lua_pcall of the client: a script error inside jumps out of it. Its text, "" when there was none.
    std::string Protected(std::function<void()> body)
    {
        const int base = gs::ArgCount(g_state);
        g_protected    = std::move(body);
        Native<off::lua_pushcclosureFn>(off::lua_pushcclosure)(g_state, reinterpret_cast<void*>(&RunProtected), 0);
        const int   status = gs::PCall(g_state, 0, 0, 0);
        std::string text   = status == 0 ? "" : gs::ToString(g_state, -1);
        gs::SetTop(g_state, base);
        return text;
    }
    /// Runs `body` further down the stack, over a place written anew.
    [[gnu::noinline]] void Deeper(const std::function<void()>& body)
    {
        volatile char room[0x8000];
        for (size_t i = 0; i < sizeof room; ++i) room[i] = 0x5A;
        body();
        room[0] = room[1];
    }

    /// host/XmlSteps.hpp and host/DrawingSteps.hpp in this client's Lua, with its base library: what each function hands out, and as
    /// whose.
    void CheckSteps()
    {
        Native<off::lua_pushcclosureFn>(off::lua_pushcclosure)(g_state, reinterpret_cast<void*>(off::luaopen_base), 0);
        CHECK(gs::PCall(g_state, 0, 0, 0) == 0);
        gs::PushString(g_state, "n8");
        gs::PushNumber(g_state, 8);
        gs::RawSet(g_state, gs::kGlobalsIndex);
        // The client reads a number of a script with a part of its runtime this test does not start: each is a global here.
        const auto named = [](const char* source) {
            std::string text;
            for (const char* at = source; *at; ++at)
            {
                const char before = at == source ? ' ' : at[-1];
                if (*at >= '0' && *at <= '9' && !std::isalnum(static_cast<unsigned char>(before))) text += 'n';
                text += *at;
            }
            return text;
        };
        CHECK(Run(named(wxl::host::kXmlSteps)) == "ok");
        Widget& out = New("Frame", nullptr); // its table is the one the answers are written in
        gs::PushString(g_state, "Out");
        wxl::script::PushWidgetTable(g_state, wxl::script::WidgetOf(&out));
        gs::RawSet(g_state, gs::kGlobalsIndex);
        const auto taken = [&](const char* step, int index) {
            CHECK(Run("Out[n1] = nil Out[n2] = nil Out[n3] = nil") == "ok" && Run(step) == "ok");
            const taint::State found = taint::Now();
            taint::Set(kClean);
            gs::RawGetI(g_state, gs::kRegistryIndex, out.ref);
            taint::Set(taint::State{ nullptr, 1, 0 });
            gs::RawGetI(g_state, -1, index);
            const char* const told = taint::Now().tainted;
            taint::Set(kClean);
            const int   type = gs::Type(g_state, -1);
            std::string said = type == 4 ? gs::ToString(g_state, -1) : type == 3 ? std::to_string(static_cast<int>(gs::ToNumber(g_state, -1))) :
                               type == 1 ? (gs::ToBoolean(g_state, -1) ? "true" : "false") : type == 0 ? "nil" : "?";
            gs::SetTop(g_state, -3);
            taint::Set(found);
            return said + (told ? std::string("/") + told : "/clean");
        };
        CHECK(Run("Looked = { own = 'mine', taken = 'x' } Behind = setmetatable({}, { __index = Looked }) "
                  "Acting = setmetatable({}, { __index = { Good = function() end, Bad = function() error('broken') end, Use = function() local field = Theirs.Field error('used') end } }) "
                  "Theirs = {}") == "ok");
        CHECK(Run("Looked.wrote = 't' Looked.taken = nil Theirs.Field = nil", "AddonA") == "ok");
        // The nil last: a table that grows leaves its nils behind, and what they tell with them.
        // A nil an addon wrote is said to be the addon's, by a read and by a look through a scope.
        CHECK(taken("WXL_XmlSteps[n1](Out, Looked, 'taken')", 1) == "nil/AddonA");
        CHECK(taken("WXL_XmlSteps[n2](Out, Looked, 'taken')", 1) == "nil/AddonA");
        CHECK(taken("WXL_XmlSteps[n2](Out, Behind, 'taken')", 1) == "nil/AddonA");
        CHECK(taken("WXL_XmlSteps[n2](Out, Behind, 'absent')", 1) == "nil/clean");
        CHECK(taken("WXL_XmlSteps[n2](Out, Behind, 'own')", 1) == "mine/clean" && taken("WXL_XmlSteps[n2](Out, Behind, 'wrote')", 1) == "t/AddonA");
        // A method that returns, one that raises, one that raises on a value of an addon.
        const std::string call = "WXL_XmlSteps[n5](Out, Acting, ", caught = ", true, true)";
        CHECK(taken((call + "'Good'" + caught).c_str(), 1) == "1/clean" && taken((call + "'Good', true, false)").c_str(), 1) == "1/clean");
        CHECK(taken((call + "'Bad'" + caught).c_str(), 1) == "0/clean" && taken((call + "'Bad'" + caught).c_str(), 2) == "true/clean" &&
              taken((call + "'Bad'" + caught).c_str(), 3).find("broken/clean") != std::string::npos);
        CHECK(Run(call + "'Bad', true, false)") == "error");
        CHECK(taken((call + "'Use'" + caught).c_str(), 2) == "true/AddonA" &&
              taken((call + "'Use'" + caught).c_str(), 3).find("/AddonA") != std::string::npos);

        // The two of wxl.drawing: a combat as the client's own function tells it, whatever an addon puts in its place after,
        // and the level of a frame by the method of its type, whatever the frame holds under that name.
        CHECK(Run("Combat = nil InCombatLockdown = function() if Combat then return n1 end return nil end") == "ok");
        CHECK(Run(named(wxl::host::kDrawingSteps)) == "ok" && Run("InCombatLockdown = function() return nil end", "AddonA") == "ok");
        CHECK(taken("WXL_DrawingSteps[n1](Out)", 1) == "0/clean");
        CHECK(taken("Combat = true WXL_DrawingSteps[n1](Out)", 1) == "1/clean");
        CHECK(Run("Framed = setmetatable({ GetFrameLevel = function() return n1 end }, { __index = { GetFrameLevel = function(self) return self.level end } }) "
                  "Framed.level = n5") == "ok");
        CHECK(taken("WXL_DrawingSteps[n2](Out, Framed)", 1) == "5/clean");
        CHECK(taken("WXL_DrawingSteps[n2](Out, Looked)", 1) == "nil/clean" && taken("WXL_DrawingSteps[n2](Out, Acting)", 1) == "nil/clean");
        // An addon that takes the place of the method in the type of the frame runs as itself there, never as the client.
        CHECK(Run("getmetatable(Framed).__index.GetFrameLevel = function() Ran = 'yes' return n3 end", "AddonA") == "ok");
        CHECK(taken("WXL_DrawingSteps[n2](Out, Framed)", 1) == "3/AddonA" && taken("Out[n1] = Ran", 1) == "yes/AddonA");
        // Without the client's function there is no answer, and no error.
        CHECK(Run("InCombatLockdown = nil") == "ok" && Run(named(wxl::host::kDrawingSteps)) == "ok");
        CHECK(taken("WXL_DrawingSteps[n1](Out)", 1) == "nil/clean");
    }

    /// How many lines of the core's log hold the text.
    int Times(const char* text);

    /// The table of the methods every type has here, and the globals of the tests: made by the client's own code.
    void Prepare()
    {
        CHECK(Run("Methods = { SetPoint = function(self, point, target) self.anchoredTo = target self.anchorPoint = point "
                  "T_Note() end } MethodsMeta = { __index = Methods } "
                  "M = { Hello = function() end, kind = 'mixed' } Scope = { Inner = { deep = 'scoped' } } "
                  "Plain = { Inner = { deep = 'global' } } Other = 'other'") == "ok");
        gs::PushString(g_state, "MethodsMeta");
        gs::RawGet(g_state, gs::kGlobalsIndex);
        g_methods = gs::Ref(g_state, gs::kRegistryIndex);
    }

    /// An interface load, as the script registry's detour of FrameXML_CreateFrames sees it: the added functions are
    /// written into the state.
    void LoadInterface()
    {
        Native<off::FrameXML_CreateFramesFn>(reinterpret_cast<uintptr_t>(g_hooks["FrameXML_CreateFrames"].detour))(
            "Interface\\FrameXML\\FrameXML.toc", nullptr, nullptr, nullptr);
    }

    std::string g_logPath;
    /// Whether the core's log holds the text.
    bool Logged(const char* text)
    {
        std::ifstream file(g_logPath, std::ios::binary);
        const std::string all((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        return all.find(text) != std::string::npos;
    }

    int Times(const char* text)
    {
        std::ifstream file(g_logPath, std::ios::binary);
        const std::string all((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        int count = 0;
        for (size_t at = all.find(text); at != std::string::npos; at = all.find(text, at + 1)) ++count;
        return count;
    }

    // ---- the files ------------------------------------------------------------------------------------------------

    /// The blocks of the client's allocator and of its C runtime, which is not started here, taken from this process.
    struct Block
    {
        size_t      size;
        std::string file;
    };
    std::map<void*, Block> g_blocks;
    int                    g_wrongFrees = 0;
    void* __stdcall StormAlloc(size_t size, const char* file, int, uint32_t flags)
    {
        void* const block = std::malloc(size + 16);
        std::memset(block, flags & 8 ? 0 : 0xCD, size + 16); // SMEM_FLAG_ZEROMEMORY
        g_blocks[block] = Block{ size, file ? file : "" };
        return block;
    }
    int __stdcall StormFree(void* block, const char*, int, uint32_t)
    {
        const auto found = g_blocks.find(block);
        if (found == g_blocks.end()) return ++g_wrongFrees, 0;
        std::memset(block, 0xDD, found->second.size);
        g_blocks.erase(found);
        std::free(block);
        return 1;
    }
    void* __stdcall StormReAlloc(void* block, size_t size, const char* file, int line, uint32_t flags)
    {
        if (flags & 0x10) return nullptr; // SMEM_FLAG_REALLOC_IN_PLACE_ONLY: the caller moves by itself
        void* const made = StormAlloc(size, file, line, flags);
        if (block)
        {
            std::memcpy(made, block, std::min(size, g_blocks[block].size));
            StormFree(block, nullptr, 0, 0);
        }
        return made;
    }
    /// The blocks a file leaves behind: its tree, its texts and its attributes, and not the pool of nodes nor the kept names.
    size_t Held()
    {
        size_t count = 0;
        for (const auto& [block, one] : g_blocks)
            if (one.file != ".?AVXMLNode@@" && one.file.find("RCString") == std::string::npos && one.file != ".PAX") ++count;
        return count;
    }
    /// The nodes the client's pool gave out and the ones waiting in its list.
    size_t FreeNodes()
    {
        size_t count = 0;
        for (void* node = wxl::game::Read<void*>(0x00D3F714); node; node = static_cast<Node*>(node)->next) ++count;
        return count;
    }
    size_t MadeNodes() { return wxl::game::Read<uint32_t>(0x00D3F718 + 8); }

    using ProcessFn = void(__cdecl*)(const char* file, void* wrapper, void* checksum, void* status);
    using LoadXmlFn = void*(__cdecl*)(const char* file, void* checksum, void* status);
    using FileFn    = int(__cdecl*)(const char* file, void* wrapper, void* checksum, void* status);
    using BufferFn  = int(__cdecl*)(const char* text, size_t size, const char* name, void* status, void* wrapper);
    template <class Fn>
    Fn Chain(const char* name, Fn original) { return g_hooks.count(name) ? Detour<Fn>(name) : original; }

    std::map<std::string, std::string> g_disk;     ///< the files, by name
    std::string                        g_loaded;   ///< the tree FrameXML_ProcessFile went on with
    std::string                        g_compiled; ///< the text FrameScript_ExecuteBuffer compiled
    std::function<void()>              g_during;   ///< what the client's function does meanwhile: a script that runs
    bool                               g_jumps = false; ///< a script error leaves FrameXML_ProcessFile before the file is read
    int                                g_marker = 0;    ///< the wrapper: a value on the script stack, found by its place

    xmlrules::Element Written(Node* node)
    {
        xmlrules::Element one{ node->name, node->text ? node->text : "", {}, {} };
        CHECK(node->text ? std::strlen(node->text) == node->textSize : node->textSize == 0);
        for (uint32_t i = 0; i < node->count; ++i) one.attributes.emplace_back(node->attributes[i].name, node->attributes[i].value);
        for (Node* child = node->child; child; child = child->next)
        {
            CHECK(child->parent == node);
            one.children.push_back(Written(child));
        }
        return one;
    }

    void __cdecl OrigProcess(const char* file, void* wrapper, void* checksum, void* status)
    {
        const char* const dot = std::strrchr(file, '.');
        if (g_jumps)
        {
            gs::PushString(g_state, "jumped");
            Native<int(__cdecl*)(void*)>(off::lua_error)(g_state);
        }
        if (dot && !_stricmp(dot, ".lua"))
        {
            Chain<FileFn>("FrameScript_ExecuteFile", &OrigFile)(file, wrapper, checksum, status);
            return;
        }
        void* const tree = Chain<LoadXmlFn>("FrameXML_LoadXML", &OrigLoad)(file, checksum, status);
        if (!tree) return;
        Node* const root = *static_cast<Node**>(tree);
        CHECK(!root->parent && !root->next);
        g_loaded = xmlrules::Written(Written(root));
        if (g_during) g_during();
        Native<void(__cdecl*)(void*)>(off::XMLTree_Free)(tree);
    }
    void* __cdecl OrigLoad(const char* file, void*, void*)
    {
        const auto found = g_disk.find(file);
        if (found == g_disk.end()) return nullptr;
        return Native<void*(__cdecl*)(const char*, size_t)>(off::XMLTree_Load)(found->second.data(), found->second.size());
    }
    int __cdecl OrigFile(const char* file, void* wrapper, void*, void* status)
    {
        const std::string       name = std::string("@") + file;
        // No byte after them may be read; none for an empty file.
        const std::vector<char> bytes(g_disk[file].begin(), g_disk[file].end());
        return Chain<BufferFn>("FrameScript_ExecuteBuffer", &OrigBuffer)(bytes.empty() ? nullptr : bytes.data(), bytes.size(), name.c_str(), status, wrapper);
    }
    int __cdecl OrigBuffer(const char* text, size_t size, const char*, void*, void* wrapper)
    {
        g_compiled.assign(text ? text : "", size);
        // Its place on the stack is what the client goes by.
        if (wrapper) CHECK(gs::Type(g_state, -1) == 3 && gs::ToNumber(g_state, -1) == *static_cast<int*>(wrapper));
        if (g_during) g_during();
        return 1;
    }

    /// The client loads a file that a table of contents names, as `in`: the globals of the taint, the script stack and the
    /// threshold of the collector are as found after it.
    void LoadFile(const char* file, const std::string& text, const taint::State& in)
    {
        g_disk[file] = text;
        const taint::State found = taint::Now();
        const owners::Id   owner = owners::Current(); // an extension, when its function has the file loaded
        int                marker = ++g_marker;
        gs::PushNumber(g_state, marker);
        const int      top       = gs::ArgCount(g_state);
        const auto     threshold = [] { return wxl::game::Read<uint32_t>(wxl::game::Read<uintptr_t>(reinterpret_cast<uintptr_t>(g_state) + 0x14) + 0x40); };
        const uint32_t pace      = threshold();
        taint::Set(in);
        Chain<ProcessFn>("FrameXML_ProcessFile", &OrigProcess)(file, &marker, nullptr, nullptr);
        const taint::State left = taint::Now();
        CHECK(left.tainted == in.tainted && left.expected == in.expected && left.closure == in.closure);
        CHECK(gs::ArgCount(g_state) == top && threshold() == pace && owners::Current() == owner);
        gs::SetTop(g_state, top - 1);
        taint::Set(found);
    }

    WXL_XmlFileFn   g_onFile[3];
    WXL_XmlSourceFn g_onSource[3];
    void (*g_onWord)(WXL_XmlCall* call) = nullptr;
    owners::Id      g_hearers[3];

    // ---- the hooks of the loader --------------------------------------------------------------------------------------

    std::string g_seen; ///< who was called for a file, in order

    /// Another extension's own hooks on the four functions, at the priority every hook has by default.
    template <int N>
    struct Others
    {
        inline static ProcessFn process = nullptr;
        inline static LoadXmlFn load    = nullptr;
        inline static FileFn    file    = nullptr;
        inline static BufferFn  buffer  = nullptr;

        static std::string Name() { return "other" + std::to_string(N); }
        static void __cdecl Process(const char* name, void* wrapper, void* checksum, void* status)
        {
            // It has a file of its own read before the client's.
            g_disk["Own.xml"] = "<Own/>";
            void* const tree  = Chain<LoadXmlFn>("FrameXML_LoadXML", &OrigLoad)("Own.xml", nullptr, nullptr);
            Native<void(__cdecl*)(void*)>(off::XMLTree_Free)(tree);
            process(name, wrapper, checksum, status);
        }
        static void* __cdecl Load(const char* name, void* checksum, void* status)
        {
            void* const tree = load(name, checksum, status);
            g_seen += Name() + ":" + (*static_cast<Node**>(tree))->name + ";";
            return tree;
        }
        static int __cdecl File(const char* name, void* wrapper, void* checksum, void* status)
        {
            Chain<BufferFn>("FrameScript_ExecuteBuffer", &OrigBuffer)("own", 3, "@Own.lua", nullptr, nullptr);
            return file(name, wrapper, checksum, status);
        }
        static int __cdecl Buffer(const char* text, size_t size, const char* name, void* status, void* wrapper)
        {
            g_seen += Name() + ":" + std::string(text, size) + ";";
            const std::string more = std::string(text, size) + std::to_string(N);
            return buffer(more.data(), more.size(), name, status, wrapper);
        }
        static owners::Id Hook()
        {
            const owners::Id owner = owners::Add(Name().c_str());
            owners::Run(owner, "start", [] {
                const auto hook = [](const char* name, uintptr_t address, auto detour, auto* original) {
                    CHECK(wxl::hook::Install(name, reinterpret_cast<void*>(address), reinterpret_cast<void*>(detour), reinterpret_cast<void**>(original), 0, false));
                };
                hook("FrameXML_ProcessFile", off::FrameXML_ProcessFile, &Process, &process);
                hook("FrameXML_LoadXML", off::FrameXML_LoadXML, &Load, &load);
                hook("FrameScript_ExecuteFile", off::FrameScript_ExecuteFile, &File, &file);
                hook("FrameScript_ExecuteBuffer", off::FrameScript_ExecuteBuffer, &Buffer, &buffer);
            });
            return owner;
        }
    };

    void CheckHooks(const WXL_XmlApi* api)
    {
        owners::OnDisable("hooks", &DropOwner);
        const auto parties = [](const char* name) { return g_hooks.count(name) ? g_hooks[name].parties.size() : 0; };
        const auto refused = [] { return Times("could not be hooked"); };
        const auto failed  = [] { return Times("could not be enabled"); };

        static const WXL_XmlFileFn   onFile   = [](WXL_XmlFile* file) {
            g_seen += std::string(static_cast<const char*>(file->user)) + ":" + file->file + ";";
            xmlrules::X->NodeSetName(file->root, "Told");
        };
        static const WXL_XmlSourceFn onSource = [](WXL_XmlSource* source) {
            g_seen += std::string(static_cast<const char*>(source->user)) + ":" + source->file + ":" + std::string(source->text, source->size) + ";";
            xmlrules::X->SourceSetText(source, "told", 4);
        };
        xmlrules::X = api;

        // The first to ask, between two extensions that hook the same functions. An enable that fails, for a hook of anybody,
        // answers no this time only: the next one that asks is heard, and each function is hooked once.
        const owners::Id before = Others<1>::Hook();
        const owners::Id first = owners::Add("asks first"), second = owners::Add("asks next");
        owners::Run(first, "start", [&] {
            g_unenabled = 1;
            CHECK(api->OnFile(onFile, const_cast<char*>("first")) == WXL_E_UNSUPPORTED && owners::Current() == first && g_enabled == 1 && failed() == 1);
            CHECK(api->OnFile(onFile, const_cast<char*>("first")) == WXL_OK && owners::Current() == first && g_enabled == 2);
            CHECK(parties("FrameXML_ProcessFile") == 2 && parties("FrameXML_LoadXML") == 2 && parties("FrameScript_ExecuteBuffer") == 1);
            g_unenabled = 1;
            CHECK(api->OnSource(onSource, const_cast<char*>("first")) == WXL_E_UNSUPPORTED && g_enabled == 3 && failed() == 2);
            CHECK(api->OnSource(onSource, const_cast<char*>("first")) == WXL_OK && g_enabled == 4);
            CHECK(parties("FrameScript_ExecuteFile") == 2 && parties("FrameScript_ExecuteBuffer") == 2 && refused() == 0);
        });
        const owners::Id after = Others<2>::Hook();
        owners::Run(second, "start", [&] {
            CHECK(api->OnFile(onFile, const_cast<char*>("next")) == WXL_OK && api->OnSource(onSource, const_cast<char*>("next")) == WXL_OK && g_enabled == 4);
        });

        // Whoever hooked first, the tree the others are given is the one the functions left, and the text is the one given
        // before they add to it. What they have read or run themselves is told to nobody.
        const auto load = [] {
            g_seen.clear();
            LoadFile("Hooks.xml", "<Ui/>", kClean);
            CHECK(g_loaded == "<Told/>");
        };
        const auto run = [] {
            g_seen.clear();
            LoadFile("Hooks.lua", "x", kClean);
        };
        const std::string own = "other2:Own;other1:Own;";
        load();
        CHECK(g_seen == own + own + "first:Hooks.xml;next:Hooks.xml;other2:Told;other1:Told;");
        run();
        CHECK(g_seen == own + own + "other1:own;other2:own1;other1:own;other2:own1;first:Hooks.lua:x;next:Hooks.lua:told;other1:told;other2:told1;" && g_compiled == "told12");

        // The first one gone, with the hooks it made: the next one still hears.
        owners::Disable(before, "the test");
        owners::Disable(after, "the test");
        owners::Disable(first, "the test");
        load();
        CHECK(g_seen == "next:Hooks.xml;");
        run();
        CHECK(g_seen == "next:Hooks.lua:x;" && g_compiled == "told");
        owners::Disable(second, "the test");
        for (const char* name : { "FrameXML_ProcessFile", "FrameXML_LoadXML", "FrameScript_ExecuteFile", "FrameScript_ExecuteBuffer" }) CHECK(parties(name) == 1);
        g_seen.clear();
    }

    void CheckFiles()
    {
        const WXL_XmlApi* const    api = xml::Api();
        const WXL_ScriptApi* const scripts = wxl::runtime::script::Api();
        // The client: who parses a file and who compiles one.
        CHECK(Calls(off::FrameXML_LoadXML, { 0x00813FEC, 0x0084D27A }) && Calls(off::FrameScript_ExecuteBuffer, { 0x008190A4 }) &&
              CallTarget(0x00813FD5) == off::FrameScript_ExecuteFile);

        stock::Stub(off::SMemAlloc, reinterpret_cast<const void*>(&StormAlloc));
        stock::Stub(off::SMemFree, reinterpret_cast<const void*>(&StormFree));
        stock::Stub(0x0076E5E0, reinterpret_cast<const void*>(&StormReAlloc)); // SMemReAlloc
        stock::Stub(0x00415074, reinterpret_cast<const void*>(static_cast<void*(__cdecl*)(size_t)>(&std::malloc)));
        stock::Stub(0x00416A95, reinterpret_cast<const void*>(static_cast<void*(__cdecl*)(void*, size_t)>(&std::realloc)));
        stock::Stub(0x00412FC7, reinterpret_cast<const void*>(static_cast<void(__cdecl*)(void*)>(&std::free)));
        // What the constructor of the pool of nodes writes at the start of the client: the size of one, how many a block.
        wxl::game::Write<uint32_t>(off::XMLNode::s_allocator, sizeof(Node));
        wxl::game::Write<uint32_t>(off::XMLNode::s_allocator + 4, 32);

        // Nobody hears: nothing of the loader is hooked, and a file is loaded as it is.
        const char* const kHooks[] = { "FrameXML_ProcessFile", "FrameXML_LoadXML", "FrameScript_ExecuteFile", "FrameScript_ExecuteBuffer" };
        for (const char* hook : kHooks) CHECK(!g_hooks.count(hook));
        LoadFile("Plain.xml", "<Ui>\n<Frame name='A'/></Ui>", kClean);
        CHECK(g_loaded == "<Ui><Frame name='A'/></Ui>" && g_enabled == 0 && Held() == 0 && FreeNodes() == MadeNodes() && FreeNodes() == 2);

        CheckHooks(api);
        static const int enabled = g_enabled;

        for (int i = 0; i < 3; ++i) g_hearers[i] = owners::Add(("hears-" + std::to_string(i)).c_str());
        CHECK(api->OnFile(nullptr, nullptr) == WXL_E_INVALID_ARGUMENT && api->OnSource(nullptr, nullptr) == WXL_E_INVALID_ARGUMENT);
        for (int i = 0; i < 3; ++i)
            owners::Run(g_hearers[i], "start", [api, i] {
                static const WXL_XmlFileFn onFile = [](WXL_XmlFile* file) {
                    if (const auto fn = *static_cast<WXL_XmlFileFn*>(file->user)) fn(file);
                };
                static const WXL_XmlSourceFn onSource = [](WXL_XmlSource* source) {
                    if (const auto fn = *static_cast<WXL_XmlSourceFn*>(source->user)) fn(source);
                };
                const owners::Id self = owners::Current();
                CHECK(api->OnFile(onFile, &g_onFile[i]) == WXL_OK && owners::Current() == self);
                CHECK(api->OnSource(onSource, &g_onSource[i]) == WXL_OK && g_enabled == enabled);
                if (i) return;
                WXL_XmlWord word{};
                word.structSize = sizeof word;
                word.kind       = WXL_XML_ATTRIBUTE;
                word.type       = "Frame";
                word.name       = "filed";
                word.when       = WXL_XML_AFTER;
                word.fn         = [](WXL_XmlCall* call) {
                    if (g_onWord) g_onWord(call);
                    return WXL_XML_HANDLED;
                };
                CHECK(api->Declare(&word) == WXL_OK);
            });

        // What each core promises, as an addon's code that has the files loaded: a scope open, a closure marked.
        static const taint::State kLoads{ "Loads", 1, 1 };
        xmlrules::Bench bench;
        bench.xml     = api;
        bench.onWord  = &g_onWord;
        bench.element = [] {
            const taint::State found = taint::Now();
            Create(El("Frame", { { "filed", "x" } }));
            taint::Set(found);
        };
        bench.guarded = [](void (*fn)()) {
            const taint::State found = taint::Now();
            const std::string  text  = Protected(fn);
            taint::Set(found);
            return text;
        };
        for (int i = 0; i < 3; ++i) bench.onFile[i] = &g_onFile[i], bench.onSource[i] = &g_onSource[i];
        bench.load = [](const char* file, const std::string& text) {
            LoadFile(file, text, kLoads);
            return g_loaded;
        };
        bench.run = [](const char* file, const std::string& text) {
            LoadFile(file, text, kLoads);
            return g_compiled;
        };
        bench.raise = [](const char* text) {
            gs::PushString(g_state, text);
            Native<int(__cdecl*)(void*)>(off::lua_error)(g_state);
        };
        bench.taint   = [] { return std::string(taint::Now().tainted ? taint::Now().tainted : ""); };
        bench.logged  = [](const std::string& text) { return Times(text.c_str()); };
        bench.running = [](int i) { return owners::Running(g_hearers[i]); };
        bench.check   = [](bool passed, const char* what) { stock::Check(passed, what); };
        xmlrules::g_bench = &bench;
        xmlrules::X       = api;
        xmlrules::CheckFiles();
        // Nothing of a file outlives it: what was added and copied, what was taken out, what an error or a nested file left.
        CHECK(Held() == 0 && FreeNodes() == MadeNodes() && g_wrongFrees == 0);
        xmlrules::CheckSources();
        CHECK(Held() == 0 && g_wrongFrees == 0);
        xmlrules::CheckWords();
        CHECK(Held() == 0 && FreeNodes() == MadeNodes() && g_wrongFrees == 0 && xml::OpenLevels() == 0 && xml::Waiting() == 0);

        // The key bindings are parsed by the same function and are not told, from a script an interface file runs either.
        static int heard = 0;
        g_onFile[0]   = [](WXL_XmlFile*) { ++heard; };
        g_onSource[0] = [](WXL_XmlSource*) { ++heard; };
        const auto bindings = [] {
            g_disk["Bindings.xml"] = "<Bindings/>";
            void* const tree = Detour<LoadXmlFn>("FrameXML_LoadXML")("Bindings.xml", nullptr, nullptr);
            CHECK(tree != nullptr);
            Native<void(__cdecl*)(void*)>(off::XMLTree_Free)(tree);
            // Nor is a text an extension or the core runs.
            CHECK(Detour<BufferFn>("FrameScript_ExecuteBuffer")("return", 6, "@A.lua", nullptr, nullptr) == 1);
        };
        bindings();
        CHECK(heard == 0);
        g_during = [&] {
            const auto once = std::exchange(g_during, nullptr);
            bindings();
        };
        LoadFile("Loads.xml", "<Ui/>", kClean);
        CHECK(heard == 1 && !g_during);
        g_during = [&] {
            const auto once = std::exchange(g_during, nullptr);
            bindings();
        };
        LoadFile("Loads.LUA", "x", kClean);
        CHECK(heard == 2);
        // A load a script error left before the file was read, then another one: nothing takes it for the first.
        g_jumps = true;
        CHECK(Protected([] { Detour<ProcessFn>("FrameXML_ProcessFile")("Jumps.xml", nullptr, nullptr, nullptr); }) == "jumped");
        g_jumps = false;
        taint::Set(kClean);
        bindings();
        Deeper(bindings);
        CHECK(heard == 2);
        LoadFile("Loads.xml", "<Ui/>", kClean);
        CHECK(heard == 3);
        // One that is absent, and one the parser refuses.
        g_disk.erase("Absent.xml");
        Detour<ProcessFn>("FrameXML_ProcessFile")("Absent.xml", nullptr, nullptr, nullptr);
        LoadFile("Broken.xml", "<Ui><A></Ui>", kClean);
        CHECK(heard == 3 && Held() == 0);

        // ---- the security of a function: a script it runs is its own, and no finalizer of an addon runs in it --------
        CHECK(Run("function Theirs() T_Note() end", "AnAddon") == "ok" && Run("function Ours() T_Note() end") == "ok");
        static wxl::ScriptFunction theirs, ours;
        owners::Run(g_hearers[0], "keep", [&] {
            CHECK(scripts->AddFunction("T_Hold", [](WXL_ScriptCall* call) {
                (theirs ? ours : theirs) = wxl::ScriptCall(wxl::runtime::script::Api(), call).Function(1);
            }) == WXL_OK);
        });
        // One run each: what follows the read of an addon's function in a run is that addon's.
        CHECK(Run("T_Hold(Theirs)") == "ok" && Run("T_Hold(Ours)") == "ok");
        static std::string ran;
        ran.clear();
        g_onFile[0] = [](WXL_XmlFile*) {
            for (const wxl::ScriptFunction* one : { &theirs, &ours })
            {
                CHECK(one->Call());
                ran += g_ranAs + ";" + (taint::Now().tainted ? "tainted" : "clean") + ";";
            }
            CHECK(wxl::game::Read<uint32_t>(wxl::game::Read<uintptr_t>(reinterpret_cast<uintptr_t>(g_state) + 0x14) + 0x40) == 0xFFFFFFFD);
        };
        LoadFile("Secure.xml", "<Ui/>", kLoads);
        CHECK(ran == "AnAddon;clean;clean;clean;");
        // What it reads by hand of an addon goes on as that addon's, to its end only.
        ran.clear();
        g_onFile[0] = [](WXL_XmlFile*) {
            gs::PushString(g_state, "Theirs");
            gs::RawGet(g_state, gs::kGlobalsIndex);
            ran += std::string(taint::Now().tainted ? taint::Now().tainted : "clean") + ";";
        };
        g_onFile[1] = [](WXL_XmlFile*) { ran += std::string(taint::Now().tainted ? taint::Now().tainted : "clean") + ";"; };
        LoadFile("Secure.xml", "<Ui/>", kLoads);
        CHECK(ran == "AnAddon;clean;");
        for (auto& fn : g_onFile) fn = nullptr;

        // A reload keeps the functions, and one is called without a script state too.
        Native<off::FrameScript_DestroyFn>(reinterpret_cast<uintptr_t>(g_hooks["FrameScript_Destroy"].detour))();
        g_widgets.clear();
        g_onFile[1] = [](WXL_XmlFile* file) { xmlrules::X->NodeSetName(file->root, "Told"); };
        g_disk["Stateless.xml"] = "<Ui/>";
        Detour<ProcessFn>("FrameXML_ProcessFile")("Stateless.xml", nullptr, nullptr, nullptr);
        CHECK(g_loaded == "<Told/>");
        OpenState();
        LoadInterface();
        Prepare();
        LoadFile("Again.xml", "<Ui/>", kLoads);
        CHECK(g_loaded == "<Told/>");
        g_onFile[1] = nullptr;

        xmlrules::CheckFaults();
        // A function that has a script fault, under a load a script asked for: the function is not called again, and the script
        // goes on with what it held, as whose code it was (LoadFile looks at the globals and at the collector).
        CHECK(wxl::script::AddFunction("T_Crash", +[](void*) -> int {
            volatile int* nowhere = nullptr;
            return *nowhere;
        }));
        static WXL_KeptFunction crashing[2] = {};
        static int              entered     = 0;
        const auto              crash       = [](int which) {
            ++entered;
            wxl::runtime::script::Api()->FunctionCallOwn(crashing[which], nullptr, 0);
            ++entered;
        };
        owners::Id crashers[2];
        for (int i = 0; i < 2; ++i) crashers[i] = owners::Add(("crashes-" + std::to_string(i)).c_str());
        owners::Run(crashers[0], "start", [&] {
            CHECK(scripts->AddFunction("T_Keep0", [](WXL_ScriptCall* call) { crashing[0] = wxl::runtime::script::Api()->Function(call, 1); }) == WXL_OK);
            static const auto run = crash;
            CHECK(api->OnFile([](WXL_XmlFile*) { run(0); }, nullptr) == WXL_OK);
        });
        owners::Run(crashers[1], "start", [&] {
            CHECK(scripts->AddFunction("T_Keep1", [](WXL_ScriptCall* call) { crashing[1] = wxl::runtime::script::Api()->Function(call, 1); }) == WXL_OK);
            static const auto run = crash;
            CHECK(api->OnSource([](WXL_XmlSource*) { run(1); }, nullptr) == WXL_OK);
        });
        CHECK(Run("function Faults() local held = {} T_Crash(held) return held end") == "ok" && Run("T_Keep0(Faults)") == "ok" && Run("T_Keep1(Faults)") == "ok");
        g_inner = [] {
            LoadFile("Crashes.xml", "<Ui/>", kLoads);
            LoadFile("Crashes.lua", "x", kLoads);
        };
        for (int round = 0; round < 2; ++round)
        {
            g_order.clear();
            CHECK(Run("local held, t = 'held', {name = 'named'} T_Inner(held, t) T_Mark(held) T_Mark(t.name)", "AnAddon") == "ok" && g_order == "held;named;");
        }
        CHECK(entered == 2 && !owners::Running(crashers[0]) && !owners::Running(crashers[1]) && g_loaded == "<Ui/>" && g_compiled == "x");
        g_inner = nullptr;
        // Nobody left: the hooks pass.
        owners::Disable(g_hearers[0], "the test");
        LoadFile("Nobody.xml", "<Ui/>", kLoads);
        CHECK(g_loaded == "<Ui/>" && Held() == 0 && FreeNodes() == MadeNodes() && g_wrongFrees == 0);
        for (const uintptr_t at : { off::SMemAlloc, off::SMemFree }) stock::Unstub(at);
        g_order.clear();
    }

    double Seconds(std::chrono::steady_clock::time_point from)
    {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count();
    }

    /// 10,000 objects: 2,500 frames of one template, each with a layer of three textures.
    double Cost(Node* frame)
    {
        const size_t before = g_widgets.size();
        const auto   from   = std::chrono::steady_clock::now();
        for (int i = 0; i < 2500; ++i) Create(frame);
        const double seconds = Seconds(from);
        CHECK(g_widgets.size() - before == 10000);
        return seconds * 1e9 / 10000;
    }
}

int main(int argc, char** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const char* exe = stock::ExePath(argc, argv);
    if (!exe)
    {
        std::printf("no Wow.exe (argument or WXL_WOW_EXE): skipped\n");
        return stock::kSkipped;
    }
    std::string why;
    if (!stock::Map(exe, why) || !ContextCell())
    {
        stock::Check(false, ("Wow.exe laid at 0x00400000: " + why).c_str());
        return stock::Result();
    }
    CheckClient();
    g_logPath = std::string(std::getenv("TEMP") ? std::getenv("TEMP") : ".") + "\\wxl-xml-stock.log";
    wxl::log::Open(g_logPath.c_str());
    stock::Stub(off::FrameScript_GetErrorHandlerReference, reinterpret_cast<const void*>(&HandlerRef));
    stock::Stub(off::luaL_where, reinterpret_cast<const void*>(&Where));
    wxl::runtime::iface::MainThread();
    CHECK(wxl::script::InstallSeams() && wxl::script::InstallScriptSeams() && wxl::script::InstallXmlSeams());
    CHECK(wxl::script::AllowCallback(&ErrorHandler));
    CHECK(wxl::script::AllowCallback(&RunProtected));
    stock::Stub(off::FrameXML_AcquireHashNode, reinterpret_cast<const void*>(&RenamingAcquire));
    stock::Stub(off::FrameXML_ReleaseHashNode, reinterpret_cast<const void*>(&RenamingRelease));
    OpenState();
    LoadInterface();

    static WXL_Api link{};
    link.structSize   = sizeof link;
    link.apiVersion   = WXL_API_VERSION;
    link.GetInterface = [](const char* name, uint32_t) -> void* {
        if (!std::strcmp(name, WXL_SCRIPT_API_NAME)) return const_cast<WXL_ScriptApi*>(wxl::runtime::script::Api());
        if (!std::strcmp(name, WXL_XML_API_NAME)) return const_cast<WXL_XmlApi*>(xml::Api());
        return nullptr;
    };
    CHECK(wxl::Bind(&link, "words", "1.0.0"));
    g_xml = wxl::Xml(xml::Api());
    const owners::Id owner = owners::Add("words"), faulty = owners::Add("faulty");
    owners::Run(owner, "start", [] {
        CHECK(wxl::runtime::script::Api()->AddFunction("T_Note", &TNote) == WXL_OK);
        CHECK(wxl::runtime::script::Api()->AddFunction("T_Mark", &TMark) == WXL_OK);
        CHECK(wxl::runtime::script::Api()->AddFunction("T_Is", &TIs) == WXL_OK);
        CHECK(wxl::runtime::script::Api()->AddFunction("T_Fail", &TFail) == WXL_OK);
        CHECK(wxl::runtime::script::Api()->AddFunction("T_Inner", &TInner) == WXL_OK);
    });
    Prepare();

    Node* const texture = El("Texture");
    Node* const plain   = El("Frame", { { "inherits", "CostTemplate" } },
                             { El("Layers", {}, { El("Layer", {}, { El("Texture"), El("Texture"), El("Texture") }) }) });
    g_templates["CostTemplate"] = Template{ El("Frame", { { "hidden", "false" } }), nullptr, false };
    (void)texture;

    // ---- the cost with no word at all: the detours pass ----------------------------------------------------------
    CHECK(xml::Idle() && xml::Words() == 0);
    const double idle = Cost(plain);

    owners::Run(owner, "start", [] { DeclareWords(); });
    const uint32_t declared = xml::Words();
    CHECK(declared == 17 && !xml::Idle());

    // ---- a node: the client's own read of an attribute and the core's walk agree, and no node is read after its call --
    {
        static int walked = 0;
        owners::Run(owner, "start", [] {
            CHECK(g_xml.Attribute("Frame", "walked", [](XmlCall& call, std::string_view) {
                const WXL_XmlApi* api = xml::Api();
                const auto        raw = call.Level().Raw();
                Node* const       node = reinterpret_cast<Node*>(const_cast<WXL_XmlNodeData*>(raw));
                const char *      name = nullptr, *value = nullptr;
                CHECK(std::string(Said(node, "mixin")) == "M" && !Said(node, "absent"));
                CHECK(std::string(api->NodeAttribute(raw, "MIXIN")) == "M" && std::string(api->NodeName(raw)) == "Frame");
                CHECK(api->NodeAttributeAt(raw, 1, &name, &value) && std::string(name) == "Mixin" && std::string(value) == "M");
                CHECK(api->NodeAttributeAt(raw, 2, &name, &value) && !api->NodeAttributeAt(raw, 3, &name, &value) && !name);
                CHECK(std::string(api->NodeName(api->NodeNext(api->NodeFirstChild(raw)))) == "Frames" &&
                      api->NodeParent(api->NodeFirstChild(raw)) == raw && !api->NodeText(raw));
                CHECK(!api->NodeSetName(raw, "X") && !api->NodeAdd(raw, nullptr, "X") && !api->NodeRemove(api->NodeFirstChild(raw)));
                ++walked;
            }).HasValue());
        });
        Node* const node = El("Frame", { { "walked", "A" }, { "Mixin", "M" }, { "hidden", "true" } }, { El("Layers"), El("Frames") });
        Create(node);
        const WXL_XmlApi* api = xml::Api();
        CHECK(walked == 1 && !api->NodeName(reinterpret_cast<WXL_XmlNode>(node)) && !api->NodeFirstChild(reinterpret_cast<WXL_XmlNode>(node)));
        g_order.clear();
    }

    // ---- the cost with words that no node says, then with words on every object ------------------------------------
    const double unsaid = Cost(plain);
    CHECK(xml::OpenLevels() == 0 && xml::Waiting() == 0 && g_order.empty());
    {
        Node* said = El("Frame", { { "inherits", "CostTemplate" }, { "mixin", "M" } },
                        { El("KeyValues", {}, { El("KeyValue", { { "key", "a" }, { "value", "b" } }) }),
                          El("Layers", {}, { El("Layer", {}, { El("Texture", { { "parentArray", "Parts" } }),
                                                                El("Texture", { { "parentArray", "Parts" } }),
                                                                El("Texture", { { "parentArray", "Parts" } }) }) }) });
        const double used = Cost(said);
        std::printf("cost of 10,000 objects through the loader that stands in, ns per object: no word declared %.0f; %u words "
                    "declared, none said %.0f (+%.0f); mixin, KeyValues and three parentArray said on each frame %.0f (+%.0f)\n",
                    idle, declared, unsaid, unsaid - idle, used, used - idle);
        // The `after` of a word names one nobody declared: one line, when the words are first looked up.
        CHECK(Logged("runs after 'second', which nobody declared"));
        CHECK(Field(g_widgets.back().parent ? *g_widgets.back().parent : g_widgets.back(), "kind") == "mixed");
        g_order.clear();
        // A level that says a word at Done is copied once, with what is under it.
        const auto keyed = [] {
            return El("Texture", {}, { El("Anchors", {}, { El("Anchor", { { "point", "TOP" }, { "relativeKey", "$parent" } }) }) });
        };
        const double copied = Cost(El("Frame", { { "inherits", "CostTemplate" } }, { El("Layers", {}, { El("Layer", {}, { keyed(), keyed(), keyed() }) }) }));
        std::printf("the same with a relativeKey said on each of the three textures: %.0f (+%.0f)\n", copied, copied - idle);
        CHECK(xml::Waiting() == 0 && Field(g_widgets.back(), "anchoredTo") == "widget");
        g_order.clear();
    }

    // ---- the moments, in order: templates first, After, Whole, an early try, OnLoad, Done ------------------------
    {
        g_templates["Base"] = Template{ El("Frame", { { "mixin", "M" }, { "radius", "3" } },
                                           { El("KeyValues", {}, { El("KeyValue", { { "key", "from" }, { "value", "base" } }) }) }),
                                        nullptr, false };
        Node* file = El("Frame", { { "inherits", "Base" }, { "radius", "5" }, { "settled", "yes" }, { "onLoad", "T_Mark('onload')" } },
                        { El("KeyValues", {}, { El("KeyValue", { { "key", "from" }, { "value", "element" } }),
                                                El("KeyValue", { { "key", "count" }, { "value", "4" }, { "type", "number" } }),
                                                El("KeyValue", { { "key", "deep" }, { "value", "Inner.deep" }, { "type", "global" } }),
                                                El("KeyValue", { { "key", "other" }, { "value", "Other" }, { "type", "global" } }) }),
                          El("Layers", {}, { El("Layer", {},
                                                { El("Texture", { { "parentKey", "Glow" }, { "parentArray", "Parts" } },
                                                     { El("Anchors", {}, { El("Anchor", { { "point", "LEFT" }, { "relativeKey", "$parent.Icon" } }) }) }),
                                                  El("Texture", { { "parentKey", "Icon" }, { "parentArray", "Parts" } }) }) }) });
        g_tries = g_last = g_radius = 0;
        Widget& frame = Create(file);
        // The template's level, then the element's; in each, mixin before KeyValues. The texture that names a region
        // declared after it is not anchored at its level, is at the try before OnLoad, and is not asked again.
        CHECK(g_order == "mixin;keys;keys;radius;anchor;onload;settled:clean;");
        CHECK(g_radius == 1 && g_radiusSaid == "5/secure" && g_tries == 2 && g_last == 0);
        CHECK(Field(frame, "from") == "element" && Field(frame, "count") == "4" && Field(frame, "kind") == "mixed" &&
              Field(frame, "Hello") == "function" && Field(frame, "deep") == "scoped" && Field(frame, "other") == "other");
        Widget& glow = g_widgets[g_widgets.size() - 2];
        CHECK(Field(glow, "anchoredTo") == "widget" && Field(glow, "anchorPoint") == "LEFT" && Field(frame, "Parts") == "table");
        CHECK(xml::OpenLevels() == 0 && xml::Waiting() == 0);
        const taint::State now = taint::Now();
        CHECK(now.tainted == nullptr && now.expected == 0 && now.closure == 0 && gs::ArgCount(g_state) == 0);

        // A key that never resolves: asked at its level, before each OnLoad, and a last time when the element is made.
        g_tries = g_last = 0;
        g_order.clear();
        Create(El("Frame", {}, { El("Layers", {}, { El("Layer", {}, { El("Texture", {}, { El("Anchors", {}, { El("Anchor", { { "point", "TOP" },
                                                                                               { "relativeKey", "$parent.Nowhere" } }) }) }) }) }) }));
        CHECK(g_tries == 3 && g_last == 1 && g_order.empty() && xml::Waiting() == 0);

        // Whole when only the template says the word: once, with its value.
        g_radius = 0;
        Create(El("Frame", { { "inherits", "Base" } }));
        CHECK(g_radius == 1 && g_radiusSaid == "3/secure");

        // A child frame is made, and its OnLoad has run, before the parent's Done; a parentArray said twice adds once.
        g_templates["Row"] = Template{ El("Frame", { { "parentArray", "Rows" } }), nullptr, false };
        g_order.clear();
        Widget& list = Create(El("Frame", { { "settled", "yes" }, { "onLoad", "T_Mark('list')" } },
                                 { El("Frames", {}, { El("Frame", { { "inherits", "Row" }, { "parentArray", "Rows" }, { "settled", "yes" },
                                                                     { "onLoad", "T_Mark('row')" } }) }) }));
        CHECK(g_order == "row;list;settled:clean;settled:clean;");
        gs::PushString(g_state, "Checked");
        wxl::script::PushWidgetTable(g_state, wxl::script::WidgetOf(&list));
        gs::RawSet(g_state, gs::kGlobalsIndex);
        CHECK(Run("T_Is(#Checked.Rows == n1)") == "ok" && g_is);
    }

    // ---- Base and After of one level; a font string, an animation group and its animations ------------------------
    {
        // The frame's word at Base has run when the texture of its layer is made; its word at After has not.
        g_order.clear();
        Create(El("Frame", { { "late", "x" }, { "marks", "x" } },
                  { El("Layers", {}, { El("Layer", {}, { El("Texture", { { "probe", "x" } }) }) }) }));
        CHECK(g_order == "marks;probe:found;late;");

        // A font string: its template's level, then its own.
        g_templates["FsT"] = Template{ El("FontString", { { "mixin", "M" } }), nullptr, false };
        g_order.clear();
        Widget& titled = Create(El("Frame", {}, { El("Layers", {}, { El("Layer", {},
                                    { El("FontString", { { "inherits", "FsT" }, { "parentArray", "Texts" } },
                                         { El("KeyValues", {}, { El("KeyValue", { { "key", "text" }, { "value", "t" } }) }) }) }) }) }));
        Widget& string = g_widgets.back();
        CHECK(std::string(string.type) == "FontString" && g_order == "mixin;keys;" && Field(string, "kind") == "mixed" &&
              Field(string, "text") == "t" && Field(titled, "Texts") == "table");

        // An animation group and its animations: Base is After, the template's level first, each animation before the
        // OnLoad of its group. A key that is a global, and one whose global is nil, which is refused.
        g_templates["GT"]  = Template{ El("AnimationGroup", { { "mixin", "M" } }), nullptr, false };
        g_templates["AT"]  = Template{ El("Alpha", {}, { El("KeyValues", {}, { El("KeyValue", { { "key", "step" }, { "value", "1" },
                                                                                                { "type", "number" } }) }) }),
                                       nullptr, false };
        g_order.clear();
        g_refused = 0;
        Create(El("Frame", {}, { El("Animations", {}, { El("AnimationGroup", { { "inherits", "GT" }, { "onLoad", "T_Mark('group')" } },
                                    { El("KeyValues", {}, { El("KeyValue", { { "key", "Other" }, { "keyType", "global" }, { "value", "byGlobal" } }),
                                                            El("KeyValue", { { "key", "Nope" }, { "keyType", "global" }, { "value", "x" } }) }),
                                      El("Alpha", { { "inherits", "AT" }, { "mixin", "M" } }),
                                      El("Translation", {}, { El("KeyValues", {}, { El("KeyValue", { { "key", "own" }, { "value", "x" } }) }) }) }) }) }));
        Widget &move = g_widgets.back(), &fade = g_widgets[g_widgets.size() - 2], &group = g_widgets[g_widgets.size() - 3];
        CHECK(std::string(group.type) == "AnimationGroup" && std::string(fade.type) == "Alpha" && std::string(move.type) == "Translation");
        CHECK(g_order == "mixin;keys;keys;mixin;keys;group;");
        CHECK(Field(group, "kind") == "mixed" && Field(group, "other") == "byGlobal" && g_refused == 1 && Field(fade, "step") == "1" &&
              Field(fade, "kind") == "mixed" && Field(move, "own") == "x");
        CHECK(xml::OpenLevels() == 0 && xml::Waiting() == 0 && taint::Now().tainted == nullptr && gs::ArgCount(g_state) == 0);
    }

    // ---- a template the client is not given: its words, with its taint --------------------------------------------
    {
        g_templates["GT2"] = Template{ El("AnimationGroup", { { "inherits", "GT3" }, { "radius", "2" } },
                                          { El("KeyValues", {}, { El("KeyValue", { { "key", "second" }, { "value", "yes" } }) }) }),
                                       "AddonA", false };
        g_templates["GT3"] = Template{ El("AnimationGroup", {}, { El("KeyValues", {}, { El("KeyValue", { { "key", "third" }, { "value", "yes" } }),
                                                                                         El("KeyValue", { { "key", "second" }, { "value", "no" } }) }) }),
                                       nullptr, false };
        g_taken = g_denied = 0;
        Create(El("Frame", {}, { El("Animations", {}, { El("AnimationGroup", { { "inherits", "GT, GT2, Missing" } },
                                    { El("KeyValues", {}, { El("KeyValue", { { "key", "own" }, { "value", "x" } }) }) }) }) }));
        Widget& group = g_widgets.back();
        // GT by the client, GT2 and what it inherits by the word, each level with the taint of its template, or of the level
        // that asks for it when the template is the client's: GT3 is read for the addon's GT2. A name
        // that is no template is refused. Both templates are free again.
        CHECK(g_taken == 1 && g_denied == 1 && Field(group, "kind") == "mixed" && Field(group, "second") == "yes" &&
              Field(group, "third") == "yes" && Field(group, "own") == "x");
        CHECK(TaintOf(group, "second") == "AddonA" && TaintOf(group, "third") == "AddonA" && TaintOf(group, "own") == "clean" &&
              taint::Now().tainted == nullptr && taint::Now().expected == 0);
        CHECK(!g_templates["GT2"].busy && !g_templates["GT3"].busy && xml::OpenLevels() == 0);
        // A template another extension keeps under a name of its own, turned in its handlers of the client's two
        // functions: the word's take and give go through them as a level's do. A template that is being read is
        // refused and left locked.
        g_templates["Kept_GT4"] = Template{ El("AnimationGroup", { { "mixin", "M" } },
                                               { El("KeyValues", {}, { El("KeyValue", { { "key", "fourth" }, { "value", "yes" } }) }) }),
                                            "AddonA", false };
        g_taken = g_denied = 0;
        Create(El("Frame", {}, { El("Animations", {}, { El("AnimationGroup", { { "inherits", "GT, GT4" } }) }) }));
        CHECK(g_taken == 1 && g_denied == 0 && Field(g_widgets.back(), "fourth") == "yes" && TaintOf(g_widgets.back(), "fourth") == "AddonA" &&
              Field(g_widgets.back(), "Hello") == "function");
        CHECK(!g_templates["Kept_GT4"].busy && !g_templates["GT"].busy && g_templates.count("GT4") == 0 && xml::OpenLevels() == 0 &&
              taint::Now().tainted == nullptr);
        g_templates["Kept_GT4"].busy = true;
        g_taken = g_denied = 0;
        Create(El("Frame", {}, { El("Animations", {}, { El("AnimationGroup", { { "inherits", "GT, GT4" } }) }) }));
        CHECK(g_taken == 0 && g_denied == 1 && g_templates["Kept_GT4"].busy && Field(g_widgets.back(), "fourth") == "nil");
        g_templates["Kept_GT4"].busy = false;

        // Not for a frame, which reads every name itself, and not at Done.
        g_taken = g_denied = 0;
        Create(El("Frame", { { "extraTemplate", "GT3" } }));
        CHECK(g_taken == 0 && g_denied == 1);
        Create(El("Frame", {}, { El("Layers", {}, { El("Layer", {}, { El("Texture", { { "lateTemplate", "GT3" } }) }) }) }));
        CHECK(g_denied == 2);
    }

    // ---- security ------------------------------------------------------------------------------------------------
    {
        const taint::State addonFile{ "AddonA", 0, 0 };
        Node* const        keys = El("KeyValues", {}, { El("KeyValue", { { "key", "own" }, { "value", "x" } }) });

        // An addon's file: what its words write is the addon's.
        Widget& mine = Create(El("Frame", { { "mixin", "M" } }, { keys }), addonFile);
        CHECK(TaintOf(mine, "own") == "AddonA" && TaintOf(mine, "kind") == "AddonA" && taint::Now().tainted == addonFile.tainted);
        taint::Set(kClean);

        // An addon's template inherited by a file of the client: the template's level is the addon's, the element's
        // own is clean, and the taint in place afterwards is the one found. The same for a texture's template, which
        // the client itself reads with the taint in place.
        g_templates["Theirs"] = Template{ El("Frame", { { "radius", "7" }, { "settled", "yes" } },
                                             { El("KeyValues", {}, { El("KeyValue", { { "key", "theirs" }, { "value", "x" } }) }) }),
                                          "AddonA", false };
        g_templates["TheirArt"] = Template{ El("Texture", {}, { El("KeyValues", {}, { El("KeyValue", { { "key", "art" }, { "value", "x" } }) }) }),
                                            "AddonA", false };
        g_order.clear();
        Widget& ours = Create(El("Frame", { { "inherits", "Theirs" } },
                                 { keys, El("Layers", {}, { El("Layer", {}, { El("Texture", { { "inherits", "TheirArt" } }, { keys }) }) }) }));
        CHECK(TaintOf(ours, "theirs") == "AddonA" && TaintOf(ours, "own") == "clean");
        CHECK(TaintOf(g_widgets.back(), "art") == "AddonA" && TaintOf(g_widgets.back(), "own") == "clean");
        // Whole and Done run later, with the taint of the level that said the word.
        CHECK(g_radiusSaid == "7/tainted" && g_order.find("settled:AddonA;") != std::string::npos);
        CHECK(taint::Now().tainted == nullptr && taint::Now().expected == 0);

        // A template of the client inherited by a frame of an addon's file: the client puts the taint aside for that level
        // and reads it as its own, and so do the words. The same when a script of the addon makes the frame: the C function it
        // calls runs with the taint in place and no closure marked (OP_CALL, 0x00858968).
        const taint::State addonScript{ "AddonA", 1, 0 };
        g_templates["Stock"] = Template{ El("Frame", {}, { El("KeyValues", {}, { El("KeyValue", { { "key", "stock" }, { "value", "x" } }) }) }),
                                         nullptr, false };
        for (const taint::State& in : { addonFile, addonScript })
        {
            Widget& theirs = Create(El("Frame", { { "inherits", "Stock" } }, { El("KeyValues", {}, { El("KeyValue", { { "key", "own" }, { "value", "x" } }) }) }), in);
            CHECK(TaintOf(theirs, "stock") == "clean" && TaintOf(theirs, "own") == "AddonA");
        }
        // Into a texture, a group and an animation the client reads its template with the taint in place: the level is the
        // addon's, in its file, in what its script makes, and in one more template a word asks for. In a file of the client the
        // same templates are clean.
        g_templates["StockArt"]  = Template{ El("Texture", {}, { El("KeyValues", {}, { El("KeyValue", { { "key", "stock" }, { "value", "x" } }) }) }), nullptr, false };
        g_templates["StockMove"] = Template{ El("AnimationGroup", {}, { El("KeyValues", {}, { El("KeyValue", { { "key", "stock" }, { "value", "x" } }) }) }), nullptr, false };
        g_templates["StockMore"] = Template{ El("AnimationGroup", {}, { El("KeyValues", {}, { El("KeyValue", { { "key", "more" }, { "value", "x" } }) }) }), nullptr, false };
        g_templates["StockStep"] = Template{ El("Alpha", {}, { El("KeyValues", {}, { El("KeyValue", { { "key", "stock" }, { "value", "x" } }) }) }), nullptr, false };
        for (const taint::State& in : { addonFile, addonScript, kClean })
        {
            const std::string whose = in.tainted ? "AddonA" : "clean";
            Create(El("Frame", {}, { El("Animations", {}, { El("AnimationGroup", { { "inherits", "StockMove, StockMore" } }, { El("Alpha", { { "inherits", "StockStep" } }) }) }),
                                     El("Layers", {}, { El("Layer", {}, { El("Texture", { { "inherits", "StockArt" } }) }) }) }), in);
            const size_t count = g_widgets.size();
            CHECK(TaintOf(g_widgets[count - 1], "stock") == whose && TaintOf(g_widgets[count - 2], "stock") == whose &&
                  TaintOf(g_widgets[count - 3], "stock") == whose && TaintOf(g_widgets[count - 3], "more") == whose);
        }
        taint::Set(kClean);

        // An element written inside an addon's template is the addon's at any depth. The client reads the template of a
        // texture and of a group with the taint in place, a file of the client's here: the group of the texture, its
        // animation and the animation of the group take the template's all the same, and the elements beside are clean.
        const auto inner = [] { return El("KeyValues", {}, { El("KeyValue", { { "key", "inner" }, { "value", "x" } }) }); };
        g_templates["TheirMoving"] = Template{
            El("Texture", {}, { El("Animations", {}, { El("AnimationGroup", { { "mixin", "M" } }, { inner(), El("Alpha", {}, { inner() }) }) }) }),
            "AddonA", false };
        Create(El("Frame", {}, { El("Layers", {}, { El("Layer", {}, { El("Texture", { { "inherits", "TheirMoving" } }, { keys }) }) }) }));
        const size_t made = g_widgets.size();
        CHECK(std::string(g_widgets[made - 3].type) == "Texture" && TaintOf(g_widgets[made - 3], "own") == "clean");
        CHECK(TaintOf(g_widgets[made - 2], "inner") == "AddonA" && TaintOf(g_widgets[made - 2], "kind") == "AddonA" &&
              TaintOf(g_widgets[made - 1], "inner") == "AddonA" && taint::Now().tainted == nullptr);
        g_templates["TheirGroup"] = Template{ El("AnimationGroup", {}, { El("Alpha", {}, { inner() }) }), "AddonA", false };
        Create(El("Frame", {}, { El("Animations", {}, { El("AnimationGroup", { { "inherits", "TheirGroup" } }, { El("Alpha", {}, { keys }) }) }) }));
        CHECK(TaintOf(g_widgets[g_widgets.size() - 2], "inner") == "AddonA" && TaintOf(g_widgets.back(), "own") == "clean");
        // The texture of a layer and the child frame of a frame's template, which the client reads as the template's.
        g_templates["TheirPanel"] = Template{ El("Frame", {}, { El("Layers", {}, { El("Layer", {}, { El("Texture", {}, { inner() }) }) }),
                                                                 El("Frames", {}, { El("Frame", {}, { inner() }) }) }),
                                              "AddonA", false };
        Create(El("Frame", { { "inherits", "TheirPanel" } }));
        CHECK(TaintOf(g_widgets[g_widgets.size() - 2], "inner") == "AddonA" && TaintOf(g_widgets.back(), "inner") == "AddonA" &&
              taint::Now().tainted == nullptr);
        // Inside a template of the client the taint in place says it: none for a frame, whoever makes it, and the
        // addon's for a texture of its file, the template's own level included.
        g_templates["StockPanel"]  = Template{ El("Frame", {}, { El("Layers", {}, { El("Layer", {}, { El("Texture", {}, { inner() }) }) }) }), nullptr, false };
        g_templates["StockMoving"] = Template{
            El("Texture", {}, { keys, El("Animations", {}, { El("AnimationGroup", {}, { inner() }) }) }), nullptr, false };
        Create(El("Frame", { { "inherits", "StockPanel" } }), addonFile);
        CHECK(TaintOf(g_widgets.back(), "inner") == "clean");
        Create(El("Frame", {}, { El("Layers", {}, { El("Layer", {}, { El("Texture", { { "inherits", "StockMoving" } }) }) }) }), addonFile);
        CHECK(TaintOf(g_widgets.back(), "inner") == "AddonA" && TaintOf(g_widgets[g_widgets.size() - 2], "own") == "AddonA" &&
              taint::Now().tainted == addonFile.tainted);
        taint::Set(kClean);

        // A mixin an addon changed: its function is the addon's on the widget, what the word writes after reading it
        // is the addon's, the next word starts from the level's taint again, and nothing stays in place afterwards...
        CHECK(Run("Mixed = { A = function() end } ") == "ok" && Run("Mixed.Extra = function() end", "AddonA") == "ok");
        Widget& mixed = Create(El("Frame", { { "mixin", "Mixed" } }, { keys }));
        CHECK(TaintOf(mixed, "Extra") == "AddonA" && TaintOf(mixed, "afterMixin") == "AddonA" && TaintOf(mixed, "own") == "clean");
        CHECK(taint::Now().tainted == nullptr);
        // ...unless a script made the element: the client's own read of an addon's value would leave the rest of that
        // script the addon's, and so does the word's.
        Create(El("Frame", { { "mixin", "Mixed" } }), taint::State{ nullptr, 1, 0 });
        CHECK(taint::Now().tainted != nullptr && std::string(taint::Now().tainted) == "AddonA" && taint::Now().expected == 1);
        taint::Set(kClean);

        // An addon's template puts a field over a method; a file of the client inherits it; a word at Done calls the
        // method: the addon's function runs as the addon's, and the taint in place is put back.
        CHECK(Run("function Hooked(self, point, target) self.hookedTo = target T_Note() end", "AddonA") == "ok");
        g_templates["Hooking"] = Template{ El("Texture", {}, { El("KeyValues", {}, { El("KeyValue", { { "key", "SetPoint" }, { "value", "Hooked" },
                                                                                                      { "type", "global" } }) }) }),
                                           "AddonA", false };
        g_ranAs.clear();
        g_doneAs.clear();
        Widget& host = Create(El("Frame", {}, { El("Layers", {}, { El("Layer", {},
                                                   { El("Texture", { { "inherits", "Hooking" } },
                                                        { El("Anchors", {}, { El("Anchor", { { "point", "LEFT" }, { "relativeKey", "$parent.Late" } }) }) }) }) }),
                                                El("Frames", {}, { El("Frame", { { "parentKey", "Late" } }) }) }));
        Widget& hooked = g_widgets[g_widgets.size() - 2];
        (void)host;
        // The level that said relativeKey is the client's: the word starts clean, and the read of the field is what
        // makes the call the addon's.
        CHECK(g_doneAs == "clean" && g_ranAs == "AddonA" && Field(hooked, "hookedTo") == "widget" && Field(hooked, "anchoredTo") == "nil");
        const taint::State after = taint::Now();
        CHECK(after.tainted == nullptr && after.expected == 0 && after.closure == 0);
        // Said by the addon's template instead, the type's own method runs as the addon's too.
        g_templates["Anchoring"] = Template{ El("Texture", {}, { El("Anchors", {}, { El("Anchor", { { "point", "TOP" }, { "relativeKey", "$parent" } }) }) }),
                                             "AddonA", false };
        g_ranAs.clear();
        Create(El("Frame", {}, { El("Layers", {}, { El("Layer", {}, { El("Texture", { { "inherits", "Anchoring" } }) }) }) }));
        CHECK(g_doneAs == "AddonA" && g_ranAs == "AddonA" && Field(g_widgets.back(), "anchoredTo") == "widget" &&
              taint::Now().tainted == nullptr);

        // The method of the type, past the field the addon's template put over it: the client's function, run clean.
        g_ranAs.clear();
        Create(El("Frame", {}, { El("Layers", {}, { El("Layer", {}, { El("Texture", { { "inherits", "Hooking" }, { "typed", "TOP" } }) }) }) }));
        CHECK(g_ranAs == "clean" && Field(g_widgets.back(), "anchoredTo") == "widget" && Field(g_widgets.back(), "hookedTo") == "nil" &&
              Field(g_widgets.back(), "SetPoint") == "function");
        // An addon put its own function in the table of the type: that one runs, as the addon's, and the taint in
        // place is put back.
        CHECK(Run("Methods.SetPoint = function(self, point, target) self.replacedTo = target T_Note() end", "AddonA") == "ok");
        g_ranAs.clear();
        Create(El("Frame", {}, { El("Layers", {}, { El("Layer", {}, { El("Texture", { { "typed", "TOP" } }) }) }) }));
        CHECK(g_ranAs == "AddonA" && Field(g_widgets.back(), "replacedTo") == "widget" && TaintOf(g_widgets.back(), "replacedTo") == "AddonA");
        const taint::State put = taint::Now();
        CHECK(put.tainted == nullptr && put.expected == 0 && put.closure == 0);
    }

    // ---- a script error in a method goes to the client's handler; nothing crosses the word ---------------------
    {
        CHECK(Run("Methods.SetPoint = function() T_Fail() end") == "ok");
        const int handled = g_handled;
        g_order.clear();
        Create(El("Frame", {}, { El("Layers", {}, { El("Layer", {}, { El("Texture", {}, { El("Anchors", {}, { El("Anchor", { { "point", "TOP" },
                                                                                               { "relativeKey", "$parent" } }) }) }) }) }) }));
        CHECK(g_handled == handled + 1 && g_order == "anchor;" && owners::Running(owner) && gs::ArgCount(g_state) == 0);
    }

    // ---- the same error asked for in the log alone: one line, no handler, and the taint it was raised under --------
    {
        const int handled = g_handled;
        Node*     file = El("Frame", { { "name", "Panel" } },
                            { El("Layers", {}, { El("Layer", {}, { El("Texture", { { "logged", "TOP" } }), El("Texture", { { "logged", "TOP" } }) }) }) });
        Create(file);
        CHECK(g_handled == handled && Times("SetPoint of a Texture in 'Panel' raised a script error: script: refused") == 1);
        CHECK(Field(g_widgets.back(), "afterCall") == "false" && TaintOf(g_widgets.back(), "afterCall") == "clean" && gs::ArgCount(g_state) == 0);
        // The method an addon put on the widget raises: the word goes on as that addon.
        CHECK(Run("Broken = {}") == "ok" &&
              Run("Broken.Own = function() T_Fail() end", "AddonA") == "ok");
        Create(El("Frame", { { "mixin", "Broken" }, { "logged", "own" } }));
        CHECK(g_handled == handled && Logged("Own of a Frame raised a script error: ") && TaintOf(g_widgets.back(), "afterCall") == "AddonA" &&
              Field(g_widgets.back(), "afterCall") == "false" && taint::Now().tainted == nullptr);
        CHECK(Run("Methods.SetPoint = function(self, point, target) self.anchoredTo = target self.anchorPoint = point T_Note() end") == "ok");
        Create(El("Frame", {}, { El("Layers", {}, { El("Layer", {}, { El("Texture", { { "logged", "LEFT" } }) }) }) }));
        CHECK(Field(g_widgets.back(), "afterCall") == "true" && Field(g_widgets.back(), "anchorPoint") == "LEFT");
    }

    // ---- a file loaded inside another load: its elements are gone before the words at Done ---------------------------
    {
        g_inner = [] {
            Node* anchor = El("Anchor", { { "point", "TOP" }, { "relativeKey", "$parent.Late" } });
            Node* file   = El("Frame", {}, { El("Layers", {}, { El("Layer", {}, { El("Texture", {}, { El("Anchors", {}, { anchor }) }) }) }) });
            Widget& made = *static_cast<Widget*>(Detour<CreateDetourFn>("FrameXML_CreateFrame")(file, nullptr, nullptr));
            CHECK(xml::Waiting() == 1);
            // The tree of the file is freed at its end (FrameXML_ProcessFile, 0x008142E6).
            anchor->name  = "freed";
            anchor->count = 0;
            anchor->attributes = nullptr;
            anchor->parent     = nullptr;
            wxl::script::PushWidgetTable(g_state, wxl::script::WidgetOf(&made));
            gs::PushString(g_state, "Late");
            wxl::script::PushWidgetTable(g_state, wxl::script::WidgetOf(&made));
            gs::RawSet(g_state, -3);
            gs::SetTop(g_state, -2);
        };
        g_order.clear();
        Create(El("Frame", { { "onLoad", "T_Inner()" } }));
        CHECK(g_order == "anchor;" && Field(g_widgets.back(), "anchorPoint") == "TOP" && Field(g_widgets.back(), "anchoredTo") == "widget" &&
              xml::Waiting() == 0);
    }

    // ---- a script error that jumps over the loader ----------------------------------------------------------------
    {
        g_templates["Settles"] = Template{ El("Frame", { { "settled", "yes" }, { "radius", "6" } }), nullptr, false };
        const auto raising = [] {
            return El("Frame", { { "inherits", "Settles" }, { "mixin", "M" } },
                      { El("Layers", {}, { El("Layer", {}, { El("Texture", { { "mixin", "M" }, { "raises", "no such key" } }) }) }) });
        };
        const auto ended = [] { return xml::Waiting() == 0 && xml::OpenLevels() == 0; };
        // The outermost element: nothing of it runs, then or later, and the next one made is whole.
        for (const bool deeper : { false, true })
        {
            g_order.clear();
            CHECK(Protected([&] { Create(raising()); }) == "no such key" && xml::Waiting() == 1);
            taint::Set(kClean);
            g_order.clear();
            g_radius = 0;
            const auto next = [] { Create(El("Frame", { { "settled", "yes" }, { "radius", "1" } })); };
            deeper ? Deeper(next) : next();
            CHECK(g_order == "radius;settled:clean;" && g_radius == 1 && ended());
        }
        // A region a script makes, outside any frame being made: its open level goes with the error.
        CHECK(Protected([] { MakeTexture(El("Texture", { { "mixin", "M" }, { "raises", "again" } }), nullptr); }) == "again" && xml::OpenLevels() == 1);
        taint::Set(kClean);
        g_order.clear();
        Create(El("Frame", { { "settled", "yes" } }));
        CHECK(g_order == "settled:clean;" && ended());
        // An element made inside another one that goes on: the words at Done of the level it had read run with those of the
        // outer one, its open levels and what waits for Whole do not.
        for (const bool more : { false, true })
        {
            g_inner = [&] {
                CHECK(Protected([&] { Detour<CreateDetourFn>("FrameXML_CreateFrame")(raising(), nullptr, nullptr); }) == "no such key");
                taint::Set(kClean);
                g_order.clear();
                if (more) Detour<CreateDetourFn>("FrameXML_CreateFrame")(El("Frame", { { "late", "x" } }), nullptr, nullptr);
            };
            g_radius = 0;
            Create(El("Frame", { { "settled", "yes" }, { "onLoad", "T_Inner()" } }));
            CHECK(g_order == std::string(more ? "late;" : "") + "settled:clean;settled:clean;" && g_radius == 0 && ended());
        }
        for (auto& [name, one] : g_templates) one.busy = false; // the client keeps them locked
        // An animation group in the texture a script makes does not end the texture's own level.
        g_templates["Glowing"] = Template{ El("Texture", { { "typed", "TOP" }, { "parentArray", "Parts" } },
                                              { El("Animations", {}, { El("AnimationGroup", {}, { El("Alpha", { { "mixin", "M" } }) }) }) }), nullptr, false };
        Widget& holder = Create(El("Frame"));
        MakeTexture(El("Texture", { { "inherits", "Glowing" } }), &holder);
        CHECK(Field(g_widgets[g_widgets.size() - 3], "anchorPoint") == "TOP" && Field(holder, "Parts") == "table" && ended());
    }

    // ---- the script functions of a 64-bit client, the same text in the Lua of this one ------------------------------
    CheckSteps();

    // ---- a fault in a word disables its extension alone, and its words go with it --------------------------------
    {
        owners::Run(faulty, "start", [] {
            CHECK(g_xml.Attribute("Frame", "broken", [](XmlCall&, std::string_view) {
                volatile int* nowhere = nullptr;
                *nowhere              = 1;
            }).HasValue());
            CHECK(g_xml.Attribute("Frame", "thrown", [](XmlCall&, std::string_view) { throw 7; }).HasValue());
        });
        const uint32_t words = xml::Words();
        g_order.clear();
        Widget& frame = Create(El("Frame", { { "broken", "x" }, { "thrown", "x" }, { "mixin", "M" } }));
        CHECK(!owners::Running(faulty) && owners::Running(owner) && xml::Words() == words - 2 && g_order == "mixin;" &&
              Field(frame, "kind") == "mixed" && owners::Current() == owners::kCore);
        // The name is free again.
        owners::Run(owner, "start", [] { CHECK(g_xml.Attribute("Frame", "broken", [](XmlCall&, std::string_view) {}).HasValue()); });
    }

    // ---- a reload keeps the declarations and drops what waited ----------------------------------------------------
    {
        const uint32_t words = xml::Words();
        const xml::Mark scope(xml::Mark::kScope);
        Widget&         frame = New("Frame", nullptr);
        MakeTexture(El("Texture", {}, { El("Anchors", {}, { El("Anchor", { { "point", "TOP" }, { "relativeKey", "Nowhere" } }) }) }), &frame);
        CHECK(xml::Waiting() == 1);
        Native<off::FrameScript_DestroyFn>(reinterpret_cast<uintptr_t>(g_hooks["FrameScript_Destroy"].detour))();
        CHECK(xml::Waiting() == 0 && xml::OpenLevels() == 0 && xml::Words() == words);
        g_widgets.clear();
        OpenState();
        LoadInterface();
        Prepare();
        g_order.clear();
        Widget& again = Create(El("Frame", { { "mixin", "M" } }));
        CHECK(g_order == "mixin;" && Field(again, "kind") == "mixed");
    }

    // Whole and Done are given a level without a parent and without a next element, on a child frame too.
    CHECK(g_linked == 0);

    CheckFiles();

    // ---- a word whose call ends the service: nothing of the client is asked after it ------------------------------
    {
        owners::Run(owner, "start", [] {
            const auto ends = [](XmlCall&, std::string_view) {
                g_order += "ends;";
                xml::Bind(nullptr);
            };
            CHECK(g_xml.Attribute("Frame", "endsWhole", ends, wxl::When::Whole).HasValue());
            CHECK(g_xml.Attribute("Frame", "endsAfter", ends, wxl::When::After).HasValue());
            CHECK(g_xml.Attribute("Frame", "endsEarly", ends, wxl::When::Done, wxl::Early()).HasValue());
            // On its second try, before the OnLoad, with another one behind it.
            CHECK(g_xml.Attribute("Frame", "endsLater", [](XmlCall&, std::string_view) {
                static bool tried = false;
                if (std::exchange(tried, true)) {
                    g_order += "ends;";
                    xml::Bind(nullptr);
                }
                return false;
            }, wxl::When::Done, wxl::Early()).HasValue());
            CHECK(g_xml.Attribute("Frame", "restEarly", [](XmlCall&, std::string_view) { return false; }, wxl::When::Done, wxl::Early()).HasValue());
            CHECK(g_xml.Attribute("Frame", "restWhole", [](XmlCall&, std::string_view) { g_order += "rest;"; }, wxl::When::Whole).HasValue());
        });
        for (const char* word : { "endsWhole", "endsAfter", "endsEarly", "endsLater" })
        {
            g_order.clear();
            const bool later = !std::strcmp(word, "endsLater");
            Create(El("Frame", { { word, "x" }, { later ? "restEarly" : "restWhole", "x" }, { "settled", "x" } }));
            CHECK(g_order == "ends;");
            CHECK(wxl::script::InstallXmlSeams());
            xml::InterfaceEnded();
        }
    }

    std::printf("%s\n", stock::Result() ? "FAILED" : "ok");
    return stock::Result();
}
