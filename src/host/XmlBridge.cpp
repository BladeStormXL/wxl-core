// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.xml service over a 64-bit client's "xml", "lua", "interface" and "widgets" tables: the registry
// (runtime/xml/Xml.hpp) keeps the words and says which run, the client reads the files and tells each level. The client
// is given a function only while a word is declared: without one a load costs it nothing.
//
// Security. The client calls the element and the done function as its own code, the taint of an addon set aside. So a
// word runs in one place only, inside the client's run_with, with the number the client gave for the taint of the level
// that said the word. No number, or a number run_with refuses: the word does not run. What sets the taint aside again
// is never used under run_with: no lua::AsOwn, no ui::Execute, no ui::SignalEvent. What a word writes or calls there has
// the taint of the level, and that of each addon's value read since.
//
// A few steps have no function in the "lua" table: to read a field by its name, to walk a table's `__index`, to copy a
// table, to take the method of a type. They are the script functions of XmlSteps.hpp, made as the client's own code before the
// first file of each interface, when no addon has run, over functions of the client taken at that same moment. Kept
// clean, they run with the taint in place and never lower it. Their answer comes back in a table made for the call, and
// the word's code reads it there: what an addon's value told the step, it tells the word.
//
// The files. The client tells each interface file once parsed and each script file once read, as its own code, and is given
// a function for either only while an extension hears it. The function of each extension runs in a protected call of its own.
//
// Errors. Each thing a word does runs in a protected call of its own (Do), so no script error crosses a frame of the
// registry or of an extension. What runs inside holds no object with a destructor. The collector is stopped while the
// client calls us: no finalizer of an addon runs in a word, unless a script the word calls asks for a collection.

#include "host/Bridges.hpp"

#include "common/Log.hpp"
#include "common/Standing.hpp"
#include "host/ClientTables.hpp"
#include "host/SaidOnce.hpp"
#include "host/XmlSteps.hpp"
#include "runtime/extensions/Services.hpp"
#include "runtime/xml/Files.hpp"
#include "runtime/xml/Names.hpp"
#include "runtime/xml/Xml.hpp"

#include <cstdio>
#include <cstring>
#include <string>

namespace
{
    namespace client  = wxl::host::client;
    namespace lua     = wxl::host::client::lua;
    namespace ui      = wxl::host::client::ui;
    namespace widgets = wxl::host::client::widgets;
    namespace files   = wxl::host::client::xml;
    namespace xml     = wxl::runtime::xml;

    // The Lua types of a value.
    constexpr int kNil = 0, kNumber = 3, kString = 4, kTable = 5;

    /// The call of the client that runs, innermost: level_taint and load_template answer for its widget alone.
    struct Told
    {
        uint64_t widget;
        uint32_t moment;
    };
    Told g_told{ 0, 0 };

    // ---- the elements ---------------------------------------------------------------------------------------------

    const ext_xml_node* Node(void* node) { return static_cast<const ext_xml_node*>(node); }

    const char* NodeName(void* node) { return files::Name(Node(node)); }
    const char* NodeText(void* node)
    {
        const char* const text = files::Text(Node(node));
        return text && *text ? text : nullptr;
    }
    const char* NodeAttribute(void* node, const char* name) { return files::Attribute(Node(node), name); }
    int         NodeAttributeAt(void* node, uint32_t index, const char** name, const char** value)
    {
        return files::AttributeAt(Node(node), index, name, value);
    }
    void* NodeParent(void* node) { return files::Parent(Node(node)); }
    void* NodeFirstChild(void* node) { return files::FirstChild(Node(node)); }
    void* NodeNext(void* node) { return files::Next(Node(node)); }

    // ---- the objects: a widget's number stands for it -------------------------------------------------------------

