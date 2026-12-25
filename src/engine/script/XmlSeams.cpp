// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.xml service over the 32-bit client's loader of interface files: the registry (runtime/xml/Xml.hpp) keeps
// the words and what waits, this file says when a level begins and ends and does what touches the client.
//
// A level. Every frame, texture and font string reads a level in CScriptRegion::LoadXML (0x00488670), which only
// CSimpleFrame::LoadXML (0x004932C0, at 0x0049341E), CSimpleTexture::LoadXML (0x00485F40, at 0x00485FC7) and
// CSimpleFontString::LoadXML (0x004873E0, at 0x00487484) call, each after the template the level inherits. An
// animation group reads one in CSimpleAnimGroup::LoadXML (0x0049A060), which calls itself for its template
// (0x0049A0AF); an animation in CSimpleAnim::LoadXML (0x0049B810), which every animation class calls first and which
// loads its template through the object's virtual LoadXML. The detours see each of these calls, the ones the client
// makes from inside the function included.
//
// The end of a template's level. Each of these functions gives the template back with FrameXML_ReleaseHashNode
// (0x00812D20) right after the call that read it: 0x004933D3, 0x00485F91, 0x00487455, 0x0049A0B5, 0x0049B863. For a
// frame that call is the virtual LoadXML (0x00493393), so the part of the frame's class is read by then. A template
// is locked from FrameXML_AcquireHashNode (0x00812CE0) to the release, and a locked one is not read: one level at
// most is open on a template's node. The releases with no level open (CSimpleFrame::LoadXMLInheritance 0x0048F400,
// Script_CreateFrame's check) find nothing and do nothing.
//
// The end of the element's own level, and of every level: the PostLoadXML of the object, which FrameXML_CreateFrame
// (0x00812FA0), LoadXML_Texture (0x00815F40), LoadXML_String, LoadXML_AnimGroup and the script functions that make
// a region from a template call right after its LoadXML. CSimpleFrame::PostLoadXML (0x00490410) makes the child
// frames, then runs OnLoad; the two classes that have their own (0x0061FB30, 0x0057BEA0) call it first. An animation
// group's (0x0049C2A0) runs the PostLoadXML of its animations (0x00497E40, a path's 0x0049C040), then its OnLoad.
// A template a script names is read as the object's only level (Script_CreateTexture: LoadXML, PostLoadXML, then the
// release), so it ends at PostLoadXML and keeps the security of the template.
//
// The base of a level: the return of CScriptRegion::LoadXML, which reads the name, the size, the anchors, parentKey
// and the animations of the level. The three callers go on with the part of their class after it: a frame with
// hidden, its strata, its layers and scripts. A title region is read by another function and has no base here.
//
// Security. CSimpleFrame::LoadXML sets lua_tainted to the template's taint around its level (0x00493377) and puts
// the one it found back before the release (0x004933B0); textures, font strings and animations read a template with
// the taint in place. A word runs with the taint the template was stored with in every case, kept from the acquire;
// the element's own level with the one in place when it began, unless the element is written inside a template of an
// addon: what that template writes is the addon's at any depth, the animations of a texture's template included.
//
// A node (XMLNode): parent +0x04, first child +0x08, name +0x14, text +0x18, attributes count +0x24 and array +0x28
// of 0x18 bytes each, name +0x08 and value +0x14, next sibling +0x34 (XMLNode::GetAttributeByName 0x00814730).
//
// What a word does on a widget is raw reads and writes on the widget's table (lua_rawget 0x0084E600, lua_rawset,
// lua_next 0x0084EF50), with no collection step, so nothing raises but Lua's memory error. A value pushed takes
// lua_tainted; a tainted value read sets lua_tainted when a scope is open and no closure is marked. A method is
// called in lua_pcall (0x0084EC50) with the client's error handler.

#include "engine/script/XmlSeams.hpp"

#include "engine/script/Collector.hpp"
#include "engine/script/ScriptSeams.hpp"
#include "engine/script/Taint.hpp"

