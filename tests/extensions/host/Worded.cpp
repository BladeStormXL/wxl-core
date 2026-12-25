// SPDX-License-Identifier: GPL-3.0-or-later
// Test extension without a hook or a client address: words of the interface files through wxl::Xml. The copy named
// "words-a.dll" declares the words the test reads, "words-b.dll" one that faults, "words-c.dll" one that throws, each when a script asks it to. The
// words note what they did in one text, with the marks the test puts in it (Test_Mark), and in a few counters.

#include "wxl/Xml.hpp"
#include "wxl/wxl.hpp"

#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

using namespace wxl;

namespace
{
    Service<Interface> ui;
    Service<Xml>       xml;

    std::string order;

    /// The same members in the same order in the test.
    struct Counts
    {
        int tries = 0, last = 0, refused = 0, taken = 0, denied = 0, wrong = 0;
        const void *nodes[8] = {}, *levels[8] = {}; ///< what the first tries of relativeKey were given
    } counts;

    void Expect(bool what, const char* said)
    {
        if (what) return;
        ++counts.wrong;
        Log::Warn("wrong: {}", said);
    }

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
    Widget Follow(XmlCall& call, Widget from, std::string_view path)
    {
        for (const std::string& step : Split(path, "."))
        {
            from = step == "$parent" ? from.Parent() : call.Field(from, step);
            if (!from) break;
        }
        return from;
    }

    const char* As(XmlCall& call) { return call.Secure() ? "clean" : "tainted"; }

