// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.interface service over a 64-bit client's "interface" and "lua" tables: the client tells each table of event
// names and each load, the registry (runtime/script/Interface.hpp) answers.
//
// Raising. The event's name and its arguments are pushed as the client's own code, then the client dispatches. The
// extension's push function runs contained, as a registered script function does (LuaBridge.cpp): the owners' guard,
// the client's protected call, a function of ours, the owners' guard again, the extension's function.
//
// All of it runs inside one more protected call, the outermost, and as the client's own code inside that: the push of
// the name makes a string, which may run a collection step and with it a finalizer that raises, or find no memory.
// Raised from a frame or a message handler, outside any script, such an error would have nowhere to go. It jumps to
// the outer protected call, over the client's function that sets the taint aside, and the protected call puts the
// taint back as it found it. The frames it crosses hold no object with a destructor, and the current owner is not
// changed where the name is pushed.
//
// Files. LoadFiles goes to the client as it comes, with the taint in place: the client refuses it while an addon's code runs, and
// the host does not set that aside. Where it did, for a Signal or a FunctionCallOwn such code led to, a client with "addons" still
// refuses, but directly in the Load of an addon (AddonsBridge.cpp), and it alone can tell the two apart: the host leaves it to it. An
// older client sees no taint there and would load, so LoadFiles refuses by itself. The files may end the extension that asked:
// nothing of its memory is read once the client has the names, and `failed` is written by the call that is still its own.
//
// The client says how many files did not load, not which. It tells each one it has read, though, so one of the list it did not tell is
// one that was not read, and the log names it. Which of the others stopped on a script error it does not say: the error does.

#include "host/Bridges.hpp"

#include "common/Log.hpp"
#include "common/Standing.hpp"
#include "host/ClientTables.hpp"
#include "host/SaidOnce.hpp"
#include "host/Listeners.hpp"
#include "runtime/extensions/Services.hpp"
#include "runtime/script/Interface.hpp"
#include "runtime/script/Script.hpp"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <set>
#include <string>
#include <vector>

namespace
{
    namespace lua    = wxl::host::client::lua;
    namespace ui     = wxl::host::client::ui;
    namespace iface  = wxl::runtime::iface;
    namespace owners = wxl::runtime::owners;

    static_assert(ui::kGlue == WXL_INTERFACE_GLUE && ui::kGame == WXL_INTERFACE_GAME && ui::kAddon == WXL_INTERFACE_ADDON &&
                  ui::kFilesMost == WXL_INTERFACE_MAX_FILES);

    /// One Signal in progress; a Signal made from inside another has its own.
    struct Raising
    {
        uint32_t          index;
        const char*       name;
        owners::Id        owner;
        WXL_PushArguments push;
        void*             user;
        void*             state;
        void*             inner;    ///< the state the push runs with
        int               said;     ///< the count `push` answered
        int               status;   ///< the protected call's: the count of results, or -1
        bool              returned; ///< `push` came back, without a fault
        bool              miscount; ///< what it answered is not what it pushed
        int               answer;
    };

    void CallPush(void* context)
    {
        auto* r = static_cast<Raising*>(context);
        r->said = r->push(r->user, r->inner);
    }

    /// What the protected call calls. Its results are the arguments: the last `said` values pushed, and all of them
    /// when the count answered is not one it can have pushed. A script error leaves it by a jump.
    int PushTrampoline(void* state, void* context)
    {
        auto* r        = static_cast<Raising*>(context);
        r->inner       = state;
        r->returned    = owners::Call(r->owner, "WXL_PushArguments", &CallPush, r, { reinterpret_cast<const void*>(r->push), r->user });
        const int pushed = lua::Top(state);
        if (!r->returned)
        {
            lua::SetTop(state, 0);
            return 0;
        }
        if (r->said == pushed) return pushed;
        r->miscount = true;
        return r->said < 0 || r->said > pushed ? pushed : r->said;
    }

    void CallProtected(void* context)
    {
        auto* r   = static_cast<Raising*>(context);
        r->status = lua::Protect(r->state, 0, &PushTrampoline, r);
    }

