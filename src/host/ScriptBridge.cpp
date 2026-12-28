// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.script service over a 64-bit client's "lua", "interface" and "widgets" tables: the registry
// (runtime/script/Script.hpp) keeps the functions, the calls and the kept functions, the client does the rest.
//
// A call. The client calls Dispatch from a script function of its own, unprotected. Dispatch enters the client's
// protected call, and Trampoline, inside it, has the registry run the extension's function under the owners' guard.
// That function only reads and describes its result, so it comes back, its destructors run, and no frame of an
// extension is on the stack when Trampoline pushes the result or raises the error it described. A push that fails
// and the error are jumps to the protected call, over Trampoline alone, which holds no object with a destructor;
// Dispatch then gives the call's record back and answers the -1 that has the client raise the value again.
//
// A kept function is the client's: it keeps it, calls it in a protected call under the taint it was kept with (the
// taint in place when it was kept without one), puts the taint back and sends an error to its error handler. The
// host only passes the arguments, pushed inside that protected call. A value that can be called is kept as a function
// is, an argument is compared with the value kept, and the arguments of a call are passed on, all by the client.
//
// A kept function called as the client's own (FunctionCallOwn) is that same call inside AsOwn: no taint is in place, so one
// kept without runs clean and its arguments are clean; the client still gives one kept with a taint its own, and lets a
// taint rise for what the function reads. AsOwn puts back what it found when the call has returned, and the call raises
// nothing. It keeps the collector stopped.
//
// An object is the client's too: it makes the userdata, checks a method's argument 1 by type, and says the end of each
// object, from a collection or while the old script state closes. The host notes that number and nothing else there;
// the extensions hear it from the frame. The objects are not ended at an interface load: the client has said every
// end by then, and an object made since belongs to the new state.
//
// The text of a global. A value an addon wrote must leave the script that called with that addon's taint, as if it had
// read the global itself. The client tells the taint to the code that runs, here the protected call, and leaves it on a
// script it found clean once that call has ended, by a result or by an error; one it found tainted keeps its own. The
// same holds for what an addon wrote in a table the extension walks (LuaValuesBridge.cpp). So nothing is done here for
// it, but the read must not run inside AsOwn, where no taint rises. The results are pushed after the read, under that
// taint. A client without get_global puts the taint back as found: Host::Global is null there and no text is given.
//
// The tooltips of the login screens are the client's own, given or not at their next load. The host keeps who asked for them, and
// tells the client from its frame when the last of those has ended: an extension can end inside a call the client is in.
//
// The size of a tooltip is told straight on: the client lays it out after the call. The end of a widget is not: the client answers
// nothing until its notice returns, which an extension that is told would not expect. Its number is noted there, and told from the
// frame, or when a new interface begins, before its first file. The client has each of the two functions while an extension listens.
//
// The outfit of a model frame is one for the frame, and the client does not know who gave it: the core notes that, and takes it off from
// the frame when that extension has ended. The note is made before the client is asked, since the OnUpdateModel of the frame runs
// inside: it may give the frame another outfit, or end the extension. The display of a frame is not noted. The client does not
// tell whether a script has put a unit in its place since, and emptying the frame would take that unit away.
//
// The animation held on a frame and the keeping of its model are noted in the same way, and end with their extension from the frame. The
// models that can be drawn and the buttons of the mouse are told straight on, inside the client's notice.
//
// A script type is the client's and stays there: it knows no owner. The core notes who had the name first, to say it to another that
// asks for other arguments. Its script runs with the taint of its function; the arguments are pushed with none in place, in a protected
// call of their own, and the client then takes them from the stack outside of it, as for its own scripts.
//
// A client without "widgets", or whose "lua" table ends before forward_function, still gets the functions: a widget
// and a function argument then read as none, with one line in the log.

#include "host/Bridges.hpp"