    void*     Object(uint64_t widget) { return reinterpret_cast<void*>(static_cast<uintptr_t>(widget)); }
    uint64_t  WidgetOf(void* object) { return reinterpret_cast<uintptr_t>(object); }
    int       ObjectIs(void* object, const char* type) { return widgets::IsType(WidgetOf(object), type) ? 1 : 0; }
    int       WidgetAlive(uint64_t widget) { return widgets::Alive(widget) ? 1 : 0; }
    /// The name of the type is one text for the whole session: its address stands for the class.
    uintptr_t ClassOf(void* object) { return reinterpret_cast<uintptr_t>(widgets::Type(WidgetOf(object))); }

    // ---- the security of a level ----------------------------------------------------------------------------------

    /// The client's answer for the level it tells now. It is as good for the element as for a template.
    bool LevelTaint(void*, uint64_t* taint)
    {
        *taint = files::LevelTaint(g_told.widget);
        return *taint != 0;
    }

    /// The taint in place is none here, or that of the word that made this load: the client puts back what it found,
    /// so nothing leaks.
    void Run(uint64_t taint, void (*fn)(void* context), void* context)
    {
        if (files::RunWith(taint, fn, context)) return;
        static bool told = false;
        if (!told) WLOG_ERROR("xml: the client refused the security of a level: the words it holds for do not run");
        told = true;
    }

    // ---- the steps in script ----------------------------------------------------------------------------------------

    enum Step { kRead, kFind, kMix, kAppend, kCall, kStepCount };

    // The functions themselves are in XmlSteps.hpp, in this order.

    uint64_t g_steps[kStepCount] = {}; ///< the kept functions of the script state in place

    int KeepSteps(void* state, void*)
    {
        if (!lua::CheckStack(state, 2) || lua::GetGlobal(state, "WXL_XmlSteps") != kTable) return 0;
        for (int i = 0; i < kStepCount; ++i)
        {
            lua::RawGetI(state, 1, i + 1);
            g_steps[i] = lua::Keep(state, -1);
            lua::SetTop(state, 1);
        }
        return 0;
    }

    /// The numbers of the state before are unknown to the client since that state closed.
    void MakeSteps()
    {
        std::memset(g_steps, 0, sizeof(g_steps));
        void* const state = lua::State();
        if (!state) return;
        ui::Execute(wxl::host::kXmlSteps, "WXL_XmlSteps");
        const int top = lua::Top(state);
        lua::Protect(state, 0, &KeepSteps, nullptr);
        lua::SetTop(state, top);
        ui::Execute("WXL_XmlSteps = nil", "WXL_XmlSteps");
        for (const uint64_t step : g_steps)
            if (!step)
            {
                WLOG_ERROR("xml: the script functions of the words were not made: a word that reads a field, copies a "
                           "table or calls a method does nothing in this interface");
                return;
            }
    }

    /// Runs a step with every value of the frame, the first being the table of its answer. The answer is then on top of
    /// that table, alone, with its Lua type answered, nil when the step raised; its taint is on the code that runs.
    int Ask(void* state, Step step)
    {
        const int ran = lua::Forward(g_steps[step], nullptr, nullptr, state, 1);
        // A method may have had the state closed: this one is not to be touched any more.
        if (lua::State() != state) return -1;
        lua::SetTop(state, 1);
        lua::RawGetI(state, 1, 1);
        return ran ? lua::Type(state, -1) : kNil;
    }

    // ---- what a word does on a widget, inside run_with --------------------------------------------------------------

    /// What Do runs for one of the calls below, and its answer.
    struct Work
    {
        uint64_t               widget;
        const char*            name;   ///< a field, a method or a path
        const WXL_ScriptValue* key;
        const WXL_ScriptValue* values;
        uint32_t               count;
        const char*            scope;
        uint32_t               flags;
        uint64_t               answer;
    };