    /// Runs as the client's own code, inside the outer protected call.
    void RaiseOwn(void* context)
    {
        auto*       r     = static_cast<Raising*>(context);
        void* const state = r->state;
        const int   top   = lua::Top(state);
        if (!lua::CheckStack(state, 4))
        {
            r->answer = WXL_E_INVALID_ARGUMENT;
            return;
        }
        lua::PushLString(state, r->name, std::strlen(r->name)); // may raise: to the outer protected call
        if (r->push)
        {
            if (!owners::Call(r->owner, "WXL_InterfaceApi::Signal", &CallProtected, r))
            {
                // A fault outside the extension's function, in the protected call itself: its frames are gone.
                WLOG_ERROR("interface: event %s: a fault in the protected call around the arguments of '%s'; the "
                           "script state may not recover",
                           r->name, owners::Name(r->owner));
                r->answer = WXL_E_INVALID_ARGUMENT;
            }
            else if (r->status < 0)
            {
                const char* message = lua::Type(state, -1) == 4 ? lua::ToLString(state, -1, nullptr) : nullptr;
                if (wxl::host::said::First({ r->owner, r->name }))
                    WLOG_ERROR("interface: event %s is not raised, '%s' raised a script error in its arguments: %s", r->name,
                               owners::Name(r->owner), message ? message : "?");
                r->answer = WXL_E_INVALID_ARGUMENT;
            }
            else if (!r->returned)
                r->answer = WXL_E_INVALID_ARGUMENT; // the fault disabled the extension, and the log says so
            else if (r->miscount)
                WLOG_WARN("interface: event %s: '%s' answered %d argument(s) and pushed another count; %d passed", r->name,
                          owners::Name(r->owner), r->said, lua::Top(state) - top - 1);
        }
        if (r->answer == WXL_OK) ui::SignalEvent(state, r->index, lua::Top(state) - top);
        lua::SetTop(state, top);
    }

    /// What the outer protected call calls: no result, the stack of its frame left empty.
    int OwnTrampoline(void* state, void* context)
    {
        static_cast<Raising*>(context)->state = state;
        lua::AsOwn(&RaiseOwn, context);
        return 0;
    }

    int Raise(uint32_t index, const char* name, owners::Id owner, WXL_PushArguments push, void* user)
    {
        void* const state = lua::State();
        if (!state) return WXL_E_NOT_FOUND;
        const int top = lua::Top(state);
        Raising   r{ index, name, owner, push, user, state, state, 0, 0, false, false, WXL_OK };
        if (lua::Protect(state, 0, &OwnTrampoline, &r) < 0)
        {
            const char* message = lua::Type(state, -1) == 4 ? lua::ToLString(state, -1, nullptr) : nullptr;
            if (wxl::host::said::First({ owner, name }))
                WLOG_ERROR("interface: event %s is not raised, a script error was raised while it was pushed: %s", name,
                           message ? message : "?");
            lua::SetTop(state, top);
            return WXL_E_INVALID_ARGUMENT;
        }
        if (r.answer == WXL_OK) wxl::host::said::Well({ owner, name });
        return r.answer;
    }

    int32_t IndexOf(const char* name, int32_t hint) { return ui::EventIndex(name, hint); }
    void    Execute(const char* name, const char* source) { ui::Execute(source, name); }
    void    AsOwn(void (*fn)(void*), void* context) { lua::AsOwn(fn, context); }

    const iface::Host g_host = { &IndexOf, &Raise, &Execute, &AsOwn };

    /// The client is about to make the events of an interface from `names`.
    void OnEventNames(uint32_t where, const char* const** names, uint32_t* count)
    {
        if (!names || !count) return;
        const char** table = const_cast<const char**>(*names);
        uint32_t     n     = *count;
        if (!iface::Extend(table, n, where)) return;
        *names = table;
        *count = n;
    }

    void OnLoad(uint32_t where, int after, const char* toc, const char* addon)
    {
        // A glue or a game load is a new interface: what was kept from the one before cannot be called again.
        if (!after && where != ui::kAddon)
        {
            wxl::runtime::script::InterfaceEnded();
            // First: ScriptInterfaceBegins runs extensions, and what they start is of the new one.
            wxl::host::SoundsInterfaceBegins();
            wxl::host::StagesInterfaceBegins();
            wxl::host::ScriptInterfaceBegins();
            wxl::host::XmlInterfaceBegins();
            wxl::host::DrawingInterfaceBegins();
        }
        iface::Load(where, after ? WXL_INTERFACE_AFTER_LOAD : WXL_INTERFACE_BEFORE_LOAD, toc, addon);
    }

    // ---- the files of the login screens, and their end -----------------------------------------------------------

    wxl::host::Listeners<WXL_InterfaceCloseFn> g_closing;

    /// Whether the caller may go on: the main thread, an extension that runs.
    bool May(const char* what)
    {
        const char* const why = iface::Refusal();
        if (!why) return owners::Running(owners::Current());
        WLOG_WARN("interface: %s called by '%s' %s: refused", what, owners::Name(owners::Current()), why);
        return false;
    }

    /// The files the client has read for a LoadFiles in progress; one made from a file of another has its own.
    using Files = std::set<std::string>;
    wxl::stack::Kept<Files> g_reading;
    bool                    g_watching = false; ///< the client tells them

