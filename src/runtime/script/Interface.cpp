// SPDX-License-Identifier: GPL-3.0-or-later
// An event's number is its place in the list plus one, for the whole session: an event is never taken out, since a
// frame may stay registered for it and the client keeps the pointer to its name, not a copy, as the key of the event
// it creates. The names therefore never move (a deque) and never go.
//
// The scripts and the handlers of a disabled extension are marked dead where they stand: a walk in progress, in
// which the fault that disabled it happened, goes on over the same list.

#include "runtime/script/Interface.hpp"

#include "common/Log.hpp"

#include <windows.h>

#include <cstddef>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

namespace wxl::runtime::iface
{
    namespace
    {
        constexpr uint32_t kEventInterfaces = WXL_INTERFACE_GLUE | WXL_INTERFACE_GAME;
        constexpr uint32_t kLoadInterfaces  = WXL_INTERFACE_GLUE | WXL_INTERFACE_GAME | WXL_INTERFACE_ADDON;
        constexpr uint32_t kMoments         = WXL_INTERFACE_BEFORE_LOAD | WXL_INTERFACE_AFTER_LOAD;

        struct Event
        {
            char                   name[WXL_INTERFACE_MAX_EVENT_NAME + 1];
            uint32_t               where;
            std::vector<owners::Id> declarers; ///< who declared it
            int32_t                hint;   ///< its index in the client's table when last asked
        };

        struct Script
        {
            owners::Id  owner;
            std::string name;
            std::string source;
            uint32_t    where;
            uint32_t    when;
            bool        live;
        };

        struct Handler
        {
            owners::Id          owner;
            uint32_t            where;
            WXL_InterfaceLoadFn fn;
            void*               user;
            bool                live;
        };

        std::deque<Event>        g_events;
        std::deque<Script>       g_scripts;
        std::deque<Handler>      g_handlers;
        std::vector<const char*> g_table; ///< the copy Extend hands out
        const Host*              g_host   = nullptr;
        DWORD                    g_thread = 0; ///< the client's main thread: the host names it, else the first seam call

        /// The client compares event names without case.
        bool SameName(const char* a, const char* b) { return _stricmp(a, b) == 0; }

        void SeenOnMainThread() { g_thread = GetCurrentThreadId(); }

        /// Whether the call may go on. While the main thread is not known any thread passes: a host names it before
        /// it loads an extension (MainThread), and one that does not is known from its first seam call on.
        bool OnMainThread(const char* what)
        {
            if (IsMainThread()) return true;
            if (const char* const held = owners::Held())
            {
                WLOG_WARN("interface: %s called by '%s' %s: refused", what, owners::Name(owners::Current()), held);
                return false;
            }
            WLOG_WARN("interface: %s called by '%s' from thread %lu, not the main thread: refused", what,
                      owners::Name(owners::Current()), static_cast<unsigned long>(GetCurrentThreadId()));
            return false;
        }

        Event* Find(WXL_InterfaceEvent event)
        {
            return event >= 1 && event <= g_events.size() ? &g_events[event - 1] : nullptr;
        }

        bool Declares(const Event& event, owners::Id owner)
        {
            for (const owners::Id id : event.declarers)
                if (id == owner) return true;
            return false;
        }

        /// Whose code raises the event: the caller when it declared it; for the core's own stack (a function of an
        /// extension the core did not call runs there), the first of its declarers still running. WXL_OK; WXL_E_INVALID_ARGUMENT when the
        /// caller did not declare it; WXL_E_DENIED when the extensions it would be raised for are all disabled.
        int Raiser(const Event& event, owners::Id* out)
        {
            const owners::Id caller = owners::Current();
            *out                    = caller;
            if (caller != owners::kCore) return Declares(event, caller) ? WXL_OK : WXL_E_INVALID_ARGUMENT;
            bool disabled = false;
            for (const owners::Id id : event.declarers)
            {
                if (id == owners::kCore) continue;
                if (owners::Running(id))
                {
                    *out = id;
                    return WXL_OK;
                }
                disabled = true;
            }
            if (Declares(event, owners::kCore)) return WXL_OK;
            return disabled ? WXL_E_DENIED : WXL_E_INVALID_ARGUMENT;
        }

