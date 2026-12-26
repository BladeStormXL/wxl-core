// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.xml service's registry: the words extensions declared, the words of each type of widget, the levels being
// read, and what waits for the end of a widget or of the outermost element. It holds no client address and no script
// state: what touches the client is the host's (Host), which also says when a level begins and ends.
//
// A level is told when the client starts to read it (LevelBegan). The words at Base run when the host says that the
// part every region reads is read (LevelBase), and with the ones at After when it never says so; the ones at After run
// at the end of the level. The ones at Whole wait until every level of the widget is read, the ones at Done until the
// outermost element is made. A type of widget that has no word costs one lookup in LevelBegan and nothing afterwards.
//
// The two clients tell the ends in two ways, and a host uses one (`tellsEnds`). The 32-bit one: a level is over when its
// template is given back (TemplateReleased) or when its widget has read them all (ObjectLoaded), and the outermost element
// is made when the last Mark on the stack ends. The 64-bit one says the end of each level (LevelEnded) and of each outermost
// load (LoadEnded).
//
// An element is read during the call that told it and never after: the client frees the elements of a file at its end, which
// comes before Done when the file is loaded inside another load. What a word at Whole or at Done is given is a copy of the
// level, made once for each level that says such a word.

#pragma once

#include "runtime/Owners.hpp"
#include "wxl/abi/Xml.h"

#include <cstddef>
#include <cstdint>

namespace wxl::runtime::xml
{
    /// What the host does on the client's side. Every member is called on the main thread.
    struct Host
    {
        const char* (*NodeName)(void* node);
        const char* (*NodeText)(void* node);
        const char* (*NodeAttribute)(void* node, const char* name);
        int (*NodeAttributeAt)(void* node, uint32_t index, const char** name, const char** value);
        void* (*NodeParent)(void* node);
        void* (*NodeFirstChild)(void* node);
        void* (*NodeNext)(void* node);

        /// Whether the type `type` is `base` or made from it: 1 yes, 0 no, -1 when one of the two is no type the
        /// client names. Asked when a word is declared.
        int (*TypeIs)(const char* type, const char* base);
        /// Whether the object answers to the type, as IsObjectType.
        int (*ObjectIs)(void* object, const char* type);
        /// Whether the client reads an attribute (kind 0) or an element (kind 1) of this name itself.
        int (*ClientReads)(uint32_t kind, const char* name);

        /// The handle of the object, as wxl.script names widgets; 0 when it can have none.
        uint64_t (*WidgetOf)(void* object);
        int (*WidgetAlive)(uint64_t widget);

        /// The security of the level that begins on `node` now, as a number Run takes: the template's when the node
        /// is an addon's template being inherited or an element written inside one, else the one in place. `ofTemplate`: the
        /// node is a template being inherited, or that element. False when the client gives none: no word of the level runs.
        bool (*LevelTaint)(void* node, uint64_t* taint, bool* ofTemplate);
        /// Runs fn(context) with that security in place, one scope open, and puts back what it found. With `leaks`,
        /// the security is left alone going in, and what a read told is left in place going out when the client's own
        /// read would have left it. When the client takes no such number, fn is not called: no word runs another way.
        void (*Run)(uint64_t taint, bool leaks, void (*fn)(void* context), void* context);

        // ---- what a word does on a widget: inside Run, raising no script error ----------------------------------
        int (*Secure)();
        int (*SetField)(uint64_t widget, const WXL_ScriptValue* key, const WXL_ScriptValue* value, const char* scope);
        int (*Mixin)(uint64_t widget, const char* path, const char* scope, uint32_t flags);
        int (*Append)(uint64_t widget, const char* field, const WXL_ScriptValue* value, uint32_t flags);
        uint64_t (*FieldWidget)(uint64_t widget, const char* key);
        int (*CallMethod)(uint64_t widget, const char* method, const WXL_ScriptValue* values, uint32_t count, uint32_t flags);

        // ---- one more template for a widget ---------------------------------------------------------------------
        /// The element of the template `name`, held until TemplateGive, with the security it was stored with as a
        /// number Run takes, 0 for none; null when there is none or when it is being read.
        void* (*TemplateTake)(const char* name, uint64_t* taint);
        void (*TemplateGive)(const char* name);
        /// The number LevelBegan takes for the class of the object.
        uintptr_t (*ClassOf)(void* object);
        /// The client reads the template `name` into the widget as one more level, with the calls of any level; 0 when
        /// it does not. Null: the registry runs the words of the template by itself (TemplateTake).
        int (*TemplateLoad)(uint64_t widget, const char* name);