    void Declare()
    {
        // Declared before the word it runs after: the order is still mixin, then KeyValues.
        Expect(xml->Block("Object", "KeyValues", [](XmlCall& call, XmlNode block) {
            order += "keys;";
            for (XmlNode pair : block.Children())
            {
                const std::string_view key = pair.Attribute("key"), value = pair.Attribute("value"), type = pair.Attribute("type");
                if (key.empty()) continue;
                // The scope is the first name that is a table: none is called Missing, and Other is a text.
                const char* const scope = "Missing, Other ,Scope";
                const auto        set   = [&](const auto& name) {
                    bool written = false;
                    if (type == "global") written = call.Set(call.Self(), name, Global(value), scope);
                    else if (type == "number") written = call.Set(call.Self(), name, std::atof(std::string(value).c_str()), scope);
                    else if (type == "boolean") written = call.Set(call.Self(), name, value == "true", scope);
                    else written = call.Set(call.Self(), name, value, scope);
                    if (!written) ++counts.refused;
                };
                if (pair.Attribute("keyType") == "global") set(Global(key));
                else set(key);
            }
        }, After("mixin")).HasValue(), "KeyValues");
        Expect(xml->Attribute("Object", "mixin", [](XmlCall& call, std::string_view value) {
            order += "mixin;";
            for (const std::string& name : Split(value, ", ")) call.Mixin(call.Self(), name);
            call.Set(call.Self(), "afterMixin", true);
        }).HasValue(), "mixin");
        Expect(xml->Attribute("Object", "keepMixin", [](XmlCall& call, std::string_view value) {
            order += "kept:" + std::to_string(call.Mixin(call.Self(), value, XmlCall::Keep, "Scope")) + ";";
        }).HasValue(), "keepMixin");
        Expect(xml->Attribute("Region", "parentArray", [](XmlCall& call, std::string_view value) {
            call.Append(call.Self().Parent(), value, call.Self(), XmlCall::Once);
        }).HasValue(), "parentArray");
        Expect(xml->Attribute("Region", "Anchors/Anchor", "relativeKey", [](XmlCall& call, std::string_view value) -> bool {
            if (counts.tries < 8)
            {
                counts.nodes[counts.tries]  = call.Node().Raw();
                counts.levels[counts.tries] = call.Level().Raw();
            }
            ++counts.tries;
            if (call.Last()) ++counts.last;
            const Widget target = Follow(call, call.Self(), value);
            if (!target) return false;
            const std::string point(call.Node().Attribute("point"));
            order += std::string("anchor:") + As(call) + ";";
            order += call.Call(call.Self(), "SetPoint", point, target, point, 0, 0) ? "" : "failed;";
            return true;
        }, When::Done, Early()).HasValue(), "relativeKey");
        // Whole, for each kind of object: the last level that says it wins.
        Expect(xml->Attribute("Object", "radius", [](XmlCall& call, std::string_view value) {
            order += "radius:" + std::string(value) + ":" + As(call) + ";";
        }, When::Whole).HasValue(), "radius");
        // What a word at Done is given is there after the load: the block, its children, the level and no parent.
        Expect(xml->Block("Object", "Later", [](XmlCall& call, XmlNode block) {
            order += "later:" + std::string(block.Child("Inside").Attribute("VALUE")) + ":" + std::string(block.Child("Inside").Text()) +
                     ":" + As(call) + ";";
            Expect(block.Name() == "Later" && block.Parent() == call.Level() && !call.Level().Parent() &&
                       !call.Level().Next() && call.Level().Child("Later") == block && !block.Has("absent"),
                   "the copy of a level");
        }, When::Done).HasValue(), "Later");
        Expect(xml->Attribute("Frame", "settled", [](XmlCall& call, std::string_view) {
            order += std::string("settled:") + As(call) + ";";
        }, When::Done).HasValue(), "settled");

        // The moments of one level: a region made in the level finds what the frame's words at Base wrote.
        Expect(xml->Attribute("Texture", "probe", [](XmlCall& call, std::string_view) {
            order += call.Field(call.Self().Parent(), "Marked") ? "probe:found;" : "probe:early;";
        }).HasValue(), "probe");
        Expect(xml->Attribute("Frame", "marks", [](XmlCall& call, std::string_view) {
            order += "marks;";
            call.Set(call.Self(), "Marked", call.Self());
        }, When::Base).HasValue(), "marks");
        Expect(xml->Attribute("Frame", "late", [](XmlCall&, std::string_view) { order += "late;"; }, When::After).HasValue(), "late");
        // The method of the type, whatever the widget has under its name.
        Expect(xml->Attribute("Region", "typed", [](XmlCall& call, std::string_view point) {
            call.CallOfType(call.Self(), "SetPoint", point, call.Self().Parent());
            order += std::string("typed:") + As(call) + ";";
        }, When::Done).HasValue(), "typed");
        // The same with its error in the log alone.
        Expect(xml->Attribute("Region", "logged", [](XmlCall& call, std::string_view point) {
            const bool done = call.CallOfType(Logged(), call.Self(), "SetPoint", point, call.Self().Parent());
            order += std::string("logged:") + (done ? "1:" : "0:") + As(call) + ";";
        }, When::Done).HasValue(), "logged");
        // A method that is not there; an array read without a scope; a field that is no widget.
        Expect(xml->Attribute("Frame", "odd", [](XmlCall& call, std::string_view) {
            const Widget self = call.Self();
            Expect(!call.Call(self, "NoMethod") && !call.Field(self, "Nowhere"), "nothing there");
            Expect(call.Append(self, "List", 1) && call.Append(self, "List", 1) && call.Append(self, "List", 1, XmlCall::Once), "Append");
            Expect(!call.Append(self, "List", Global("Inner.deep")) && call.Append(self, "List", Global("Plain.Inner.deep")), "Append a global");
            Expect(call.Mixin(self, "Missing") == -1 && call.Mixin(self, "Plain.Other") == -1, "Mixin");
            Expect(!call.Set(self, Global("Missing"), 1) && call.Set(self, 7, true) && call.Set(self, "gone", nullptr), "Set");
            Expect(call.Set(self, "far", Global("Plain.Inner.deep.more")), "a path through a text");
            Expect(call.Set(self, "chained", Global("Behind"), "Scope"), "the __index of the scope");
        }, When::After).HasValue(), "odd");

        // The names of an `inherits` of several, which the client reads as one name, and so finds none. It takes a template
        // where its level ends.
        Expect(xml->Attribute("AnimationGroup", "inherits", [](XmlCall& call, std::string_view list) {
            const std::vector<std::string> names = Split(list, ", ");
            for (size_t i = 0; names.size() > 1 && i < names.size(); ++i) (call.Template(names[i]) ? counts.taken : counts.denied) += 1;
        }, TakesOver()).HasValue(), "inherits");
        Expect(xml->Attribute("Object", "lateTemplate", [](XmlCall& call, std::string_view name) {
            if (!call.Template(name)) ++counts.denied;
        }, When::Done).HasValue(), "lateTemplate");
        Expect(xml->Attribute("Object", "extraTemplate", [](XmlCall& call, std::string_view name) {
            (call.Template(name) ? counts.taken : counts.denied) += 1;
        }, When::After).HasValue(), "extraTemplate");
        Expect(xml->Attribute("Object", "baseTemplate", [](XmlCall& call, std::string_view name) {
            (call.Template(name) ? counts.taken : counts.denied) += 1;
        }, When::Base).HasValue(), "baseTemplate");

        // Refused: the same word on a base and on a type made from it, a word of the client, a loop, Early elsewhere.
        const auto nothing = [](XmlCall&, std::string_view) {};
        Expect(xml->Attribute("Frame", "mixin", nothing).Code() == Error::Denied, "a word held by a base");
        Expect(xml->Attribute("Button", "SETTLED", nothing).Code() == Error::Denied, "a word held, in another case");
        Expect(xml->Attribute("Texture", "settled", nothing).HasValue(), "a word of another type");
        Expect(xml->Attribute("Region", "parentKey", nothing).Code() == Error::Denied, "a word of the client");
        Expect(xml->Attribute("Region", "parentKey", nothing, TakesOver()).HasValue(), "a word taken over");
        Expect(xml->Attribute("Frame", "first", nothing, After("second")).HasValue(), "after nobody");
        Expect(xml->Attribute("Frame", "second", nothing, After("first")).Code() == Error::InvalidArgument, "a loop");
        Expect(xml->Attribute("Frame", "early", nothing, Early()).Code() == Error::InvalidArgument, "Early at Base");
        Expect(xml->Attribute("Frame", "Bad//Path", "x", nothing).Code() == Error::InvalidArgument, "a bad path");
    }