        int __cdecl AddEvent(const char* name, uint32_t where, WXL_InterfaceEvent* out)
        {
            if (!out) return WXL_E_INVALID_ARGUMENT;
            *out = 0;
            if (!name || !*name || std::strlen(name) > WXL_INTERFACE_MAX_EVENT_NAME) return WXL_E_INVALID_ARGUMENT;
            if (!(where & kEventInterfaces) || (where & ~kEventInterfaces)) return WXL_E_INVALID_ARGUMENT;
            if (!OnMainThread("AddEvent")) return WXL_E_DENIED;
            const owners::Id owner = owners::Current();
            if (!owners::Running(owner)) return WXL_E_DENIED;

            for (size_t i = 0; i < g_events.size(); ++i)
            {
                Event& known = g_events[i];
                if (!SameName(known.name, name)) continue;
                known.where |= where;
                if (!Declares(known, owner)) known.declarers.push_back(owner);
                *out = static_cast<WXL_InterfaceEvent>(i + 1);
                return WXL_OK;
            }
            Event& added = g_events.emplace_back();
            std::strcpy(added.name, name);
            added.where = where;
            added.declarers.push_back(owner);
            added.hint = -1;
            *out       = static_cast<WXL_InterfaceEvent>(g_events.size());
            WLOG_INFO("interface: event %s declared by '%s'; an interface has it from its next load on", added.name,
                      owners::Name(owner));
            return WXL_OK;
        }

        int __cdecl EventReady(WXL_InterfaceEvent event)
        {
            Event* e = Find(event);
            if (!e || !g_host || !OnMainThread("EventReady")) return 0;
            e->hint = g_host->IndexOf(e->name, e->hint);
            return e->hint >= 0 ? 1 : 0;
        }

        int __cdecl Signal(WXL_InterfaceEvent event, WXL_PushArguments push, void* user)
        {
            if (!OnMainThread("Signal") || !owners::Running(owners::Current())) return WXL_E_DENIED;
            Event* e = Find(event);
            if (!e) return WXL_E_INVALID_ARGUMENT;
            owners::Id owner  = owners::kCore;
            const int  raiser = Raiser(*e, &owner);
            if (raiser != WXL_OK) return raiser;
            if (!g_host) return WXL_E_NOT_FOUND;
            e->hint = g_host->IndexOf(e->name, e->hint);
            if (e->hint < 0) return WXL_E_NOT_FOUND;
            return g_host->Raise(static_cast<uint32_t>(e->hint), e->name, owner, push, user);
        }

        int __cdecl AddScript(const char* name, const char* source, uint32_t where, uint32_t when)
        {
            if (!name || !source) return WXL_E_INVALID_ARGUMENT;
            if (!(where & kLoadInterfaces) || (where & ~kLoadInterfaces)) return WXL_E_INVALID_ARGUMENT;
            if (!(when & kMoments) || (when & ~kMoments)) return WXL_E_INVALID_ARGUMENT;
            if (!OnMainThread("AddScript")) return WXL_E_DENIED;
            const owners::Id owner = owners::Current();
            if (!owners::Running(owner)) return WXL_E_DENIED;
            g_scripts.push_back(Script{ owner, name, source, where, when, true });
            return WXL_OK;
        }

        int __cdecl OnLoad(uint32_t where, WXL_InterfaceLoadFn handler, void* user)
        {
            if (!handler) return WXL_E_INVALID_ARGUMENT;
            if (!(where & kLoadInterfaces) || (where & ~kLoadInterfaces)) return WXL_E_INVALID_ARGUMENT;
            if (!OnMainThread("OnLoad")) return WXL_E_DENIED;
            const owners::Id owner = owners::Current();
            if (!owners::Running(owner)) return WXL_E_DENIED;
            g_handlers.push_back(Handler{ owner, where, handler, user, true });
            return WXL_OK;
        }

        /// It ends before LoadFiles: a host whose client can load files publishes a longer one.
        const WXL_InterfaceApi g_api = {
            offsetof(WXL_InterfaceApi, LoadFiles), WXL_INTERFACE_API_VERSION, &AddEvent, &EventReady, &Signal, &AddScript, &OnLoad,
            nullptr, nullptr,
        };

        uint32_t TakeBack(owners::Id owner)
        {
            uint32_t taken = 0;
            for (Script& script : g_scripts)
                if (script.live && script.owner == owner)
                {
                    script.live = false;
                    script.name.clear();
                    script.source.clear();
                    ++taken;
                }
            for (Handler& handler : g_handlers)
                if (handler.live && handler.owner == owner)
                {
                    handler.live = false;
                    handler.fn   = nullptr;
                    ++taken;
                }
            return taken;
        }