#include "common/Log.hpp"
#include "engine/hook/Hook.hpp"
#include "runtime/xml/Xml.hpp"
#include "wxl/game/Binding.hpp"
#include "wxl/game/Script.hpp"
#include "wxl/offsets/CScriptRegion.hpp"
#include "wxl/offsets/CSimpleAnim.hpp"
#include "wxl/offsets/CSimpleAnimGroup.hpp"
#include "wxl/offsets/CSimpleFontString.hpp"
#include "wxl/offsets/CSimpleFrame.hpp"
#include "wxl/offsets/CSimplePathAnim.hpp"
#include "wxl/offsets/CSimpleTexture.hpp"
#include "wxl/offsets/XMLNode.hpp"
#include "wxl/offsets/free/F.hpp"
#include "wxl/offsets/free/FrameScript.hpp"
#include "wxl/offsets/free/lua.hpp"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace
{
    namespace gs        = wxl::game::script;
    namespace off       = wxl::offsets;
    namespace taint     = wxl::script::taint;
    namespace collector = wxl::script::collector;
    namespace xml       = wxl::runtime::xml;
    using wxl::game::Native;
    using wxl::game::Read;

    constexpr ptrdiff_t kRegionToObject = -0x20; // CScriptRegion::LoadXML runs on the layout part of the object
    constexpr uintptr_t kNodeParent = 0x04, kNodeChild = 0x08, kNodeName = 0x14, kNodeText = 0x18, kNodeCount = 0x24,
                        kNodeAttributes = 0x28, kNodeNext = 0x34;
    constexpr uintptr_t kAttributeSize = 0x18, kAttributeName = 0x08, kAttributeValue = 0x14;
    constexpr int       kIsAName       = 6; // CScriptObject::IsA(const char*)
    /// Closest to the client's function: after what an extension's handler did to the arguments.
    constexpr int kPriority = 1000;

    using LoadFn       = void(__thiscall*)(void* self, void* node, void* status);
    using AcquireFn    = void*(__cdecl*)(const char* name, const char** tainted, char* locked);
    using ReleaseFn    = void(__cdecl*)(const char* name);
    using CreateFn     = void*(__cdecl*)(void* node, void* parent, void* status);
    using IsANameFn    = char(__thiscall*)(void* object, const char* name);
    using IndexFn      = void(__cdecl*)(void* state, int index);
    using CheckStackFn = int(__cdecl*)(void* state, int extra);
    using MetatableFn  = int(__cdecl*)(void* state, int index);
    using RawEqualFn   = int(__cdecl*)(void* state, int a, int b);
    using ObjLenFn     = size_t(__cdecl*)(void* state, int index);
    using RawSetIFn    = void(__cdecl*)(void* state, int index, int n);
    using HandlerRefFn = int(__cdecl*)();

    template <class T>
    T At(void* block, uintptr_t offset) { return Read<T>(reinterpret_cast<uintptr_t>(block) + offset); }

    // ---- nodes ----------------------------------------------------------------------------------------------------

    const char* NodeName(void* node) { return At<const char*>(node, kNodeName); }
    const char* NodeText(void* node)
    {
        const char* text = At<const char*>(node, kNodeText);
        return text && *text ? text : nullptr;
    }
    const char* NodeAttribute(void* node, const char* name)
    {
        return Native<off::XMLNode::GetAttributeByNameFn>(off::XMLNode::GetAttributeByName)(node, nullptr, name);
    }
    int NodeAttributeAt(void* node, uint32_t index, const char** name, const char** value)
    {
        if (index >= At<uint32_t>(node, kNodeCount)) return 0;
        const uintptr_t one = At<uintptr_t>(node, kNodeAttributes) + index * kAttributeSize;
        *name               = Read<const char*>(one + kAttributeName);
        *value              = Read<const char*>(one + kAttributeValue);
        return 1;
    }
    void* NodeParent(void* node) { return At<void*>(node, kNodeParent); }
    void* NodeFirstChild(void* node) { return At<void*>(node, kNodeChild); }
    void* NodeNext(void* node) { return At<void*>(node, kNodeNext); }

    // ---- types ----------------------------------------------------------------------------------------------------

    /// The types the client names and the one each is made from, as their IsA(name) answer.
    struct TypeName
    {
        const char* name;
        const char* base;
    };
    constexpr TypeName kTypes[] = {
        { "Object", nullptr },          { "Region", "Object" },         { "Frame", "Region" },
        { "Texture", "Region" },        { "FontString", "Region" },     { "Button", "Frame" },
        { "CheckButton", "Button" },    { "ColorSelect", "Frame" },     { "EditBox", "Frame" },
        { "SimpleHTML", "Frame" },      { "MessageFrame", "Frame" },    { "ScrollingMessageFrame", "Frame" },
        { "Model", "Frame" },           { "MovieFrame", "Frame" },      { "ScrollFrame", "Frame" },
        { "Slider", "Frame" },          { "StatusBar", "Frame" },       { "Cooldown", "Frame" },
        { "Minimap", "Frame" },         { "QuestPOIFrame", "Frame" },   { "GameTooltip", "Frame" },
        { "PlayerModel", "Model" },     { "DressUpModel", "PlayerModel" }, { "TabardModel", "PlayerModel" },
        { "AnimationGroup", "Object" }, { "Animation", "Object" },      { "Alpha", "Animation" },
        { "Path", "Animation" },        { "Rotation", "Animation" },    { "Scale", "Animation" },
        { "Translation", "Animation" }, { "ControlPoint", "Object" },   { "Font", "Object" },
    };

    const TypeName* FindType(const char* name)
    {
        for (const TypeName& type : kTypes)
            if (_stricmp(type.name, name) == 0) return &type;
        return nullptr;
    }

    int TypeIs(const char* type, const char* base)
    {
        const TypeName* at = FindType(type);
        if (!at || !FindType(base)) return -1;
        for (; at; at = at->base ? FindType(at->base) : nullptr)
            if (_stricmp(at->name, base) == 0) return 1;
        return 0;
    }

    int ObjectIs(void* object, const char* type)
    {
        return reinterpret_cast<IsANameFn>((*static_cast<void***>(object))[kIsAName])(object, type) ? 1 : 0;
    }

    /// The attributes and the elements the client's loader asks a node for by name, whatever the class.
    constexpr const char* kClientAttributes[] = {
        "LLx", "LLy", "LRx", "LRy", "ULx", "ULy", "URx", "URy", "a", "action", "align", "alpha", "alphaMode", "angle",
        "autoFocus", "axis", "axisX", "axisY", "b", "bgFile", "blinkSpeed", "bordertexture", "bottom", "buttonLeft",
        "buttonRight", "bytes", "change", "checked", "clampedToScreen", "countInvisibleLetters", "curve", "debug", "default",
        "defaultValue", "degrees", "depth", "displayDuration", "dontSavePosition", "drawEdge", "drawLayer", "duration",
        "edgeFile", "enableKeyboard", "enableMouse", "enabled", "endDelay", "fade", "fadeDuration", "file", "filltexture",
        "fogFar", "fogNear", "font", "frameLevel", "frameStrata", "function", "g", "glow", "header", "height", "hidden",
        "historyLines", "horizTile", "href", "hyperlinkFormat", "id", "ignoreArrows", "indented", "index", "inherits",
        "initialOffsetX", "initialOffsetY", "insertMode", "joystick", "justifyH", "justifyV", "left", "letters", "level",
        "looping", "maxFramerate", "maxLines", "maxValue", "minValue", "minimapPlayerTexture", "monochrome",
        "motionScriptsWhileDisabled", "movable", "multiLine", "name", "nonBlocking", "nonspacewrap", "numeric", "offsetX",
        "offsetY", "order", "orientation", "outline", "parent", "parentKey", "password", "platform", "point", "pressure",
        "protected", "r", "radians", "registerForClicks", "relativePoint", "relativeTo", "resizable", "reverse", "right",
        "rotatesTexture", "runOnUp", "scale", "scaleX", "scaleY", "setAllPoints", "smoothing", "spacing", "speedScale", "src",
        "startDelay", "stickIndex", "style", "text", "tile", "top", "toplevel", "type", "val", "value", "valueStep", "version",
        "vertTile", "virtual", "width", "wordwrap", "x", "y",
    };
    constexpr const char* kClientElements[] = {
        "AbsDimension", "AbsInset", "AbsValue", "Alpha", "Anchors", "Animation", "AnimationGroup", "Animations", "Attribute",
        "Attributes", "Backdrop", "BackgroundInsets", "BarColor", "BarTexture", "BorderColor", "ButtonText", "CheckedTexture",
        "Color", "ColorValueTexture", "ColorValueThumbTexture", "ColorWheelTexture", "ColorWheelThumbTexture", "ControlPoint",
        "ControlPoints", "DisabledCheckedTexture", "DisabledColor", "DisabledFont", "DisabledTexture", "EdgeSize", "FogColor",
        "FontHeight", "FontString", "FontStringHeader1", "FontStringHeader2", "FontStringHeader3", "Frames", "Gradient",
        "HighlightColor", "HighlightFont", "HighlightTexture", "HitRectInsets", "Layer", "Layers", "MaxColor", "MinColor",
        "NormalColor", "NormalFont", "NormalTexture", "Offset", "Origin", "Path", "PushedTextOffset", "PushedTexture", "Rect",
        "RelDimension", "RelInset", "RelValue", "ResizeBounds", "Rotation", "Scale", "Scripts", "ScrollChild", "Shadow", "Size",
        "TexCoords", "TextInsets", "Texture", "ThumbTexture", "TileSize", "TitleRegion", "Translation", "maxResize", "minResize",
    };

    int ClientReads(uint32_t kind, const char* name)
    {
        if (kind == WXL_XML_ATTRIBUTE)
        {
            for (const char* known : kClientAttributes)
                if (_stricmp(known, name) == 0) return 1;
            return 0;
        }
        for (const char* known : kClientElements)
            if (_stricmp(known, name) == 0) return 1;
        return 0;
    }

    // ---- the templates being inherited ------------------------------------------------------------------------------

    struct Held
    {
        void*       node;
        const char* tainted; ///< the taint the template was stored with
        std::string name;
    };
    std::vector<Held> g_held;

    /// The template the node is, or is written in at any depth: the innermost of those being inherited.
    const Held* HeldAbove(void* node)
    {
        if (g_held.empty()) return nullptr;
        for (void* at = node; at; at = NodeParent(at))
            for (size_t i = g_held.size(); i-- > 0;)
                if (g_held[i].node == at) return &g_held[i];
        return nullptr;
    }

    /// The taint of a template an addon stored holds for the template and for every element inside it. A template of
    /// the client says it for its own level alone: an element inside it has the taint in place, which is none where
    /// the client put it aside (the level of a frame's template) and the one of the file or the script elsewhere.
    uint64_t LevelTaint(void* node, bool* ofTemplate)
    {
        const Held* const held = HeldAbove(node);
        *ofTemplate            = held && (held->tainted || held->node == node);
        return reinterpret_cast<uintptr_t>(*ofTemplate ? held->tainted : taint::Now().tainted);
    }

    /// The client's own way around a template's level (CSimpleFrame::LoadXML 0x00493359 to 0x004933C2): one scope
    /// more, the taint set unless a tainted closure is being called, and what was found put back.
    void Run(uint64_t token, bool leaks, void (*fn)(void* context), void* context)
    {
        collector::Settle();
        const taint::State found = taint::Now();
        if (leaks)
        {
            taint::Set(taint::State{ found.tainted, found.expected + 1, found.closure });
            fn(context);
            // What a read told stays where the client's own read would have left it: with a scope open before.
            const char* const told = taint::Now().tainted;
            taint::Set(taint::State{ found.expected > 0 && !found.closure ? told : found.tainted, found.expected, found.closure });
            return;
        }
        const char* const level = reinterpret_cast<const char*>(static_cast<uintptr_t>(token));
        taint::Set(taint::State{ found.closure ? found.tainted : level, found.expected + 1, found.closure });
        fn(context);
        taint::Set(found);
    }

    int Secure() { return taint::Now().tainted == nullptr ? 1 : 0; }

    // ---- what a word does on a widget ---------------------------------------------------------------------------

    int Top(void* state) { return gs::ArgCount(state); }

    /// The script state with room for a few values, or null.
    void* Ready()
    {
        void* const state = gs::Context();
        return state && Native<CheckStackFn>(off::lua_checkstack)(state, 16) ? state : nullptr;
    }

    /// Puts the stack back where it was.
    class Kept
    {
    public:
        explicit Kept(void* state) : m_state(state), m_top(Top(state)) {}
        ~Kept() { gs::SetTop(m_state, m_top); }
        Kept(const Kept&)            = delete;
        Kept& operator=(const Kept&) = delete;

    private:
        void* m_state;
        int   m_top;
    };

    void Resolve(void* state, const char* path, const char* scope);

    /// Pushes one value in every case.
    void Push(void* state, const WXL_ScriptValue& value, const char* scope = nullptr)
    {
        switch (value.type)
        {
            case WXL_XML_GLOBAL: Resolve(state, std::string(value.bytes, value.size).c_str(), scope); break;
            case 1: gs::PushBoolean(state, value.boolean != 0); break;
            case 3: gs::PushNumber(state, value.number); break;
            case 4: gs::PushLString(state, value.bytes ? value.bytes : "", value.bytes ? value.size : 0); break;
            case WXL_SCRIPT_WIDGET:
                if (!value.handle || !wxl::script::PushWidgetTable(state, value.handle)) gs::PushNil(state);
                break;
            default: gs::PushNil(state); break;
        }
    }

    void Remove(void* state, int index) { Native<IndexFn>(off::lua_remove)(state, index); }

    /// Pushes the first of the scope's names, separated by ',', that is a global table; false, and nothing, when none.
    bool PushScope(void* state, const char* scope)
    {
        for (const char* at = scope; at && *at;)
        {
            const char* end = std::strchr(at, ',');
            if (!end) end = at + std::strlen(at);
            const char *from = at, *to = end;
            while (from < to && *from == ' ') ++from;
            while (to > from && to[-1] == ' ') --to;
            if (to > from)
            {
                gs::PushLString(state, from, static_cast<size_t>(to - from));
                gs::RawGet(state, gs::kGlobalsIndex);
                if (gs::Type(state, -1) == gs::kTypeTable) return true;
                gs::SetTop(state, -2);
            }
            at = *end ? end + 1 : end;
        }
        return false;
    }

    /// Pushes what the path leads to, nil when a step is no table: one value.
    void Resolve(void* state, const char* path, const char* scope)
    {
        const int   base = Top(state);
        const char* dot  = std::strchr(path, '.');
        const size_t head = dot ? static_cast<size_t>(dot - path) : std::strlen(path);
        bool         found = false;
        if (scope && PushScope(state, scope))
        {
            for (int hop = 0; hop < 8 && gs::Type(state, -1) == gs::kTypeTable; ++hop)
            {
                const int table = Top(state);
                gs::PushLString(state, path, head);
                gs::RawGet(state, table);
                if (gs::Type(state, -1) != gs::kTypeNil)
                {
                    Remove(state, table);
                    found = true;
                    break;
                }
                gs::SetTop(state, -2);
                if (!Native<MetatableFn>(off::lua_getmetatable)(state, table)) break;
                gs::PushString(state, "__index");
                gs::RawGet(state, -2);
                Remove(state, table);
                Remove(state, table);
            }
            if (!found) gs::SetTop(state, base);
        }
        if (!found)
        {
            gs::PushLString(state, path, head);
            gs::RawGet(state, gs::kGlobalsIndex);
        }
        while (dot)
        {
            const char* const step = dot + 1;
            dot                    = std::strchr(step, '.');
            if (gs::Type(state, -1) != gs::kTypeTable)
            {
                gs::SetTop(state, -2);
                gs::PushNil(state);
                break;
            }
            const int table = Top(state);
            gs::PushLString(state, step, dot ? static_cast<size_t>(dot - step) : std::strlen(step));
            gs::RawGet(state, table);
            Remove(state, table);
        }
    }

    int SetField(uint64_t widget, const WXL_ScriptValue* key, const WXL_ScriptValue* value, const char* scope)
    {
        void* const state = Ready();
        if (!state) return 0;
        const collector::NoStep quiet(state);
        const Kept              kept(state);
        if (!wxl::script::PushWidgetTable(state, widget)) return 0;
        const int self = Top(state);
        Push(state, *key, scope);
        // A key no table takes: nil, and the number that is no number.
        if (gs::Type(state, -1) == gs::kTypeNil || (gs::Type(state, -1) == 3 && gs::ToNumber(state, -1) != gs::ToNumber(state, -1)))
            return 0;
        Push(state, *value, scope);
        gs::RawSet(state, self);
        return 1;
    }

    int Mixin(uint64_t widget, const char* path, const char* scope, uint32_t flags)
    {
        void* const state = Ready();
        if (!state) return -1;
        const collector::NoStep quiet(state);
        const Kept              kept(state);
        if (!wxl::script::PushWidgetTable(state, widget)) return -1;
        const int self = Top(state);
        Resolve(state, path, scope);
        if (gs::Type(state, -1) != gs::kTypeTable) return -1;
        const int mixin = Top(state);
        int       count = 0;
        gs::PushNil(state);
        while (gs::Next(state, mixin))
        {
            if (flags & WXL_XML_MIXIN_KEEP)
            {
                gs::PushValue(state, -2);
                gs::RawGet(state, self);
                const bool has = gs::Type(state, -1) != gs::kTypeNil;
                gs::SetTop(state, -2);
                if (has)
                {
                    gs::SetTop(state, -2);
                    continue;
                }
            }
            gs::PushValue(state, -2);
            gs::PushValue(state, -2);
            gs::RawSet(state, self);
            gs::SetTop(state, -2);
            ++count;
        }
        return count;
    }

    int Append(uint64_t widget, const char* field, const WXL_ScriptValue* value, uint32_t flags)
    {
        void* const state = Ready();
        if (!state) return -1;
        const collector::NoStep quiet(state);
        const Kept              kept(state);
        if (!wxl::script::PushWidgetTable(state, widget)) return -1;
        const int self = Top(state);
        gs::PushString(state, field);
        gs::RawGet(state, self);
        if (gs::Type(state, -1) != gs::kTypeTable)
        {
            gs::SetTop(state, -2);
            Native<off::lua_createtableFn>(off::lua_createtable)(state, 0, 0);
            gs::PushString(state, field);
            gs::PushValue(state, -2);
            gs::RawSet(state, self);
        }
        const int array = Top(state);
        const int count = static_cast<int>(Native<ObjLenFn>(off::lua_objlen)(state, array));
        Push(state, *value);
        if (gs::Type(state, -1) == gs::kTypeNil) return -1;
        const int added = Top(state);
        if (flags & WXL_XML_APPEND_ONCE)
            for (int i = 1; i <= count; ++i)
            {
                gs::RawGetI(state, array, i);
                const bool same = Native<RawEqualFn>(off::lua_rawequal)(state, -1, added) != 0;
                gs::SetTop(state, -2);
                if (same) return 0;
            }
        Native<RawSetIFn>(off::lua_rawseti)(state, array, count + 1);
        return 1;
    }

    uint64_t FieldWidget(uint64_t widget, const char* key)
    {
        void* const state = Ready();
        if (!state) return 0;
        const collector::NoStep quiet(state);
        const Kept              kept(state);
        if (!wxl::script::PushWidgetTable(state, widget)) return 0;
        gs::PushString(state, key);
        gs::RawGet(state, -2);
        return wxl::script::WidgetAtIndex(state, Top(state));
    }

    int CallMethod(uint64_t widget, const char* method, const WXL_ScriptValue* values, uint32_t count, uint32_t flags)
    {
        void* const state = gs::Context();
        if (!state || !Native<CheckStackFn>(off::lua_checkstack)(state, static_cast<int>(count) + 16)) return 0;
        const int         base = Top(state);
        collector::NoStep quiet(state);
        gs::RawGetI(state, gs::kRegistryIndex, Native<HandlerRefFn>(off::FrameScript_GetErrorHandlerReference)());
        const int handler = Top(state);
        bool      found   = wxl::script::PushWidgetTable(state, widget);
        const int self    = Top(state);
        if (found)
        {
            // The widget's own field first: what a script put there hides the method of the type.
            found = false;
            if (!(flags & WXL_XML_CALL_OF_TYPE))
            {
                gs::PushString(state, method);
                gs::RawGet(state, self);
                found = gs::Type(state, -1) == gs::kTypeFunction;
            }
            else gs::PushNil(state);
            if (!found)
            {
                gs::SetTop(state, -2);
                if (Native<MetatableFn>(off::lua_getmetatable)(state, self))
                {
                    gs::PushString(state, "__index");
                    gs::RawGet(state, -2);
                    if (gs::Type(state, -1) == gs::kTypeTable)
                    {
                        gs::PushString(state, method);
                        gs::RawGet(state, -2);
                        found = gs::Type(state, -1) == gs::kTypeFunction;
                    }
                }
            }
        }
        if (!found)
        {
            quiet.End();
            gs::SetTop(state, base);
            return 0;
        }
        gs::PushValue(state, self);
        for (uint32_t i = 0; i < count; ++i) Push(state, values[i]);
        quiet.End();
        const int status = gs::PCall(state, static_cast<int>(count) + 1, 0, handler);
        // The method may have closed the script state: the stack is then another one's.
        if (gs::Context() == state) gs::SetTop(state, base);
        return status == 0 ? 1 : 0;
    }

    void* TemplateTake(const char* name, uint64_t* taint);
    void  TemplateGive(const char* name);
    uintptr_t ClassNumber(void* object) { return Read<uintptr_t>(reinterpret_cast<uintptr_t>(object)); }

    uint64_t WidgetOf(void* object) { return wxl::script::WidgetOf(object); }
    int      WidgetAlive(uint64_t widget) { return wxl::script::ObjectOfWidget(widget) ? 1 : 0; }

    const xml::Host g_host = {
        &NodeName, &NodeText, &NodeAttribute, &NodeAttributeAt, &NodeParent, &NodeFirstChild, &NodeNext,
        &TypeIs,   &ObjectIs, &ClientReads,   &WidgetOf,        &WidgetAlive, &LevelTaint,    &Run,
        &Secure,   &SetField, &Mixin,         &Append,          &FieldWidget, &CallMethod,    &TemplateTake,
        &TemplateGive, &ClassNumber,
    };

    // ---- the loader -----------------------------------------------------------------------------------------------

    LoadFn    g_origRegionLoad = nullptr, g_origGroupLoad = nullptr, g_origAnimLoad = nullptr;
    LoadFn    g_origFramePost = nullptr, g_origTexturePost = nullptr, g_origStringPost = nullptr, g_origGroupPost = nullptr,
              g_origAnimPost = nullptr, g_origPathPost = nullptr;
    AcquireFn g_origAcquire = nullptr;
    ReleaseFn g_origRelease = nullptr;
    CreateFn  g_origCreate  = nullptr;

    uintptr_t ClassOf(void* object) { return Read<uintptr_t>(reinterpret_cast<uintptr_t>(object)); }

    void __fastcall RegionLoadDetour(void* region, void*, void* node, void* status)
    {
        if (!xml::Idle())
        {
            void* const object = static_cast<uint8_t*>(region) + kRegionToObject;
            xml::LevelBegan(object, ClassOf(object), node);
        }
        g_origRegionLoad(region, node, status);
        if (!xml::Idle()) xml::LevelBase(static_cast<uint8_t*>(region) + kRegionToObject, node);
    }
    void __fastcall GroupLoadDetour(void* object, void*, void* node, void* status)
    {
        if (!xml::Idle()) xml::LevelBegan(object, ClassOf(object), node);
        g_origGroupLoad(object, node, status);
    }
    void __fastcall AnimLoadDetour(void* object, void*, void* node, void* status)
    {
        if (!xml::Idle()) xml::LevelBegan(object, ClassOf(object), node);
        g_origAnimLoad(object, node, status);
    }

    /// A take or a give the core makes for a word, through the client's function and so through every handler of it:
    /// an extension may keep a template under another name and turn the name asked into it there. This detour is the
    /// last of the chain: it notes what the client answered for the name it was really asked, and ties no level to it.
    struct Own
    {
        bool        taking  = false; ///< the next call of the client's acquire that comes here is the core's
        bool        seen    = false;
        void*       node    = nullptr;
        const char* tainted = nullptr;
        char        locked  = 0;
        std::string name;            ///< the name the chain turned the asked one into
    };
    Own                      g_take;
    std::vector<std::string> g_giving; ///< the names the core gives back now, as the chain turns them

    void* __cdecl AcquireDetour(const char* name, const char** tainted, char* locked)
    {
        if (g_take.taking)
        {
            // Taken off first: a handler or a word that nests another acquire is the client's again.
            g_take.taking = false;
            const char* told = nullptr;
            char        busy = 0;
            void* const node = g_origAcquire(name, &told, &busy);
            g_take.seen      = true;
            g_take.node      = node;
            g_take.tainted   = told;
            g_take.locked    = busy;
            g_take.name      = name ? name : "";
            if (tainted) *tainted = told;
            if (locked) *locked = busy;
            return node;
        }
        void* const node = g_origAcquire(name, tainted, locked);
        if (node && name && locked && !*locked && !xml::Idle())
        {
            // A release the client never made (a script error between the two) leaves an entry: the oldest go.
            if (g_held.size() >= 64) g_held.erase(g_held.begin());
            g_held.push_back(Held{ node, tainted ? *tainted : nullptr, name });
        }
        return node;
    }

    /// A template for a word: taken from the client as a level takes it, by the client's function, so that the
    /// handlers of an extension see the name. Null when there is none or when it is being read: it is then left as
    /// it is, locked by whoever reads it.
    void* TemplateTake(const char* name, uint64_t* taint)
    {
        const char* tainted = nullptr;
        char        locked  = 0;
        g_take              = Own{};
        g_take.taking       = true;
        void* node          = Native<AcquireFn>(off::FrameXML_AcquireHashNode)(name, &tainted, &locked);
        g_take.taking       = false;
        if (g_take.seen)
        {
            // What the client answered, whatever a handler made of the outputs on the way back.
            node    = g_take.node;
            tainted = g_take.tainted;
            locked  = g_take.locked;
        }
        if (!node || locked) return nullptr;
        *taint = reinterpret_cast<uintptr_t>(tainted);
        return node;
    }
    void TemplateGive(const char* name)
    {
        // The name asked again: the chain turns it into the one it gave the take.
        g_giving.emplace_back();
        const size_t depth = g_giving.size();
        Native<ReleaseFn>(off::FrameXML_ReleaseHashNode)(name);
        if (g_giving.size() >= depth) g_giving.resize(depth - 1);
    }

    void __cdecl ReleaseDetour(const char* name)
    {
        if (!g_giving.empty() && g_giving.back().empty())
        {
            // The core's own give: no level was tied to this template. Marked as met, so that a release a handler
            // nests is the client's.
            g_giving.back() = name ? name : "?";
            g_origRelease(name);
            return;
        }
        void* node = nullptr;
        if (name)
            for (size_t i = g_held.size(); i-- > 0;)
                if (_stricmp(g_held[i].name.c_str(), name) == 0)
                {
                    node = g_held[i].node;
                    g_held.erase(g_held.begin() + static_cast<ptrdiff_t>(i));
                    break;
                }
        // Unlocked first: a word may make an element that inherits the same template.
        g_origRelease(name);
        if (node) xml::TemplateReleased(node);
    }

    void* __cdecl CreateDetour(void* node, void* parent, void* status)
    {
        if (xml::Idle()) return g_origCreate(node, parent, status);
        xml::ScopeBegan();
        void* const frame = g_origCreate(node, parent, status);
        // A class whose PostLoadXML does not pass through CSimpleFrame's would leave its levels open: ended here.
        if (frame) xml::ObjectLoaded(frame);
        xml::ScopeEnded();
        return frame;
    }

    /// Every level of the object is read, and its OnLoad has not run.
    void PostLoad(LoadFn original, void* object, void* node, void* status, bool frame)
    {
        if (xml::Idle())
        {
            original(object, node, status);
            return;
        }
        xml::ScopeBegan();
        xml::ObjectLoaded(object);
        if (frame) xml::BeforeOnLoad();
        original(object, node, status);
        xml::ScopeEnded();
    }
    void __fastcall FramePostDetour(void* o, void*, void* n, void* s) { PostLoad(g_origFramePost, o, n, s, true); }
    void __fastcall TexturePostDetour(void* o, void*, void* n, void* s) { PostLoad(g_origTexturePost, o, n, s, false); }
    void __fastcall StringPostDetour(void* o, void*, void* n, void* s) { PostLoad(g_origStringPost, o, n, s, false); }
    void __fastcall GroupPostDetour(void* o, void*, void* n, void* s) { PostLoad(g_origGroupPost, o, n, s, false); }
    void __fastcall AnimPostDetour(void* o, void*, void* n, void* s) { PostLoad(g_origAnimPost, o, n, s, false); }
    void __fastcall PathPostDetour(void* o, void*, void* n, void* s) { PostLoad(g_origPathPost, o, n, s, false); }

    void ObjectGone(void* object) { xml::ObjectGone(object); }
    void StateEnded()
    {
        g_held.clear();
        g_giving.clear();
        g_take = Own{};
        xml::InterfaceEnded();
    }

    template <class Detour, class Original>
    bool Hook(const char* name, uintptr_t address, Detour detour, Original* original)
    {
        return wxl::hook::Install(name, address, reinterpret_cast<void*>(detour), reinterpret_cast<void**>(original), kPriority);
    }
}