#include "common/Log.hpp"
#include "host/ClientTables.hpp"
#include "host/Listeners.hpp"
#include "runtime/Owners.hpp"
#include "runtime/extensions/Services.hpp"
#include "runtime/script/Interface.hpp"
#include "runtime/script/Script.hpp"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace
{
    namespace lua     = wxl::host::client::lua;
    namespace ui      = wxl::host::client::ui;
    namespace widgets = wxl::host::client::widgets;
    namespace objects = wxl::host::client::objects;
    namespace script  = wxl::runtime::script;
    namespace owners  = wxl::runtime::owners;

    /// One call of an added function; a call made from inside another has its own.
    struct Calling
    {
        void*         state;
        void*         entry;
        int           args;
        int           answer; ///< the protected call's: the count of results, or -1
        script::Call* call;
    };

    /// What the protected call calls. A script error leaves it by a jump: no object with a destructor here, and the
    /// extension's function has returned by then.
    int Trampoline(void* state, void* context)
    {
        auto* c = static_cast<Calling*>(context);
        script::Run(c->call);
        if (script::OutcomeOf(c->call) != script::Outcome::Returned) lua::Error(state, script::Message(c->call));
        return script::Results(c->call, state);
    }

    /// What the client's own script function calls for an added name.
    int Dispatch(void* state, void* user)
    {
        // Once the client's tables are let go nothing can be read, pushed or raised: no result.
        if (!wxl::host::client::g_lua) return 0;
        // The record is taken here, outside the protected call: a function that raises a script error by hand jumps
        // over the registry, and End still finds the record and puts the current owner back.
        Calling c{ state, user, lua::Top(state), 0, script::Open(user, state) };
        c.answer = lua::Protect(state, c.args, &Trampoline, &c);
        script::End(c.call);
        return c.answer;
    }

    bool Register(const char* name, void* entry) { return ui::RegisterFunction(name, &Dispatch, entry) != 0; }

    bool g_toldWidgets = false, g_toldKept = false;

    uint64_t WidgetAt(void* state, int index)
    {
        if (wxl::host::client::g_widgets) return widgets::FromScript(state, index);
        if (!g_toldWidgets) WLOG_WARN("script: this client has no \"widgets\" table: a widget argument reads as none");
        g_toldWidgets = true;
        return 0;
    }

    uint64_t Keep(void* state, int index)
    {
        if (lua::HasKept()) return lua::Keep(state, index);
        if (!g_toldKept)
            WLOG_WARN("script: this client keeps no script function (its \"lua\" table ends before forward_function): a "
                      "function argument reads as none");
        g_toldKept = true;
        return 0;
    }

    // ---- objects: the client's, when it has the table ------------------------------------------------------------

    bool TakesTables() { return wxl::host::client::g_objects != nullptr; }

    /// From inside the client, a collection or a create included: only the note.
    void OnEnded(uint64_t object) { script::ObjectEnded(object); }

    uint32_t TypeAdd(const char* name, const script::HostMethod* methods, uint32_t count)
    {
        std::vector<ext_method> list;
        for (uint32_t i = 0; i < count; ++i) list.push_back(ext_method{ methods[i].name, &Dispatch, methods[i].entry });
        return objects::AddType(name, list.data(), count, &OnEnded);
    }

    const char* Text(void* state, int index, size_t* size) { return lua::ToLString(state, index, size); }
    void        PushText(void* state, const char* bytes, size_t size) { lua::PushLString(state, bytes, size); }
    int         PushWidget(void* state, uint64_t widget) { return widgets::Push(state, widget) > 0 ? 1 : 0; }
    /// The registry's push, inside the client's protected call. It answers less than 0, with nothing pushed, when the
    /// stack has no room for its values: that is raised here as a script error, which has the client answer 0 without
    /// calling the function. No object with a destructor: the error is a jump.
    struct Passing
    {
        int (*push)(void*, void*);
        void* user;
    };
    int Pass(void* state, void* context)
    {
        const auto* p      = static_cast<const Passing*>(context);
        const int   pushed = p->push(state, p->user);
        if (pushed < 0) lua::Error(state, "more values than the script stack takes: the function is not called");
        return pushed < 0 ? 0 : pushed;
    }
    int CallKept(uint64_t kept, int (*push)(void*, void*), void* user)
    {
        const Passing passing{ push, user };
        return lua::CallKept(kept, &Pass, const_cast<Passing*>(&passing));
    }
    struct OwnCall
    {
        uint64_t kept;
        int (*push)(void*, void*);
        void* user;
        int   returned;
    };
    int CallKeptOwn(uint64_t kept, int (*push)(void*, void*), void* user)
    {
        OwnCall call{ kept, push, user, 0 };
        lua::AsOwn(
            [](void* context) {
                auto* const c = static_cast<OwnCall*>(context);
                c->returned   = CallKept(c->kept, c->push, c->user);
            },
            &call);
        return call.returned;
    }
    struct OwnScript
    {
        uint64_t    frame;
        const char* name;
        Passing     passing;
        int         ran;
    };
    int RunScript(uint64_t frame, const char* name, int (*push)(void*, void*), void* user)
    {
        OwnScript run{ frame, name, { push, user }, 0 };
        lua::AsOwn(
            [](void* context) {
                auto* const run   = static_cast<OwnScript*>(context);
                void* const state = lua::State();
                if (!state) return;
                const int top   = lua::Top(state);
                const int count = lua::Protect(state, 0, &Pass, &run->passing);
                // The script may have closed the state when RunScript returns: the stack is the client's to put back.
                if (count >= 0) run->ran = widgets::RunScript(run->frame, run->name, count);
                else lua::SetTop(state, top);
            },
            &run);
        return run.ran;
    }
    int Forward(uint64_t kept, int (*push)(void*, void*), void* user, void* from, int first)
    {
        const Passing passing{ push, user };
        return lua::Forward(kept, &Pass, const_cast<Passing*>(&passing), from, first);
    }
    int Room(void* state, int extra) { return lua::CheckStack(state, extra) ? 1 : 0; }

    /// Its text. The taint of the value is told to the code that runs, and so to the script that called.
    const char* Global(void* state, const char* name, size_t, size_t* size)
    {
        if (!lua::CheckStack(state, 1)) return nullptr;
        const int type = lua::GetGlobal(state, name);
        if (type < 0) return nullptr;
        // The table of the globals holds the string after the pop, and nothing runs until the caller has copied it.
        const char* const bytes = type == 4 ? lua::ToLString(state, -1, size) : nullptr;
        lua::SetTop(state, -2);
        return bytes;
    }

    // ---- the mouse, and the tooltips of the login screens ----------------------------------------------------------

    std::vector<owners::Id> g_tooltipAsked;
    bool                    g_tooltipOn = false; ///< what the client was told

    bool SyncTooltip()
    {
        if (g_tooltipOn == !g_tooltipAsked.empty()) return true;
        if (!ui::SetLoginTooltip(!g_tooltipAsked.empty())) return false;
        g_tooltipOn = !g_tooltipOn;
        return true;
    }

    uint32_t DropTooltip(owners::Id owner) { return static_cast<uint32_t>(std::erase(g_tooltipAsked, owner)); }

    WXL_Widget __cdecl ApiMouseFocus() { return wxl::runtime::iface::IsMainThread() ? widgets::MouseFocus() : 0; }

    int __cdecl ApiLoginTooltip(int on)
    {
        const owners::Id owner = owners::Current();
        if (!wxl::runtime::iface::IsMainThread() || !owners::Running(owner)) return WXL_E_DENIED;
        DropTooltip(owner);
        if (on) g_tooltipAsked.push_back(owner);
        if (SyncTooltip()) return WXL_OK;
        if (on) DropTooltip(owner);
        return WXL_E_DENIED;
    }

    // ---- tooltips, and the end of widgets --------------------------------------------------------------------------

    using WidgetFn = void(__cdecl*)(void* user, WXL_Widget widget);
    using ButtonFn = void(__cdecl*)(void* user, WXL_Widget frame, uint32_t button, int down);

    wxl::host::Listeners<WidgetFn> g_sized, g_ends, g_ready;
    wxl::host::Listeners<ButtonFn> g_buttons;
    bool                           g_sizedSet = false, g_endsSet = false, g_readySet = false, g_buttonsSet = false; ///< what the client has
    std::vector<uint64_t>          g_ended;                               ///< not told yet
    bool                           g_tellingEnds = false;

    void OnTooltip(uint64_t tooltip)
    {
        g_sized.Each("WXL_ScriptApi::OnTooltipSized", [tooltip](WidgetFn fn, void* user) { fn(user, tooltip); });
    }
    /// From inside the client, which answers nothing meanwhile: only the note.
    void OnWidgetEnded(uint64_t widget) { g_ended.push_back(widget); }

    void TellEnds()
    {
        if (g_tellingEnds) return;
        g_tellingEnds = true;
        while (!g_ended.empty())
            for (const uint64_t widget : std::exchange(g_ended, {})) // one may end another
                g_ends.Each("WXL_ScriptApi::OnWidgetEnd", [widget](WidgetFn fn, void* user) { fn(user, widget); });
        g_tellingEnds = false;
    }

    void OnReady(uint64_t frame)
    {
        g_ready.Each("WXL_ScriptApi::OnModelReady", [frame](WidgetFn fn, void* user) { fn(user, frame); });
    }
    void OnButton(uint64_t frame, uint32_t button, int down)
    {
        g_buttons.Each("WXL_ScriptApi::OnMouseButton", [=](ButtonFn fn, void* user) { fn(user, frame, button, down); });
    }

    void SyncWidgets()
    {
        if (g_sized.Any() != g_sizedSet && widgets::SetTooltipSized(g_sizedSet ? nullptr : &OnTooltip)) g_sizedSet = !g_sizedSet;
        if (g_ends.Any() != g_endsSet && widgets::SetEnded(g_endsSet ? nullptr : &OnWidgetEnded)) g_endsSet = !g_endsSet;
        if (g_ready.Any() != g_readySet && widgets::SetModelReady(g_readySet ? nullptr : &OnReady)) g_readySet = !g_readySet;
        if (g_buttons.Any() != g_buttonsSet && widgets::SetMouseButton(g_buttonsSet ? nullptr : &OnButton)) g_buttonsSet = !g_buttonsSet;
    }

    /// Adds one of the caller's.
    template <class Fn>
    int Listen(wxl::host::Listeners<Fn>& list, Fn fn, void* user)
    {
        if (!fn) return WXL_E_INVALID_ARGUMENT;
        const owners::Id owner = owners::Current();
        if (!wxl::host::client::g_widgets || !wxl::runtime::iface::IsMainThread() || !owners::Running(owner)) return WXL_E_DENIED;
        list.Add(owner, fn, user);
        SyncWidgets();
        return WXL_OK;
    }

    WXL_Widget __cdecl ApiTooltipLine(WXL_Widget tooltip, uint32_t line, int right)
    {
        return wxl::runtime::iface::IsMainThread() ? widgets::TooltipLine(tooltip, line, right) : 0;
    }
    int __cdecl ApiOnTooltipSized(WidgetFn fn, void* user) { return Listen(g_sized, fn, user); }
    int __cdecl ApiOnWidgetEnd(WidgetFn fn, void* user) { return Listen(g_ends, fn, user); }

    // ---- the models of a window --------------------------------------------------------------------------------------

    /// What an extension gave a frame: its outfit, the display it shows, the animation it holds, the keeping of its model, what of the
    /// mouse goes past it.
    struct Given
    {
        owners::Id owner;
        uint32_t   display; ///< of the first two
        uint64_t   serial;  ///< of the call that gave it, all counted together
        bool       ended;   ///< its extension is gone, to take back; not of a display
    };
    struct GivenOnes : std::map<WXL_Widget, Given>
    {
        static constexpr size_t kSweep  = 64;
        size_t                  sweepAt = kSweep; ///< the count at which those of ended frames are looked for

        void Sweep()
        {
            if (size() < sweepAt) return;
            std::erase_if(*this, [](const auto& one) { return !widgets::Alive(one.first); });
            sweepAt = std::max(kSweep, size() * 2);
        }
        std::optional<Given> Of(WXL_Widget frame) const
        {
            const auto found = find(frame);
            return found == end() ? std::nullopt : std::optional(found->second);
        }
        /// Whether what `frame` has is still that of the call.
        bool Still(WXL_Widget frame, uint64_t serial) const
        {
            const auto found = find(frame);
            return found != end() && found->second.serial == serial;
        }
        void Forget() { clear(), sweepAt = kSweep; }
    };
    GivenOnes g_worn, g_shown; ///< what a script of the client put in the place of a display is not known: it stays in g_shown
    GivenOnes g_posed, g_keeping, g_past;
    uint64_t  g_givenSerial = 0;
    bool      g_givenEnded  = false; ///< one of them is to be taken back

    /// Has the client take what the current extension gives the frame, noted before since a script may run inside. One such a script gives
    /// meanwhile stays noted.
    template <class Ask>
    bool Give(GivenOnes& ones, WXL_Widget frame, uint32_t display, Ask&& ask)
    {
        ones.Sweep();
        const uint64_t serial = ++g_givenSerial;
        auto           before = ones.Of(frame);
        ones[frame]           = Given{ owners::Current(), display, serial, false };
        if (ask()) return true;
        if (!ones.Still(frame, serial)) return false;
        // The one before stays on the frame, whose extension may have ended inside the call.
        ones.erase(frame);
        if (before)
        {
            before->ended |= !owners::Running(before->owner);
            g_givenEnded |= before->ended;
            ones[frame] = *before;
        }
        return false;
    }

    /// Has the client take it from the frame, whoever gave it. One given meanwhile, by a script the client ran, stays noted.
    template <class Ask>
    bool Release(GivenOnes& ones, WXL_Widget frame, Ask&& ask)
    {
        const auto     found  = ones.find(frame);
        const uint64_t serial = found == ones.end() ? 0 : found->second.serial;
        const bool     done   = ask() != 0;
        if (done && ones.Still(frame, serial)) ones.erase(frame);
        return done;
    }

    /// Shows a display in the frame, for the current extension; 0 empties it.
    bool Show(WXL_Widget frame, uint32_t display)
    {
        return Give(g_shown, frame, display, [=] { return widgets::SetModelDisplay(frame, display); });
    }

    /// Whether the frame would show a bare body without this outfit: the display it dresses is there by an extension, and not by another
    /// one that gave it after the outfit.
    bool LeavesBare(WXL_Widget frame, const Given& worn)
    {
        const auto shown = g_shown.Of(frame);
        return shown && shown->display == worn.display && (shown->owner == worn.owner || shown->serial < worn.serial);
    }

    uint32_t DropGiven(GivenOnes& ones, owners::Id owner)
    {
        uint32_t count = 0;
        for (auto& [frame, given] : ones)
            if (given.owner == owner && !given.ended) given.ended = true, ++count;
        g_givenEnded |= count != 0;
        return count;
    }

    /// Takes back what ended extensions gave: ask(frame, given) has the client do it.
    template <class Ask>
    void TakeBack(GivenOnes& ones, Ask&& ask)
    {
        std::vector<WXL_Widget> ended;
        for (const auto& [frame, given] : ones)
            if (given.ended) ended.push_back(frame);
        for (const WXL_Widget frame : ended)
        {
            const auto given = ones.Of(frame);
            if (!given || !given->ended) continue;
            ask(frame, *given);
            // Refused or not: the frame is gone, or the memory ran out, and it is not asked for again. One a script gave meanwhile stays.
            if (ones.Still(frame, given->serial)) ones.erase(frame);
        }
    }

    void TakeBackEnded()
    {
        g_givenEnded = false;
        TakeBack(g_worn, [](WXL_Widget frame, const Given& worn) {
            // Emptied first, so no bare body is made. A script that runs inside may give another outfit, which then stays.
            if (LeavesBare(frame, worn)) Show(frame, 0);
            if (g_worn.Still(frame, worn.serial)) widgets::SetModelOutfit(frame, nullptr);
        });
        TakeBack(g_posed, [](WXL_Widget frame, const Given&) { widgets::SetModelAnimation(frame, -1, -1); });
        TakeBack(g_keeping, [](WXL_Widget frame, const Given&) { widgets::KeepModel(frame, 0); });
        // From the frame no addon asks: it is never blocked.
        TakeBack(g_past, [](WXL_Widget frame, const Given&) { widgets::SetMouse(frame, 0, 0); });
    }

    void ForgetGiven()
    {
        for (GivenOnes* const ones : { &g_worn, &g_shown, &g_posed, &g_keeping, &g_past }) ones->Forget();
        g_givenEnded = false;
    }

    bool Allowed() { return wxl::runtime::iface::IsMainThread() && owners::Running(owners::Current()); }

    int __cdecl ApiModelDisplay(WXL_Widget frame, uint32_t display)
    {
        return Allowed() && Show(frame, display) ? WXL_OK : WXL_E_DENIED;
    }

    int __cdecl ApiModelOutfit(WXL_Widget frame, const WXL_ModelOutfit* outfit)
    {
        if (!Allowed()) return WXL_E_DENIED;
        if (!outfit) return Release(g_worn, frame, [=] { return widgets::SetModelOutfit(frame, nullptr); }) ? WXL_OK : WXL_E_DENIED;
        if (outfit->structSize < offsetof(WXL_ModelOutfit, items) + sizeof outfit->items) return WXL_E_INVALID_ARGUMENT;
        ext_model_outfit asked = {
            sizeof(ext_model_outfit), outfit->display, outfit->race, outfit->sex, outfit->classId, outfit->skin,
            outfit->face, outfit->hairStyle, outfit->hairColour, outfit->facialHair, {},
        };
        std::copy_n(outfit->items, WXL_OUTFIT_ITEMS, asked.items);
        return Give(g_worn, frame, asked.display, [&] { return widgets::SetModelOutfit(frame, &asked); }) ? WXL_OK : WXL_E_DENIED;
    }

    int __cdecl ApiModelAnimation(WXL_Widget frame, int32_t animation, int32_t variation)
    {
        const auto ask = [=] { return widgets::SetModelAnimation(frame, animation, variation); };
        if (!Allowed()) return WXL_E_DENIED;
        return (animation == -1 ? Release(g_posed, frame, ask) : Give(g_posed, frame, 0, ask)) ? WXL_OK : WXL_E_DENIED;
    }

    int __cdecl ApiModelKeep(WXL_Widget frame, int on)
    {
        const auto ask = [=] { return widgets::KeepModel(frame, on ? 1 : 0); };
        if (!Allowed()) return WXL_E_DENIED;
        return (on ? Give(g_keeping, frame, 0, ask) : Release(g_keeping, frame, ask)) ? WXL_OK : WXL_E_DENIED;
    }

    /// With the taint in place: whose script asks decides in combat.
    int __cdecl ApiMousePast(WXL_Widget frame, uint32_t flags, uint32_t buttons)
    {
        int        answer = WXL_MOUSE_REFUSED;
        const auto ask    = [&] { return (answer = widgets::SetMouse(frame, flags, buttons)) == WXL_MOUSE_DONE; };
        if (!Allowed()) return WXL_MOUSE_REFUSED;
        if (flags || buttons) Give(g_past, frame, 0, ask);
        else Release(g_past, frame, ask);
        return answer;
    }

    int __cdecl ApiOnModelReady(WidgetFn fn, void* user) { return Listen(g_ready, fn, user); }
    int __cdecl ApiOnMouseButton(ButtonFn fn, void* user) { return Listen(g_buttons, fn, user); }
    int __cdecl ApiSliderHeld(WXL_Widget slider) { return Allowed() && widgets::ThumbHeld(slider) ? 1 : 0; }

    // ---- script types ------------------------------------------------------------------------------------------------

    struct ScriptType
    {
        std::string name, arguments, owner; ///< that of the first that had it, which may be gone
    };
    std::vector<ScriptType> g_types;

    /// The text of an extension, read before the client is entered; false when it is too long.
    template <size_t Size>
    bool Read(char (&into)[Size], const char* text)
    {
        const size_t length = strnlen(text, Size);
        if (length == Size) return false;
        std::copy_n(text, length, into);
        into[length] = '\0';
        return true;
    }

    int __cdecl ApiDeclareScript(const char* kind, const char* name, const char* arguments)
    {
        const owners::Id owner = owners::Current();
        if (!Allowed()) return WXL_E_DENIED;
        char kindRead[64], nameRead[64], argumentsRead[256];
        if (!kind || !name || !Read(kindRead, kind) || !Read(nameRead, name) || !Read(argumentsRead, arguments ? arguments : "self"))
            return WXL_E_INVALID_ARGUMENT;
        const auto known =
            std::find_if(g_types.begin(), g_types.end(), [&](const ScriptType& type) { return !_stricmp(type.name.c_str(), nameRead); });
        if (widgets::DeclareScript(kindRead, nameRead, argumentsRead))
        {
            if (known == g_types.end()) g_types.push_back({ nameRead, argumentsRead, owners::Name(owner) });
            return WXL_OK;
        }
        if (known != g_types.end() && known->arguments != argumentsRead)
            WLOG_WARN("script: '%s' does not get the script type %s with the arguments %s: '%s' has it with %s", owners::Name(owner),
                      nameRead, argumentsRead, known->owner.c_str(), known->arguments.c_str());
        else
            WLOG_WARN("script: '%s' does not get the script type %s for %s with the arguments %s: the client has it, or takes no such "
                      "name, kind or "
                      "arguments",
                      owners::Name(owner), nameRead, kindRead, argumentsRead);
        return WXL_E_DENIED;
    }

    /// From what is noted alone.
    int __cdecl ApiModelGiven(WXL_Widget frame, WXL_ModelGiven* given)
    {
        if (!Allowed()) return WXL_E_DENIED;
        if (!given || given->structSize < offsetof(WXL_ModelGiven, outfitOwn) + sizeof given->outfitOwn) return WXL_E_INVALID_ARGUMENT;
        const Given shown = g_shown.Of(frame).value_or(Given{}), worn = g_worn.Of(frame).value_or(Given{});
        given->display    = shown.display;
        given->displayOwn = shown.display && shown.owner == owners::Current();
        given->outfit     = worn.display;
        given->outfitOwn  = worn.display && worn.owner == owners::Current();
        return WXL_OK;
    }

    const script::Host g_host = {
        &Register,        &lua::Top,        &lua::Type,        &lua::ToNumber,     &lua::ToBoolean,   &Text,
        &WidgetAt,        &Keep,            &lua::IsSecure,    &lua::PushNil,      &lua::PushBoolean, &lua::PushNumber,
        &PushText,        &PushWidget,      &widgets::Alive,   &widgets::Type,     &widgets::IsType,  &widgets::Name,
        &widgets::Parent, &widgets::Shown,  &widgets::Visible, &widgets::Rect,     &widgets::Scale,   &widgets::Alpha,
        &CallKept,        &lua::Drop,       &TakesTables,     &TypeAdd,          &objects::Create, &objects::FromScript,
        &objects::Push,   &objects::Alive,  &objects::Hold,   &objects::Release, &lua::IsKept,     &Forward,
        &Room,            &Global,          &CallKeptOwn,      &RunScript,
    };
}

