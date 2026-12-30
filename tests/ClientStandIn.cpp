// SPDX-License-Identifier: GPL-3.0-or-later
// wxl-client-stand-in <mode> <WarcraftXL64.dll> <built> <current> <scratch> [extension.dll]: stands in for a 64-bit
// client. It loads the real DLL, gives it the table of ext_host_start and the tables behind `get`, and tells it
// stages, frames, interface loads, messages and the events of its world. Its script state is the stand-in of FakeLua.hpp with a protected call
// whose errors are real jumps (setjmp, longjmp), over the frames of the DLL and of the extension. It looks for a
// file as a client does: the resolver then the provider it was given, on whatever thread opens the file.
//   full     every service, 1000 script errors, a fault, the closing stage then the stop
//   lines, lines-logless, lines-tableless  where the lines go: a client that logs, one whose tables have no log, one that opens none
//   world    OnWorldEnter and OnWorldLeave: a login, a map change, a logout, the world told before the player, the
//            player gone and back, a world left before the player came, a handler that faults in each event
//   world-closing, world-stop, world-left  the client closes from inside the world, with the closing stage or
//            with the stop alone, and after its own leave of the world
//   entities, entities-stop, entities-left  wxl.ecs: a table for each extension, the same at a second call, a name the
//            client does not take, one it opens nothing for, a load refused; each call into a table as its extension's
//            code; a fault in a life handler, a field handler and a system; a line logged late; the example; the
//            end with the closing stage inside the world, with the stop alone, and once the world was left
//   entities-client-fault  the client faults inside a function of a table: a child process ends on it
//   refused  a start with another abi, one with a short table
//   missing  a client without its "net" table and whose `open` answers null; a stop the closing stage never came before
//   language, language-older  the language of the client, to an extension of each stage, and once the client's text is gone; a
//            client that does not tell it
//   storage  wxl.storage: redirects and providers of several extensions in their order, a decline, an empty file,
//            existence, a transform, registering from a thread and from inside a redirect, two threads at once, a
//            fault in a redirect and in a provider on the main thread and on another, what is taken back and where
//   storage-end  the client closes while a thread is inside a provider; one registration too many
//   storage-older  a client whose "files" table ends before set_provider: redirects and no provider
//   storage-none  a client without its "files" table
//   storage-idle  an extension that registers nothing: the client is given neither a resolver nor a provider
//   progress wxl.progress: each call, the texts copied and cut, handles that are wrong or closed, other threads,
//            a text that cannot be read on the main thread and on another, the end with windows open
//   progress-none  a client without its "progress" table
//   looks    wxl.character-look: each call, before and after the client has read its tables, with and without a character,
//            with a newer model and with a 3.3.5 one; the listeners, taken off and added from inside a call, a fault and
//            an exception in one; a second service of the same name; the end
//   looks-none, looks-short  a client without its "looks" table, and one whose table ends before set_shown
//   looks-given  an extension given by path carries the choices of 0x52E and 0x52F to the table, and sends 0x52D;
//            skipped (77) without one
//   unload-fault  an extension that faults on a thread of its own during its load, and one during the unload
//   client-fault  the client faults inside a file read and inside a push an extension asked for: a child process
//            ends on each
//   older    a client whose "interface" and "files" tables are of version 1: taken as lacking them
//   script, script-older, script-short, script-globals  wxl.script: functions, widgets, kept functions, objects, tables,
//            the text of a global and the taint it leaves; a client whose "lua" table ends before keep_function, before
//            is_function, before get_global
//   script-throws  a C++ exception out of a function, a method, a constructor, the end of an object, an event's push and
//            a load handler: the extension is disabled, the rest goes on
//   settings the script functions of the settings sets and /wxl: arguments, limits, a set replaced, a script error
//            in a push, a callback that faults, the sets of a disabled extension, a value kept in the .ini
//   xml      wxl.xml: the words of extensions through a loader in the order of the client: security, moments, templates,
//            the end of a load, faults, a reload, the cost with and without words
//   xml-alone  one extension hears the interface files and another the scripts: the client tells each kind only while it is heard
//   xml-files  the files of wxl.xml: the rules of XmlFileRules.hpp through three extensions; the client is given a function while
//            one hears, and none before the first and after the last
//   xml-short, xml-moments  a client whose "xml" table ends before `moments`, one that tells no Base: no service
//   dbc      wxl.dbc over a file made for each table, the rules of DbcFiles.hpp, before the client reads its tables and after it ends
//   dbc-none a client without the "rows" table: no service
//   dbc-given  the same comparison over a folder of the game's files; skipped (77) without one
//   drawing  wxl.drawing: every answer, dead numbers, protected frames in and out of a combat with and without an addon's taint, a
//            request that was blocked, two extensions on one thing, a fault in the middle of a script, the end of an extension in
//            a combat then out of it, a reload, many widgets made and lost
//   drawing-first, drawing-turnless, drawing-maskless, drawing-effectless, drawing-ownless, drawing-animationless,
//   drawing-groupless, drawing-textless, drawing-lookless, drawing-scaleless, drawing-startless, drawing-cornerless
//            a client whose "drawing" table ends before set_picture, set_turn, set_masks, set_effect, set_own_drawing,
//            set_animation, set_group_end, set_text, set_look, set_scale, play_from, set_corners: what is there is served, the
//            animations and the ends of groups together or not at all
//   drawing-longer, drawing-short, drawing-none  a client whose "drawing" table holds more, ends before set_sub_level, is absent
//   login    the files, the end and the tooltips of the login screens, a folder of the archives, the frame under the mouse
//   login-older, login-mouseless  a client whose "interface", "files" and "widgets" tables end before those, and one whose
//            "widgets" table alone does
//   characters  wxl.characters: the states of the list, one inside another, the order, the limit, the answers, the look and the name of
//            a creation, several extensions on each, their ends
//   characters-end, characters-endless  the end of a login: inside the call, put off, refused, with faults; a client from before it
//   characters-short, characters-none  a client whose "characters" table ends before check_name, one without it: no service
//   variables  wxl.variables: declared, read, set, told to several extensions, one inside another, faults and ends
//   variables-any, variables-anyless  the changes of every setting, told to several extensions; a client from before them
//   variables-short, variables-none  a client whose "variables" table ends before set_changed, one without it: no service
//   spells   wxl.spells: a description, the tools, the replacements in and out of a fight, the attack, asked by several extensions
//   spells-short, spells-none  a client whose "spells" table ends before set_attack_policy, one without it: no service
//   given-spells  wxl.given-spells: several extensions called one after the other once the tables are read, a fault and an exception in
//            two, one that ended before, the bytes handed on as they are, files and rows read inside the call, too early and too late
//   given-spells-closing  a client that closes before it has read its tables
//   given-spells-older, given-spells-short, given-spells-none  a client whose "rows" table ends before use_newer, one whose ends before
//            give_spells, one without it: no service
//   tooltips  a line of a tooltip, its size told before its layout, the widgets that ended told from the frame and before a load
//   tooltips-older, tooltips-endless  a client whose "widgets" table ends before tooltip_line, one whose ends before set_ended
//   models   wxl.script: the display and the outfit of a model frame, of several extensions, with a script that runs inside the call, their
//            ends, a reload, many frames made and lost
//   models-older  a client whose "widgets" table ends before set_model_display
//   types    wxl.script: the animation and the keeping of a model, the models that can be drawn, the buttons of the mouse, the thumb of
//            a slider, script types declared and run, of several extensions, their ends, a reload inside a script
//   types-older, types-pastless  a client whose "widgets" table ends before set_model_animation, before set_mouse
//   items    wxl.items: the answers, the range and the lines of several extensions, every other service from inside a line, while
//            the client refuses its functions, a fault there
//   items-held  from inside a line: the settings, the messages, a table of entities, what a script gave, ranges of the disabled
//   items-short, items-none  a client whose "items" table ends before set_name_line, one without it: no service
//   sounds   wxl.held-sounds: sounds of several extensions, the places and the music they share, their ends, a reload, the end of one
//   sounds-short, sounds-none  a client whose "sound" table ends before set_ended, one without it: no service
//   hooks    wxl.hooks: what is said of a function, several extensions in their order, each refusal, one disabled on the main thread
//            and on another, a hook the client cannot take away, one put on while its extension is stopped; the end
//   hooks-held, hooks-left  the client closes while a thread is inside a hook, which ends in time or does not
//   hooks-beside, hooks-before  the same with that hook in a service of another extension, or on its way there
//   hooks-old  the same, on its way into an extension that has no WXL_Stop
//   hooks-below  the client closes from inside a hook, on the main thread
//   hooks-guard, hooks-guard-in  a fault in what a hook guards, called by the client itself or inside a service
//   hooks-ask  a hook that asks a service in vain, called by the client itself or inside a call of another extension
//   hooks-idle  the client closes while threads that were in a hook wait for work
//   hooks-short, hooks-none  a client whose "hooks" table is short, and one without it: no service
//   addons   wxl.addons: names of several extensions, what is asked of each, files loaded for an addon and refused elsewhere, faults,
//            a reload
//   addons-older  the same with a client that does not ask for the state while a load runs
//   addons-none  a client without the "addons" table: no service
//   other-state, other-state-older  a script error an extension raises on another state, over every kind of call it was reached
//            through; the same with a client that has no "addons" table
//   stages   wxl.stages: stages and models of several extensions, what each is told, the places they share, those that leave slowly, a
//            reload, the end of one
//   stages-creation  the screen where a character is made: the two models of the client, clothes, who holds it, and the end of it
//   stages-blur  the models blurred behind the others: whose they are, one removed, one the client made again, the end of the extension
//   stages-blurless  a client that has the stages without the blur
//   stages-older  a client that has the stages without that screen
//   stages-short, stages-none  a client whose "stages" table ends before has_bone, one without it: no service
//   numbers, numbers-archives  the files by their numbers, from a storage and from archives: read, asked for, redirected and provided,
//            from any thread, unknown, of another language
//   numbers-none  a client that does not know them: its "files" table ends before `number`, and digits are a name
//   amounts  wxl.amounts: the factors, the names of enchantments and the points of effects, one extension at a time on each, its end,
//            faults, the other services from inside, a text of a spell asked through another service
//   amounts-itemless, amounts-pointless  a client whose "amounts" table ends before set_enchantment_text, before set_effect_points
//   amounts-short, amounts-none  a client whose "amounts" table ends before set_factors, one without it: no service
//   given    an extension given by path is loaded and answers a handshake; skipped (77) without one

#include "host/ClientTables.hpp"
#include "tests/DbcFiles.hpp"
#include "tests/FakeLua.hpp"
#include "tests/LogText.hpp"
#include "tests/XmlFileRules.hpp"
#include "wxl/abi/CharacterLook.h"
#include "wxl/abi/Drawing.h"
#include "wxl/abi/Ecs.h"
#include "wxl/abi/Plugin.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <csetjmp>
#include <deque>
#include <functional>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

/// An element of an interface file.
struct ext_xml_node
{
    std::string                                      name, text;
    std::vector<std::pair<std::string, std::string>> attributes;
    ext_xml_node *                                   parent = nullptr, *first = nullptr, *next = nullptr;
};

namespace
{
    int g_failures = 0;
#define CHECK(cond) do { if (cond) {} else { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); ++g_failures; } } while (0)

    using fakelua::g;
    using fakelua::Value;

    std::string g_root;

    std::string ReadFile(const std::string& path)
    {
        std::ifstream     f(path, std::ios::binary);
        std::stringstream s;
        s << f.rdbuf();
        return s.str();
    }
    /// The two logs of a client's folder: the core's own file, and the client's, where a core with the errors alone logs.
    std::string OwnLog() { return ReadFile(g_root + "\\Logs\\wxl-core64.log"); }
    std::string ClientLog() { return ReadFile(g_root + "\\Logs\\Extensions.log"); }
    std::string Log() { return OwnLog() + ClientLog(); }

    using wxl::log::kVerbose;
    using logtext::Found;
    using logtext::Times;
    Found Logged(const std::string& text) { return logtext::Find(Log(), text); }
    /// Whether `first` comes before `second` in the log, both present.
    Found LoggedInOrder(const std::string& first, const std::string& second) { return logtext::FindInOrder(Log(), first, second); }
    Times Count(const std::string& text) { return logtext::CountIn(Log(), text); }

    void Stage(const std::string& name, const std::string& dll, const std::string& manifest)
    {
        const std::string dir = g_root + "\\Extensions\\" + name;
        CreateDirectoryA(dir.c_str(), nullptr);
        CHECK(CopyFileA(dll.c_str(), (dir + "\\" + name + ".dll").c_str(), FALSE));
        std::ofstream f(dir + "\\wxl.json", std::ios::binary | std::ios::trunc);
        f << manifest;
    }
    /// The manifest a build wrote, with `load` as its stage when given.
    std::string ManifestOf(const std::string& path, const char* load = nullptr)
    {
        std::string text = ReadFile(path);
        const size_t at  = text.find("\"arch\"");
        if (load && at != std::string::npos) text.insert(at, std::string("\"load\" : \"") + load + "\", ");
        return text;
    }

    // ---- the script state: FakeLua's stack, and a protected call whose errors jump ----

    int         g_state;            ///< its address is the state
    const char* g_taint = nullptr;  ///< whose code runs; null for the client's own
    jmp_buf*    g_jump  = nullptr;  ///< the innermost protected call
    int         g_trapped = 0;      ///< calls of a table after it was let go
    const char* g_where = "Test.lua:7:";
    int         g_wrongUses = 0;    ///< calls of protect without a function or with arguments the stack does not hold

    struct Registered
    {
        std::string name;
        ext_lua_fn  fn;
        void*       user;
    };
    std::vector<Registered> g_functions; ///< what register_function was given: in every context, built again or not
    int                     g_contexts = 0;

    void* LuaState() { return &g_state; }
    void  SetField(void* s, int index, const char* key)
    {
        const Value table = *fakelua::Slot(index);
        const Value value = g.stack.back();
        g.stack.pop_back();
        fakelua::Set(table, fakelua::String(key), value);
        (void)s;
    }
    /// Another script state, one an extension kept from before: its address is the state. A script error raised on it goes to where the
    /// client resumed it, however much stands in between, the protected calls of this one included.
    int g_other;
    void LeaveOther();

    /// Raises: the message with the position of the calling script, then the jump to the protected call.
    void Error(void* s, const char* message)
    {
        if (s == &g_other) LeaveOther();
        if (!g_jump)
        {
            std::printf("FATAL a script error outside a protected call: %s\n", message);
            ExitProcess(86);
        }
        {
            const std::string text = std::string(g_where) + " " + message;
            g.stack.push_back(fakelua::String(text));
        }
        longjmp(*g_jump, 1);
    }
    void RaiseMemory() { Error(nullptr, "not enough memory"); }

    /// Inside as_own: the running code takes no taint there.
    int g_untold = 0;
    /// Whether the client's protected call leaves the taint its function ended with on code it found clean: with
    /// get_global in the table, and not before.
    bool LeavesTaint();

    struct Frame
    {
        size_t      base, newBase;
        jmp_buf*    jump;
        const char* taint;
        int         untold;
        int         aside;
    };
    /// 1: a taint is set aside; 2: that, directly inside `load` of "addons", which may then load files. No other call passes a 2 on.
    int g_aside = 0;
    int g_protects = 0; ///< the protected calls that are open
    int Protect(void* s, int args, ext_lua_fn fn, void* user)
    {
        static Frame frames[64];
        // A wrong use: a message on top, nothing called.
        if (!fn || args < 0 || static_cast<size_t>(args) > g.stack.size() - g.base)
        {
            ++g_wrongUses;
            g.stack.push_back(fakelua::String("protect: no function, or arguments the stack does not hold"));
            return -1;
        }
        Frame&       frame = frames[g_protects++];
        frame              = Frame{ g.base, g.stack.size() - static_cast<size_t>(args), g_jump, g_taint, g_untold, g_aside };
        g_aside            = g_aside ? 1 : 0;
        jmp_buf here;
        int     answer;
        if (setjmp(here) == 0)
        {
            g_jump = &here;
            g.base = frame.newBase;
            answer = fn(s, user);
            const size_t held = g.stack.size() - frame.newBase;
            if (answer == -1)
            {
                // The value on top is the error.
                const Value error = held ? g.stack.back() : fakelua::Nil();
                g.stack.resize(frame.newBase);
                g.stack.push_back(error);
            }
            else if (answer < 0 || static_cast<size_t>(answer) > held)
            {
                g.stack.resize(frame.newBase);
                g.stack.push_back(fakelua::String("a function answered more results than its stack holds"));
                answer = -1;
            }
            else
            {
                // The results, from the top, take the place of the arguments.
                const size_t first = g.stack.size() - static_cast<size_t>(answer);
                g.stack.erase(g.stack.begin() + static_cast<ptrdiff_t>(frame.newBase), g.stack.begin() + static_cast<ptrdiff_t>(first));
            }
        }
        else
        {
            const Value error = g.stack.back();
            g.stack.resize(frame.newBase);
            g.stack.push_back(error);
            answer = -1;
        }
        g.base   = frame.base;
        g_jump   = frame.jump;
        g_untold = frame.untold;
        g_aside  = frame.aside;
        if (frame.taint || !LeavesTaint()) g_taint = frame.taint;
        --g_protects;
        return answer;
    }

    /// The client as it was where it resumed the other state.
    struct Resuming
    {
        jmp_buf     here;
        Frame       found;
        int         protects;
        Resuming*   outer;
    };
    Resuming* g_resuming = nullptr;
    void LeaveOther()
    {
        if (!g_resuming) std::printf("FATAL a script error on a state nobody resumed\n"), ExitProcess(86);
        longjmp(g_resuming->here, 1);
    }
    /// Runs `fn` as the client resumes the other state; false when an error raised on it came out.
    template <class F>
    bool Resumed(F&& fn)
    {
        Resuming one;
        one.found    = Frame{ g.base, g.stack.size(), g_jump, g_taint, g_untold, g_aside };
        one.protects = g_protects;
        one.outer    = g_resuming;
        const bool whole = setjmp(one.here) == 0;
        if (whole)
        {
            g_resuming = &one;
            fn();
        }
        else
        {
            g.base = one.found.base, g_jump = one.found.jump, g_taint = one.found.taint, g_untold = one.found.untold,
            g_aside = one.found.aside;
            g.stack.resize(one.found.newBase);
            g_protects = one.protects;
        }
        g_resuming = one.outer;
        return whole;
    }
    // ---- the globals an extension reads ----

    std::map<std::string, Value> g_globals;          ///< each with the taint of the code that wrote it
    int                          g_globalReads = 0;
    int                          g_failGlobal  = 0;  ///< the read that finds no memory for the name, counted from 1; 0: none
    int                          g_slotsAsked  = 0;  ///< by the check_stack just before
    /// A value an addon wrote, read: its taint is told to the code that runs.
    void Tell(const Value& v)
    {
        if (v.taint && !g_untold) g_taint = v.taint;
    }
    int Next(void* s, int index)
    {
        if (!fakelua::Next(s, index)) return 0;
        Tell(g.stack[g.stack.size() - 2]);
        Tell(g.stack.back());
        return 1;
    }
    /// The nil a field holds, with the taint of the code that wrote it.
    Value NilOf(const Value& table, const Value& key)
    {
        for (const auto& [name, value] : table.table->pairs)
            if (fakelua::Same(name, key)) return value;
        return fakelua::Nil();
    }
    void RawGetI(void* s, int index, int n)
    {
        const Value table = *fakelua::Slot(index);
        fakelua::RawGetI(s, index, n);
        // A nil tells who wrote it, as any value.
        if (table.type == 5 && !g.stack.back().type) g.stack.back() = NilOf(table, fakelua::Number(n));
        Tell(g.stack.back());
    }
    int GetGlobal(void* s, const char* name)
    {
        // Without a slot asked for: a use the client does not check, and the core must not make.
        if (!g_slotsAsked) ++g_wrongUses;
        g_slotsAsked = 0;
        if (s != &g_state || !name || ++g_globalReads == g_failGlobal) return -1;
        const auto found = g_globals.find(name);
        if (found == g_globals.end())
        {
            fakelua::PushNil(s);
            return 0;
        }
        // The value as it is, its taint with it, and that taint told to the code that runs.
        g.stack.push_back(found->second);
        Tell(found->second);
        return found->second.type;
    }

    int g_xmlUnder = 0; ///< inside run_with of "xml", and not in a function the client called since
    int g_xmlAside = 0; ///< as_own, execute or signal_event used there: the taint would be put aside
    int  IsSecure(void*) { return g_taint == nullptr; }
    void AsOwn(void (*fn)(void*), void* user)
    {
        if (g_xmlUnder) ++g_xmlAside;
        const char* found = g_taint;
        const int   aside = std::exchange(g_aside, g_aside || g_taint ? 1 : 0);
        g_taint           = nullptr;
        ++g_untold;
        fn(user);
        --g_untold;
        g_aside = aside;
        g_taint = found;
    }

    // ---- script functions kept, and the widgets ----

    /// A script function: what it does with its arguments (false: it raises), and the addon that wrote it.
    struct ScriptFn
    {
        std::function<bool(const std::vector<Value>&)> body;
        const char*                                    taint = nullptr;
        bool                                           step  = false; ///< one of the core's own, for the words of the interface files
    };
    struct KeptFn
    {
        ScriptFn*   fn;
        const char* taint; ///< the taint it runs under; null: the one in place at the call
        Value       value; ///< what was kept: a function, or a table that can be called
    };
    std::map<uint64_t, KeptFn> g_keptFns;
    uint64_t                   g_lastKeptFn = 0;
    std::vector<std::string>   g_handled;   ///< the script errors that went to the error handler
    int                        g_dropsOfUnknown = 0;
    /// The functions kept for an extension: without the five the core keeps for itself at each load.
    size_t Kept()
    {
        size_t count = 0;
        for (const auto& [kept, held] : g_keptFns) count += held.fn->step ? 0 : 1;
        return count;
    }

    Value FunctionValue(std::function<bool(const std::vector<Value>&)> body, const char* taint = nullptr)
    {
        Value v    = fakelua::Nil();
        v.type     = 6;
        v.function = new ScriptFn{ std::move(body), taint }; // left to the process exit
        return v;
    }

    /// A table that can be called: here, one that carries a function as its metatable's `__call` would. `gone` says
    /// the `__call` was taken away since.
    Value CallableValue(std::function<bool(const std::vector<Value>&)> body, const char* taint = nullptr)
    {
        Value v    = fakelua::NewTable();
        v.function = new ScriptFn{ std::move(body), taint }; // left to the process exit
        return v;
    }
    std::set<void*> g_gone; ///< the functions whose table lost its `__call`

    uint64_t KeepFunction(void*, int index)
    {
        const Value* v = fakelua::Slot(index);
        if (!v || (v->type != 6 && v->type != 5) || !v->function) return 0;
        auto* fn = static_cast<ScriptFn*>(v->function);
        // What an addon wrote is the addon's, and so is what an addon's code hands over.
        g_keptFns[++g_lastKeptFn] = KeptFn{ fn, fn->taint ? fn->taint : g_taint, *v };
        return g_lastKeptFn;
    }

    struct KeptCall
    {
        ScriptFn* fn;
        int (*push)(void*, void*);
        void* user;
        std::vector<Value> forwarded; ///< passed after what `push` pushed
    };
    int KeptBody(void* s, void* user)
    {
        auto*     call   = static_cast<KeptCall*>(user);
        const int pushed = call->push ? call->push(s, call->user) : 0;
        if (g_gone.count(call->fn)) Error(s, "attempt to call a table value");
        {
            std::vector<Value> args(g.stack.end() - pushed, g.stack.end());
            args.insert(args.end(), call->forwarded.begin(), call->forwarded.end());
            if (call->fn->body(args))
            {
                g.stack.resize(g.base);
                return 0;
            }
        }
        Error(s, "the kept function raised");
        return 0;
    }
    int g_otherContext; ///< its address is a script state of another context

    int RunFunction(uint64_t kept, int (*push)(void*, void*), void* user, void* from, int first)
    {
        const auto found = g_keptFns.find(kept);
        if (found == g_keptFns.end()) return 0;
        // Copies: the function may drop itself while it runs.
        KeptCall          call{ found->second.fn, push, user, {} };
        const char* const before = g_taint;
        const size_t      size   = g.stack.size();
        if (from)
        {
            // The values of the running function from `first` to its top, each with its own taint: a copy takes
            // none from another, and tells its own to a function kept without one.
            for (size_t at = g.base + static_cast<size_t>(first) - 1; at < size; ++at)
            {
                call.forwarded.push_back(g.stack[at]);
                if (g.stack[at].taint) g_taint = g.stack[at].taint;
            }
        }
        if (found->second.taint) g_taint = found->second.taint;
        // What the function reads can tell its taint, inside as_own too.
        const int untold = g_untold;
        g_untold         = 0;
        const int answer = Protect(&g_state, 0, &KeptBody, &call);
        g_untold         = untold;
        if (answer < 0) g_handled.push_back(g.stack.back().type == 4 ? *g.stack.back().text : "?");
        g.stack.resize(size);
        g_taint = before;
        return answer >= 0;
    }
    int CallFunction(uint64_t kept, int (*push)(void*, void*), void* user) { return RunFunction(kept, push, user, nullptr, 0); }
    int ForwardFunction(uint64_t kept, int (*push)(void*, void*), void* user, void* from, int first)
    {
        if (first < 1 || from != &g_state) return 0;
        return RunFunction(kept, push, user, from, first);
    }
    int IsFunction(uint64_t kept, void*, int index)
    {
        const auto   found = g_keptFns.find(kept);
        const Value* v     = fakelua::Slot(index);
        if (found == g_keptFns.end() || !v || v->type != found->second.value.type) return 0;
        return v->type == 5 ? v->table == found->second.value.table : v->function == found->second.value.function;
    }
    void DropFunction(uint64_t kept)
    {
        if (!g_keptFns.erase(kept)) ++g_dropsOfUnknown;
    }

    struct WidgetObject
    {
        std::string            name, type;
        uint64_t               parent = 0;
        bool                   alive = true, shown = true;
        float                  width = 0, scale = 1, alpha = 1;
        std::function<void()>  layout; ///< runs when the rectangle is asked, as OnSizeChanged scripts would
        Value                  object; ///< what a script holds
        bool                   isProtected = false;
        uint32_t               clip = 0, ties = 0; ///< what "drawing" was asked, stock at 0
        int32_t                level = 0, subLevel = 0;
        std::optional<ext_drawing_picture> picture;
        float                  turn[3] = {}; ///< turns, and the point
        std::vector<ext_drawing_mask>     masks;
        std::optional<ext_drawing_effect> effect;
        std::vector<float>                corners; ///< eight, or none at rest
        bool                              ownOff = false;
        std::optional<ext_drawing_animation> change; ///< of an animation
        uint32_t                             end = 0; ///< of a group
        std::optional<ext_drawing_text>      text;
        uint32_t                             look = 0;
        float                                ownScale = 1;
        bool                                 plays = false; ///< of a group
        float                                playedFrom = -1;
        uint32_t                             display = 0; ///< of a model frame
        std::optional<ext_model_outfit>      outfit;
        int32_t                              animation = -1, variation = -1; ///< held; -1: it stands
        bool                                 kept = false, held = false; ///< its model while hidden; the thumb of a slider
        std::pair<uint32_t, uint32_t>        past{};                     ///< the flags and the buttons of set_mouse
        std::map<std::string, Value>         handlers; ///< of the script types an extension declared
        std::function<void()>                script; ///< its OnPlay, or its OnUpdateModel: run once
    };
    std::deque<WidgetObject> g_widgetObjects; ///< a handle is a place plus one, never given again

    WidgetObject* WidgetOf(uint64_t widget)
    {
        if (!widget || widget > g_widgetObjects.size()) return nullptr;
        WidgetObject& object = g_widgetObjects[static_cast<size_t>(widget - 1)];
        return object.alive ? &object : nullptr;
    }
    uint64_t MakeWidget(const char* name, const char* type, uint64_t parent = 0)
    {
        g_widgetObjects.push_back(WidgetObject{ name, type, parent, true, true, 0, 1, 1, nullptr, fakelua::NewTable() });
        return g_widgetObjects.size();
    }
    uint64_t WidgetFromScript(void*, int index)
    {
        const Value* v = fakelua::Slot(index);
        if (!v || v->type != 5) return 0;
        for (size_t i = 0; i < g_widgetObjects.size(); ++i)
            if (g_widgetObjects[i].alive && g_widgetObjects[i].object.table == v->table) return i + 1;
        return 0;
    }
    int WidgetPush(void*, uint64_t widget)
    {
        const WidgetObject* object = WidgetOf(widget);
        if (object) g.stack.push_back(object->object);
        return object ? 1 : 0;
    }
    int g_aliveAsked = 0;
    int WidgetAlive(uint64_t widget) { return ++g_aliveAsked, WidgetOf(widget) != nullptr; }
    /// One text for each type, good for the whole session, as the client's.
    const char* WidgetType(uint64_t widget)
    {
        static std::set<std::string> types;
        const WidgetObject* object = WidgetOf(widget);
        return object ? types.insert(object->type).first->c_str() : nullptr;
    }
    int WidgetIsType(uint64_t widget, const char* type)
    {
        const WidgetObject* object = WidgetOf(widget);
        if (!object) return 0;
        const auto is     = [&](const char* name) { return !_stricmp(object->type.c_str(), name); };
        const bool moves  = is("Alpha") || is("Translation"), group = is("AnimationGroup");
        const bool region = !moves && !group, frame = region && !is("Texture") && !is("FontString");
        const auto asked  = [&](const char* name) { return !_stricmp(type, name); };
        return is(type) || asked("Object") || (region && asked("Region")) || (frame && asked("Frame")) || (moves && asked("Animation"));
    }
    const char* WidgetName(uint64_t widget)
    {
        static std::string copy; // valid until the next call, as the client's
        const WidgetObject* object = WidgetOf(widget);
        if (!object) return nullptr;
        copy = object->name;
        return copy.c_str();
    }
    uint64_t WidgetParent(uint64_t widget)
    {
        const WidgetObject* object = WidgetOf(widget);
        return object && WidgetOf(object->parent) ? object->parent : 0;
    }
    int WidgetShown(uint64_t widget)
    {
        const WidgetObject* object = WidgetOf(widget);
        return object && object->shown;
    }
    int WidgetVisible(uint64_t widget)
    {
        const WidgetObject* object = WidgetOf(widget);
        return object && object->shown && (!object->parent || WidgetVisible(object->parent));
    }
    int WidgetRect(uint64_t widget, float* left, float* bottom, float* width, float* height)
    {
        WidgetObject* object = WidgetOf(widget);
        if (!object) return 0;
        if (object->layout)
        {
            const std::function<void()> layout = object->layout;
            layout();
            object = WidgetOf(widget);
            if (!object) return 0;
        }
        *left = 1, *bottom = 2, *width = object->width, *height = 4;
        return 1;
    }
    float WidgetScale(uint64_t widget)
    {
        const WidgetObject* object = WidgetOf(widget);
        return object ? object->scale : 0;
    }
    float WidgetAlpha(uint64_t widget)
    {
        const WidgetObject* object = WidgetOf(widget);
        return object ? object->alpha : 0;
    }
    uint64_t g_mouseOn = 0;
    int      g_mouseAsked = 0;
    uint64_t WidgetMouse() { return ++g_mouseAsked, WidgetOf(g_mouseOn) ? g_mouseOn : 0; }
    /// The lines of the tooltips, and what the client tells of them and of the widgets that end.
    std::map<uint64_t, std::vector<std::array<uint64_t, 2>>> g_tooltipLines;
    void (*g_tooltipSized)(uint64_t) = nullptr;
    void (*g_widgetEnded)(uint64_t)  = nullptr;
    int      g_sizedSets = 0, g_endedSets = 0;
    uint64_t WidgetLine(uint64_t tooltip, uint32_t line, int right)
    {
        const auto found = g_tooltipLines.find(tooltip);
        return found == g_tooltipLines.end() || !WidgetOf(tooltip) || !line || line > found->second.size() ? 0 : found->second[line - 1][right ? 1 : 0];
    }
    int WidgetSized(void (*fn)(uint64_t)) { return ++g_sizedSets, g_tooltipSized = fn, 1; }
    int WidgetEnds(void (*fn)(uint64_t)) { return ++g_endedSets, g_widgetEnded = fn, 1; }
    /// The number dies, then it is told.
    void EndWidget(uint64_t widget)
    {
        WidgetObject* const object = WidgetOf(widget);
        if (!object) return;
        object->alive = false;
        if (g_widgetEnded) g_widgetEnded(widget);
    }
    void RunScript(WidgetObject& w)
    {
        if (const auto script = std::exchange(w.script, nullptr)) script();
    }
    int g_modelSets = 0;
    WidgetObject* ModelOf(uint64_t widget)
    {
        ++g_modelSets;
        WidgetObject* const object = WidgetOf(widget);
        return object && (object->type == "PlayerModel" || object->type == "DressUpModel") ? object : nullptr;
    }
    int WidgetDisplay(uint64_t widget, uint32_t display)
    {
        WidgetObject* const w = ModelOf(widget);
        if (!w || display > 1000) return 0;
        w->display = display;
        RunScript(*w);
        return 1;
    }
    /// Race 9: the memory runs out inside, after the script of the frame has run.
    int WidgetOutfit(uint64_t widget, const ext_model_outfit* outfit)
    {
        WidgetObject* const w = ModelOf(widget);
        if (!w || (outfit && (outfit->struct_size < sizeof *outfit || !outfit->display || outfit->display > 1000 || !outfit->race ||
                              outfit->race > 11)))
            return 0;
        const bool lost = outfit && outfit->race == 9;
        if (outfit && !lost) w->outfit = *outfit;
        if (!outfit) w->outfit.reset();
        RunScript(*w);
        return lost ? 0 : 1;
    }
    int WidgetAnimation(uint64_t widget, int32_t animation, int32_t variation)
    {
        WidgetObject* const w = ModelOf(widget);
        if (!w || animation < -1 || variation < -1 || animation > 0xFFFF || variation > 0xFFFF) return 0;
        w->animation = animation, w->variation = variation;
        return 1;
    }
    /// A frame named "Full": the memory runs out inside, after the script of the frame has run.
    int WidgetKeep(uint64_t widget, int on)
    {
        WidgetObject* const w = ModelOf(widget);
        if (!w) return 0;
        const bool lost = on && w->name == "Full";
        if (!lost) w->kept = on != 0;
        RunScript(*w);
        return lost ? 0 : 1;
    }
    void (*g_modelReady)(uint64_t)                    = nullptr;
    void (*g_mouseButton)(uint64_t, uint32_t, int)    = nullptr;
    int g_readySets = 0, g_buttonSets = 0;
    int WidgetReady(void (*fn)(uint64_t)) { return ++g_readySets, g_modelReady = fn, 1; }
    int WidgetButton(void (*fn)(uint64_t, uint32_t, int)) { return ++g_buttonSets, g_mouseButton = fn, 1; }
    int WidgetThumb(uint64_t slider)
    {
        const WidgetObject* const w = WidgetOf(slider);
        return w && w->type == "Slider" && w->held;
    }

    int g_pastSets = 0;
    bool InCombat();
    std::function<void()> g_onRefusal; ///< a handler of the event of a refused action
    int WidgetPast(uint64_t frame, uint32_t flags, uint32_t buttons)
    {
        ++g_pastSets;
        if (!WidgetIsType(frame, "Frame") || flags > 3 || buttons > 31) return 0;
        // A tainted script in combat, on any frame: the interface is told inside.
        if (InCombat() && g_taint)
        {
            if (g_onRefusal) g_onRefusal();
            return -1;
        }
        WidgetObject* const w = WidgetOf(frame);
        return w->past = { flags, buttons }, 1;
    }

    std::string Lower(std::string text)
    {
        for (char& c : text) c = char(std::tolower(uint8_t(c)));
        return text;
    }
    /// The script types: the arguments of each name, and the kinds that have it. OnShow is the client's.
    struct DeclaredType
    {
        std::string           arguments;
        std::set<std::string> kinds;
    };
    std::map<std::string, DeclaredType> g_scriptTypes;
    int                                 g_declared = 0;
    int WidgetDeclare(const char* kind, const char* name, const char* arguments)
    {
        ++g_declared;
        const std::string asked = name;
        if (!std::set<std::string>{ "Frame", "Button", "PlayerModel" }.contains(kind) || !asked.starts_with("On") || asked == "OnShow" ||
            !arguments || !std::string(arguments).starts_with("self"))
            return 0;
        DeclaredType& type = g_scriptTypes.try_emplace(Lower(asked), DeclaredType{ arguments, {} }).first->second;
        if (type.arguments != arguments) return 0;
        type.kinds.insert(kind);
        return 1;
    }
    int WidgetRun(uint64_t widget, const char* name, int count)
    {
        // A count the stack has not: a use the core must not make.
        if (!name || count < 0 || size_t(count) > g.stack.size() - g.base) return ++g_wrongUses, 0;
        const size_t              rest    = g.stack.size() - size_t(count);
        const WidgetObject* const w       = WidgetOf(widget);
        const auto                found   = w ? w->handlers.find(Lower(name)) : std::map<std::string, Value>::const_iterator{};
        const bool                has     = w && count <= 99 && g_scriptTypes.contains(Lower(name)) && found != w->handlers.end();
        const char* const         before  = g_taint;
        const int                 context = g_contexts;
        if (has)
        {
            KeptCall call{ static_cast<ScriptFn*>(found->second.function), nullptr, nullptr, { w->object } };
            for (size_t at = rest; at < g.stack.size(); ++at)
            {
                call.forwarded.push_back(g.stack[at]);
                if (g.stack[at].taint) g_taint = g.stack[at].taint;
            }
            g.stack.resize(rest);
            if (call.fn->taint) g_taint = call.fn->taint;
            const int untold = std::exchange(g_untold, 0);
            if (Protect(&g_state, 0, &KeptBody, &call) < 0) g_handled.push_back(g.stack.back().type == 4 ? *g.stack.back().text : "?");
            g_untold = untold;
        }
        if (context == g_contexts) g.stack.resize(rest);
        g_taint = before;
        return has;
    }

    ext_widgets_api g_widgets = { sizeof(ext_widgets_api), 1, &WidgetFromScript, &WidgetPush, &WidgetAlive, &WidgetType,
                                  &WidgetIsType, &WidgetName, &WidgetParent, &WidgetShown, &WidgetVisible, &WidgetRect,
                                  &WidgetScale, &WidgetAlpha, &WidgetMouse, &WidgetLine, &WidgetSized, &WidgetEnds,
                                  &WidgetDisplay, &WidgetOutfit, &WidgetAnimation, &WidgetReady, &WidgetKeep, &WidgetButton,
                                  &WidgetThumb, &WidgetDeclare, &WidgetRun, &WidgetPast };
    bool g_noWidgets = false; ///< a client of before the "widgets" table

    // ---- the objects: userdata with methods, ended by a collection the test runs, and when the state is made anew ----

    struct StandType
    {
        std::string             name;
        std::vector<ext_method> methods;
        void (*ended)(uint64_t) = nullptr;
    };
    struct StandObject
    {
        uint32_t type    = 0;
        int      holds   = 0;     ///< the host's
        int      scripts = 0;     ///< script variables that hold it: the test's doing
        bool     over    = false;
    };
    std::deque<StandType>   g_standTypes;
    std::deque<StandObject> g_standObjects;      ///< a number is a place plus one, never given again
    bool                    g_noObjects = false; ///< a client of before the "objects" table
    uint64_t                g_endInCreate = 0;   ///< an object the collector takes in the middle of the next create
    int                     g_endsInCreate = 0;

    StandObject* StandOf(uint64_t object)
    {
        return object && object <= g_standObjects.size() ? &g_standObjects[static_cast<size_t>(object - 1)] : nullptr;
    }
    Value ObjectValue(uint64_t object)
    {
        Value v    = fakelua::Nil();
        v.type     = 7;
        v.function = reinterpret_cast<void*>(static_cast<uintptr_t>(object));
        return v;
    }
    void EndObject(uint64_t object)
    {
        StandObject* held = StandOf(object);
        if (!held || held->over) return;
        held->over = true;
        g_standTypes[held->type - 1].ended(object);
    }
    /// A collection: what neither the host nor a script holds is over. Answers how many.
    int CollectObjects()
    {
        int ended = 0;
        for (size_t i = 0; i < g_standObjects.size(); ++i)
            if (!g_standObjects[i].over && !g_standObjects[i].holds && !g_standObjects[i].scripts) EndObject(i + 1), ++ended;
        return ended;
    }
    uint32_t ObjectAddType(const char* name, const ext_method* methods, uint32_t count, void (*ended)(uint64_t))
    {
        if (!name || !*name || !ended) return 0;
        for (const StandType& known : g_standTypes)
            if (known.name == name) return 0;
        StandType type{ name, {}, ended };
        for (uint32_t i = 0; i < count; ++i)
        {
            if (!methods[i].name || !*methods[i].name || !methods[i].fn) return 0;
            for (const ext_method& known : type.methods)
                if (!std::strcmp(known.name, methods[i].name)) return 0;
            type.methods.push_back(ext_method{ _strdup(methods[i].name), methods[i].fn, methods[i].user });
        }
        g_standTypes.push_back(std::move(type));
        return static_cast<uint32_t>(g_standTypes.size());
    }
    uint64_t ObjectCreate(uint32_t type)
    {
        if (!type || type > g_standTypes.size()) return 0;
        // The allocation runs a collection step: the end of another object is told before this call returns.
        if (g_endInCreate)
        {
            const uint64_t taken = g_endInCreate;
            g_endInCreate        = 0;
            ++g_endsInCreate;
            EndObject(taken);
        }
        g_standObjects.push_back(StandObject{ type, 1, 0, false });
        return g_standObjects.size();
    }
    uint64_t ObjectFromScript(void*, int index, uint32_t type)
    {
        const Value* v = fakelua::Slot(index);
        if (!v || v->type != 7) return 0;
        const uint64_t     object = reinterpret_cast<uintptr_t>(v->function);
        const StandObject* held   = StandOf(object);
        return held && !held->over && held->type == type ? object : 0;
    }
    int ObjectPush(void*, uint64_t object)
    {
        const StandObject* held = StandOf(object);
        if (!held || held->over) return 0;
        g.stack.push_back(ObjectValue(object));
        return 1;
    }
    int ObjectAlive(uint64_t object)
    {
        const StandObject* held = StandOf(object);
        return held && !held->over;
    }
    int ObjectHold(uint64_t object)
    {
        StandObject* held = StandOf(object);
        if (!held || held->over) return 0;
        ++held->holds;
        return 1;
    }
    void ObjectRelease(uint64_t object)
    {
        StandObject* held = StandOf(object);
        if (held && !held->over && held->holds) --held->holds;
    }
    ext_objects_api g_objectsApi = { sizeof(ext_objects_api), 1, &ObjectAddType, &ObjectCreate, &ObjectFromScript, &ObjectPush,
                                     &ObjectAlive, &ObjectHold, &ObjectRelease };

    /// A stack takes 2000 values more at most, as a script state has its limit.
    int CheckStack(void* s, int extra)
    {
        g_slotsAsked = extra;
        return extra <= 2000 ? fakelua::CheckStack(s, extra) : 0;
    }

    ext_lua_api g_lua = {
        sizeof(ext_lua_api), 1, &LuaState, &fakelua::GetTop, &fakelua::SetTop, &CheckStack, &fakelua::Type,
        &fakelua::ToBoolean, &fakelua::ToNumber, &fakelua::ToLString, &Next, &RawGetI, &fakelua::RawSet,
        &SetField, &fakelua::PushNil, &fakelua::PushBoolean, &fakelua::PushNumber, &fakelua::PushLString,
        &fakelua::CreateTable, &Error, &Protect, &IsSecure, &AsOwn, &KeepFunction, &CallFunction, &DropFunction,
        &IsFunction, &ForwardFunction, &GetGlobal,
    };
    bool LeavesTaint() { return g_lua.struct_size >= sizeof(ext_lua_api); }

    // ---- the interface files: the "xml" table, and a loader that tells the levels in the client's order ----

    using XmlPairs = std::vector<std::pair<std::string, std::string>>;

    ext_xml_node* El(const char* name, XmlPairs attributes = {}, const std::vector<ext_xml_node*>& children = {}, const char* text = "")
    {
        static std::deque<ext_xml_node> nodes;
        ext_xml_node&                   node = nodes.emplace_back();
        node.name = name, node.text = text, node.attributes = std::move(attributes);
        ext_xml_node* last = nullptr;
        for (ext_xml_node* child : children)
        {
            child->parent = &node;
            (last ? last->next : node.first) = child;
            last = child;
        }
        return &node;
    }

    struct XmlTemplate
    {
        ext_xml_node* node  = nullptr;
        const char*   taint = nullptr; ///< the addon that defined it
        bool          busy  = false;   ///< being loaded
    };
    std::map<std::string, XmlTemplate> g_xmlTemplates;
    std::vector<const XmlTemplate*>    g_xmlHeld; ///< those being loaded, the innermost last

    /// One call of the function of set_element.
    struct XmlTold
    {
        uint32_t    moment;
        uint64_t    widget;
        const char* level;   ///< the taint of the level
        const char* inPlace; ///< the one in place where the function was called
    };
    std::vector<XmlTold> g_xmlTold;
    void (*g_onElement)(uint32_t, uint64_t, const ext_xml_node*) = nullptr;
    void (*g_onDone)(uint64_t, int)                              = nullptr;
    int                g_xmlInside  = 0; ///< functions of set_element and set_done that run

    int                g_xmlCalls   = 0; ///< how many times one of the two was called
    int                g_xmlRefused = 0; ///< numbers run_with was given and never told
    int                g_xmlDones[2] = {};
    bool               g_xmlSilent  = false; ///< level_taint answers 0
    bool               g_xmlLies    = false; ///< level_taint answers a number run_with refuses
    std::vector<std::string> g_xmlTaints; ///< the number of one is its place plus two

    const char*   XmlName(const ext_xml_node* node) { return g_xmlInside && node ? node->name.c_str() : nullptr; }
    const char*   XmlText(const ext_xml_node* node) { return g_xmlInside && node && !node->text.empty() ? node->text.c_str() : nullptr; }
    const char*   XmlSaid(const ext_xml_node* node, const char* key)
    {
        for (const auto& [name, value] : node->attributes)
            if (!_stricmp(name.c_str(), key)) return value.c_str();
        return nullptr;
    }
    const char*   XmlAttribute(const ext_xml_node* node, const char* key) { return g_xmlInside && node ? XmlSaid(node, key) : nullptr; }
    int           XmlAttributeAt(const ext_xml_node* node, uint32_t index, const char** key, const char** value)
    {
        if (!g_xmlInside || !node || index >= node->attributes.size()) return 0;
        if (key) *key = node->attributes[index].first.c_str();
        if (value) *value = node->attributes[index].second.c_str();
        return 1;
    }
    ext_xml_node* XmlParent(const ext_xml_node* node) { return g_xmlInside && node ? node->parent : nullptr; }
    ext_xml_node* XmlFirst(const ext_xml_node* node) { return g_xmlInside && node ? node->first : nullptr; }
    ext_xml_node* XmlNext(const ext_xml_node* node) { return g_xmlInside && node ? node->next : nullptr; }

    /// Runs a function given to the table as the code of the client: the taint aside, unable to rise. What it leaves
    /// on the stack would be removed: the core leaves nothing.
    template <class Fn>
    void AsClient(Fn fn)
    {
        const char* const taint  = g_taint;
        const int         untold = g_untold, under = g_xmlUnder;
        const size_t      size   = g.stack.size();
        g_taint    = nullptr;
        g_untold   = 1;
        g_xmlUnder = 0;
        ++g_xmlInside;
        ++g_xmlCalls;
        fn();
        --g_xmlInside;
        CHECK(g.stack.size() == size);
        g_xmlUnder = under;
        g_untold   = untold;
        g_taint    = taint;
    }

    /// A template an addon defined, or an element inside one, has the taint of that template; else the one in place.
    const char* XmlLevelOf(const ext_xml_node* node)
    {
        for (const ext_xml_node* at = node; at; at = at->parent)
            for (size_t i = g_xmlHeld.size(); i-- > 0;)
                if (g_xmlHeld[i]->node == at) return g_xmlHeld[i]->taint ? g_xmlHeld[i]->taint : g_taint;
        return g_taint;
    }
    void XmlTell(uint32_t moment, uint64_t widget, const ext_xml_node* node)
    {
        if (!g_onElement || !WidgetOf(widget)) return;
        g_xmlTold.push_back(XmlTold{ moment, widget, node ? XmlLevelOf(node) : nullptr, g_taint });
        AsClient([&] { g_onElement(moment, widget, node); });
        g_xmlTold.pop_back();
    }
    uint64_t XmlLevelTaint(uint64_t widget)
    {
        if (g_xmlTold.empty() || g_xmlTold.back().widget != widget || g_xmlTold.back().moment == 3 || g_xmlSilent) return 0;
        if (g_xmlLies) return 4242;
        const char* const taint = g_xmlTold.back().level;
        if (!taint) return 1;
        for (size_t i = 0; i < g_xmlTaints.size(); ++i)
            if (g_xmlTaints[i] == taint) return i + 2;
        g_xmlTaints.push_back(taint);
        return g_xmlTaints.size() + 1;
    }
    int XmlRunWith(uint64_t taint, void (*fn)(void*), void* data)
    {
        if (!g_xmlInside || !fn || !taint || taint > g_xmlTaints.size() + 1)
        {
            ++g_xmlRefused;
            return 0;
        }
        static std::set<std::string> names; // what a value keeps is good for the whole run
        const char* const found  = g_taint;
        const int         untold = g_untold;
        const size_t      size   = g.stack.size();
        g_untold = 0;
        if (taint > 1) g_taint = names.insert(g_xmlTaints[static_cast<size_t>(taint - 2)]).first->c_str();
        ++g_xmlUnder;
        fn(data);
        --g_xmlUnder;
        CHECK(g.stack.size() == size);
        g_untold = untold;
        g_taint  = found;
        return 1;
    }
    void XmlSetElement(void (*fn)(uint32_t, uint64_t, const ext_xml_node*)) { g_onElement = fn; }
    void XmlSetDone(void (*fn)(uint64_t, int)) { g_onDone = fn; }

    void XmlLevel(uint64_t widget, const ext_xml_node* node);
    /// One name of an `inherits`: the client locks the template while it loads it, and puts its taint in place for a
    /// frame alone.
    template <class Fn>
    bool XmlInherit(uint64_t widget, const std::string& name, Fn load)
    {
        const auto found = g_xmlTemplates.find(name);
        if (found == g_xmlTemplates.end() || found->second.busy) return false;
        const char* const taint = g_taint;
        found->second.busy      = true;
        g_xmlHeld.push_back(&found->second);
        if (WidgetIsType(widget, "Frame")) g_taint = found->second.taint;
        load(found->second.node);
        g_taint = taint;
        g_xmlHeld.pop_back();
        found->second.busy = false;
        return true;
    }
    int XmlLoadTemplate(uint64_t widget, const char* name)
    {
        if (g_xmlTold.empty() || g_xmlTold.back().widget != widget || g_xmlTold.back().moment > 2 || !WidgetOf(widget) ||
            WidgetIsType(widget, "Frame"))
            return 0;
        const char* const taint  = g_taint;
        const int         untold = g_untold;
        g_taint  = taint ? taint : g_xmlTold.back().inPlace;
        g_untold = 0;
        const auto found = g_xmlTemplates.find(name);
        if (found != g_xmlTemplates.end() && found->second.taint) g_taint = found->second.taint;
        const bool loaded = XmlInherit(widget, name, [&](const ext_xml_node* node) { XmlLevel(widget, node); });
        g_untold = untold;
        g_taint  = taint;
        return loaded;
    }

    // ---- the files: a tree is changed in the innermost call of set_parsed that runs, and the core asks nothing wrong ----

    void (*g_onParsed)(const char*, ext_xml_node*)                                    = nullptr;
    int (*g_onSource)(const char*, const char*, size_t, const char**, size_t*)        = nullptr;
    struct XmlParsing
    {
        ext_xml_node*              root;
        std::vector<ext_xml_node*> removed;
    };
    std::vector<XmlParsing*> g_xmlParsing; ///< null for a script file

    bool XmlUnder(const ext_xml_node* node, const ext_xml_node* top)
    {
        while (node && node != top) node = node->parent;
        return node != nullptr;
    }
    /// The element is in the tree being told. Anything else is for the core to refuse before it asks.
    bool XmlMine(const ext_xml_node* node)
    {
        const bool mine = !g_xmlParsing.empty() && g_xmlParsing.back() && node && XmlUnder(node, g_xmlParsing.back()->root);
        CHECK(mine);
        return mine;
    }
    void XmlDetach(ext_xml_node* node)
    {
        ext_xml_node** slot = &node->parent->first;
        while (*slot != node) slot = &(*slot)->next;
        *slot        = node->next;
        node->next   = nullptr;
        node->parent = nullptr;
    }
    void XmlInsert(ext_xml_node* node, ext_xml_node* parent, ext_xml_node* before)
    {
        ext_xml_node** slot = &parent->first;
        while (*slot && *slot != before) slot = &(*slot)->next;
        CHECK(*slot == before);
        node->parent = parent;
        node->next   = before;
        *slot        = node;
    }
    ext_xml_node* XmlClone(const ext_xml_node* node)
    {
        ext_xml_node* const made = El(node->name.c_str(), node->attributes, {}, node->text.c_str());
        for (const ext_xml_node* child = node->first; child; child = child->next) XmlInsert(XmlClone(child), made, nullptr);
        return made;
    }
    int XmlSetName(ext_xml_node* node, const char* name) { return XmlMine(node) && name && *name ? (node->name = name, 1) : 0; }
    int XmlSetText(ext_xml_node* node, const char* text)
    {
        if (!XmlMine(node)) return 0;
        node->text = std::string(text ? text : "");
        return 1;
    }
    int XmlSetAttribute(ext_xml_node* node, const char* key, const char* value)
    {
        if (!XmlMine(node) || !key || !*key) return 0;
        if (!value) std::erase_if(node->attributes, [&](const auto& one) { return !_stricmp(one.first.c_str(), key); });
        else
        {
            for (auto& [name, held] : node->attributes)
                if (!_stricmp(name.c_str(), key)) return held = value, 1;
            node->attributes.emplace_back(key, value);
        }
        return 1;
    }
    ext_xml_node* XmlAdd(ext_xml_node* parent, ext_xml_node* before, const char* name)
    {
        if (!XmlMine(parent) || !name || !*name) return nullptr;
        ext_xml_node* const made = El(name);
        XmlInsert(made, parent, before);
        return made;
    }
    ext_xml_node* XmlCopy(const ext_xml_node* node, ext_xml_node* parent, ext_xml_node* before)
    {
        if (!XmlMine(node) || !XmlMine(parent)) return nullptr;
        ext_xml_node* const made = XmlClone(node);
        XmlInsert(made, parent, before);
        return made;
    }
    int XmlMove(ext_xml_node* node, ext_xml_node* parent, ext_xml_node* before)
    {
        if (!XmlMine(node) || !XmlMine(parent)) return 0;
        CHECK(!XmlUnder(parent, node) && node != before);
        XmlDetach(node);
        XmlInsert(node, parent, before);
        return 1;
    }
    int XmlRemove(ext_xml_node* node)
    {
        if (!XmlMine(node)) return 0;
        CHECK(node != g_xmlParsing.back()->root);
        XmlDetach(node);
        g_xmlParsing.back()->removed.push_back(node);
        return 1;
    }
    void XmlSetParsed(void (*fn)(const char*, ext_xml_node*)) { g_onParsed = fn; }
    void XmlSetSource(int (*fn)(const char*, const char*, size_t, const char**, size_t*)) { g_onSource = fn; }

    ext_xml_api g_xmlApi = { sizeof(ext_xml_api), 1, &XmlSetParsed, &XmlSetElement, &XmlSetSource, &XmlName, &XmlText, &XmlAttribute,
                             &XmlAttributeAt, &XmlParent, &XmlFirst, &XmlNext, &XmlSetName, &XmlSetText, &XmlSetAttribute, &XmlAdd,
                             &XmlCopy, &XmlMove, &XmlRemove, &XmlLoadTemplate, &XmlLevelTaint, &XmlRunWith,
                             &XmlSetDone, 0x1E };

    // ---- the script functions the core makes for the words: what the text it runs says, done here ----

    Value                          g_typeMethods = fakelua::Nil(); ///< the table every type's `__index` is
    std::map<const void*, Value>   g_indexOf;                      ///< the `__index` of another table's metatable

    Value RawRead(const Value& table, const Value& key)
    {
        const Value* const found = fakelua::Get(table, key);
        const Value        value = found ? *found : NilOf(table, key);
        Tell(value);
        return value;
    }
    void RawWrite(const Value& table, const Value& key, Value value)
    {
        if (!value.taint) value.taint = g_taint;
        fakelua::Set(table, key, value);
    }
    Value IndexOf(const Value& table)
    {
        const auto found = g_indexOf.find(table.table.get());
        if (found != g_indexOf.end()) return found->second;
        for (const WidgetObject& object : g_widgetObjects)
            if (object.object.table == table.table) return g_typeMethods;
        return fakelua::Nil();
    }
    using Args = std::vector<Value>;
    void Answer(const Args& a, Value value) { RawWrite(a[0], fakelua::Number(1), std::move(value)); }
    Value StepsTable()
    {
        const std::function<bool(const Args&)> steps[] = {
            [](const Args& a) { return Answer(a, RawRead(a[1], a[2])), true; },
            [](const Args& a) {
                Value table = a[1], found = fakelua::Nil();
                for (int hop = 0; hop < 8 && table.type == 5 && !found.type; ++hop)
                {
                    found = RawRead(table, a[2]);
                    table = IndexOf(table);
                }
                return Answer(a, found), true;
            },
            [](const Args& a) {
                int count = 0;
                const auto pairs = a[2].table->pairs;
                for (const auto& [key, value] : pairs)
                {
                    if (!value.type) continue;
                    Tell(value);
                    if (a[3].boolean && RawRead(a[1], key).type) continue;
                    RawWrite(a[1], key, value);
                    ++count;
                }
                return Answer(a, fakelua::Number(count)), true;
            },
            [](const Args& a) {
                Value array = RawRead(a[1], a[2]);
                if (array.type != 5)
                {
                    array = fakelua::NewTable();
                    RawWrite(a[1], a[2], array);
                }
                if (!a[3].type) return true;
                int count = 0;
                for (; fakelua::Get(array, fakelua::Number(count + 1)); ++count)
                    if (a[4].boolean && fakelua::Same(RawRead(array, fakelua::Number(count + 1)), a[3]))
                        return Answer(a, fakelua::Number(0)), true;
                RawWrite(array, fakelua::Number(count + 1), a[3]);
                return Answer(a, fakelua::Number(1)), true;
            },
            [](const Args& a) {
                Value method = a[3].boolean ? fakelua::Nil() : RawRead(a[1], a[2]);
                if (method.type != 6) method = IndexOf(a[1]).type == 5 ? RawRead(IndexOf(a[1]), a[2]) : fakelua::Nil();
                Answer(a, fakelua::Number(0));
                if (method.type != 6) return true;
                const auto*       fn    = static_cast<const ScriptFn*>(method.function);
                const char* const taint = g_taint;
                if (fn->taint) g_taint = fn->taint;
                Args passed{ a[1] };
                passed.insert(passed.end(), a.begin() + 5, a.end());
                const bool returned = fn->body(passed);
                if (!returned && a[4].boolean)
                {
                    // Caught: what the step writes after it is written under the taint the error was raised under.
                    RawWrite(a[0], fakelua::Number(2), fakelua::Boolean(true));
                    RawWrite(a[0], fakelua::Number(3), fakelua::String("Test.lua:9: the method raised"));
                }
                g_taint = taint;
                if (returned) Answer(a, fakelua::Number(1));
                return returned || a[4].boolean;
            },
        };
        const Value table = fakelua::NewTable();
        for (int i = 0; i < 5; ++i)
        {
            const Value step = FunctionValue(steps[i]);
            static_cast<ScriptFn*>(step.function)->step = true;
            fakelua::Set(table, fakelua::Number(i + 1), step);
        }
        return table;
    }

    // ---- the drawing of the interface ----

    const DWORD g_mainThread   = GetCurrentThreadId();

    bool        g_draws        = false; ///< the client has the "drawing" table
    bool        g_combat       = false; ///< the client holds its protected frames
    bool        InCombat() { return g_combat; }
    int         g_drawWrong    = 0;     ///< calls off the main thread
    int         g_blocked      = 0;     ///< notices to the interface of an action that was blocked
    bool        g_drawProgram  = false; ///< the other bit of what the table can: files of the player, no combat
    int         g_combatAsked  = 0;     ///< looks at what the table can

    /// One call of the table: with the taint in place.
    struct DrawCall
    {
        char        what;
        uint64_t    widget;
        int32_t     number;
        uint32_t    flags;
        std::string taint;
        int         answer;
    };
    std::vector<DrawCall> g_drawCalls;
    std::string Said(const DrawCall& c)
    {
        return std::string(1, c.what) + std::to_string(c.widget) + " " + std::to_string(c.number) + " " + std::to_string(c.flags) +
               (c.taint.empty() ? "" : "@" + c.taint) + " = " + std::to_string(c.answer);
    }

    enum DrawKind { kRegions, kFrames, kAnimations, kGroups, kWidgets };
    int DrawJudge(DrawCall call, DrawKind kind, bool holds, const std::function<bool(WidgetObject&)>& does)
    {
        if (GetCurrentThreadId() != g_mainThread) return ++g_drawWrong, 0;
        call.taint           = g_taint ? g_taint : "";
        WidgetObject* object = WidgetOf(call.widget);
        const bool    drawn  = object && (object->type == "Texture" || object->type == "FontString");
        const char*   type   = kind == kFrames ? "Frame" : kind == kAnimations ? "Animation" : "AnimationGroup";
        const auto*   parent = drawn ? WidgetOf(object->parent) : nullptr; // of a texture or a text its frame counts
        if (!object || (kind == kRegions ? !drawn : kind == kWidgets ? !drawn && !WidgetIsType(call.widget, "Frame") : !WidgetIsType(call.widget, type))) call.answer = 0;
        // As the client's own methods: in combat, on a protected frame, for what an addon's code asks.
        else if (holds && (object->isProtected || (parent && parent->isProtected)) && g_combat && g_taint) call.answer = -1, ++g_blocked;
        else call.answer = does(*object) ? 1 : 0;
        g_drawCalls.push_back(call);
        return call.answer;
    }
    uint32_t DrawCan()
    {
        if (GetCurrentThreadId() != g_mainThread) return ++g_drawWrong, 0;
        ++g_combatAsked;
        return (g_drawProgram ? 1 : 0) | (g_combat ? 2 : 0);
    }
    int DrawClip(uint64_t frame, uint32_t flags)
    {
        return DrawJudge(DrawCall{ 'c', frame, 0, flags, "", 0 }, kFrames, true, [&](WidgetObject& w) { return flags > 7 ? false : (w.clip = flags, true); });
    }
    int DrawLevel(uint64_t frame, int32_t level, uint32_t flags)
    {
        return DrawJudge(DrawCall{ 'l', frame, level, flags, "", 0 }, kFrames, true, [&](WidgetObject& w) {
            const bool kept = flags & 4; // the ties alone: the level is told to be 0 and none moves
            if (level < 0 || level > (kept ? 0 : 10000) || flags > 7) return false;
            w.ties = flags & 3;
            if (kept) return true;
            const int32_t step = level - w.level;
            for (WidgetObject& other : g_widgetObjects)
                if (other.alive && other.parent == frame && !(other.ties & 1)) other.level += step;
            w.level = level;
            return true;
        });
    }
    int DrawSubLevel(uint64_t region, int32_t subLevel)
    {
        return DrawJudge(DrawCall{ 's', region, subLevel, 0, "", 0 }, kRegions, false,
                         [&](WidgetObject& w) { return subLevel < -128 || subLevel > 127 ? false : (w.subLevel = subLevel, true); });
    }
    /// Told as number 1 with the flags, or 0 for none.
    int DrawPicture(uint64_t texture, const ext_drawing_picture* picture)
    {
        return DrawJudge(DrawCall{ 'p', texture, picture ? 1 : 0, picture ? picture->flags : 0, "", 0 }, kRegions, false, [&](WidgetObject& w) {
            if (w.type != "Texture") return false;
            if (!picture) return w.picture.reset(), true;
            const ext_drawing_picture& p = *picture;
            for (const float part : { p.left, p.top, p.right, p.bottom })
                if (!(part >= 0 && part <= 1)) return false;
            for (const float border : { p.margin_left, p.margin_top, p.margin_right, p.margin_bottom })
                if (!(border >= 0)) return false;
            if (p.struct_size != sizeof p || p.flags > 3 || p.zero || !(p.scale > 0) || p.left == p.right || p.top == p.bottom) return false;
            return w.picture = p, true;
        });
    }
    /// Told in thousandths of a turn.
    int DrawTurn(uint64_t texture, float turns, float originX, float originY)
    {
        const bool finite = std::isfinite(turns) && std::isfinite(originX) && std::isfinite(originY);
        return DrawJudge(DrawCall{ 't', texture, finite ? int32_t(turns * 1000) : 0, 0, "", 0 }, kRegions, false, [&](WidgetObject& w) {
            if (w.type != "Texture" || !finite) return false;
            return w.turn[0] = turns, w.turn[1] = originX, w.turn[2] = originY, true;
        });
    }
    /// Told as the number of masks.
    int DrawMasks(uint64_t texture, const ext_drawing_mask* masks, uint32_t count)
    {
        return DrawJudge(DrawCall{ 'm', texture, int32_t(count), 0, "", 0 }, kRegions, false, [&](WidgetObject& w) {
            if (w.type != "Texture" || count > 3 || (count && !masks)) return false;
            for (uint32_t i = 0; i < count; ++i)
            {
                const WidgetObject* mask = WidgetOf(masks[i].texture);
                if (!mask || mask->type != "Texture" || masks[i].texture == texture || masks[i].outside_x > 3 || masks[i].outside_y > 3) return false;
            }
            return w.masks.assign(masks, masks + count), true;
        });
    }
    /// Told as number 1, or 0 for none.
    int DrawEffect(uint64_t texture, const ext_drawing_effect* effect)
    {
        return DrawJudge(DrawCall{ 'e', texture, effect ? 1 : 0, 0, "", 0 }, kRegions, false, [&](WidgetObject& w) {
            if (w.type != "Texture") return false;
            if (!effect) return w.effect.reset(), true;
            const ext_drawing_effect& e = *effect;
            for (const float part : { e.grey, e.sharp, e.angle_from, e.angle_to, e.angle_soft })
                if (!(part >= 0 && part <= 1)) return false;
            for (const float width : { e.soft_left, e.soft_top, e.soft_right, e.soft_bottom })
                if (!(width >= 0 && width <= 10000)) return false;
            if (e.struct_size != sizeof e || e.flags || e.zero) return false;
            return w.effect = e, true;
        });
    }
    int DrawOwn(uint64_t frame, int on)
    {
        return DrawJudge(DrawCall{ 'o', frame, on, 0, "", 0 }, kFrames, false, [&](WidgetObject& w) {
            return w.type == "Cooldown" || w.type == "StatusBar" ? (w.ownOff = !on, true) : false;
        });
    }
    /// Told as the property with the flags, or 0 for what the class does.
    int DrawAnimation(uint64_t animation, const ext_drawing_animation* change)
    {
        return DrawJudge(DrawCall{ 'a', animation, change ? int32_t(change->property) : 0, change ? change->flags : 0, "", 0 }, kAnimations, false, [&](WidgetObject& w) {
            if (!change) return w.change.reset(), true;
            const ext_drawing_animation& c = *change;
            const WidgetObject* const group  = WidgetOf(w.parent);
            const WidgetObject* const target = WidgetOf(c.target ? c.target : group ? group->parent : 0);
            if (c.struct_size != sizeof c || c.property < 1 || c.property > 8 || c.flags > 3 || !target || (c.flags & 2 && c.property != 1))
                return false;
            const bool texture = target->type == "Texture", text = target->type == "FontString", colour = c.property == 1 || c.property == 8;
            if (target->type == "Alpha" || target->type == "Translation" || target->type == "AnimationGroup") return false;
            if (!texture && !(text ? colour || c.property == 3 : c.property <= 4)) return false;
            if (c.property == 6) return c.columns && c.rows && c.frames && c.frames <= uint64_t(c.columns) * c.rows ? (w.change = c, true) : false;
            const float least = colour ? (c.flags & 1 ? -1.0f : 0.0f) : -10000.0f, most = colour ? 1.0f : 10000.0f;
            for (int i = 0; i < (c.property == 8 ? 4 : c.property == 1 || c.property == 4 ? 1 : 2); ++i)
                if (!(c.from[i] >= least && c.from[i] <= most && c.to[i] >= least && c.to[i] <= most)) return false;
            if ((c.property == 2 || c.property == 4) && !(std::fabs(c.origin_x) <= 10000 && std::fabs(c.origin_y) <= 10000)) return false;
            if (c.property == 7 && target->picture && (target->picture->flags || target->picture->margin_left > 0)) return false;
            return w.change = c, true;
        });
    }
    uint32_t g_groupFlags = 3; ///< the flags of a group's end the client knows
    int DrawGroupEnd(uint64_t group, uint32_t flags)
    {
        return DrawJudge(DrawCall{ 'g', group, 0, flags, "", 0 }, kGroups, false, [&](WidgetObject& w) { return flags & ~g_groupFlags ? false : (w.end = flags, true); });
    }
    /// Told as number 1 with the lines, or 0 for none.
    int DrawWords(uint64_t string, const ext_drawing_text* text)
    {
        return DrawJudge(DrawCall{ 'x', string, text ? 1 : 0, text ? text->max_lines : 0, "", 0 }, kRegions, false, [&](WidgetObject& w) {
            if (w.type != "FontString") return false;
            if (!text) return w.text.reset(), true;
            const ext_drawing_text& t = *text;
            if (t.struct_size != sizeof t || t.flags || !(t.scale >= 0.01f && t.scale <= 100) || t.fade_start < -1 || t.fade_start > 100000) return false;
            if (t.fade_length < (t.fade_start >= 0 ? 1 : 0)) return false;
            return w.text = t, true;
        });
    }
    int DrawLook(uint64_t widget, uint32_t flags)
    {
        const WidgetObject* const object = WidgetOf(widget);
        const bool region = object && (object->type == "Texture" || object->type == "FontString"), known = !(flags & ~(region ? 5u : 3u));
        return DrawJudge(DrawCall{ 'k', widget, 0, flags, "", 0 }, kWidgets, known && object && (object->look ^ flags) & 2,
                         [&](WidgetObject& w) { return known ? (w.look = flags, true) : false; });
    }
    /// Told in thousandths.
    int DrawScale(uint64_t region, float scale)
    {
        const bool known = scale >= 0.01f && scale <= 100;
        return DrawJudge(DrawCall{ 'z', region, known ? int32_t(std::lround(scale * 1000)) : 0, 0, "", 0 }, kRegions, known,
                         [&](WidgetObject& w) { return known ? (w.ownScale = scale, true) : false; });
    }
    /// Told in thousandths.
    int DrawPlay(uint64_t group, float seconds)
    {
        const bool known = seconds >= 0 && seconds <= 86400;
        return DrawJudge(DrawCall{ 'f', group, known ? int32_t(std::lround(seconds * 1000)) : 0, 0, "", 0 }, kGroups, false,
                         [&](WidgetObject& w)
                         {
                             if (!known || w.plays) return false;
                             w.plays = true, w.playedFrom = seconds;
                             RunScript(w);
                             return true;
                         });
    }
    /// Told: how far the first corner goes to the right, 0 for null.
    int g_cornersAsked = 0;
    int DrawCorners(uint64_t texture, const float* offsets)
    {
        ++g_cornersAsked;
        const bool known = !offsets || std::all_of(offsets, offsets + 8, [](float one) { return std::fabs(one) <= 10000; });
        return DrawJudge(DrawCall{ 'q', texture, offsets && known ? int32_t(offsets[0]) : 0, offsets ? 1u : 0u, "", 0 }, kRegions, false,
                         [&](WidgetObject& w) {
                             if (!known || w.type != "Texture") return false;
                             w.corners.clear();
                             if (offsets && std::any_of(offsets, offsets + 8, [](float one) { return one != 0; }))
                                 w.corners.assign(offsets, offsets + 8);
                             return true;
                         });
    }
    /// The table as it is told now, and as a later client's: longer, what follows being none of ours to call.
    struct
    {
        ext_drawing_api now;
        void (*later[10])();
    } g_drawingApi = { { sizeof(ext_drawing_api), 1, &DrawCan, &DrawClip, &DrawLevel, &DrawSubLevel, &DrawPicture, &DrawTurn,
                         &DrawMasks, &DrawEffect, &DrawOwn, &DrawAnimation, &DrawGroupEnd,
                         &DrawWords, &DrawLook, &DrawScale, &DrawPlay, &DrawCorners }, {} };

    // ---- the interface ----

    void (*g_eventNames)(uint32_t, const char* const**, uint32_t*)    = nullptr;
    void (*g_load)(uint32_t, int, const char*, const char*)           = nullptr;
    std::vector<std::string> g_events;   ///< the event table in place
    std::vector<std::string> g_signals;  ///< "NAME(arg,arg)" for each event raised
    std::vector<std::string> g_executed; ///< "name|source" for each script run
    bool                     g_stopped = false;
    int                      g_refusedTables = 0; ///< tables of event names that moved one of the client's

    int RegisterFunction(const char* name, ext_lua_fn fn, void* user)
    {
        for (Registered& known : g_functions)
            if (known.name == name)
            {
                known.fn   = fn;
                known.user = user;
                return 1;
            }
        g_functions.push_back(Registered{ name, fn, user });
        return 1;
    }
    void    SetEventNames(void (*fn)(uint32_t, const char* const**, uint32_t*)) { g_eventNames = fn; }
    int32_t EventIndex(const char* name, int32_t hint)
    {
        if (hint >= 0 && static_cast<size_t>(hint) < g_events.size() && _stricmp(g_events[hint].c_str(), name) == 0) return hint;
        for (size_t i = 0; i < g_events.size(); ++i)
            if (_stricmp(g_events[i].c_str(), name) == 0) return static_cast<int32_t>(i);
        return -1;
    }
    void SignalEvent(void*, uint32_t index, int count)
    {
        if (g_xmlUnder) ++g_xmlAside;
        std::string line = (index < g_events.size() ? g_events[index] : "?") + "(";
        for (int i = count - 1; i >= 1; --i) line += fakelua::Print(g.stack[g.stack.size() - static_cast<size_t>(i)]) + (i > 1 ? "," : "");
        g_signals.push_back(line + ")");
        // The name comes first.
        CHECK(count >= 1 && fakelua::Print(g.stack[g.stack.size() - static_cast<size_t>(count)]) == "'" + g_events[index] + "'");
    }
    void SetLoad(void (*fn)(uint32_t, int, const char*, const char*)) { g_load = fn; }
    void Execute(const char* source, const char* name)
    {
        if (g_xmlUnder) ++g_xmlAside;
        // The texts of the core's own steps: no script runs here, so each table is made by hand.
        const bool words = !std::strcmp(name, "WXL_XmlSteps");
        if (!words) g_executed.push_back(std::string(name) + "|" + source);
        else if (std::strstr(source, "= nil")) g_globals.erase(name);
        else g_globals[name] = StepsTable();
    }

    /// The login screens: up from their first file to the notice of their end. What their files do is the test's.
    bool g_loginUp = false, g_loadStarts = false;
    bool g_strictLoads = false;                 ///< a client that has "addons": it sees a taint that is set aside
    bool g_gameLoads = false, g_gameUp = false; ///< a client that loads files in the game too, and whether that is up
    int  g_loginTooltip = 0, g_tooltipSets = 0, g_loadDepth = 0;
    void (*g_loginClosing)() = nullptr;
    std::map<std::string, std::function<bool()>> g_loginFiles; ///< by name; whether it loaded
    std::vector<std::string>                     g_loginLoaded; ///< "NAME|addon", "-" without one

    int LoadFiles(const char* const* files, uint32_t count, const char* addon, uint32_t* failed)
    {
        if (!(g_loginUp || (g_gameLoads && g_gameUp)) || g_loadStarts || g_taint || (g_strictLoads && g_aside == 1) || g_loadDepth == 8 ||
            count > 1024 || (count && !files))
            return 0;
        std::vector<std::string> names;
        for (uint32_t i = 0; i < count; ++i)
        {
            if (!files[i] || _strnicmp(files[i], "Interface\\", 10) || std::strstr(files[i], "..")) return 0;
            names.push_back(files[i]);
        }
        const std::string owner = addon ? addon : "-";
        uint32_t          wrong = 0;
        ++g_loadDepth;
        for (const std::string& name : names)
        {
            g_loginLoaded.push_back(name + "|" + owner);
            const auto found = g_loginFiles.find(name);
            bool       good  = false;
            struct Script
            {
                std::function<bool()> run;
                bool*                 good;
            } script{ found == g_loginFiles.end() ? nullptr : found->second, &good };
            // A script error stops the file and goes no further.
            const auto run = [](void*, void* user) {
                auto* const s = static_cast<Script*>(user);
                *s->good      = s->run();
                return 0;
            };
            // A script is told once read, before it runs; an XML once parsed, so not one whose function here says it did not load.
            const char* other = nullptr;
            size_t      size  = 0;
            if (script.run && name.ends_with(".lua") && g_onSource) AsClient([&] { CHECK(!g_onSource(name.c_str(), "x", 1, &other, &size)); });
            if (script.run && Protect(&g_state, 0, run, &script) < 0) g.stack.pop_back();
            if (good && name.ends_with(".xml") && g_onParsed) AsClient([&] { g_onParsed(name.c_str(), El("Ui")); });
            if (!good) ++wrong;
        }
        --g_loadDepth;
        if (failed) *failed = wrong;
        return 1;
    }
    int SetLoginTooltip(int on) { return ++g_tooltipSets, g_loginTooltip = on, 1; }
    int SetLoginClosing(void (*fn)()) { return g_loginClosing = fn, 1; }
    /// The login screens end, for the game or a reload.
    void EndLogin()
    {
        if (!std::exchange(g_loginUp, false) || !g_loginClosing) return;
        const int answer = Protect(&g_state, 0, [](void*, void*) { AsOwn([](void*) { g_loginClosing(); }, nullptr); return 0; }, nullptr);
        CHECK(answer == 0); // nothing the core was given lets a script error out
    }

    ext_interface_api g_interface = { sizeof(ext_interface_api), 2, &RegisterFunction, &SetEventNames, &EventIndex,
                                      &SignalEvent, &SetLoad, &Execute, &LoadFiles, &SetLoginTooltip, &SetLoginClosing };

    /// A script context built again: the event table from the client's names and what the DLL adds, then the load.
    void BuildInterface(uint32_t where, std::vector<const char*> own, const char* toc)
    {
        EndLogin();
        ++g_contexts;
        g.stack.clear();
        g.base = 0;
        // The script state is made anew: nothing kept from the one before can be called, and its widgets are gone.
        g_keptFns.clear();
        // The objects first: each end is told while the old state closes.
        for (size_t i = 0; i < g_standObjects.size(); ++i) EndObject(i + 1);
        for (uint64_t widget = 1; widget <= g_widgetObjects.size(); ++widget) EndWidget(widget);
        const char* const* names = own.data();
        uint32_t           count = static_cast<uint32_t>(own.size());
        if (g_eventNames) g_eventNames(where, &names, &count);
        // A table that is shorter, or whose first names are not the client's own pointers, is refused whole.
        bool followed = names && count >= own.size();
        for (size_t i = 0; followed && i < own.size(); ++i) followed = names[i] == own[i];
        if (!followed)
        {
            ++g_refusedTables;
            names = own.data();
            count = static_cast<uint32_t>(own.size());
        }
        g_events.assign(names, names + count);
        g_loginUp    = where == 1;
        g_gameUp     = where == 2;
        g_loadStarts = true;
        if (g_load) g_load(where, 0, toc, nullptr);
        g_loadStarts = false;
        if (g_load) g_load(where, 1, toc, nullptr);
    }

    /// A script calls a global function: what the client's own script function does with the function registered.
    /// The results, or the script error raised.
    struct Outcome
    {
        bool               raised = false;
        std::string        error;
        std::vector<Value> results;
        std::string        Printed() const
        {
            std::string out;
            for (const Value& v : results) out += (out.empty() ? "" : ",") + fakelua::Print(v);
            return raised ? "error " + error : out;
        }
    };
    Outcome Call(const char* name, const std::vector<Value>& args = {})
    {
        Outcome out;
        for (const Registered& known : g_functions)
        {
            if (known.name != name) continue;
            if (g_stopped)
            {
                out.raised = true;
                out.error  = "the extension host has stopped";
                return out;
            }
            const size_t base = g.base, size = g.stack.size();
            g.base = size;
            for (const Value& v : args) g.stack.push_back(v);
            const int answer = known.fn(&g_state, known.user);
            if (answer < 0)
            {
                out.raised = true;
                out.error  = g.stack.size() > size && g.stack.back().type == 4 ? *g.stack.back().text : "?";
            }
            else
                out.results.assign(g.stack.end() - answer, g.stack.end());
            g.stack.resize(size);
            g.base = base;
            return out;
        }
        out.raised = true;
        out.error  = "attempt to call a nil value";
        return out;
    }

    /// A script calls a method of an object, obj:Method(...): `args` starts with what stands before the colon. The
    /// type is named as the scripts' error messages name it.
    Outcome Method(const std::string& type, const char* method, const std::vector<Value>& args)
    {
        for (const StandType& known : g_standTypes)
        {
            if (known.name.size() < type.size() || known.name.compare(known.name.size() - type.size(), type.size(), type)) continue;
            for (const ext_method& held : known.methods)
            {
                if (std::strcmp(held.name, method)) continue;
                g_functions.push_back(Registered{ "(method)", held.fn, held.user });
                const Outcome out = Call("(method)", args);
                g_functions.pop_back();
                return out;
            }
        }
        Outcome out;
        out.raised = true;
        out.error  = "attempt to call a nil value";
        return out;
    }

    // ---- the network and the files ----

    int (*g_receive)(uint32_t, uint32_t, const uint8_t*, uint32_t) = nullptr;
    bool g_connected = false;
    struct Sent
    {
        uint32_t    opcode;
        std::string body;
    };
    std::vector<Sent> g_sent;

    uint32_t FirstOpcode() { return 0x51F; }
    void     SetReceive(int (*fn)(uint32_t, uint32_t, const uint8_t*, uint32_t)) { g_receive = fn; }
    int      Connected() { return g_connected; }
    int      Send(uint32_t opcode, const void* body, uint32_t size)
    {
        if (!g_connected || size > 0x7FFB) return 0;
        g_sent.push_back(Sent{ opcode, std::string(static_cast<const char*>(body), size) });
        return 1;
    }
    void (*g_create)() = nullptr;
    void SetCharacterCreate(void (*fn)(void)) { g_create = fn; }
    ext_net_api g_net = { sizeof(ext_net_api), 1, &FirstOpcode, &SetReceive, &Connected, &Send, &SetCharacterCreate };

    int Receive(uint32_t opcode, const std::string& body)
    {
        return g_receive ? g_receive(opcode, 1234, reinterpret_cast<const uint8_t*>(body.data()), static_cast<uint32_t>(body.size())) : 0;
    }

    std::map<std::string, std::string> g_archive;
    std::vector<uint32_t> g_readFlags; ///< the flags of each read
    std::map<uint32_t, std::string> g_numbers;       ///< the names of the files that have a number
    std::set<std::string>           g_otherLanguage; ///< those of the archive that are there for another language alone
    bool                            g_knowsNumbers = true;  ///< digits alone are the file of that number
    bool                            g_storage      = false; ///< the files come from a storage, not from archives
    std::atomic<int>                g_numberCalls{ 0 };
    bool                  g_reading = false; ///< inside a read: the client holds the file
    int                   g_calledBack = 0;  ///< calls of a table made from inside the write of a read

    // A file name, as a client looks for it: the resolver, then the provider with the name it gave, then the
    // archive. On whatever thread opens the file, two at once. Not with the raw flag, and not for what a resolver
    // or a provider opens itself. For a name of the code of the interface the resolver is asked and its answer taken
    // only when it is another such name; the provider is never asked for such a name, the one asked or the one the
    // resolver gave. A resolver or a provider is put in place or removed on the main thread, outside both, and the
    // call returns once no thread is inside the one before.
    std::atomic<ext_file_resolver> g_resolver{ nullptr };
    std::atomic<ext_file_provider> g_provider{ nullptr };
    std::atomic<int>               g_inResolver{ 0 }, g_inProvider{ 0 };
    thread_local int               t_asking = 0;         ///< a resolver or a provider on this thread's stack
    int                            g_resolverSets = 0, g_providerSets = 0;
    std::atomic<int>               g_setWrong{ 0 };      ///< a set off the main thread, from inside, or never left
    std::atomic<int>               g_writeWrong{ 0 };    ///< a write twice, of nothing, unclaimed or as a provider's code
    std::atomic<int>               g_offThread{ 0 };     ///< tables of entities closed off the main thread
    uint32_t (*g_whoRuns)()        = nullptr;            ///< whose code runs, as the DLL sees it: 0 for the client's
    std::string                    g_watched;            ///< a module that must outlive the provider
    bool                           g_withdrawnLoaded = false;

    template <class Fn>
    void Give(std::atomic<Fn>& slot, std::atomic<int>& inside, Fn fn)
    {
        if (GetCurrentThreadId() != g_mainThread || t_asking) ++g_setWrong;
        slot.store(fn);
        for (int waited = 0; inside.load() != 0; ++waited)
        {
            if (waited > 10000)
            {
                ++g_setWrong;
                break;
            }
            Sleep(1);
        }
    }
    void SetResolver(ext_file_resolver fn)
    {
        ++g_resolverSets;
        Give(g_resolver, g_inResolver, fn);
    }
    void SetProvider(ext_file_provider fn)
    {
        ++g_providerSets;
        Give(g_provider, g_inProvider, fn);
        if (!fn && !g_watched.empty()) g_withdrawnLoaded = GetModuleHandleA(g_watched.c_str()) != nullptr;
    }

    struct Collected
    {
        std::string bytes;
        int         writes = 0;
        uint32_t    asker  = 0; ///< whose code asked for the file
    };
    /// The `write` a provider is given: the client copies the bytes during the call. No guard of a provider is around
    /// it: the code that runs is the one that asked for the file.
    void Collect(void* user, const void* bytes, uint32_t size)
    {
        auto* c = static_cast<Collected*>(user);
        if (++c->writes > 1 || !bytes || !size) ++g_writeWrong;
        if (g_whoRuns && g_whoRuns() != c->asker) ++g_writeWrong;
        if (bytes) c->bytes.assign(static_cast<const char*>(bytes), size);
    }

    bool InterfaceCode(const char* name)
    {
        return !_strnicmp(name, "Interface\\FrameXML\\", 19) || !_strnicmp(name, "Interface\\GlueXML\\", 18);
    }

    /// The number that digits alone are, 0 for a name.
    uint32_t Digits(const std::string& text)
    {
        if (!g_knowsNumbers || text.empty() || text.size() > 10 || text[0] == '0' || text.find_first_not_of("0123456789") != std::string::npos)
            return 0;
        const unsigned long long number = std::stoull(text);
        return number <= 0xFFFFFFFFu ? static_cast<uint32_t>(number) : 0;
    }
    /// The name a number stands for; "" for none.
    std::string NameOfNumber(uint32_t number)
    {
        const auto found = g_numbers.find(number);
        return found == g_numbers.end() ? std::string() : found->second;
    }
    /// What the client looks for: with archives, a number is the name that the tables of names give it, where they have one.
    std::string Wanted(const char* text)
    {
        const std::string named = g_storage ? std::string() : NameOfNumber(Digits(text));
        return named.empty() ? text : named;
    }

    /// 0: no such file; 1: the archive's, its name in `held`; 2: a provider's. `bytes` null: only whether it exists.
    int Find(const char* name, uint32_t flags, std::string* bytes, std::string* held = nullptr)
    {
        std::string       asked = Wanted(name);
        const std::string first = asked;
        if (!(flags & 1) && !t_asking)
        {
            char other[260] = {};
            ++t_asking;
            ++g_inResolver;
            if (const auto resolver = g_resolver.load();
                resolver && resolver(first.c_str(), other, sizeof other) && (!InterfaceCode(first.c_str()) || InterfaceCode(other)))
                asked = Wanted(other);
            --g_inResolver;
            Collected c;
            c.asker = g_whoRuns ? g_whoRuns() : 0;
            ++g_inProvider;
            const auto provider = InterfaceCode(first.c_str()) || InterfaceCode(asked.c_str()) ? nullptr : g_provider.load();
            const int  own      = provider ? provider(asked.c_str(), bytes ? &Collect : nullptr, &c) : 0;
            --g_inProvider;
            --t_asking;
            if (c.writes && !own) ++g_writeWrong;
            if (own)
            {
                if (bytes) *bytes = c.bytes;
                return 2;
            }
        }
        const uint32_t number = Digits(asked);
        const auto     found  = g_archive.find(number ? NameOfNumber(number) : asked);
        if (found == g_archive.end() || g_otherLanguage.contains(found->first)) return 0;
        if (held) *held = found->first;
        if (bytes) *bytes = found->second;
        return 1;
    }
    /// The client opens a file itself: its bytes, or "<none>".
    std::string Opened(const std::string& name, int* how = nullptr)
    {
        std::string bytes;
        const int   found = Find(name.c_str(), 0, &bytes);
        if (how) *how = found;
        return found ? bytes : "<none>";
    }

    bool          g_readFaults = false; ///< the client faults in its read, inside its own code
    int* volatile g_absent     = nullptr;
    int ReadArchive(const char* name, uint32_t flags, uint32_t maxSize, void (*write)(void*, const void*, uint32_t), void* user)
    {
        if (g_readFaults) *g_absent = 1;
        g_readFlags.push_back(flags);
        if (g_reading) ++g_calledBack;
        std::string bytes;
        if (!Find(name, flags, &bytes)) return 1;
        if (bytes.size() > maxSize) return 2;
        g_reading = true;
        if (!bytes.empty()) write(user, bytes.data(), static_cast<uint32_t>(bytes.size()));
        g_reading = false;
        return 0;
    }
    int  FileExists(const char* name, uint32_t flags) { return Find(name, flags, nullptr) ? 1 : 0; }
    /// The names right inside a folder of the archive; the flag of a folder.
    int ListArchive(const char* folder, void (*fn)(void*, const char*, int), void* user)
    {
        const std::string in = *folder ? std::string(folder) + "\\" : "";
        if (in.find("..") != std::string::npos || in.find(':') != std::string::npos || *folder == '\\') return 0;
        std::map<std::string, int> names;
        for (const auto& [name, bytes] : g_archive)
        {
            if (_strnicmp(name.c_str(), in.c_str(), in.size())) continue;
            const size_t end = name.find('\\', in.size());
            names[name.substr(in.size(), end == std::string::npos ? end : end - in.size())] = end != std::string::npos;
        }
        g_reading = true; // as in a read: nothing of the client is called meanwhile
        for (const auto& [name, isFolder] : names) fn(user, name.c_str(), isFolder);
        g_reading = false;
        return 1;
    }
    /// Any thread, two at once. Digits: themselves when their file is there. A name: the number of the file of a storage.
    uint32_t NumberOf(const char* name)
    {
        ++g_numberCalls;
        std::string held;
        if (const uint32_t digits = Digits(name)) return Find(name, 0, nullptr) ? digits : 0;
        if (!g_storage || Find(name, 0, nullptr, &held) != 1) return 0;
        for (const auto& [number, named] : g_numbers)
            if (named == held) return number;
        return 0;
    }
    ext_files_api g_files = { sizeof(ext_files_api), 2, &ReadArchive, &FileExists, &SetResolver, &SetProvider, &ListArchive, &NumberOf };

    // ---- the "progress" table: no window is made, each is a record. Any thread, two at once. ----

    struct ProgressWindow
    {
        bool        open = true, cancelled = false, hasTitle = false, hasMessage = false, hasLabel = false;
        std::string title, message, label;
        const char* titleAt = nullptr; ///< where the title given was
        uint32_t    flags = 0, current = 0, total = 0;
        DWORD       openedOn = 0, closedOn = 0;
        int         updates = 0;
    };
    std::mutex                         g_progressLock;
    std::map<uint64_t, ProgressWindow> g_progressWindows;        ///< under g_progressLock, the closed ones too
    uint64_t                           g_progressNext = 0x500000001ull;
    std::atomic<int> g_progressOpens{ 0 }, g_progressRefused{ 0 }, g_progressCalls{ 0 }, g_progressStray{ 0 },
        g_progressLong{ 0 };

    std::string ProgressText(const char* text, bool* has)
    {
        *has = text != nullptr;
        if (!text) return {};
        const size_t length = strnlen(text, 8193);
        if (length > 8192) ++g_progressLong;
        return std::string(text, length > 8192 ? 8192 : length);
    }
    uint64_t ProgressOpen(const ext_progress_desc* desc)
    {
        ++g_progressCalls;
        if (!desc || desc->struct_size < sizeof(ext_progress_desc) || (desc->flags & ~3u))
        {
            ++g_progressRefused;
            return 0;
        }
        ProgressWindow w;
        w.title    = ProgressText(desc->title, &w.hasTitle);
        w.message  = ProgressText(desc->message, &w.hasMessage);
        w.label    = ProgressText(desc->cancel_label, &w.hasLabel);
        w.titleAt  = desc->title;
        w.flags    = desc->flags;
        w.total    = desc->total;
        w.openedOn = GetCurrentThreadId();
        ++g_progressOpens;
        std::lock_guard<std::mutex> guard(g_progressLock);
        g_progressWindows[g_progressNext] = w;
        return g_progressNext++;
    }
    /// The open window of a handle, under the lock; a call for another one is counted.
    ProgressWindow* ProgressFind(uint64_t handle)
    {
        ++g_progressCalls;
        const auto it = g_progressWindows.find(handle);
        if (it != g_progressWindows.end() && it->second.open) return &it->second;
        ++g_progressStray;
        return nullptr;
    }
    int ProgressUpdate(uint64_t handle, uint32_t current, uint32_t total, const char* message)
    {
        bool              has  = false;
        const std::string text = ProgressText(message, &has);
        std::lock_guard<std::mutex> guard(g_progressLock);
        ProgressWindow* w = ProgressFind(handle);
        if (!w) return 0;
        w->current = current, w->total = total, ++w->updates;
        if (has) w->message = text;
        return 1;
    }
    int ProgressIsCancelled(uint64_t handle)
    {
        std::lock_guard<std::mutex> guard(g_progressLock);
        const ProgressWindow* w = ProgressFind(handle);
        return w && w->cancelled ? 1 : 0;
    }
    int ProgressClose(uint64_t handle)
    {
        std::lock_guard<std::mutex> guard(g_progressLock);
        ProgressWindow* w = ProgressFind(handle);
        if (!w) return 0;
        w->open     = false;
        w->closedOn = GetCurrentThreadId();
        return 1;
    }
    ext_progress_api g_progressApi = { sizeof(ext_progress_api), 1, &ProgressOpen, &ProgressUpdate, &ProgressIsCancelled,
                                       &ProgressClose };
    /// A copy of the record of a window; one never opened reads as closed.
    ProgressWindow WindowOf(uint64_t handle)
    {
        std::lock_guard<std::mutex> guard(g_progressLock);
        const auto it = g_progressWindows.find(handle);
        if (it != g_progressWindows.end()) return it->second;
        ProgressWindow none;
        none.open = false;
        return none;
    }
    int OpenWindows()
    {
        std::lock_guard<std::mutex> guard(g_progressLock);
        int n = 0;
        for (const auto& entry : g_progressWindows) n += entry.second.open ? 1 : 0;
        return n;
    }

    // ---- the "looks" table: lists of choices by subject, and the characters they are judged on. ----
    // Nothing is drawn: a character shows the look asked for when the test says so (ShowLook), and the client tells it
    // at its next frame (LookFrame), never from inside a call of its table.

    struct LookOption
    {
        uint32_t id, model;
    };
    struct LookChoice
    {
        uint32_t id, option, needs; ///< `needs`: a choice the look must have, 0 for none
    };
    constexpr LookOption kLookOptions[] = { { 10, 1 }, { 20, 1 }, { 30, 1 }, { 40, 2 } };
    constexpr LookChoice kLookChoices[] = { { 100, 10, 0 }, { 101, 10, 0 }, { 200, 20, 0 }, { 201, 20, 101 },
                                            { 300, 30, 0 }, { 301, 30, 0 }, { 400, 40, 0 } };
    struct LookCharacter
    {
        bool     newer;
        uint32_t model, race, sex, classId;
        bool     whole = false; ///< it showed a look
        uint32_t shown = 0;     ///< the revision of that look
    };
    struct LookList
    {
        uint32_t                     revision = 0;
        std::vector<ext_look_choice> entries;
    };
    bool                              g_looksRead = false; ///< the client has read its tables
    std::map<uint64_t, LookList>      g_lookLists;
    std::map<uint64_t, LookCharacter> g_lookCharacters;
    uint32_t                          g_lookRevision = 0;
    std::vector<std::pair<uint64_t, uint32_t>> g_lookNews; ///< shown, and not told yet
    void (*g_lookShown)(uint64_t, uint32_t) = nullptr;
    int g_lookWrong = 0; ///< a call off the main thread, or one with a list no client takes

    const LookChoice* FindLookChoice(uint32_t id)
    {
        for (const LookChoice& row : kLookChoices)
            if (row.id == id) return &row;
        return nullptr;
    }
    bool OnLookThread()
    {
        if (GetCurrentThreadId() == g_mainThread) return true;
        ++g_lookWrong;
        return false;
    }

    /// What becomes of each entry on a newer model, and the look: one choice an option, its first when none is given.
    void JudgeLook(const std::vector<ext_look_choice>& entries, uint32_t model, std::vector<uint32_t>& fates,
                   std::vector<ext_look_choice>& look)
    {
        std::map<uint32_t, size_t> kept;
        fates.assign(entries.size(), 0);
        for (size_t i = 0; i < entries.size(); ++i)
        {
            const LookChoice* row = FindLookChoice(entries[i].choice);
            if (!row) fates[i] = 1;
            else if (entries[i].option && entries[i].option != row->option) fates[i] = 3;
            else if (std::none_of(std::begin(kLookOptions), std::end(kLookOptions),
                                  [&](const LookOption& o) { return o.id == row->option && o.model == model; }))
                fates[i] = 2;
            else
            {
                if (kept.count(row->option)) fates[kept[row->option]] = 4;
                kept[row->option] = i;
            }
        }
        look.clear();
        for (const LookOption& option : kLookOptions)
        {
            if (option.model != model) continue;
            uint32_t choice = 0;
            for (const LookChoice& row : kLookChoices)
                if (!choice && row.option == option.id) choice = row.id;
            if (const auto given = kept.find(option.id); given != kept.end())
            {
                const LookChoice* row = FindLookChoice(entries[given->second].choice);
                if (!row->needs || std::any_of(look.begin(), look.end(), [&](const ext_look_choice& c) { return c.choice == row->needs; }))
                    choice = row->id;
                else fates[given->second] = 5;
            }
            look.push_back({ option.id, choice });
        }
    }

    /// What a list leaves for each option, in whatever order it was given.
    std::map<uint32_t, uint32_t> LookLeft(const std::vector<ext_look_choice>& entries)
    {
        std::map<uint32_t, uint32_t> left;
        for (const ext_look_choice& e : entries)
        {
            const LookChoice* row = FindLookChoice(e.choice);
            left[row ? row->option : 0x80000000u + e.choice] = e.choice;
        }
        return left;
    }

    uint32_t LookClear(uint64_t subject)
    {
        if (!OnLookThread() || !g_looksRead) return 0;
        const auto found = g_lookLists.find(subject);
        if (found == g_lookLists.end()) return 0;
        if (!found->second.entries.empty())
        {
            found->second.entries.clear();
            found->second.revision = ++g_lookRevision;
        }
        return found->second.revision;
    }
    uint32_t LookSet(uint64_t subject, const ext_look_choice* choices, uint32_t count)
    {
        if ((!choices && count) || count > 64) ++g_lookWrong;
        if (!OnLookThread() || (!choices && count) || count > 64 || !g_looksRead) return 0;
        if (!count) return LookClear(subject);
        const std::vector<ext_look_choice> entries(choices, choices + count);
        LookList&                          list = g_lookLists[subject];
        if (!list.entries.empty() && LookLeft(list.entries) == LookLeft(entries)) return list.revision;
        list.entries  = entries;
        list.revision = ++g_lookRevision;
        return list.revision;
    }
    int LookState(uint64_t subject, ext_look_state* out, uint32_t size)
    {
        if (!OnLookThread() || !out) return 0;
        ext_look_state state{};
        const auto     list = g_lookLists.find(subject);
        const auto     character = g_lookCharacters.find(subject);
        if (list != g_lookLists.end()) state.revision = list->second.revision;
        if (character != g_lookCharacters.end())
        {
            const LookCharacter& c = character->second;
            state.shown_revision = c.shown, state.drawn = 1, state.newer = c.newer, state.model = c.newer ? c.model : 0;
            state.race = c.race, state.sex = c.sex, state.class_id = c.classId;
            if (list != g_lookLists.end())
            {
                state.set_count = static_cast<uint32_t>(list->second.entries.size());
                std::vector<uint32_t>        fates;
                std::vector<ext_look_choice> look;
                if (c.newer) JudgeLook(list->second.entries, c.model, fates, look);
                state.kept_count = static_cast<uint32_t>(std::count(fates.begin(), fates.end(), 0u));
            }
        }
        std::memcpy(out, &state, std::min<size_t>(size, sizeof state));
        return 1;
    }
    uint32_t LookListOf(uint64_t subject, ext_look_choice* out, uint32_t* fates, uint32_t capacity)
    {
        if (!OnLookThread()) return 0;
        const auto list = g_lookLists.find(subject);
        if (list == g_lookLists.end()) return 0;
        const auto                   character = g_lookCharacters.find(subject);
        std::vector<uint32_t>        judged(list->second.entries.size(), 255);
        std::vector<ext_look_choice> look;
        if (character != g_lookCharacters.end() && character->second.newer)
            JudgeLook(list->second.entries, character->second.model, judged, look);
        for (size_t i = 0; i < judged.size() && i < capacity; ++i)
        {
            if (out) out[i] = list->second.entries[i];
            if (fates) fates[i] = judged[i];
        }
        return static_cast<uint32_t>(judged.size());
    }
    uint32_t LookShownOf(uint64_t subject, ext_look_choice* out, uint32_t capacity)
    {
        if (!OnLookThread()) return 0;
        const auto character = g_lookCharacters.find(subject);
        if (character == g_lookCharacters.end() || !character->second.newer) return 0;
        const auto                   list = g_lookLists.find(subject);
        std::vector<uint32_t>        fates;
        std::vector<ext_look_choice> look;
        JudgeLook(list == g_lookLists.end() ? std::vector<ext_look_choice>() : list->second.entries, character->second.model, fates, look);
        for (size_t i = 0; out && i < look.size() && i < capacity; ++i) out[i] = look[i];
        return static_cast<uint32_t>(look.size());
    }
    void LookSetShown(void (*fn)(uint64_t, uint32_t)) { g_lookShown = fn; }
    ext_looks_api g_looksApi = { sizeof(ext_looks_api), 1, &LookSet, &LookClear, &LookState, &LookListOf, &LookShownOf, &LookSetShown };

    /// The character of a subject has the look asked for, whole. Told when it is its first or of another revision.
    void ShowLook(uint64_t subject)
    {
        LookCharacter& c = g_lookCharacters.at(subject);
        if (!c.newer) return;
        const auto     list     = g_lookLists.find(subject);
        const uint32_t revision = list == g_lookLists.end() ? 0 : list->second.revision;
        if (!c.whole || c.shown != revision) g_lookNews.push_back({ subject, revision });
        c.whole = true;
        c.shown = revision;
    }

    // ---- the table of ext_host_start ----

    void (*g_frame)(void)                                         = nullptr;
    void (*g_stage)(uint32_t)                                     = nullptr;
    void (*g_log)(const ext_api*, const char*, int32_t, const char*) = nullptr;
    int32_t (*g_call)(const ext_api*, void (*)(void*), void*)     = nullptr;
    std::string g_lacks; ///< a table this client does not have
    int         g_opened = 0, g_setCalls = 0;

    // The world of entities: the table the DLL opens for itself and one for each extension that asks, and what a
    // client does with them. A world is told to a table at the first frame it exists, then the entities complete in
    // it; a watch counts from the frame after it was made; a table closed gets no call, before or after, and its
    // place is given to no other. Every call into a table goes through the function of set_call, one for one batch.
    // A frame is: the DLL's frame, the lives, the field changes, the systems of "Update".
    constexpr uint32_t kUnit = 1u << 3, kPlayer = 1u << 4;
    constexpr uint64_t kSelf = 500, kOtherPlayer = 501, kCreature = 600; ///< entities; the kind of one is IsPlayer
    constexpr uint64_t kGuidBase = 0x0F00000000000000ull;                ///< the GUID of an entity is this plus it
    constexpr uint64_t kGuidId = 1, kKindId = 2, kTransformId = 3;       ///< the client's components
    constexpr uint64_t kPhaseUpdate = 5;

    struct Watch
    {
        uint32_t kinds;
        void (*fn)(const ext_life*);
        void* user;
        bool  active;
    };
    struct FieldWatch
    {
        uint32_t       kinds, first, count;
        WXL_EcsFieldFn fn;
        void*          user;
    };
    struct Component
    {
        std::string name;
        uint32_t    size, kinds;
        std::map<uint64_t, std::vector<uint8_t>> values; ///< by entity
    };
    struct System
    {
        std::vector<WXL_EcsTerm> terms;
        WXL_EcsSystemFn          fn;
        void*                    user;
        bool                     ran;
    };
    struct WorldTable
    {
        WXL_EcsTable            table{};
        const ext_api*          api = reinterpret_cast<const ext_api*>(&table);
        std::string             name;
        std::vector<Watch>      watches;
        std::vector<FieldWatch> fieldWatches;
        std::vector<Component>  components;
        std::vector<System>     systems;
        bool used = false, open = false, inWorld = false, faulted = false;
        int  mode = 0;            ///< inside a callback: 1 one that only reads (a leave), 2 one that may write
        int  closes = 0, calls = 0;
        bool closedInside = false; ///< closed while a call into a table was on the stack
        bool closedLoaded = false; ///< closed while a DLL of its name was loaded
        const char* lastError = "";
    };
    constexpr size_t      kTables = 12;
    WorldTable            g_slots[kTables];
    WorldTable&           g_table = g_slots[0];   ///< the DLL's own: the first it opens
    bool                  g_noTables = false;     ///< a client whose `open` answers null
    std::string           g_refuses;              ///< a name `open` answers null for
    bool                  g_worldPresent = false;
    uint32_t              g_mapId = 0;
    std::vector<uint64_t> g_announced;            ///< the entities the tables were told
    std::map<uint64_t, std::vector<uint32_t>> g_fields;
    std::vector<WXL_EcsFieldChange>           g_changes; ///< of this frame, told at the next
    std::vector<std::string>                  g_closeOrder;
    int                   g_inCallback = 0;       ///< calls into a table on the stack
    int                   g_closed = 0, g_closedInside = 0, g_setupInside = 0, g_wrongSlots = 0, g_callGuards = 0;
    int                   g_invokes = 0;          ///< calls made into the tables of extensions
    bool                  g_getFaults = false;    ///< the client faults in `get`, inside its own code
    std::atomic<int>      g_droppedLines{ 0 };
    thread_local int      t_hostDepth = 0;
    void (*g_lastWatch)(const ext_life*) = nullptr; ///< kept past the close of its table
    void (*g_onClose)(const std::string& name) = nullptr; ///< told each table that was closed
    int* volatile         g_nowhere = nullptr;

    /// Marks a function of a table for in_host_code.
    struct HostCode
    {
        HostCode() { ++t_hostDepth; }
        ~HostCode() { --t_hostDepth; }
    };

    bool     IsPlayer(uint64_t entity) { return entity < kCreature; }
    uint32_t KindOfEntity(uint64_t entity) { return IsPlayer(entity) ? kPlayer : kUnit; }
    bool     Announced(uint64_t entity)
    {
        for (const uint64_t each : g_announced)
            if (each == entity) return true;
        return false;
    }
    std::vector<uint32_t>& FieldsOf(uint64_t entity)
    {
        std::vector<uint32_t>& fields = g_fields[entity];
        if (fields.empty()) fields.assign(entity == kSelf ? 1326 : IsPlayer(entity) ? 324 : 148, 0);
        return fields;
    }
    /// A packet changes one word of an entity: told to the field watches at the next frame.
    void SetFieldOf(uint64_t entity, uint32_t field, uint32_t value)
    {
        uint32_t& word = FieldsOf(entity)[field];
        if (word != value) g_changes.push_back(WXL_EcsFieldChange{ entity, field, word, value, 0 });
        word = value;
    }

    /// The table of a call, open and not faulted, or null. The DLL's own table may call on_life and self alone.
    WorldTable* Of(const WXL_EcsTable* api, bool own = false)
    {
        for (WorldTable& t : g_slots)
            if (&t.table == api)
            {
                if (&t == &g_table && !own) ++g_wrongSlots;
                return t.open && !t.faulted ? &t : nullptr;
            }
        return nullptr;
    }
    WorldTable* Setup(const WXL_EcsTable* api, bool own = false)
    {
        WorldTable* t = Of(api, own);
        if (t && g_inCallback)
        {
            ++g_setupInside;
            t->lastError = "setup is not allowed inside a callback";
            return nullptr;
        }
        return t;
    }
    Component* ComponentOf(WorldTable& t, uint64_t id)
    {
        const uint64_t base = (uint64_t(&t - g_slots) + 1) * 1000;
        return id > base && id <= base + t.components.size() ? &t.components[id - base - 1] : nullptr;
    }

    uint64_t TableSelf(const WXL_EcsTable* api)
    {
        HostCode    mark;
        WorldTable* t = Of(api, true);
        return t && t->inWorld && Announced(kSelf) ? kSelf : 0;
    }
    int32_t TableOnLife(const WXL_EcsTable* api, uint32_t kinds, WXL_EcsLifeFn fn, void* user)
    {
        HostCode    mark;
        WorldTable* t = Setup(api, true);
        if (!t) return -2;
        if (!fn) return -1;
        t->watches.push_back(Watch{ kinds, reinterpret_cast<void (*)(const ext_life*)>(fn), user, false });
        if (t == &g_table) g_lastWatch = t->watches.back().fn;
        return 0;
    }
    int32_t TableOnField(const WXL_EcsTable* api, uint32_t kinds, uint32_t first, uint32_t count, WXL_EcsFieldFn fn,
                         void* user)
    {
        HostCode    mark;
        WorldTable* t = Setup(api);
        if (!t) return -2;
        if (!fn || !count) return -1;
        t->fieldWatches.push_back(FieldWatch{ kinds, first, count, fn, user });
        return 0;
    }
    uint64_t TableRegister(const WXL_EcsTable* api, const char* name, uint32_t size, uint32_t align, uint32_t kinds)
    {
        HostCode    mark;
        WorldTable* t = Setup(api);
        if (!t) return 0;
        const bool power = align && !(align & (align - 1));
        if (!name || std::strncmp(name, (t->name + ".").c_str(), t->name.size() + 1) != 0 || !size || size > 4096 ||
            !power || align > 16)
        {
            t->lastError = "a component needs a name of the table, a size up to 4096 and an alignment up to 16";
            return 0;
        }
        for (const Component& c : t->components)
            if (c.name == name) return 0;
        t->components.push_back(Component{ name, size, kinds, {} });
        if (t->inWorld)
            for (const uint64_t entity : g_announced)
                if (KindOfEntity(entity) & kinds) t->components.back().values[entity].assign(size, 0);
        return (uint64_t(t - g_slots) + 1) * 1000 + t->components.size();
    }
    uint64_t TableFind(const WXL_EcsTable* api, const char* name)
    {
        HostCode    mark;
        WorldTable* t = Setup(api);
        if (!t || !name) return 0;
        if (!std::strcmp(name, "client.Guid.1")) return kGuidId;
        if (!std::strcmp(name, "client.Kind.1")) return kKindId;
        if (!std::strcmp(name, "client.Transform.1")) return kTransformId;
        for (size_t i = 0; i < t->components.size(); ++i)
            if (t->components[i].name == name) return (uint64_t(t - g_slots) + 1) * 1000 + i + 1;
        return 0;
    }
    uint64_t TablePhase(const WXL_EcsTable* api, const char* name)
    {
        HostCode mark;
        static const char* const names[] = { "BeginFrame", "AfterNetwork",  "AfterMove",   "BeforeCamera",
                                             "Update",     "AfterEntities", "AfterAnimate" };
        if (!Setup(api) || !name) return 0;
        for (uint64_t i = 0; i < 7; ++i)
            if (!std::strcmp(name, names[i])) return i + 1;
        return 0;
    }
    int32_t TableSystem(const WXL_EcsTable* api, const char* name, uint64_t phase, const WXL_EcsTerm* terms,
                        uint32_t count, WXL_EcsSystemFn fn, void* user)
    {
        HostCode    mark;
        WorldTable* t = Setup(api);
        if (!t) return -2;
        if (!name || !fn || !terms || count < 1 || count > 16 || phase < 1 || phase > 7) return -1;
        bool plain = false;
        for (uint32_t i = 0; i < count; ++i)
        {
            const bool known = terms[i].component >= kGuidId && terms[i].component <= kTransformId;
            if (!known && !ComponentOf(*t, terms[i].component)) return -1;
            if ((terms[i].access & 1) && known) return -4;
            if (!(terms[i].access & 6)) plain = true;
        }
        if (!plain) return -1;
        if (phase == kPhaseUpdate) t->systems.push_back(System{ { terms, terms + count }, fn, user, false });
        return 0;
    }
    uint64_t TableEntityOf(const WXL_EcsTable* api, uint64_t guid)
    {
        HostCode    mark;
        WorldTable* t = Of(api);
        return t && t->inWorld && guid > kGuidBase && Announced(guid - kGuidBase) ? guid - kGuidBase : 0;
    }
    uint64_t TableGuidOf(const WXL_EcsTable* api, uint64_t entity)
    {
        HostCode    mark;
        WorldTable* t = Of(api);
        return t && t->inWorld && Announced(entity) ? kGuidBase + entity : 0;
    }
    uint32_t TableKindOf(const WXL_EcsTable* api, uint64_t entity)
    {
        HostCode    mark;
        WorldTable* t = Of(api);
        return t && t->inWorld && Announced(entity) ? KindOfEntity(entity) : 0;
    }
    int32_t TableIsAlive(const WXL_EcsTable* api, uint64_t entity)
    {
        HostCode    mark;
        WorldTable* t = Of(api);
        return t && t->inWorld && Announced(entity);
    }
    const void* TableGet(const WXL_EcsTable* api, uint64_t entity, uint64_t component)
    {
        HostCode    mark;
        WorldTable* t = Of(api);
        if (g_getFaults) *g_nowhere = 1; // a fault of the client's own, inside a function of a table
        if (!t || !t->inWorld || !Announced(entity)) return nullptr;
        static WXL_EcsGuid      guid;
        static WXL_EcsKind      kind;
        static WXL_EcsTransform transform;
        if (component == kGuidId) return guid = WXL_EcsGuid{ kGuidBase + entity }, &guid;
        if (component == kKindId) return kind = WXL_EcsKind{ KindOfEntity(entity), entity == kSelf ? 1u : 0u }, &kind;
        if (component == kTransformId) return transform = WXL_EcsTransform{ 1, 2, 3, 0, 1, 0, 0 }, &transform;
        Component* c = ComponentOf(*t, component);
        const auto at = c ? c->values.find(entity) : std::map<uint64_t, std::vector<uint8_t>>::iterator();
        return c && at != c->values.end() ? at->second.data() : nullptr;
    }
    uint32_t TableFieldCount(const WXL_EcsTable* api, uint64_t entity)
    {
        HostCode    mark;
        WorldTable* t = Of(api);
        return t && t->inWorld && Announced(entity) ? uint32_t(FieldsOf(entity).size()) : 0;
    }
    uint32_t TableField(const WXL_EcsTable* api, uint64_t entity, uint32_t field)
    {
        HostCode    mark;
        WorldTable* t = Of(api);
        if (!t || !t->inWorld || !Announced(entity)) return 0;
        const std::vector<uint32_t>& fields = FieldsOf(entity);
        return field < fields.size() ? fields[field] : 0;
    }
    uint32_t TableCopyFields(const WXL_EcsTable* api, uint64_t entity, uint32_t first, uint32_t count, uint32_t* out)
    {
        HostCode    mark;
        WorldTable* t = Of(api);
        if (!t || !out || !t->inWorld || !Announced(entity)) return 0;
        const std::vector<uint32_t>& fields = FieldsOf(entity);
        uint32_t                     copied = 0;
        for (; copied < count && first + copied < fields.size(); ++copied) out[copied] = fields[first + copied];
        return copied;
    }
    /// The component of a write, or null with the reason noted: only in a callback that may write, only the
    /// table's own.
    Component* Written(WorldTable* t, uint64_t entity, uint64_t component, int32_t& status)
    {
        status = -2;
        if (!t) return nullptr;
        if (t->mode != 2)
            return t->lastError = "writing is only allowed in enter, world enter, field and system callbacks", nullptr;
        status = -3;
        if (!Announced(entity)) return nullptr;
        status = -4;
        Component* c = ComponentOf(*t, component);
        if (c) status = 0;
        return c;
    }
    int32_t TableSet(const WXL_EcsTable* api, uint64_t entity, uint64_t component, const void* value)
    {
        HostCode   mark;
        int32_t    status = 0;
        Component* c      = Written(Of(api), entity, component, status);
        if (!c) return status;
        std::vector<uint8_t>& bytes = c->values[entity];
        bytes.assign(c->size, 0);
        if (value) std::memcpy(bytes.data(), value, c->size);
        return 0;
    }
    void* TableEdit(const WXL_EcsTable* api, uint64_t entity, uint64_t component)
    {
        HostCode   mark;
        int32_t    status = 0;
        Component* c      = Written(Of(api), entity, component, status);
        const auto at     = c ? c->values.find(entity) : std::map<uint64_t, std::vector<uint8_t>>::iterator();
        return c && at != c->values.end() ? at->second.data() : nullptr;
    }
    int32_t TableUnset(const WXL_EcsTable* api, uint64_t entity, uint64_t component)
    {
        HostCode   mark;
        int32_t    status = 0;
        Component* c      = Written(Of(api), entity, component, status);
        if (c) c->values.erase(entity);
        return status;
    }
    /// A line of a table nobody else takes: the client's own log. It cuts a line at 511 characters.
    std::mutex       g_clientLog;
    std::atomic<int> g_cutLines{ 0 }, g_clientLines{ 0 };
    bool             g_noLog = false; ///< the tables of this client have no log
    void ClientWrites(const std::string& name, int32_t level, const std::string& text)
    {
        std::lock_guard<std::mutex> lock(g_clientLog);
        std::ofstream               file(g_root + "\\Logs\\Extensions.log", std::ios::binary | std::ios::app);
        file << name << ": " << (level >= 2 ? "error: " : level == 1 ? "warning: " : "") << text.substr(0, 511) << '\n';
        if (text.size() > 511) ++g_cutLines;
        ++g_clientLines;
    }
    /// Any thread: the slots never move, and a line for a table that is closed is dropped.
    void TableLog(const WXL_EcsTable* api, int32_t level, const char* text)
    {
        HostCode mark;
        for (WorldTable& t : g_slots)
            if (&t.table == api)
            {
                if (!t.open) ++g_droppedLines;
                else if (g_log) g_log(t.api, t.name.c_str(), level, text);
                else ClientWrites(t.name, level, text);
                return;
            }
    }
    const char* TableLastError(const WXL_EcsTable* api)
    {
        HostCode    mark;
        WorldTable* t = Of(api);
        return t ? t->lastError : "the table was removed";
    }
    const void* TableFindTable(const WXL_EcsTable* api, const char*, uint32_t)
    {
        HostCode mark;
        Of(api);
        return nullptr;
    }

    /// One call into a table, through the function of set_call. False when the table gets no call, or faulted in it.
    bool Invoke(WorldTable& t, int mode, void (*thunk)(void*), void* data)
    {
        if (!t.open || t.faulted) return false;
        const int depth = t_hostDepth, previous = t.mode;
        t_hostDepth = 0;
        t.mode      = mode;
        ++g_inCallback;
        ++t.calls;
        if (&t != &g_table) ++g_invokes;
        bool ok = true;
        if (g_call) ok = g_call(t.api, thunk, data) != 0;
        else thunk(data);
        --g_inCallback;
        t.mode      = previous;
        t_hostDepth = depth;
        if (!ok) t.faulted = true;
        return ok;
    }

    struct LifeCall
    {
        void (*fn)(const ext_life*);
        ext_life life;
    };
    void SendLife(WorldTable& t, uint32_t event, const std::vector<uint64_t>& entities)
    {
        const bool world = event == 1 || event == 4;
        for (size_t i = 0; t.open && !t.faulted && i < t.watches.size(); ++i)
        {
            const Watch           watch = t.watches[i];
            std::vector<uint64_t> batch;
            for (const uint64_t entity : entities)
                if (KindOfEntity(entity) & watch.kinds) batch.push_back(entity);
            if (!watch.active || (!world && batch.empty())) continue;
            LifeCall call{ watch.fn,
                           { sizeof(ext_life), event, world ? 0 : static_cast<uint32_t>(batch.size()), g_mapId,
                             world ? nullptr : batch.data(), watch.user, t.api } };
            Invoke(
                t, event <= 2 ? 2 : 1, [](void* p) { static_cast<LifeCall*>(p)->fn(&static_cast<LifeCall*>(p)->life); },
                &call);
        }
    }
    /// The components of their kinds, filled with zeros, on entities that come.
    void Attach(WorldTable& t, const std::vector<uint64_t>& entities)
    {
        for (Component& c : t.components)
            for (const uint64_t entity : entities)
                if (KindOfEntity(entity) & c.kinds) c.values[entity].assign(c.size, 0);
    }
    void Detach(const std::vector<uint64_t>& entities)
    {
        for (WorldTable& t : g_slots)
            for (Component& c : t.components)
                for (const uint64_t entity : entities) c.values.erase(entity);
    }

    void WorldEnter(uint32_t mapId) { g_worldPresent = true, g_mapId = mapId; }
    /// The entities leave, then the world, for each table that was told it.
    void WorldLeave()
    {
        if (!g_worldPresent) return;
        for (WorldTable& t : g_slots)
        {
            if (!t.inWorld) continue;
            SendLife(t, 3, g_announced);
            SendLife(t, 4, {});
            t.inWorld = false;
        }
        Detach(g_announced);
        g_announced.clear();
        g_changes.clear();
        g_worldPresent = false;
    }
    /// Entities that go while the world stays.
    void Leave(const std::vector<uint64_t>& entities)
    {
        for (WorldTable& t : g_slots)
            if (t.inWorld) SendLife(t, 3, entities);
        Detach(entities);
        for (const uint64_t entity : entities)
            for (size_t i = 0; i < g_announced.size(); ++i)
                if (g_announced[i] == entity) g_announced.erase(g_announced.begin() + static_cast<ptrdiff_t>(i--));
    }

    struct FieldCall
    {
        WXL_EcsFieldFn      fn;
        WXL_EcsFieldChanges changes;
    };
    void SendFields(WorldTable& t)
    {
        for (size_t i = 0; t.open && !t.faulted && i < t.fieldWatches.size(); ++i)
        {
            const FieldWatch                watch = t.fieldWatches[i];
            std::vector<WXL_EcsFieldChange> batch;
            for (const WXL_EcsFieldChange& change : g_changes)
                if ((KindOfEntity(change.entity) & watch.kinds) && change.field >= watch.first &&
                    change.field < watch.first + watch.count && change.before != change.now && Announced(change.entity))
                    batch.push_back(change);
            if (batch.empty()) continue;
            FieldCall call{ watch.fn,
                            { sizeof(WXL_EcsFieldChanges), static_cast<uint32_t>(batch.size()), batch.data(),
                              watch.user, &t.table } };
            Invoke(t, 2, [](void* p) { static_cast<FieldCall*>(p)->fn(&static_cast<FieldCall*>(p)->changes); }, &call);
        }
    }

    struct RowsCall
    {
        WXL_EcsSystemFn fn;
        WXL_EcsRows     rows;
    };
    /// One batch for a system: every announced entity that has what its terms ask. The client's components come as
    /// values side by side, the table's own as an array of pointers.
    void RunSystems(WorldTable& t)
    {
        for (size_t s = 0; t.open && !t.faulted && s < t.systems.size(); ++s)
        {
            const System          system = t.systems[s];
            std::vector<uint64_t> rows;
            for (const uint64_t entity : g_announced)
            {
                bool matches = true;
                for (const WXL_EcsTerm& term : system.terms)
                {
                    Component* c   = ComponentOf(t, term.component);
                    const bool has = !c || c->values.count(entity);
                    if (term.access & 2) continue;
                    if (((term.access & 4) != 0) == has) matches = false;
                }
                if (matches) rows.push_back(entity);
            }
            if (rows.empty()) continue;
            std::vector<WXL_EcsColumn>        columns;
            std::vector<std::vector<void*>>   pointers(system.terms.size());
            std::vector<std::vector<uint8_t>> values(system.terms.size());
            for (size_t i = 0; i < system.terms.size(); ++i)
            {
                const WXL_EcsTerm& term = system.terms[i];
                Component*         c    = ComponentOf(t, term.component);
                if (term.access & 4) columns.push_back(WXL_EcsColumn{ nullptr, 0, 0 });
                else if (c)
                {
                    bool all = true;
                    for (const uint64_t entity : rows)
                    {
                        const auto at = c->values.find(entity);
                        all           = all && at != c->values.end();
                        pointers[i].push_back(at != c->values.end() ? at->second.data() : nullptr);
                    }
                    columns.push_back(all ? WXL_EcsColumn{ pointers[i].data(), 0, c->size }
                                          : WXL_EcsColumn{ nullptr, 0, 0 });
                }
                else if (term.component == kGuidId)
                {
                    values[i].resize(rows.size() * sizeof(WXL_EcsGuid));
                    for (size_t r = 0; r < rows.size(); ++r)
                    {
                        const WXL_EcsGuid guid{ kGuidBase + rows[r] };
                        std::memcpy(values[i].data() + r * sizeof guid, &guid, sizeof guid);
                    }
                    columns.push_back(WXL_EcsColumn{ values[i].data(), sizeof(WXL_EcsGuid), sizeof(WXL_EcsGuid) });
                }
                else
                    columns.push_back(WXL_EcsColumn{ nullptr, 0, 0 });
            }
            RowsCall call{ system.fn,
                           { sizeof(WXL_EcsRows), static_cast<uint32_t>(rows.size()), rows.data(), columns.data(),
                             static_cast<uint32_t>(columns.size()), system.ran ? 0.25f : 0.0f, system.user,
                             &t.table } };
            t.systems[s].ran = true;
            Invoke(t, 2, [](void* p) { static_cast<RowsCall*>(p)->fn(&static_cast<RowsCall*>(p)->rows); }, &call);
        }
    }

    /// One frame: the watches made since the last one count, the DLL's frame, then the world to each table that was not
    /// told it, with everything in it, and to the others the entities that became complete; the field changes; the
    /// systems.
    void Frame(const std::vector<uint64_t>& entered = {})
    {
        for (WorldTable& t : g_slots)
            for (Watch& watch : t.watches) watch.active = true;
        if (g_frame) g_frame();
        if (!g_worldPresent) return;
        g_announced.insert(g_announced.end(), entered.begin(), entered.end());
        for (WorldTable& t : g_slots)
        {
            if (!t.open || t.faulted) continue;
            if (!t.inWorld)
            {
                t.inWorld = true;
                Attach(t, g_announced);
                SendLife(t, 1, {});
                SendLife(t, 2, g_announced);
            }
            else
            {
                Attach(t, entered);
                SendLife(t, 2, entered);
            }
        }
        for (WorldTable& t : g_slots)
            if (t.inWorld) SendFields(t);
        g_changes.clear();
        for (WorldTable& t : g_slots)
            if (t.inWorld) RunSystems(t);
    }

    bool NameFits(const char* name)
    {
        size_t length = 0;
        for (; name[length]; ++length)
            if (!std::strchr("abcdefghijklmnopqrstuvwxyz0123456789_-", name[length])) return false;
        return length >= 1 && length <= 31;
    }
    const ext_api* Open(const char* name)
    {
        ++g_opened;
        if (g_noTables || !name || !NameFits(name) || g_refuses == name) return nullptr;
        WorldTable* free = nullptr;
        for (WorldTable& t : g_slots)
        {
            if (t.open && t.name == name) return nullptr;
            if (!t.used && !free) free = &t;
        }
        if (!free) return nullptr;
        WorldTable& t = *free;
        t.name = name;
        t.used = t.open = true;
        t.table = WXL_EcsTable{ 1,
                                sizeof(WXL_EcsTable),
                                &t,
                                &TableRegister,
                                &TableFind,
                                &TablePhase,
                                &TableSystem,
                                &TableOnLife,
                                &TableOnField,
                                &TableSelf,
                                &TableEntityOf,
                                &TableGuidOf,
                                &TableKindOf,
                                &TableIsAlive,
                                &TableGet,
                                &TableFieldCount,
                                &TableField,
                                &TableCopyFields,
                                &TableSet,
                                &TableEdit,
                                &TableUnset,
                                g_noLog ? nullptr : &TableLog,
                                &TableLastError,
                                &TableFindTable };
        return t.api;
    }
    /// What the table registered goes; no call is made into it again. Its place stays, for a line logged late.
    void Close(const ext_api* table)
    {
        for (WorldTable& t : g_slots)
        {
            if (t.api != table || !t.open) continue;
            ++g_closed;
            ++t.closes;
            if (GetCurrentThreadId() != g_mainThread) ++g_offThread;
            if (g_inCallback)
            {
                t.closedInside = true;
                if (&t == &g_table) ++g_closedInside;
            }
            t.closedLoaded = GetModuleHandleA((t.name + ".dll").c_str()) != nullptr;
            g_closeOrder.push_back(t.name);
            t.open = t.inWorld = false;
            t.watches.clear();
            t.fieldWatches.clear();
            t.systems.clear();
            if (g_onClose) g_onClose(t.name);
        }
    }
    int32_t IsRunning(const ext_api* table)
    {
        for (const WorldTable& t : g_slots)
            if (t.api == table) return t.open && !t.faulted;
        return 0;
    }
    void SetCall(int32_t (*fn)(const ext_api*, void (*)(void*), void*))
    {
        g_call = fn;
        ++g_setCalls;
        if (fn) ++g_callGuards;
    }
    void           SetLog(void (*fn)(const ext_api*, const char*, int32_t, const char*)) { g_log = fn; ++g_setCalls; }
    void           SetFrame(void (*fn)(void)) { g_frame = fn; ++g_setCalls; }
    int32_t        InHostCode() { return t_hostDepth != 0; }
    void           SetStage(void (*fn)(uint32_t)) { g_stage = fn; ++g_setCalls; }

    // ---- "rows": the tables of the game, read from the files the test gives ----
    struct HeldTable
    {
        const dbcfiles::Table*             table;
        dbcfiles::File                     file;
        std::vector<dbcfiles::Place>       places;
        std::unordered_map<int32_t, uint32_t> last; ///< the last place of each id
    };
    std::vector<std::unique_ptr<HeldTable>> g_held; ///< none before the client reads its tables
    uint32_t                                g_rowsWrong = 0; ///< calls with a table that find did not give

    const HeldTable* HeldBy(const void* table)
    {
        for (const auto& held : g_held)
            if (held.get() == table) return held.get();
        ++g_rowsWrong;
        return nullptr;
    }
    const void* RowsFind(const char* name, ext_rows_table* out)
    {
        for (const auto& held : g_held)
            if (!_stricmp(held->table->name, name))
            {
                if (out && out->struct_size < sizeof *out) return nullptr;
                if (!out) return held.get();
                *out = { sizeof *out, held->file.rows, held->table->columns, 0, 0, 0 };
                for (uint32_t row = 0; row < held->file.rows; ++row)
                {
                    const int32_t id = held->file.Id(*held->table, row);
                    if (!row || id < out->least_id) out->least_id = id;
                    if (!row || id > out->most_id) out->most_id = id;
                }
                return held.get();
            }
        return nullptr;
    }
    uint32_t RowsPlace(const void* table, int32_t id)
    {
        const HeldTable* held = HeldBy(table);
        const auto       at   = held ? held->last.find(id) : decltype(held->last.find(id)){};
        return held && at != held->last.end() ? at->second : 0xFFFFFFFFu;
    }
    int RowsId(const void* table, uint32_t place, int32_t* out)
    {
        const HeldTable* held = HeldBy(table);
        if (!held || !out || place >= held->file.rows) return 0;
        *out = held->file.Id(*held->table, place);
        return 1;
    }
    /// Where a value is in the file; null for a place or a column there is not.
    const char* RowsAt(const HeldTable* held, uint32_t place, uint32_t column)
    {
        return held && place < held->file.rows && column < held->places.size() ? held->file.Row(*held->table, place) + held->places[column].offset : nullptr;
    }
    int RowsNumber(const void* table, uint32_t place, uint32_t column, uint32_t* out)
    {
        const HeldTable* held = HeldBy(table);
        const char*      at   = RowsAt(held, place, column);
        if (!at || !out) return 0;
        const auto kind = held->places[column].kind;
        if (kind == dbcfiles::Kind::Text || kind == dbcfiles::Kind::Localised) return 0;
        *out = kind == dbcfiles::Kind::Byte ? uint8_t(*at) : dbcfiles::Word(at);
        return 1;
    }
    constexpr uint32_t kRowsLanguage = 2;
    const char* RowsText(const void* table, uint32_t place, uint32_t column)
    {
        const HeldTable* held = HeldBy(table);
        const char*      at   = RowsAt(held, place, column);
        if (!at) return nullptr;
        const auto& where = held->places[column];
        if (where.kind != dbcfiles::Kind::Text && where.kind != dbcfiles::Kind::Localised) return nullptr;
        if (where.kind == dbcfiles::Kind::Localised) at += int(where.first + 4 * kRowsLanguage) - int(where.offset);
        const uint32_t text = dbcfiles::Word(at);
        return text < held->file.textBytes ? held->file.texts + text : "";
    }
    /// The spells given, as the client keeps them: copied, a number once, only while it calls the giver.
    struct GivenSpell
    {
        ext_spell                     spell;
        std::vector<ext_spell_effect> effects;
    };
    std::vector<GivenSpell> g_given;
    const void*             g_givenArray = nullptr; ///< of the last call
    void (*g_giver)()                    = nullptr;
    bool                    g_tablesBegun = false, g_giverRuns = false;
    int                     g_giverSets = 0, g_giveCalls = 0;

    int SetGiver(void (*fn)())
    {
        ++g_giverSets;
        if (g_tablesBegun) return 0;
        g_giver = fn;
        return 1;
    }
    uint32_t GiveSpells(const ext_spell* spells, uint32_t count)
    {
        ++g_giveCalls;
        g_givenArray = spells;
        if (!g_giverRuns || !spells) return 0;
        uint32_t taken = 0;
        for (uint32_t i = 0; i < count; ++i)
        {
            const ext_spell& one = spells[i];
            if (std::any_of(g_given.begin(), g_given.end(), [&](const GivenSpell& before) { return before.spell.id == one.id; })) continue;
            g_given.push_back({ one, std::vector<ext_spell_effect>(one.effects, one.effects + one.effect_count) });
            ++taken;
        }
        return taken;
    }
    /// The client has read its tables: its giver is called, once. Whether there was one.
    bool TellGiver()
    {
        const auto giver = std::exchange(g_giver, nullptr);
        if (!giver) return false;
        g_giverRuns = true;
        giver();
        g_giverRuns = false;
        return true;
    }
    ext_rows_api g_rowsApi = { sizeof(ext_rows_api), 1, &RowsFind, &RowsPlace, &RowsId, &RowsNumber, &RowsText, nullptr, &SetGiver, &GiveSpells };

    /// The client reads its tables: `files`, one for each table of the catalogue, stay with the caller.
    void ReadTables(const std::vector<std::string>& files)
    {
        g_tablesBegun = true;
        for (uint32_t i = 0; i < dbcfiles::kTableCount; ++i)
        {
            if (files[i].empty()) continue;
            const dbcfiles::Table& table = dbcfiles::kTables[i];
            auto held = std::make_unique<HeldTable>(HeldTable{ &table, dbcfiles::File(table, files[i]), dbcfiles::Places(table), {} });
            if (!held->file.fault.empty()) { std::printf("FAIL %s: %s\n", table.name, held->file.fault.c_str()); ++g_failures; continue; }
            for (uint32_t row = 0; row < held->file.rows; ++row) held->last[held->file.Id(table, row)] = row;
            g_held.push_back(std::move(held));
        }
    }

    /// The tables served from their name alone, with what makes them unusable.
    struct OtherTable
    {
        const void*           table;
        std::function<void()> poison;
    };
    std::map<std::string, OtherTable> g_others;

    bool           g_older = false; ///< a client of before: its tables are given whatever the version asked for
    std::map<std::string, uint32_t> g_asked; ///< the version each table was asked with
    const void*    Get(const char* name, uint32_t version)
    {
        g_asked[name] = version;
        if (g_lacks == name) return nullptr;
        const void*    table = nullptr;
        uint32_t       has   = 0;
        if (!std::strcmp(name, "lua")) table = &g_lua, has = g_lua.version;
        if (!std::strcmp(name, "interface")) table = &g_interface, has = g_interface.version;
        if (!std::strcmp(name, "net")) table = &g_net, has = g_net.version;
        if (!std::strcmp(name, "files")) table = &g_files, has = g_files.version;
        if (!std::strcmp(name, "looks")) table = &g_looksApi, has = g_looksApi.version;
        if (!std::strcmp(name, "progress")) table = &g_progressApi, has = g_progressApi.version;
        if (!std::strcmp(name, "widgets") && !g_noWidgets) table = &g_widgets, has = g_widgets.version;
        if (!std::strcmp(name, "objects") && !g_noObjects) table = &g_objectsApi, has = g_objectsApi.version;
        if (!std::strcmp(name, "xml")) table = &g_xmlApi, has = g_xmlApi.version;
        if (!std::strcmp(name, "rows")) table = &g_rowsApi, has = g_rowsApi.version;
        if (!std::strcmp(name, "drawing") && g_draws) table = &g_drawingApi, has = g_drawingApi.now.version;
        if (const auto other = g_others.find(name); other != g_others.end())
            table = other->second.table, has = static_cast<const uint32_t*>(table)[1];
        return g_older || version == has ? table : nullptr;
    }
    const char*  g_clientLanguage = nullptr; ///< null: not chosen yet
    const char*  ClientLanguage() { return g_clientLanguage; }
    ext_host_api g_api = { sizeof(ext_host_api), 1, &Open, &Close, &IsRunning, &SetCall, &SetLog, &SetFrame, &InHostCode, &SetStage, &Get,
                           &ClientLanguage };

    /// After the closing stage the tables behind `get` are gone: every function of theirs becomes this one.
    void Trap() { ++g_trapped; }
    template <class Table>
    void Poison(Table& table)
    {
        auto** slots = reinterpret_cast<void (**)()>(reinterpret_cast<char*>(&table) + 8);
        for (size_t i = 0; i < (sizeof(Table) - 8) / sizeof(void*); ++i) slots[i] = &Trap;
    }
    template <class Table>
    void Serve(const char* name, Table& table)
    {
        g_others[name] = OtherTable{ &table, [&table] { Poison(table); } };
    }
    void PoisonTables()
    {
        for (const auto& [name, other] : g_others) other.poison();
        Poison(g_lua);
        Poison(g_interface);
        Poison(g_net);
        Poison(g_files);
        Poison(g_progressApi);
        Poison(g_xmlApi);
        Poison(g_widgets);
        Poison(g_looksApi);
        Poison(g_rowsApi);
        Poison(g_drawingApi);
    }

    HMODULE g_dll = nullptr;
    int32_t (*g_start)(const ext_host_api*) = nullptr;
    void (*g_stop)(void)                    = nullptr;

    uint32_t SelfOf(const char* module)
    {
        const auto self = reinterpret_cast<uint32_t (*)(void)>(GetProcAddress(GetModuleHandleA(module), "Test_Self"));
        return self ? self() : 0xFFFFFFFF;
    }

    std::string g_built, g_current;

    void StageEntities(const std::string& name);

    void StageScripted(const char* name)
    {
        Stage(name, g_built + "\\wxl-test-scripted\\wxl-test-scripted.dll", ManifestOf(g_built + "\\wxl-test-scripted\\wxl.json"));
    }

    // ---- full ----

    void Full()
    {
        const std::string current = g_current + "\\wxl-test-current.dll", manifest = g_current + "\\wxl.json";
        Stage("early", current, ManifestOf(manifest, "startup"));
        Stage("middle", current, ManifestOf(manifest, "before-archives"));
        StageScripted("scripted-a");
        StageScripted("scripted-b");
        g_archive["Data\\note.txt"]  = "hello";
        g_archive["Data\\large.txt"] = std::string(100, 'x');
        g_archive["Data\\empty.txt"] = "";

        // The start: the startup stage loads inside it; the DLL asks for the stages, the frames and the log lines.
        CHECK(g_start(&g_api) == 1);
        CHECK(g_stage && g_frame && (g_log != nullptr) == kVerbose); // a core with the errors alone leaves the lines to the client
        // One table of the world of entities, its own, with one watch on the players; no call guard is given.
        CHECK(g_opened == 1 && g_table.open && g_table.name == "wxl-core" && g_table.watches.size() == 1 && g_table.watches[0].kinds == kPlayer &&
              g_callGuards == 1 && g_call);
        CHECK(Logged("extensions: 1 loaded at startup") && !Logged("before the archives"));
        CHECK(g_start(&g_api) == 0); // once
        g_stage(1);
        CHECK(Logged("extensions: 1 loaded before the archives") && !Logged("at engine start"));
        g_stage(99); // a stage of a later client
        g_stage(2);
        CHECK(Logged("extensions: 2 loaded at engine start"));
        CHECK(LoggedInOrder("loaded at startup", "loaded before the archives") && LoggedInOrder("loaded before the archives", "loaded at engine start"));
        g_stage(2);
        CHECK(Count("loaded at engine start") == 1);
        CHECK(Logged("scripted-a: loaded") && Logged("scripted-b: loaded") && !Logged("scripted-a: no wxl."));
        CHECK(g_functions.size() >= 16 && g_eventNames && g_load && g_receive && g_create);
        // Each table was asked for with its own version.
        CHECK(g_asked["lua"] == 1 && g_asked["interface"] == 2 && g_asked["net"] == 1 && g_asked["files"] == 2);
        // Nothing registered a redirect or a provider: the client was given neither.
        CHECK(g_resolverSets == 0 && g_providerSets == 0);

        // The main thread is the one that called the start: before any table of names or load, the services refuse
        // another thread.
        {
            const auto off = reinterpret_cast<int (*)(void*)>(GetProcAddress(GetModuleHandleA("scripted-a.dll"), "Test_OffThread"));
            CHECK(off && off(&g_state) == 0);
            CHECK(Logged("interface: AddEvent called by 'core' from thread") && Logged("lua-values: ReadValue called by 'core' off the main thread") &&
                  Logged("files: Read of 'Data\\note.txt' called by 'core' off the main thread"));
        }

        // The glue screens: the declared events after the client's own, a load told to the handlers.
        BuildInterface(1, { "SHOW", "HIDE", "UPDATE" }, "Interface\\GlueXML\\GlueXML.toc");
        CHECK(g_events.size() == 5 && g_events[0] == "SHOW" && g_events[3] == "TEST_EVENT_A" && g_events[4] == "TEST_EVENT_B");
        CHECK(Logged("scripted-a: load of 1, moment 1, Interface\\GlueXML\\GlueXML.toc") && Logged("scripted-a: load of 1, moment 2"));
        CHECK(g_executed.empty());

        // A function call, and whose code the core sees inside and outside it.
        CHECK(Call("TA_Add", { fakelua::Number(2), fakelua::Number(3) }).Printed() == "5.0");
        // A count of results that is not one of the values pushed: a script error that names the function.
        CHECK(Call("TA_Miscount", { fakelua::Number(1) }).Printed() == "'one'" && Call("TA_Miscount", { fakelua::Number(2) }).Printed() == "2.0,'one'");
        CHECK(Call("TA_Miscount", { fakelua::Number(-1) }).Printed() == "error Test.lua:7: TA_Miscount: it answered -1 result(s) with 2 value(s) on its stack");
        CHECK(Call("TA_Miscount", { fakelua::Number(3) }).Printed() == "error Test.lua:7: TA_Miscount: it answered 3 result(s) with 2 value(s) on its stack");
        CHECK(SelfOf("scripted-a.dll") == 0 && !g_jump && g.stack.empty());
        const std::string a = Call("TA_Self").Printed(), b = Call("TB_Self").Printed();
        CHECK(a != b && a != "0.0" && b != "0.0");
        CHECK(SelfOf("scripted-a.dll") == 0);

        // A script error: the message with the script's position, and nothing left behind. 1000 times, then under
        // an addon's taint.
        CHECK(Call("TA_Fail", { fakelua::String("boom") }).Printed() == "error Test.lua:7: boom");
        for (int pass = 0; pass < 2; ++pass)
        {
            g_taint            = pass ? "SomeAddon" : nullptr;
            const size_t stack = g.stack.size(), base = g.base;
            int          wrong = 0;
            for (int i = 0; i < 1000; ++i)
            {
                const Outcome out = Call(i % 2 ? "TA_Fail" : "TB_Fail", { fakelua::String("again") });
                if (!out.raised || out.error != "Test.lua:7: again") ++wrong;
                if (SelfOf("scripted-a.dll") != 0 || g.stack.size() != stack || g.base != base || g_jump) ++wrong;
                if (g_taint != (pass ? "SomeAddon" : nullptr)) ++wrong;
            }
            CHECK(wrong == 0);
        }
        g_taint = nullptr;
        // An allocation that fails inside a push of the extension is a script error like another.
        g.raise  = &RaiseMemory;
        g.failAt = g.allocations + 1;
        CHECK(Call("TA_ReadFile", { fakelua::String("Data\\note.txt"), fakelua::Number(64) }).Printed() == "error Test.lua:7: not enough memory");
        g.failAt = 0;
        CHECK(SelfOf("scripted-a.dll") == 0 && !g_jump);

        // Values: a table in a table read and pushed again; the caller's taint seen.
        Value inner = fakelua::NewTable(), outer = fakelua::NewTable();
        fakelua::Set(inner, fakelua::String("k"), fakelua::Boolean(true));
        fakelua::Set(outer, fakelua::Number(1), fakelua::String("one"));
        fakelua::Set(outer, fakelua::String("in"), inner);
        CHECK(Call("TA_Echo", { outer }).Printed() == fakelua::Print(outer) + ",true");
        g_taint = "SomeAddon";
        const Outcome tainted = Call("TA_Echo", { fakelua::Number(4) });
        CHECK(tainted.results.size() == 2 && !tainted.results[1].boolean);
        g_taint = nullptr;

        // An event: its arguments pushed by the extension; a script error in the push raises nothing.
        CHECK(Call("TA_Signal", { fakelua::Number(2) }).Printed() == "0.0" && g_signals.size() == 1 && g_signals[0] == "TEST_EVENT_A(1.0,2.0)");
        CHECK(Call("TA_Signal", { fakelua::Number(-1) }).Printed() != "0.0" && g_signals.size() == 1);
        CHECK(Logged("interface: event TEST_EVENT_A is not raised, 'scripted-a' raised a script error in its arguments: Test.lua:7: no arguments"));
        // A script error while the event's name is pushed, outside any script function: from a frame, then during
        // a load notice under an addon's taint. It comes back as a status; nothing is raised, and the stack, the
        // taint and the current owner are as before. Then the same event goes through.
        {
            const HMODULE module = GetModuleHandleA("scripted-a.dll");
            const auto    arm    = reinterpret_cast<void (*)(int)>(GetProcAddress(module, "Test_Arm"));
            const auto    last   = reinterpret_cast<int (*)(void)>(GetProcAddress(module, "Test_LastSignal"));
            CHECK(arm && last);
            const std::vector<const char*> glue = { "SHOW", "HIDE", "UPDATE" };
            for (int moment = 1; arm && last && moment <= 2; ++moment)
            {
                const char* const taint = moment == 2 ? "SomeAddon" : nullptr;
                for (int pass = 0; pass < 2; ++pass)
                {
                    const size_t signals = g_signals.size();
                    arm(moment);
                    g_taint = taint;
                    if (pass == 0) g.failAt = g.allocations + 1;
                    if (moment == 1) g_frame();
                    else BuildInterface(1, glue, "Interface\\GlueXML\\GlueXML.toc");
                    g.failAt = 0;
                    CHECK(last() == (pass == 0 ? WXL_E_INVALID_ARGUMENT : WXL_OK) && g_signals.size() == signals + static_cast<size_t>(pass));
                    CHECK(!g_jump && g_taint == taint && g.stack.empty() && g.base == 0 && SelfOf("scripted-a.dll") == 0);
                    g_taint = nullptr;
                }
            }
            CHECK(Count("interface: event TEST_EVENT_A is not raised, a script error was raised while it was pushed: Test.lua:7: not enough memory") == 1);
        }
        CHECK(g.stack.empty());

        // A file: read whole, refused above the limit, absent, empty.
        CHECK(Call("TA_ReadFile", { fakelua::String("Data\\note.txt"), fakelua::Number(64) }).Printed() == "0.0,'hello'");
        CHECK(Call("TA_ReadFile", { fakelua::String("Data\\large.txt"), fakelua::Number(64) }).Printed() == fakelua::Print(fakelua::Number(WXL_E_DENIED)) + ",''");
        CHECK(Call("TA_ReadFile", { fakelua::String("Data\\none.txt"), fakelua::Number(64) }).Printed() == fakelua::Print(fakelua::Number(WXL_E_NOT_FOUND)) + ",''");
        CHECK(Call("TA_ReadFile", { fakelua::String("Data\\empty.txt"), fakelua::Number(64) }).Printed() == "0.0,''");
        // Every read asked for the copy the client would open, and nothing of the client was called from inside one.
        CHECK(!g_readFlags.empty() && g_calledBack == 0);
        for (const uint32_t flags : g_readFlags) CHECK(flags == 0);

        // A message received by the one that took its opcode, and sent back; one nobody took is left to the client.
        g_connected = true;
        CHECK(Receive(0x700, "ping") == 1 && Logged("scripted-a: message 0x700: ping"));
        CHECK(g_sent.size() == 1 && g_sent[0].opcode == 0x710 && g_sent[0].body == "ping");
        CHECK(Receive(0x7FF, "nobody") == 0 && Receive(0x10, "stock") == 0);
        // The longest message goes, one byte more is refused as a bad argument, not as a lost connection.
        g_sent.clear();
        CHECK(Receive(0x700, "limit") == 1 && g_sent.size() == 1 && g_sent[0].body.size() == 0x7FFB);
        CHECK(Logged("scripted-a: limit: " + std::to_string(WXL_OK) + ", one more: " + std::to_string(WXL_E_INVALID_ARGUMENT)));

        // A character asked for: both extensions send first. Not connected: both are called, nothing goes.
        g_sent.clear();
        g_create();
        CHECK(g_sent.size() == 2 && g_sent[0].opcode == 0x7F0 && g_sent[0].body == "A" && g_sent[1].opcode == 0x7F0 && g_sent[1].body == "B");
        g_connected = false;
        g_create();
        CHECK(g_sent.size() == 2 && Logged("scripted-b: a character is asked for: sent " + std::to_string(WXL_E_NOT_FOUND)));
        g_connected = true;

        // The frames: OnUpdate. Two were told above, for the event raised from a frame.
        g_frame();
        g_frame();
        CHECK(Logged("scripted-a: tick 1, dt ok") && Logged("scripted-b: tick 2, dt ok") && Count("wxl-test-current: tick") == 8);

        // A fault in a script function: a script error, that extension alone disabled, the owner and the stack as before.
        {
            const size_t  stack = g.stack.size();
            const Outcome out   = Call("TB_Crash");
            CHECK(out.raised && out.error == "Test.lua:7: TB_Crash: its extension faulted and is disabled");
            CHECK(Logged("extensions: 'scripted-b' is disabled: an access violation writing 0x00000000 at 0x") && Logged("(scripted-b.dll+0x"));
            CHECK(Logged(" in TB_Crash; taken back:"));
            CHECK(SelfOf("scripted-a.dll") == 0 && g.stack.size() == stack && !g_jump);
            CHECK(Call("TB_Add", { fakelua::Number(1), fakelua::Number(1) }).Printed() == "error Test.lua:7: TB_Add: its extension is disabled");
            CHECK(Receive(0x701, "ping") == 0); // its opcode was taken back
            g_sent.clear();
            g_create(); // and it is told of no character any more
            CHECK(g_sent.size() == 1 && g_sent[0].body == "A");
            int wrong = 0;
            for (int i = 0; i < 1000; ++i)
                if (Call("TA_Fail", { fakelua::String("after") }).Printed() != "error Test.lua:7: after" || SelfOf("scripted-a.dll") != 0) ++wrong;
            CHECK(wrong == 0);
            CHECK(Call("TA_Add", { fakelua::Number(20), fakelua::Number(22) }).Printed() == "42.0");
        }

        // The game interface: a context built again. The functions are the client's to write again; the events get
        // other indexes; the script of the load runs; a function registered now is there, and one registered twice
        // is one function.
        const size_t functions = g_functions.size();
        BuildInterface(2, { "A", "B", "C", "D", "E" }, "Interface\\FrameXML\\FrameXML.toc");
        CHECK(g_events.size() == 7 && g_events[5] == "TEST_EVENT_A");
        // The script of /wxl runs after the load.
        CHECK(g_executed.size() == 2 && g_executed[0] == "scripted-a|-- before the game interface, A" &&
              g_executed[1].rfind("WarcraftXL /wxl|", 0) == 0);
        CHECK(Call("TA_Signal", { fakelua::Number(1) }).Printed() == "0.0" && g_signals.back() == "TEST_EVENT_A(1.0)");
        CHECK(Call("TA_Late").raised);
        CHECK(Call("TA_Register").Printed() == "true" && Call("TA_Late").Printed() == "'late'");
        CHECK(Call("TA_Register").Printed() == "true" && g_functions.size() == functions + 1);
        BuildInterface(2, { "A", "B", "C", "D", "E" }, "Interface\\FrameXML\\FrameXML.toc"); // a reload
        CHECK(Call("TA_Late").Printed() == "'late'" && g_executed.size() == 4);

        // A handler that faults: the message counts as handled, the next one goes to the client.
        CHECK(Receive(0x700, "crash") == 1 && Logged("'scripted-a' is disabled: an access violation") && Logged(" in a message handler"));
        CHECK(Receive(0x700, "ping") == 0);

        // The log lines of the client's extension tables: two threads at once, a table that is only an address.
        if (g_log)
        {
            const auto* table = reinterpret_cast<const ext_api*>(static_cast<uintptr_t>(0x10));
            std::thread one([&] { for (int i = 0; i < 500; ++i) g_log(table, "one", 0, "a line of the first thread"); });
            std::thread two([&] { for (int i = 0; i < 500; ++i) g_log(nullptr, "two", 1, "a line of the second thread"); });
            one.join();
            two.join();
            CHECK(Count("one: a line of the first thread\n") + Count("one: a line of the first thread\r\n") == 500);
            CHECK(Count("two: a line of the second thread") == 500);
        }

        // The closing stage: the extensions unloaded once, the last loaded first, while the tables still answer. Then
        // the tables are gone: nothing of them is called again, a registered function answers nothing.
        CHECK(GetModuleHandleA("scripted-a.dll") && GetModuleHandleA("early.dll"));
        g_stage(3);
        CHECK(Logged("extensions: 4 unloaded") && !GetModuleHandleA("scripted-a.dll") && !GetModuleHandleA("scripted-b.dll") &&
              !GetModuleHandleA("early.dll") && !GetModuleHandleA("middle.dll"));
        CHECK(Count("extensions: 'wxl-test-current' ends; it held nothing to take back") == 2);
        // Both were disabled by their faults: refused to the end.
        CHECK(Logged("scripted-b: unloading: read 10, ") && Logged("scripted-a: unloading: read 10, "));
        CHECK(!g_eventNames && !g_load && !g_receive && !g_create && g_frame && g_stage);
        PoisonTables();
        const Outcome late = Call("TA_Add", { fakelua::Number(1), fakelua::Number(1) });
        CHECK(!late.raised && late.results.empty());
        g_frame();
        if (g_log) g_log(nullptr, "late", 0, "a line after the tables were closed");
        CHECK(Logged("late: a line after the tables were closed"));
        CHECK(g_trapped == 0 && g_wrongUses == 0 && g_refusedTables == 0);
        g_stage(3);
        g_stop();
        CHECK(Count("unloaded, the last loaded first") == 1 && Logged("wxl-core stopped"));
        CHECK(!g_frame && !g_stage && !g_log && !g_call && g_trapped == 0 && g_opened == 1 && g_closed == 1 &&
              g_closedInside == 0 && g_wrongSlots == 0);
        g_stop(); // twice: nothing
        g_stopped = true;
        CHECK(Call("TA_Add").Printed() == "error the extension host has stopped");
        CHECK(FreeLibrary(g_dll));
    }

    // ---- the world ----

    Times Enters(const char* name, uint32_t map) { return Count(std::string(name) + ": world enter, map " + std::to_string(map)); }
    Times Enters(const char* name) { return Count(std::string(name) + ": world enter, map "); }
    Times Leaves(const char* name, uint32_t map) { return Count(std::string(name) + ": world leave, map " + std::to_string(map) + ", read 0, hello"); }
    Times Leaves(const char* name) { return Count(std::string(name) + ": world leave, map "); }
    void   FaultInWorld(const char* module, int event)
    {
        const auto arm = reinterpret_cast<void (*)(int)>(GetProcAddress(GetModuleHandleA(module), "Test_FaultInWorld"));
        CHECK(arm);
        if (arm) arm(event);
    }

    void StartInWorld(uint32_t map)
    {
        g_archive["Data\\note.txt"] = "hello";
        StageScripted("scripted-a");
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        Frame();
        WorldEnter(map);
        Frame();
        Frame({ kOtherPlayer, kSelf });
        CHECK(Enters("scripted-a", map) == 1 && Enters("scripted-a") == 1 && Leaves("scripted-a") == 0);
    }

    void World()
    {
        g_archive["Data\\note.txt"] = "hello";
        StageScripted("scripted-a");
        StageScripted("scripted-b");
        StageScripted("scripted-c");
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        CHECK(g_opened == 1 && g_table.open && g_table.watches.size() == 1 && g_callGuards == 1);
        CHECK(!Logged("host: OnWorldEnter and OnWorldLeave are not raised"));
        Frame();
        Frame();

        // A login. The world is told frames before the player of this client is complete in it; another player and a
        // creature come first. OnWorldEnter waits for the player itself, and is raised once.
        WorldEnter(0);
        Frame();
        Frame();
        Frame({ kCreature });
        Frame({ kOtherPlayer });
        CHECK(g_table.inWorld && Enters("scripted-a") == 0 && Enters("scripted-c") == 0);
        Frame({ kSelf });
        CHECK(Enters("scripted-a", 0) == 1 && Enters("scripted-b", 0) == 1 && Enters("scripted-c", 0) == 1);
        Frame();
        Frame({ kCreature + 1 });
        // The player goes and comes back inside the same world, as others do: nothing.
        Leave({ kOtherPlayer });
        Leave({ kSelf });
        Frame();
        Frame({ kSelf, kOtherPlayer });
        Leave({ kSelf });
        Frame({ kSelf });
        CHECK(Enters("scripted-a") == 1 && Leaves("scripted-a") == 0 && Leaves("scripted-c") == 0);

        // A map change: the leave of the first map while the services answer, then the second world, entered when
        // the player is in it.
        WorldLeave();
        CHECK(Leaves("scripted-a", 0) == 1 && Leaves("scripted-b", 0) == 1 && Leaves("scripted-a") == 1 && Enters("scripted-a") == 1);
        WorldEnter(571);
        Frame();
        Frame({ kOtherPlayer });
        CHECK(Enters("scripted-a") == 1);
        Frame({ kSelf });
        CHECK(Enters("scripted-a", 571) == 1 && Enters("scripted-a") == 2 && Leaves("scripted-a") == 1);

        // A logout, then frames at the character selection.
        WorldLeave();
        WorldLeave();
        Frame();
        CHECK(Leaves("scripted-a", 571) == 1 && Leaves("scripted-a") == 2 && Enters("scripted-a") == 2);

        // A world left before the player came: no enter, and no leave without one.
        WorldEnter(1);
        Frame();
        Frame({ kOtherPlayer });
        WorldLeave();
        Frame();
        CHECK(Enters("scripted-a") == 2 && Leaves("scripted-a") == 2);

        // A second login, the player complete in the first frame of the world.
        WorldEnter(1);
        Frame({ kSelf });
        CHECK(Enters("scripted-a", 1) == 1 && Enters("scripted-a") == 3 && Enters("scripted-c") == 3);
        WorldLeave();
        CHECK(Leaves("scripted-a", 1) == 1 && Leaves("scripted-a") == 3 && Leaves("scripted-c") == 3);

        // A handler that faults in OnWorldEnter: that extension alone is disabled, the others are told, and its
        // leave does not come. One that faults in OnWorldLeave: the same, and the next world is told as before.
        FaultInWorld("scripted-a.dll", 1);
        WorldEnter(530);
        Frame({ kSelf });
        CHECK(Logged("extensions: 'scripted-a' is disabled: an access violation") && Logged(" in OnWorldEnter; taken back:"));
        CHECK(Enters("scripted-a", 530) == 1 && Enters("scripted-b", 530) == 1 && Enters("scripted-c", 530) == 1);
        FaultInWorld("scripted-b.dll", 2);
        WorldLeave();
        CHECK(Logged("extensions: 'scripted-b' is disabled: an access violation") && Logged(" in OnWorldLeave; taken back:"));
        CHECK(Leaves("scripted-a") == 3 && Leaves("scripted-b", 530) == 1 && Leaves("scripted-c", 530) == 1);
        CHECK(g_table.open && SelfOf("scripted-c.dll") == 0);
        WorldEnter(37);
        Frame();
        Frame({ kSelf });
        WorldLeave();
        CHECK(Enters("scripted-c", 37) == 1 && Leaves("scripted-c", 37) == 1 && Enters("scripted-c") == 5 && Leaves("scripted-c") == 5);
        CHECK(Enters("scripted-a") == 4 && Enters("scripted-b") == 4 && Leaves("scripted-b") == 4);

        // The client closes after a normal leave: no leave more. The table is closed outside its callbacks.
        g_stage(3);
        CHECK(Logged("extensions: 3 unloaded") && Leaves("scripted-c") == 5 && !g_table.open && g_closed == 1);
        WorldLeave();
        g_stop();
        CHECK(Leaves("scripted-c") == 5 && g_closedInside == 0 && g_setupInside == 0 && g_wrongSlots == 0 &&
              g_callGuards == 1 && !g_call && g_opened == 1);
        CHECK(FreeLibrary(g_dll));
    }

    /// The client closes from inside the world. `stage`: the closing stage is told, else the stop comes alone.
    void WorldClosing(bool stage)
    {
        StartInWorld(571);
        // One leave, with the map entered, before the extension is unloaded and while the services answer it.
        if (stage) g_stage(3);
        else g_stop();
        CHECK(Leaves("scripted-a", 571) == 1 && Leaves("scripted-a") == 1 && !GetModuleHandleA("scripted-a.dll"));
        CHECK(LoggedInOrder("scripted-a: world leave, map 571, read 0, hello", "scripted-a: unloading: read 0, hello"));
        CHECK(LoggedInOrder("scripted-a: world leave, map 571", "unloaded, the last loaded first"));
        CHECK(!g_table.open && g_closed == 1 && g_closedInside == 0);
        PoisonTables();
        // The client's own leave of the world comes after it, then another world would: nothing more is raised, even
        // by a client that still calls the watch of the closed table.
        WorldLeave();
        WorldEnter(1);
        Frame({ kSelf });
        WorldLeave();
        if (g_lastWatch)
        {
            const uint64_t self = kSelf;
            const ext_life enter = { sizeof(ext_life), 2, 1, 1, &self, nullptr, g_table.api };
            const ext_life leave = { sizeof(ext_life), 4, 0, 1, nullptr, nullptr, g_table.api };
            g_lastWatch(&enter);
            g_lastWatch(&leave);
        }
        if (stage) g_stop();
        g_stop();
        CHECK(Enters("scripted-a") == 1 && Leaves("scripted-a") == 1 && Count("unloaded, the last loaded first") == 1);
        CHECK(g_trapped == 0 && g_wrongSlots == 0 && g_setupInside == 0 && g_closed == 1 && Logged("wxl-core stopped"));
        CHECK(FreeLibrary(g_dll));
    }

    /// The world leave of the client comes first, in the same frame as the closing stage.
    void WorldLeftThenClosing()
    {
        StartInWorld(571);
        WorldLeave();
        CHECK(Leaves("scripted-a", 571) == 1);
        g_stage(3);
        WorldLeave();
        g_stop();
        CHECK(Enters("scripted-a") == 1 && Leaves("scripted-a") == 1 && g_closed == 1 && g_closedInside == 0 && g_wrongSlots == 0);
        CHECK(FreeLibrary(g_dll));
    }

    // ---- refused ----

    void Refused()
    {
        StageScripted("scripted-a");
        ext_host_api other = g_api;
        other.abi          = 2;
        CHECK(g_start(&other) == 0);
        ext_host_api shorter = g_api;
        shorter.struct_size  = static_cast<uint32_t>(offsetof(ext_host_api, get));
        CHECK(g_start(&shorter) == 0);
        CHECK(g_start(nullptr) == 0);
        // Nothing was asked of the client, nothing loaded, no file opened, no thread left: the DLL goes at once.
        CHECK(g_setCalls == 0 && g_opened == 0 && !g_stage && !g_frame && !g_log);
        CHECK(!GetModuleHandleA("scripted-a.dll") && GetFileAttributesA("Logs\\wxl-core64.log") == INVALID_FILE_ATTRIBUTES);
        g_stop(); // a stop that no start came before
        CHECK(FreeLibrary(g_dll) && !GetModuleHandleA("WarcraftXL64.dll"));
        // A longer table of the same abi is taken.
        g_dll   = LoadLibraryA("WarcraftXL64.dll");
        g_start = reinterpret_cast<int32_t (*)(const ext_host_api*)>(GetProcAddress(g_dll, "ext_host_start"));
        g_stop  = reinterpret_cast<void (*)(void)>(GetProcAddress(g_dll, "ext_host_stop"));
        struct Longer
        {
            ext_host_api api;
            void*        more[2];
        } longer{ g_api, {} };
        longer.api.struct_size = sizeof longer;
        CHECK(g_start && g_start(&longer.api) == 1 && g_stage);
        g_stop();
    }

    // ---- missing ----

    void MissingTable()
    {
        g_noTables = true; // and its `open` answers null: one line, the rest as before
        g_lacks = "net";
        g_archive["Data\\note.txt"] = "hello";
        StageScripted("scripted-a");
        StageEntities("entities-a");
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        CHECK(Count("host: wxl.net is not published: the client lacks the \"net\" table") == 1 && !Logged("host: wxl.lua "));
        CHECK(Logged("scripted-a: no wxl.net") && !Logged("scripted-a: no wxl.lua") && Logged("scripted-a: loaded"));
        CHECK(!g_receive && !g_create);
        CHECK(g_opened == 2 && Count("host: OnWorldEnter and OnWorldLeave are not raised: the client gave no table of "
                                     "its world of entities") == 1);
        // An extension that asks for its table gets none, and is told why once.
        CHECK(Count("ecs: 'entities-a' gets no table of entities: the client opened none under that name") == 1);
        CHECK(Logged("entities-a: no table: status 6, again 6, pointers null"));
        BuildInterface(1, { "SHOW" }, "Interface\\GlueXML\\GlueXML.toc");
        CHECK(Call("TA_Add", { fakelua::Number(2), fakelua::Number(3) }).Printed() == "5.0");
        CHECK(Call("TA_Signal", { fakelua::Number(0) }).Printed() == "0.0" && g_signals.size() == 1);
        g_frame();
        // The client gives up without telling that it closes: the stop unloads, once, while the tables answer.
        CHECK(GetModuleHandleA("scripted-a.dll") != nullptr);
        g_stop();
        CHECK(Count("unloaded, the last loaded first") == 1 && !GetModuleHandleA("scripted-a.dll"));
        // It ran to its end: the services answered it, then what it had not given back was taken.
        CHECK(Logged("scripted-a: unloading: read 0, hello") && Logged("extensions: 'scripted-a' ends; taken back: 3 subscriptions, "));
        // The set it registered went with it; the one made of its declared settings is the core's.
        CHECK(Logged("lua: settings set \"ta\" registered (5 key(s))") && Logged(", 1 settings sets"));
        CHECK(!g_eventNames && !g_load && !g_frame && !g_stage && !g_log);
        PoisonTables();
        g_stop();
        CHECK(g_trapped == 0 && FreeLibrary(g_dll));
    }

    // ---- a client of before ----

    void Older()
    {
        // Its "interface" and "files" tables carry version 1, and it gives them whatever the version asked for.
        g_older             = true;
        g_interface.version = 1;
        g_files.version     = 1;
        g_archive["Data\\note.txt"] = "hello";
        StageScripted("scripted-a");
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        CHECK(Count("host: wxl.interface is not published") == 1 && Count("host: wxl.files is not published") == 1 &&
              Count("host: wxl.lua is not published") == 1 && !Logged("host: wxl.net "));
        CHECK(Logged("scripted-a: no wxl.interface") && Logged("scripted-a: no wxl.files") && Logged("scripted-a: no wxl.lua") &&
              !Logged("scripted-a: no wxl.net") && Logged("scripted-a: loaded"));
        // Nothing of the two tables was called: no function registered, no callback given, no file read.
        CHECK(g_functions.empty() && !g_eventNames && !g_load && g_readFlags.empty() && g_receive);
        g_frame();
        g_stage(3);
        g_stop();
        CHECK(!GetModuleHandleA("scripted-a.dll") && FreeLibrary(g_dll));
    }

    // ---- script functions, widgets and kept functions ----

    void StageScripts(const char* name)
    {
        Stage(name, g_built + "\\wxl-test-scripts\\wxl-test-scripts.dll", ManifestOf(g_built + "\\wxl-test-scripts\\wxl.json"));
    }
    Value N(double n) { return fakelua::Number(n); }
    Value S(const std::string& text);

    const char* g_ranAs  = nullptr; ///< the taint a kept function ran under
    int         g_ranFns = 0;
    std::string g_ranWith;
    Value Noting(const char* taint = nullptr, bool raises = false)
    {
        return FunctionValue(
            [raises](const std::vector<Value>& args) {
                ++g_ranFns;
                g_ranAs = g_taint;
                g_ranWith.clear();
                for (const Value& v : args) g_ranWith += (g_ranWith.empty() ? "" : ",") + fakelua::Print(v);
                return !raises;
            },
            taint);
    }

    /// The taint of a value and of all a table of it holds: "clean", one addon's name, or "mixed".
    std::string TaintOf(const Value& v)
    {
        std::string own = v.taint ? v.taint : "clean";
        if (v.type == 5)
            for (const auto& pair : v.table->pairs)
                if (TaintOf(pair.first) != own || TaintOf(pair.second) != own) return "mixed";
        return own;
    }
    std::string RunningAs() { return g_taint ? g_taint : "clean"; }
    Value       WrittenBy(const char* taint, Value v)
    {
        v.taint = taint;
        return v;
    }

    /// Tables as values of wxl.script, on any client that serves it.
    void Tables()
    {
        const std::string nested = "{'name'='" + std::string("a\0b", 3) + "','in'={1.0=4.0,2.0=8.0,'deep'={'x'=true,},},}";
        const std::string whole  = nested + ",5.0,{},{1.0=2.0,2.0='two',}";
        CHECK(Call("TS_Tables").Printed() == whole && g_taint == nullptr);
        {
            const Outcome one = Call("TS_Tables"), two = Call("TS_Tables");
            CHECK(one.results.size() == 4 && two.results.size() == 4 && one.results[0].table != two.results[0].table);
            CHECK(TaintOf(one.results[0]) == "clean");
        }
        // Called by an addon's code: the table is the addon's, with all it holds.
        g_taint = "Asking";
        {
            const Outcome made = Call("TS_Tables");
            CHECK(made.results.size() == 4 && TaintOf(made.results[0]) == "Asking" && TaintOf(made.results[2]) == "Asking" &&
                  TaintOf(made.results[3]) == "Asking" && RunningAs() == "Asking");
        }
        g_taint = nullptr;
        // A list that is refused is nil, the values after it keep their place, and the log says it once.
        CHECK(Call("TS_RefusedList").Printed() == "1.0,nil,3.0" && Call("TS_RefusedList").Printed() == "1.0,nil,3.0");
        CHECK(Count("script: TS_RefusedList gave a table whose list is refused") == 1);
        CHECK(Call("TS_OpenTable").Printed() == "1.0,nil,3.0");
        {
            const Outcome wide = Call("TS_Wide", { N(2000), N(2) });
            CHECK(wide.results.size() == 2 && wide.results[1].type == 5 && wide.results[1].table->pairs.size() == 2000 &&
                  wide.results[0].table != wide.results[1].table);
        }
        // Each allocation of the push finds no memory in turn: nil in the table's place or the call's error, never a
        // part of a table, never a value of another place.
        {
            g.raise = &RaiseMemory;
            int  nils = 0, errors = 0, wrong = 0;
            long failAt = 1;
            for (;; ++failAt)
            {
                g.allocations      = 0;
                g.failAt           = failAt;
                const Outcome made = Call("TS_Tables");
                const bool    none = g.allocations < failAt;
                g.failAt           = 0;
                if (none) break;
                if (made.raised) ++errors;
                else if (made.results.size() == 4 && made.results[1].number == 5 && made.Printed() != whole)
                {
                    ++nils;
                    for (const size_t at : { 0, 2, 3 })
                        if (made.results[at].type != 0 && fakelua::Print(made.results[at]) != (at == 0 ? nested : at == 2 ? "{}" : "{1.0=2.0,2.0='two',}"))
                            ++wrong;
                }
                else
                    ++wrong;
                if (!g.stack.empty() || g.base || g_jump) ++wrong;
            }
            CHECK(failAt > 10 && nils > 10 && errors == 0 && wrong == 0);
        }
        // A finalizer of a collection step, at each allocation of the push, calls another added function that answers
        // tables too: each call gets its own.
        {
            static int runs, wrong, before;
            runs = wrong = 0;
            void (*const finalizer)() = [] {
                if (before--) return;
                g.onAllocate       = nullptr;
                const Outcome made = Call("TS_Wide", { N(3), N(2) });
                if (made.Printed() != "{1.0=0.0,2.0=1.0,3.0=2.0,},{1.0=0.0,2.0=1.0,3.0=2.0,}") ++wrong;
                ++runs;
            };
            for (int i = 0; i < 20; ++i)
            {
                before       = i % 10;
                g.onAllocate = finalizer;
                if (Call("TS_Tables").Printed() != whole) ++wrong;
            }
            g.onAllocate = nullptr;
            CHECK(runs == 20 && wrong == 0);
        }
        CHECK(Call("TS_Alive").Printed() == "0.0" && g.stack.empty() && g.base == 0 && !g_jump);
    }

    /// Tables given to a kept function, by a call and before the arguments passed on.
    void TablesTo()
    {
        static std::vector<std::string> told, taints;
        told.clear();
        taints.clear();
        const auto hearing = [](const char* taint) {
            return FunctionValue(
                [](const std::vector<Value>& args) {
                    std::string text;
                    for (const Value& v : args) text += (text.empty() ? "" : ",") + fakelua::Print(v);
                    told.push_back(text);
                    taints.push_back(args.empty() ? "" : TaintOf(args[0]));
                    return true;
                },
                taint);
        };
        const std::string nested = "{'name'='" + std::string("a\0b", 3) + "','in'={1.0=4.0,2.0=8.0,'deep'={'x'=true,},},}";
        CHECK(Call("TS_Hear", { hearing(nullptr) }).Printed() == "true,true,true");
        CHECK(Call("TS_TableTo", { S("more"), N(7) }).Printed() == "true,true" && told.size() == 2 && told[0] == nested + ",5.0" &&
              told[1] == nested + ",'more',7.0");
        CHECK(taints.size() == 2 && taints[0] == "clean" && taints[1] == "clean" && g_taint == nullptr);
        CHECK(Call("TS_Hear", { hearing("Addon") }).Printed() == "true,true,true");
        CHECK(Call("TS_TableTo").Printed() == "true,true" && taints.size() == 4 && taints[2] == "Addon" && taints[3] == "Addon" &&
              g_taint == nullptr);
        CHECK(Call("TS_Alive").Printed() == "0.0" && g.stack.empty() && g.base == 0 && !g_jump);
    }

    /// The text of a global, and what reading it does to the script that called.
    void Texts()
    {
        g_globals["OURS"]         = S("there");
        g_globals["EMPTY"]        = S("");
        g_globals["LONG"]         = S(std::string(300, 'x') + std::string("\0y", 2));
        g_globals["NUMBER"]       = N(3);
        g_globals["TABLE"]        = fakelua::NewTable();
        g_globals["THEIRS"]       = WrittenBy("Addon", S(","));
        g_globals["OTHERS"]       = WrittenBy("Other", S(";"));
        g_globals["THEIR_NUMBER"] = WrittenBy("Addon", N(3));
        const auto text = [](const char* name) { return Call("TS_Text", { S(name) }).Printed(); };
        CHECK(text("OURS") == "{1.0='there',2.0='',},true,true,true" && g_taint == nullptr);
        CHECK(text("EMPTY") == "{1.0='',2.0='',},true,true,true" && text("NOBODY") == "{1.0='-',2.0='',},true,true,true" &&
              text("NUMBER") == "{1.0='-',2.0='',},true,true,true" && text("TABLE") == "{1.0='-',2.0='',},true,true,true");
        CHECK(text("LONG") == "{1.0='" + *g_globals["LONG"].text + "',2.0='',},true,true,true" && g_taint == nullptr);

        // One an addon wrote, read by a function the client's own code called: that code goes on as the addon's, and
        // what the function answered is the addon's.
        {
            const Outcome read = Call("TS_Text", { S("THEIRS") });
            CHECK(RunningAs() == "Addon" && read.results.size() == 4 && read.results[0].table->pairs.size() == 2 &&
                  *read.results[0].table->pairs[0].second.text == "," && !read.results[1].boolean && !read.results[2].boolean);
            for (const Value& v : read.results) CHECK(TaintOf(v) == "Addon");
            g_taint = nullptr;
        }
        // Its type changes nothing to it.
        CHECK(!Call("TS_Text", { S("THEIR_NUMBER") }).raised && RunningAs() == "Addon");
        g_taint = nullptr;
        // Two addons' globals, a clean one first: the script goes on tainted.
        CHECK(!Call("TS_Text", { S("OURS"), S("THEIRS") }).raised && RunningAs() == "Addon");
        g_taint = nullptr;
        CHECK(!Call("TS_Text", { S("THEIRS"), S("OTHERS") }).raised && g_taint != nullptr);
        g_taint = nullptr;
        // Called by an addon's code, which keeps its own taint whatever the global is.
        g_taint = "Asking";
        CHECK(!Call("TS_Text", { S("OURS") }).raised && RunningAs() == "Asking");
        CHECK(!Call("TS_Text", { S("THEIRS") }).raised && RunningAs() == "Asking");
        CHECK(Call("TS_TextFail").raised && RunningAs() == "Asking");
        g_taint = nullptr;
        // An error after the read: the script that called gets it as the addon's code.
        CHECK(Call("TS_TextFail").Printed() == "error Test.lua:7: after ," && RunningAs() == "Addon");
        g_taint = nullptr;
        // The function called between two reads runs as the addon's, and so does what is called after it.
        CHECK(!Call("TS_Text", { S("THEIRS"), S(""), Noting() }).raised && g_ranAs && std::string(g_ranAs) == "Addon" && RunningAs() == "Addon");
        g_taint = nullptr;
        // An added function called from inside another one's kept function: each script goes on with its own.
        {
            const char* inside = "?";
            CHECK(!Call("TS_Text", { S("OURS"), S(""), FunctionValue([&inside](const std::vector<Value>&) {
                                         Call("TS_Text", { S("THEIRS") });
                                         inside = g_taint;
                                         return true;
                                     }) }).raised);
            CHECK(inside && std::string(inside) == "Addon" && g_taint == nullptr);
        }
        // Written anew by the client's own code during the call: the taint of what was read stays all the same.
        CHECK(!Call("TS_Text", { S("THEIRS"), S(""), FunctionValue([](const std::vector<Value>&) {
                                     g_globals["THEIRS"] = WrittenBy(nullptr, S("clean"));
                                     return true;
                                 }) }).raised && RunningAs() == "Addon");
        g_taint             = nullptr;
        g_globals["THEIRS"] = WrittenBy("Addon", S(","));
        // No memory for the name: no text.
        g_globalReads = 0;
        g_failGlobal  = 1;
        CHECK(text("OURS") == "{1.0='-',2.0='',},true,true,true");
        g_failGlobal = 0;
        // The text is asked of the client at each call.
        g_globals["OURS"] = S("again");
        CHECK(text("OURS") == "{1.0='again',2.0='',},true,true,true");
        CHECK(Call("TS_Alive").Printed() == "0.0" && g.stack.empty() && g.base == 0 && !g_jump && g_wrongUses == 0);
    }

    /// What reading a value an addon wrote, in a table of the client's own code, does to the script that called: with
    /// `told`, a client whose protected call leaves the taint; else one from before, which puts it back as found.
    void Fields(bool told)
    {
        const std::string left = told ? "Addon" : "clean";
        Value             deep = fakelua::NewTable(), field = fakelua::NewTable(), key = fakelua::NewTable(), clean = fakelua::NewTable();
        fakelua::Set(deep, S("theirs"), WrittenBy("Addon", N(3)));
        fakelua::Set(field, S("ours"), N(1));
        fakelua::Set(field, S("in"), deep);
        fakelua::Set(key, WrittenBy("Addon", S("theirs")), N(1));
        fakelua::Set(clean, S("ours"), N(1));
        const auto read = [](const Value& v, bool fail = false) { return Call("TS_Read", { v, fakelua::Boolean(fail) }); };
        for (const Value* const v : { &field, &key })
        {
            // By a result: the function runs as the addon's from the read on, and so does the script after it.
            const Outcome made = read(*v);
            CHECK(made.results.size() == 2 && made.results[0].number == v->table->pairs.size() && !made.results[1].boolean && TaintOf(made.results[0]) == "Addon");
            CHECK(RunningAs() == left);
            g_taint = nullptr;
            // By an error.
            CHECK(read(*v, true).Printed() == "error Test.lua:7: after the read" && RunningAs() == left);
            g_taint = nullptr;
            // Code that was an addon's already keeps its own.
            g_taint = "Asking";
            CHECK(!read(*v).raised && RunningAs() == "Asking" && read(*v, true).raised && RunningAs() == "Asking");
            g_taint = nullptr;
        }
        // Nothing of an addon's: nothing changes.
        CHECK(read(clean).results.size() == 2 && g_taint == nullptr && read(clean, true).raised && g_taint == nullptr);
        // Read inside a kept function: that function goes on as the addon's, and its caller as before.
        if (g_lua.struct_size > 200)
        {
            std::string inside;
            CHECK(!Call("TS_Text", { S(""), S(""), FunctionValue([&](const std::vector<Value>&) {
                                         read(field);
                                         inside = RunningAs();
                                         return true;
                                     }) }).raised);
            CHECK(inside == left && g_taint == nullptr);
        }
        CHECK(Call("TS_Alive").Printed() == "0.0" && g.stack.empty() && g.base == 0 && !g_jump && g_wrongUses == 0);
    }

    void Scripts(bool older)
    {
        if (older)
        {
            // A client of before: its "lua" table ends before keep_function, and it has no "widgets".
            g_lua.struct_size = 176;
            g_noWidgets       = true;
            g_noObjects       = true;
        }
        StageScripts("wxl-test-scripts");
        StageScripted("scripted-a");
        Stage("wxl-script", g_built + "\\wxl-script\\wxl-script.dll", ManifestOf(g_built + "\\wxl-script\\wxl.json"));
        g_archive["Data\\note.txt"] = "hello";
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        // A client without "objects" takes no function in a table: the four of TS are refused by the core, with one line.
        CHECK(!Logged("host: wxl.script is not published") &&
              Logged(older ? "wxl-test-scripts: loaded: 632 functions added" : "wxl-test-scripts: loaded: 636 functions added"));
        CHECK(Count("script: this client takes no function in a table") == (older ? 1u : 0u) &&
              Count("script: this client has no script objects") == (older ? 1u : 0u));
        CHECK(Logged("wxl-script: #1 start: five functions and one type added"));
        BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc");

        // 600 functions, each in the script context; one replaced; wxl.lua's own beside them.
        CHECK(Call("TS_Many0", { N(4) }).Printed() == "8.0" && Call("TS_Many599", { N(5) }).Printed() == "10.0");
        CHECK(Call("TS_Many7", { N(4) }).Printed() == "'replaced'");
        CHECK(Call("TA_Add", { N(2), N(3) }).Printed() == "5.0");

        // The longest name of a function, and one character more: in a table where the client takes one. wxl.lua keeps
        // the 63 characters of its header.
        {
            const std::string longest = older ? std::string(127, 'n') : "C_Long." + std::string(120, 'n'), longer = longest + "n";
            CHECK(Call("TS_Take", { S(longest) }).Printed() == "true" && Call(longest.c_str()).Printed() == "'script'");
            CHECK(Call("TS_Take", { S(longer) }).Printed() == "false" && Call(longer.c_str()).raised);
            CHECK(Call("TS_TakeLua", { S(std::string(63, 'L')) }).Printed() == "true" && Call(std::string(63, 'L').c_str()).Printed() == "'lua'");
            CHECK(Call("TS_TakeLua", { S(std::string(64, 'L')) }).Printed() == "false" && Call(std::string(64, 'L').c_str()).raised);
            BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc");
            CHECK(Call(longest.c_str()).Printed() == "'script'");
        }

        // Fail with an object alive: its destructor ran before the error was raised, with the place of the script.
        CHECK(Call("TS_Fail").Printed() == "error Test.lua:7: refused with 1 object(s) alive");
        CHECK(Call("TS_Alive").Printed() == "0.0" && g.stack.empty() && g.base == 0 && !g_jump);

        // Wrong types read as empty.
        CHECK(Call("TS_Types", { S("3") }).Printed() == "1.0,4.0,0.0,false,'3',false,false,true");
        CHECK(Call("TS_Types", { N(3) }).Printed() == "1.0,3.0,3.0,false,'',false,false,true");
        CHECK(Call("TS_Types").Printed() == "0.0,-1.0,0.0,false,'',false,false,true");
        g_taint = "SomeAddon";
        {
            // Called by an addon's code: not secure, and what is pushed is the addon's.
            const Outcome called = Call("TS_Types", { fakelua::Boolean(true) });
            CHECK(called.results.size() == 8 && called.results[3].boolean && !called.results[7].boolean &&
                  called.results[7].taint && std::string(called.results[7].taint) == "SomeAddon");
        }
        CHECK(g_taint && std::string(g_taint) == "SomeAddon");
        g_taint = nullptr;

        const uint64_t parent = MakeWidget("Parent", "Frame");
        const uint64_t button = MakeWidget("Button1", "Button", parent);
        WidgetOf(button)->width = 120;
        if (older)
        {
            // Without the two additions the functions are served, a widget and a function read as none, one line each.
            CHECK(Call("TS_Widget", { WidgetOf(button)->object }).Printed() == "error Test.lua:7: a widget is expected");
            CHECK(Call("TS_Widget", { WidgetOf(button)->object }).raised);
            CHECK(Call("TS_Keep", { Noting() }).Printed() == "false" && Call("TS_Keep", { Noting() }).Printed() == "false");
            CHECK(Call("TS_Call").Printed() == "false,false" && Kept() == 0 && g_ranFns == 0);
            CHECK(Count("script: this client has no \"widgets\" table") == 1 && Count("script: this client keeps no script function") == 1);
        }
        else
        {
            // A widget read, kept, given back; then destroyed by the layout its rectangle asks for.
            CHECK(Call("TS_Widget", { fakelua::NewTable() }).raised && Call("TS_Widget", { N(double(button)) }).raised);
            CHECK(Call("TS_Widget", { WidgetOf(button)->object }).Printed() == "'Button1','Button',{},true,true,120.0,1.0,1.0,true");
            CHECK(Call("TS_Kept").Printed() == "{},true,'Button1','Button',true,true");
            WidgetOf(button)->layout = [button] { WidgetOf(button)->alive = false; };
            CHECK(Call("TS_Kept").Printed() == "nil,false,'','',false,false");
            // Another widget made afterwards is another one: the handle kept still answers nothing.
            const uint64_t next = MakeWidget("Button1", "Button", parent);
            CHECK(next != button && Call("TS_Kept").Printed() == "nil,false,'','',false,false");
            // A handle across a reload.
            CHECK(!Call("TS_Widget", { WidgetOf(next)->object }).raised && Call("TS_Kept").Printed().rfind("{},true", 0) == 0);
            BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc");
            CHECK(Call("TS_Kept").Printed() == "nil,false,'','',false,false");

            // An addon's function, called from clean code at a frame: it runs as the addon's, and the taint is back.
            CHECK(Call("TS_Keep", { Noting("Addon") }).Printed() == "true" && Kept() == 1);
            CHECK(Call("TS_AtFrame").Printed() == "");
            g_frame();
            CHECK(g_ranFns == 1 && g_ranAs && std::string(g_ranAs) == "Addon" && g_taint == nullptr && g_ranWith == "'frame'@Addon");
            CHECK(Logged("wxl-test-scripts: at a frame: the kept function returned, 0 object(s) alive"));
            // A clean function kept from clean code, called while an addon's taint is in place: that taint stays.
            CHECK(Call("TS_Keep", { Noting() }).Printed() == "true" && Kept() == 1 && g_dropsOfUnknown == 0);
            g_taint = "Other";
            CHECK(Call("TS_Call").results.size() == 2 && g_ranFns == 2 && g_ranAs && std::string(g_ranAs) == "Other");
            CHECK(g_taint && std::string(g_taint) == "Other" && g_ranWith == "1.0@Other,'two'@Other,nil@Other");
            g_taint = nullptr;
            // The same from clean code: it runs clean.
            CHECK(Call("TS_Call").Printed() == "true,true" && g_ranFns == 3 && g_ranAs == nullptr);
            // A clean function an addon hands over is the addon's.
            g_taint = "Handing";
            CHECK(Call("TS_Keep", { Noting() }).results.size() == 1);
            g_taint = nullptr;
            CHECK(Call("TS_Call").Printed() == "true,true" && g_ranAs && std::string(g_ranAs) == "Handing" && g_taint == nullptr);
            // One that raises: the error goes to the error handler, the answer is false, the taint is back.
            CHECK(Call("TS_Keep", { Noting("Addon", true) }).Printed() == "true");
            g_taint = "Other";
            {
                const Outcome called = Call("TS_Call");
                CHECK(called.results.size() == 2 && !called.results[0].boolean && called.results[1].boolean);
                CHECK(g_handled.size() == 1 && g_handled[0] == "Test.lua:7: the kept function raised");
            }
            CHECK(g_taint && std::string(g_taint) == "Other" && g_ranAs && std::string(g_ranAs) == "Addon");
            g_taint = nullptr;
            CHECK(Call("TS_Alive").Printed() == "0.0" && g.stack.empty() && g.base == 0 && !g_jump);
            // The caller's security set aside: a function kept clean runs clean from an addon's code, and what the addon
            // gave the extension reaches it as the client's own. The addon's taint is there again after it.
            {
                const std::string values = "'mine',5.0,nil,{'name'='" + std::string("a\0b", 3) + "','in'={1.0=4.0,2.0=8.0,'deep'={'x'=true,},},}";
                const auto        own = [&](const char* as) {
                    const char* const before = g_taint;
                    const int         ran    = g_ranFns;
                    const Outcome     called = Call("TS_Own", { WrittenBy(g_taint, S("mine")) });
                    return called.results.size() == 1 && called.results[0].boolean && g_ranFns == ran + 1 && g_ranWith == values &&
                           std::string(g_ranAs ? g_ranAs : "clean") == as && g_taint == before;
                };
                CHECK(Call("TS_Keep", { Noting() }).Printed() == "true");
                CHECK(own("clean"));
                g_taint = "Other";
                CHECK(own("clean") && own("clean"));
                g_taint = nullptr;
                // One the addon wrote, one it handed over, and one that raises.
                CHECK(Call("TS_Keep", { Noting("Addon") }).Printed() == "true");
                g_taint = "Other";
                CHECK(Call("TS_Own", { S("mine") }).results[0].boolean && std::string(g_ranAs) == "Addon" && std::string(g_taint) == "Other");
                CHECK(Call("TS_Keep", { Noting() }).results.size() == 1 && Call("TS_Own", { S("mine") }).results[0].boolean &&
                      std::string(g_ranAs) == "Other" && std::string(g_taint) == "Other");
                g_taint = nullptr;
                CHECK(Call("TS_Keep", { Noting(nullptr, true) }).Printed() == "true");
                g_taint             = "Other";
                const size_t handled = g_handled.size();
                CHECK(!Call("TS_Own", { S("mine") }).results[0].boolean && !g_ranAs && std::string(g_taint) == "Other" &&
                      g_handled.size() == handled + 1);
                g_taint = nullptr;
                // Inside one another: a plain call has the taint in place, one inside it has none, and each puts back its own.
                static std::string order;
                order.clear();
                CHECK(Call("TS_Keep", { FunctionValue([](const std::vector<Value>&) {
                                           static int depth = 0;
                                           const auto here  = [] { return std::string(g_taint ? g_taint : "clean"); };
                                           order += here() + ">";
                                           if (++depth < 4)
                                           {
                                               const char* const before = g_taint;
                                               g_taint = depth == 1 ? "Second" : before;
                                               Call(depth == 2 ? "TS_Call" : "TS_Own", { S("mine") });
                                               CHECK(g_taint == (depth == 1 ? "Second" : before) || depth != 1);
                                               g_taint = before;
                                           }
                                           order += here() + ";";
                                           return true;
                                       }) }).Printed() == "true");
                g_taint = "Other";
                CHECK(Call("TS_Own", { S("mine") }).results.size() == 1 && order == "clean>clean>clean>clean>clean;clean;clean;clean;" &&
                      std::string(g_taint) == "Other");
                // What the function reads of an addon makes it that addon's from there, and only it.
                CHECK((g_taint = nullptr, Call("TS_Keep", { FunctionValue([](const std::vector<Value>&) {
                                                  CHECK(!g_taint);
                                                  Tell(WrittenBy("Writer", N(1)));
                                                  g_ranAs = g_taint;
                                                  return true;
                                              }) }).Printed() == "true"));
                g_taint = "Other";
                CHECK(Call("TS_Own", { S("mine") }).results[0].boolean && std::string(g_ranAs) == "Writer" && std::string(g_taint) == "Other");
                g_taint = nullptr;
                CHECK(Call("TS_Alive").Printed() == "0.0" && g.stack.empty() && g.base == 0 && !g_jump);
            }
            // Called from outside any call of the core (a window procedure, a hook of the extension's own): the core
            // is the current owner there, and the function is called all the same.
            {
                const auto outside =
                    reinterpret_cast<int (*)(void)>(GetProcAddress(GetModuleHandleA("wxl-test-scripts.dll"), "Test_CallKept"));
                const int before = g_ranFns;
                CHECK(Call("TS_Keep", { Noting() }).Printed() == "true");
                CHECK(outside && outside() == 1 && g_ranFns == before + 1 && g_ranWith == "'outside'");
            }
            // Kept, dropped, called.
            const int ran = g_ranFns;
            CHECK(Call("TS_Drop").Printed() == "" && Kept() == 0);
            CHECK(Call("TS_Call").Printed() == "false,false" && g_ranFns == ran);
            // One that drops itself while it runs: it runs to its end, and the client is told the drop once, after.
            int selfRuns = 0;
            CHECK(Call("TS_Keep", { FunctionValue([&selfRuns](const std::vector<Value>&) {
                                       CHECK(Call("TS_Drop").Printed() == "");
                                       CHECK(Kept() == 1); // still the client's while it runs
                                       ++selfRuns;
                                       return true;
                                   }) }).Printed() == "true");
            CHECK(Call("TS_Call").Printed() == "true,false" && selfRuns == 1 && Kept() == 0 && g_dropsOfUnknown == 0);
            CHECK(Call("TS_Call").Printed() == "false,false" && selfRuns == 1);
            // ---- a value that can be called, the value kept compared, the arguments of a call passed on ----
            {
                static std::vector<Value> got;
                static int                heardRuns = 0;
                static const char*        heardAs   = nullptr;
                const auto hearing = [](const char* taint = nullptr, bool raises = false) {
                    return FunctionValue(
                        [raises](const std::vector<Value>& args) {
                            ++heardRuns;
                            heardAs = g_taint;
                            got     = args;
                            return !raises;
                        },
                        taint);
                };
                const Value one = hearing(), other = hearing();
                const Value box = CallableValue([](const std::vector<Value>& args) {
                    ++heardRuns;
                    got = args;
                    return true;
                });
                const Value twin = CallableValue([](const std::vector<Value>&) { return true; });
                // The same function, another closure of the same code, a table that cannot be called.
                CHECK(Call("TS_Hear", { one }).Printed() == "true,true,true");
                CHECK(Call("TS_Is", { one, other }).Printed() == "true,false,true" && Call("TS_Is", { other, one }).Printed() == "false,true,true");
                CHECK(Call("TS_Is", { fakelua::NewTable(), box }).Printed() == "false,false,true" && Call("TS_Is").Printed() == "false,false,true");
                // Compared by an addon's code: the same answer, and the addon's taint is as it was, no more, no less.
                g_taint = "Asking";
                CHECK(Call("TS_Is", { one, other }).results.size() == 3 && g_taint && std::string(g_taint) == "Asking");
                g_taint = nullptr;
                // A table that can be called is kept, and is itself only.
                CHECK(Call("TS_Hear", { fakelua::NewTable() }).Printed() == "false,false,true");
                CHECK(Call("TS_Hear", { box }).Printed() == "true,true,true");
                CHECK(Call("TS_Is", { box, twin }).Printed() == "true,false,true" && Call("TS_Is", { one, twin }).Printed() == "false,false,true");
                heardRuns = 0;
                CHECK(Call("TS_Tell", { S("word"), N(1) }).Printed() == "true,true,2.0" && heardRuns == 2 && got.size() == 2 &&
                      got[1].number == 1);
                // Its `__call` gone at the call: a script error as any other, to the error handler, and the answer is false.
                {
                    const size_t handled = g_handled.size();
                    g_gone.insert(box.function);
                    CHECK(Call("TS_Tell", { S("word") }).Printed() == "false,false,1.0" && g_handled.size() == handled + 2 &&
                          g_handled.back() == "Test.lua:7: attempt to call a table value");
                    g_gone.clear();
                }

                // 0, 1 and 20 arguments, nil in the middle and at the end, a table that arrives as the same table.
                CHECK(Call("TS_Hear", { one }).Printed() == "true,true,true");
                heardRuns = 0;
                CHECK(Call("TS_Tell", { S("word") }).Printed() == "true,true,1.0" && heardRuns == 2 && got.size() == 1 &&
                      *got[0].text == "again");
                const Value table = fakelua::NewTable();
                CHECK(Call("TS_Tell", { S("word"), N(1), fakelua::Nil(), table, fakelua::Nil() }).Printed() == "true,true,5.0");
                CHECK(got.size() == 5 && got[1].number == 1 && got[2].type == 0 && got[3].type == 5 && got[3].table == table.table &&
                      got[4].type == 0);
                {
                    std::vector<Value> many(21, N(4));
                    many[0] = S("word");
                    CHECK(Call("TS_Tell", many).Printed() == "true,true,21.0" && got.size() == 21 && got[20].number == 4);
                }
                CHECK(Logged("wxl-test-scripts: tell: true true, 21 then 21 argument(s), text 'word', is false, below one false"));

                // A value an addon made, in a call of the client's own code: the function runs as that addon's, the
                // caller is as before, and the copy of the clean value beside it stays clean.
                {
                    Value theirs = S("theirs");
                    theirs.taint = "Their";
                    CHECK(Call("TS_Tell", { S("word"), theirs, N(2) }).Printed() == "true,true,3.0");
                    CHECK(heardAs && std::string(heardAs) == "Their" && g_taint == nullptr && got.size() == 3 &&
                          got[1].taint && std::string(got[1].taint) == "Their" && got[2].taint == nullptr);
                    // One kept with a taint of its own runs under it whatever the arguments tell.
                    CHECK(Call("TS_Hear", { hearing("Addon") }).Printed() == "true,true,true");
                    CHECK(Call("TS_Tell", { S("word"), theirs }).Printed() == "true,true,2.0" && heardAs &&
                          std::string(heardAs) == "Addon" && g_taint == nullptr);
                }
                // One that raises: both calls answer false, each error goes to the error handler, the taint is back.
                {
                    const size_t handled = g_handled.size();
                    CHECK(Call("TS_Hear", { hearing(nullptr, true) }).Printed() == "true,true,true");
                    g_taint = "Other";
                    const Outcome told = Call("TS_Tell", { S("word"), N(1) });
                    CHECK(told.results.size() == 3 && !told.results[0].boolean && !told.results[1].boolean &&
                          g_handled.size() == handled + 2 && g_taint && std::string(g_taint) == "Other");
                    g_taint = nullptr;
                    CHECK(Call("TS_Alive").Printed() == "0.0" && g.stack.empty() && g.base == 0 && !g_jump);
                }
                // A function that ends the interface while it is told: the call then reads as one without arguments,
                // nothing more is passed on, and what the call answers is dropped.
                {
                    CHECK(Call("TS_Hear", { FunctionValue([](const std::vector<Value>&) {
                                               g_keptFns.clear();
                                               if (g_load) g_load(2, 0, "Interface\\FrameXML\\FrameXML.toc", nullptr);
                                               if (g_load) g_load(2, 1, "Interface\\FrameXML\\FrameXML.toc", nullptr);
                                               ++heardRuns;
                                               return true;
                                           }) }).Printed() == "true,true,true");
                    heardRuns = 0;
                    CHECK(Call("TS_Tell", { S("word"), N(1) }).Printed() == "" && heardRuns == 1);
                    CHECK(Logged("wxl-test-scripts: tell: true false, 2 then 0 argument(s), text '', is false, below one false"));
                    CHECK(Call("TS_Alive").Printed() == "0.0" && Call("TS_Tell", { S("word") }).Printed() == "false,false,1.0");
                }
            }

            // A call that is not the innermost one: it reads as a call without arguments, passes nothing on, what is
            // described on it is dropped, and it answers again once the nested function has returned.
            {
                int runs = 0;
                CHECK(Call("TS_Outer", { FunctionValue([&runs](const std::vector<Value>&) {
                                            ++runs;
                                            CHECK(Call("TS_Inner", { FunctionValue([&runs](const std::vector<Value>&) {
                                                                        runs += 100;
                                                                        return true;
                                                                    }),
                                                                    S("second") }).Printed() == "");
                                            return true;
                                        }),
                                        S("text"), N(1) }).Printed() == "3.0,0.0" && runs == 1);
            }
            // More values than the stack takes: the kept function is not called and the answer is 0, the call that
            // returned them raises. 300 pass.
            {
                static size_t seen = 0;
                const auto counting = [] {
                    return FunctionValue([](const std::vector<Value>& args) {
                        seen = args.size();
                        return true;
                    });
                };
                seen = 0;
                CHECK(Call("TS_Many", { N(300), N(0), counting() }).Printed() == "1.0" && seen == 300);
                CHECK(Call("TS_Many", { N(300), N(1), counting() }).Printed() == "1.0" && seen == 300);
                CHECK(Call("TS_Many", { N(300), N(2) }).results.size() == 300);
                seen = 0;
                CHECK(Call("TS_Many", { N(5000), N(0), counting() }).Printed() == "0.0" && seen == 0);
                CHECK(Call("TS_Many", { N(5000), N(1), counting() }).Printed() == "0.0" && seen == 0);
                CHECK(Call("TS_Many", { N(5000), N(2) }).Printed() ==
                      "error Test.lua:7: TS_Many: more values returned than the script stack takes");
                CHECK(Call("TS_Alive").Printed() == "0.0" && g.stack.empty() && g.base == 0 && !g_jump);
            }

            // After a reload a kept function is empty, and nothing of the state before is dropped at the client.
            CHECK(Call("TS_Keep", { Noting() }).Printed() == "true");
            BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc");
            const int before = g_ranFns;
            CHECK(Call("TS_Call").Printed() == "false,false" && g_ranFns == before);
            CHECK(Call("TS_Drop").Printed() == "" && g_dropsOfUnknown == 0);

            // The SDK's example.
            const uint64_t panel = MakeWidget("Panel", "Button");
            CHECK(Call("WxlScript_Describe", { WidgetOf(panel)->object }).Printed() == "'Panel','Button',0.0");
            CHECK(Call("WxlScript_Sum", { N(1), N(2), N(3) }).Printed() == "6.0");
            CHECK(Call("WxlScript_Sum", { N(1), S("two") }).Printed() == "error Test.lua:7: a number is expected at argument 2");
            CHECK(Call("WxlScript_Watch", { WidgetOf(panel)->object }).Printed() == "true");
            g_taint = "AnAddon";
            CHECK(Call("WxlScript_Later", { Noting() }).Printed() == "");
            g_taint = nullptr;
            g_frame();
            CHECK(g_ranAs && std::string(g_ranAs) == "AnAddon" && g_taint == nullptr);
            BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc");
            g_frame();
            CHECK(Logged("wxl-script: #7 later: the function was called and returned") &&
                  Logged("wxl-script: #8 watch: the widget is gone, its handle answers nothing") && !Logged("WRONG"));
        }

        // ---- objects ----
        if (!older)
        {
            const char* const usage = "error Test.lua:7: Usage: thing:Value()";
            Outcome           made  = Call("TS.New", { N(7) });
            CHECK(made.results.size() == 2 && made.results[0].type == 7 && made.results[0].function == made.results[1].function);
            const Value    first  = made.results[0];
            const uint64_t number = reinterpret_cast<uintptr_t>(first.function);
            // A method gets the object as argument 1; on a table, on nothing, on a number the extension is not entered.
            CHECK(Method("thing", "Value", { first, N(1) }).Printed() == "7.0,2.0");
            CHECK(Method("thing", "Value", { fakelua::NewTable() }).Printed() == usage && Method("thing", "Value", {}).Printed() == usage &&
                  Method("thing", "Value", { N(1) }).Printed() == usage);
            CHECK(Call("TS.Is", { first }).Printed() == "true,?,true" && Call("TS.Is", { N(1) }).Printed() == "false,?,true");
            // Held by the extension alone, then by a script alone: it survives the collections.
            CHECK(CollectObjects() == 0);
            StandOf(number)->scripts = 1;
            CHECK(Call("TS.Let").Printed() == "" && CollectObjects() == 0 && Method("thing", "Value", { first }).Printed() == "7.0,1.0");
            // Dropped by the script too: over at the collection, and the extension hears it once, from the frame.
            StandOf(number)->scripts = 0;
            CHECK(CollectObjects() == 1 && Call("TS.Ended").Printed() == "0.0" && Method("thing", "Value", { first }).Printed() == usage);
            g_frame();
            g_frame();
            CHECK(Call("TS.Ended").Printed() == "1.0");
            // The end of one object told in the middle of the creation of another.
            made                 = Call("TS.New", { N(1) });
            const uint64_t taken = reinterpret_cast<uintptr_t>(made.results[0].function);
            Call("TS.Let");
            g_endInCreate = taken;
            made          = Call("TS.New", { N(2) });
            CHECK(g_endsInCreate == 1 && made.results.size() == 2 && !ObjectAlive(taken));
            const Value second = made.results[0];
            CHECK(Method("thing", "Value", { second }).Printed() == "2.0,1.0" && Call("TS.Ended").Printed() == "1.0");
            g_frame();
            CHECK(Call("TS.Ended").Printed() == "2.0");
            // A method that lets go of its own object and fails with a destructor alive.
            CHECK(Method("thing", "Drop", { second }).Printed() == "error Test.lua:7: dropped" && Call("TS_Alive").Printed() == "0.0");
            CHECK(CollectObjects() == 1);
            g_frame();
            CHECK(Call("TS.Ended").Printed() == "3.0");
            // A new script state with an object held: it is over, given back as nil, and heard from the next frame.
            made = Call("TS.New", { N(3) });
            BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc");
            CHECK(Call("TS.Is", { made.results[0] }).Printed() == "false,nil,false" && Call("TS.Ended").Printed() == "3.0");
            g_frame();
            CHECK(Call("TS.Ended").Printed() == "4.0" && g.stack.empty() && !g_jump);
            // The longest name of a type, whole in the message, and one character more.
            const std::string longest(127, 't');
            made = Call("TS_Type", { S(longest) });
            CHECK(made.results.size() == 1 && made.results[0].type == 7 && Method(longest, "Count", { made.results[0], N(1) }).Printed() == "2.0");
            CHECK(Method(longest, "Count", { N(1) }).Printed() == "error Test.lua:7: Usage: " + longest + ":Count()");
            CHECK(Call("TS_Type", { S(longest + "t") }).Printed() == "false" && CollectObjects() == 1);
            g_frame();
        }

        Tables();
        if (!older)
        {
            TablesTo();
            Texts();
        }
        Fields(!older);
        // The same through a function of wxl.lua, whose read is in a protected call too.
        {
            Value table = fakelua::NewTable();
            fakelua::Set(table, S("theirs"), WrittenBy("Addon", N(3)));
            const Outcome echo = Call("TA_Echo", { table });
            CHECK(echo.results.size() == 2 && !echo.results[1].boolean && RunningAs() == (older ? "clean" : "Addon"));
            g_taint = nullptr;
        }

        // One name given to wxl.script, then to wxl.lua, then to wxl.script again: the last one answers, in the context
        // in place and in the next one.
        CHECK(Call("TS_Take", { S("TS_Both") }).Printed() == "true" && Call("TS_Both").Printed() == "'script'");
        CHECK(Call("TS_TakeLua", { S("TS_Both") }).Printed() == "true" && Call("TS_Both").Printed() == "'lua'");
        BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc");
        CHECK(Call("TS_Both").Printed() == "'lua'");
        CHECK(Call("TS_Take", { S("TS_Both") }).Printed() == "true" && Call("TS_Both").Printed() == "'script'");
        BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc");
        CHECK(Call("TS_Both").Printed() == "'script'");

        // A script error raised by hand inside an added function: the script gets it, and the core finds the current
        // owner and the call's record as before, a thousand times over.
        {
            int wrong = 0;
            for (int i = 0; i < 1000; ++i)
                if (Call("TS_Raise").Printed() != "error Test.lua:7: raised by hand" || SelfOf("wxl-test-scripts.dll") != 0 ||
                    !g.stack.empty() || g_jump)
                    ++wrong;
            CHECK(wrong == 0);
            CHECK(Call("TS_Many0", { N(4) }).Printed() == "8.0" && Call("TS_Alive").Printed() == "0.0");
        }

        // A fault disables its extension alone: the script gets an error, the others answer. With kept functions, the
        // fault is a list of arguments that cannot be read: it is raised before the client is entered, the function is
        // not called, and no frame of the client is unwound.
        if (!older)
        {
            const int before = g_ranFns;
            CHECK(Call("TS_CallBad", { Noting() }).Printed() == "error Test.lua:7: TS_CallBad: its extension faulted and is disabled");
            CHECK(g_ranFns == before && Logged("'wxl-test-scripts' is disabled: an access violation reading 0x00000008"));
            CHECK(Call("TS_Fault").Printed() == "error Test.lua:7: TS_Fault: its extension is disabled");
        }
        else
            CHECK(Call("TS_Fault").Printed() == "error Test.lua:7: TS_Fault: its extension faulted and is disabled");
        CHECK(Call("TS_Many0", { N(1) }).Printed() == "error Test.lua:7: TS_Many0: its extension is disabled");
        CHECK(Call("TA_Add", { N(2), N(3) }).Printed() == "5.0" && Call("WxlScript_Sum", { N(2) }).Printed() == "2.0");
        CHECK(g.stack.empty() && g.base == 0 && !g_jump && g_taint == nullptr && g_wrongUses == 0);
        g_frame();
        g_stage(3);
        g_stop();
        CHECK(g_dropsOfUnknown == 0 && g_trapped == 0 && FreeLibrary(g_dll));
    }

    /// A C++ exception nothing catches, out of each thing the C++ names of the SDK give the core: the extension it left
    /// is disabled, the script gets an error, the process and the other extensions go on.
    void ScriptsThrow()
    {
        for (const char* name : { "throws-a", "throws-b", "throws-c", "throws-d", "throws-e", "throws-f" })
            Stage(name, g_built + "\\wxl-test-throwing\\wxl-test-throwing.dll", ManifestOf(g_built + "\\wxl-test-throwing\\wxl.json"));
        StageScripts("wxl-test-scripts");
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc");
        const std::string place = "error Test.lua:7: ";
        const auto        runs  = [](char letter) { return Call((std::string("T") + letter + "_One").c_str()).Printed(); };
        // The one that threw is disabled, for that reason; the others answer; nothing is left behind.
        const auto gone = [&](char letter, const std::string& where) {
            const std::string name = std::string("T") + letter + "_One", dll = std::string("throws-") + char(letter - 'A' + 'a');
            CHECK(runs(letter) == place + name + ": its extension is disabled");
            CHECK(Count("'wxl-test-throwing' is disabled: a C++ exception nothing caught") == uint32_t(letter - 'A' + 1) &&
                  Count(" in " + where + "; taken back") == 1);
            const auto left = reinterpret_cast<int (*)()>(GetProcAddress(GetModuleHandleA((dll + ".dll").c_str()), "Test_Alive"));
            CHECK(left && left() == 0);
            for (char other = static_cast<char>(letter + 1); other <= 'F'; ++other) CHECK(runs(other) == "1.0");
            CHECK(Call("TS_Many0", { N(4) }).Printed() == "8.0" && g.stack.empty() && g.base == 0 && !g_jump && g_taint == nullptr);
        };
        // Raised by hand, a script error leaves by a jump over the same frames, and nothing is disabled.
        for (int i = 0; i < 100; ++i) CHECK(Call("TA_Raise").Printed() == place + "raised by hand" && !g_jump);
        CHECK(runs('A') == "1.0" && !Logged("is disabled"));

        CHECK(Call("TA_Throw").Printed() == place + "TA_Throw: its extension faulted and is disabled");
        gone('A', "TA_Throw");
        CHECK(Call("TA_Throw").Printed() == place + "TA_Throw: its extension is disabled");

        const Outcome method = Call("TB_New", { N(1) });
        CHECK(method.results.size() == 1 && Method("TB_bomb", "Throw", { method.results[0] }).Printed() ==
                                                place + "TB_bomb:Throw: its extension faulted and is disabled");
        gone('B', "TB_bomb:Throw");

        CHECK(Call("TC_New", { N(-1) }).Printed() == place + "TC_New: its extension faulted and is disabled");
        gone('C', "TC_New");

        // The end of an object: from the frame, with a second one due after it.
        CHECK(Call("TD_New", { N(1), fakelua::Boolean(true) }).results.size() == 1 && Call("TD_New", { N(1) }).results.size() == 1);
        CollectObjects();
        CHECK(runs('D') == "1.0");
        g_frame();
        gone('D', "TD_bomb");
        g_frame();

        // The push of an event from inside a function: the event is not raised, and the function goes on to its return.
        CHECK(Call("TE_Event").Printed() == "false" && g_signals.empty());
        gone('E', "WXL_PushArguments");

        CHECK(Call("TF_AtLoad").Printed() == "");
        BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc");
        gone('F', "WXL_InterfaceLoadFn");
        g_frame();
        g_stage(3);
        g_stop();
        CHECK(g_trapped == 0 && g_wrongUses == 0 && FreeLibrary(g_dll));
    }

    /// A client whose "lua" table has the three functions of before and not the two that came after: nothing is kept,
    /// and the service says at start that nothing is compared or passed on.
    void ScriptsShort()
    {
        g_lua.struct_size = 200;
        StageScripts("wxl-test-scripts");
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        CHECK(!Logged("host: wxl.script is not published") && Logged("wxl-test-scripts: loaded: 636 functions added"));
        BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc");
        g_ranFns = 0;
        CHECK(Call("TS_Hear", { Noting() }).Printed() == "false,false,false" && Call("TS_Keep", { Noting() }).Printed() == "false" &&
              Call("TS_Own", { S("mine") }).Printed() == "false" && Call("TS_CanOwn").Printed() == "false");
        CHECK(Call("TS_Tell", { S("word"), N(1) }).Printed() == "false,false,2.0" && Call("TS_Call").Printed() == "false,false");
        CHECK(Kept() == 0 && g_ranFns == 0 && Count("script: this client keeps no script function") == 1);
        CHECK(Call("TS_Many0", { N(4) }).Printed() == "8.0");
    }

    /// A client whose "lua" table ends before get_global: tables are values, functions are kept, and no text is read.
    void ScriptsWithoutGlobals()
    {
        g_lua.struct_size = 216;
        StageScripts("wxl-test-scripts");
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        CHECK(!Logged("host: wxl.script is not published") && Logged("wxl-test-scripts: loaded: 636 functions added"));
        BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc");
        Tables();
        TablesTo();
        g_globals["OURS"]   = S("there");
        g_globals["THEIRS"] = WrittenBy("Addon", S(","));
        CHECK(Call("TS_Text", { S("OURS"), S("THEIRS") }).Printed() == "{1.0='-',2.0='-',},true,true,true");
        CHECK(g_globalReads == 0 && g_taint == nullptr && g_wrongUses == 0);
        Fields(false);
        CHECK(Call("TS_Tell", { S("word") }).Printed() == "true,true,1.0");
        g_frame();
        g_stage(3);
        g_stop();
        CHECK(g_dropsOfUnknown == 0 && g_trapped == 0 && FreeLibrary(g_dll));
    }

    // ---- the settings ----

    Value S(const std::string& text) { return fakelua::String(text); }
    std::string Ask(const char* function, const std::vector<Value>& args = {}) { return Call(function, args).Printed(); }

    void Settings()
    {
        StageScripted("scripted-a");
        StageScripted("scripted-b");
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        CHECK(Logged("lua: WXL_Settings_Get registered by 'core'") && Logged("lua: WXL_Command registered by 'core'"));

        // /wxl: its script runs after each load of the game interface, a reload included, and not for the glue screens.
        const std::vector<const char*> names = { "SHOW" };
        BuildInterface(1, names, "Interface\\GlueXML\\GlueXML.toc");
        CHECK(g_executed.empty());
        BuildInterface(2, names, "Interface\\FrameXML\\FrameXML.toc");
        CHECK(g_executed.size() == 3 && g_executed[2].rfind("WarcraftXL /wxl|if SlashCmdList then SLASH_WXL1 = '/wxl'", 0) == 0);
        BuildInterface(2, names, "Interface\\FrameXML\\FrameXML.toc");
        CHECK(g_executed.size() == 6 && g_executed[5] == g_executed[2]);

        // The sets, in registration order: each extension's declared settings under its name, then its own.
        CHECK(Ask("WXL_Settings_List") == "{1.0='scripted-a',2.0='ta',3.0='scripted-b',4.0='tb',}");
        CHECK(Ask("WXL_Settings_List", { fakelua::Number(1), S("ta") }) == Ask("WXL_Settings_List"));

        // Get, Set, GetAll, ApplyPreset, Save, IsAvailable of an extension's own set.
        CHECK(Ask("WXL_Settings_Get", { S("ta"), S("flag") }) == "false" && Ask("WXL_Settings_Get", { S("ta"), S("scale") }) == "1.0" &&
              Ask("WXL_Settings_Get", { S("ta"), S("label") }) == "'plain'");
        CHECK(Ask("WXL_Settings_Set", { S("ta"), S("flag"), fakelua::Boolean(true) }) == "true" &&
              Ask("WXL_Settings_Set", { S("ta"), S("scale"), fakelua::Number(1.5) }) == "true" &&
              Ask("WXL_Settings_Set", { S("ta"), S("label"), S("bold") }) == "true");
        // A key the set does not know is left out, and a null one skipped.
        CHECK(Ask("WXL_Settings_GetAll", { S("ta") }) == "{'flag'=true,'scale'=1.5,'label'='bold',}");
        CHECK(Ask("WXL_Settings_ApplyPreset", { S("ta"), S("high") }) == "true" && Ask("WXL_Settings_ApplyPreset", { S("ta"), S("low") }) == "false" &&
              Ask("WXL_Settings_Get", { S("ta"), S("scale") }) == "2.0");
        CHECK(Ask("WXL_Settings_Save", { S("ta") }) == "true" && Ask("WXL_Settings_Get", { S("ta"), S("saved") }) == "1.0");
        CHECK(Ask("WXL_Settings_IsAvailable", { S("ta") }) == "true" &&
              Ask("WXL_Settings_Set", { S("ta"), S("available"), fakelua::Boolean(false) }) == "true" &&
              Ask("WXL_Settings_IsAvailable", { S("ta") }) == "false" &&
              Ask("WXL_Settings_Set", { S("ta"), S("available"), fakelua::Boolean(true) }) == "true");
        // A callback runs as the extension that registered the set, and the core is back after it.
        CHECK(Ask("WXL_Settings_Get", { S("ta"), S("self") }) == Ask("TA_Self") && Ask("WXL_Settings_Get", { S("tb"), S("self") }) == Ask("TB_Self") &&
              Ask("TA_Self") != Ask("TB_Self") && SelfOf("scripted-a.dll") == 0);

        // Arguments that are not what a function takes: nil or false, never a script error.
        const Value table = fakelua::NewTable();
        CHECK(Ask("WXL_Settings_Get") == "nil" && Ask("WXL_Settings_Get", { S("ta") }) == "nil" &&
              Ask("WXL_Settings_Get", { S("none"), S("flag") }) == "nil" && Ask("WXL_Settings_Get", { S("ta"), S("none") }) == "nil" &&
              Ask("WXL_Settings_Get", { fakelua::Number(1), S("flag") }) == "nil" && Ask("WXL_Settings_Get", { S("ta"), fakelua::Number(1) }) == "nil" &&
              Ask("WXL_Settings_Get", { S("ta"), table }) == "nil");
        CHECK(Ask("WXL_Settings_Set") == "false" && Ask("WXL_Settings_Set", { S("ta"), S("flag") }) == "false" &&
              Ask("WXL_Settings_Set", { S("none"), S("flag"), fakelua::Boolean(true) }) == "false" &&
              Ask("WXL_Settings_Set", { S("ta"), fakelua::Number(1), fakelua::Boolean(true) }) == "false" &&
              Ask("WXL_Settings_Set", { S("ta"), S("flag"), table }) == "false" && Ask("WXL_Settings_Set", { S("ta"), S("flag"), fakelua::Nil() }) == "false" &&
              Ask("WXL_Settings_Set", { S("ta"), S("flag"), fakelua::Number(1) }) == "false" && // the set refuses the type
              Ask("WXL_Settings_Set", { S("ta"), S("none"), fakelua::Boolean(true) }) == "false");
        CHECK(Ask("WXL_Settings_GetAll") == "nil" && Ask("WXL_Settings_GetAll", { S("none") }) == "nil" && Ask("WXL_Settings_GetAll", { table }) == "nil");
        CHECK(Ask("WXL_Settings_ApplyPreset") == "false" && Ask("WXL_Settings_ApplyPreset", { S("ta") }) == "false" &&
              Ask("WXL_Settings_ApplyPreset", { S("ta"), fakelua::Number(1) }) == "false" && Ask("WXL_Settings_ApplyPreset", { S("none"), S("high") }) == "false");
        CHECK(Ask("WXL_Settings_Save") == "false" && Ask("WXL_Settings_Save", { S("none") }) == "false" && Ask("WXL_Settings_Save", { fakelua::Boolean(true) }) == "false");
        CHECK(Ask("WXL_Settings_IsAvailable") == "false" && Ask("WXL_Settings_IsAvailable", { S("none") }) == "false");
        CHECK(Ask("WXL_Settings_Get", { S("ta"), S("flag") }) == "true" && g.conversions == 0);

        // The limits: a key and a preset are cut to 63 characters, a text to 127.
        CHECK(Ask("WXL_Settings_Set", { S("ta"), S(std::string(70, 'k')), S(std::string(200, 'x')) }) == "true" &&
              Ask("WXL_Settings_Get", { S("ta"), S("keyLength") }) == "63.0" && Ask("WXL_Settings_Get", { S("ta"), S("textLength") }) == "127.0");
        CHECK(Ask("WXL_Settings_Set", { S("ta"), S(std::string(63, 'k')), S(std::string(127, 'x')) }) == "true" &&
              Ask("WXL_Settings_Get", { S("ta"), S("keyLength") }) == "63.0" && Ask("WXL_Settings_Get", { S("ta"), S("textLength") }) == "127.0");
        CHECK(Ask("WXL_Settings_Set", { S("ta"), S(std::string(30, 'k')), S("") }) == "true" && Ask("WXL_Settings_Get", { S("ta"), S("keyLength") }) == "30.0");
        // The key of a Get is passed whole.
        CHECK(Ask("WXL_Settings_Get", { S("ta"), S(std::string(90, 'k')) }) == "nil" && Ask("WXL_Settings_Get", { S("ta"), S("keyLength") }) == "90.0");
        CHECK(Ask("WXL_Settings_Set", { S("ta"), S(std::string(30, 'k')), S("") }) == "true" &&
              Ask("WXL_Settings_ApplyPreset", { S("ta"), S(std::string(90, 'p')) }) == "false" && Ask("WXL_Settings_Get", { S("ta"), S("keyLength") }) == "63.0");
        // A text a set hands out is not cut.
        CHECK(Ask("WXL_Settings_Set", { S("ta"), S("label"), S(std::string(127, 'y')) }) == "true" &&
              Ask("WXL_Settings_Get", { S("ta"), S("label") }) == "'" + std::string(127, 'y') + "'");
        CHECK(Ask("WXL_Settings_Set", { S("ta"), S("label"), S("bold") }) == "true");

        // The declared settings, through their set and through /wxl; a value changed is kept in the .ini.
        const std::string ini = g_root + "\\Extensions\\scripted-a\\scripted-a.ini";
        CHECK(Ask("WXL_Settings_GetAll", { S("scripted-a") }) == "{'Greeting'='hi','Times'=1.0,'Enabled'=true,}");
        CHECK(ReadFile(ini).find("Greeting = hi") != std::string::npos);
        CHECK(Ask("WXL_Settings_Set", { S("scripted-a"), S("Greeting"), S("bonjour") }) == "true" &&
              Ask("WXL_Settings_Set", { S("scripted-a"), S("Enabled"), fakelua::Boolean(false) }) == "true" &&
              Ask("WXL_Settings_Set", { S("scripted-a"), S("Times"), S("many") }) == "false" &&
              Ask("WXL_Settings_Set", { S("scripted-a"), S("None"), fakelua::Number(1) }) == "false");
        CHECK(ReadFile(ini).find("Greeting = bonjour") != std::string::npos && ReadFile(ini).find("Enabled = false") != std::string::npos);
        CHECK(Ask("WXL_Settings_Get", { S("scripted-a"), S("Greeting") }) == "'bonjour'" && Ask("WXL_Settings_Get", { S("scripted-a"), S("Enabled") }) == "false");
        CHECK(Ask("WXL_Settings_IsAvailable", { S("scripted-a") }) == "true" && Ask("WXL_Settings_Save", { S("scripted-a") }) == "false" &&
              Ask("WXL_Settings_ApplyPreset", { S("scripted-a"), S("high") }) == "false");
        CHECK(Ask("WXL_Command", { S("set scripted-a.Times 5") }) == "'scripted-a.Times = 5'" && ReadFile(ini).find("Times = 5") != std::string::npos &&
              Ask("WXL_Settings_Get", { S("scripted-a"), S("Times") }) == "5.0");
        CHECK(Ask("WXL_Command", { S("get scripted-a") }) == "'scripted-a.Greeting = bonjour','scripted-a.Times = 5','scripted-a.Enabled = false'");
        const std::string listed = "'scripted-a: 3 setting(s); /wxl get scripted-a','scripted-b: 3 setting(s); /wxl get scripted-b'";
        CHECK(Ask("WXL_Command", { S("get") }) == listed);
        CHECK(Ask("WXL_Command") == Ask("WXL_Command", { S("") }) && Ask("WXL_Command", { table }) == Ask("WXL_Command") &&
              Ask("WXL_Command").rfind("'/wxl get [", 0) == 0);

        // A script error while an answer is pushed: the error goes to the script, the stack, the jump and the owner
        // are as before, and the same call then answers whole. Every push of each answer in turn.
        g.raise = &RaiseMemory;
        struct Case
        {
            const char*        function;
            std::vector<Value> args;
            std::string        answer;
        };
        const Case cases[] = { { "WXL_Command", { S("get") }, listed },
                               { "WXL_Command", { S("get scripted-a") }, Ask("WXL_Command", { S("get scripted-a") }) },
                               { "WXL_Settings_Get", { S("ta"), S("label") }, "'bold'" },
                               { "WXL_Settings_Get", { S("scripted-a"), S("Greeting") }, "'bonjour'" },
                               { "WXL_Settings_GetAll", { S("ta") }, "{'flag'=true,'scale'=2.0,'label'='bold',}" },
                               { "WXL_Settings_List", {}, Ask("WXL_Settings_List") } };
        for (const Case& one : cases)
        {
            int raised = 0, wrong = 0;
            for (long at = 1; at < 40; ++at)
            {
                g.failAt             = g.allocations + at;
                const Outcome failed = Call(one.function, one.args);
                const bool    spent  = g.allocations >= g.failAt;
                g.failAt             = 0;
                if (failed.raised != spent) ++wrong;
                if (failed.raised && failed.error != "Test.lua:7: not enough memory") ++wrong;
                if (!failed.raised && failed.Printed() != one.answer) ++wrong;
                if (g_jump || !g.stack.empty() || g.base != 0 || SelfOf("scripted-a.dll") != 0) ++wrong;
                if (Ask(one.function, one.args) != one.answer) ++wrong;
                if (failed.raised) ++raised;
                else break;
            }
            CHECK(wrong == 0 && raised >= 1);
        }

        // Sets that are not sets are refused; 32 at most, and one of a name already there is still replaced.
        CHECK(Ask("TA_Bad") == "0.0" && Ask("TB_Fill") == "28.0" && Ask("TA_Fill") == "0.0" && Ask("TB_Fill") == "28.0");
        const Outcome full = Call("WXL_Settings_List");
        CHECK(full.results.size() == 1 && full.results[0].type == 5 && full.results[0].table->pairs.size() == 32);
        // A set replaced by one of the same name: its place kept, the new callbacks, those it lacks answered false.
        CHECK(Ask("TA_Replace") == "true" && Call("WXL_Settings_List").Printed().rfind("{1.0='scripted-a',2.0='ta',3.0='scripted-b',4.0='tb',5.0='fill-B-0',", 0) == 0);
        CHECK(Ask("WXL_Settings_Get", { S("ta"), S("only") }) == "7.0" && Ask("WXL_Settings_Set", { S("ta"), S("flag"), fakelua::Boolean(true) }) == "false" &&
              Ask("WXL_Settings_ApplyPreset", { S("ta"), S("high") }) == "false" && Ask("WXL_Settings_Save", { S("ta") }) == "false" &&
              Ask("WXL_Settings_IsAvailable", { S("ta") }) == "true");

        // A set registered under the name of another owner's, an extension's and the core's: the new one answers, in
        // the same place, and the list is as long as before.
        const std::string declared = Ask("WXL_Settings_GetAll", { S("scripted-a") });
        CHECK(Ask("TB_Shadow", { S("ta") }) == "true" && Ask("TB_Shadow", { S("scripted-a") }) == "true" &&
              Ask("TB_Shadow", { S("ta") }) == "true");
        CHECK(Ask("WXL_Settings_Get", { S("scripted-a"), S("Times") }) == "9.0" && Ask("WXL_Settings_Get", { S("ta"), S("only") }) == "9.0" &&
              Call("WXL_Settings_List").Printed() == full.Printed());

        // A callback that faults: false, that extension alone disabled, its sets gone, nothing of it called again.
        // The set made of its declared settings is the core's and stays, as its lines of /wxl do. The sets it
        // had registered over another's are gone too, and the ones they replaced are back.
        {
            CHECK(Ask("WXL_Settings_Set", { S("tb"), S("crash"), fakelua::Boolean(true) }) == "false");
            CHECK(Logged("extensions: 'scripted-b' is disabled: an access violation writing 0x00000000 at 0x") &&
                  Logged(" in WXL_SettingsSet::Set; taken back:") && Logged(", 31 settings sets"));
            CHECK(Ask("WXL_Settings_GetAll", { S("scripted-a") }) == declared && Ask("WXL_Settings_Get", { S("ta"), S("only") }) == "7.0" &&
                  SelfOf("scripted-a.dll") == 0);
            CHECK(SelfOf("scripted-a.dll") == 0 && g.stack.empty() && !g_jump);
            CHECK(Ask("WXL_Settings_List") == "{1.0='scripted-a',2.0='ta',3.0='scripted-b',}");
            CHECK(Ask("WXL_Settings_Get", { S("tb"), S("flag") }) == "nil" && Ask("WXL_Settings_IsAvailable", { S("tb") }) == "false" &&
                  Ask("WXL_Settings_Set", { S("tb"), S("flag"), fakelua::Boolean(true) }) == "false" && Ask("WXL_Settings_GetAll", { S("tb") }) == "nil" &&
                  Ask("WXL_Settings_Save", { S("tb") }) == "false" && Ask("WXL_Settings_Get", { S("fill-B-3"), S("any") }) == "nil");
            CHECK(Ask("TB_Fill") == "error Test.lua:7: TB_Fill: its extension is disabled" && Count("is disabled: ") == 1);
            CHECK(Ask("WXL_Settings_Get", { S("scripted-b"), S("Times") }) == "1.0" &&
                  Ask("WXL_Settings_Set", { S("scripted-b"), S("Times"), fakelua::Number(2) }) == "true" &&
                  Ask("WXL_Command", { S("get scripted-b.Times") }).find("'scripted-b.Times = 2 (default 1") != std::string::npos && Ask("WXL_Command", { S("get") }) == listed);
            // The room it held is free again.
            CHECK(Ask("TA_Fill") == "29.0");
        }
        // A fault in the middle of GetAll: nil, and the rest of the set is not read.
        CHECK(Ask("WXL_Settings_GetAll", { S("ta") }) == "nil" && Logged("'scripted-a' is disabled: an access violation") &&
              Logged(" in WXL_SettingsSet::Get; taken back:") && Logged(", 30 settings sets"));
        CHECK(Ask("WXL_Settings_List") == "{1.0='scripted-a',2.0='scripted-b',}" && Ask("WXL_Settings_Get", { S("ta"), S("only") }) == "nil");
        CHECK(Ask("WXL_Settings_GetAll", { S("scripted-a") }) == "{'Greeting'='bonjour','Times'=5.0,'Enabled'=false,}");
        CHECK(SelfOf("scripted-a.dll") == 0 && g.stack.empty() && !g_jump && g.conversions == 0);

        g_stage(3);
        CHECK(Logged("extensions: 2 unloaded") && !GetModuleHandleA("scripted-a.dll") && !GetModuleHandleA("scripted-b.dll"));
        PoisonTables();
        const Outcome late = Call("WXL_Settings_List");
        CHECK(!late.raised && late.results.empty());
        g_stop();
        CHECK(g_trapped == 0 && g_wrongUses == 0 && FreeLibrary(g_dll));
    }

    // ---- the tables of entities of the extensions ----

    template <class Fn>
    Fn Export(const std::string& module, const char* name)
    {
        return reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleA((module + ".dll").c_str()), name));
    }
    void StageEntities(const std::string& name)
    {
        Stage(name, g_built + "\\wxl-test-entities\\wxl-test-entities.dll",
              ManifestOf(g_built + "\\wxl-test-entities\\wxl.json"));
    }
    WorldTable* TableNamed(const std::string& name)
    {
        for (WorldTable& t : g_slots)
            if (t.used && t.name == name) return &t;
        return nullptr;
    }
    uint32_t Told(const std::string& module, int what)
    {
        const auto count = Export<uint32_t (*)(int)>(module, "Test_Count");
        return count ? count(what) : 0xFFFFFFFF;
    }
    void FaultIn(const std::string& module, int what)
    {
        const auto arm = Export<void (*)(int)>(module, "Test_FaultIn");
        CHECK(arm);
        if (arm) arm(what);
    }
    /// The extension is disabled by a fault in a batch of its table, which is closed there, once, its DLL loaded.
    void CheckFaulted(const std::string& name)
    {
        WorldTable* t = TableNamed(name);
        const std::string log = Log(),
                          start = "extensions: '" + name + "' is disabled: an access violation writing 0x00000000";
        const size_t      at = log.find(start), end = log.find('\n', at == std::string::npos ? 0 : at);
        CHECK(Count(start) == 1);
        CHECK(at != std::string::npos &&
              log.substr(at, end - at).find(" in a callback of its table of entities; taken back: ") !=
                  std::string::npos &&
              log.substr(at, end - at).find("1 tables of entities") != std::string::npos);
        CHECK(t && !t->open && t->closes == 1 && t->closedInside && t->closedLoaded && t->faulted);
        CHECK(GetModuleHandleA((name + ".dll").c_str()) != nullptr);
    }
    int g_ran = 0;
    void Ran(void*) { ++g_ran; }

    /// `ending`: 0 the closing stage inside the world, 1 the stop alone inside the world, 2 the closing stage once the
    /// world was left.
    void Entities(int ending)
    {
        g_refuses = "entities-t";
        for (const char* name :
             { "entities-a", "entities-b", "entities-c", "entities-d", "entities-r", "entities-t", "EntitiesX" })
            StageEntities(name);
        Stage("wxl-ecs", g_built + "\\wxl-ecs\\wxl-ecs.dll", ManifestOf(g_built + "\\wxl-ecs\\wxl.json"));
        CHECK(g_start(&g_api) == 1);
        CHECK(g_callGuards == 1 && g_call);
        g_stage(1);
        g_stage(2);

        // One table each, the same at a second call; the DLL's own table first.
        WorldTable *a = TableNamed("entities-a"), *b = TableNamed("entities-b"), *c = TableNamed("entities-c"),
                   *d = TableNamed("entities-d"), *r = TableNamed("entities-r"), *example = TableNamed("wxl-ecs");
        CHECK(a && b && c && d && r && example && g_table.name == "wxl-core");
        if (!a || !b || !c || !d || !r || !example) return;
        for (const char* name : { "entities-a", "entities-b", "entities-c", "entities-d", "entities-r" })
        {
            CHECK(Count(std::string(name) + ": table of abi 1, 184 bytes, again the same") == 1);
            CHECK(Count(std::string(name) +
                        ": registered: component 1, guid 1, life 0, field 0, system 0, find_table null") == 1);
            CHECK(Count(std::string("ecs: a table of entities is open for '") + name + "'") == 1);
        }
        CHECK(Export<const void* (*)()>("entities-a", "Test_Table")() == &a->table);
        CHECK(Export<const void* (*)()>("entities-b", "Test_Table")() == &b->table && a != b);
        // The DLL's own, five test extensions, the example, and the two the client answered null for: one `open` each.
        CHECK(g_opened == 8 && g_closed == 1);
        // A name the client does not take is not asked for; one the client opens nothing for: the reason once, the same
        // answer at the second call.
        CHECK(Count("ecs: 'EntitiesX' gets no table of entities: the client takes a name of 1 to 31 characters") == 1);
        CHECK(Logged("EntitiesX: no table: status 7, again 7, pointers null") && !TableNamed("EntitiesX"));
        CHECK(Count("ecs: 'entities-t' gets no table of entities: the client opened none under that name") == 1);
        CHECK(Logged("entities-t: no table: status 6, again 6, pointers null") && !TableNamed("entities-t"));
        // A load that is refused: the table it opened is closed, once, and the extension gets no call.
        CHECK(Logged("extensions: 'entities-r' is disabled: it declined to initialise") && r->closes == 1 && !r->open &&
              !r->closedInside);
        CHECK(Logged("1 tables of entities"));
        // Asked by the core's own code, and from another thread: refused.
        CHECK(Export<int (*)()>("entities-a", "Test_Open")() == WXL_E_DENIED);
        CHECK(Export<int (*)()>("entities-a", "Test_OpenOnThread")() == WXL_E_DENIED);

        // A world: every table is told, each call as its extension's code.
        Frame();
        WorldEnter(530);
        Frame({ kCreature, kSelf, kOtherPlayer });
        CHECK(Told("entities-a", 1) == 2 && Told("entities-b", 1) == 2 && r->calls == 0);
        CHECK(Logged("entities-a: life 1, 0 entities, map 530, owner " +
                     std::to_string(Export<uint32_t (*)()>("entities-a", "Test_Owner")())));
        CHECK(Logged("entities-b: life 2, 3 entities, map 530, owner " +
                     std::to_string(Export<uint32_t (*)()>("entities-b", "Test_Owner")())));
        CHECK(Export<uint32_t (*)()>("entities-a", "Test_Owner")() !=
              Export<uint32_t (*)()>("entities-b", "Test_Owner")());
        CHECK(Told("entities-a", 3) == 1 && Told("entities-b", 3) == 1);
        SetFieldOf(kCreature, 24, 900);
        SetFieldOf(kSelf, 24, 1200);
        SetFieldOf(kSelf, 25, 7); // not watched
        Frame();
        CHECK(Told("entities-a", 2) == 1 && Logged("entities-a: field 24 of 600: 0 to 900") &&
              Logged("entities-b: field 24 of 500: 0 to 1200"));
        CHECK(!Logged("field 25 of"));
        SetFieldOf(kCreature, 24, 850);
        Frame({ kCreature + 1 });

        // A line through a table from another thread reaches the log under the table's name.
        CHECK(Export<int (*)(const char*)>("entities-a", "Test_LogOnThread")("a line from a thread") == 1);
        CHECK(Logged("entities-a: a line from a thread") && g_droppedLines == 0);

        // A fault in a life handler, in a field handler, in a system: that extension alone is disabled, its table
        // closed where it faulted, and the others are told the same batch and the next.
        const uint32_t livesB = Told("entities-b", 1), fieldsB = Told("entities-b", 2), runsB = Told("entities-b", 3);
        FaultIn("entities-a", 1);
        Leave({ kCreature + 1 });
        CheckFaulted("entities-a");
        CHECK(Told("entities-b", 1) == livesB + 1 && b->open && c->open && d->open && g_table.open);
        FaultIn("entities-c", 2);
        SetFieldOf(kCreature, 24, 800);
        Frame();
        CheckFaulted("entities-c");
        CHECK(Told("entities-b", 2) == fieldsB + 1 && Told("entities-d", 2) == Told("entities-b", 2));
        FaultIn("entities-d", 3);
        Frame();
        CheckFaulted("entities-d");
        CHECK(Told("entities-b", 3) == runsB + 2 && b->open && IsRunning(b->api) && !IsRunning(d->api));
        CHECK(!Logged("extensions: 'entities-b' is disabled") && !Logged("extensions: 'wxl-ecs' is disabled"));
        // Nothing more reaches a disabled one, whatever the client asks: its table is known and gets no call.
        const uint32_t livesA = Told("entities-a", 1), runsD = Told("entities-d", 3);
        Frame({ kCreature + 2 });
        Leave({ kCreature + 2 });
        g_ran = 0;
        CHECK(g_call(a->api, &Ran, nullptr) == 0 && g_call(d->api, &Ran, nullptr) == 0 && g_ran == 0);
        CHECK(g_call(b->api, &Ran, nullptr) == 1 && g_call(g_table.api, &Ran, nullptr) == 1 && g_ran == 2);
        CHECK(Told("entities-a", 1) == livesA && Told("entities-d", 3) == runsD && a->closes == 1 && d->closes == 1);
        // A line logged from a thread through a closed table is dropped.
        CHECK(Export<int (*)(const char*)>("entities-a", "Test_LogOnThread")("a late line") == 1);
        CHECK(g_droppedLines == 1 && !Logged("a late line"));
        // The world goes on for the host's own events and for the example.
        CHECK(Logged("wxl-ecs: #1 start: a component, a life handler, a field handler, a system"));
        CHECK(Logged("wxl-ecs: #2 world enter, map 530") &&
              Logged("the player of this client came, GUID f000000000001f4, health 0"));
        CHECK(Logged("health of f00000000000258: 0 to 900") && Logged("the system runs: 3 row(s) in its first batch"));

        if (ending == 2)
        {
            WorldLeave();
            CHECK(Logged("wxl-ecs: #") && Logged("world leave, map 530: 4 change(s) of health") &&
                  Logged("map 530: 2 player(s) came and went"));
            CHECK(Logged("map 530: 3 unit(s) came and went"));
        }
        // The end. Each extension stops while its table answers, then its table is closed, once, its DLL gone; the
        // host's own table is the last. The disabled ones were closed before and are not closed again.
        const int invokes = g_invokes;
        if (ending == 1) g_stop();
        else g_stage(3);
        CHECK(Logged("entities-b: stopping: the table answers") && !Logged("the table is closed"));
        CHECK(b->closes == 1 && !b->closedInside && !b->closedLoaded && example->closes == 1 && !example->closedLoaded);
        CHECK(a->closes == 1 && c->closes == 1 && d->closes == 1 && r->closes == 1 && g_table.closes == 1 &&
              g_closed == 7);
        CHECK(g_closeOrder.size() == 7 && g_closeOrder[4] == "wxl-ecs" && g_closeOrder[5] == "entities-b" &&
              g_closeOrder[6] == "wxl-core");
        CHECK(Logged(ending == 2 ? " stop, 0 line(s) marked wrong"
                                 : " stop inside a world (the client closes from it), 0 line(s) marked wrong"));
        CHECK(Logged("extensions: 'entities-b' ends; taken back: 1 tables of entities"));
        CHECK(!GetModuleHandleA("entities-b.dll") && !GetModuleHandleA("entities-a.dll") &&
              !GetModuleHandleA("wxl-ecs.dll"));
        // The leaves a client still tells reach no extension, and a call it would still ask for is not made.
        PoisonTables();
        WorldLeave();
        WorldEnter(1);
        Frame({ kSelf });
        WorldLeave();
        g_ran = 0;
        if (g_call) CHECK(g_call(b->api, &Ran, nullptr) == 0 && g_call(example->api, &Ran, nullptr) == 0 && g_ran == 0);
        if (ending != 1) g_stop();
        g_stop();
        CHECK(g_invokes == invokes && !g_call && g_closed == 7 && g_opened == 8 && g_trapped == 0 && g_wrongSlots == 0);
        CHECK(!Logged("WRONG") && Logged("wxl-core stopped"));
        CHECK(FreeLibrary(g_dll));
    }

    // ---- the storage ----

    void StageStored(const std::string& name)
    {
        Stage(name, g_built + "\\wxl-test-stored\\wxl-test-stored.dll", ManifestOf(g_built + "\\wxl-test-stored\\wxl.json"));
    }
    /// The whole line of the log that holds `text`; empty without one.
    std::string LineWith(const std::string& text)
    {
        const std::string log = Log();
        const size_t      at  = log.find(text);
        CHECK(at != std::string::npos || !logtext::Kept(text));
        if (at == std::string::npos) return {};
        const size_t from = log.rfind('\n', at), to = log.find('\n', at);
        return log.substr(from == std::string::npos ? 0 : from + 1, to - (from == std::string::npos ? 0 : from + 1));
    }
    /// Of a line this build does not have, nothing is missing.
    Found Has(const std::string& line, const std::string& text) { return { line.find(text) != std::string::npos, kVerbose || !line.empty() }; }

    struct Opening
    {
        std::string name, bytes;
        int         how = -1;
    };
    DWORD WINAPI OpenThread(void* context)
    {
        auto* o  = static_cast<Opening*>(context);
        o->bytes = Opened(o->name, &o->how);
        return 0;
    }
    /// The client opens each file on a thread of its own, all at once; false when one did not end in twenty seconds.
    bool OpenOnThreads(std::vector<Opening>& openings)
    {
        std::vector<HANDLE> threads;
        for (Opening& o : openings) threads.push_back(CreateThread(nullptr, 0, &OpenThread, &o, 0, nullptr));
        bool ended = true;
        for (const HANDLE thread : threads)
        {
            ended = thread && WaitForSingleObject(thread, 20000) == WAIT_OBJECT_0 && ended;
            if (thread) CloseHandle(thread);
        }
        return ended;
    }
    Opening OpenOnThread(const std::string& name)
    {
        std::vector<Opening> one{ Opening{ name, {}, -1 } };
        CHECK(OpenOnThreads(one));
        return one[0];
    }

    void Storage()
    {
        g_archive["Data\\note.txt"] = "hello";
        for (const char* letter : { "c", "e" })
            g_archive[std::string("Stored\\stored-") + letter + "\\fault-redirect.txt"] = "the archive's";
        g_archive["Stored\\stored-d\\fault-provider.txt"] = "the archive's";
        for (const char* name : { "stored-a", "stored-b", "stored-c", "stored-d", "stored-e", "stored-f", "stored-g" })
            StageStored(name);
        Stage("wxl-storage", g_built + "\\wxl-storage\\wxl-storage.dll", ManifestOf(g_built + "\\wxl-storage\\wxl.json"));
        g_watched = "stored-a.dll";
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        // No extension is loaded yet: the client was given nothing to ask.
        CHECK(g_resolverSets == 0 && g_providerSets == 0);
        g_stage(2);
        CHECK(!Logged("host: wxl.storage is not published"));
        CHECK(Count(": loaded: 1 of each registered, a table of entities open") == 7);
        // Given once each, at the first registration, whatever the number of extensions.
        CHECK(g_resolverSets == 1 && g_providerSets == 1 && g_resolver.load() && g_provider.load() && g_setWrong == 0);
        g_whoRuns = Export<uint32_t (*)()>("stored-a", "Test_Self");
        CHECK(g_whoRuns && g_whoRuns() == 0);

        // A transform registers nothing: one error for each extension, which called twice.
        CHECK(Count("registered a transform: a 64-bit client reads its files as they are, nothing is registered") == 7);
        CHECK(Count("storage: 'stored-a' registered a transform") == 1 && Count("storage: 'stored-b' registered a transform") == 1);
        // From a thread of the extension's own: refused, and never called.
        CHECK(Count("storage: a redirect registered off the main thread (as 'core'): refused") == 7);
        CHECK(Count("storage: a provider registered off the main thread (as 'core'): refused") == 7);

        // A redirect then a provider of the same extension; the bytes of two writes come in one.
        int how = -1;
        CHECK(Opened("Stored\\stored-a\\from.txt", &how) == "to of stored-a" && how == 2);
        CHECK(Opened("Stored\\stored-b\\to.txt") == "to of stored-b");
        // Registration order: the first claim wins.
        CHECK(Opened("Stored\\shared\\from.txt") == "to of stored-a" && Opened("Stored\\shared\\file.txt") == "stored-a");
        // A claim with an empty name is a decline, and what a provider wrote before declining is dropped.
        CHECK(Opened("Stored\\shared\\empty-name.txt") == "to of stored-b");
        CHECK(Opened("Stored\\shared\\second.txt") == "stored-b");
        // Nobody claims: the archive, or nothing.
        CHECK(Opened("Data\\note.txt", &how) == "hello" && how == 1);
        CHECK(Opened("Stored\\nobody.txt", &how) == "<none>" && how == 0);
        // An empty file is a claim without a write.
        CHECK(Opened("Stored\\stored-a\\empty.txt", &how).empty() && how == 2);
        // Existence: the provider runs as usual and nothing is written to the client.
        {
            const uint32_t before = Told("stored-a", 2);
            CHECK(FileExists("Stored\\stored-a\\to.txt", 0) == 1 && Told("stored-a", 2) == before + 1);
            CHECK(FileExists("Stored\\stored-a\\from.txt", 0) == 1 && FileExists("Stored\\stored-a\\empty.txt", 0) == 1);
            CHECK(FileExists("Stored\\nobody.txt", 0) == 0);
        }
        // The code of the interface. A redirect is asked, and answered with another file of that code it is followed;
        // with a file that is not, the client keeps the name it asked. The provider is never asked: not for the name
        // asked, not for the one the redirect gave, and not when a redirect leads into that code from outside.
        {
            g_archive["Interface\\FrameXML\\stored-a-asked.lua"]  = "asked";
            g_archive["Interface\\GlueXML\\stored-a-given.lua"]   = "given";
            g_archive["Interface\\FrameXML\\stored-a-out.lua"]    = "out";
            g_archive["Interface\\FrameXML\\stored-a-inside.lua"] = "inside";
            const uint32_t redirects = Told("stored-a", 1), provides = Told("stored-a", 2);
            CHECK(Opened("Interface\\FrameXML\\stored-a-asked.lua", &how) == "given" && how == 1);
            CHECK(Opened("Interface\\FrameXML\\stored-a-out.lua", &how) == "out" && how == 1);
            CHECK(Opened("Stored\\stored-a\\into-code.txt", &how) == "inside" && how == 1);
            CHECK(FileExists("Interface\\GlueXML\\stored-a-given.lua", 0) == 1);
            CHECK(Told("stored-a", 1) == redirects + 4 && Told("stored-a", 2) == provides);
        }
        // A provider that reads through wxl.files: on the main thread it is answered, on another it is not.
        CHECK(Opened("Stored\\stored-a\\copy.txt") == "hello");
        CHECK(OpenOnThread("Stored\\stored-a\\copy.txt").how == 0);
        CHECK(Count("files: Read of 'Data\\note.txt' called by 'stored-a' off the main thread: refused") == 1);
        // Registering from inside a redirect is refused: the client is not called from there.
        CHECK(Opened("Stored\\stored-a\\register.txt") == "<none>");
        CHECK(Count("storage: a redirect registered from inside a redirect or a provider (as 'stored-a'): refused") == 1);
        CHECK(Count("storage: a provider registered from inside a redirect or a provider (as 'stored-a'): refused") == 1);
        // As the core's own code, an export called from here, nothing is registered either.
        CHECK(g_resolverSets == 1 && g_providerSets == 1 && g_setWrong == 0);

        // The example read its two files back through wxl.files at the first frame.
        Frame();
        CHECK(Logged("wxl-storage: #1 start: a redirect and a provider registered"));
        CHECK(Logged("wxl-storage: #2 wxl-storage\\made.txt read: 26 bytes, as provided"));
        CHECK(Logged("wxl-storage: #3 wxl-storage\\asked.txt read: 26 bytes, the redirect led to the provided file"));
        CHECK(Logged("wxl-storage: #4 wxl-storage\\none.txt: no such file, as it should be"));

        // Two threads inside the same provider at once.
        {
            std::vector<Opening> two{ Opening{ "Stored\\stored-b\\slow.txt", {}, -1 }, Opening{ "Stored\\stored-b\\slow.txt", {}, -1 } };
            CHECK(OpenOnThreads(two));
            CHECK(two[0].bytes == "slow" && two[1].bytes == "slow" && Told("stored-b", 4) == 2);
        }
        CHECK(Receive(0x700, "x") == 1 && Told("stored-a", 3) == 1);

        // A fault in a redirect, on the main thread: a decline, the client goes on with the name it asked. The
        // extension is disabled and what it holds taken back there and then, the client's part included.
        CHECK(Opened("Stored\\stored-c\\fault-redirect.txt", &how) == "the archive's" && how == 1);
        {
            const std::string line = LineWith("extensions: 'stored-c' is disabled: an access violation writing 0x00000000");
            CHECK(Has(line, " in a redirect of wxl.storage; taken back: ") && Has(line, "1 redirects, 1 providers") &&
                  Has(line, "1 tables of entities") && Has(line, "1 message handlers") && Has(line, "1 subscriptions"));
            WorldTable* t = TableNamed("stored-c");
            CHECK(t && !t->open && t->closes == 1 && GetModuleHandleA("stored-c.dll") != nullptr);
            const uint32_t redirects = Told("stored-c", 1), provides = Told("stored-c", 2);
            CHECK(Opened("Stored\\stored-c\\to.txt") == "<none>" && Opened("Stored\\stored-c\\from.txt") == "<none>");
            CHECK(Told("stored-c", 1) == redirects && Told("stored-c", 2) == provides);
        }
        // In a provider, after a first write: what it wrote is dropped.
        CHECK(Opened("Stored\\stored-d\\fault-provider.txt", &how) == "the archive's" && how == 1);
        CHECK(Has(LineWith("extensions: 'stored-d' is disabled: an access violation"),
                  " in a provider of wxl.storage; taken back: "));
        // An exception is a fault.
        CHECK(Opened("Stored\\stored-g\\throw.txt") == "<none>");
        CHECK(Has(LineWith("extensions: 'stored-g' is disabled: exception 0x20474343"),
                  " in a provider of wxl.storage; taken back: "));
        // No function of the client was called from inside a resolver or a provider but the close of a table.
        CHECK(g_resolverSets == 1 && g_providerSets == 1 && g_setWrong == 0 && g_offThread == 0);

        // A fault in a redirect on another thread: the same decline. The extension is disabled at once, the error is
        // logged there, and nothing is taken back on that thread.
        {
            const Opening o = OpenOnThread("Stored\\stored-e\\fault-redirect.txt");
            CHECK(o.bytes == "the archive's" && o.how == 1);
            const std::string line = LineWith("extensions: 'stored-e' is disabled: an access violation writing 0x00000000");
            CHECK(Has(line, " in a redirect of wxl.storage; what it holds is taken back on the main thread") &&
                  !Has(line, "taken back: "));
            WorldTable* t = TableNamed("stored-e");
            CHECK(t && t->open && t->closes == 0 && g_offThread == 0);
            CHECK(!Logged("extensions: 'stored-e', disabled on another thread"));
            // None of its code runs again, from any thread, though it still holds everything.
            const uint32_t redirects = Told("stored-e", 1), provides = Told("stored-e", 2);
            CHECK(Opened("Stored\\stored-e\\to.txt") == "<none>" && OpenOnThread("Stored\\stored-e\\to.txt").how == 0);
            CHECK(Receive(0x704, "x") == 1 && Told("stored-e", 3) == 0);
            CHECK(Told("stored-e", 1) == redirects && Told("stored-e", 2) == provides);
            // The next frame takes it back, on the main thread.
            Frame();
            const std::string taken = LineWith("extensions: 'stored-e', disabled on another thread: taken back: ");
            CHECK(Has(taken, "1 redirects, 1 providers") && Has(taken, "1 tables of entities") &&
                  Has(taken, "1 message handlers") && Has(taken, "1 subscriptions"));
            CHECK(!t->open && t->closes == 1 && g_offThread == 0 && GetModuleHandleA("stored-e.dll") != nullptr);
            CHECK(Receive(0x704, "x") == 0);
            Frame();
            CHECK(Count("extensions: 'stored-e', disabled on another thread") == 1 && t->closes == 1);
        }
        // In a provider on another thread, after a first write; then the client closes before any frame: the unload
        // takes back, before the first DLL goes.
        {
            const Opening o = OpenOnThread("Stored\\stored-f\\fault-provider.txt");
            CHECK(o.how == 0);
            CHECK(Has(LineWith("extensions: 'stored-f' is disabled: an access violation"),
                      " in a provider of wxl.storage; what it holds is taken back on the main thread"));
            WorldTable* t = TableNamed("stored-f");
            CHECK(t && t->open);
            CHECK(g_writeWrong == 0);
            CHECK(Told("stored-a", 5) == 0 && Told("stored-b", 5) == 0);
            g_stage(3);
            CHECK(!t->open && t->closes == 1 && t->closedLoaded && g_offThread == 0);
            CHECK(LoggedInOrder("extensions: 'stored-f', disabled on another thread: taken back: ",
                                "unloaded, the last loaded first"));
        }
        // The resolver and the provider were taken back once, while the extensions were loaded.
        CHECK(g_resolverSets == 2 && g_providerSets == 2 && !g_resolver.load() && !g_provider.load() && g_setWrong == 0);
        CHECK(g_withdrawnLoaded && !GetModuleHandleA("stored-a.dll") && !GetModuleHandleA("wxl-storage.dll"));
        CHECK(Has(LineWith("extensions: 'stored-a' ends; taken back: "), "1 redirects, 1 providers"));
        CHECK(Logged("stop, 0 line(s) marked wrong") && !Logged("WRONG"));
        CHECK(Count("is disabled") == 5);
        PoisonTables();
        g_stop();
        CHECK(g_trapped == 0 && FreeLibrary(g_dll));
    }

    DWORD WINAPI ReleaseLater(void* release)
    {
        Sleep(300);
        reinterpret_cast<void (*)()>(release)();
        return 0;
    }

    /// The client closes, from inside a world, while one of its threads is inside a provider, which faults when it
    /// is let go: its extension is disabled on that thread while the closing stage waits for it.
    void StorageEnd()
    {
        StageStored("stored-a");
        StageStored("stored-m");
        g_watched = "stored-a.dll";
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        // 64 of each kind at most, whoever registers: one of stored-a, 63 of stored-m, and 7 refused.
        CHECK(Count("storage: 'stored-m' registered one redirect too many (64 at most)") == 7);
        CHECK(Count("storage: 'stored-m' registered one provider too many (64 at most)") == 7);
        CHECK(g_resolverSets == 1 && g_providerSets == 1);
        CHECK(Opened("Stored\\stored-m\\from.txt") == "to of stored-m");
        const uint32_t asked = Told("stored-m", 1);
        CHECK(Opened("Stored\\nobody.txt") == "<none>" && Told("stored-m", 1) == asked + 63);
        Frame();
        WorldEnter(1);
        Frame();
        Frame({ kOtherPlayer, kSelf });

        Opening      held{ "Stored\\stored-a\\hold.txt", {}, -1 };
        const HANDLE inside  = CreateThread(nullptr, 0, &OpenThread, &held, 0, nullptr);
        const auto   entered = Export<int (*)()>("stored-a", "Test_Entered");
        const auto   release = Export<void (*)()>("stored-a", "Test_Release");
        CHECK(inside && entered && release && entered() == 1 && g_inProvider.load() == 1);
        const HANDLE later = CreateThread(nullptr, 0, &ReleaseLater, reinterpret_cast<void*>(release), 0, nullptr);
        // The closing stage returns once that thread is out, and only then do the DLLs go.
        g_stage(3);
        CHECK(g_inProvider.load() == 0 && g_withdrawnLoaded && g_setWrong == 0 && g_writeWrong == 0);
        CHECK(inside && WaitForSingleObject(inside, 20000) == WAIT_OBJECT_0 && held.bytes == "<none>" && held.how == 0);
        CHECK(later && WaitForSingleObject(later, 20000) == WAIT_OBJECT_0);
        CHECK(g_resolverSets == 2 && g_providerSets == 2 && !g_resolver.load() && !g_provider.load());
        // The fault came while the client was asked to forget the provider: what stored-a held was taken back after
        // that, on the main thread, with its DLL still loaded; then both DLLs went.
        CHECK(Count("is disabled") == 1 &&
              Has(LineWith("extensions: 'stored-a' is disabled: an access violation"),
                  " in a provider of wxl.storage; what it holds is taken back on the main thread"));
        CHECK(Has(LineWith("extensions: 'stored-a', disabled on another thread: taken back: "), "1 redirects, 1 providers"));
        CHECK(LoggedInOrder("extensions: 'stored-a', disabled on another thread: taken back: ", "unloaded, the last loaded first"));
        {
            WorldTable* t = TableNamed("stored-a");
            CHECK(t && !t->open && t->closes == 1 && t->closedLoaded && g_offThread == 0);
        }
        CHECK(!GetModuleHandleA("stored-a.dll") && !GetModuleHandleA("stored-m.dll") && Logged("extensions: 2 unloaded, the last loaded first"));
        // The world was left first, with the redirect and the provider still asked.
        CHECK(Count("stored-a: world leave: read 0, to of stored-a") == 1);
        CHECK(LoggedInOrder("stored-a: world leave: read 0, to of stored-a", "unloaded, the last loaded first"));
        CHECK(Has(LineWith("extensions: 'stored-m' ends; taken back: "), "63 redirects, 63 providers"));
        PoisonTables();
        g_stop();
        CHECK(g_trapped == 0 && FreeLibrary(g_dll));
    }

    int  g_noProvider = 0; ///< calls of the function past the end of an older table
    void NoProvider(ext_file_provider) { ++g_noProvider; }

    /// A client of before: its "files" table ends after set_resolver.
    void StorageOlder()
    {
        g_files.struct_size  = static_cast<uint32_t>(offsetof(ext_files_api, set_provider));
        g_files.set_provider = &NoProvider;
        g_archive["Data\\note.txt"]             = "hello";
        g_archive["Stored\\stored-a\\to.txt"]   = "the archive's";
        StageStored("stored-a");
        StageStored("stored-o");
        StageScripted("scripted-a");
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        // wxl.files and wxl.storage are served.
        CHECK(!Logged("is not published") && !Logged("scripted-a: no wxl.files") && !Logged("no wxl.storage"));
        // A provider is refused, with one error for each extension; stored-o registered two.
        CHECK(Count("registered a provider: this client takes none") == 2);
        CHECK(Count("storage: 'stored-a' registered a provider: this client takes none") == 1 &&
              Count("storage: 'stored-o' registered a provider: this client takes none") == 1);
        CHECK(g_resolverSets == 1 && g_providerSets == 0 && g_noProvider == 0 && !g_provider.load());
        // The redirect works: the name it gives is looked for in the archive.
        int how = -1;
        CHECK(Opened("Stored\\stored-a\\from.txt", &how) == "the archive's" && how == 1);
        CHECK(Opened("Stored\\stored-o\\from.txt", &how) == "<none>" && Told("stored-o", 2) == 0);
        BuildInterface(1, { "SHOW" }, "Interface\\GlueXML\\GlueXML.toc");
        CHECK(Call("TA_ReadFile", { fakelua::String("Data\\note.txt"), fakelua::Number(64) }).Printed() == "0.0,'hello'");
        g_stage(3);
        CHECK(g_resolverSets == 2 && g_providerSets == 0 && g_noProvider == 0 && g_setWrong == 0);
        CHECK(Has(LineWith("extensions: 'stored-a' ends; taken back: "), "1 redirects") &&
              !Has(LineWith("extensions: 'stored-a' ends; taken back: "), "providers"));
        g_stop();
        CHECK(FreeLibrary(g_dll));
    }

    /// A client without its "files" table; then, in the same client, nothing to tell apart from one that has it and
    /// an extension that registers nothing.
    void StorageNone()
    {
        g_lacks = "files";
        StageStored("stored-n");
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        CHECK(Count("host: wxl.storage is not published: the client lacks the \"files\" table") == 1 &&
              Count("host: wxl.files is not published: the client lacks the \"files\" table") == 1);
        CHECK(Logged("stored-n: no wxl.storage, wxl.files is missing"));
        Frame();
        g_stage(3);
        CHECK(g_resolverSets == 0 && g_providerSets == 0 && g_setWrong == 0 && !Logged("is disabled"));
        g_stop();
        CHECK(FreeLibrary(g_dll));
    }

    /// Extensions that register nothing: the client is given neither a resolver nor a provider, at any time.
    void StorageIdle()
    {
        g_archive["Data\\note.txt"] = "hello";
        StageStored("stored-n");
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        CHECK(Logged("stored-n: loaded: 0 of each registered, a table of entities open"));
        CHECK(Count("storage: 'stored-n' registered a transform") == 1);
        int how = -1;
        CHECK(Opened("Data\\note.txt", &how) == "hello" && how == 1);
        Frame();
        g_stage(3);
        CHECK(g_resolverSets == 0 && g_providerSets == 0 && g_setWrong == 0 && !Logged("is disabled"));
        CHECK(!Has(LineWith("extensions: 'stored-n' ends; taken back: "), "redirects"));
        g_stop();
        CHECK(FreeLibrary(g_dll));
    }

    // ---- wxl.progress ----

    void StageWindowed(const std::string& name)
    {
        Stage(name, g_built + "\\wxl-test-windowed\\wxl-test-windowed.dll", ManifestOf(g_built + "\\wxl-test-windowed\\wxl.json"));
    }
    uint64_t OpenWindow(const std::string& module, int how, int* answer = nullptr)
    {
        const auto open = Export<uint64_t (*)(int, int*)>(module, "Test_Open");
        return open ? open(how, answer) : 0;
    }
    int UpdateWindow(const std::string& module, uint64_t id, uint32_t current, uint32_t total, int message)
    {
        return Export<int (*)(uint64_t, uint32_t, uint32_t, int)>(module, "Test_Update")(id, current, total, message);
    }
    int  WindowCancelled(const std::string& module, uint64_t id) { return Export<int (*)(uint64_t)>(module, "Test_Cancelled")(id); }
    void CloseWindow(const std::string& module, uint64_t id) { Export<void (*)(uint64_t)>(module, "Test_Close")(id); }
    /// Runs `fn` on a thread of its own; false when it did not end in twenty seconds.
    bool OnThread(std::function<void()> fn)
    {
        std::atomic<bool> done{ false };
        std::thread       thread([&] { fn(); done = true; });
        for (int waited = 0; !done && waited < 20000; ++waited) Sleep(1);
        if (!done)
        {
            thread.detach();
            return false;
        }
        thread.join();
        return true;
    }

    void Progress()
    {
        for (const char* name : { "windowed-a", "windowed-b", "windowed-c" }) StageWindowed(name);
        CHECK(g_start(&g_api) == 1);
        CHECK(g_asked["progress"] == 1);
        g_stage(1);
        g_stage(2);
        CHECK(Count(": loaded: wxl.progress answers") == 3 && !Logged("wxl.progress is not published"));
        const DWORD main = GetCurrentThreadId();

        // Every text, a cancel button and a total. The handle is the client's; the texts are copies.
        int            answer = -1;
        const uint64_t first  = OpenWindow("windowed-a", 0, &answer);
        ProgressWindow w      = WindowOf(first);
        CHECK(answer == 1 && first >= 0x500000001ull && w.open && w.openedOn == main);
        CHECK(w.title == "Title" && w.message == "one\ntwo" && w.label == "&Stop && go" && w.flags == 1 && w.total == 10);
        CHECK(w.titleAt && w.titleAt != Export<const char* (*)()>("windowed-a", "Test_Title")());

        // No text: the client's own title and label. Empty ones: the same, and an empty message.
        const uint64_t bare = OpenWindow("windowed-a", 1, &answer);
        w                   = WindowOf(bare);
        CHECK(answer == 1 && w.open && !w.hasTitle && !w.hasMessage && !w.hasLabel && w.flags == 0 && w.total == 0);
        const uint64_t empty = OpenWindow("windowed-a", 2, &answer);
        w                    = WindowOf(empty);
        CHECK(answer == 1 && w.open && !w.hasTitle && w.hasMessage && w.message.empty() && !w.hasLabel);
        // A flag the service does not name is dropped.
        const uint64_t flagged = OpenWindow("windowed-a", 3, &answer);
        CHECK(answer == 1 && WindowOf(flagged).open && WindowOf(flagged).flags == 2 && g_progressRefused == 0);
        // Texts longer than the client copies are cut by the host.
        const uint64_t lengthy = OpenWindow("windowed-a", 7, &answer);
        w                      = WindowOf(lengthy);
        CHECK(answer == 1 && w.title.size() == 8192 && w.message.size() == 8192 && w.label.size() == 8192 && g_progressLong == 0);

        // Refused before the client is asked: a short description, none, nowhere to write the handle.
        int calls = g_progressCalls;
        for (const int how : { 4, 5, 9 })
        {
            answer = -1;
            CHECK(OpenWindow("windowed-a", how, &answer) == 0 && answer == 0);
        }
        CHECK(g_progressCalls == calls && OpenWindows() == 5);

        // Updates: a message, none, an empty one.
        CHECK(UpdateWindow("windowed-a", first, 3, 10, 1) == WXL_OK);
        w = WindowOf(first);
        CHECK(w.current == 3 && w.total == 10 && w.message == "text" && w.updates == 1);
        UpdateWindow("windowed-a", first, 4, 0, 0);
        w = WindowOf(first);
        CHECK(w.current == 4 && w.total == 0 && w.message == "text" && w.updates == 2);
        UpdateWindow("windowed-a", first, 5, 10, 2);
        CHECK(WindowOf(first).message.empty() && WindowOf(first).updates == 3);

        // A cancel: the window stays until it is closed.
        CHECK(WindowCancelled("windowed-a", first) == 0);
        {
            std::lock_guard<std::mutex> guard(g_progressLock);
            g_progressWindows[first].cancelled = true;
        }
        CHECK(WindowCancelled("windowed-a", first) == 1 && WindowCancelled("windowed-a", bare) == 0 && WindowOf(first).open);
        // Another extension may use the handle.
        CHECK(WindowCancelled("windowed-b", first) == 1);

        // A handle that was never given, none, and a closed one: the client is not asked.
        CloseWindow("windowed-a", first);
        CHECK(!WindowOf(first).open && WindowOf(first).closedOn == main);
        calls = g_progressCalls;
        for (const uint64_t wrong : { uint64_t(0), uint64_t(1), first, first + 1000, ~uint64_t(0) })
        {
            CHECK(UpdateWindow("windowed-a", wrong, 1, 2, 1) == WXL_OK && WindowCancelled("windowed-a", wrong) == 0);
            CloseWindow("windowed-a", wrong);
        }
        CHECK(g_progressCalls == calls && g_progressStray == 0 && WindowOf(first).updates == 3 && OpenWindows() == 4);
        for (const uint64_t id : { bare, empty, flagged, lengthy }) CloseWindow("windowed-a", id);
        CHECK(OpenWindows() == 0);

        // Another thread: each call, as the extension's code.
        uint64_t threaded = 0;
        int      seen     = -1;
        DWORD    other    = 0;
        CHECK(OnThread([&] {
            other    = GetCurrentThreadId();
            threaded = OpenWindow("windowed-b", 0);
            UpdateWindow("windowed-b", threaded, 7, 9, 1);
            seen = WindowCancelled("windowed-b", threaded);
        }));
        w = WindowOf(threaded);
        CHECK(threaded && w.open && w.openedOn == other && other != main && w.current == 7 && w.message == "text" && seen == 0);
        // Four threads at once, two extensions: every window opened is closed, by its thread or by another.
        std::atomic<int> opened{ 0 };
        uint64_t         shared[4] = {};
        {
            std::vector<std::thread> threads;
            for (int t = 0; t < 4; ++t)
                threads.emplace_back([&, t] {
                    const char* module = t % 2 ? "windowed-a" : "windowed-c";
                    for (int i = 0; i < 200; ++i)
                    {
                        const uint64_t id = OpenWindow(module, i % 3);
                        if (id) ++opened;
                        UpdateWindow(module, id, uint32_t(i), 200, i % 3);
                        WindowCancelled(module, id);
                        if (i == 199) shared[t] = id;
                        else CloseWindow(module, id);
                    }
                });
            for (std::thread& thread : threads) thread.join();
            threads.clear();
            for (int t = 0; t < 4; ++t)
                threads.emplace_back([&, t] {
                    for (int i = 0; i < 4; ++i) CloseWindow("windowed-a", shared[(t + i) % 4]);
                });
            for (std::thread& thread : threads) thread.join();
        }
        CHECK(opened == 800 && OpenWindows() == 1 && g_progressStray == 0);

        // A title that cannot be read faults in the extension's call, before the client is asked: windowed-b is
        // disabled, on the main thread, and its windows are closed there, the one it opened on a thread included.
        const uint64_t second = OpenWindow("windowed-b", 0);
        const uint64_t kept   = OpenWindow("windowed-a", 0);
        CHECK(second && kept && OpenWindows() == 3);
        calls  = g_progressCalls;
        answer = 5;
        CHECK(OpenWindow("windowed-b", 6, &answer) == 0 && answer == -1);
        CHECK(g_progressCalls == calls + 2 && g_progressOpens == 808);
        CHECK(Has(LineWith("extensions: 'windowed-b' is disabled: an access violation"), "2 progress dialogs"));
        CHECK(!WindowOf(threaded).open && !WindowOf(second).open && WindowOf(second).closedOn == main && WindowOf(kept).open);
        // Disabled: no window, and the client is not asked.
        calls = g_progressCalls;
        CHECK(OpenWindow("windowed-b", 0, &answer) == 0 && g_progressCalls == calls);

        // A message that cannot be read, on another thread: windowed-c is stopped there, the client was not asked,
        // and its window is closed at the next frame, on the main thread.
        const uint64_t late = OpenWindow("windowed-c", 0);
        int            ran  = -1;
        calls               = g_progressCalls;
        CHECK(OnThread([&] { ran = UpdateWindow("windowed-c", late, 1, 2, 3); }));
        CHECK(ran == WXL_E_EXPIRED && g_progressCalls == calls && WindowOf(late).open && WindowOf(late).updates == 0);
        CHECK(Has(LineWith("extensions: 'windowed-c' is disabled: an access violation"),
                  "; what it holds is taken back on the main thread"));
        CHECK(OnThread([&] { CHECK(OpenWindow("windowed-c", 0) == 0); }) && g_progressCalls == calls);
        Frame();
        CHECK(!WindowOf(late).open && WindowOf(late).closedOn == main);
        CHECK(Has(LineWith("extensions: 'windowed-c', disabled on another thread: taken back: "), "1 progress dialogs"));

        // The end with windows open: one of windowed-a, closed as the extension ends, and one opened outside any
        // extension's code, closed by the host before it lets the tables go.
        const uint64_t nobodys = Export<uint64_t (*)()>("windowed-a", "Test_OpenAsNone")();
        CHECK(nobodys && WindowOf(nobodys).open && OpenWindows() == 2);
        g_stage(3);
        CHECK(Has(LineWith("extensions: 'windowed-a' ends; taken back: "), "1 progress dialogs"));
        CHECK(!WindowOf(kept).open && !WindowOf(nobodys).open && OpenWindows() == 0 && g_progressStray == 0);
        CHECK(LoggedInOrder("extensions: 'windowed-a' ends", "progress: 1 dialog(s) no extension closed, closed with the host"));
        PoisonTables();
        g_stop();
        CHECK(g_trapped == 0 && g_progressLong == 0 && FreeLibrary(g_dll));
    }

    /// A client without its "progress" table: the service is not there, and everything else is.
    void ProgressNone()
    {
        g_lacks = "progress";
        StageWindowed("windowed-n");
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        CHECK(Count("host: wxl.progress is not published: the client lacks the \"progress\" table") == 1);
        CHECK(Logged("windowed-n: loaded: no wxl.progress") && Count("is not published") == 1);
        Frame();
        g_stage(3);
        PoisonTables();
        g_stop();
        CHECK(g_progressCalls == 0 && g_trapped == 0 && !Logged("is disabled") && FreeLibrary(g_dll));
    }

    // ---- a fault on another thread during the load and the unload ----

    int  g_faultStatus = -2;
    bool g_firstGone   = false; ///< the DLL of stored-y was freed when stored-w faulted
    // ---- wxl.character-look ----

    void StageLooked(const std::string& name)
    {
        Stage(name, g_built + "\\wxl-test-looked\\wxl-test-looked.dll", ManifestOf(g_built + "\\wxl-test-looked\\wxl.json"));
    }
    /// Runs `fn` as an extension's code, under the core's guard; whether it came back.
    template <class F>
    bool As(const std::string& module, F&& fn)
    {
        using Fn       = std::remove_reference_t<F>;
        const auto run = Export<int (*)(void (*)(void*), void*)>(module, "Test_As");
        return run && run([](void* p) { (*static_cast<Fn*>(p))(); }, &fn) == WXL_OK;
    }
    const WXL_CharacterLookApi* LooksFoundBy(const std::string& module)
    {
        return Export<const WXL_CharacterLookApi* (*)()>(module, "Test_Looks")();
    }
    /// A frame of the client: the looks shown since the last one are told, then the DLL's own.
    void LookFrame()
    {
        for (const auto& [subject, revision] : std::exchange(g_lookNews, {}))
            if (g_lookShown) g_lookShown(subject, revision);
        g_frame();
    }

    using LookNumbers = std::vector<std::array<uint32_t, 4>>;
    LookNumbers SetOf(const WXL_CharacterLookApi& api, uint64_t subject)
    {
        WXL_LookEntry  entries[WXL_LOOK_MAX_CHOICES];
        const uint32_t count = api.GetSet(subject, entries, WXL_LOOK_MAX_CHOICES);
        LookNumbers    out;
        for (uint32_t i = 0; i < count; ++i) out.push_back({ entries[i].optionId, entries[i].choiceId, entries[i].fate, entries[i].shownChoice });
        return out;
    }
    WXL_LookState LookStateOf(const WXL_CharacterLookApi& api, uint64_t subject)
    {
        WXL_LookState state;
        std::memset(&state, 0xCD, sizeof state);
        CHECK(api.GetState(subject, &state, sizeof state) != 0);
        return state;
    }
    bool IsLook(const WXL_LookState& s, const std::array<uint32_t, 9>& expected) { return !std::memcmp(&s, expected.data(), sizeof s); }

    /// A listener of the test: what it was told, and what it does beside.
    struct Hearing
    {
        std::vector<std::pair<uint64_t, uint32_t>> heard;
        uint32_t                                   owner = 0; ///< whose code it ran as, the last time
        std::function<void()>                      does;
    };
    void __cdecl OnLookShown(uint64_t subject, uint32_t revision, void* user)
    {
        auto& hearing = *static_cast<Hearing*>(user);
        hearing.heard.push_back({ subject, revision });
        hearing.owner = g_whoRuns ? g_whoRuns() : 0;
        if (hearing.does) hearing.does();
    }

    constexpr uint64_t kLookPlayer = 0x700000002ull, kLookOther = 0x700000003ull;
    constexpr uint32_t kSet = WXL_LOOK_STATE_SET, kThere = WXL_LOOK_STATE_CHARACTER, kRetail = WXL_LOOK_STATE_RETAIL,
                       kReady = WXL_LOOK_STATE_READY;

    void Looks()
    {
        for (const char* name : { "looked-a", "looked-b", "looked-c", "looked-d-own" }) StageLooked(name);
        CHECK(g_start(&g_api) == 1 && g_asked["looks"] == 1 && g_lookShown);
        g_stage(1);
        g_stage(2);
        // The client has not read its tables: nothing is set. An extension's own service of the same version does not
        // take the place of the core's.
        CHECK(Count(": loaded: wxl.character-look answers 0") == 4 && !Logged("wxl.character-look is not published"));
        const WXL_CharacterLookApi* found = LooksFoundBy("looked-a");
        CHECK(found && LooksFoundBy("looked-d-own") == found && found->structSize == sizeof(WXL_CharacterLookApi) && found->apiVersion == 1);
        if (!found) return;
        const WXL_CharacterLookApi& api = *found;
        CHECK(api.Clear(kLookPlayer, "test") == 0 && IsLook(LookStateOf(api, kLookPlayer), {}) && api.ClearAll("test") == 0);
        g_looksRead = true;

        // Set, with nobody of the subject there: kept, not judged; its entries as they were given.
        const WXL_LookChoice first[] = { { 0, 201 }, { 10, 101 } };
        const uint32_t       r1      = api.Set(kLookPlayer, first, 2, nullptr);
        CHECK(r1 != 0 && IsLook(LookStateOf(api, kLookPlayer), { r1, 0, kSet, 2 }));
        CHECK(SetOf(api, kLookPlayer) == LookNumbers({ { 0, 201, 255, 0 }, { 10, 101, 255, 0 } }) && api.GetShown(kLookPlayer, nullptr, 0) == 0);
        // Refused before the client is asked: no list, one too long. What was set stays. A count of 0 clears.
        const std::vector<WXL_LookChoice> many(WXL_LOOK_MAX_CHOICES + 1, WXL_LookChoice{ 10, 100 });
        CHECK(api.Set(kLookPlayer, nullptr, 2, "test") == 0 && api.Set(kLookPlayer, many.data(), WXL_LOOK_MAX_CHOICES + 1, "test") == 0);
        CHECK(g_lookWrong == 0 && api.GetSet(kLookPlayer, nullptr, 0) == 2);
        CHECK(api.Set(kLookOther, many.data(), WXL_LOOK_MAX_CHOICES, "test") == r1 + 1 && api.GetSet(kLookOther, nullptr, 0) == WXL_LOOK_MAX_CHOICES);
        CHECK(api.Set(kLookOther, nullptr, 0, "test") == r1 + 2 && api.Clear(kLookOther, "test") == r1 + 2 && api.GetSet(kLookOther, nullptr, 0) == 0);
        CHECK(IsLook(LookStateOf(api, kLookOther), { r1 + 2 }));

        // The character comes: judged at once, ready once it shows the list. The option of an entry that gave none is
        // read from the look.
        g_lookCharacters[kLookPlayer] = { true, 1, 10, 1, 8 };
        CHECK(IsLook(LookStateOf(api, kLookPlayer), { r1, 0, kSet | kThere | kRetail, 2, 2, 1, 10, 1, 8 }));
        CHECK(SetOf(api, kLookPlayer) == LookNumbers({ { 20, 201, 0, 201 }, { 10, 101, 0, 101 } }));
        ShowLook(kLookPlayer);
        CHECK(IsLook(LookStateOf(api, kLookPlayer), { r1, r1, kSet | kThere | kRetail | kReady, 2, 2, 1, 10, 1, 8 }));
        // Another list: its look is answered at once, the one it shows is still the one before.
        const WXL_LookChoice second[] = { { 10, 101 }, { 20, 101 }, { 20, 999 }, { 0, 400 }, { 0, 999 }, { 0, 201 }, { 0, 100 }, { 30, 301 } };
        const uint32_t       r2       = api.Set(kLookPlayer, second, 8, "test");
        CHECK(r2 > r1 && IsLook(LookStateOf(api, kLookPlayer), { r2, r1, kSet | kThere | kRetail, 8, 2, 1, 10, 1, 8 }));
        // Every fate, with the choice the option is drawn with. That of an entry that named none and is left out is
        // not known: 0 for both.
        CHECK(SetOf(api, kLookPlayer) == LookNumbers({ { 10, 101, WXL_LOOK_DUPLICATE_OPTION, 100 },
                                                       { 20, 101, WXL_LOOK_OPTION_MISMATCH, 200 },
                                                       { 20, 999, WXL_LOOK_UNKNOWN_CHOICE, 200 },
                                                       { 0, 400, WXL_LOOK_OTHER_MODEL, 0 },
                                                       { 0, 999, WXL_LOOK_UNKNOWN_CHOICE, 0 },
                                                       { 0, 201, WXL_LOOK_NEEDS_CHOICE, 0 },
                                                       { 10, 100, WXL_LOOK_KEPT, 100 },
                                                       { 30, 301, WXL_LOOK_KEPT, 301 } }));
        // No more is written than there is room for, and the whole count is answered.
        {
            WXL_LookEntry  entries[2] = { { 7, 7, 7, 7 }, { 7, 7, 7, 7 } };
            WXL_LookChoice look[4]    = { { 7, 7 }, { 7, 7 }, { 7, 7 }, { 7, 7 } };
            CHECK(api.GetSet(kLookPlayer, entries, 1) == 8 && entries[0].choiceId == 101 && entries[1].choiceId == 7);
            CHECK(api.GetShown(kLookPlayer, nullptr, 9) == 3 && api.GetShown(kLookPlayer, look, 2) == 3 && look[1].choiceId == 200 && look[2].choiceId == 7);
            CHECK(api.GetShown(kLookPlayer, look, 4) == 3 && look[0].optionId == 10 && look[0].choiceId == 100 && look[2].optionId == 30 &&
                  look[2].choiceId == 301 && look[3].optionId == 7);
            WXL_LookState state;
            std::memset(&state, 0xCD, sizeof state);
            CHECK(api.GetState(kLookPlayer, &state, 8) == 1 && state.revision == r2 && state.shownRevision == r1 && state.flags == 0xCDCDCDCD);
            std::array<WXL_LookState, 2> larger;
            std::memset(larger.data(), 0xCD, sizeof larger);
            CHECK(api.GetState(kLookPlayer, larger.data(), sizeof larger) == 1 && larger[0].classId == 8 && larger[1].revision == 0xCDCDCDCD);
            CHECK(api.GetState(kLookPlayer, nullptr, sizeof state) == 0 && api.GetState(kLookPlayer, &state, 0) == 0);
        }
        // The same choice left for each option: nothing changes, and the entries first given are the ones answered.
        const WXL_LookChoice plain[] = { { 10, 101 }, { 30, 301 } }, same[] = { { 0, 301 }, { 0, 101 } };
        const uint32_t       r3      = api.Set(kLookPlayer, plain, 2, "test");
        CHECK(r3 > r2 && api.Set(kLookPlayer, same, 2, "test") == r3 && SetOf(api, kLookPlayer)[0] == LookNumbers::value_type({ 10, 101, 0, 101 }));

        // A character of a 3.3.5 model: there, not retail, never ready for a list; nothing is judged. One no list was
        // ever set for is ready as soon as it is there.
        g_lookCharacters[kLookOther] = { false, 0, 2, 0, 1 };
        const uint32_t r4 = api.Set(kLookOther, plain, 2, "test");
        ShowLook(kLookOther);
        CHECK(IsLook(LookStateOf(api, kLookOther), { r4, 0, kSet | kThere, 2, 0, 0, 2, 0, 1 }));
        CHECK(SetOf(api, kLookOther) == LookNumbers({ { 10, 101, 255, 0 }, { 30, 301, 255, 0 } }) && api.GetShown(kLookOther, nullptr, 0) == 0);
        g_lookCharacters[0x99] = { true, 1, 10, 0, 1 };
        CHECK(IsLook(LookStateOf(api, 0x99), { 0, 0, kThere | kRetail | kReady, 0, 0, 1, 10, 0, 1 }));

        // ClearAll: those that still have a list, whoever set it, are counted and cleared.
        CHECK(As("looked-b", [&] { api.Set(WXL_LOOK_SUBJECT_CREATION, plain, 2, "b"); }));
        api.Set(0x98, plain, 2, "test");
        api.Clear(0x98, "test");
        CHECK(api.ClearAll("test") == 3 && api.ClearAll("test") == 0);
        for (const uint64_t subject : { kLookPlayer, kLookOther, uint64_t(0) }) CHECK(api.GetSet(subject, nullptr, 0) == 0);

        // Off the main thread: refused, the client is not asked.
        uint32_t answers = 1;
        CHECK(OnThread([&] {
            WXL_LookState state;
            answers = api.Set(kLookPlayer, plain, 2, "test") + api.Clear(kLookPlayer, "test") + api.ClearAll("test") + api.GetSet(kLookPlayer, nullptr, 0) +
                      api.GetShown(kLookPlayer, nullptr, 0) + uint32_t(api.GetState(kLookPlayer, &state, sizeof state)) + api.Listen(&OnLookShown, nullptr);
        }));
        CHECK(answers == 0 && g_lookWrong == 0 && Logged("looks: Set called by 'core' off the main thread: refused"));

        // ---- the listeners ----
        g_lookNews.clear();
        Hearing  a, b, c, later;
        uint32_t ta = 0, tb = 0, tc = 0;
        CHECK(api.Listen(nullptr, nullptr) == 0);
        CHECK(As("looked-a", [&] { ta = api.Listen(&OnLookShown, &a); }) && As("looked-b", [&] { tb = api.Listen(&OnLookShown, &b); }) &&
              As("looked-c", [&] { tc = api.Listen(&OnLookShown, &c); }));
        CHECK(ta && tb && tc && ta != tb && tb != tc);
        // Told between two frames, never from inside Set; each as its extension's code. Set and Clear work from there,
        // and what they change is told later.
        a.does = [&] { api.Set(kLookPlayer, second, 8, "a"); };
        const uint32_t r5 = api.Set(kLookPlayer, plain, 2, "test");
        ShowLook(kLookPlayer);
        CHECK(a.heard.empty());
        LookFrame();
        const std::vector<std::pair<uint64_t, uint32_t>> told = { { kLookPlayer, r5 } };
        CHECK(a.heard == told && b.heard == told && c.heard == told && api.GetSet(kLookPlayer, nullptr, 0) == 8);
        a.does = nullptr;
        ShowLook(kLookPlayer);
        LookFrame();
        CHECK(a.heard.size() == 2 && a.heard[1].second == LookStateOf(api, kLookPlayer).revision && b.heard.size() == 2);
        LookFrame();
        CHECK(a.heard.size() == 2); // nothing new to tell
        // A character that left just before its look is told: there is nothing of it to read any more.
        {
            const uint64_t gone  = 0x96;
            uint32_t       shown = 77;
            g_lookCharacters[gone] = { true, 1, 10, 0, 1 };
            ShowLook(gone);
            g_lookCharacters.erase(gone);
            a.does = [&] { shown = api.GetShown(gone, nullptr, 0); };
            LookFrame();
            CHECK(a.heard.size() == 3 && a.heard[2].first == gone && a.heard[2].second == 0 && shown == 0);
            a.heard.pop_back(), b.heard.pop_back(), c.heard.pop_back();
        }

        // From inside a call: one takes off itself and the next, and adds another. The one taken off is not called,
        // the new one hears from the next look on.
        uint32_t tl = 0;
        a.does = [&] {
            api.Unlisten(ta);
            api.Unlisten(tb);
            tl = api.Listen(&OnLookShown, &later);
        };
        api.Clear(kLookPlayer, "test");
        ShowLook(kLookPlayer);
        LookFrame();
        CHECK(a.heard.size() == 3 && b.heard.size() == 2 && c.heard.size() == 3 && later.heard.empty() && tl > tc);
        a.does = nullptr;
        api.Set(kLookPlayer, plain, 2, "test");
        ShowLook(kLookPlayer);
        LookFrame();
        CHECK(a.heard.size() == 3 && b.heard.size() == 2 && c.heard.size() == 4 && later.heard.size() == 1);
        api.Unlisten(tb); // twice, and one that is none: nothing
        api.Unlisten(0xFFFF);

        // A fault in one, then an exception in another: its extension alone is disabled, its listeners go, the rest is
        // told. The lists it set stay.
        CHECK(As("looked-b", [&] { tb = api.Listen(&OnLookShown, &b); }));
        CHECK(As("looked-c", [&] { api.Set(0x97, plain, 2, "c"); }));
        c.does = [] { *g_absent = 1; };
        api.Clear(kLookPlayer, "test");
        ShowLook(kLookPlayer);
        LookFrame();
        CHECK(c.heard.size() == 5 && later.heard.size() == 2 && b.heard.size() == 3);
        CHECK(Logged("extensions: 'looked-c' is disabled: an access violation") && Logged(" in a listener of looks shown; taken back: 1 look listeners"));
        CHECK(api.GetSet(0x97, nullptr, 0) == 2 && !Logged("'looked-b' is disabled"));
        b.does = [] { throw 7; };
        api.Set(kLookPlayer, plain, 2, "test");
        ShowLook(kLookPlayer);
        LookFrame();
        CHECK(Logged("extensions: 'looked-b' is disabled: ") && later.heard.size() == 3 && c.heard.size() == 5);
        api.Clear(kLookPlayer, "test");
        ShowLook(kLookPlayer);
        LookFrame();
        CHECK(later.heard.size() == 4 && b.heard.size() == 4 && c.heard.size() == 5);

        // A list that cannot be read, and a place that cannot be written: the caller's fault, and the client was not
        // inside.
        CHECK(!As("looked-d-own", [&] { api.Set(kLookPlayer, reinterpret_cast<const WXL_LookChoice*>(uintptr_t(16)), 1, "d"); }));
        CHECK(Logged("extensions: 'looked-d-own' is disabled: an access violation") && api.GetSet(kLookPlayer, nullptr, 0) == 0);
        CHECK(LooksFoundBy("looked-a") == &api);

        // Sixteen at once, of everyone together.
        CHECK(As("looked-a", [&] {
            int added = 0;
            while (added < 32 && api.Listen(&OnLookShown, &a)) ++added;
            CHECK(added == 15); // and the one it added from inside a call
        }));
        CHECK(Logged("looks: 'looked-a' asked for one listener too many (16 at most)"));

        // The end: what an extension reads as it goes is answered, its listeners are taken back, its lists are not;
        // then the client is told that nobody listens, and nothing of its table is called again.
        api.Set(kLookPlayer, plain, 2, "test");
        ShowLook(kLookPlayer);
        g_stage(3);
        CHECK(Logged("looked-a: unloading: 2 entries set on the player") && Logged("extensions: 'looked-a' ends; taken back: 16 look listeners"));
        CHECK(!g_lookShown && g_lookLists[kLookPlayer].entries.size() == 2 && g_lookLists[0x97].entries.size() == 2);
        PoisonTables();
        WXL_LookState state;
        CHECK(api.Set(kLookPlayer, plain, 2, "test") == 0 && api.Clear(kLookPlayer, "test") == 0 && api.ClearAll("test") == 0 &&
              api.GetSet(kLookPlayer, nullptr, 0) == 0 && api.GetShown(kLookPlayer, nullptr, 0) == 0 && api.GetState(kLookPlayer, &state, sizeof state) == 0 &&
              api.Listen(&OnLookShown, &a) == 0);
        api.Unlisten(1);
        LookFrame();
        CHECK(g_trapped == 0 && g_lookWrong == 0 && a.heard.size() == 3);
        g_stop();
        CHECK(FreeLibrary(g_dll));
    }

    /// A client without the table, or whose table ends before its last function.
    void LooksNone(bool shorter)
    {
        if (shorter) g_looksApi.struct_size = offsetof(ext_looks_api, set_shown);
        else g_lacks = "looks";
        for (const char* name : { "looked-a", "looked-own", "looked-z" }) StageLooked(name);
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        CHECK(Count("host: wxl.character-look is not published by the core: the client lacks the \"looks\" table") == 1);
        // The one an extension publishes is then the one found, by those that load after it and those that ask later.
        CHECK(Logged("looked-a: loaded: no wxl.character-look") && Logged("looked-own: loaded: wxl.character-look answers 77") &&
              Logged("looked-z: loaded: wxl.character-look answers 77"));
        const WXL_LookChoice choice = { 0, 100 };
        CHECK(LooksFoundBy("looked-a") && LooksFoundBy("looked-a")->Set(1, &choice, 1, "test") == 77);
        g_frame();
        CHECK(!g_lookShown && g_lookLists.empty());
        g_stage(3);
        PoisonTables();
        g_stop();
        CHECK(g_trapped == 0 && FreeLibrary(g_dll));
    }

    // ---- wxl.drawing ----

    void StageDrawn(const std::string& name)
    {
        Stage(name, g_built + "\\wxl-test-drawn\\wxl-test-drawn.dll", ManifestOf(g_built + "\\wxl-test-drawn\\wxl.json"));
    }
    /// What the client was asked since the last look, in order.
    std::vector<std::string> DrawnSince()
    {
        std::vector<std::string> said;
        for (const DrawCall& call : std::exchange(g_drawCalls, {})) said.push_back(Said(call));
        return said;
    }
    using Lines = std::vector<std::string>;
    std::string Line(char what, uint64_t widget, int32_t number, uint32_t flags, int answer, const char* taint = nullptr)
    {
        return Said(DrawCall{ what, widget, number, flags, taint ? taint : "", answer });
    }
    /// A script of the client (no taint), or of an addon, calls the function of an extension on a widget.
    std::string AskedBy(const char* taint, const std::string& extension, const char* what, uint64_t widget, int32_t number, uint32_t flags)
    {
        const char* const before = std::exchange(g_taint, taint);
        const std::string said   = Call(("TD_" + extension).c_str(), { fakelua::String(what), g_widgetObjects[size_t(widget - 1)].object,
                                                                      fakelua::Number(number), fakelua::Number(flags) }).Printed();
        CHECK(g_taint == taint); // the core left it in place
        g_taint = before;
        return said.substr(0, said.find('@'));
    }
    const WidgetObject& At(uint64_t widget) { return g_widgetObjects[size_t(widget - 1)]; }
    void Frames(int count)
    {
        for (int i = 0; i < count; ++i) g_frame();
    }
    /// The combat as the client tells its scripts.
    void Fight(bool on) { g_combat = on; }

    /// A client without the table, or whose table ends before its last function: no service.
    void DrawingNone(bool shorter)
    {
        g_draws = shorter;
        g_drawingApi.now.struct_size = offsetof(ext_drawing_api, set_sub_level);
        StageDrawn("drawn-a");
        Stage("wxl-drawing", g_built + "\\wxl-drawing\\wxl-drawing.dll", ManifestOf(g_built + "\\wxl-drawing\\wxl.json"));
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        // One line of the core, no warning.
        CHECK(Count("host: no wxl.drawing: the client lacks a whole \"drawing\" table") == 1 && Logged("drawn-a: loaded: no wxl.drawing"));
        CHECK(Logged("wxl-drawing: no wxl.drawing service, nothing more is drawn"));
        BuildInterface(1, { "SHOW", "HIDE" }, "Interface\\GlueXML\\GlueXML.toc");
        const uint64_t frame = MakeWidget("Frame", "Frame");
        CHECK(Call("WxlDrawing_Clip", { At(frame).object }).Printed() == "'refused'");
        Frames(3);
        g_stage(3);
        PoisonTables();
        g_stop();
        CHECK(g_drawCalls.empty() && g_combatAsked == 0 && g_trapped == 0 && Count("] WARN: ") == 1 /* the name of drawn-a */ && FreeLibrary(g_dll));
    }

    /// A client whose table ends at `size`, before one of the functions that came after the first ones: what is before it is
    /// served, the rest is refused and never looked for past the end.
    void DrawingFirst(size_t size)
    {
        g_draws = true;
        g_drawProgram = true;
        g_groupFlags  = 1;
        g_drawingApi.now.struct_size = uint32_t(size);
        void (*const trap)() = &Trap;
        for (size_t at = size; at < sizeof(ext_drawing_api); at += sizeof trap)
            std::memcpy(reinterpret_cast<char*>(&g_drawingApi.now) + at, &trap, sizeof trap);
        const bool pictures = size > offsetof(ext_drawing_api, set_picture), turns = size > offsetof(ext_drawing_api, set_turn),
                   masks = size > offsetof(ext_drawing_api, set_masks), effects = size > offsetof(ext_drawing_api, set_effect),
                   own = size > offsetof(ext_drawing_api, set_own_drawing), animations = size > offsetof(ext_drawing_api, set_group_end),
                   texts = size > offsetof(ext_drawing_api, set_text), looks = size > offsetof(ext_drawing_api, set_look),
                   scales = size > offsetof(ext_drawing_api, set_scale), starts = size > offsetof(ext_drawing_api, play_from);
        StageDrawn("drawn-a");
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        const auto get = Export<const WXL_DrawingApi* (*)()>("drawn-a", "Test_Drawing");
        CHECK(!Logged("host: no wxl.drawing") && get && get());
        if (!get || !get()) return;
        const WXL_DrawingApi& api = *get();
        CHECK(api.Can(WXL_DRAWING_CLIPPING) && api.Can(WXL_DRAWING_LEVELS) && api.Can(WXL_DRAWING_SUB_LEVELS));
        CHECK(!api.Can(WXL_DRAWING_PICTURES) == !pictures && !api.Can(WXL_DRAWING_TURNS) == !turns);
        CHECK(!api.Can(WXL_DRAWING_MASKS) == !masks && !api.Can(WXL_DRAWING_EFFECTS) == !effects && !api.Can(WXL_DRAWING_OWN_DRAWING) == !own &&
              !api.Can(WXL_DRAWING_ANIMATIONS) == !animations);
        CHECK(!api.Can(WXL_DRAWING_TEXT) == !texts && !api.Can(WXL_DRAWING_LOOKS) == !looks && !api.Can(WXL_DRAWING_SCALE) == !scales &&
              !api.Can(WXL_DRAWING_ANIMATION_STARTS) == !starts && !api.Can(WXL_DRAWING_CORNERS));
        BuildInterface(1, { "SHOW", "HIDE" }, "Interface\\GlueXML\\GlueXML.toc");
        const uint64_t frame = MakeWidget("Frame", "Frame"), art = MakeWidget("", "Texture", frame), over = MakeWidget("", "Texture", frame),
                       bar = MakeWidget("", "StatusBar", frame), group = MakeWidget("", "AnimationGroup", frame), moves = MakeWidget("", "Alpha", group),
                       words = MakeWidget("", "FontString", frame);
        const auto     done = [](bool there) { return there ? WXL_DRAWING_DONE : WXL_DRAWING_REFUSED; };
        const WXL_DrawingMask   mask = { sizeof mask, 0, 0, 0, over };
        const WXL_DrawingEffect grey = { sizeof grey, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0 };
        const WXL_DrawingPicture whole = { sizeof whole, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 0 };
        CHECK(As("drawn-a", [&] {
            CHECK(api.Clip(frame, 1) == WXL_DRAWING_DONE && api.SubLevel(art, 2) == WXL_DRAWING_DONE);
            CHECK(api.Picture(art, &whole) == done(pictures) && api.Turn(art, 0.25f, 0, 0) == done(turns));
            CHECK(api.Masks(art, &mask, 1) == done(masks) && api.Effect(art, &grey) == done(effects) && api.OwnDrawing(bar, 0) == done(own));
            // Half of the two is none of them.
            const WXL_DrawingAnimation fade = { sizeof fade, WXL_ANIMATE_ALPHA, 0, {}, { 1 }, 0, 0, 0, 0, 0, 0 };
            DrawnSince();
            CHECK(api.Animation(moves, nullptr) == done(animations) && api.Animation(moves, &fade) == done(animations) &&
                  api.GroupEnd(group, 0) == done(animations) && api.GroupEnd(group, 1) == done(animations) && DrawnSince().empty() == !animations);
            // The last cell came later: refused, alone or with the alpha, which stays.
            CHECK(api.GroupEnd(group, WXL_GROUP_KEEP_FRAMES) == WXL_DRAWING_REFUSED && api.GroupEnd(group, WXL_GROUP_KEEP_ALPHA | WXL_GROUP_KEEP_FRAMES) == WXL_DRAWING_REFUSED &&
                  At(group).end == uint32_t(animations) && DrawnSince().empty() == !animations);
            const WXL_DrawingText two = { sizeof two, 2, 1, -1, 0, 0 };
            CHECK(api.Text(words, nullptr) == done(texts) && api.Text(words, &two) == done(texts) && api.Look(art, 0) == done(looks) && api.Look(art, 1) == done(looks));
            CHECK(DrawnSince().size() == size_t(2 * texts + 2 * looks) && api.Scale(art, 1) == done(scales) &&
                  api.Scale(art, 2) == done(scales) && DrawnSince().size() == size_t(2 * scales));
            CHECK(api.PlayFrom(group, 1) == done(starts) && DrawnSince().empty() == !starts);
            const float bent[8] = { 1 };
            CHECK(api.Corners(art, bent) == WXL_DRAWING_REFUSED && api.Corners(art, nullptr) == WXL_DRAWING_REFUSED &&
                  DrawnSince().empty());
        }));
        CHECK(
            !As("drawn-a", [] { *g_absent = 1; }) &&
            Logged("taken back: " + std::to_string(2 + pictures + turns + masks + effects + own + 2 * animations + texts + looks + scales) +
                   " drawing requests"));
        Frames(2);
        CHECK(At(frame).clip == 0 && At(art).subLevel == 0 && !At(art).picture && At(art).turn[0] == 0 && At(art).masks.empty() && !At(art).effect && !At(bar).ownOff);
        CHECK(!At(moves).change && At(group).end == 0 && !At(words).text && At(art).look == 0 && At(art).ownScale == 1);
        g_stage(3);
        PoisonTables();
        g_stop();
        CHECK(g_trapped == 0 && FreeLibrary(g_dll));
    }

    void Drawing(bool longer)
    {
        g_draws = true;
        g_drawProgram = !longer; // no combat, whatever it says
        if (longer)
        {
            g_drawingApi.now.struct_size = sizeof g_drawingApi;
            for (auto& slot : g_drawingApi.later) slot = &Trap;
        }
        const Lines none;
        for (const char* name : { "drawn-a", "drawn-b", "drawn-c", "drawn-d", "drawn-e", "drawn-f", "drawn-g", "drawn-h", "drawn-i",
                                  "drawn-j", "drawn-k", "drawn-l", "drawn-m", "drawn-n", "drawn-o", "drawn-p", "drawn-q", "drawn-r" })
            StageDrawn(name);
        Stage("wxl-drawing", g_built + "\\wxl-drawing\\wxl-drawing.dll", ManifestOf(g_built + "\\wxl-drawing\\wxl.json"));
        CHECK(g_start(&g_api) == 1 && g_asked["drawing"] == 1);
        g_stage(1);
        g_stage(2);
        const auto get = Export<const WXL_DrawingApi* (*)()>("drawn-a", "Test_Drawing");
        CHECK(Logged("drawn-a: loaded: wxl.drawing found") && !Logged("host: no wxl.drawing") && get && get());
        if (!get || !get()) return;
        const WXL_DrawingApi& api = *get();
        CHECK(api.structSize == sizeof(WXL_DrawingApi) && api.apiVersion == 1);
        // By name; what this core does not know is not promised, whatever the client's table holds.
        CHECK(api.Can(WXL_DRAWING_CLIPPING) && api.Can(WXL_DRAWING_LEVELS) && api.Can(WXL_DRAWING_SUB_LEVELS));
        CHECK(!api.Can("mask") && !api.Can("") && !api.Can(nullptr) && !api.Can("Clipping"));
        CHECK(Count("wxl-drawing: clipping: yes") == 1 && Count("wxl-drawing: sub-levels: yes") == 1);

        // ---- the login screens: every answer ----
        BuildInterface(1, { "SHOW", "HIDE" }, "Interface\\GlueXML\\GlueXML.toc");
        CHECK(g_keptFns.size() == 5); // those of the words: the drawing keeps no script function
        {
            const uint64_t frame = MakeWidget("Frame", "Frame"), button = MakeWidget("Button", "Button", frame), art = MakeWidget("", "Texture", frame),
                           text = MakeWidget("", "FontString", frame), moves = MakeWidget("", "Alpha", art), gone = MakeWidget("", "Frame");
            g_widgetObjects[size_t(gone - 1)].alive = false;
            CHECK(As("drawn-a", [&] {
                CHECK(api.Clip(frame, WXL_CLIP_CHILDREN | WXL_CLIP_OWN | WXL_CLIP_MOUSE) == WXL_DRAWING_DONE && At(frame).clip == 7);
                CHECK(api.Clip(frame, WXL_CLIP_OWN) == WXL_DRAWING_DONE && At(frame).clip == 2 && api.Clip(frame, 0) == WXL_DRAWING_DONE && At(frame).clip == 0);
                CHECK(api.Level(button, 9000, WXL_LEVEL_FIXED | WXL_STRATA_FIXED) == WXL_DRAWING_DONE && At(button).level == 9000 && At(button).ties == 3);
                CHECK(api.Level(button, 3, 0) == WXL_DRAWING_DONE && At(button).ties == 0);
                CHECK(api.SubLevel(art, -128) == WXL_DRAWING_DONE && api.SubLevel(text, 127) == WXL_DRAWING_DONE && At(text).subLevel == 127);
                CHECK(DrawnSince() == (Lines{ Line('c', frame, 0, 7, 1), Line('c', frame, 0, 2, 1), Line('c', frame, 0, 0, 1), Line('l', button, 9000, 3, 1),
                                              Line('l', button, 3, 0, 1), Line('s', art, -128, 0, 1), Line('s', text, 127, 0, 1) }));
                // Refused: no widget, one that is gone, another kind, a value out of range.
                for (const uint64_t dead : { uint64_t(0), gone, uint64_t(1) << 40 })
                    CHECK(api.Clip(dead, 1) == WXL_DRAWING_REFUSED && api.Level(dead, 1, 0) == WXL_DRAWING_REFUSED && api.SubLevel(dead, 1) == WXL_DRAWING_REFUSED);
                CHECK(api.Clip(art, 1) == WXL_DRAWING_REFUSED && api.Level(text, 1, 0) == WXL_DRAWING_REFUSED && api.SubLevel(frame, 1) == WXL_DRAWING_REFUSED);
                CHECK(api.Clip(moves, 1) == WXL_DRAWING_REFUSED && api.SubLevel(moves, 1) == WXL_DRAWING_REFUSED);
                CHECK(api.Level(frame, -1, 0) == WXL_DRAWING_REFUSED && api.Level(frame, 10001, 0) == WXL_DRAWING_REFUSED && At(frame).level == 0);
                CHECK(api.SubLevel(art, -129) == WXL_DRAWING_REFUSED && api.SubLevel(art, 128) == WXL_DRAWING_REFUSED && At(art).subLevel == -128);
                DrawnSince();
                // A flag of a later client: refused before it is asked, since nothing here would know what to put back.
                CHECK(api.Clip(frame, 8) == WXL_DRAWING_REFUSED && api.Level(frame, 1, 4) == WXL_DRAWING_REFUSED && DrawnSince() == none);
            }));
            // Off the main thread: refused, the client is not asked.
            int answers = 1;
            CHECK(OnThread([&] { answers = api.Clip(frame, 1) + api.Level(frame, 1, 0) + api.SubLevel(art, 1) + api.Can(WXL_DRAWING_CLIPPING); }));
            CHECK(answers == 0 && g_drawWrong == 0 && DrawnSince() == none && Logged("drawing: Clip called by 'core' off the main thread: refused"));
            // The example, from a script.
            CHECK(Call("WxlDrawing_Clip", { At(frame).object }).Printed() == "'done'" && At(frame).clip == 7);
            CHECK(Call("WxlDrawing_Level", { At(art).object, fakelua::Number(1) }).Printed() == "'refused'");
        }

        // ---- the game: protected frames ----
        BuildInterface(2, { "SHOW", "HIDE" }, "Interface\\FrameXML\\FrameXML.toc");
        DrawnSince();
        const auto newFrame = [](bool isProtected) {
            const uint64_t frame = MakeWidget("", "Frame");
            g_widgetObjects[size_t(frame - 1)].isProtected = isProtected;
            return frame;
        };
        const char* const addon = "SomeAddon";
        {
            const uint64_t held = newFrame(true), plain = newFrame(false), art = MakeWidget("", "Texture", held);
            // Out of a combat nothing is blocked, an addon's request included.
            CHECK(AskedBy(addon, "drawn-f", "clip", held, 0, 1) == "1.0" && AskedBy(addon, "drawn-f", "clip", held, 0, 0) == "1.0");
            Fight(true);
            CHECK(AskedBy(addon, "drawn-f", "clip", plain, 0, 3) == "1.0" && AskedBy(addon, "drawn-f", "level", plain, 7, 1) == "1.0");
            CHECK(AskedBy(addon, "drawn-f", "sub-level", art, 5, 0) == "1.0"); // a look: never blocked
            // A script of the client's own, and no script at all.
            CHECK(AskedBy(nullptr, "drawn-f", "clip", held, 0, 4) == "1.0" && AskedBy(nullptr, "drawn-f", "clip", held, 0, 0) == "1.0");
            CHECK(As("drawn-f", [&] { CHECK(api.Level(held, 20, 0) == WXL_DRAWING_DONE); }));
            DrawnSince();

            // THE RULE. An addon's script asks on a protected frame: blocked, told apart from refused, and the interface is told
            // by the client. The client was asked once, with the taint of that script, and is never asked again: not at the next
            // frames of the combat, not after it, not when the extension ends. A stock state is a request like another.
            const int notices = g_blocked;
            CHECK(AskedBy(addon, "drawn-e", "clip", held, 0, 3) == "-1.0" && AskedBy(addon, "drawn-e", "level", held, 40, 1) == "-1.0" &&
                  AskedBy(addon, "drawn-e", "clip", held, 0, 0) == "-1.0" && g_blocked == notices + 3);
            CHECK(DrawnSince() == (Lines{ Line('c', held, 0, 3, -1, addon), Line('l', held, 40, 1, -1, addon), Line('c', held, 0, 0, -1, addon) }));
            Frames(5);
            CHECK(DrawnSince() == none && g_combatAsked == 0);
            Fight(false);
            Frames(5);
            CHECK(DrawnSince() == none && At(held).clip == 0 && At(held).ties == 0 && At(held).level == 20);
            CHECK(!As("drawn-e", [] { *g_absent = 1; }) && Logged("extensions: 'drawn-e' is disabled") && Logged("it held nothing to take back"));
            Frames(5);
            CHECK(DrawnSince() == none);
        }

        // ---- a clipping that is there: a stock state that was blocked is not put back after the combat either ----
        {
            const uint64_t held = newFrame(true);
            CHECK(As("drawn-h", [&] { CHECK(api.Clip(held, 3) == WXL_DRAWING_DONE); }));
            Fight(true);
            DrawnSince();
            // Asked through the extension that set it, and through another one.
            CHECK(AskedBy(addon, "drawn-h", "clip", held, 0, 0) == "-1.0" && AskedBy(addon, "drawn-a", "clip", held, 0, 0) == "-1.0");
            CHECK(DrawnSince() == (Lines{ Line('c', held, 0, 0, -1, addon), Line('c', held, 0, 0, -1, addon) }));
            Frames(3);
            Fight(false);
            Frames(5);
            CHECK(DrawnSince() == none && At(held).clip == 3);

            // ---- a level past what may be asked for stays when the ties come back; the flag for it is none of an extension's ----
            const uint64_t high = newFrame(false);
            CHECK(As("drawn-h", [&] { CHECK(api.Level(high, 40, 1) == WXL_DRAWING_DONE && api.Level(high, 0, 4) == WXL_DRAWING_REFUSED); }));
            CHECK(At(high).ties == 1 && At(high).level == 40);
            g_widgetObjects[size_t(high - 1)].level = 12000;
            CHECK(!As("drawn-h", [] { *g_absent = 1; }));
            DrawnSince();
            Frames(3);
            CHECK(DrawnSince() == (Lines{ Line('c', held, 0, 0, 1), Line('l', high, 0, 4, 1) }));
            CHECK(At(held).clip == 0 && At(high).ties == 0 && At(high).level == 12000);
        }

        // ---- pictures and turns: looks, never blocked, and put back without waiting for a combat ----
        {
            const uint64_t held = newFrame(true), art = MakeWidget("", "Texture", held), shared = MakeWidget("", "Texture", held),
                           whole = MakeWidget("", "Texture", held), text = MakeWidget("", "FontString", held);
            const uint64_t kept[] = { MakeWidget("", "Texture", held), MakeWidget("", "Texture", held), MakeWidget("", "Texture", held) }; // see the refusals
            CHECK(api.Can(WXL_DRAWING_PICTURES) && api.Can(WXL_DRAWING_TURNS) && !api.Can("picture"));
            DrawnSince();
            CHECK(As("drawn-i", [&] {
                // Every member goes over; a caller of a later version has more, which is not looked at.
                struct
                {
                    WXL_DrawingPicture known;
                    uint32_t           later[4];
                } longer = { { sizeof longer, WXL_PICTURE_REPEAT_Y, 0.5f, 0.125f, 0.25f, 0.75f, 1, 2, 3, 4, 0.5f, 0 }, { ~0u, ~0u, ~0u, ~0u } };
                CHECK(api.Picture(art, &longer.known) == WXL_DRAWING_DONE && At(art).picture);
                const ext_drawing_picture got = At(art).picture.value_or(ext_drawing_picture{});
                CHECK(got.struct_size == sizeof got && got.flags == 2 && got.left == 0.5f && got.top == 0.125f && got.right == 0.25f && got.bottom == 0.75f);
                CHECK(got.margin_left == 1 && got.margin_top == 2 && got.margin_right == 3 && got.margin_bottom == 4 && got.scale == 0.5f && got.zero == 0);
                CHECK(api.Turn(art, 0.25f, -1, 2) == WXL_DRAWING_DONE && At(art).turn[0] == 0.25f && At(art).turn[1] == -1 && At(art).turn[2] == 2);
                CHECK(DrawnSince() == (Lines{ Line('p', art, 1, 2, 1), Line('t', art, 250, 0, 1) }));

                // Refused: what was there stays. A size below the first version and a flag of a later one are not even asked for.
                WXL_DrawingPicture bad = { sizeof bad, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 0 };
                bad.structSize = sizeof bad - 4;
                CHECK(api.Picture(art, &bad) == WXL_DRAWING_REFUSED);
                bad.structSize = sizeof bad, bad.flags = 4;
                CHECK(api.Picture(art, &bad) == WXL_DRAWING_REFUSED && DrawnSince() == none);
                bad.flags = 0, bad.reserved = 1;
                CHECK(api.Picture(art, &bad) == WXL_DRAWING_REFUSED);
                bad.reserved = 0, bad.scale = 0;
                CHECK(api.Picture(art, &bad) == WXL_DRAWING_REFUSED);
                bad.scale = 1;
                CHECK(api.Picture(text, &bad) == WXL_DRAWING_REFUSED && api.Picture(held, nullptr) == WXL_DRAWING_REFUSED);
                CHECK(api.Turn(art, NAN, 0, 0) == WXL_DRAWING_REFUSED && api.Turn(art, INFINITY, 0, 0) == WXL_DRAWING_REFUSED && api.Turn(text, 0.5f, 0, 0) == WXL_DRAWING_REFUSED);
                CHECK(At(art).picture && At(art).picture->flags == 2 && At(art).turn[0] == 0.25f);
                api.Picture(shared, &bad), api.Turn(shared, 0.5f, 0, 0);
                // A refusal does not forget what is held either: by its size, by a flag, by the client. Nothing is set on them again,
                // and the end puts all of it back.
                WXL_DrawingPicture refused[3] = { bad, bad, bad };
                refused[0].structSize = 4, refused[1].flags = 4, refused[2].scale = 0;
                for (int i = 0; i < 3; ++i)
                {
                    CHECK(api.Picture(kept[i], &bad) == WXL_DRAWING_DONE && api.Turn(kept[i], 0.5f, 0, 0) == WXL_DRAWING_DONE);
                    CHECK(api.Picture(kept[i], &refused[i]) == WXL_DRAWING_REFUSED && api.Turn(kept[i], NAN, 0, 0) == WXL_DRAWING_REFUSED);
                }
                // Whole turns are the stock state: nothing to put back.
                CHECK(api.Turn(whole, 0.5f, 0, 0) == WXL_DRAWING_DONE && api.Turn(whole, -3, 0, 0) == WXL_DRAWING_DONE);
            }));
            int answers = 1;
            CHECK(OnThread([&] { answers = api.Picture(art, nullptr) + api.Turn(art, 0, 0, 0); }) && answers == 0 && g_drawWrong == 0);
            // Another extension takes the turn of one; the picture of the other it gives back, and a whole turn holds nothing.
            CHECK(As("drawn-a", [&] { api.Turn(art, 0.75f, 0, 0), api.Picture(shared, nullptr), api.Turn(shared, 2, 0, 0); }));
            Fight(true);
            const int notices = g_blocked;
            CHECK(AskedBy(addon, "drawn-i", "picture", art, 4, 1) == "1.0" && AskedBy(addon, "drawn-i", "turn", shared, 125, 0) == "1.0");
            CHECK(AskedBy(addon, "drawn-i", "no picture", shared, 0, 0) == "1.0" && AskedBy(addon, "drawn-i", "picture", text, 4, 1) == "0.0" && g_blocked == notices);
            DrawnSince();
            CHECK(!As("drawn-i", [] { *g_absent = 1; }) && LineWith("extensions: 'drawn-i' is disabled").find("taken back: 8 drawing requests") != std::string::npos);
            CHECK(DrawnSince() == none);
            Frames(1);
            Lines back = { Line('p', art, 0, 0, 1), Line('t', shared, 0, 0, 1) };
            for (const uint64_t one : kept) back.push_back(Line('p', one, 0, 0, 1)), back.push_back(Line('t', one, 0, 0, 1));
            CHECK(DrawnSince() == back);
            for (const uint64_t one : kept) CHECK(!At(one).picture && At(one).turn[0] == 0);
            CHECK(!At(art).picture && At(art).turn[0] == 0.75f && At(shared).turn[0] == 0);
            const int asked = g_combatAsked;
            Frames(3);
            CHECK(DrawnSince() == none && g_combatAsked == asked); // nothing waits for the end of the combat
            Fight(false);
        }

        // ---- masks, effects and what a frame draws itself: looks, as the two above ----
        {
            // The programs come and go here as no client does it: the answer is that of the moment.
            const bool program = g_drawProgram;
            for (const bool there : { true, false })
            {
                g_drawProgram = there;
                CHECK(!api.Can(WXL_DRAWING_MASKS) == !there && !api.Can(WXL_DRAWING_EFFECTS) == !there && api.Can(WXL_DRAWING_OWN_DRAWING) && api.Can(WXL_DRAWING_TURNS));
            }
            // A combat is another bit.
            Fight(true);
            CHECK(!api.Can(WXL_DRAWING_MASKS) && !api.Can(WXL_DRAWING_EFFECTS));
            Fight(false);

            const uint64_t held = newFrame(true), art = MakeWidget("", "Texture", held), shared = MakeWidget("", "Texture", held),
                           text = MakeWidget("", "FontString", held), cooldown = MakeWidget("", "Cooldown", held), bar = MakeWidget("", "StatusBar", held);
            const uint64_t round[] = { MakeWidget("", "Texture", held), MakeWidget("", "Texture", held), MakeWidget("", "Texture", held) };
            const uint64_t kept[] = { MakeWidget("", "Texture", held), MakeWidget("", "Texture", held), MakeWidget("", "Texture", held) }; // see the refusals
            g_widgetObjects[size_t(cooldown - 1)].isProtected = true;
            const auto maskOf = [](uint64_t texture, uint32_t x = 0, uint32_t y = 0) { return WXL_DrawingMask{ sizeof(WXL_DrawingMask), x, y, 0, texture }; };
            const WXL_DrawingEffect sweep = { sizeof sweep, 0, 0.5f, 0.25f, 0.125f, 0.75f, 0.0625f, 0, 1, 2, 3, 4 };
            DrawnSince();
            CHECK(As("drawn-j", [&] {
                // Served without the programs too: the client keeps it. The step from one mask to the next is the caller's.
                struct
                {
                    WXL_DrawingMask known;
                    uint64_t        later;
                } longer[3] = { { maskOf(round[0], 0, 1), ~0ull }, { maskOf(round[1], 2, 3), ~0ull }, { maskOf(round[2], 3, 0), ~0ull } };
                for (auto& one : longer) one.known.structSize = sizeof one;
                CHECK(api.Masks(art, &longer[0].known, 3) == WXL_DRAWING_DONE && At(art).masks.size() == 3);
                for (size_t i = 0; i < At(art).masks.size(); ++i)
                    CHECK(At(art).masks[i].texture == round[i] && At(art).masks[i].outside_x == longer[i].known.outsideX && At(art).masks[i].outside_y == longer[i].known.outsideY);
                struct
                {
                    WXL_DrawingEffect known;
                    uint32_t          later[4];
                } wider = { sweep, { ~0u, ~0u, ~0u, ~0u } };
                wider.known.structSize = sizeof wider;
                CHECK(api.Effect(art, &wider.known) == WXL_DRAWING_DONE && At(art).effect);
                const ext_drawing_effect got = At(art).effect.value_or(ext_drawing_effect{});
                CHECK(got.struct_size == sizeof got && got.flags == 0 && got.grey == 0.5f && got.sharp == 0.25f && got.angle_from == 0.125f && got.angle_to == 0.75f);
                CHECK(got.angle_soft == 0.0625f && got.zero == 0 && got.soft_left == 1 && got.soft_top == 2 && got.soft_right == 3 && got.soft_bottom == 4);
                CHECK(api.OwnDrawing(cooldown, 0) == WXL_DRAWING_DONE && At(cooldown).ownOff && api.OwnDrawing(bar, 0) == WXL_DRAWING_DONE);
                CHECK(DrawnSince() == (Lines{ Line('m', art, 3, 0, 1), Line('e', art, 1, 0, 1), Line('o', cooldown, 0, 0, 1), Line('o', bar, 0, 0, 1) }));

                // Refused before the client is asked.
                WXL_DrawingMask bad[4] = { maskOf(round[0]), maskOf(round[1]), maskOf(round[2]), maskOf(shared) };
                CHECK(api.Masks(art, bad, 4) == WXL_DRAWING_REFUSED && api.Masks(art, nullptr, 1) == WXL_DRAWING_REFUSED);
                for (int at = 0; at < 2; ++at)
                {
                    bad[at].structSize = sizeof bad[0] - 8;
                    CHECK(api.Masks(art, bad, 2) == WXL_DRAWING_REFUSED);
                    bad[at] = maskOf(round[at], 4);
                    CHECK(api.Masks(art, bad, 2) == WXL_DRAWING_REFUSED);
                    bad[at] = maskOf(round[at], 0, 4);
                    CHECK(api.Masks(art, bad, 2) == WXL_DRAWING_REFUSED);
                    bad[at] = maskOf(round[at]), bad[at].reserved = 1;
                    CHECK(api.Masks(art, bad, 2) == WXL_DRAWING_REFUSED);
                    bad[at] = maskOf(round[at]);
                }
                WXL_DrawingEffect wrong = sweep;
                wrong.structSize = sizeof wrong - 4;
                CHECK(api.Effect(art, &wrong) == WXL_DRAWING_REFUSED);
                wrong = sweep, wrong.flags = 1;
                CHECK(api.Effect(art, &wrong) == WXL_DRAWING_REFUSED && DrawnSince() == none);
                // Refused by the client.
                bad[1] = maskOf(art);
                CHECK(api.Masks(art, bad, 2) == WXL_DRAWING_REFUSED);
                bad[1] = maskOf(text);
                CHECK(api.Masks(art, bad, 2) == WXL_DRAWING_REFUSED && api.Masks(text, bad, 1) == WXL_DRAWING_REFUSED);
                wrong = sweep, wrong.reserved = 1;
                CHECK(api.Effect(art, &wrong) == WXL_DRAWING_REFUSED);
                wrong = sweep, wrong.angleTo = 1.5f;
                CHECK(api.Effect(art, &wrong) == WXL_DRAWING_REFUSED && api.Effect(text, &sweep) == WXL_DRAWING_REFUSED);
                CHECK(api.OwnDrawing(held, 0) == WXL_DRAWING_REFUSED && api.OwnDrawing(art, 0) == WXL_DRAWING_REFUSED);
                CHECK(At(art).masks.size() == 3 && At(art).effect && At(art).effect->angle_to == 0.75f);

                // The same mask twice is two of them: the client is told both.
                const WXL_DrawingMask twice[2] = { maskOf(round[0], 1), maskOf(round[0], 2) };
                CHECK(api.Masks(shared, twice, 2) == WXL_DRAWING_DONE && At(shared).masks.size() == 2 && At(shared).masks[0].texture == round[0] &&
                      At(shared).masks[1].texture == round[0] && At(shared).masks[0].outside_x == 1 && At(shared).masks[1].outside_x == 2);
                bad[1] = maskOf(round[1]);
                // A refusal does not forget what is held either: by its size, by a value, by the client. Nothing is set on them again, and
                // the end puts all of it back.
                WXL_DrawingMask   refused[3] = { bad[0], maskOf(round[0], 4), maskOf(text) };
                WXL_DrawingEffect undone[3]  = { sweep, sweep, sweep };
                refused[0].structSize = 8, undone[0].structSize = 8, undone[1].flags = 1, undone[2].grey = 2;
                for (int i = 0; i < 3; ++i)
                {
                    CHECK(api.Masks(kept[i], bad, 1) == WXL_DRAWING_DONE && api.Effect(kept[i], &sweep) == WXL_DRAWING_DONE);
                    CHECK(api.Masks(kept[i], &refused[i], 1) == WXL_DRAWING_REFUSED && api.Effect(kept[i], &undone[i]) == WXL_DRAWING_REFUSED);
                    CHECK(api.Masks(kept[i], bad, 4) == WXL_DRAWING_REFUSED);
                }
                api.Masks(shared, bad, 2), api.Effect(shared, &sweep);
                // The stock state holds nothing; any value but 0 is it.
                CHECK(api.OwnDrawing(bar, 7) == WXL_DRAWING_DONE && !At(bar).ownOff && g_drawCalls.back().number == 1);
            }));
            int answers = 1;
            CHECK(OnThread([&] { answers = api.Masks(art, nullptr, 0) + api.Effect(art, nullptr) + api.OwnDrawing(bar, 1) + api.Can(WXL_DRAWING_OWN_DRAWING); }) &&
                  answers == 0 && g_drawWrong == 0);
            // Another extension takes the masks of one, and gives the effect of it back.
            CHECK(As("drawn-a", [&] {
                const WXL_DrawingMask one = maskOf(round[2]);
                api.Masks(shared, &one, 1), api.Effect(shared, nullptr);
            }));
            // An addon in a combat, on what a protected frame holds and on a protected cooldown: never blocked.
            Fight(true);
            const int notices = g_blocked;
            CHECK(AskedBy(addon, "drawn-j", "masks", art, int32_t(round[1]), 3) == "1.0" && At(art).masks.size() == 1 && At(art).masks[0].texture == round[1] && At(art).masks[0].outside_y == 3);
            CHECK(AskedBy(addon, "drawn-j", "effect", art, 250, 0) == "1.0" && At(art).effect->angle_to == 0.25f);
            CHECK(AskedBy(addon, "drawn-j", "own", cooldown, 1, 0) == "1.0" && !At(cooldown).ownOff && AskedBy(addon, "drawn-j", "own", cooldown, 0, 0) == "1.0" && g_blocked == notices);
            // One mask ends: the end of the extension still puts the rest back.
            g_widgetObjects[size_t(round[1] - 1)].alive = false;
            DrawnSince();
            CHECK(!As("drawn-j", [] { *g_absent = 1; }) && LineWith("extensions: 'drawn-j' is disabled").find("taken back: 9 drawing requests") != std::string::npos);
            CHECK(DrawnSince() == none);
            const int asked = g_combatAsked;
            Frames(1);
            Lines back = { Line('m', art, 0, 0, 1), Line('e', art, 0, 0, 1), Line('o', cooldown, 1, 0, 1) };
            for (const uint64_t one : kept) back.push_back(Line('m', one, 0, 0, 1)), back.push_back(Line('e', one, 0, 0, 1));
            CHECK(DrawnSince() == back);
            for (const uint64_t one : kept) CHECK(At(one).masks.empty() && !At(one).effect);
            CHECK(At(art).masks.empty() && !At(art).effect && !At(cooldown).ownOff && At(shared).masks.size() == 1 && !At(shared).effect);
            CHECK(g_combatAsked == asked + 1);
            Frames(3);
            CHECK(DrawnSince() == none && g_combatAsked == asked + 1); // nothing waits for the end of the combat
            Fight(false);
            g_drawProgram = program;
        }

        // ---- animations and the ends of groups: looks as well ----
        {
            CHECK(api.Can(WXL_DRAWING_ANIMATIONS) && !api.Can("animation") && Count("wxl-drawing: animations: yes") == 1);
            const uint64_t held = newFrame(true), art = MakeWidget("", "Texture", held), text = MakeWidget("", "FontString", held),
                           away = newFrame(true), other = MakeWidget("", "Texture", away), sliced = MakeWidget("", "Texture", away);
            const uint64_t group = MakeWidget("", "AnimationGroup", held), shared = MakeWidget("", "AnimationGroup", held), last = MakeWidget("", "AnimationGroup", held);
            const auto     moving = [&] { return MakeWidget("", "Translation", group); };
            const uint64_t one = moving(), two = moving(), own = moving(), stock = moving(), aimless = moving(), dead = moving();
            const uint64_t kept[] = { moving(), moving(), moving(), moving(), moving() }; // see the refusals
            const uint64_t keptGroup = MakeWidget("", "AnimationGroup", held);
            const WXL_DrawingAnimation turn = { sizeof turn, WXL_ANIMATE_TURN, other, { 0.25f }, { 1 }, 0.5f, 0.5f, 0, 0, 0, 0 };
            const WXL_DrawingPicture   repeats = { sizeof repeats, WXL_PICTURE_REPEAT_X, 0, 0, 1, 1, 0, 0, 0, 0, 1, 0 };
            CHECK(As("drawn-a", [&] { CHECK(api.Picture(sliced, &repeats) == WXL_DRAWING_DONE); }));
            g_widgetObjects[size_t(dead - 1)].alive = false;
            DrawnSince();
            CHECK(As("drawn-k", [&] {
                // Every member goes over, for each property; a caller of a later version has more, which is not looked at.
                struct
                {
                    WXL_DrawingAnimation known;
                    uint32_t             later[4];
                } longer = { { sizeof longer, 0, other, { 0.125f, 0.25f, 0.375f, 0.5f }, { 0.625f, 0.75f, 0.875f, 1 }, -1, 2, 0, 4, 3, 11 }, { ~0u, ~0u, ~0u, ~0u } };
                for (uint32_t property = WXL_ANIMATE_ALPHA; property <= WXL_ANIMATE_COLOUR; ++property)
                    for (const uint32_t flags : { 0u, WXL_ANIMATION_ADD })
                    {
                        longer.known.property = property, longer.known.flags = flags;
                        CHECK(api.Animation(one, &longer.known) == WXL_DRAWING_DONE && At(one).change);
                        const ext_drawing_animation got = At(one).change.value_or(ext_drawing_animation{});
                        CHECK(got.struct_size == sizeof got && got.property == property && got.flags == flags && got.target == other && got.origin_x == -1 && got.origin_y == 2);
                        for (int i = 0; i < 4; ++i) CHECK(got.from[i] == longer.known.from[i] && got.to[i] == longer.known.to[i]);
                        CHECK(got.columns == 4 && got.rows == 3 && got.frames == 11 && DrawnSince() == (Lines{ Line('a', one, int32_t(property), flags, 1) }));
                    }
                // Without a target, what the group is on; null, what the class does.
                WXL_DrawingAnimation change = turn;
                change.target = 0;
                CHECK(api.Animation(own, &change) == WXL_DRAWING_DONE && At(own).change->target == 0);
                CHECK(api.Animation(stock, &turn) == WXL_DRAWING_DONE && api.Animation(stock, nullptr) == WXL_DRAWING_DONE && !At(stock).change);
                CHECK(api.GroupEnd(group, WXL_GROUP_KEEP_ALPHA) == WXL_DRAWING_DONE && At(group).end == 1);
                CHECK(api.GroupEnd(last, 1) == WXL_DRAWING_DONE && api.GroupEnd(last, 0) == WXL_DRAWING_DONE && At(last).end == 0);
                CHECK(api.GroupEnd(last, WXL_GROUP_KEEP_FRAMES) == WXL_DRAWING_DONE && At(last).end == 2);
                CHECK(api.GroupEnd(last, WXL_GROUP_KEEP_ALPHA | WXL_GROUP_KEEP_FRAMES) == WXL_DRAWING_DONE && At(last).end == 3);
                CHECK(api.GroupEnd(last, 0) == WXL_DRAWING_DONE && At(last).end == 0);
                DrawnSince();

                // Refused before the client is asked: a size, a property, a flag.
                for (int i = 0; i < 5; ++i) CHECK(api.Animation(kept[i], &turn) == WXL_DRAWING_DONE);
                CHECK(api.GroupEnd(keptGroup, 3) == WXL_DRAWING_DONE);
                DrawnSince();
                change = turn, change.structSize = sizeof change - 4;
                CHECK(api.Animation(kept[0], &change) == WXL_DRAWING_REFUSED);
                change = turn, change.property = 0;
                CHECK(api.Animation(kept[1], &change) == WXL_DRAWING_REFUSED);
                change.property = WXL_ANIMATE_COLOUR + 1;
                CHECK(api.Animation(kept[1], &change) == WXL_DRAWING_REFUSED);
                change = turn, change.flags = 4;
                CHECK(api.Animation(kept[2], &change) == WXL_DRAWING_REFUSED && api.GroupEnd(keptGroup, 4) == WXL_DRAWING_REFUSED && DrawnSince() == none);
                // Refused by the client: a number, a target that is gone, is no target, or has no such thing. None of these forgets what is
                // held: nothing is set on `kept` again, and the end puts all of it back.
                change = turn, change.to[0] = NAN;
                CHECK(api.Animation(kept[3], &change) == WXL_DRAWING_REFUSED);
                for (const uint64_t wrong : { dead, uint64_t(1) << 40, group, one, text })
                {
                    change = turn, change.target = wrong;
                    CHECK(api.Animation(kept[4], &change) == WXL_DRAWING_REFUSED);
                }
                change = turn, change.target = sliced, change.property = WXL_ANIMATE_ANGLES;
                CHECK(api.Animation(kept[4], &change) == WXL_DRAWING_REFUSED);
                change = turn, change.property = WXL_ANIMATE_FRAMES;
                CHECK(api.Animation(kept[4], &change) == WXL_DRAWING_REFUSED);
                for (const uint64_t kept4 : kept) CHECK(At(kept4).change && At(kept4).change->property == WXL_ANIMATE_TURN && At(kept4).change->target == other);
                for (const uint64_t wrong : { uint64_t(0), dead, uint64_t(1) << 40, group, art, held })
                    CHECK(api.Animation(wrong, &turn) == WXL_DRAWING_REFUSED && api.Animation(wrong, nullptr) == WXL_DRAWING_REFUSED);
                for (const uint64_t wrong : { uint64_t(0), dead, uint64_t(1) << 40, one, art, held }) CHECK(api.GroupEnd(wrong, 1) == WXL_DRAWING_REFUSED);
                CHECK(At(keptGroup).end == 3);

                CHECK(api.Animation(two, &turn) == WXL_DRAWING_DONE && api.GroupEnd(shared, 1) == WXL_DRAWING_DONE && api.Animation(aimless, &turn) == WXL_DRAWING_DONE);
            }));
            int answers = 1;
            CHECK(OnThread([&] { answers = api.Animation(one, &turn) + api.Animation(one, nullptr) + api.GroupEnd(group, 0) + api.Can(WXL_DRAWING_ANIMATIONS); }) &&
                  answers == 0 && g_drawWrong == 0);
            // Another extension takes one animation and one group.
            CHECK(As("drawn-a", [&] {
                WXL_DrawingAnimation fade = turn;
                fade.property = WXL_ANIMATE_ALPHA;
                CHECK(api.Animation(two, &fade) == WXL_DRAWING_DONE && api.GroupEnd(shared, WXL_GROUP_KEEP_FRAMES) == WXL_DRAWING_DONE && At(shared).end == 2);
            }));
            // An addon in a combat, on animations of a protected frame and with one as the target: never blocked.
            Fight(true);
            const int notices = g_blocked;
            CHECK(AskedBy(addon, "drawn-k", "animate", one, int32_t(away), WXL_ANIMATE_MOVE) == "1.0" && At(one).change->target == away && At(one).change->property == 3);
            CHECK(AskedBy(addon, "drawn-k", "no animation", own, 0, 0) == "1.0" && !At(own).change && AskedBy(addon, "drawn-k", "animate", own, 0, WXL_ANIMATE_ALPHA) == "1.0");
            CHECK(AskedBy(addon, "drawn-k", "group end", group, 0, 0) == "1.0" && AskedBy(addon, "drawn-k", "group end", group, 0, 1) == "1.0" && g_blocked == notices);
            // The target of an animation ends, and the animation stays: its class comes back all the same. One ends with what was set on it.
            const uint64_t passing = MakeWidget("", "Texture", held);
            CHECK(AskedBy(addon, "drawn-k", "animate", aimless, int32_t(passing), WXL_ANIMATE_ALPHA) == "1.0");
            g_widgetObjects[size_t(passing - 1)].alive = false;
            g_widgetObjects[size_t(kept[0] - 1)].alive = false;
            DrawnSince();
            // A fault in the middle of all of it: nothing is asked of the client then, and all is given back at the next frame, in the combat.
            CHECK(!As("drawn-k", [] { *g_absent = 1; }) && LineWith("extensions: 'drawn-k' is disabled").find("taken back: 10 drawing requests") != std::string::npos);
            CHECK(DrawnSince() == none && At(one).change && At(group).end == 1);
            const int asked = g_combatAsked;
            Frames(1);
            Lines back = { Line('g', group, 0, 0, 1), Line('a', one, 0, 0, 1), Line('a', own, 0, 0, 1), Line('a', aimless, 0, 0, 1) };
            for (const uint64_t still : kept) back.push_back(Line('a', still, 0, 0, still == kept[0] ? 0 : 1));
            back.push_back(Line('g', keptGroup, 0, 0, 1));
            CHECK(DrawnSince() == back);
            for (const uint64_t given : { one, own, aimless, kept[1], kept[2], kept[3], kept[4] }) CHECK(!At(given).change);
            CHECK(At(group).end == 0 && At(keptGroup).end == 0 && At(two).change && At(two).change->property == WXL_ANIMATE_ALPHA && At(shared).end == 2);
            CHECK(g_combatAsked == asked + 1);
            Frames(3);
            CHECK(DrawnSince() == none && g_combatAsked == asked + 1);
            Fight(false);

            // Many of them, made and lost with their groups: what is kept stays small, and the one that stays is given back.
            g_aliveAsked = 0;
            const uint64_t stays = moving();
            CHECK(As("drawn-l", [&] {
                CHECK(api.Animation(stays, &turn) == WXL_DRAWING_DONE);
                for (int i = 0; i < 6000; ++i)
                {
                    const uint64_t passingGroup = MakeWidget("", "AnimationGroup", held), passingOne = MakeWidget("", "Alpha", passingGroup);
                    CHECK(api.Animation(passingOne, &turn) == WXL_DRAWING_DONE && api.GroupEnd(passingGroup, 1) == WXL_DRAWING_DONE);
                    g_widgetObjects[size_t(passingGroup - 1)].alive = g_widgetObjects[size_t(passingOne - 1)].alive = false;
                }
            }));
            CHECK(g_aliveAsked < 3 * 12001);
            CHECK(!As("drawn-l", [] { *g_absent = 1; }));
            const std::string line = LineWith("extensions: 'drawn-l' is disabled");
            const size_t      at   = line.find("taken back: ");
            const int         left = at == std::string::npos ? -1 : std::atoi(line.c_str() + at + 12);
            std::printf("12001 animations and groups set, %d still held at the end, %d looks for a widget\n", left, g_aliveAsked);
            CHECK(left >= 1 && left <= 512);
            Frames(1);
            CHECK(!At(stays).change);
            DrawnSince();
        }

        // ---- the start of an animation, and of a group ----
        {
            CHECK(api.Can(WXL_DRAWING_ANIMATION_STARTS) && !api.Can("animation-start"));
            const uint64_t held = newFrame(true), group = MakeWidget("", "AnimationGroup", held),
                           second = MakeWidget("", "AnimationGroup", held), fade = MakeWidget("", "Alpha", group),
                           gone = MakeWidget("", "AnimationGroup", held);
            g_widgetObjects[size_t(gone - 1)].alive = false;
            const WXL_DrawingAnimation waits = {
                sizeof waits, WXL_ANIMATE_ALPHA, 0, { 0.25f }, { 1 }, 0, 0, WXL_ANIMATION_HOLD_START, 0, 0, 0
            };
            DrawnSince();
            CHECK(As("drawn-q", [&] {
                CHECK(api.Animation(fade, &waits) == WXL_DRAWING_DONE && At(fade).change->flags == 2 && At(fade).change->from[0] == 0.25f);
                WXL_DrawingAnimation change = waits;
                change.flags = WXL_ANIMATION_HOLD_START | WXL_ANIMATION_ADD;
                CHECK(api.Animation(fade, &change) == WXL_DRAWING_DONE && At(fade).change->flags == 3);
                change = waits, change.property = WXL_ANIMATE_TURN; // refused by the client, with what was there kept
                CHECK(api.Animation(fade, &change) == WXL_DRAWING_REFUSED && At(fade).change->flags == 3);
                DrawnSince();
                CHECK(api.PlayFrom(group, 2.5f) == WXL_DRAWING_DONE && At(group).playedFrom == 2.5f &&
                      DrawnSince() == (Lines{ Line('f', group, 2500, 0, 1) }));
                CHECK(api.PlayFrom(group, 0) == WXL_DRAWING_REFUSED); // it plays
                for (const float wrong : { -0.5f, 86401.0f, NAN, INFINITY }) CHECK(api.PlayFrom(second, wrong) == WXL_DRAWING_REFUSED);
                for (const uint64_t wrong : { uint64_t(0), gone, uint64_t(1) << 40, held, fade })
                    CHECK(api.PlayFrom(wrong, 1) == WXL_DRAWING_REFUSED);
                CHECK(!At(second).plays);
                // Its OnPlay leads back here, on the group that plays now and on another.
                int inside[2] = { -1, -1 };
                g_widgetObjects[size_t(second - 1)].script = [&] {
                    g_widgetObjects[size_t(group - 1)].plays = false;
                    inside[0] = api.PlayFrom(second, 3), inside[1] = api.PlayFrom(group, 4);
                };
                CHECK(api.PlayFrom(second, 86400) == WXL_DRAWING_DONE && inside[0] == WXL_DRAWING_REFUSED &&
                      inside[1] == WXL_DRAWING_DONE && At(group).playedFrom == 4);
            }));
            int answers = 1;
            CHECK(OnThread([&] { answers = api.PlayFrom(group, 0) + api.Can(WXL_DRAWING_ANIMATION_STARTS); }) && answers == 0 &&
                  g_drawWrong == 0);
            // An addon, in a combat, on a protected frame: as Play. The OnPlay ends the extension that asked: the play goes on.
            Fight(true);
            const auto stop = [&] { g_widgetObjects[size_t(group - 1)].plays = false; };
            const int  notices = g_blocked;
            stop();
            CHECK(AskedBy(addon, "drawn-q", "play", group, 1500, 0) == "1.0" && At(group).playedFrom == 1.5f && g_blocked == notices);
            stop();
            g_widgetObjects[size_t(group - 1)].script = [&]
            { CHECK(Call("TD_drawn-q", { fakelua::String("fault"), At(held).object, fakelua::Number(0), fakelua::Number(0) }).raised); };
            DrawnSince();
            CHECK(AskedBy(nullptr, "drawn-q", "play", group, 7000, 0) == "1.0");
            CHECK(At(group).plays && At(group).playedFrom == 7 &&
                  LineWith("extensions: 'drawn-q' is disabled").find("taken back: 1 drawing requests") != std::string::npos);
            Frames(1);
            CHECK(!At(fade).change && At(group).plays && api.PlayFrom(second, 1) == WXL_DRAWING_REFUSED);
            Fight(false);
            Frames(2);
            DrawnSince();
        }

        // ---- texts, looks and scales: a flat frame and a scale are blocked and wait, the rest is a look ----
        {
            CHECK(api.Can(WXL_DRAWING_TEXT) && api.Can(WXL_DRAWING_LOOKS) && api.Can(WXL_DRAWING_SCALE) && !api.Can("look") && !api.Can("texts"));
            const uint64_t held = newFrame(true), plain = newFrame(false), art = MakeWidget("", "Texture", held), text = MakeWidget("", "FontString", held),
                           moves = MakeWidget("", "Alpha", art), gone = MakeWidget("", "FontString", held);
            // For the refusals.
            const uint64_t words[] = { MakeWidget("", "FontString", held), MakeWidget("", "FontString", held), MakeWidget("", "FontString", held) };
            const uint64_t looks[] = { MakeWidget("", "Texture", held), newFrame(false) }, scaled = MakeWidget("", "Texture", held);
            const WXL_DrawingText two = { sizeof two, 2, 1.5f, 10, 5, 0 };
            g_widgetObjects[size_t(gone - 1)].alive = false;
            DrawnSince();
            CHECK(As("drawn-m", [&] {
                struct
                {
                    WXL_DrawingText known;
                    uint32_t        later[4];
                } longer = { two, { ~0u, ~0u, ~0u, ~0u } };
                longer.known.structSize = sizeof longer;
                CHECK(api.Text(text, &longer.known) == WXL_DRAWING_DONE && At(text).text);
                const ext_drawing_text got = At(text).text.value_or(ext_drawing_text{});
                CHECK(got.struct_size == sizeof got && got.max_lines == 2 && got.scale == 1.5f && got.fade_start == 10 && got.fade_length == 5 && got.flags == 0);
                CHECK(api.Text(text, nullptr) == WXL_DRAWING_DONE && !At(text).text && api.Text(text, &two) == WXL_DRAWING_DONE);
                CHECK(api.Look(plain, WXL_LOOK_OWN_ALPHA | WXL_LOOK_FLAT) == WXL_DRAWING_DONE && At(plain).look == 3 && api.Look(plain, 0) == WXL_DRAWING_DONE && At(plain).look == 0);
                CHECK(api.Look(art, WXL_LOOK_OWN_ALPHA | WXL_LOOK_WHOLE_PIXELS) == WXL_DRAWING_DONE && At(art).look == 5 && api.Look(text, 4) == WXL_DRAWING_DONE);
                CHECK(api.Scale(art, 0.25f) == WXL_DRAWING_DONE && At(art).ownScale == 0.25f && api.Scale(text, 100) == WXL_DRAWING_DONE && api.Scale(text, 1) == WXL_DRAWING_DONE);
                CHECK(DrawnSince() == (Lines{ Line('x', text, 1, 2, 1), Line('x', text, 0, 0, 1), Line('x', text, 1, 2, 1), Line('k', plain, 0, 3, 1), Line('k', plain, 0, 0, 1),
                                              Line('k', art, 0, 5, 1), Line('k', text, 0, 4, 1), Line('z', art, 250, 0, 1), Line('z', text, 100000, 0, 1), Line('z', text, 1000, 0, 1) }));

                // A refusal does not forget what is held: nothing is set on these again, and the end puts them back. By a size, a flag, the
                // client.
                WXL_DrawingText wrong[3] = { two, two, two };
                wrong[0].structSize = sizeof two - 4, wrong[1].flags = 1, wrong[2].fadeLength = 0;
                for (int i = 0; i < 3; ++i) CHECK(api.Text(words[i], &two) == WXL_DRAWING_DONE);
                CHECK(api.Look(looks[0], 1) == WXL_DRAWING_DONE && api.Look(looks[1], 1) == WXL_DRAWING_DONE && api.Scale(scaled, 2) == WXL_DRAWING_DONE);
                DrawnSince();
                CHECK(api.Text(words[0], &wrong[0]) == WXL_DRAWING_REFUSED && api.Text(words[1], &wrong[1]) == WXL_DRAWING_REFUSED && api.Look(looks[0], 8) == WXL_DRAWING_REFUSED && DrawnSince() == none);
                CHECK(api.Text(words[2], &wrong[2]) == WXL_DRAWING_REFUSED && api.Look(looks[1], WXL_LOOK_WHOLE_PIXELS) == WXL_DRAWING_REFUSED && api.Look(looks[0], WXL_LOOK_FLAT) == WXL_DRAWING_REFUSED);
                for (const float bad : { 0.0f, -1.0f, 101.0f, NAN }) CHECK(api.Scale(scaled, bad) == WXL_DRAWING_REFUSED);
                for (const uint64_t dead : { uint64_t(0), gone, uint64_t(1) << 40, moves })
                    CHECK(api.Text(dead, &two) == WXL_DRAWING_REFUSED && api.Text(dead, nullptr) == WXL_DRAWING_REFUSED && api.Look(dead, 1) == WXL_DRAWING_REFUSED && api.Scale(dead, 2) == WXL_DRAWING_REFUSED);
                CHECK(api.Text(art, &two) == WXL_DRAWING_REFUSED && api.Text(held, &two) == WXL_DRAWING_REFUSED && api.Scale(held, 2) == WXL_DRAWING_REFUSED);
                CHECK(At(words[2]).text && At(looks[0]).look == 1 && At(looks[1]).look == 1 && At(scaled).ownScale == 2);
            }));
            int answers = 1;
            CHECK(OnThread([&] { answers = api.Text(text, nullptr) + api.Look(art, 0) + api.Scale(art, 1) + api.Can(WXL_DRAWING_LOOKS); }) && answers == 0 && g_drawWrong == 0);

            // An addon in a combat: a flat frame, made or taken away, and a scale are blocked on what is protected, and then nothing is
            // done.
            const uint64_t flat = newFrame(true), other = newFrame(true), high = newFrame(false), lost = newFrame(false);
            const uint64_t taken = MakeWidget("", "Texture", plain), size = MakeWidget("", "FontString", plain);
            CHECK(As("drawn-m", [&] {
                CHECK(api.Look(flat, 3) == WXL_DRAWING_DONE && api.Look(other, 2) == WXL_DRAWING_DONE && api.Look(high, 3) == WXL_DRAWING_DONE && api.Look(lost, 3) == WXL_DRAWING_DONE);
                CHECK(api.Scale(taken, 3) == WXL_DRAWING_DONE && api.Scale(size, 4) == WXL_DRAWING_DONE);
            }));
            Fight(true);
            int notices = g_blocked;
            CHECK(AskedBy(addon, "drawn-m", "look", held, 0, 3) == "-1.0" && AskedBy(addon, "drawn-m", "look", flat, 0, 1) == "-1.0" && AskedBy(addon, "drawn-m", "look", flat, 0, 0) == "-1.0");
            CHECK(AskedBy(addon, "drawn-m", "scale", art, 2000, 0) == "-1.0" && AskedBy(addon, "drawn-m", "scale", scaled, 1000, 0) == "-1.0" && g_blocked == notices + 5);
            CHECK(At(held).look == 0 && At(flat).look == 3 && At(art).ownScale == 0.25f && At(scaled).ownScale == 2);
            // The rest is a look, on the same frames; and what is not protected is free.
            CHECK(AskedBy(addon, "drawn-m", "look", held, 0, 1) == "1.0" && AskedBy(addon, "drawn-m", "look", flat, 0, 2) == "1.0" && AskedBy(addon, "drawn-m", "look", flat, 0, 3) == "1.0");
            CHECK(AskedBy(addon, "drawn-m", "text", text, 1, 3) == "1.0" && At(text).text->max_lines == 3 && AskedBy(addon, "drawn-m", "look", art, 0, 1) == "1.0");
            CHECK(AskedBy(addon, "drawn-m", "scale", size, 5000, 0) == "1.0" && AskedBy(addon, "drawn-m", "look", high, 0, 3) == "1.0" && g_blocked == notices + 5);

            // A fault in the combat. At the next frame the looks go, the flat ones but for that; those and the scales wait on every frame.
            DrawnSince();
            CHECK(!As("drawn-m", [] { *g_absent = 1; }) && LineWith("extensions: 'drawn-m' is disabled").find("taken back: 17 drawing requests") != std::string::npos);
            CHECK(DrawnSince() == none);
            g_widgetObjects[size_t(lost - 1)].alive = false;
            int asked = g_combatAsked;
            Frames(1);
            CHECK(DrawnSince() == (Lines{ Line('k', held, 0, 0, 1), Line('k', art, 0, 0, 1), Line('x', text, 0, 0, 1), Line('k', text, 0, 0, 1), Line('x', words[0], 0, 0, 1), Line('x', words[1], 0, 0, 1),
                                          Line('x', words[2], 0, 0, 1), Line('k', looks[0], 0, 0, 1), Line('k', looks[1], 0, 0, 1), Line('k', flat, 0, 2, 1), Line('k', high, 0, 2, 1), Line('k', lost, 0, 2, 0) }));
            CHECK(At(flat).look == 2 && At(other).look == 2 && At(high).look == 2 && At(art).ownScale == 0.25f && At(size).ownScale == 5);
            Frames(4);
            CHECK(DrawnSince() == none && g_combatAsked == asked + 5);
            // Meanwhile another takes the place of two of them, and is blocked on a third, which waits as before.
            CHECK(AskedBy(addon, "drawn-n", "look", high, 0, 1) == "1.0" && AskedBy(addon, "drawn-n", "scale", taken, 7000, 0) == "1.0" && AskedBy(addon, "drawn-n", "look", flat, 0, 1) == "-1.0");
            DrawnSince();
            Fight(false);
            Frames(1);
            CHECK(DrawnSince() == (Lines{ Line('z', art, 1000, 0, 1), Line('z', scaled, 1000, 0, 1), Line('k', flat, 0, 0, 1), Line('k', other, 0, 0, 1), Line('z', size, 1000, 0, 1) }));
            CHECK(At(flat).look == 0 && At(high).look == 1 && At(taken).ownScale == 7);
            asked = g_combatAsked;
            Frames(3);
            CHECK(DrawnSince() == none && g_combatAsked == asked);

            // ---- the flags of one look by two extensions: the last one holds all of them, and out of a combat nothing waits ----
            const uint64_t both = newFrame(false), mine = newFrame(true), line = MakeWidget("", "FontString", mine);
            CHECK(As("drawn-n", [&] { api.Look(both, WXL_LOOK_FLAT), api.Look(mine, 3), api.Scale(line, 2), api.Text(line, &two); }));
            CHECK(As("drawn-a", [&] { CHECK(api.Look(both, WXL_LOOK_OWN_ALPHA) == WXL_DRAWING_DONE && At(both).look == 1 && api.Look(high, 2) == WXL_DRAWING_DONE && api.Scale(taken, 8) == WXL_DRAWING_DONE); }));
            DrawnSince();
            CHECK(!As("drawn-n", [] { *g_absent = 1; }) && LineWith("extensions: 'drawn-n' is disabled").find("taken back: 3 drawing requests") != std::string::npos);
            Frames(1);
            CHECK(DrawnSince() == (Lines{ Line('k', mine, 0, 0, 1), Line('x', line, 0, 0, 1), Line('z', line, 1000, 0, 1) }));
            CHECK(At(both).look == 1 && At(high).look == 2 && At(taken).ownScale == 8 && At(mine).look == 0 && At(line).ownScale == 1 && !At(line).text);

            // What the first had asked for is not the other's: its end in a combat has no flat frame to wait for, and never makes one.
            const uint64_t once = newFrame(true);
            CHECK(As("drawn-a", [&] { CHECK(api.Look(once, WXL_LOOK_FLAT) == WXL_DRAWING_DONE && At(once).look == 2); }));
            CHECK(As("drawn-p", [&] { CHECK(api.Look(once, WXL_LOOK_OWN_ALPHA) == WXL_DRAWING_DONE && At(once).look == 1); }));
            CHECK(DrawnSince() == (Lines{ Line('k', once, 0, 2, 1), Line('k', once, 0, 1, 1) }));
            Fight(true);
            CHECK(!As("drawn-p", [] { *g_absent = 1; }) && LineWith("extensions: 'drawn-p' is disabled").find("taken back: 1 drawing requests") != std::string::npos);
            Frames(1);
            CHECK(DrawnSince() == (Lines{ Line('k', once, 0, 0, 1) }) && At(once).look == 0);
            Frames(3);
            Fight(false);
            Frames(2);
            CHECK(DrawnSince() == none && At(once).look == 0);

            // Many of them, made and lost.
            g_aliveAsked = 0;
            const uint64_t stays = MakeWidget("", "FontString", plain);
            CHECK(As("drawn-o", [&] {
                CHECK(api.Text(stays, &two) == WXL_DRAWING_DONE);
                for (int i = 0; i < 4000; ++i)
                {
                    const uint64_t passing = MakeWidget("", "FontString", plain);
                    CHECK(api.Text(passing, &two) == WXL_DRAWING_DONE && api.Look(passing, 1) == WXL_DRAWING_DONE && api.Scale(passing, 2) == WXL_DRAWING_DONE);
                    g_widgetObjects.back().alive = false;
                }
            }));
            CHECK(g_aliveAsked < 3 * 12001);
            CHECK(!As("drawn-o", [] { *g_absent = 1; }));
            const std::string said = LineWith("extensions: 'drawn-o' is disabled");
            const size_t      at   = said.find("taken back: ");
            const int         left = at == std::string::npos ? -1 : std::atoi(said.c_str() + at + 12);
            std::printf("12001 texts, looks and scales set, %d still held at the end, %d looks for a widget\n", left, g_aliveAsked);
            CHECK(left >= 1 && left <= 512);
            Frames(1);
            CHECK(!At(stays).text);
            DrawnSince();
        }

        // ---- two extensions on one thing: the last one holds ----
        {
            const uint64_t both = newFrame(false), taken = newFrame(false), art = MakeWidget("", "Texture", both);
            CHECK(As("drawn-d", [&] { api.Clip(both, 1), api.Level(both, 30, 1), api.SubLevel(art, 3), api.Clip(taken, 1); }));
            CHECK(As("drawn-a", [&] { api.Clip(both, 2), api.SubLevel(art, 4), api.Clip(taken, 0), api.Clip(art, 1); }));
            // A request that is refused takes no one's place.
            CHECK(As("drawn-a", [&] { CHECK(api.Level(both, -5, 1) == WXL_DRAWING_REFUSED); }));
            DrawnSince();
            g_widgetObjects[size_t(both - 1)].level = 35; // a script moved it since
            CHECK(!As("drawn-d", [] { *g_absent = 1; }) && Logged("extensions: 'drawn-d' is disabled") && Logged("taken back: 1 drawing requests"));
            CHECK(DrawnSince() == none); // not in the middle of the fault
            Frames(3);
            // The end of the first: the level it alone had set, whose ties come back at the level the frame has now. The rest is
            // the other's, or was put back by it.
            CHECK(DrawnSince() == (Lines{ Line('l', both, 0, 4, 1) }) && At(both).ties == 0 && At(both).level == 35 && At(both).clip == 2 && At(art).subLevel == 4 && At(taken).clip == 0);
        }

        // ---- a fault in the middle of an addon's script, in a combat ----
        {
            const uint64_t held = newFrame(true), plain = newFrame(false), other = newFrame(false), free = newFrame(false), art = MakeWidget("", "Texture", held);
            CHECK(As("drawn-c", [&] {
                api.Clip(held, 3), api.Level(held, 50, 1), api.SubLevel(art, 6), api.Clip(other, 1), api.Level(other, 60, 2), api.Level(free, 70, 0);
            }));
            Fight(true);
            // Blocked just before the end: no trace of it in what is put back, but for the clipping the extension had set itself.
            CHECK(AskedBy(addon, "drawn-c", "level", held, 90, 3) == "-1.0" && AskedBy(addon, "drawn-c", "clip", held, 0, 0) == "-1.0");
            DrawnSince();
            CHECK(AskedBy(addon, "drawn-c", "fault", plain, 0, 1).find("error") == 0 && Logged("extensions: 'drawn-c' is disabled") &&
                  Logged("taken back: 6 drawing requests"));
            CHECK(DrawnSince() == (Lines{ Line('c', plain, 0, 1, 1, addon) }) && AskedBy(addon, "drawn-c", "clip", other, 0, 4).find("-1") == std::string::npos);
            CHECK(DrawnSince() == none && At(other).clip == 1);
            const int asked = g_combatAsked;
            // The look at the next frame. Clipping and levels wait, on every frame: with no taint the client would do them now.
            Frames(1);
            CHECK(DrawnSince() == (Lines{ Line('s', art, 0, 0, 1) }) && At(art).subLevel == 0);
            Frames(4);
            CHECK(DrawnSince() == none && g_combatAsked == asked + 5 && At(held).clip == 3 && At(plain).clip == 1);
            // Meanwhile another takes the place of one of them; it is blocked on another, which waits as before.
            CHECK(AskedBy(addon, "drawn-a", "clip", other, 0, 6) == "1.0" && AskedBy(addon, "drawn-a", "clip", held, 0, 2) == "-1.0");
            DrawnSince();
            Fight(false);
            Frames(1);
            CHECK(DrawnSince() == (Lines{ Line('c', held, 0, 0, 1), Line('l', held, 0, 4, 1), Line('c', plain, 0, 0, 1), Line('l', other, 0, 4, 1) }));
            CHECK(At(held).clip == 0 && At(held).ties == 0 && At(held).level == 50 && At(other).clip == 6 && At(other).ties == 0 && At(free).level == 70);
            const int last = g_combatAsked;
            Frames(5);
            CHECK(DrawnSince() == none && g_combatAsked == last); // nothing left: the client is not asked
        }

        // ---- an extension that faults on a thread of its own while its code runs on the main one ----
        {
            const uint64_t frame = newFrame(false);
            As("drawn-g", [&] {
                CHECK(api.Clip(frame, 1) == WXL_DRAWING_DONE);
                CHECK(OnThread([] { As("drawn-g", [] { *g_absent = 1; }); }) && Logged("extensions: 'drawn-g' is disabled"));
                DrawnSince();
                CHECK(api.Clip(frame, 2) == WXL_DRAWING_REFUSED && api.Level(frame, 5, 1) == WXL_DRAWING_REFUSED && DrawnSince() == none);
            });
            CHECK(DrawnSince() == none);
            Frames(2);
            CHECK(DrawnSince() == (Lines{ Line('c', frame, 0, 0, 1) }) && At(frame).clip == 0);
        }

        // ---- many widgets, made and lost ----
        {
            g_aliveAsked = 0;
            const uint64_t kept = newFrame(false);
            CHECK(As("drawn-b", [&] {
                CHECK(api.Clip(kept, 1) == WXL_DRAWING_DONE);
                for (int i = 0; i < 6000; ++i)
                {
                    const uint64_t passing = MakeWidget("", "Frame");
                    api.Clip(passing, 1), api.Level(passing, 2, 1);
                    g_widgetObjects.back().alive = false;
                }
            }));
            CHECK(g_drawCalls.size() == 12001 && g_aliveAsked < 3 * 12001);
            DrawnSince();
            CHECK(!As("drawn-b", [] { *g_absent = 1; }));
            const std::string line = LineWith("extensions: 'drawn-b' is disabled");
            const size_t      at   = line.find("taken back: ");
            const int         left = at == std::string::npos ? -1 : std::atoi(line.c_str() + at + 12);
            std::printf("12001 things set, %d still held at the end, %d looks for a widget\n", left, g_aliveAsked);
            CHECK(left >= 1 && left <= 512);
            Frames(1);
            CHECK(At(kept).clip == 0);
            DrawnSince();
        }

        // ---- the corners of a texture: a look, never blocked, and at rest again at the end of the extension ----
        {
            CHECK(api.Can(WXL_DRAWING_CORNERS) && !api.Can("corner") && Count("wxl-drawing: corners: yes") == 1);
            const uint64_t held = newFrame(true), art = MakeWidget("", "Texture", held), rest = MakeWidget("", "Texture", held),
                           other = MakeWidget("", "Texture", held), mine = MakeWidget("", "Texture", held),
                           text = MakeWidget("", "FontString", held), gone = MakeWidget("", "Texture", held);
            g_widgetObjects[size_t(gone - 1)].alive = false;
            const std::vector<float> bent = { 1, 2, -3, 4.5f, 5, -10000, 10000, 8 };
            const float              zeros[8] = { 0, -0.0f };
            const uint64_t           zeroed   = MakeWidget("", "Texture", held);
            DrawnSince();
            CHECK(As("drawn-r", [&] {
                // Every number at its place, and copied.
                {
                    std::vector<float> given = bent;
                    CHECK(api.Corners(art, given.data()) == WXL_DRAWING_DONE);
                    std::fill(given.begin(), given.end(), 77.0f);
                }
                CHECK(At(art).corners == bent && DrawnSince() == (Lines{ Line('q', art, 1, 1, 1) }));
                // What is refused leaves the shape there was.
                for (const float wrong : { NAN, INFINITY, -INFINITY, 10001.0f, -10001.0f })
                    for (size_t i = 0; i < 8; ++i)
                    {
                        std::vector<float> bad = bent;
                        bad[i]                 = wrong;
                        CHECK(api.Corners(art, bad.data()) == WXL_DRAWING_REFUSED);
                    }
                for (const uint64_t wrong : { uint64_t(0), gone, uint64_t(1) << 40, held, text })
                    CHECK(api.Corners(wrong, bent.data()) == WXL_DRAWING_REFUSED && api.Corners(wrong, nullptr) == WXL_DRAWING_REFUSED);
                CHECK(At(art).corners == bent);
                // Null and eight zeros are the stock shape: nothing to put back.
                CHECK(api.Corners(rest, bent.data()) == WXL_DRAWING_DONE && api.Corners(rest, nullptr) == WXL_DRAWING_DONE &&
                      At(rest).corners.empty());
                CHECK(api.Corners(zeroed, bent.data()) == WXL_DRAWING_DONE && api.Corners(zeroed, zeros) == WXL_DRAWING_DONE &&
                      At(zeroed).corners.empty());
                CHECK(api.Corners(other, bent.data()) == WXL_DRAWING_DONE);
            }));
            int answers = 1;
            CHECK(OnThread([&] { answers = api.Corners(art, nullptr) + api.Can(WXL_DRAWING_CORNERS); }) && answers == 0 &&
                  g_drawWrong == 0 && Logged("drawing: Corners called by 'core' off the main thread: refused"));
            // Another extension takes the place of the first on one of them.
            const float theirs[8] = { 9 };
            CHECK(As("drawn-a", [&] { CHECK(api.Corners(other, theirs) == WXL_DRAWING_DONE); }));
            // An addon's script, in a combat, on a protected frame: as a turn.
            Fight(true);
            const int notices = g_blocked;
            CHECK(AskedBy(addon, "drawn-r", "corners", mine, 12, 0) == "1.0" && At(mine).corners[0] == 12 && g_blocked == notices);
            CHECK(Call("WxlDrawing_Corners", { At(rest).object, fakelua::Number(1), fakelua::Number(2) }).Printed() == "'done'" &&
                  At(rest).corners == std::vector<float>({ 1, 2, 0, 0, 0, 0, 0, 0 }));
            CHECK(Call("WxlDrawing_Corners", { At(rest).object }).Printed() == "'done'" && At(rest).corners.empty());
            DrawnSince();
            // Numbers that cannot be read: the fault of the extension, and the client is not asked.
            const int asked = g_cornersAsked;
            CHECK(!As("drawn-r", [&] { api.Corners(art, reinterpret_cast<const float*>(uintptr_t(16))); }) && DrawnSince() == none &&
                  g_cornersAsked == asked);
            CHECK(LineWith("extensions: 'drawn-r' is disabled").find("taken back: 2 drawing requests") != std::string::npos);
            Frames(1);
            // In the combat already, and what is another's stays.
            CHECK(DrawnSince() == (Lines{ Line('q', art, 0, 0, 1), Line('q', mine, 0, 0, 1) }));
            CHECK(At(art).corners.empty() && At(mine).corners.empty() && At(other).corners[0] == 9);
            Fight(false);
            Frames(2);
            CHECK(DrawnSince() == none);
        }

        // ---- a reload with an end that waits: all of it went with the widgets ----
        {
            const uint64_t waits = newFrame(false);
            CHECK(As("drawn-a", [&] { CHECK(api.Clip(waits, 1) == WXL_DRAWING_DONE); }));
            Fight(true);
            CHECK(!As("drawn-a", [] { *g_absent = 1; }));
            Frames(2);
            BuildInterface(2, { "SHOW", "HIDE" }, "Interface\\FrameXML\\FrameXML.toc");
            DrawnSince();
            Fight(false);
            const int asked = g_combatAsked;
            Frames(3);
            CHECK(DrawnSince() == none && g_combatAsked == asked);
        }

        // ---- the client closes: what is set goes with its tables, which are not called again ----
        {
            const uint64_t last = newFrame(false);
            CHECK(As("drawn-f", [&] { CHECK(api.Clip(last, 1) == WXL_DRAWING_DONE); }));
            DrawnSince();
            g_stage(3);
            CHECK(Logged("extensions: 'drawn-f' ends; taken back: 1 drawing requests") && DrawnSince() == none);
            PoisonTables();
            CHECK(api.Clip(last, 1) == WXL_DRAWING_REFUSED && api.Level(last, 1, 0) == WXL_DRAWING_REFUSED && api.SubLevel(last, 1) == WXL_DRAWING_REFUSED &&
                  !api.Can(WXL_DRAWING_CLIPPING) && !api.Can(WXL_DRAWING_PICTURES) && !api.Can(WXL_DRAWING_TURNS) &&
                  api.Picture(last, nullptr) == WXL_DRAWING_REFUSED && api.Turn(last, 0, 0, 0) == WXL_DRAWING_REFUSED);
            CHECK(!api.Can(WXL_DRAWING_MASKS) && !api.Can(WXL_DRAWING_EFFECTS) && !api.Can(WXL_DRAWING_OWN_DRAWING) && api.Masks(last, nullptr, 0) == WXL_DRAWING_REFUSED &&
                  api.Effect(last, nullptr) == WXL_DRAWING_REFUSED && api.OwnDrawing(last, 1) == WXL_DRAWING_REFUSED);
            CHECK(!api.Can(WXL_DRAWING_ANIMATIONS) && api.Animation(last, nullptr) == WXL_DRAWING_REFUSED && api.GroupEnd(last, 0) == WXL_DRAWING_REFUSED);
            CHECK(!api.Can(WXL_DRAWING_TEXT) && !api.Can(WXL_DRAWING_LOOKS) && !api.Can(WXL_DRAWING_SCALE) && api.Text(last, nullptr) == WXL_DRAWING_REFUSED &&
                  api.Look(last, 0) == WXL_DRAWING_REFUSED && api.Scale(last, 1) == WXL_DRAWING_REFUSED);
            CHECK(!api.Can(WXL_DRAWING_CORNERS) && api.Corners(last, nullptr) == WXL_DRAWING_REFUSED);
            Frames(2);
            g_stop();
            CHECK(g_trapped == 0 && g_drawWrong == 0 && FreeLibrary(g_dll));
        }
    }

    void Number(std::string& to, uint64_t value, int bytes)
    {
        for (int i = 0; i < bytes; ++i) to += static_cast<char>(value >> (8 * i));
    }
    std::string ListBytes(std::initializer_list<ext_look_choice> list)
    {
        std::string out(1, static_cast<char>(list.size()));
        for (const ext_look_choice& c : list) Number(out, c.option, 4), Number(out, c.choice, 4);
        return out;
    }

    /// The extension that carries the characters' choices (0x52D, 0x52E, 0x52F), given by path: its lists reach the
    /// client's table before the characters come, and a new character's choices go before the client asks for it.
    int LooksGiven(const std::string& path)
    {
        if (path.empty() || GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES)
        {
            std::printf("no extension given: skipped\n");
            return 77;
        }
        const size_t      slash = path.find_last_of("\\/");
        const std::string name  = path.substr(slash + 1, path.size() - slash - 5);
        Stage(name, path, ReadFile(path.substr(0, slash) + "\\wxl.json"));
        StageLooked("looked-panel");
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        CHECK(Logged("extensions: loaded '" + name + "'") && Logged("found, the lists go to it"));
        BuildInterface(1, { "SHOW", "HIDE" }, "Interface\\GlueXML\\GlueXML.toc");
        g_frame();
        CHECK(g_lookLists.empty() && g_sent.empty());

        // A list the client does not take, as one without newer looks: said, and the next message is handed as usual.
        g_connected = true;
        std::string refused(1, 1);
        Number(refused, 0x44, 8), refused += ListBytes({ { 10, 100 } });
        CHECK(Receive(0x52E, refused) == 1 && Logged("1 refused by it") && g_lookLists.empty());
        g_looksRead = true;
        CHECK(Receive(0x52E, refused) == 1 && g_lookLists[0x44].entries.size() == 1);

        // The selection screen: two characters, then a list again without the second.
        std::string both(1, 2);
        Number(both, 0x11, 8), both += ListBytes({ { 10, 101 }, { 20, 201 } });
        Number(both, 0x22, 8), both += ListBytes({ { 30, 301 } });
        CHECK(Receive(0x52E, both) == 1);
        CHECK(g_lookLists[0x44].entries.empty() && g_lookLists[0x11].entries.size() == 2 && g_lookLists[0x11].entries[1].option == 20 &&
              g_lookLists[0x11].entries[1].choice == 201 && g_lookLists[0x22].entries.size() == 1 && g_lookLists[0x22].entries[0].choice == 301);
        CHECK(Logged("2 character(s) with choices; look service: 2 set, 1 cleared"));
        // The characters come after their lists: the first look each shows is that of its list. One of them has a
        // 3.3.5 model, which changes nothing for the extension.
        g_lookCharacters[0x11] = { true, 1, 10, 1, 8 };
        g_lookCharacters[0x22] = { false, 0, 2, 0, 1 };
        ShowLook(0x11);
        ShowLook(0x22);
        CHECK(g_lookNews.size() == 1 && g_lookNews[0].second == g_lookLists[0x11].revision);
        LookFrame();
        const uint32_t before = g_lookRevision;
        CHECK(Receive(0x52E, both) == 1 && g_lookRevision == before); // the same again: nothing changes
        std::string one(1, 1);
        Number(one, 0x11, 8), one += ListBytes({ { 10, 101 }, { 20, 201 } });
        CHECK(Receive(0x52E, one) == 1 && g_lookLists[0x22].entries.empty() && g_lookLists[0x11].entries.size() == 2);

        // The world: a player that comes into view, then its list changed, then none.
        std::string player;
        Number(player, 0x33, 8);
        CHECK(Receive(0x52F, player + ListBytes({ { 10, 100 }, { 30, 301 } })) == 1 && g_lookLists[0x33].entries.size() == 2);
        g_lookCharacters[0x33] = { true, 1, 10, 0, 2 };
        ShowLook(0x33);
        CHECK(g_lookNews.size() == 1 && g_lookNews[0].second == g_lookLists[0x33].revision);
        LookFrame();
        CHECK(Receive(0x52F, player + ListBytes({ { 10, 101 } })) == 1 && g_lookLists[0x33].entries.size() == 1 && g_lookLists[0x33].entries[0].choice == 101);
        CHECK(Receive(0x52F, player + ListBytes({})) == 1 && g_lookLists[0x33].entries.empty());

        // A new character: the panel's list on the creation screen, an option left to the choice, an entry left out.
        const WXL_CharacterLookApi* api    = LooksFoundBy("looked-panel");
        const WXL_LookChoice        list[] = { { 0, 301 }, { 10, 101 }, { 0, 400 } };
        g_lookCharacters[0] = { true, 1, 10, 1, 8 };
        CHECK(api && As("looked-panel", [&] { api->Set(WXL_LOOK_SUBJECT_CREATION, list, 3, "panel"); }));
        g_create();
        CHECK(g_sent.size() == 1 && g_sent[0].opcode == 0x52D &&
              g_sent[0].body == std::string("\x01\x0A\x08\x01", 4) + ListBytes({ { 10, 101 }, { 30, 301 } }));
        // The same screen with a 3.3.5 model: the list is kept, nothing is sent.
        g_lookCharacters[0] = { false, 0, 10, 1, 8 };
        g_create();
        CHECK(g_sent.size() == 1 && Logged("the look service draws no retail character on the creation screen"));

        // The connection ends: its lists are taken back, the panel's is not.
        g_connected = false;
        for (int i = 0; i < 3; ++i) LookFrame();
        for (const auto& [subject, kept] : g_lookLists) CHECK(kept.entries.empty() == (subject != 0));
        CHECK(!Logged("is disabled") && g_lookWrong == 0);
        g_stage(3);
        CHECK(!GetModuleHandleA((name + ".dll").c_str()) && !g_lookShown);
        PoisonTables();
        g_stop();
        CHECK(g_trapped == 0);
        return 0;
    }

    void FaultStoredW(const std::string& closed)
    {
        if (closed != "stored-y") return;
        g_firstGone = !GetModuleHandleA("stored-y.dll");
        const auto fault = Export<int (*)()>("stored-w", "Test_FaultOnThread");
        g_faultStatus    = fault ? fault() : -3;
    }

    void UnloadFault()
    {
        for (const char* name : { "stored-l", "stored-w", "stored-y" }) StageStored(name);
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        // stored-l faulted on a thread of its own before its load returned: disabled, not loaded, not counted.
        CHECK(Has(LineWith("extensions: 'stored-l' is disabled: an access violation"),
                  "; what it holds is taken back on the main thread"));
        CHECK(!Logged("extensions: loaded 'stored-l'") && Logged("extensions: loaded 'stored-w'") &&
              Logged("extensions: loaded 'stored-y'") && Logged("extensions: 2 loaded at engine start"));
        Frame();
        CHECK(Has(LineWith("extensions: 'stored-l', disabled on another thread: taken back: "), "1 redirects, 1 providers"));
        // stored-y goes first. Once its DLL is freed, stored-w faults on a thread of its own: the unload is past its
        // late take-back, and stored-w must still be freed.
        g_onClose = &FaultStoredW;
        g_stage(3);
        g_onClose = nullptr;
        CHECK(g_faultStatus == WXL_E_EXPIRED);
        CHECK(Has(LineWith("extensions: 'stored-w' is disabled: an access violation"),
                  "; what it holds is taken back on the main thread"));
        CHECK(g_firstGone);
        CHECK(!GetModuleHandleA("stored-w.dll") && !GetModuleHandleA("stored-l.dll") && !GetModuleHandleA("stored-y.dll"));
        CHECK(Logged("extensions: 3 unloaded, the last loaded first"));
        // What it held was taken back at its end, on the main thread.
        CHECK(Has(LineWith("extensions: 'stored-w' ends; taken back: "), "1 redirects, 1 providers"));
        WorldTable* t = TableNamed("stored-w");
        CHECK(t && !t->open && t->closes == 1 && g_offThread == 0);
        g_stop();
        CHECK(FreeLibrary(g_dll));
    }

    // ---- a fault of the client's own, inside a function an extension called ----

    bool g_pushFaults = false;
    void FaultingPush(void* state, double value)
    {
        if (g_pushFaults) *g_absent = 1;
        fakelua::PushNumber(state, value);
    }

    /// The child of ClientFault. A script error and a fault of an extension first: both are held as before. Then the
    /// client faults inside a function an extension called from its script function, a file read or a push: the
    /// fault is the client's, nothing catches it and this process ends there.
    void ClientFaultChild(bool push)
    {
        g_archive["Data\\note.txt"] = "hello";
        StageScripted("scripted-a");
        StageScripted("scripted-b");
        g_lua.push_number = &FaultingPush;
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        BuildInterface(1, { "SHOW" }, "Interface\\GlueXML\\GlueXML.toc");
        CHECK(Call("TA_Fail", { fakelua::String("boom") }).Printed() == "error Test.lua:7: boom");
        CHECK(Call("TB_Crash").raised && Logged("extensions: 'scripted-b' is disabled: an access violation"));
        CHECK(Call("TA_ReadFile", { fakelua::String("Data\\note.txt"), fakelua::Number(64) }).Printed() == "0.0,'hello'");
        std::printf("the client faults now, %d failure(s) before\n", g_failures);
        if (push)
        {
            g_pushFaults = true;
            Call("TA_Add", { fakelua::Number(2), fakelua::Number(3) });
        }
        else
        {
            g_readFaults = true;
            Call("TA_ReadFile", { fakelua::String("Data\\note.txt"), fakelua::Number(64) });
        }
        std::printf("FAIL the fault of the client was caught\n");
        ExitProcess(3);
    }

    /// The child of EntitiesClientFault: the client faults inside a function of a table an extension called from its
    /// life handler. The fault is the client's: nothing catches it and this process ends there.
    void EntitiesClientFaultChild()
    {
        StageEntities("entities-a");
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        WorldEnter(1);
        Frame({ kSelf });
        FaultIn("entities-a", 4);
        g_getFaults = true;
        std::printf("the client faults now\n");
        Leave({ kSelf });
        std::printf("FAIL the fault of the client was caught\n");
        ExitProcess(3);
    }

    /// Runs this program again in `mode` and answers its exit code; 0xFFFFFFFF when it did not end in a minute.
    DWORD RunChild(const std::string& mode, const std::string& dll, const std::string& root)
    {
        char self[MAX_PATH] = {};
        GetModuleFileNameA(nullptr, self, MAX_PATH);
        std::string command = std::string("\"") + self + "\" " + mode + " \"" + dll + "\" \"" + g_built + "\" \"" +
                              g_current + "\" \"" + root + "\"";
        STARTUPINFOA        startup{};
        PROCESS_INFORMATION process{};
        startup.cb = sizeof startup;
        if (!CreateProcessA(nullptr, command.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup, &process))
            return 0xFFFFFFFF;
        DWORD code = 0xFFFFFFFF;
        if (WaitForSingleObject(process.hProcess, 60000) == WAIT_OBJECT_0) GetExitCodeProcess(process.hProcess, &code);
        else TerminateProcess(process.hProcess, 1);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        return code;
    }

    // ---- the lines ----

    /// How the client takes them: through the table it opens for the host, through one without a log, or not, for it opens none.
    enum class Taking { Log, NullLog, NoTable };

    void LinesTaken(Taking taking)
    {
        g_noLog    = taking == Taking::NullLog;
        g_noTables = taking == Taking::NoTable;
        for (const char* name : { "served-a", "served-b" })
            Stage(name, g_built + "\\wxl-test-served\\wxl-test-served.dll", ManifestOf(g_built + "\\wxl-test-served\\wxl.json"));
        const auto rows = [](const std::string& log) { return std::count(log.begin(), log.end(), '\n'); };
        const auto file = [] { return GetFileAttributesA("Logs\\wxl-core64.log") != INVALID_FILE_ATTRIBUTES; };

        CHECK(g_start(&g_api) == 1);
        CHECK(file() == kVerbose);
        g_stage(1);
        g_stage(2);
        g_frame();
        const auto  log = reinterpret_cast<void (*)(int, const char*)>(GetProcAddress(GetModuleHandleA("served-a.dll"), "Test_Log"));
        const auto* api = Export<const WXL_Api* (*)()>("served-a", "Test_Api")();
        CHECK(log && api);
        if (!log) return;
        log(WXL_LOG_INFO, "an info line");
        log(WXL_LOG_WARN, "a warning");
        if (kVerbose)
        {
            // Every line, in the core's own file; nothing of them in the client's.
            CHECK(Count("served-a: an info line") == 1 && Count("served-a: a warning") == 1 && Count("wxl-core starting as") == 1 &&
                  Count("extensions: loaded 'served-a'") == 1 && Count("extensions: loaded 'served-b'") == 1 && Count("running, SDK ") == 0);
        }
        else if (taking == Taking::Log)
        {
            // All goes well: one line for the core, one for each extension, no file.
            const std::string said = ClientLog();
            CHECK(rows(said) == 3 && said.find("wxl-core: running, SDK ") == 0);
            CHECK(Count("wxl-core: extensions: loaded 'served-a' ") == 1 && Count("wxl-core: extensions: loaded 'served-b' ") == 1 && !file());
        }
        else
            CHECK(ClientLog().empty() && !file()); // the lines the client cannot take are lost, and make no file

        // Errors, one of them longer than the client keeps: whole, each once.
        const std::string longer = "an error of many characters " + std::string(900, 'x') + " to its end";
        log(WXL_LOG_ERROR, "an error");
        CHECK(OnThread([&] { log(WXL_LOG_ERROR, longer.c_str()); }));
        // One of characters of two bytes, which neither the end of a part nor that of a line cuts in its middle.
        std::string accents = "a";
        for (int i = 0; i < 700; ++i) accents += "\xC3\xA9";
        log(WXL_LOG_ERROR, accents.c_str());
        const std::string own = OwnLog(), said = ClientLog(), logged = own + said;
        bool              whole = true;
        for (size_t i = 0; i < logged.size(); ++i) whole = whole && (logged[i] != '\xC3' || logged[i + 1] == '\xA9') && (logged[i] != '\xA9' || logged[i - 1] == '\xC3');
        CHECK(whole && std::count(logged.begin(), logged.end(), '\xC3') >= 505); // a line of 1023 bytes at most, its name in them
        if (kVerbose) CHECK(own.find("served-a: " + longer) != std::string::npos && said.empty());
        else if (taking == Taking::Log)
        {
            CHECK(rows(said) == 9 && said.find("wxl-core: error: served-a: an error\n") != std::string::npos && g_cutLines == 0 &&
                  said.find(" to its end\n") != std::string::npos && !file());
            // Every part of an error has the name of the extension.
            size_t named = 0;
            for (size_t at = said.find("error: served-a: "); at != std::string::npos; at = said.find("error: served-a: ", at + 1)) ++named;
            CHECK(named == 6);
        }
        else
            CHECK(rows(own) == 3 && own.find("ERROR: served-a: an error") != std::string::npos && own.find("served-a: " + longer) != std::string::npos &&
                  said.empty());

        g_stage(3);
        // The client's table is closed: an error goes to the file now, which this may be the first of.
        api->Log(WXL_LOG_ERROR, "late", "%s", "an error after the end");
        g_stop();
        if (kVerbose) CHECK(Count("wxl-core stopped") == 1 && OwnLog().find("ERROR: late: an error after the end") != std::string::npos && ClientLog().empty());
        else CHECK(OwnLog().find(own) == 0 && OwnLog().find("ERROR: late: an error after the end") != std::string::npos && ClientLog() == said && file());
        CHECK(g_trapped == 0 && FreeLibrary(g_dll));
    }

    // ---- wxl.xml: the loader, then the rules ----

    std::map<std::string, std::function<void(uint64_t)>> g_onLoad; ///< what an OnLoad does; any other is a mark
    int g_xmlDepth = 0; ///< loads inside one another

    struct Stopped {}; ///< a script error that leaves the load, caught where it began

    void (*g_mark)(const char*)          = nullptr;
    void (*g_take)(char*, size_t)        = nullptr;
    struct XmlCounts
    {
        int         tries, last, refused, taken, denied, wrong;
        const void *nodes[8], *levels[8];
    };
    XmlCounts* g_counts = nullptr;

    std::string Notes()
    {
        char text[4096];
        g_take(text, sizeof text);
        return text;
    }

    /// The names of an `inherits`: a list for a frame, the whole text as one name for any other object.
    std::vector<std::string> Names(const char* list, bool frame)
    {
        std::vector<std::string> names;
        const std::string        text = list ? list : "";
        if (!frame) return text.empty() ? names : std::vector<std::string>{ text };
        std::stringstream cut(text);
        for (std::string one; std::getline(cut, one, ',');) names.push_back(one.erase(0, one.find_first_not_of(' ')));
        return names;
    }
    ext_xml_node* ChildOf(const ext_xml_node* node, const char* name)
    {
        for (ext_xml_node* child = node->first; child; child = child->next)
            if (!_stricmp(child->name.c_str(), name)) return child;
        return nullptr;
    }
    std::map<uint64_t, std::vector<uint64_t>> g_parts; ///< the animations of a group

    uint64_t XmlWidget(const ext_xml_node* node, uint64_t parent)
    {
        const char* const name   = XmlSaid(node, "name");
        const uint64_t    widget = MakeWidget(name ? name : "", node->name.c_str(), parent);
        WidgetOf(widget)->object.taint = nullptr;
        return widget;
    }
    void XmlOnLoad(uint64_t widget, const ext_xml_node* node)
    {
        const char* const script = XmlSaid(node, "onLoad");
        if (!script || !WidgetOf(widget)) return;
        const auto found = g_onLoad.find(script);
        if (found != g_onLoad.end()) found->second(widget);
        else g_mark(script);
    }
    /// A texture, a font string or a group: its levels, its WHOLE, its OnLoad. The WHOLE of a group's animations comes
    /// once the group has read its own, without a node.
    uint64_t XmlPart(const ext_xml_node* node, uint64_t parent)
    {
        const uint64_t widget = XmlWidget(node, parent);
        XmlLevel(widget, node);
        for (const uint64_t part : g_parts[widget]) XmlTell(3, part, nullptr);
        XmlTell(3, widget, node);
        XmlOnLoad(widget, node);
        return widget;
    }
    void XmlLevel(uint64_t widget, const ext_xml_node* node)
    {
        const bool frame = WidgetIsType(widget, "Frame"), group = WidgetIsType(widget, "AnimationGroup"),
                   region = WidgetIsType(widget, "Region");
        XmlTell(1, widget, node);
        for (const std::string& name : Names(XmlSaid(node, "inherits"), frame))
            XmlInherit(widget, name, [&](const ext_xml_node* level) { XmlLevel(widget, level); });
        const WidgetObject* const object = WidgetOf(widget);
        if (!object) return;
        const char* const key = XmlSaid(node, "parentKey");
        if (key && WidgetOf(object->parent)) RawWrite(WidgetOf(object->parent)->object, S(key), object->object);
        for (const ext_xml_node* child = node->first; group && child; child = child->next)
            if (!_stricmp(child->name.c_str(), "Alpha") || !_stricmp(child->name.c_str(), "Translation"))
            {
                g_parts[widget].push_back(XmlWidget(child, widget));
                XmlLevel(g_parts[widget].back(), child);
            }
        if (const ext_xml_node* groups = ChildOf(node, "Animations"))
            for (const ext_xml_node* child = groups->first; child; child = child->next) XmlPart(child, widget);
        if (region) XmlTell(4, widget, node);
        if (const ext_xml_node* layers = frame ? ChildOf(node, "Layers") : nullptr)
            for (const ext_xml_node* layer = layers->first; layer; layer = layer->next)
                for (const ext_xml_node* child = layer->first; child; child = child->next) XmlPart(child, widget);
        if (XmlSaid(node, "stops")) throw Stopped{};
        XmlTell(2, widget, node);
    }
    uint64_t XmlFrame(const ext_xml_node* node, uint64_t parent);
    /// The child frames, read once the frame has read every level: those of its templates first.
    void XmlFrames(uint64_t widget, const ext_xml_node* node)
    {
        for (const std::string& name : Names(XmlSaid(node, "inherits"), true))
            XmlInherit(widget, name, [&](const ext_xml_node* level) { XmlFrames(widget, level); });
        if (const ext_xml_node* frames = ChildOf(node, "Frames"))
            for (const ext_xml_node* child = frames->first; child; child = child->next) XmlFrame(child, widget);
    }
    uint64_t XmlFrame(const ext_xml_node* node, uint64_t parent)
    {
        const uint64_t widget = XmlWidget(node, parent);
        XmlLevel(widget, node);
        XmlFrames(widget, node);
        XmlTell(3, widget, node);
        XmlOnLoad(widget, node);
        return widget;
    }
    /// An element at the top of a file, the client's or an addon's, or an object a script of `taint` makes.
    uint64_t Create(const ext_xml_node* node, const char* taint = nullptr)
    {
        const char* const found = g_taint;
        const uint64_t    made  = g_widgetObjects.size() + 1;
        g_taint = taint;
        ++g_xmlDepth;
        bool whole = true;
        try
        {
            XmlFrame(node, 0);
        }
        catch (const Stopped&)
        {
            whole = false;
            for (auto& [name, held] : g_xmlTemplates) held.busy = false;
            g_xmlHeld.clear();
            g_taint = taint;
        }
        if (--g_xmlDepth == 0 && g_onDone)
        {
            whole = whole && WidgetOf(made);
            ++g_xmlDones[whole ? 1 : 0];
            AsClient([&] { g_onDone(made, whole ? 1 : 0); });
        }
        // The taint in place is the one found, whatever a word read.
        CHECK(g_taint == taint);
        g_taint = found;
        return made;
    }

    const Value* FieldOf(uint64_t widget, const char* key)
    {
        return WidgetOf(widget) ? fakelua::Get(WidgetOf(widget)->object, S(key)) : nullptr;
    }
    std::string Field(uint64_t widget, const char* key)
    {
        const Value* v = FieldOf(widget, key);
        if (!v) return "nil";
        if (v->type == 5) return "table";
        if (v->type == 6) return "function";
        Value plain = *v;
        plain.taint = nullptr;
        return fakelua::Print(plain);
    }
    std::string TaintOf(uint64_t widget, const char* key)
    {
        const Value* v = FieldOf(widget, key);
        return !v ? "absent" : v->taint ? v->taint : "clean";
    }
    uint64_t Last(int back = 0) { return g_widgetObjects.size() - static_cast<uint64_t>(back); }
    bool     IsLast(int back, const char* type) { return !std::strcmp(WidgetType(Last(back)), type); }

    ext_xml_node* Pair(const char* key, const char* value, XmlPairs more = {})
    {
        more.insert(more.begin(), { { "key", key }, { "value", value } });
        return El("KeyValue", more);
    }
    ext_xml_node* Keys(const char* key, const char* value = "x") { return El("KeyValues", {}, { Pair(key, value) }); }
    /// A frame with these regions in one layer.
    ext_xml_node* Holding(const std::vector<ext_xml_node*>& regions, XmlPairs attributes = {})
    {
        return El("Frame", std::move(attributes), { El("Layers", {}, { El("Layer", {}, regions) }) });
    }
    ext_xml_node* Moving(const std::vector<ext_xml_node*>& groups) { return El("Frame", {}, { El("Animations", {}, groups) }); }
    ext_xml_node* Anchored(const char* point, const char* to, XmlPairs attributes = {})
    {
        return El("Texture", std::move(attributes), { El("Anchors", {}, { El("Anchor", { { "point", point }, { "relativeKey", to } }) }) });
    }

    std::string g_methodRanAs; ///< "clean" or the addon, as the method saw it from inside
    Value       Method(const char* field, const char* taint = nullptr, bool raises = false)
    {
        return FunctionValue(
            [field, raises](const Args& a) {
                g_methodRanAs = g_taint ? g_taint : "clean";
                if (raises) return false;
                if (a.size() > 2) RawWrite(a[0], S(field), a[2]);
                return true;
            },
            taint);
    }
    /// The globals the words read, as the client's own files would make them.
    void XmlGlobals()
    {
        const auto table = [](std::vector<std::pair<const char*, Value>> fields) {
            const Value made = fakelua::NewTable();
            for (const auto& [key, value] : fields) fakelua::Set(made, S(key), value);
            return made;
        };
        g_typeMethods       = table({ { "SetPoint", Method("anchoredTo") } });
        g_globals["M"]      = table({ { "Hello", Method("hello") }, { "kind", S("mixed") } });
        g_globals["Scope"]  = table({ { "Inner", table({ { "deep", S("scoped") } }) }, { "Kept", table({ { "kind", S("late") }, { "added", S("yes") } }) } });
        g_globals["Plain"]  = table({ { "Inner", table({ { "deep", S("global") } }) } });
        g_globals["Other"]  = S("other");
        g_indexOf[g_globals["Scope"].table.get()] = table({ { "Behind", S("chained") } });
    }
    void LoadGame()
    {
        BuildInterface(2, { "SHOW" }, "Interface\\FrameXML\\FrameXML.toc");
        XmlGlobals();
    }

    void StageWorded(const std::string& name)
    {
        std::string       manifest = ManifestOf(g_built + "\\wxl-test-worded\\wxl.json");
        const std::string own = "wxl-test-worded";
        for (size_t at = manifest.find(own); at != std::string::npos; at = manifest.find(own)) manifest.replace(at, own.size(), name);
        Stage(name, g_built + "\\wxl-test-worded\\wxl-test-worded.dll", manifest);
    }

    /// 10,000 objects: 2,500 frames of one template, each with a layer of three textures. Nanoseconds for each.
    double XmlCost(const ext_xml_node* frame)
    {
        LARGE_INTEGER from, to, frequency;
        const size_t  before = g_widgetObjects.size();
        QueryPerformanceFrequency(&frequency);
        QueryPerformanceCounter(&from);
        for (int i = 0; i < 2500; ++i) Create(frame);
        QueryPerformanceCounter(&to);
        CHECK(g_widgetObjects.size() - before == 10000);
        return double(to.QuadPart - from.QuadPart) * 1e9 / double(frequency.QuadPart) / 10000;
    }

    void Words()
    {
        const auto keys = [] { return Keys("own"); };
        for (const char* name : { "words-a", "words-b", "words-c" }) StageWorded(name);
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        CHECK(g_asked["xml"] == 1 && !Logged("is not published") && !Logged("no wxl.xml"));
        const HMODULE module = GetModuleHandleA("words-a.dll");
        g_mark   = reinterpret_cast<void (*)(const char*)>(GetProcAddress(module, "Test_Mark"));
        g_take   = reinterpret_cast<void (*)(char*, size_t)>(GetProcAddress(module, "Test_Take"));
        g_counts = reinterpret_cast<XmlCounts* (*)()>(GetProcAddress(module, "Test_Counts"))();
        LoadGame();
        // The steps are the client's own code, kept at the load, and no global stays.
        CHECK(g_keptFns.size() == 5 && !g_globals.count("WXL_XmlSteps") && !Logged("were not made"));
        for (const auto& [kept, step] : g_keptFns) CHECK(step.taint == nullptr);

        // ---- no word: the client has no function to call, before the first one and until it ----
        g_xmlTemplates["CostTemplate"] = { El("Frame", { { "hidden", "false" } }) };
        const ext_xml_node* const plain = Holding({ El("Texture"), El("Texture"), El("Texture") }, { { "inherits", "CostTemplate" } });
        CHECK(!g_onElement && !g_onDone);
        const double idle = XmlCost(plain);
        CHECK(g_xmlCalls == 0);

        CHECK(!Call("Test_Declare").raised && g_counts->wrong == 0);
        CHECK(g_onElement && g_onDone);
        const double unsaid = XmlCost(plain);
        CHECK(Notes().empty() && g_xmlDones[1] == 2500 && g_xmlDones[0] == 0);
        CHECK(Logged("runs after 'second', which nobody declared"));
        {
            const auto part = [] { return El("Texture", { { "parentArray", "Parts" } }); };
            ext_xml_node* const said = Holding({ part(), part(), part() }, { { "inherits", "CostTemplate" }, { "mixin", "M" } });
            ext_xml_node* const block = Keys("a", "b");
            block->parent = said, block->next = said->first, said->first = block;
            const double used = XmlCost(said);
            CHECK(Field(Last(3), "kind") == "'mixed'" && Field(Last(3), "a") == "'b'" && Field(Last(3), "Parts") == "table");
            std::printf("cost of 10,000 objects through the loader that stands in, ns per object: no word declared %.0f; words "
                        "declared, none said %.0f (+%.0f); mixin, KeyValues and three parentArray said on each frame %.0f (+%.0f)\n",
                        idle, unsaid, unsaid - idle, used, used - idle);
            Notes();
        }

        // ---- security first: an addon's file, an addon's template, a client's template, a value an addon replaced ----
        {
            // An addon's file: what its words write is the addon's.
            const uint64_t mine = Create(El("Frame", { { "mixin", "M" } }, { keys() }), "AddonA");
            CHECK(TaintOf(mine, "own") == "AddonA" && TaintOf(mine, "kind") == "AddonA");

            // An addon's template in a file of the client: its level is the addon's, the element's own is clean. The
            // same for a texture's, which the client reads without a change of the taint in place.
            g_xmlTemplates["Theirs"]   = { El("Frame", { { "radius", "7" }, { "settled", "yes" } }, { Keys("theirs") }), "AddonA" };
            g_xmlTemplates["TheirArt"] = { El("Texture", { { "radius", "8" } }, { Keys("art") }), "AddonA" };
            Notes();
            const uint64_t ours = Create(El("Frame", { { "inherits", "Theirs" } },
                                            { keys(), El("Layers", {}, { El("Layer", {}, { El("Texture", { { "inherits", "TheirArt" } }, { keys() }) }) }) }));
            CHECK(TaintOf(ours, "theirs") == "AddonA" && TaintOf(ours, "own") == "clean");
            CHECK(TaintOf(Last(), "art") == "AddonA" && TaintOf(Last(), "own") == "clean");
            // Whole and Done run later, with the taint of the level that said the word.
            CHECK(Notes() == "keys;keys;keys;keys;radius:8:tainted;radius:7:tainted;settled:tainted;");

            // A template of the client in a file of an addon, and in a frame a script of an addon makes: the client
            // reads that level as its own for a frame, and so do the words. For a texture the client answers the addon.
            g_xmlTemplates["Stock"]    = { El("Frame", {}, { Keys("stock") }) };
            g_xmlTemplates["StockArt"] = { El("Texture", {}, { Keys("stock") }) };
            const uint64_t theirs = Create(El("Frame", { { "inherits", "Stock" } }, { keys() }), "AddonA");
            CHECK(TaintOf(theirs, "stock") == "clean" && TaintOf(theirs, "own") == "AddonA");
            Create(Holding({ El("Texture", { { "inherits", "StockArt" } }, { keys() }) }), "AddonA");
            CHECK(TaintOf(Last(), "stock") == "AddonA" && TaintOf(Last(), "own") == "AddonA");

            // An element inside an addon's template is the addon's at any depth; the ones beside are clean.
            g_xmlTemplates["TheirMoving"] = { El("Texture", {}, { El("Animations", {}, { El("AnimationGroup", { { "mixin", "M" } },
                                                                      { Keys("inner"), El("Alpha", {}, { Keys("inner") }) }) }) }), "AddonA" };
            Create(Holding({ El("Texture", { { "inherits", "TheirMoving" } }, { keys() }) }));
            CHECK(IsLast(2, "Texture") && TaintOf(Last(2), "own") == "clean" && TaintOf(Last(1), "inner") == "AddonA" &&
                  TaintOf(Last(1), "kind") == "AddonA" && TaintOf(Last(), "inner") == "AddonA");
            g_xmlTemplates["TheirPanel"] = { El("Frame", {}, { El("Layers", {}, { El("Layer", {}, { El("Texture", {}, { Keys("inner") }) }) }),
                                                                El("Frames", {}, { El("Frame", {}, { Keys("inner") }) }) }), "AddonA" };
            Create(El("Frame", { { "inherits", "TheirPanel" } }));
            CHECK(TaintOf(Last(1), "inner") == "AddonA" && TaintOf(Last(), "inner") == "AddonA");

            // A mixin an addon changed: its function is the addon's on the widget, what the word writes after reading it
            // is the addon's, the next word starts from the level's taint again.
            const Value mixed = fakelua::NewTable();
            fakelua::Set(mixed, S("A"), Method("a"));
            g_taint = "AddonA";
            RawWrite(mixed, S("Extra"), Method("extra", "AddonA"));
            g_taint = nullptr;
            g_globals["Mixed"] = mixed;
            const uint64_t changed = Create(El("Frame", { { "mixin", "Mixed" } }, { keys() }));
            CHECK(TaintOf(changed, "A") == "clean" && TaintOf(changed, "Extra") == "AddonA" && TaintOf(changed, "afterMixin") == "AddonA" &&
                  TaintOf(changed, "own") == "clean");
            // A read of a global, of a field of a global and of a scope an addon wrote says it just as well.
            g_taint = "AddonA";
            RawWrite(g_globals["Plain"], S("Theirs"), S("t"));
            g_taint = nullptr;
            const uint64_t reads = Create(El("Frame", {}, { El("KeyValues", {}, { Pair("got", "Plain.Theirs", { { "type", "global" } }), Pair("after", "x") }) }));
            CHECK(Field(reads, "got") == "'t'" && TaintOf(reads, "got") == "AddonA" && TaintOf(reads, "after") == "AddonA");

            // An addon's template puts a field over a method, and a file of the client inherits it: the word starts
            // clean, and the addon's function runs as the addon's.
            g_taint = "AddonA";
            g_globals["Hooked"] = Method("hookedTo", "AddonA");
            g_taint = nullptr;
            g_xmlTemplates["Hooking"] = { El("Texture", {}, { El("KeyValues", {}, { Pair("SetPoint", "Hooked", { { "type", "global" } }) }) }), "AddonA" };
            Notes();
            g_methodRanAs.clear();
            Create(El("Frame", {}, { El("Layers", {}, { El("Layer", {}, { El("Texture", { { "inherits", "Hooking" } },
                                         { El("Anchors", {}, { El("Anchor", { { "point", "LEFT" }, { "relativeKey", "$parent.Late" } }) }) }) }) }),
                                     El("Frames", {}, { El("Frame", { { "parentKey", "Late" } }) }) }));
            // At Done nothing is read back before the word says what it runs as: the call comes after.
            CHECK(Notes() == "keys;anchor:clean;" && g_methodRanAs == "AddonA" && Field(Last(1), "hookedTo") == "table" &&
                  Field(Last(1), "anchoredTo") == "nil");
            // Said by the addon's template instead, the client's own method runs as the addon's.
            g_xmlTemplates["Anchoring"] = { Anchored("TOP", "$parent"), "AddonA" };
            g_methodRanAs.clear();
            Create(Holding({ El("Texture", { { "inherits", "Anchoring" } }) }));
            CHECK(Notes() == "anchor:tainted;" && g_methodRanAs == "AddonA" && Field(Last(), "anchoredTo") == "table");
            // The method of the type, past the field the addon's template put over it: the client's function, clean.
            g_methodRanAs.clear();
            Create(Holding({ El("Texture", { { "inherits", "Hooking" }, { "typed", "TOP" } }) }));
            CHECK(Notes() == "keys;typed:clean;" && g_methodRanAs == "clean" && Field(Last(), "anchoredTo") == "table" &&
                  Field(Last(), "hookedTo") == "nil");
            // An addon's function in the table of the type: that one runs, as the addon's, and the word knows it.
            const Value stock = *fakelua::Get(g_typeMethods, S("SetPoint"));
            g_taint = "AddonA";
            RawWrite(g_typeMethods, S("SetPoint"), Method("replacedTo", "AddonA"));
            g_taint = nullptr;
            g_methodRanAs.clear();
            Create(Holding({ El("Texture", { { "typed", "TOP" } }) }));
            CHECK(Notes() == "typed:tainted;" && g_methodRanAs == "AddonA" && TaintOf(Last(), "replacedTo") == "AddonA");
            fakelua::Set(g_typeMethods, S("SetPoint"), stock);
            // A name an addon emptied in the scope, then found among the globals: the read of the nil says it.
            g_globals["Emptied"] = S("e");
            g_taint = "AddonA";
            RawWrite(g_globals["Scope"], S("Emptied"), fakelua::Nil());
            g_taint = nullptr;
            const uint64_t emptied = Create(El("Frame", {}, { El("KeyValues", {}, { Pair("got", "Emptied", { { "type", "global" } }), Pair("after", "x") }) }));
            CHECK(Field(emptied, "got") == "'e'" && TaintOf(emptied, "after") == "AddonA");
            Notes();
            // Nothing a word used set the taint aside.
            CHECK(g_xmlAside == 0 && g_xmlRefused == 0 && g_taint == nullptr && g_wrongUses == 0);
        }

        // ---- the moments, in order: templates first, After, Whole, an early try, OnLoad, Done ----
        {
            g_xmlTemplates["Base"] = { El("Frame", { { "mixin", "M" }, { "radius", "3" } }, { Keys("from", "base") }) };
            const ext_xml_node* const file =
                El("Frame", { { "inherits", "Base" }, { "radius", "5" }, { "settled", "yes" }, { "onLoad", "onload" } },
                   { El("KeyValues", {}, { Pair("from", "element"), Pair("count", "4", { { "type", "number" } }),
                                           Pair("yes", "true", { { "type", "boolean" } }), Pair("deep", "Inner.deep", { { "type", "global" } }),
                                           Pair("other", "Other", { { "type", "global" } }) }),
                     El("Layers", {}, { El("Layer", {}, { Anchored("LEFT", "$parent.Icon", { { "parentKey", "Glow" }, { "parentArray", "Parts" } }),
                                                          El("Texture", { { "parentKey", "Icon" }, { "parentArray", "Parts" } }) }) }) });
            *g_counts = {};
            const uint64_t frame = Create(file);
            CHECK(Notes() == "mixin;keys;keys;radius:5:clean;anchor:clean;onload;settled:clean;");
            CHECK(g_counts->tries == 2 && g_counts->last == 0 && g_counts->refused == 0);
            CHECK(Field(frame, "from") == "'element'" && Field(frame, "count") == "4.0" && Field(frame, "yes") == "true" &&
                  Field(frame, "kind") == "'mixed'" && Field(frame, "Hello") == "function" && Field(frame, "deep") == "'scoped'" &&
                  Field(frame, "other") == "'other'" && Field(Last(1), "anchoredTo") == "table" && Field(frame, "Parts") == "table");

            // A key that never resolves: at its level, before the OnLoad of the frame, a last time at Done.
            *g_counts = {};
            Create(Holding({ Anchored("TOP", "$parent.Nowhere") }));
            CHECK(g_counts->tries == 3 && g_counts->last == 1 && Notes().empty());
            // Every try is given the same node and the same level, the first one included: a word may compare them.
            const XmlCounts& c = *g_counts;
            CHECK(c.nodes[0] && c.nodes[0] == c.nodes[1] && c.nodes[1] == c.nodes[2] && c.nodes[0] != c.levels[0]);
            CHECK(c.levels[0] && c.levels[0] == c.levels[1] && c.levels[1] == c.levels[2]);
            // Two levels of one widget wait side by side, each with its own.
            g_xmlTemplates["Lost"] = { Anchored("TOP", "$parent.Nowhere") };
            *g_counts = {};
            Create(Holding({ Anchored("TOP", "$parent.Nowhere", { { "inherits", "Lost" } }) }));
            CHECK(c.tries == 6 && c.last == 2 && Notes().empty());
            CHECK(c.nodes[0] == c.nodes[2] && c.nodes[2] == c.nodes[4] && c.nodes[1] == c.nodes[3] && c.nodes[3] == c.nodes[5] &&
                  c.nodes[0] != c.nodes[1]);

            // Whole when only the template says it; a child frame is whole, its OnLoad run, before its parent's Done.
            Create(El("Frame", { { "inherits", "Base" } }));
            CHECK(Notes() == "mixin;keys;radius:3:clean;");
            g_xmlTemplates["Row"] = { El("Frame", { { "parentArray", "Rows" } }) };
            const uint64_t list = Create(El("Frame", { { "settled", "yes" }, { "radius", "1" }, { "onLoad", "list" } },
                { El("Frames", {}, { El("Frame", { { "inherits", "Row" }, { "parentArray", "Rows" }, { "settled", "yes" }, { "radius", "2" }, { "onLoad", "row" } }) }) }));
            // The words at Whole of a frame run before its child frames are made.
            CHECK(Notes() == "radius:1:clean;radius:2:clean;row;list;settled:clean;settled:clean;");
            CHECK(FieldOf(list, "Rows") && FieldOf(list, "Rows")->table->pairs.size() == 1);
            CHECK(g_xmlAside == 0);

            // What waits holds its own copy of the level, and is dropped with its widget.
            Create(Holding({ El("Texture", {}, { El("Later", {}, { El("Inside", { { "value", "1" } }, {}, "text") }) }) }, { { "onLoad", "made" } }));
            CHECK(Notes() == "made;later:1:text:clean;" && g_counts->wrong == 0);
            g_onLoad["ends"] = [](uint64_t widget) { WidgetOf(widget)->alive = false; };
            Create(El("Frame", { { "settled", "yes" } }, { El("Frames", {}, { El("Frame", { { "settled", "yes" }, { "onLoad", "ends" } }) }) }));
            CHECK(Notes() == "settled:clean;");
        }

        // ---- Base and After of one level; a font string, a group and its animations ----
        {
            Create(Holding({ El("Texture", { { "probe", "x" } }) }, { { "late", "x" }, { "marks", "x" } }));
            CHECK(Notes() == "marks;probe:found;late;");
            g_xmlTemplates["FsT"] = { El("FontString", { { "mixin", "M" } }) };
            const uint64_t titled = Create(Holding({ El("FontString", { { "inherits", "FsT" }, { "parentArray", "Texts" } }, { Keys("text", "t") }) }));
            CHECK(Notes() == "mixin;keys;" && Field(Last(), "kind") == "'mixed'" && Field(Last(), "text") == "'t'" && Field(titled, "Texts") == "table");

            // Base is After here. The client reads the animations inside the group's level: their words run before those
            // of the group's own level.
            g_xmlTemplates["GT"] = { El("AnimationGroup", { { "mixin", "M" } }) };
            g_xmlTemplates["AT"] = { El("Alpha", {}, { El("KeyValues", {}, { Pair("step", "1", { { "type", "number" } }) }) }) };
            *g_counts = {};
            Create(Moving({ El("AnimationGroup", { { "inherits", "GT" }, { "onLoad", "group" }, { "radius", "1" } },
                               { El("KeyValues", {}, { Pair("Other", "byGlobal", { { "keyType", "global" } }), Pair("Nope", "x", { { "keyType", "global" } }) }),
                                 El("Alpha", { { "inherits", "AT" }, { "mixin", "M" }, { "radius", "2" } }), El("Translation", {}, { keys() }) }) }));
            CHECK(Notes() == "mixin;keys;mixin;keys;keys;radius:1:clean;radius:2:clean;group;");
            CHECK(IsLast(2, "AnimationGroup") && Field(Last(2), "kind") == "'mixed'" && Field(Last(2), "other") == "'byGlobal'" &&
                  g_counts->refused == 1 && Field(Last(1), "step") == "1.0" && Field(Last(1), "kind") == "'mixed'" && Field(Last(), "own") == "'x'");
        }

        // ---- the odd uses of the table, a kept field, a method that raises ----
        {
            const uint64_t odd = Create(El("Frame", { { "odd", "x" }, { "keepMixin", "Kept" } }, { Keys("kind", "mine") }));
            CHECK(g_counts->wrong == 0 && FieldOf(odd, "List")->table->pairs.size() == 3 && Field(odd, "far") == "nil" &&
                  Field(odd, "chained") == "'chained'");
            CHECK(Notes() == "keys;kept:1;");
            CHECK(Field(odd, "added") == "'yes'");
            const Value stock = *fakelua::Get(g_typeMethods, S("SetPoint"));
            fakelua::Set(g_typeMethods, S("SetPoint"), Method("x", nullptr, true));
            Notes();
            const size_t handled = g_handled.size();
            Create(Holding({ Anchored("TOP", "$parent") }));
            CHECK(g_handled.size() == handled + 1 && Notes() == "anchor:clean;failed;" && !Logged("words-a' is disabled"));
            // Asked to be logged: one line with the widget, the method and the text, and the client is told nothing.
            Create(Holding({ El("Texture", { { "logged", "x" } }) }));
            CHECK(g_handled.size() == handled + 1 && Notes() == "logged:0:clean;");
            CHECK(Count("xml: SetPoint of a Texture raised a script error: Test.lua:9: the method raised") == 1);
            // An addon's method that raises: the word goes on as the addon's.
            fakelua::Set(g_typeMethods, S("SetPoint"), Method("x", "AddonA", true));
            Create(Holding({ El("Texture", { { "logged", "x" } }) }));
            CHECK(g_handled.size() == handled + 1 && Notes() == "logged:0:tainted;" && !Logged("words-a' is disabled"));
            fakelua::Set(g_typeMethods, S("SetPoint"), stock);
            // No memory for one push: the word is not done, one line says so, nothing jumps over the extension.
            g.failAt = g.allocations + 1;
            g.raise = &RaiseMemory;
            const uint64_t poor = Create(El("Frame", {}, { keys() }));
            g.failAt = 0;
            CHECK(Field(poor, "own") == "nil" && Logged("is not done, a script error was raised: Test.lua:7: not enough memory"));
            Notes();
        }

        // ---- one more template: the client loads it, words and all ----
        {
            g_xmlTemplates["GT2"] = { El("AnimationGroup", { { "inherits", "GT3" }, { "radius", "2" } }, { Keys("second", "yes") }), "AddonA" };
            g_xmlTemplates["GT3"] = { El("AnimationGroup", {}, { El("KeyValues", {}, { Pair("third", "yes"), Pair("second", "no") }), El("Alpha") }) };
            *g_counts = {};
            Create(Moving({ El("AnimationGroup", { { "inherits", "GT, GT2, Missing" } }, { keys() }) }));
            const uint64_t group = Last(1); // the animation of GT3 is made as well: the client reads the level
            CHECK(IsLast(1, "AnimationGroup") && IsLast(0, "Alpha") && g_counts->taken == 2 && g_counts->denied == 1);
            CHECK(Field(group, "kind") == "'mixed'" && Field(group, "second") == "'yes'" && Field(group, "third") == "'yes'" && Field(group, "own") == "'x'");
            CHECK(TaintOf(group, "second") == "AddonA" && TaintOf(group, "third") == "AddonA" && TaintOf(group, "own") == "clean");
            CHECK(!g_xmlTemplates["GT2"].busy && !g_xmlTemplates["GT3"].busy);
            CHECK(Notes().find("radius:2:tainted;") != std::string::npos);
            // A template a word asked for replaces nothing the levels said for Whole.
            Create(Moving({ El("AnimationGroup", { { "inherits", "GT, GT2" }, { "radius", "9" } }) }));
            const std::string whole = Notes();
            CHECK(whole.find("radius:9:clean;") != std::string::npos && whole.find("radius:2") == std::string::npos);
            // One that is being read, a frame, a word at Done.
            g_xmlTemplates["GT2"].busy = true;
            *g_counts = {};
            Create(Moving({ El("AnimationGroup", { { "inherits", "GT, GT2" } }) }));
            CHECK(g_counts->taken == 1 && g_counts->denied == 1 && g_xmlTemplates["GT2"].busy);
            g_xmlTemplates["GT2"].busy = false;
            Create(El("Frame", { { "extraTemplate", "Stock" } }));
            Create(Holding({ El("Texture", { { "lateTemplate", "StockArt" } }) }));
            CHECK(g_counts->taken == 1 && g_counts->denied == 3);
            // After takes one for a texture. At Base this client takes none: said once.
            Create(Holding({ El("Texture", { { "extraTemplate", "StockArt" } }) }));
            CHECK(g_counts->taken == 2 && Field(Last(), "stock") == "'x'");
            for (int i = 0; i < 2; ++i) Create(Holding({ El("Texture", { { "baseTemplate", "StockArt" } }) }));
            CHECK(g_counts->taken == 2 && g_counts->denied == 5 && Field(Last(), "stock") == "nil" &&
                  Count("the template 'StockArt' a word asks for is not loaded") == 1);
            Notes();
        }

        // ---- the end of a load: stopped by a script error, destroyed, a load inside a load, a moment of a later client ----
        {
            const int stopped = g_xmlDones[0], whole = g_xmlDones[1];
            Create(El("Frame", { { "settled", "yes" } }, { El("Frames", {}, { El("Frame", { { "radius", "4" }, { "stops", "x" } }) }) }));
            CHECK(g_xmlDones[0] == stopped + 1 && Notes().empty()); // nothing of it runs, then or later
            Create(El("Frame", { { "settled", "yes" }, { "onLoad", "ends" } }));
            CHECK(g_xmlDones[0] == stopped + 2 && Notes().empty());
            const ext_xml_node* const inner = El("Frame", { { "settled", "yes" }, { "onLoad", "inner" } });
            g_onLoad["makes"] = [inner](uint64_t) { Create(inner); };
            Create(El("Frame", { { "settled", "yes" }, { "onLoad", "makes" } }));
            CHECK(g_xmlDones[1] == whole + 1 && g_xmlDones[0] == stopped + 2 && Notes() == "inner;settled:clean;settled:clean;");
            const uint64_t still = Create(El("Frame"));
            for (const uint32_t moment : { 0u, 5u, 31u, 77u }) XmlTell(moment, still, inner);
            CHECK(Notes().empty());
        }

        // ---- no answer for the taint of a level, or one run_with refuses: the words do not run, in no other way ----
        {
            g_xmlSilent = true;
            const uint64_t silent = Create(El("Frame", { { "settled", "yes" }, { "radius", "1" }, { "late", "x" } }, { keys() }));
            CHECK(Notes().empty() && Field(silent, "own") == "nil");
            Create(El("Frame", { { "settled", "yes" } }));
            CHECK(Count("the client gives no security for the level of a widget") == 1);
            g_xmlSilent = false;
            g_xmlLies   = true;
            const uint64_t lied = Create(El("Frame", { { "settled", "yes" }, { "radius", "1" }, { "late", "x" } }, { keys() }));
            CHECK(Notes().empty() && Field(lied, "own") == "nil" && g_xmlRefused > 1 && Count("the client refused the security of a level") == 1);
            g_xmlLies = false;
        }

        // ---- a fault and an exception in a word disable their extension alone, and its words go with it ----
        {
            CHECK(!Call("Test_Broken").raised && !Call("Test_Thrown").raised);
            const uint64_t frame = Create(El("Frame", { { "broken", "x" }, { "thrown", "x" }, { "mixin", "M" } }));
            CHECK(Logged("extensions: 'words-b' is disabled") && Logged("extensions: 'words-c' is disabled") && !Logged("extensions: 'words-a' is disabled"));
            CHECK(Notes() == "mixin;" && Field(frame, "kind") == "'mixed'" && g_onElement);
        }

        // ---- a reload keeps the declarations, makes the steps again, and drops what waited ----
        {
            g_onLoad["reloads"] = [](uint64_t) { LoadGame(); };
            Create(El("Frame", { { "settled", "yes" }, { "onLoad", "reloads" } }));
            CHECK(Notes().empty() && g_keptFns.size() == 5);
            const uint64_t again = Create(El("Frame", { { "mixin", "M" } }));
            CHECK(Notes() == "mixin;" && Field(again, "kind") == "'mixed'");
        }
        CHECK(g_xmlAside == 0 && g_wrongUses == 0 && g_counts->wrong == 0 && g.stack.empty() && g.base == 0 && !g_jump && !g_taint);
        CHECK(!Logged("words-a: wrong"));

        // The end: the client has no function of the core any more, and none of its tables is used after.
        g_stage(3);
        CHECK(!g_onElement && !g_onDone);
        PoisonTables();
        g_stop();
        CHECK(g_trapped == 0);
    }

    // ---- the files of wxl.xml ----

    ext_xml_node* TreeOf(const xmlrules::Element& one)
    {
        std::vector<ext_xml_node*> children;
        for (const xmlrules::Element& child : one.children) children.push_back(TreeOf(child));
        return El(one.name.c_str(), one.attributes, children, one.text.c_str());
    }
    xmlrules::Element TreeFrom(const ext_xml_node* node)
    {
        xmlrules::Element one{ node->name, node->text, node->attributes, {} };
        for (const ext_xml_node* child = node->first; child; child = child->next)
        {
            CHECK(child->parent == node);
            one.children.push_back(TreeFrom(child));
        }
        return one;
    }

    void Files()
    {
        // An addon's code asked for the loads: its taint is in place outside the functions, and still there after each.
        static const char* const kLoads = "Loads";
        for (const char* name : { "files-idle", "files-a", "files-b", "files-c" })
        {
            std::string manifest = ManifestOf(g_built + "\\wxl-test-filed\\wxl.json");
            for (size_t at; (at = manifest.find("wxl-test-filed")) != std::string::npos;) manifest.replace(at, 14, name);
            Stage(name, g_built + "\\wxl-test-filed\\wxl-test-filed.dll", manifest);
        }
        CHECK(!g_onParsed && !g_onSource);
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        LoadGame();
        CHECK(g_onParsed && g_onSource && g_onElement && !Logged("wrong:"));

        xmlrules::Bench bench;
        const char* const names[] = { "files-a", "files-b", "files-c" };
        for (int i = 0; i < 3; ++i)
        {
            const HMODULE module = GetModuleHandleA((std::string(names[i]) + ".dll").c_str());
            CHECK(module != nullptr);
            bench.onFile[i]   = reinterpret_cast<WXL_XmlFileFn*>(GetProcAddress(module, "Test_File"));
            bench.onSource[i] = reinterpret_cast<WXL_XmlSourceFn*>(GetProcAddress(module, "Test_Source"));
            if (i) continue;
            bench.xml    = reinterpret_cast<const WXL_XmlApi* (*)()>(GetProcAddress(module, "Test_Xml"))();
            bench.onWord = reinterpret_cast<void (**)(WXL_XmlCall*)>(GetProcAddress(module, "Test_Word"));
        }
        bench.load = [](const char* file, const std::string& text) {
            ext_xml_node* const root = TreeOf(xmlrules::Parse(text));
            XmlParsing          parsing{ root, {} };
            const char* const   taint = g_taint;
            if (g_onParsed)
            {
                g_xmlParsing.push_back(&parsing);
                AsClient([&] { g_onParsed(file, root); });
                g_xmlParsing.pop_back();
            }
            CHECK(g_taint == taint && !root->parent && !root->next);
            // What was taken out goes back to the client: no use of it after this is right.
            for (ext_xml_node* node : parsing.removed) node->name = "POISON", node->first = nullptr, node->attributes.clear();
            return xmlrules::Written(TreeFrom(root));
        };
        bench.run = [](const char* file, const std::string& text) {
            // The file's bytes with none after them that may be read.
            const std::vector<char> bytes(text.begin(), text.end());
            std::string             compiled = text;
            const char*             other    = nullptr;
            size_t                  size     = 0;
            int                     given    = 0;
            if (g_onSource)
            {
                g_xmlParsing.push_back(nullptr);
                AsClient([&] {
                    given = g_onSource(file, bytes.data(), bytes.size(), &other, &size);
                    if (given && other) compiled.assign(other, size);
                });
                g_xmlParsing.pop_back();
            }
            return compiled;
        };
        bench.element = [] { Create(El("Frame", { { "files-a", "x" } })); };
        // What the stand-in counts on its way in is put back as the client does after an error.
        bench.guarded = [](void (*fn)()) {
            const int    inside = g_xmlInside, under = g_xmlUnder, depth = g_xmlDepth;
            const size_t parsing = g_xmlParsing.size(), told = g_xmlTold.size(), size = g.stack.size();
            const int    status = Protect(&g_state, 0, [](void*, void* user) { return (*static_cast<void (**)()>(user))(), 0; }, &fn);
            std::string  text;
            if (status < 0)
            {
                text        = *g.stack.back().text;
                g_xmlInside = inside, g_xmlUnder = under, g_xmlDepth = depth;
                g_xmlParsing.resize(parsing);
                g_xmlTold.resize(told);
                g_xmlHeld.clear();
            }
            g.stack.resize(size);
            return text;
        };
        bench.raise   = [](const char* text) { Error(&g_state, text); };
        bench.taint   = [] { return std::string(g_taint ? g_taint : ""); };
        bench.logged  = [](const std::string& text) { return Count(text); };
        bench.running = [&](int i) { return !Logged("extensions: '" + std::string(names[i]) + "' is disabled"); };
        bench.check   = [](bool passed, const char* what) {
            if (passed) return;
            ++g_failures;
            std::printf("FAIL %s\n", what);
        };
        g_taint = kLoads;
        xmlrules::g_bench = &bench;
        xmlrules::X       = bench.xml;
        xmlrules::CheckFiles();
        xmlrules::CheckSources();
        xmlrules::CheckWords();
        // A reload keeps what was declared.
        g_taint = nullptr;
        LoadGame();
        g_taint = kLoads;
        *bench.onFile[0] = [](WXL_XmlFile* file) { xmlrules::X->NodeSetName(xmlrules::First(file->root), "Again"); };
        CHECK(bench.load("Interface\\Test\\Again.xml", "<Ui><A/></Ui>") == "<Ui><Again/></Ui>");
        // While no script state is in place too.
        bench.taint = [] { return std::string(); };
        xmlrules::CheckFaults();
        // The last one that hears is gone: the client is given no function any more.
        CHECK(g_onParsed && g_onSource);
        *bench.onFile[0] = [](WXL_XmlFile*) { throw 7; };
        CHECK(bench.load("Interface\\Test\\Again.xml", "<Ui><A/></Ui>") == "<Ui><A/></Ui>" && !g_onParsed && !g_onSource);
        CHECK(!Logged("extensions: 'files-idle' is disabled"));
        g_taint = nullptr;
        g_stage(3);
        PoisonTables();
        g_stop();
        CHECK(g_trapped == 0 && g_wrongUses == 0 && g.stack.empty() && !g_jump);
    }

    /// A client whose "xml" table ends before `moments`, or tells no Base: no service, one line, and the rest goes on.
    void WordsOlder(bool shorter)
    {
        if (shorter) g_xmlApi.struct_size = 176;
        else g_xmlApi.moments = 0x0E;
        StageWorded("words-a");
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        CHECK(Count("is not published") == 1 && Count("host: wxl.xml is not published") == 1 && Logged("words-a: no wxl.xml"));
        LoadGame();
        CHECK(!g_onElement && !g_onDone && g_keptFns.empty() && !g_globals.count("WXL_XmlSteps"));
        g_stage(3);
        g_stop();
    }

    // ---- wxl.dbc ----

    int Tables(const std::string& folder, bool given)
    {
        std::vector<std::string> files;
        uint32_t                 found = dbcfiles::kTableCount;
        if (given)
        {
            files = dbcfiles::ReadAll(folder, found);
            if (folder.empty() || !found)
            {
                std::printf("no folder of files given: skipped\n");
                return 77;
            }
        }
        else files = dbcfiles::MakeAll(), dbcfiles::Plant(files);
        Stage("tabled", g_built + "\\wxl-test-tabled\\wxl-test-tabled.dll", ManifestOf(g_built + "\\wxl-test-tabled\\wxl.json"));
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        CHECK(Logged("tabled: the service found, Spell refused: Spell: the client has not read it yet"));
        const auto get = reinterpret_cast<const WXL_DbcApi* (*)()>(GetProcAddress(GetModuleHandleA("tabled.dll"), "Test_Dbc"));
        const WXL_DbcApi* api = get ? get() : nullptr;
        CHECK(api);
        if (!api) return 0;
        // One the client holds with other columns, one it does not hold.
        char                   why[160];
        const dbcfiles::Table& map = dbcfiles::Named("Map");
        const uint32_t         at  = uint32_t(&map - dbcfiles::kTables);
        if (!given)
        {
            std::vector<std::string> spell(dbcfiles::kTableCount);
            spell[&dbcfiles::Named("Spell") - dbcfiles::kTables] = files[&dbcfiles::Named("Spell") - dbcfiles::kTables];
            spell[at] = files[at];
            ReadTables(spell);
            dbcfiles::Table shorter = map;
            --shorter.columns;
            for (auto& held : g_held)
                if (held->table == &map) held->table = &shorter;
            CHECK(!api->Open("Map", why, sizeof why) && !std::strcmp(why, "Map: this client holds it with other columns"));
            CHECK(!api->Open("Faction", why, sizeof why) && !std::strcmp(why, "Faction: this client does not hold it"));
            g_held.clear();
        }
        ReadTables(files);
        if (!given) dbcfiles::Rules(*api, kRowsLanguage, [](bool right, const char* what) {
            if (!right) std::printf("FAIL %s\n", what), ++g_failures;
        });
        // From two threads at once.
        uint32_t    other = 0;
        std::thread second([&] { other = dbcfiles::CompareAll(*api, files, kRowsLanguage, "a second thread"); });
        CHECK(dbcfiles::CompareAll(*api, files, kRowsLanguage, "the main thread") == found);
        second.join();
        CHECK(other == found && g_rowsWrong == 0);
        const WXL_DbcTable held = api->Open("Map", nullptr, 0);
        CHECK(held && api->RowCount(held));
        // The client ends: its table is gone, a handle still held answers nothing.
        g_stage(3);
        PoisonTables();
        CHECK(!api->Open("Map", why, sizeof why) && !std::strcmp(why, "Map: the client has not read it yet"));
        int32_t id = 77;
        CHECK(!api->RowCount(held) && !api->LowestId(held) && !api->HighestId(held) && api->PlaceOf(held, 1) == WXL_DBC_NONE && !api->IdAt(held, 0, &id) &&
              id == 77 && !api->Value(held, 0, 0) && !api->Text(held, 0, 1));
        g_stop();
        CHECK(g_trapped == 0 && FreeLibrary(g_dll));
        return 0;
    }

    void TablesNone()
    {
        g_lacks = "rows";
        Stage("tabled", g_built + "\\wxl-test-tabled\\wxl-test-tabled.dll", ManifestOf(g_built + "\\wxl-test-tabled\\wxl.json"));
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        CHECK(Logged("tabled: the service missing, Spell refused"));
        g_stage(3);
        g_stop();
    }

    // ---- an extension given by path ----

    int Given(const std::string& path)
    {
        if (path.empty() || GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES)
        {
            std::printf("no extension given: skipped\n");
            return 77;
        }
        const size_t slash = path.find_last_of("\\/");
        const std::string folder = path.substr(0, slash), name = path.substr(slash + 1, path.size() - slash - 5);
        Stage(name, path, ReadFile(folder + "\\wxl.json"));
        CHECK(g_start(&g_api) == 1);
        g_stage(1);
        g_stage(2);
        CHECK(Logged("extensions: loaded '" + name + "'"));
        BuildInterface(1, { "SHOW", "HIDE" }, "Interface\\GlueXML\\GlueXML.toc");
        g_frame();
        CHECK(g_sent.empty()); // nothing before the server speaks
        // The server's handshake on opcode 0x600, channel 0: an 8-byte header (channel, version 1, flags 1, request 0),
        // then a MessagePack map { op = 1, proto = 1, channels = {}, data = 0 }.
        g_connected = true;
        static const char bytes[] = "\x00\x00\x01\x01\x00\x00\x00\x00" "\x84" "\xA2op\x01" "\xA5proto\x01" "\xA8" "channels\x90" "\xA4" "data\x00";
        const std::string hello(bytes, sizeof bytes - 1);
        CHECK(Receive(0x600, hello) == 1);
        g_frame();
        // Its answer: one message on 0x601, channel 0, a map that says its own op and proto.
        CHECK(g_sent.size() == 1);
        if (g_sent.size() == 1)
        {
            const std::string& body = g_sent[0].body;
            CHECK(g_sent[0].opcode == 0x601 && body.size() > 8 && body[0] == 0 && body[1] == 0);
            CHECK(body.find("\xA2op\x01") != std::string::npos && body.find("\xA5proto\x01") != std::string::npos);
            std::printf("handshake answered: %zu bytes on 0x%X\n", body.size(), g_sent[0].opcode);
        }
        CHECK(!Logged("is disabled"));
        g_stage(3);
        CHECK(!GetModuleHandleA((name + ".dll").c_str()));
        g_stop();
        return 0;
    }
}

#include "tests/ClientLogin.hpp"

#include "tests/ClientCharacters.hpp"

#include "tests/ClientVariables.hpp"

#include "tests/ClientSpells.hpp"

#include "tests/ClientGivenSpells.hpp"

#include "tests/ClientModels.hpp"

#include "tests/ClientTypes.hpp"

#include "tests/ClientItems.hpp"

#include "tests/ClientSounds.hpp"

#include "tests/ClientAddons.hpp"

#include "tests/ClientHooks.hpp"

#include "tests/ClientLanguage.hpp"

#include "tests/ClientFilesAlone.hpp"

#include "tests/ClientStages.hpp"

#include "tests/ClientNumbers.hpp"

#include "tests/ClientAmounts.hpp"

#include "tests/ClientOtherState.hpp"

int main(int argc, char** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    if (argc < 6)
    {
        std::printf(
            "usage: wxl-client-stand-in "
            "<full|lines|lines-logless|lines-tableless|world|world-closing|world-stop|world-left|entities|entities-stop|entities-left|entities-"
            "client-fault|refused|missing|language|language-older|older|settings|script|script-older|script-short|script-globals|script-throws|"
            "storage|storage-end|storage-older|storage-none|storage-idle|progress|progress-none|looks|looks-none|"
            "looks-short|looks-given|unload-fault|client-fault|xml|xml-files|xml-alone|xml-short|xml-moments|dbc|dbc-none|dbc-given|"
            "drawing|drawing-longer|drawing-short|drawing-none|login|login-older|login-mouseless|characters|"
            "characters-end|characters-endless|characters-short|characters-none|variables|variables-any|variables-anyless|"
            "variables-short|variables-none|spells|spells-short|spells-none|"
            "given-spells|given-spells-closing|given-spells-older|given-spells-short|given-spells-none|"
            "tooltips|tooltips-older|tooltips-endless|models|models-older|types|types-older|types-pastless|items|items-held|items-short|"
            "items-none|sounds|sounds-short|sounds-none|addons|addons-older|addons-none|hooks|hooks-held|hooks-left|hooks-beside|hooks-before|hooks-old|hooks-below|hooks-guard|hooks-guard-in|hooks-ask|hooks-idle|hooks-short|hooks-none|other-state|other-state-older|stages|stages-"
            "creation|stages-blur|stages-blurless|stages-"
            "older|stages-short|stages-none|numbers|numbers-archives|numbers-none|"
            "amounts|amounts-itemless|"
            "amounts-pointless|amounts-short|"
            "amounts-none|given> "
            "<WarcraftXL64.dll> <built> <current> <scratch> "
            "[extension.dll]\n");
        return 2;
    }
    const std::string mode = argv[1];
    std::string       dll = argv[2], given = argc > 6 ? argv[6] : "";
    g_built   = argv[3];
    g_current = argv[4];
    g_root    = argv[5];
    for (std::string* s : { &dll, &g_built, &g_current, &g_root, &given })
        for (char& c : *s)
            if (c == '/') c = '\\';

    // The client's folder, made anew: its executable's DLL, Extensions\ and Logs\ under it.
    for (const char* sub : { "", "\\Extensions", "\\Logs" }) CreateDirectoryA((g_root + sub).c_str(), nullptr);
    CHECK(SetCurrentDirectoryA(g_root.c_str()));
    DeleteFileA("Logs\\wxl-core64.log");
    DeleteFileA("Logs\\Extensions.log");
    WIN32_FIND_DATAA entry{};
    for (HANDLE search = FindFirstFileA("Extensions\\*", &entry); search != INVALID_HANDLE_VALUE;)
    {
        if (entry.cFileName[0] != '.')
        {
            const std::string dir = std::string("Extensions\\") + entry.cFileName;
            for (const char* file : { ".dll", ".ini" }) DeleteFileA((dir + "\\" + entry.cFileName + file).c_str());
            DeleteFileA((dir + "\\wxl.json").c_str());
            RemoveDirectoryA(dir.c_str());
        }
        if (!FindNextFileA(search, &entry))
        {
            FindClose(search);
            break;
        }
    }
    CHECK(CopyFileA(dll.c_str(), "WarcraftXL64.dll", FALSE));
    g.tainted = &g_taint;

    g_dll   = LoadLibraryA("WarcraftXL64.dll");
    g_start = g_dll ? reinterpret_cast<int32_t (*)(const ext_host_api*)>(GetProcAddress(g_dll, "ext_host_start")) : nullptr;
    g_stop  = g_dll ? reinterpret_cast<void (*)(void)>(GetProcAddress(g_dll, "ext_host_stop")) : nullptr;
    if (!g_start || !g_stop)
    {
        std::printf("FAIL the DLL does not load or lacks an export (error %lu)\n", GetLastError());
        return 1;
    }
    int skipped = 0;
    if (mode == "full") Full();
    else if (mode == "lines") LinesTaken(Taking::Log);
    else if (mode == "lines-logless") LinesTaken(Taking::NullLog);
    else if (mode == "lines-tableless") LinesTaken(Taking::NoTable);
    else if (mode == "world") World();
    else if (mode == "world-closing") WorldClosing(true);
    else if (mode == "world-stop") WorldClosing(false);
    else if (mode == "world-left") WorldLeftThenClosing();
    else if (mode == "refused") Refused();
    else if (mode == "missing") MissingTable();
    else if (mode == "language") Language(false);
    else if (mode == "language-older") Language(true);
    else if (mode == "older") Older();
    else if (mode == "settings") Settings();
    else if (mode == "script") Scripts(false);
    else if (mode == "script-older") Scripts(true);
    else if (mode == "script-short") ScriptsShort();
    else if (mode == "script-globals") ScriptsWithoutGlobals();
    else if (mode == "script-throws") ScriptsThrow();
    else if (mode == "entities") Entities(0);
    else if (mode == "entities-stop") Entities(1);
    else if (mode == "entities-left") Entities(2);
    else if (mode == "entities-client-fault")
    {
        // Nothing catches the fault: the child ends on it, and its log holds no extension disabled for it.
        const DWORD code = RunChild("entities-client-fault-child", dll, g_root + "\\child");
        std::printf("the child ended with 0x%08lX\n", code);
        const std::string log = ReadFile(g_root + "\\child\\Logs\\wxl-core64.log") + ReadFile(g_root + "\\child\\Logs\\Extensions.log");
        CHECK(code == 0xC0000005);
        CHECK(logtext::Find(log, "entities-a: life 3, 1 entities") &&
              log.find("is disabled") == std::string::npos);
    }
    else if (mode == "entities-client-fault-child") EntitiesClientFaultChild();
    else if (mode == "storage") Storage();
    else if (mode == "storage-end") StorageEnd();
    else if (mode == "storage-older") StorageOlder();
    else if (mode == "storage-none") StorageNone();
    else if (mode == "storage-idle") StorageIdle();
    else if (mode == "progress") Progress();
    else if (mode == "progress-none") ProgressNone();
    else if (mode == "looks") Looks();
    else if (mode == "looks-none") LooksNone(false);
    else if (mode == "looks-short") LooksNone(true);
    else if (mode == "looks-given") skipped = LooksGiven(given);
    else if (mode == "unload-fault") UnloadFault();
    else if (mode == "client-fault")
    {
        // Nothing catches either fault: each child ends on it. Its log holds the extension that faulted before,
        // disabled, and not the one whose call the client faulted in.
        for (const char* child : { "client-fault-read-child", "client-fault-push-child" })
        {
            const DWORD code = RunChild(child, dll, g_root + "\\" + child);
            std::printf("%s ended with 0x%08lX\n", child, code);
            const std::string logs = g_root + "\\" + child + "\\Logs\\", log = ReadFile(logs + "wxl-core64.log") + ReadFile(logs + "Extensions.log");
            CHECK(code == 0xC0000005);
            CHECK(log.find("extensions: 'scripted-b' is disabled") != std::string::npos &&
                  log.find("extensions: 'scripted-a' is disabled") == std::string::npos);
        }
    }
    else if (mode == "client-fault-read-child") ClientFaultChild(false);
    else if (mode == "client-fault-push-child") ClientFaultChild(true);
    else if (mode == "xml") Words();
    else if (mode == "xml-files") Files();
    else if (mode == "xml-alone") FilesAlone();
    else if (mode == "xml-short") WordsOlder(true);
    else if (mode == "xml-moments") WordsOlder(false);
    else if (mode == "dbc") Tables("", false);
    else if (mode == "dbc-none") TablesNone();
    else if (mode == "dbc-given") skipped = Tables(given, true);
    else if (mode == "drawing") Drawing(false);
    else if (mode == "drawing-longer") Drawing(true);
    else if (mode == "drawing-first") DrawingFirst(offsetof(ext_drawing_api, set_picture));
    else if (mode == "drawing-turnless") DrawingFirst(offsetof(ext_drawing_api, set_turn));
    else if (mode == "drawing-maskless") DrawingFirst(offsetof(ext_drawing_api, set_masks));
    else if (mode == "drawing-effectless") DrawingFirst(offsetof(ext_drawing_api, set_effect));
    else if (mode == "drawing-ownless") DrawingFirst(offsetof(ext_drawing_api, set_own_drawing));
    else if (mode == "drawing-animationless") DrawingFirst(offsetof(ext_drawing_api, set_animation));
    else if (mode == "drawing-groupless") DrawingFirst(offsetof(ext_drawing_api, set_group_end));
    else if (mode == "drawing-textless") DrawingFirst(offsetof(ext_drawing_api, set_text));
    else if (mode == "drawing-lookless") DrawingFirst(offsetof(ext_drawing_api, set_look));
    else if (mode == "drawing-scaleless") DrawingFirst(offsetof(ext_drawing_api, set_scale));
    else if (mode == "drawing-startless") DrawingFirst(offsetof(ext_drawing_api, play_from));
    else if (mode == "drawing-cornerless") DrawingFirst(offsetof(ext_drawing_api, set_corners));
    else if (mode == "drawing-short") DrawingNone(true);
    else if (mode == "drawing-none") DrawingNone(false);
    else if (mode == "login") Login();
    else if (mode == "login-older") LoginOlder(true);
    else if (mode == "login-mouseless") LoginOlder(false);
    else if (mode == "characters") CharacterScreens();
    else if (mode == "characters-end") CharacterScreensEnd(false);
    else if (mode == "characters-endless") CharacterScreensEnd(true);
    else if (mode == "characters-short") CharacterScreensNone(true);
    else if (mode == "characters-none") CharacterScreensNone(false);
    else if (mode == "variables") Variables();
    else if (mode == "variables-any") VariablesAny(false);
    else if (mode == "variables-anyless") VariablesAny(true);
    else if (mode == "variables-short") VariablesNone(true);
    else if (mode == "variables-none") VariablesNone(false);
    else if (mode == "spells") Spells();
    else if (mode == "spells-short") SpellsNone(true);
    else if (mode == "spells-none") SpellsNone(false);
    else if (mode == "given-spells") GivenSpells();
    else if (mode == "given-spells-closing") GivenSpellsClosing();
    else if (mode == "given-spells-older") GivenSpellsNone(offsetof(ext_rows_api, use_newer));
    else if (mode == "given-spells-short") GivenSpellsNone(offsetof(ext_rows_api, give_spells));
    else if (mode == "given-spells-none") GivenSpellsNone(0);
    else if (mode == "tooltips") Tooltips();
    else if (mode == "tooltips-older") TooltipsOlder(true);
    else if (mode == "tooltips-endless") TooltipsOlder(false);
    else if (mode == "models") Models();
    else if (mode == "models-older") ModelsOlder();
    else if (mode == "types") Types();
    else if (mode == "types-older") TypesOlder(offsetof(ext_widgets_api, set_model_animation));
    else if (mode == "types-pastless") TypesOlder(offsetof(ext_widgets_api, set_mouse));
    else if (mode == "items") Items();
    else if (mode == "items-held") ItemsHeld();
    else if (mode == "items-short") ItemsNone(true);
    else if (mode == "items-none") ItemsNone(false);
    else if (mode == "sounds") HeldSoundsServed();
    else if (mode == "sounds-short") HeldSoundsNone(true);
    else if (mode == "sounds-none") HeldSoundsNone(false);
    else if (mode == "addons") AddonsServed(false);
    else if (mode == "addons-older") AddonsServed(true);
    else if (mode == "addons-none") AddonsNone();
    else if (mode == "hooks") HooksServed();
    else if (mode == "hooks-held") HooksHeld(true);
    else if (mode == "hooks-left") HooksHeld(false);
    else if (mode == "hooks-beside") HooksBeside(false);
    else if (mode == "hooks-before") HooksBeside(true);
    else if (mode == "hooks-old") HooksOld();
    else if (mode == "hooks-below") HooksBelow();
    else if (mode == "hooks-guard") HooksGuard(false);
    else if (mode == "hooks-guard-in") HooksGuard(true);
    else if (mode == "hooks-ask") HooksAsk();
    else if (mode == "hooks-idle") HooksIdle();
    else if (mode == "hooks-short") HooksNone(true);
    else if (mode == "hooks-none") HooksNone(false);
    else if (mode == "other-state") OtherState(false);
    else if (mode == "other-state-older") OtherState(true);
    else if (mode == "stages") StagesServed();
    else if (mode == "stages-creation") StagesCreation(false);
    else if (mode == "stages-blur") StagesBlur(true);
    else if (mode == "stages-blurless") StagesBlur(false);
    else if (mode == "stages-older") StagesCreation(true);
    else if (mode == "numbers") Numbers(NumberedBy::Storage);
    else if (mode == "numbers-archives") Numbers(NumberedBy::Archives);
    else if (mode == "numbers-none") Numbers(NumberedBy::Nobody);
    else if (mode == "stages-short") StagesNone(true);
    else if (mode == "stages-none") StagesNone(false);
    else if (mode == "amounts") ShownAmounts();
    else if (mode == "amounts-itemless") ShownAmountsFirst(false);
    else if (mode == "amounts-pointless") ShownAmountsFirst(true);
    else if (mode == "amounts-short") ShownAmountsNone(true);
    else if (mode == "amounts-none") ShownAmountsNone(false);
    else if (mode == "given") skipped = Given(given);
    else return 2;
    if (skipped) return skipped;
    g_failures += logtext::Unlisted();
    std::printf("%s: %d failure(s)\n", mode.c_str(), g_failures);
    // Without this process's static destructors, as a client that exits.
    ExitProcess(g_failures == 0 ? 0 : 1);
}