namespace wxl::script
{
    bool InstallXmlSeams()
    {
        static_assert(off::CScriptRegion::LoadXML == 0x00488670 && off::CSimpleAnimGroup::LoadXML == 0x0049A060 &&
                      off::CSimpleAnim::LoadXML == 0x0049B810 && off::FrameXML_AcquireHashNode == 0x00812CE0 &&
                      off::FrameXML_ReleaseHashNode == 0x00812D20 && off::FrameXML_CreateFrame == 0x00812FA0 &&
                      off::CSimpleFrame::PostLoadXML == 0x00490410 && off::CSimpleTexture::PostLoadXML == 0x004830E0 &&
                      off::CSimpleFontString::PostLoadXML == 0x004836D0 && off::CSimpleAnimGroup::PostLoadXML == 0x0049C2A0 &&
                      off::CSimpleAnim::PostLoadXML == 0x00497E40 && off::CSimplePathAnim::PostLoadXML == 0x0049C040 &&
                      off::XMLNode::GetAttributeByName == 0x00814730);
        const bool hooked =
            Hook("CScriptRegion::LoadXML", off::CScriptRegion::LoadXML, &RegionLoadDetour, &g_origRegionLoad) &&
            Hook("CSimpleAnimGroup::LoadXML", off::CSimpleAnimGroup::LoadXML, &GroupLoadDetour, &g_origGroupLoad) &&
            Hook("CSimpleAnim::LoadXML", off::CSimpleAnim::LoadXML, &AnimLoadDetour, &g_origAnimLoad) &&
            Hook("FrameXML_AcquireHashNode", off::FrameXML_AcquireHashNode, &AcquireDetour, &g_origAcquire) &&
            Hook("FrameXML_ReleaseHashNode", off::FrameXML_ReleaseHashNode, &ReleaseDetour, &g_origRelease) &&
            Hook("FrameXML_CreateFrame", off::FrameXML_CreateFrame, &CreateDetour, &g_origCreate) &&
            Hook("CSimpleFrame::PostLoadXML", off::CSimpleFrame::PostLoadXML, &FramePostDetour, &g_origFramePost) &&
            Hook("CSimpleTexture::PostLoadXML", off::CSimpleTexture::PostLoadXML, &TexturePostDetour, &g_origTexturePost) &&
            Hook("CSimpleFontString::PostLoadXML", off::CSimpleFontString::PostLoadXML, &StringPostDetour, &g_origStringPost) &&
            Hook("CSimpleAnimGroup::PostLoadXML", off::CSimpleAnimGroup::PostLoadXML, &GroupPostDetour, &g_origGroupPost) &&
            Hook("CSimpleAnim::PostLoadXML", off::CSimpleAnim::PostLoadXML, &AnimPostDetour, &g_origAnimPost) &&
            Hook("CSimplePathAnim::PostLoadXML", off::CSimplePathAnim::PostLoadXML, &PathPostDetour, &g_origPathPost);
        if (!hooked)
        {
            WLOG_WARN("xml: the loader of the interface files could not be hooked: no words");
            return false;
        }
        OnObjectGone(&ObjectGone);
        OnStateEnded(&StateEnded);
        wxl::runtime::xml::Bind(&g_host);
        return true;
    }
}