    /// A protected call of `body` around everything that may raise. `failed`: the answer when it raised.
    uint64_t Do(int (*body)(void* state, void* work), Work work, uint64_t failed)
    {
        void* const state = lua::State();
        if (!state) return failed;
        const wxl::host::said::Handler asked{ wxl::runtime::owners::Current(), "xml", reinterpret_cast<const void*>(body) };
        const int                      top     = lua::Top(state);
        const int                      results = lua::Protect(state, 0, body, &work);
        if (lua::State() != state) return work.answer;
        if (results < 0)
        {
            const char* const message = lua::Type(state, -1) == kString ? lua::ToLString(state, -1, nullptr) : nullptr;
            if (wxl::host::said::First(asked))
                WLOG_ERROR("xml: a word of '%s' is not done, a script error was raised: %s", wxl::runtime::owners::Name(asked.owner), message ? message : "?");
            work.answer = failed;
        }
        else wxl::host::said::Well(asked);
        lua::SetTop(state, top);
        return work.answer;
    }

    struct Path
    {
        const char* text;
        size_t      size;
        const char* scope;
    };

    void PushText(void* state, const char* text) { lua::PushLString(state, text, std::strlen(text)); }

    /// The frame holds the table of the answer, then a table: what the step finds in that one takes its place.
    int Look(void* state, Step step, const char* key, size_t size)
    {
        lua::PushLString(state, key, size);
        return Ask(state, step);
    }

    /// Its one result: what the path leads to; none as soon as a step is no table. The frame holds one value at a time
    /// above the table the steps answer in.
    int Resolve(void* state, void* user)
    {
        const auto* const path = static_cast<const Path*>(user);
        const char* const end  = path->text + path->size;
        const char*       dot  = static_cast<const char*>(std::memchr(path->text, '.', path->size));
        const size_t      head = static_cast<size_t>((dot ? dot : end) - path->text);
        char              name[1025];
        if (head >= sizeof(name)) return 0;
        int type = kNil;
        // The first name of the scope that is a table is the scope.
        for (const char* at = path->scope; at && *at;)
        {
            const char* stop = std::strchr(at, ',');
            if (!stop) stop = at + std::strlen(at);
            const char *from = at, *to = stop;
            while (from < to && *from == ' ') ++from;
            while (to > from && to[-1] == ' ') --to;
            at = *stop ? stop + 1 : stop;
            if (to == from || static_cast<size_t>(to - from) >= sizeof(name)) continue;
            std::memcpy(name, from, static_cast<size_t>(to - from));
            name[to - from] = 0;
            lua::SetTop(state, 0);
            lua::CreateTable(state, 1, 0);
            if (!lua::CheckStack(state, 1) || lua::GetGlobal(state, name) != kTable) continue;
            type = Look(state, kFind, path->text, head);
            break;
        }
        if (type == kNil)
        {
            std::memcpy(name, path->text, head);
            name[head] = 0;
            lua::SetTop(state, 0);
            lua::CreateTable(state, 1, 0);
            type = lua::CheckStack(state, 1) ? lua::GetGlobal(state, name) : kNil;
        }
        while (dot && type == kTable)
        {
            const char* const step = dot + 1;
            dot = static_cast<const char*>(std::memchr(step, '.', static_cast<size_t>(end - step)));
            type = Look(state, kRead, step, static_cast<size_t>((dot ? dot : end) - step));
        }
        return !dot && type > kNil ? 1 : 0;
    }

    /// Pushes one value in every case. The path is read in a frame of its own, which leaves its result alone here.
    void Push(void* state, const WXL_ScriptValue& value, const char* scope = nullptr)
    {
        switch (value.type)
        {
            case WXL_XML_GLOBAL:
            {
                Path      path{ value.bytes, value.size, scope };
                const int results = lua::Protect(state, 0, &Resolve, &path);
                if (results < 0) lua::SetTop(state, -2);
                if (results <= 0) lua::PushNil(state);
                break;
            }
            case 1: lua::PushBoolean(state, value.boolean != 0); break;
            case 3: lua::PushNumber(state, value.number); break;
            case 4: lua::PushLString(state, value.bytes ? value.bytes : "", value.bytes ? value.size : 0); break;
            case WXL_SCRIPT_WIDGET:
                if (!value.handle || !widgets::Push(state, value.handle)) lua::PushNil(state);
                break;
            default: lua::PushNil(state); break;
        }
    }

