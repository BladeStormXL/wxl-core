// SPDX-License-Identifier: GPL-3.0-or-later

#include "runtime/script/Script.hpp"

#include "common/Log.hpp"
#include "runtime/script/Interface.hpp"

#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace wxl::runtime::script
{
    /// A value of a result, with its own copy of a string's bytes.
    struct Held
    {
        int32_t     type    = 0;
        int32_t     boolean = 0;
        double      number  = 0;
        std::string text;
        uint64_t    widget = 0;
    };

    struct Entry
    {
        std::string  name;
        owners::Id   owner = owners::kCore;
        WXL_ScriptFn fn    = nullptr;
    };

    /// The head is what the extension is given; the rest is the core's.
    struct Call
    {
        WXL_ScriptCall    head{ sizeof(WXL_ScriptCall), 0, nullptr };
        const Entry*      entry = nullptr;
        bool              busy  = false;
        bool              open  = false; ///< the extension's function is running: the reads answer
        Outcome           outcome = Outcome::Returned;
        std::vector<Held> results;
        uint32_t          count = 0; ///< how many of `results` are this call's
        std::string       message;
    };

    namespace
    {
        struct Kept
        {
            uint64_t   host      = 0; ///< the host's number; 0 once the interface it came from ended
            owners::Id owner     = owners::kCore;
            uint32_t   running   = 0;
            bool       dropped   = false; ///< dropped while it ran: let go when the last call returns
        };

        const Host* g_host = nullptr;
        bool        g_registered = false;

        /// Never moved, never freed: the host's global functions point at them for the whole session.
        std::deque<Entry>                       g_entries;
        std::unordered_map<std::string, Entry*> g_byName;
        /// The records of the calls, reused: a call made from inside another has its own.
        std::deque<Call> g_calls;
        std::unordered_map<uint64_t, Kept> g_kept;
        uint64_t                           g_lastKept = 0;

        bool Serving() { return g_host && iface::IsMainThread(); }

        Call* Of(WXL_ScriptCall* call)
        {
            auto* c = reinterpret_cast<Call*>(call);
            return c && c->busy && c->open && Serving() ? c : nullptr;
        }

        // ---- the table: a call ------------------------------------------------------------------------------------

        int __cdecl ApiAddFunction(const char* name, WXL_ScriptFn fn)
        {
            if (!name || !*name || !fn || std::strlen(name) > WXL_SCRIPT_MAX_NAME) return WXL_E_INVALID_ARGUMENT;
            const owners::Id owner = owners::Current();
            if (!Serving() || !owners::Running(owner)) return WXL_E_DENIED;
            const auto found = g_byName.find(name);
            if (found != g_byName.end())
            {
                found->second->owner = owner;
                found->second->fn    = fn;
                // Written again: a function of wxl.lua may have taken the name since.
                g_host->Register(found->second->name.c_str(), found->second);
                WLOG_INFO("script: %s replaced by '%s'", name, owners::Name(owner));
                return WXL_OK;
            }
            g_entries.push_back(Entry{ name, owner, fn });
            Entry* entry = &g_entries.back();
            if (!g_host->Register(entry->name.c_str(), entry))
            {
                g_entries.pop_back();
                WLOG_WARN("script: %s is refused by the client", name);
                return WXL_E_DENIED;
            }
            g_byName.emplace(entry->name, entry);
            WLOG_DEBUG("script: %s added by '%s'", name, owners::Name(owner));
            return WXL_OK;
        }

        int __cdecl ApiCount(WXL_ScriptCall* call)
        {
            const Call* c = Of(call);
            return c ? g_host->Top(c->head.state) : 0;
        }
        /// Whether `index` names an argument.
        bool Has(const Call* c, int index) { return c && index >= 1 && index <= g_host->Top(c->head.state); }
        int __cdecl ApiType(WXL_ScriptCall* call, int index)
        {
            const Call* c = Of(call);
            return Has(c, index) ? g_host->Type(c->head.state, index) : -1;
        }
        double __cdecl ApiNumber(WXL_ScriptCall* call, int index)
        {
            const Call* c = Of(call);
            return Has(c, index) && g_host->Type(c->head.state, index) == 3 ? g_host->Number(c->head.state, index) : 0;
        }
        int __cdecl ApiBool(WXL_ScriptCall* call, int index)
        {
            const Call* c = Of(call);
            return Has(c, index) && g_host->Type(c->head.state, index) == 1 && g_host->Boolean(c->head.state, index) ? 1 : 0;
        }
        const char* __cdecl ApiText(WXL_ScriptCall* call, int index, uint32_t* size)
        {
            if (size) *size = 0;
            const Call* c = Of(call);
            if (!Has(c, index) || g_host->Type(c->head.state, index) != 4) return nullptr;
            size_t      length = 0;
            const char* bytes  = g_host->Text(c->head.state, index, &length);
            if (bytes && size) *size = static_cast<uint32_t>(length);
            return bytes;
        }
        WXL_Widget __cdecl ApiWidget(WXL_ScriptCall* call, int index)
        {
            const Call* c = Of(call);
            return Has(c, index) && g_host->Type(c->head.state, index) == 5 ? g_host->WidgetAt(c->head.state, index) : 0;
        }
        WXL_KeptFunction __cdecl ApiFunction(WXL_ScriptCall* call, int index)
        {
            const Call* c = Of(call);
            if (!Has(c, index) || g_host->Type(c->head.state, index) != 6) return 0;
            const uint64_t kept = g_host->Keep(c->head.state, index);
            if (!kept) return 0;
            g_kept[++g_lastKept] = Kept{ kept, owners::Current(), 0, false };
            return g_lastKept;
        }
        int __cdecl ApiSecure(WXL_ScriptCall* call)
        {
            const Call* c = Of(call);
            return c && g_host->Secure(c->head.state) ? 1 : 0;
        }
        void* __cdecl ApiState(WXL_ScriptCall* call)
        {
            const Call* c = Of(call);
            return c ? c->head.state : nullptr;
        }

        void __cdecl ApiReturn(WXL_ScriptCall* call, const WXL_ScriptValue* values, uint32_t count)
        {
            Call* c = Of(call);
            if (!c) return;
            if (!values) count = 0;
            if (c->results.size() < count) c->results.resize(count);
            for (uint32_t i = 0; i < count; ++i)
            {
                Held& held   = c->results[i];
                held.type    = values[i].type;
                held.boolean = values[i].boolean;
                held.number  = values[i].number;
                held.widget  = values[i].widget;
                held.text.assign(values[i].type == 4 && values[i].bytes ? values[i].bytes : "",
                                 values[i].type == 4 && values[i].bytes ? values[i].size : 0);
            }
            c->count   = count;
            c->outcome = Outcome::Returned;
        }
        void __cdecl ApiFail(WXL_ScriptCall* call, const char* text)
        {
            Call* c = Of(call);
            if (!c) return;
            c->message.assign(text && *text ? text : "error");
            c->count   = 0;
            c->outcome = Outcome::Failed;
        }

        // ---- the table: widgets -----------------------------------------------------------------------------------

        int __cdecl         ApiWidgetAlive(WXL_Widget w) { return Serving() && w && g_host->WidgetAlive(w) ? 1 : 0; }
        const char* __cdecl ApiWidgetType(WXL_Widget w) { return Serving() && w ? g_host->WidgetType(w) : nullptr; }
        int __cdecl         ApiWidgetIs(WXL_Widget w, const char* type)
        {
            return Serving() && w && type && g_host->WidgetIs(w, type) ? 1 : 0;
        }
        uint32_t __cdecl ApiWidgetName(WXL_Widget w, char* buffer, uint32_t capacity)
        {
            if (buffer && capacity) buffer[0] = '\0';
            const char* name = Serving() && w ? g_host->WidgetName(w) : nullptr;
            if (!name) return 0;
            const size_t length = std::strlen(name);
            if (buffer && capacity)
            {
                const size_t copied = length < capacity ? length : capacity - 1;
                std::memcpy(buffer, name, copied);
                buffer[copied] = '\0';
            }
            return static_cast<uint32_t>(length);
        }
        WXL_Widget __cdecl ApiWidgetParent(WXL_Widget w) { return Serving() && w ? g_host->WidgetParent(w) : 0; }
        int __cdecl        ApiWidgetShown(WXL_Widget w) { return Serving() && w && g_host->WidgetShown(w) ? 1 : 0; }
        int __cdecl        ApiWidgetVisible(WXL_Widget w) { return Serving() && w && g_host->WidgetVisible(w) ? 1 : 0; }
        int __cdecl        ApiWidgetRect(WXL_Widget w, float* left, float* bottom, float* width, float* height)
        {
            float l = 0, b = 0, wd = 0, h = 0;
            const int has = Serving() && w && g_host->WidgetRect(w, &l, &b, &wd, &h) ? 1 : 0;
            if (left) *left = has ? l : 0;
            if (bottom) *bottom = has ? b : 0;
            if (width) *width = has ? wd : 0;
            if (height) *height = has ? h : 0;
            return has;
        }
        float __cdecl ApiWidgetScale(WXL_Widget w) { return Serving() && w ? g_host->WidgetScale(w) : 0.0f; }
        float __cdecl ApiWidgetAlpha(WXL_Widget w) { return Serving() && w ? g_host->WidgetAlpha(w) : 0.0f; }

        // ---- the table: kept functions ----------------------------------------------------------------------------

        /// The caller's own, still callable.
        Kept* FindKept(WXL_KeptFunction function)
        {
            if (!Serving() || !function) return nullptr;
            const auto found = g_kept.find(function);
            if (found == g_kept.end() || found->second.owner != owners::Current()) return nullptr;
            return &found->second;
        }

        int __cdecl ApiFunctionAlive(WXL_KeptFunction function)
        {
            const Kept* kept = FindKept(function);
            return kept && kept->host && !kept->dropped ? 1 : 0;
        }

        struct Pushing
        {
            const WXL_ScriptValue* values;
            uint32_t               count;
        };

        /// Inside the host's protected call: a push may raise, and nothing with a destructor is here.
        int PushArguments(void* state, void* user)
        {
            const auto* p = static_cast<const Pushing*>(user);
            for (uint32_t i = 0; i < p->count; ++i)
            {
                const WXL_ScriptValue& v = p->values[i];
                switch (v.type)
                {
                    case 1: g_host->PushBoolean(state, v.boolean != 0); break;
                    case 3: g_host->PushNumber(state, v.number); break;
                    case 4: g_host->PushText(state, v.bytes ? v.bytes : "", v.bytes ? v.size : 0); break;
                    case WXL_SCRIPT_WIDGET:
                        if (!v.widget || !g_host->PushWidget(state, v.widget)) g_host->PushNil(state);
                        break;
                    default: g_host->PushNil(state); break;
                }
            }
            return static_cast<int>(p->count);
        }

        int __cdecl ApiFunctionCall(WXL_KeptFunction function, const WXL_ScriptValue* values, uint32_t count)
        {
            Kept* kept = FindKept(function);
            if (!kept || !kept->host || kept->dropped || !owners::Running(kept->owner)) return 0;
            const uint64_t host = kept->host;
            ++kept->running;
            const Pushing pushing{ values, values ? count : 0 };
            // Anything may run in it: a reload, the drop of this function, another keep. No pointer into the table
            // is held over it.
            const int returned = g_host->CallKept(host, &PushArguments, const_cast<Pushing*>(&pushing));
            const auto found   = g_kept.find(function);
            if (found != g_kept.end() && --found->second.running == 0 && found->second.dropped)
            {
                // Dropped while it ran, and not ended with its interface since: let go at the host only now.
                if (found->second.host && g_host) g_host->Drop(found->second.host);
                g_kept.erase(found);
            }
            return returned ? 1 : 0;
        }

        void __cdecl ApiFunctionDrop(WXL_KeptFunction function)
        {
            Kept* kept = FindKept(function);
            if (!kept || kept->dropped) return;
            if (kept->running)
            {
                kept->dropped = true;
                return;
            }
            if (kept->host) g_host->Drop(kept->host);
            g_kept.erase(function);
        }

        const WXL_ScriptApi g_api = {
            sizeof(WXL_ScriptApi), WXL_SCRIPT_API_VERSION, &ApiAddFunction,   &ApiCount,       &ApiType,
            &ApiNumber,            &ApiBool,               &ApiText,          &ApiWidget,      &ApiFunction,
            &ApiSecure,            &ApiState,              &ApiReturn,        &ApiFail,        &ApiWidgetAlive,
            &ApiWidgetType,        &ApiWidgetIs,           &ApiWidgetName,    &ApiWidgetParent, &ApiWidgetShown,
            &ApiWidgetVisible,     &ApiWidgetRect,         &ApiWidgetScale,   &ApiWidgetAlpha, &ApiFunctionAlive,
            &ApiFunctionCall,      &ApiFunctionDrop,
        };

        /// A disabled extension's kept functions are let go; its added functions stay, and answer a script error.
        uint32_t TakeBack(owners::Id owner)
        {
            uint32_t taken = 0;
            for (auto it = g_kept.begin(); it != g_kept.end();)
            {
                if (it->second.owner != owner)
                {
                    ++it;
                    continue;
                }
                ++taken;
                if (it->second.running)
                {
                    it->second.dropped = true;
                    ++it;
                    continue;
                }
                if (it->second.host && g_host) g_host->Drop(it->second.host);
                it = g_kept.erase(it);
            }
            return taken;
        }

        void Invoke(void* context)
        {
            auto* c = static_cast<Call*>(context);
            c->entry->fn(&c->head);
        }

        Call* Acquire()
        {
            for (Call& c : g_calls)
                if (!c.busy) return &c;
            g_calls.emplace_back();
            return &g_calls.back();
        }
    }

    void Bind(const Host* host)
    {
        g_host = host;
        if (host && !g_registered)
        {
            g_registered = true;
            owners::OnDisable("kept script functions", &TakeBack);
        }
    }

    const WXL_ScriptApi* Api() { return &g_api; }

    Call* Begin(void* entry, void* state)
    {
        Call* c       = Acquire();
        c->busy       = true;
        c->entry      = static_cast<const Entry*>(entry);
        c->head.state = state;
        c->count      = 0;
        c->outcome    = Outcome::Returned;
        const owners::Id owner = c->entry->owner;
        const char*      why   = nullptr;
        if (!g_host || !owners::Running(owner))
        {
            c->outcome = Outcome::Disabled;
            why        = "its extension is disabled";
        }
        else
        {
            c->open = true;
            // The entry may be replaced while its function runs: the record keeps the entry, the name does not move.
            const bool returned = owners::Call(owner, c->entry->name.c_str(), &Invoke, c);
            c->open             = false;
            if (!returned)
            {
                c->outcome = Outcome::Faulted;
                why        = "its extension faulted and is disabled";
            }
        }
        if (why)
        {
            c->count   = 0;
            c->message = c->entry->name;
            c->message += ": ";
            c->message += why;
        }
        return c;
    }

    Outcome     OutcomeOf(const Call* call) { return call->outcome; }
    const char* Message(const Call* call) { return call->message.c_str(); }

    int Results(Call* call, void* state)
    {
        for (uint32_t i = 0; i < call->count; ++i)
        {
            const Held& held = call->results[i];
            switch (held.type)
            {
                case 1: g_host->PushBoolean(state, held.boolean != 0); break;
                case 3: g_host->PushNumber(state, held.number); break;
                case 4: g_host->PushText(state, held.text.data(), held.text.size()); break;
                case WXL_SCRIPT_WIDGET:
                    if (!held.widget || !g_host->PushWidget(state, held.widget)) g_host->PushNil(state);
                    break;
                default: g_host->PushNil(state); break;
            }
        }
        return static_cast<int>(call->count);
    }

    void End(Call* call)
    {
        call->busy = false;
        call->open = false;
    }

    void InterfaceEnded()
    {
        for (auto& [id, kept] : g_kept) kept.host = 0;
    }

    uint32_t Added() { return static_cast<uint32_t>(g_entries.size()); }

    void Forget()
    {
        g_host = nullptr;
        g_kept.clear();
        g_byName.clear();
        g_entries.clear();
        g_calls.clear();
    }
}
