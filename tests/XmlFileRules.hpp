// SPDX-License-Identifier: GPL-3.0-or-later
// What the files of wxl.xml promise, checked through the service's table in the same way over a 32-bit and a 64-bit core. Three
// extensions hear the files, in this order; the bench of each core gives a load of an interface file and of a script file.

#pragma once

#include "tests/LogText.hpp"
#include "wxl/Core.hpp"
#include "wxl/abi/Xml.h"

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace xmlrules
{
    // ---- a file as text: what a bench makes its tree of and writes it back to -----------------------------------------

    struct Element
    {
        std::string                                      name, text;
        std::vector<std::pair<std::string, std::string>> attributes;
        std::vector<Element>                             children;
    };

    /// `<A k='v'>text<B/></A>`: enough for the files below.
    inline Element Parse(const std::string& text, size_t& at)
    {
        Element    made;
        const auto word = [&] {
            std::string one;
            while (std::isalnum(static_cast<unsigned char>(text[at])) || text[at] == '_') one += text[at++];
            return one;
        };
        ++at; // '<'
        made.name = word();
        while (text[at] == ' ')
        {
            ++at;
            const std::string key = word();
            at += 2; // ='
            const size_t end = text.find('\'', at);
            made.attributes.emplace_back(key, text.substr(at, end - at));
            at = end + 1;
        }
        if (text[at] == '/')
        {
            at += 2;
            return made;
        }
        ++at; // '>'
        while (text.compare(at, 2, "</") != 0)
        {
            if (text[at] == '<') made.children.push_back(Parse(text, at));
            else made.text += text[at++];
        }
        at = text.find('>', at) + 1;
        return made;
    }
    inline Element Parse(const std::string& text)
    {
        size_t at = 0;
        return Parse(text, at);
    }
    inline std::string Written(const Element& one)
    {
        std::string out = "<" + one.name;
        for (const auto& [key, value] : one.attributes) out += " " + key + "='" + value + "'";
        if (one.text.empty() && one.children.empty()) return out + "/>";
        out += ">" + one.text;
        for (const Element& child : one.children) out += Written(child);
        return out + "</" + one.name + ">";
    }

    // ---- the bench ------------------------------------------------------------------------------------------------

    constexpr int kExtensions = 3;

    struct Bench
    {
        const WXL_XmlApi* xml = nullptr;
        /// What the functions of each extension call, null for nothing. Their `user` is the address of the slot.
        WXL_XmlFileFn*   onFile[kExtensions]   = {};
        WXL_XmlSourceFn* onSource[kExtensions] = {};
        /// What the word of the first extension runs, null for nothing.
        void (**onWord)(WXL_XmlCall* call) = nullptr;
        /// The client makes a frame whose element says that word.
        void (*element)() = nullptr;
        /// Runs the function in a protected call of the client's: a script error raised under it leaves there. Its text, "" for none.
        std::string (*guarded)(void (*fn)()) = nullptr;
        /// The client loads an interface file: its tree as the client goes on with it.
        std::function<std::string(const char* file, const std::string& text)> load;
        /// The client loads a script file: the text it compiles.
        std::function<std::string(const char* file, const std::string& text)> run;
        /// Raises a script error by hand, from the function that runs. It does not return.
        void (*raise)(const char* text) = nullptr;
        /// The taint in place, "" for none.
        std::string (*taint)() = nullptr;
        /// How many lines of the log hold the text.
        std::function<logtext::Times(const std::string& text)> logged;
        std::function<bool(int extension)>          running;
        void (*check)(bool passed, const char* what) = nullptr;
    };

    inline Bench*             g_bench = nullptr;
    inline const WXL_XmlApi*  X       = nullptr;
    inline std::string        g_heard;
    inline WXL_XmlNode        g_kept[4];
    inline WXL_XmlSource*     g_keptSource = nullptr;
    inline int                g_depth      = 0;

#define RULE(cond) xmlrules::g_bench->check((cond), "rule: " #cond)

    inline std::string Text(const char* text) { return text ? text : "(null)"; }
    inline WXL_XmlNode First(WXL_XmlNode node) { return X->NodeFirstChild(node); }
    inline WXL_XmlNode Next(WXL_XmlNode node) { return X->NodeNext(node); }

    /// Every function on the element answers 0 or null (in front of none is the last place); `place` is a good one of the file told, null outside a call.
    inline bool Dead(WXL_XmlNode node, WXL_XmlNode place)
    {
        const char *name = "x", *value = "x";
        const bool  reads = !X->NodeName(node) && !X->NodeText(node) && !X->NodeAttribute(node, "name") &&
                           !X->NodeAttributeAt(node, 0, &name, &value) && !name && !value && !X->NodeParent(node) &&
                           !X->NodeFirstChild(node) && !X->NodeNext(node);
        const bool writes = !X->NodeSetName(node, "Z") && !X->NodeSetText(node, "z") && !X->NodeSetAttribute(node, "z", "z") &&
                            !X->NodeSetAttribute(node, "name", nullptr) && !X->NodeAdd(node, nullptr, "Z") &&
                            (!node || !X->NodeAdd(place, node, "Z")) && !X->NodeCopy(node, place, nullptr) && !X->NodeCopy(place, node, nullptr) &&
                            !X->NodeMove(node, place, nullptr) && !X->NodeMove(place, node, nullptr) && !X->NodeRemove(node);
        return reads && writes;
    }

    inline void Quiet()
    {
        for (int i = 0; i < kExtensions; ++i)
        {
            *g_bench->onFile[i]   = nullptr;
            *g_bench->onSource[i] = nullptr;
        }
        *g_bench->onWord = nullptr;
        g_heard.clear();
    }

    inline void CheckFiles()
    {
        Bench& b = *g_bench;
        // Nobody does anything: the file is loaded as it is.
        const std::string plain = "<Ui><Frame name='A'><Size x='1' y='2'/></Frame><Script>local a</Script></Ui>";
        RULE(b.load("Interface\\Test\\Plain.xml", plain) == plain);

        // In the order of the declarations, each with its own `user`, and each sees what the one before left.
        for (int i = 0; i < kExtensions; ++i)
            *b.onFile[i] = [](WXL_XmlFile* file) {
                int place = 0;
                while (file->user != g_bench->onFile[place]) ++place;
                g_heard += std::to_string(place) + ":" + file->file + ":" + Text(X->NodeAttribute(file->root, "seen")) + ";";
                RULE(file->structSize == sizeof(WXL_XmlFile) && Text(X->NodeName(file->root)) == "Ui" && !X->NodeParent(file->root) &&
                     !X->NodeNext(file->root) && g_bench->taint().empty());
                X->NodeSetAttribute(file->root, "seen", std::to_string(place).c_str());
            };
        RULE(b.load("Interface\\Test\\A.xml", "<Ui/>") == "<Ui seen='2'/>");
        RULE(g_heard == "0:Interface\\Test\\A.xml:(null);1:Interface\\Test\\A.xml:0;2:Interface\\Test\\A.xml:1;");
        Quiet();

        // The changes, one by one.
        *b.onFile[0] = [](WXL_XmlFile* file) {
            const WXL_XmlNode ui = file->root, a = First(ui), b1 = Next(a), c = Next(b1), size = First(a);
            RULE(Text(X->NodeName(b1)) == "Button" && Text(X->NodeText(c)) == "local a" && !X->NodeText(a));
            // Names and texts.
            RULE(X->NodeSetName(a, "Model") && Text(X->NodeName(a)) == "Model" && !X->NodeSetName(a, "") && !X->NodeSetName(a, nullptr));
            RULE(X->NodeSetText(c, "local b = 1") && Text(X->NodeText(c)) == "local b = 1" && X->NodeSetText(b1, "gone") &&
                 X->NodeSetText(b1, nullptr) && !X->NodeText(b1) && X->NodeSetText(b1, "") && !X->NodeText(b1));
            // Its own text, and a part of it.
            RULE(X->NodeSetText(c, X->NodeText(c) + 6) && Text(X->NodeText(c)) == "b = 1");
            // Attributes, without case.
            RULE(X->NodeSetAttribute(a, "NAME", "B") && Text(X->NodeAttribute(a, "name")) == "B" && X->NodeSetAttribute(a, "new", "") &&
                 X->NodeAttribute(a, "new") && Text(X->NodeAttribute(a, "new")).empty() && !X->NodeSetAttribute(a, "", "x") &&
                 !X->NodeSetAttribute(a, nullptr, "x"));
            RULE(X->NodeSetAttribute(size, "X", nullptr) && !X->NodeAttribute(size, "x") && Text(X->NodeAttribute(size, "y")) == "2" &&
                 Text(X->NodeAttribute(size, "z")) == "3" && X->NodeSetAttribute(size, "x", nullptr));
            const char *key = nullptr, *value = nullptr;
            RULE(X->NodeAttributeAt(size, 0, &key, &value) && Text(key) == "y" && Text(value) == "2" &&
                 X->NodeAttributeAt(size, 1, &key, &value) && Text(key) == "z" && !X->NodeAttributeAt(size, 2, &key, &value));
            // New elements: first, between, last; under one that had none.
            const WXL_XmlNode first = X->NodeAdd(ui, a, "First"), middle = X->NodeAdd(ui, b1, "Middle"), last = X->NodeAdd(ui, nullptr, "Last"),
                              under = X->NodeAdd(b1, nullptr, "Under");
            RULE(first && middle && last && under && First(ui) == first && Next(first) == a && Next(a) == middle && Next(middle) == b1 &&
                 Next(c) == last && !Next(last) && X->NodeParent(last) == ui && First(b1) == under && X->NodeParent(under) == b1);
            RULE(X->NodeSetAttribute(under, "deep", "1") && !X->NodeText(last) && !X->NodeAttributeAt(last, 0, &key, &value));
            RULE(!X->NodeAdd(ui, nullptr, "") && !X->NodeAdd(ui, nullptr, nullptr) && !X->NodeAdd(nullptr, nullptr, "X") &&
                 !X->NodeAdd(ui, under, "X") && !X->NodeAdd(ui, ui, "X"));
        };
        RULE(b.load("Interface\\Test\\B.xml",
                    "<Ui><Frame name='A'><Size x='1' y='2' X='4' z='3'/></Frame><Button/><Script>local a</Script></Ui>") ==
             "<Ui><First/><Model name='B' new=''><Size y='2' z='3'/></Model><Middle/><Button><Under deep='1'/></Button>"
             "<Script>b = 1</Script><Last/></Ui>");
        Quiet();

        *b.onFile[0] = [](WXL_XmlFile* file) {
            const WXL_XmlNode ui = file->root, a = First(ui), b1 = Next(a), c = First(b1);
            // A copy beside, and one under the element itself.
            const WXL_XmlNode beside = X->NodeCopy(b1, ui, a);
            RULE(beside && beside != b1 && First(ui) == beside && Next(beside) == a && First(beside) != c && Text(X->NodeText(First(beside))) == "t" &&
                 Text(X->NodeAttribute(First(beside), "k")) == "v");
            const WXL_XmlNode inside = X->NodeCopy(b1, b1, nullptr);
            RULE(inside && X->NodeParent(inside) == b1 && Next(c) == inside && First(inside) && !Next(First(inside)));
            RULE(X->NodeSetName(inside, "Inner") && Text(X->NodeName(b1)) == "B" && X->NodeCopy(ui, a, nullptr));
            // Moves: in front of itself, elsewhere, and what is refused.
            RULE(X->NodeMove(b1, ui, b1) && X->NodeMove(b1, ui, beside) && First(ui) == b1 && Next(b1) == beside && Next(a) == nullptr);
            RULE(!X->NodeMove(ui, a, nullptr) && !X->NodeMove(b1, b1, nullptr) && !X->NodeMove(b1, inside, nullptr) &&
                 !X->NodeMove(b1, c, nullptr) && !X->NodeMove(a, nullptr, nullptr) && !X->NodeMove(a, ui, c));
            RULE(X->NodeMove(c, a, First(a)) && First(a) == c && X->NodeParent(c) == a && First(b1) == inside);
        };
        RULE(b.load("Interface\\Test\\C.xml", "<Ui><A/><B n='1'><C k='v'>t</C></B></Ui>") ==
             "<Ui><B n='1'><Inner n='1'><C k='v'>t</C></Inner></B><B n='1'><C k='v'>t</C></B>"
             "<A><C k='v'>t</C><Ui><B n='1'><C k='v'>t</C></B><A/><B n='1'><C k='v'>t</C><Inner n='1'><C k='v'>t</C></Inner></B></Ui></A></Ui>");
        Quiet();

        // An element taken out is read to the end of the file, by the next extension too, and is of no other use.
        *b.onFile[0] = [](WXL_XmlFile* file) {
            const WXL_XmlNode ui = file->root, a = First(ui), under = First(a);
            RULE(!X->NodeRemove(ui) && !X->NodeRemove(nullptr) && X->NodeRemove(a) && Text(X->NodeName(First(ui))) == "B");
            g_kept[0] = a, g_kept[1] = under;
        };
        *b.onFile[1] = [](WXL_XmlFile* file) {
            const WXL_XmlNode a = g_kept[0], under = g_kept[1];
            RULE(Text(X->NodeName(a)) == "A" && Text(X->NodeAttribute(a, "k")) == "v" && First(a) == under && !X->NodeParent(a) && !Next(a) &&
                 X->NodeParent(under) == a && Text(X->NodeText(under)) == "t" && Text(X->NodeName(Next(under))) == "D");
            for (const WXL_XmlNode gone : { a, under })
                RULE(!X->NodeSetName(gone, "Z") && !X->NodeSetText(gone, "z") && !X->NodeSetAttribute(gone, "k", "z") &&
                     !X->NodeAdd(gone, nullptr, "Z") && !X->NodeCopy(gone, file->root, nullptr) && !X->NodeMove(gone, file->root, nullptr) &&
                     !X->NodeMove(First(file->root), gone, nullptr) && !X->NodeRemove(gone) && !X->NodeAdd(file->root, gone, "Z"));
            // One made here, taken out, and the last one.
            const WXL_XmlNode made = X->NodeAdd(file->root, nullptr, "Made");
            RULE(X->NodeRemove(made) && Text(X->NodeName(made)) == "Made" && !X->NodeRemove(made) && X->NodeRemove(First(file->root)));
            g_kept[2] = made, g_kept[3] = file->root;
        };
        RULE(b.load("Interface\\Test\\D.xml", "<Ui><A k='v'><C>t</C><D/></A><B/></Ui>") == "<Ui/>");
        Quiet();
        // After the call, and in the call of another file, none of them is good.
        for (const WXL_XmlNode node : g_kept) RULE(Dead(node, nullptr));
        *b.onFile[0] = [](WXL_XmlFile* file) {
            // The client may have made this file of the blocks of the last one.
            const auto here = [&](WXL_XmlNode node) { return node == file->root || node == First(file->root); };
            for (const WXL_XmlNode node : g_kept) RULE(here(node) || Dead(node, file->root));
            RULE(Dead(nullptr, file->root) && Dead(reinterpret_cast<WXL_XmlNode>(uintptr_t{ 8 }), file->root));
            g_kept[0] = First(file->root);
        };
        RULE(b.load("Interface\\Test\\E.xml", "<Ui><A name='x'/></Ui>") == "<Ui><A name='x'/></Ui>");
        Quiet();

        // A file loaded from inside a function: its own elements, then those of the first again.
        *b.onFile[0] = [](WXL_XmlFile* file) {
            g_heard += std::string(file->file) + ";";
            const WXL_XmlNode here = First(file->root);
            if (g_depth)
            {
                RULE(Dead(g_kept[0], file->root) && X->NodeSetName(here, "Inner"));
                g_kept[1] = here;
                return;
            }
            g_kept[0] = here;
            RULE(X->NodeSetAttribute(here, "before", "1"));
            ++g_depth;
            RULE(g_bench->load("Interface\\Test\\Inner.xml", "<Ui><Q name='x'/></Ui>") == "<Ui><Inner name='x'/></Ui>");
            --g_depth;
            RULE(Dead(g_kept[1], file->root) && X->NodeSetAttribute(here, "after", "1") && g_bench->taint().empty());
        };
        *b.onFile[1] = [](WXL_XmlFile* file) { g_heard += std::string("then ") + file->file + ";"; };
        RULE(b.load("Interface\\Test\\Outer.xml", "<Ui><P/></Ui>") == "<Ui><P before='1' after='1'/></Ui>");
        RULE(g_heard == "Interface\\Test\\Outer.xml;Interface\\Test\\Inner.xml;then Interface\\Test\\Inner.xml;then Interface\\Test\\Outer.xml;");
        Quiet();

        // A script error raised by hand ends the function alone, with one line; what it changed stays.
        *b.onFile[0] = [](WXL_XmlFile* file) {
            X->NodeSetName(First(file->root), "Changed");
            g_kept[0] = First(file->root);
            g_bench->raise("raised by hand in a file");
        };
        *b.onFile[1] = [](WXL_XmlFile* file) { X->NodeSetAttribute(First(file->root), "next", "1"); };
        RULE(b.load("Interface\\Test\\Raises.xml", "<Ui><A/></Ui>") == "<Ui><Changed next='1'/></Ui>");
        RULE(b.logged("raised by hand in a file") == 1 && b.logged("Interface\\Test\\Raises.xml") == 1 && b.running(0) && Dead(g_kept[0], nullptr));
        RULE(b.load("Interface\\Test\\Raises.xml", "<Ui><A/></Ui>") == "<Ui><Changed next='1'/></Ui>" && b.logged("raised by hand in a file") == 2);
        // Under another one that goes on.
        *b.onFile[1] = [](WXL_XmlFile* file) {
            if (g_depth) return;
            ++g_depth;
            RULE(g_bench->load("Interface\\Test\\Under.xml", "<Ui><B/></Ui>") == "<Ui><Changed/></Ui>");
            --g_depth;
            RULE(X->NodeSetAttribute(First(file->root), "still", "1"));
        };
        RULE(b.load("Interface\\Test\\Over.xml", "<Ui><A/></Ui>") == "<Ui><Changed still='1'/></Ui>");
        Quiet();
    }

    inline void CheckSources()
    {
        Bench&            b = *g_bench;
        const std::string plain("local a = '\0'", 13);
        RULE(b.run("Interface\\Test\\Plain.lua", plain) == plain);

        for (int i = 0; i < kExtensions; ++i)
            *b.onSource[i] = [](WXL_XmlSource* source) {
                int place = 0;
                while (source->user != g_bench->onSource[place]) ++place;
                const std::string text(source->text, source->size);
                g_heard += std::to_string(place) + ":" + source->file + ":" + std::to_string(source->size) + ";";
                RULE(source->structSize == sizeof(WXL_XmlSource) && g_bench->taint().empty());
                if (place == 1) return; // it leaves the text alone
                const std::string more = std::to_string(place) + text;
                RULE(X->SourceSetText(source, more.data(), static_cast<uint32_t>(more.size())) && source->size == more.size() &&
                     std::string(source->text, source->size) == more && source->text != more.data());
            };
        RULE(b.run("Interface\\Test\\A.lua", plain) == "20" + plain);
        RULE(g_heard == "0:Interface\\Test\\A.lua:13;1:Interface\\Test\\A.lua:14;2:Interface\\Test\\A.lua:14;");
        Quiet();

        // Several texts: the last one. A part of the one before. None. An empty one.
        *b.onSource[0] = [](WXL_XmlSource* source) {
            RULE(X->SourceSetText(source, "first text", 10) && X->SourceSetText(source, source->text + 6, 4) &&
                 std::string(source->text, source->size) == "text" && !X->SourceSetText(source, nullptr, 0) && !X->SourceSetText(nullptr, "x", 1));
            WXL_XmlSource other = *source;
            RULE(!X->SourceSetText(&other, "x", 1));
            g_keptSource = source;
        };
        RULE(b.run("Interface\\Test\\B.lua", "x") == "text" && !X->SourceSetText(g_keptSource, "x", 1));
        *b.onSource[1] = [](WXL_XmlSource* source) { RULE(X->SourceSetText(source, "", 0) && source->size == 0 && source->text); };
        RULE(b.run("Interface\\Test\\B.lua", "x").empty());
        Quiet();
        // An empty file is told too.
        *b.onSource[0] = [](WXL_XmlSource* source) { RULE(source->text && !source->size && X->SourceSetText(source, "y", 1)); };
        RULE(b.run("Interface\\Test\\Empty.lua", "") == "y");
        Quiet();

        // A file loaded from inside: neither names what the other was given.
        *b.onSource[0] = [](WXL_XmlSource* source) {
            if (g_depth)
            {
                RULE(!X->SourceSetText(g_keptSource, "x", 1) && X->SourceSetText(source, "inner", 5));
                return;
            }
            g_keptSource = source;
            ++g_depth;
            RULE(g_bench->run("Interface\\Test\\Inner.lua", "i") == "inner");
            --g_depth;
            RULE(X->SourceSetText(source, "outer", 5));
        };
        RULE(b.run("Interface\\Test\\Outer.lua", "o") == "outer");
        // Nor does a file in a script's function, and the other way.
        *b.onSource[0] = [](WXL_XmlSource* source) {
            g_keptSource = source;
            RULE(g_bench->load("Interface\\Test\\From.xml", "<Ui><A/></Ui>") == "<Ui><B/></Ui>" && Dead(g_kept[0], nullptr) &&
                 X->SourceSetText(source, "mixed", 5));
        };
        *b.onFile[0] = [](WXL_XmlFile* file) {
            g_kept[0] = file->root;
            RULE(!X->SourceSetText(g_keptSource, "x", 1) && X->NodeSetName(First(file->root), "B"));
        };
        RULE(b.run("Interface\\Test\\Mixed.lua", "o") == "mixed");
        Quiet();

        // Under WTF nothing is told, however the name is written; a folder of that name elsewhere is one like any other.
        *b.onSource[0] = [](WXL_XmlSource* source) {
            g_heard += std::string(source->file) + ";";
            X->SourceSetText(source, "changed", 7);
        };
        for (const char* file : { "WTF\\Account\\A.lua", "wtf/account/a.lua", ".\\WTF\\A.lua", "Interface\\..\\WTF\\A.lua", "WTF.\\A.lua", "WTF \\A.lua",
                                  "WTF. .\\A.lua", "C:\\Games\\WTF\\A.lua", "\\\\?\\C:\\Games\\Wtf\\A.lua", "/Games/wtf/A.lua", "..\\Game\\WTF\\A.lua",
                                  "Interface\\..\\..\\Game\\WTF\\A.lua", "C:WTF\\A.lua", "WTF:x\\A.lua", "\\WTF\\A.lua", "WTF\\\\A.lua",
                                  "Interface\\.. \\WTF\\A.lua", "WTF\\.\\A.lua" })
            b.check(b.run(file, "saved") == "saved", file);
        RULE(g_heard.empty());
        for (const char* file : { "Interface\\AddOns\\WTF\\A.lua", "Interface\\WTFx\\A.lua", "WTFs\\A.lua", "WTF", "WTF\\..\\Interface\\A.lua",
                                  "Interface\\AddOns\\A\\WTF.lua" })
            b.check(b.run(file, "script") == "changed", file);
        Quiet();

        *b.onSource[0] = [](WXL_XmlSource* source) {
            X->SourceSetText(source, "changed", 7);
            g_bench->raise("raised by hand in a script");
        };
        *b.onSource[1] = [](WXL_XmlSource* source) { g_heard += std::string(source->text, source->size); };
        RULE(b.run("Interface\\Test\\Raises.lua", "o") == "changed" && g_heard == "changed" && b.logged("raised by hand in a script") == 1 && b.running(0));
        Quiet();
    }

    /// Whether the word may act through its call: only while its own function runs, innermost.
    inline bool Acts(WXL_XmlCall* call)
    {
        WXL_ScriptValue key{}, value{};
        key.type    = 4;
        key.bytes   = "acted";
        key.size    = 5;
        value.type  = 1;
        value.boolean = 1;
        return X->SetField(call, call->widget, &key, &value, nullptr) != 0;
    }
    inline WXL_XmlCall* g_keptCall = nullptr;

    /// The words of an element made while a file is told, and files told while a word runs.
    inline void CheckWords()
    {
        Bench& b = *g_bench;
        // In the word nothing of the file that waits may be changed; after it, all of it again.
        *b.onFile[0] = [](WXL_XmlFile* file) {
            g_kept[0]          = file->root;
            *g_bench->onWord = [](WXL_XmlCall* call) {
                const WXL_XmlNode root = g_kept[0], a = First(root);
                RULE(Acts(call) && Text(X->NodeName(call->node)) == "Frame");
                RULE(!X->NodeSetName(a, "Z") && !X->NodeSetText(a, "z") && !X->NodeSetAttribute(a, "z", "z") && !X->NodeAdd(root, nullptr, "Z") &&
                     !X->NodeCopy(a, root, nullptr) && !X->NodeMove(a, root, nullptr) && !X->NodeRemove(a));
                g_heard += "word;";
            };
            g_bench->element();
            RULE(g_heard == "word;" && X->NodeSetAttribute(First(file->root), "after", "1") && X->NodeAdd(file->root, nullptr, "Added"));
        };
        RULE(b.load("Interface\\Test\\Word.xml", "<Ui><A/></Ui>") == "<Ui><A after='1'/><Added/></Ui>");
        Quiet();
        *b.onSource[0] = [](WXL_XmlSource* source) {
            g_keptSource     = source;
            *g_bench->onWord = [](WXL_XmlCall*) { RULE(!X->SourceSetText(g_keptSource, "x", 1)); };
            g_bench->element();
            RULE(X->SourceSetText(source, "after", 5));
        };
        RULE(b.run("Interface\\Test\\Word.lua", "o") == "after");
        Quiet();

        // A file and a script told from inside a word: its call does nothing in their functions, and goes on after them.
        *b.onWord = [](WXL_XmlCall* call) {
            g_keptCall = call;
            RULE(Acts(call));
            RULE(g_bench->load("Interface\\Test\\InWord.xml", "<Ui><A/></Ui>") == "<Ui><B/></Ui>" && g_bench->run("Interface\\Test\\InWord.lua", "o") == "in");
            RULE(Acts(call) && Text(X->NodeName(call->node)) == "Frame" && !X->NodeSetName(g_kept[0], "Z"));
            g_heard += "word;";
        };
        *b.onFile[0] = [](WXL_XmlFile* file) {
            g_kept[0] = file->root;
            RULE(!Acts(g_keptCall) && !X->Secure(g_keptCall) && !X->NodeName(g_keptCall->node) && X->NodeSetName(First(file->root), "B"));
        };
        *b.onSource[0] = [](WXL_XmlSource* source) { RULE(!Acts(g_keptCall) && !X->NodeName(g_keptCall->node) && X->SourceSetText(source, "in", 2)); };
        b.element();
        RULE(g_heard == "word;");
        Quiet();

        // A word that raises a script error by hand, caught further out: outside every call nothing is good after it.
        *b.onWord = [](WXL_XmlCall* call) {
            g_kept[2] = call->node;
            g_keptCall = call;
            RULE(Text(X->NodeName(call->node)) == "Frame");
            g_bench->raise("raised by hand in a word");
        };
        RULE(b.guarded([] { g_bench->element(); }).find("raised by hand in a word") != std::string::npos);
        RULE(!X->NodeName(g_kept[2]) && !X->NodeFirstChild(g_kept[2]) && !Acts(g_keptCall) && b.running(0));
        // Caught inside a function of a file, or of a script: that one goes on with all it had.
        *b.onFile[1] = [](WXL_XmlFile* file) {
            const WXL_XmlNode a = First(file->root);
            RULE(X->NodeSetAttribute(a, "before", "1"));
            for (int i = 0; i < 2; ++i) RULE(!g_bench->guarded([] { g_bench->element(); }).empty());
            RULE(Text(X->NodeName(a)) == "A" && X->NodeSetAttribute(a, "after", "1") && X->NodeAdd(file->root, nullptr, "Added"));
        };
        RULE(b.load("Interface\\Test\\RaisedUnder.xml", "<Ui><A/></Ui>") == "<Ui><A before='1' after='1'/><Added/></Ui>");
        *b.onSource[1] = [](WXL_XmlSource* source) {
            RULE(!g_bench->guarded([] { g_bench->element(); }).empty() && X->SourceSetText(source, "after", 5));
        };
        RULE(b.run("Interface\\Test\\RaisedUnder.lua", "o") == "after" && !X->NodeName(g_kept[2]) && !X->SourceSetText(g_keptSource, "x", 1));
        Quiet();
    }

    /// Last: the third extension is disabled, then the second.
    inline void CheckFaults()
    {
        Bench& b = *g_bench;
        for (int i = 0; i < kExtensions; ++i)
        {
            *b.onFile[i]   = [](WXL_XmlFile* file) { X->NodeAdd(file->root, nullptr, "Seen"); };
            *b.onSource[i] = [](WXL_XmlSource* source) {
                const std::string more = std::string(source->text, source->size) + "+";
                X->SourceSetText(source, more.data(), static_cast<uint32_t>(more.size()));
            };
        }
        *b.onFile[2] = [](WXL_XmlFile* file) {
            X->NodeAdd(file->root, nullptr, "Before");
            volatile int* nowhere = nullptr;
            *nowhere              = 1;
        };
        RULE(b.load("Interface\\Test\\Faults.xml", "<Ui/>") == "<Ui><Seen/><Seen/><Before/></Ui>");
        RULE(!b.running(2) && b.running(1) && b.running(0) && b.taint().empty());
        RULE(b.load("Interface\\Test\\Faults.xml", "<Ui/>") == "<Ui><Seen/><Seen/></Ui>" && b.run("Interface\\Test\\Faults.lua", "") == "++");
        *b.onSource[1] = [](WXL_XmlSource* source) {
            X->SourceSetText(source, "thrown", 6);
            wxl::detail::Boundary([] { throw 7; }); // as wxl::Xml::OnSource runs a function
        };
        RULE(b.run("Interface\\Test\\Faults.lua", "") == "thrown" && !b.running(1) && b.running(0));
        RULE(b.load("Interface\\Test\\Faults.xml", "<Ui/>") == "<Ui><Seen/></Ui>" && b.run("Interface\\Test\\Faults.lua", "") == "+");
        Quiet();
    }

    inline void CheckAll(Bench& bench)
    {
        g_bench = &bench;
        X       = bench.xml;
        CheckFiles();
        CheckSources();
        CheckWords();
        CheckFaults();
    }
#undef RULE
}