    int SetFieldBody(void* state, void* user)
    {
        auto* const work = static_cast<Work*>(user);
        if (!widgets::Push(state, work->widget)) return 0;
        Push(state, *work->key, work->scope);
        // A key no table takes: nil, and the number that is no number.
        const int type = lua::Type(state, 2);
        if (type == kNil || (type == kNumber && lua::ToNumber(state, 2) != lua::ToNumber(state, 2))) return 0;
        Push(state, *work->values, work->scope);
        lua::RawSet(state, 1);
        work->answer = 1;
        return 0;
    }

    // The frames below begin with the table of the answer, then the widget.

    bool Begin(void* state, const Work& work)
    {
        lua::CreateTable(state, 1, 0);
        return widgets::Push(state, work.widget) != 0;
    }

    int MixinBody(void* state, void* user)
    {
        auto* const work = static_cast<Work*>(user);
        if (!Begin(state, *work)) return 0;
        WXL_ScriptValue from{};
        from.type  = WXL_XML_GLOBAL;
        from.bytes = work->name;
        from.size  = static_cast<decltype(from.size)>(std::strlen(work->name));
        Push(state, from, work->scope);
        if (lua::Type(state, 3) != kTable) return 0;
        lua::PushBoolean(state, (work->flags & WXL_XML_MIXIN_KEEP) != 0);
        if (Ask(state, kMix) == kNumber) work->answer = static_cast<uint64_t>(lua::ToNumber(state, -1));
        return 0;
    }

    int AppendBody(void* state, void* user)
    {
        auto* const work = static_cast<Work*>(user);
        if (!Begin(state, *work)) return 0;
        PushText(state, work->name);
        Push(state, *work->values);
        lua::PushBoolean(state, (work->flags & WXL_XML_APPEND_ONCE) != 0);
        if (Ask(state, kAppend) == kNumber) work->answer = static_cast<uint64_t>(lua::ToNumber(state, -1));
        return 0;
    }

    int FieldWidgetBody(void* state, void* user)
    {
        auto* const work = static_cast<Work*>(user);
        if (!Begin(state, *work)) return 0;
        PushText(state, work->name);
        if (Ask(state, kRead) == kTable) work->answer = widgets::FromScript(state, lua::Top(state));
        return 0;
    }

    int CallMethodBody(void* state, void* user)
    {
        auto* const work = static_cast<Work*>(user);
        if (!lua::CheckStack(state, static_cast<int>(work->count) + 16) || !Begin(state, *work)) return 0;
        PushText(state, work->name);
        lua::PushBoolean(state, (work->flags & WXL_XML_CALL_OF_TYPE) != 0);
        lua::PushBoolean(state, (work->flags & WXL_XML_CALL_LOGS) != 0);
        for (uint32_t i = 0; i < work->count; ++i) Push(state, work->values[i]);
        if (Ask(state, kCall) != kNumber) return 0;
        if (lua::ToNumber(state, -1) == 1)
        {
            work->answer = 1;
            return 0;
        }
        if (!(work->flags & WXL_XML_CALL_LOGS)) return 0;
        // The error the step caught, read like any answer: the word goes on with the taint it was raised under.
        lua::RawGetI(state, 1, 2);
        if (!lua::ToBoolean(state, -1)) return 0;
        lua::RawGetI(state, 1, 3);
        xml::MethodRaised(work->widget, work->name, lua::Type(state, -1) == kString ? lua::ToLString(state, -1, nullptr) : nullptr);
        return 0;
    }

    constexpr uint64_t kRefused = ~uint64_t{ 0 }; ///< -1, for the two calls that answer it