    std::string Key(std::string name)
    {
        for (char& c : name) c = c == '/' ? '\\' : c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
        return name;
    }
    void OnRead(const char* file);
    void Watch(bool on)
    {
        if (on == g_watching) return;
        const bool given = wxl::host::WatchFiles(on ? &OnRead : nullptr);
        g_watching       = on && given;
    }
    void OnRead(const char* file)
    {
        auto& open = g_reading.Standing();
        if (open.empty()) return Watch(false);
        if (file) open.back().second.insert(Key(file));
    }

    /// Names in the log what can be told of the `left` files of the list that did not load.
    void NameLeft(const Files& files, const std::vector<std::string>& names, uint32_t left, owners::Id owner)
    {
        constexpr size_t         kNamed = 32;
        std::vector<std::string> unread, read;
        for (const std::string& name : names) (files.count(Key(name)) ? read : unread).push_back(name);
        WLOG_WARN("interface: %u of the %u file(s) '%s' loads did not load; the client's Logs\\Extensions.log says why", left,
                  static_cast<uint32_t>(names.size()), owners::Name(owner));
        if (!g_watching || unread.size() > left) return;
        for (size_t i = 0; i < (std::min)(unread.size(), kNamed); ++i) WLOG_WARN("interface:   not there, or not to be read: %s", unread[i].c_str());
        if (unread.size() > kNamed) WLOG_WARN("interface:   and %u more", static_cast<uint32_t>(unread.size() - kNamed));
        const uint32_t stopped = left - static_cast<uint32_t>(unread.size());
        if (stopped == 1 && read.size() == 1) WLOG_WARN("interface:   stopped on a script error: %s", read[0].c_str());
        else if (stopped) WLOG_WARN("interface:   %u stopped on a script error, which names its file", stopped);
    }

    int __cdecl LoadFiles(const char* const* files, uint32_t count, const char* addon, uint32_t* failed)
    {
        if ((count && !files) || count > ui::kFilesMost) return WXL_E_INVALID_ARGUMENT;
        if (!May("LoadFiles") || (!wxl::host::client::g_addons && lua::TaintAside())) return WXL_E_DENIED;
        std::vector<std::string> names;
        names.reserve(count);
        for (uint32_t i = 0; i < count; ++i)
        {
            if (!files[i]) return WXL_E_INVALID_ARGUMENT;
            names.emplace_back(files[i]);
        }
        std::vector<const char*> list;
        list.reserve(count);
        for (const std::string& name : names) list.push_back(name.c_str());
        const std::string owned = addon ? addon : "";
        uint32_t          left  = 0;
        bool              taken = false;
        const owners::Id  owner = owners::Current();
        g_reading.Around(Files(), [&](const Files& read) {
            if constexpr (wxl::log::kVerbose) Watch(true); // for the lines of NameLeft alone
            taken = ui::LoadFiles(list.data(), count, addon ? owned.c_str() : nullptr, &left);
            if (wxl::log::kVerbose && taken && left) NameLeft(read, names, left, owner);
        });
        if (g_reading.Standing().empty()) Watch(false);
        if (!taken) return WXL_E_DENIED;
        if (failed) *failed = left;
        return WXL_OK;
    }

    int __cdecl OnClose(uint32_t where, WXL_InterfaceCloseFn handler, void* user)
    {
        if (!handler || where != WXL_INTERFACE_GLUE) return WXL_E_INVALID_ARGUMENT;
        if (!May("OnClose")) return WXL_E_DENIED;
        g_closing.Add(owners::Current(), handler, user);
        return WXL_OK;
    }

    void OnLoginClosing()
    {
        g_closing.Each("WXL_InterfaceCloseFn", [](WXL_InterfaceCloseFn fn, void* user) { fn(user, WXL_INTERFACE_GLUE); });
    }
}

namespace wxl::host
{
    bool PublishInterface()
    {
        if (!client::g_lua || !client::g_interface) return false;
        iface::Bind(&g_host);
        ui::SetEventNames(&OnEventNames);
        ui::SetLoad(&OnLoad);
        // A client from before load_files: the table ends before LoadFiles.
        static WXL_InterfaceApi table = *iface::Api();
        if (ui::HasLogin())
        {
            table.structSize = sizeof table;
            table.LoadFiles  = &LoadFiles;
            table.OnClose    = &OnClose;
            ui::SetLoginClosing(&OnLoginClosing);
            owners::OnDisable("interface close handlers", [](owners::Id owner) { return g_closing.Drop(owner); });
        }
        runtime::extensions::PublishInterface(WXL_INTERFACE_API_NAME, WXL_INTERFACE_API_VERSION, &table);
        return true;
    }

    void WithdrawInterface()
    {
        ui::SetEventNames(nullptr);
        ui::SetLoad(nullptr);
        ui::SetLoginClosing(nullptr);
        g_closing.Clear();
        iface::Bind(nullptr);
    }
}