        struct HandlerCall
        {
            owners::Id               owner;
            WXL_InterfaceLoadFn      fn;
            void*                    user;
            const WXL_InterfaceLoad* load;
        };

        void CallHandler(void* context)
        {
            auto* call = static_cast<HandlerCall*>(context);
            owners::Call(
                call->owner, "WXL_InterfaceLoadFn",
                [](void* p) {
                    auto* c = static_cast<HandlerCall*>(p);
                    c->fn(c->user, c->load);
                },
                call, { reinterpret_cast<const void*>(call->fn), call->user });
        }
    }

    void Bind(const Host* host)
    {
        static bool registered = false;
        if (!registered)
        {
            registered = true;
            owners::OnDisable("interface scripts and load handlers", &TakeBack);
        }
        g_host = host;
    }

    const WXL_InterfaceApi* Api() { return &g_api; }

    bool Extend(const char**& names, uint32_t& count, uint32_t where, uint32_t room)
    {
        SeenOnMainThread();
        if (!names || !count || g_events.empty()) return false;
        std::vector<const char*> missing;
        uint32_t                 left = 0;
        for (const Event& event : g_events)
        {
            if (!(event.where & where)) continue;
            bool has = false;
            for (uint32_t i = 0; i < count && !has; ++i) has = names[i] && SameName(names[i], event.name);
            if (has) continue;
            if (missing.size() < room)
                missing.push_back(event.name);
            else
                ++left;
        }
        if (left)
            WLOG_WARN("interface: %u declared event(s) left out of a table of %u names: no room for them", left, count);
        if (missing.empty()) return false;
        // Built apart, then swapped in: `names` may be the copy the last call handed out.
        std::vector<const char*> table;
        table.reserve(count + missing.size());
        table.assign(names, names + count);
        table.insert(table.end(), missing.begin(), missing.end());
        g_table.swap(table);
        WLOG_INFO("interface: %u declared event(s) appended to the %u names of the %s interface",
                  static_cast<uint32_t>(missing.size()), count, where == WXL_INTERFACE_GLUE ? "glue" : "game");
        names = g_table.data();
        count = static_cast<uint32_t>(g_table.size());
        return true;
    }

    void Load(uint32_t where, uint32_t when, const char* toc, const char* addon)
    {
        SeenOnMainThread();
        const size_t handlers = g_handlers.size();
        const size_t scripts  = g_scripts.size();
        if (!handlers && !scripts) return;

        WXL_InterfaceLoad load{};
        load.structSize = sizeof load;
        load.where      = where;
        load.when       = when;
        load.toc        = toc ? toc : "";
        load.addon      = where == WXL_INTERFACE_ADDON ? addon : nullptr;

        for (size_t i = 0; i < handlers; ++i)
        {
            const Handler& handler = g_handlers[i];
            if (!handler.live || !(handler.where & where) || !owners::Running(handler.owner)) continue;
            HandlerCall call{ handler.owner, handler.fn, handler.user, &load };
            if (g_host && g_host->AsOwn)
                g_host->AsOwn(&CallHandler, &call);
            else
                CallHandler(&call);
        }
        if (!g_host || !g_host->Execute) return;
        for (size_t i = 0; i < scripts; ++i)
        {
            const Script& script = g_scripts[i];
            if (!script.live || !(script.where & where) || !(script.when & when) || !owners::Running(script.owner)) continue;
            // Copies: the script may disable its extension, which empties these.
            const std::string name   = script.name;
            const std::string source = script.source;
            g_host->Execute(name.c_str(), source.c_str());
        }
    }

    void MainThread() { SeenOnMainThread(); }

    const char* Refusal() { return g_thread && GetCurrentThreadId() != g_thread ? "off the main thread" : owners::Held(); }

    bool IsMainThread() { return !Refusal(); }

    uint32_t Declared(uint32_t where)
    {
        uint32_t n = 0;
        for (const Event& event : g_events)
            if (event.where & where) ++n;
        return n;
    }

    void Forget()
    {
        g_events.clear();
        g_scripts.clear();
        g_handlers.clear();
        g_table.clear();
        g_host   = nullptr;
        g_thread = 0;
    }
}