    int Secure() { return lua::IsSecure(lua::State()) ? 1 : 0; }
    int SetField(uint64_t widget, const WXL_ScriptValue* key, const WXL_ScriptValue* value, const char* scope)
    {
        return static_cast<int>(Do(&SetFieldBody, Work{ widget, nullptr, key, value, 1, scope, 0, 0 }, 0));
    }
    int Mixin(uint64_t widget, const char* path, const char* scope, uint32_t flags)
    {
        return static_cast<int>(Do(&MixinBody, Work{ widget, path, nullptr, nullptr, 0, scope, flags, kRefused }, kRefused));
    }
    int Append(uint64_t widget, const char* field, const WXL_ScriptValue* value, uint32_t flags)
    {
        return static_cast<int>(Do(&AppendBody, Work{ widget, field, nullptr, value, 1, nullptr, flags, kRefused }, kRefused));
    }
    uint64_t FieldWidget(uint64_t widget, const char* key)
    {
        return Do(&FieldWidgetBody, Work{ widget, key, nullptr, nullptr, 0, nullptr, 0, 0 }, 0);
    }
    int CallMethod(uint64_t widget, const char* method, const WXL_ScriptValue* values, uint32_t count, uint32_t flags)
    {
        return static_cast<int>(Do(&CallMethodBody, Work{ widget, method, nullptr, values, count, nullptr, flags, 0 }, 0));
    }

    // ---- one more template -----------------------------------------------------------------------------------------

    /// The client loads it, with the calls of any level. It takes none at the moment of the base part.
    int TemplateLoad(uint64_t widget, const char* name)
    {
        static bool told = false;
        if (g_told.moment == files::kBase && !told)
        {
            told = true;
            WLOG_WARN("xml: the template '%s' a word asks for is not loaded: this client takes one at AFTER, not at BASE", name);
        }
        return files::LoadTemplate(widget, name);
    }

    // ---- what the client tells -------------------------------------------------------------------------------------

    /// What a moment has the words do. A script error may jump over it, into a load further out that goes on: g_told is put back then too.
    template <class F>
    void Telling(const Told& told, F&& f)
    {
        const Told outer = g_told;
        g_told           = told;
        wxl::stack::Around(f, [&] { g_told = outer; });
    }

    void Hear(uint32_t moment, uint64_t widget, const ext_xml_node* node)
    {
        void* const object = Object(widget);
        void* const level  = const_cast<void*>(static_cast<const void*>(node));
        switch (moment)
        {
            case files::kBefore: xml::LevelBegan(object, ClassOf(object), level); break;
            case files::kBase: xml::LevelBase(object, level); break;
            case files::kAfter: xml::LevelEnded(object, level); break;
            case files::kWhole:
                xml::ObjectLoaded(object);
                if (xml::Waiting() && ObjectIs(object, "Frame")) xml::BeforeOnLoad();
                break;
            default: break; // a later client may tell more
        }
    }

    void OnElement(uint32_t moment, uint64_t widget, const ext_xml_node* node)
    {
        Telling(Told{ widget, moment }, [&] { Hear(moment, widget, node); });
    }

    void OnDone(uint64_t, int complete)
    {
        Telling(Told{ 0, 0 }, [&] { xml::LoadEnded(complete != 0); });
    }

    /// The first word is declared, or the last one is gone.
    void Listen(bool words)
    {
        files::SetElement(words ? &OnElement : nullptr);
        files::SetDone(words ? &OnDone : nullptr);
    }

    // ---- the files -------------------------------------------------------------------------------------------------

    bool g_filesHeard = false, g_sourcesHeard = false;  ///< by the extensions
    void (*g_watch)(const char* file) = nullptr;        ///< the host's own: each file that was read

    void OnParsed(const char* file, ext_xml_node* root)
    {
        if (g_watch) g_watch(file);
        if (g_filesHeard) xml::files::Parsed(file, root);
    }

    int OnSource(const char* file, const char* text, size_t size, const char** other, size_t* otherSize)
    {
        // The client copies it once this has returned, and before it tells another file.
        static std::string given;
        std::string        told;
        if (g_watch) g_watch(file);
        if (!g_sourcesHeard || !xml::files::Read(file, text, static_cast<uint32_t>(size), &told)) return 0;
        given.swap(told);
        *other     = given.c_str();
        *otherSize = given.size();
        return 1;
    }