namespace wxl::host
{
    bool PublishScript()
    {
        if (!client::g_lua || !client::g_interface) return false;
        // A client without "objects": no type is made and no dotted name is passed on, each said once in the log.
        static script::Host host = g_host;
        if (!client::g_objects) host.TakesTables = nullptr, host.TypeAdd = nullptr;
        // A client from before get_global: a table is a value all the same, and GlobalText answers 0.
        if (!lua::HasGlobals()) host.Global = nullptr;
        if (!widgets::HasTypes()) host.RunScript = nullptr;
        script::Bind(&host);
        // A client that keeps no script function can neither compare one nor pass arguments on: the table published
        // then ends before FunctionIs, which is what an extension asks at its start. Its other members are the
        // registry's, and nothing reads the size but the extensions.
        static WXL_ScriptApi table = *script::Api();
        if (!lua::HasKept()) table.structSize = offsetof(WXL_ScriptApi, FunctionIs);
        // It ends before MouseFocus for a client that has not both, as that of the 32-bit core does.
        else if (widgets::HasMouse() && ui::HasLogin())
        {
            table.structSize   = sizeof table;
            table.MouseFocus   = &ApiMouseFocus;
            table.LoginTooltip = &ApiLoginTooltip;
            owners::OnDisable("requests of login tooltips", &DropTooltip);
            // Then before TooltipLine, OnWidgetEnd, ModelDisplay, ModelAnimation and MousePast, for a client that has not those.
            if (!widgets::HasTooltips()) table.structSize = offsetof(WXL_ScriptApi, TooltipLine);
            else
            {
                table.TooltipLine    = &ApiTooltipLine;
                table.OnTooltipSized = &ApiOnTooltipSized;
                owners::OnDisable("tooltip listeners", [](owners::Id owner) { return g_sized.Drop(owner); });
                if (!widgets::HasEnds()) table.structSize = offsetof(WXL_ScriptApi, OnWidgetEnd);
                else
                {
                    table.OnWidgetEnd = &ApiOnWidgetEnd;
                    owners::OnDisable("widget end listeners", [](owners::Id owner) { return g_ends.Drop(owner); });
                    if (!widgets::HasModels()) table.structSize = offsetof(WXL_ScriptApi, ModelDisplay);
                    else
                    {
                        table.ModelDisplay = &ApiModelDisplay;
                        table.ModelOutfit  = &ApiModelOutfit;
                        table.ModelGiven   = &ApiModelGiven;
                        owners::OnDisable("outfits", [](owners::Id owner) { return DropGiven(g_worn, owner); });
                        if (!widgets::HasTypes()) table.structSize = offsetof(WXL_ScriptApi, ModelAnimation);
                        else
                        {
                            table.ModelAnimation = &ApiModelAnimation;
                            table.ModelKeep      = &ApiModelKeep;
                            table.OnModelReady   = &ApiOnModelReady;
                            table.OnMouseButton  = &ApiOnMouseButton;
                            table.SliderHeld     = &ApiSliderHeld;
                            table.DeclareScript  = &ApiDeclareScript;
                            owners::OnDisable("held animations", [](owners::Id owner) { return DropGiven(g_posed, owner); });
                            owners::OnDisable("kept models", [](owners::Id owner) { return DropGiven(g_keeping, owner); });
                            owners::OnDisable("model listeners", [](owners::Id owner) { return g_ready.Drop(owner); });
                            owners::OnDisable("mouse listeners", [](owners::Id owner) { return g_buttons.Drop(owner); });
                            if (!widgets::HasMousePast()) table.structSize = offsetof(WXL_ScriptApi, MousePast);
                            else
                            {
                                table.MousePast = &ApiMousePast;
                                owners::OnDisable("frames the mouse goes past", [](owners::Id owner) { return DropGiven(g_past, owner); });
                            }
                        }
                    }
                }
            }
        }
        runtime::extensions::PublishInterface(WXL_SCRIPT_API_NAME, WXL_SCRIPT_API_VERSION, &table);
        return true;
    }

    void WithdrawScript()
    {
        g_tooltipAsked.clear();
        SyncTooltip();
        g_sized.Clear();
        g_ends.Clear();
        g_ready.Clear();
        g_buttons.Clear();
        SyncWidgets();
        g_ended.clear();
        ForgetGiven(); // the client takes them back itself when this DLL goes, and the script types
        g_types.clear();
        script::Bind(nullptr);
    }

    void ScriptFrame()
    {
        SyncTooltip();
        SyncWidgets();
        TellEnds();
        if (g_givenEnded) TakeBackEnded();
        script::Frame();
    }

    void ScriptInterfaceBegins()
    {
        ForgetGiven();
        TellEnds();
    }
}