        /// Told when the first word is declared and when the last one is gone; may be null.
        void (*Listen)(bool words);
        /// The host says the end of each level (LevelEnded): a level still open when its object is loaded was stopped by a
        /// script error. Else ObjectLoaded ends the levels of the object.
        bool tellsEnds;

        // ---- the files (Files.hpp): what the registry asks was checked by it --------------------------------------
        /// Told when the first function of OnFile (of OnSource) is given and when the last one is gone. False when the client
        /// tells no file. Null: the same.
        bool (*ListenFiles)(bool heard);
        bool (*ListenSources)(bool heard);
        /// Runs fn(context) as the client's own code, the security in place set aside and put back, no collection step
        /// due meanwhile. False when a script error left it, whose text is written into `error`.
        bool (*Aside)(void (*fn)(void* context), void* context, char* error, size_t size);
        int (*NodeSetName)(void* node, const char* name);
        int (*NodeSetText)(void* node, const char* text); ///< "" for none
        int (*NodeSetAttribute)(void* node, const char* name, const char* value);
        void* (*NodeAdd)(void* parent, void* before, const char* name);
        void* (*NodeCopy)(void* node, void* parent, void* before);
        int (*NodeMove)(void* node, void* parent, void* before);
        int (*NodeRemove)(void* node);
        /// Gives back a removed element with all under it; null for a client that does it by itself at the end of the call.
        void (*NodeFree)(void* node);
    };

    /// Names the host, null for none: Declare then answers WXL_E_UNSUPPORTED. Registers what a disabled extension
    /// gives back, once.
    void Bind(const Host* host);

    /// The service's table.
    const WXL_XmlApi* Api();

    /// True while no word is declared: the host may then tell nothing.
    bool Idle();

    /// The client starts to read the level `node` of `object`. `type` is a number that is the same for every object
    /// of one class and differs between classes.
    void LevelBegan(void* object, uintptr_t type, void* node);
    /// What every region reads of the level `node` of `object` is read: the words at Base run. A host that never
    /// says it for a kind of object has them run with the words at After.
    void LevelBase(void* object, void* node);
    /// The template `node` is given back: its level, when one is being read, is over.
    void TemplateReleased(void* node);
    /// The level `node` of `object` is read, the part of the widget's class included: its words at After run. When it
    /// was the last one open, so do the words at Whole, before the client makes the child frames; an animation's wait
    /// for ObjectLoaded, since its group has not read its own level yet.
    void LevelEnded(void* object, void* node);
    /// Every level of `object` is read, and its OnLoad has not run: the levels still open are over, then the words
    /// at Whole run.
    void ObjectLoaded(void* object);
    /// The OnLoad of a frame is about to run: the early words that wait are tried again.
    void BeforeOnLoad();
    /// Stands on the stack of a function of the host around a call of the client's loader: kScope around the making of an
    /// element and around what runs the OnLoad of a widget, kReading around the reading of one level. They nest, and the words
    /// at Done run when a scope ends and nothing stands any more. A script error that jumps over the loader ends none of them:
    /// the next one made, or the end of one further out, finds those that stand no more by their place on the stack and the
    /// number written there, and drops what they had begun: all that waits when none is left, as LoadEnded(false).
    class Mark
    {
    public:
        enum Kind { kScope, kReading };
        explicit Mark(Kind kind);
        ~Mark();
        Mark(const Mark&)            = delete;
        Mark& operator=(const Mark&) = delete;

    private:
        volatile uint64_t m_number;
        const Kind        m_kind;
    };
    /// The outermost load is over. Whole: the words at Done run. Else nothing of it is kept: its widget was destroyed,
    /// or a script error stopped it. A level left open belongs to an object whose load an error stopped: it is dropped.
    void LoadEnded(bool whole);
    /// The object is destroyed: nothing waits for it any more.
    void ObjectGone(void* object);
    /// The interface in place ends: what waited is dropped, the declarations stay.
    void InterfaceEnded();

    /// One line in the log for a script error a method raised in a quiet call: the method, the widget, the text. The same
    /// line is said once.
    void MethodRaised(uint64_t widget, const char* method, const char* text);

    /// How many words are declared and alive.
    uint32_t Words();
    /// How many levels are being read, and how many calls wait for Done.
    uint32_t OpenLevels();
    uint32_t Waiting();

    /// Forgets everything, the host included: for a test.
    void Forget();
}