    bool ListenFiles(bool heard)
    {
        g_filesHeard = heard;
        files::SetParsed(heard || g_watch ? &OnParsed : nullptr);
        return true;
    }
    bool ListenSources(bool heard)
    {
        g_sourcesHeard = heard;
        files::SetSource(heard || g_watch ? &OnSource : nullptr);
        return true;
    }

    struct Shielded
    {
        void (*fn)(void*);
        void* context;
    };
    int AsideBody(void*, void* user)
    {
        const auto* const work = static_cast<const Shielded*>(user);
        work->fn(work->context);
        return 0;
    }
    /// The client called us as its own code, the collector stopped: what is left is to hold a script error.
    bool Aside(void (*fn)(void*), void* context, char* error, size_t size)
    {
        void* const state = lua::State();
        if (!state)
        {
            fn(context);
            return true;
        }
        Shielded     work{ fn, context };
        const int top     = lua::Top(state);
        const int results = lua::Protect(state, 0, &AsideBody, &work);
        if (lua::State() != state) return true;
        if (results < 0)
        {
            const char* const message = lua::Type(state, -1) == kString ? lua::ToLString(state, -1, nullptr) : nullptr;
            std::snprintf(error, size, "%s", message ? message : "?");
        }
        lua::SetTop(state, top);
        return results >= 0;
    }

    ext_xml_node* Mine(void* node) { return static_cast<ext_xml_node*>(node); }

    int   NodeSetName(void* node, const char* name) { return files::SetName(Mine(node), name); }
    int   NodeSetText(void* node, const char* text) { return files::SetText(Mine(node), text); }
    int   NodeSetAttribute(void* node, const char* name, const char* value) { return files::SetAttribute(Mine(node), name, value); }
    void* NodeAdd(void* parent, void* before, const char* name) { return files::Add(Mine(parent), Mine(before), name); }
    void* NodeCopy(void* node, void* parent, void* before) { return files::Copy(Mine(node), Mine(parent), Mine(before)); }
    int   NodeMove(void* node, void* parent, void* before) { return files::Move(Mine(node), Mine(parent), Mine(before)); }
    int   NodeRemove(void* node) { return files::Remove(Mine(node)); }

    const xml::Host g_host = {
        &NodeName,    &NodeText,       &NodeAttribute,       &NodeAttributeAt, &NodeParent, &NodeFirstChild, &NodeNext,
        &xml::names::TypeIs, &ObjectIs, &xml::names::ClientReads, &WidgetOf,   &WidgetAlive, &LevelTaint,    &Run,
        &Secure,      &SetField,       &Mixin,               &Append,          &FieldWidget, &CallMethod,    &TemplateLoad,
        &Listen,      &ListenFiles,    &ListenSources,       &Aside,           &NodeSetName, &NodeSetText,    &NodeSetAttribute,
        &NodeAdd,     &NodeCopy,       &NodeMove,            &NodeRemove,
    };

    bool g_published = false;
}

namespace wxl::host
{
    bool PublishXml()
    {
        if (!files::HasMoments() || !lua::HasGlobals() || !client::g_interface || !client::g_widgets) return false;
        g_published = true;
        xml::Bind(&g_host);
        runtime::extensions::PublishInterface(WXL_XML_API_NAME, WXL_XML_API_VERSION, const_cast<WXL_XmlApi*>(xml::Api()));
        return true;
    }

    void XmlInterfaceBegins()
    {
        if (!g_published) return;
        xml::InterfaceEnded();
        MakeSteps();
    }

    bool WatchFiles(void (*fn)(const char* file))
    {
        if (!client::g_xml) return false;
        g_watch = fn;
        ListenFiles(g_filesHeard);
        ListenSources(g_sourcesHeard);
        return true;
    }

    void WithdrawXml()
    {
        if (!g_published) return;
        g_published = false;
        Listen(false);
        ListenFiles(false);
        ListenSources(false);
        xml::Bind(nullptr);
    }
}