    char Letter()
    {
        char    path[MAX_PATH] = {};
        HMODULE module         = nullptr;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(&Letter), &module);
        GetModuleFileNameA(module, path, MAX_PATH);
        const std::string name = path;
        return name[name.size() - 5];
    }
}

/// For the test: puts its own mark among the notes, takes the notes, reads the counters.
extern "C" WXL_EXPORT void    Test_Mark(const char* text) { order += std::string(text) + ";"; }
extern "C" WXL_EXPORT void    Test_Take(char* out, size_t size)
{
    strncpy_s(out, size, order.c_str(), _TRUNCATE);
    order.clear();
}
extern "C" WXL_EXPORT Counts* Test_Counts(void) { return &counts; }

class Worded : public Extension
{
    void OnStart() override
    {
        if (!xml)
        {
            Log::Info("no wxl.xml");
            return;
        }
        // By a script, once the test has measured a client no word is declared for.
        switch (Letter())
        {
            case 'b':
                Expect(ui->AddFunction("Test_Broken", [](ScriptCall& call) {
                    return call.Return(xml->Attribute("Frame", "broken", [](XmlCall&, std::string_view) {
                        volatile int* nowhere = nullptr;
                        *nowhere              = 1;
                    }).HasValue());
                }).HasValue(), "Test_Broken");
                break;
            case 'c':
                Expect(ui->AddFunction("Test_Thrown", [](ScriptCall& call) {
                    return call.Return(xml->Attribute("Frame", "thrown", [](XmlCall&, std::string_view) { throw 7; }).HasValue());
                }).HasValue(), "Test_Thrown");
                break;
            default:
                Expect(ui->AddFunction("Test_Declare", [](ScriptCall& call) {
                    Declare();
                    return call.Return();
                }).HasValue(), "Test_Declare");
        }
    }
};

Export<Worded> extension;
