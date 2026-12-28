// SPDX-License-Identifier: GPL-3.0-or-later

#include "runtime/script/Script.hpp"

#include "common/Log.hpp"
#include "common/Standing.hpp"
#include "runtime/script/Interface.hpp"
#include "runtime/script/LuaValues.hpp"

#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace wxl::runtime::script
{
    /// A value of a result, with its own copy of a string's bytes, or of a table's list.
    struct Held
    {
        int32_t     type    = 0;
        int32_t     boolean = 0;
        double      number  = 0;
        std::string text;
        uint64_t    handle = 0;
        luavalues::Copy table;
    };

    struct Type;

    struct Entry
    {
        std::string  name;
        owners::Id   owner = owners::kCore;
        WXL_ScriptFn fn    = nullptr;
        const Type*  type  = nullptr; ///< a method: the type its argument 1 must be
        std::string  usage;           ///< a method: the script error for another argument 1
    };

    /// A type of objects. Never moved, never freed: the host's methods point at its entries for the whole session.
    struct Type
    {
        std::string       name;
        owners::Id        owner = owners::kCore;
        WXL_ObjectEndFn   end   = nullptr;
        uint32_t          host  = 0;
        std::deque<Entry> methods;
    };

    /// The head is what the extension is given; the rest is the core's.
    struct Call
    {
        WXL_ScriptCall    head{ sizeof(WXL_ScriptCall), 0, nullptr };
        const Entry*      entry = nullptr;
        bool              busy  = false;
        bool              open  = false; ///< the extension's function is running: the reads answer
        bool              ended = false; ///< its interface ended while it ran: its script state is not touched again
        Call*             outer = nullptr; ///< the call whose function was running when this one's began
        stack::Noted      noted;           ///< its Run
        owners::Id        before = owners::kCore; ///< whose code ran when the call was opened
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
            bool       dropped   = false; ///< it answers no more: let go when the last call returns, or at the next frame (g_dropLater)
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

        /// An object from ObjectNew until its extension heard its end. The key is the host's number.
        struct Made
        {
            const Type* type  = nullptr;
            void*       self  = nullptr;
            uint32_t    holds = 0; ///< the extension's; the host is held once while there is one
        };
        std::deque<Type>                   g_types; ///< a type's number is its place plus one
        std::unordered_map<uint64_t, Made> g_made;
        /// What ObjectEnded noted. Nothing else is touched from there.
        std::deque<uint64_t> g_ended;
        bool                  g_toldObjects = false, g_toldTables = false;

        std::unordered_set<std::string> g_toldLists; ///< whose refused list the log has named

        bool Serving() { return g_host && iface::IsMainThread(); }

        /// What was dropped or released while the client refused its functions (owners::Hold): kept functions by their own
        /// number, objects once for each release the host is owed. Also a function whose last call ended, once it was dropped inside.
        std::vector<uint64_t> g_dropLater, g_releaseLater;
        void                  LetGoLate();

        /// The call whose function runs now, innermost: the only one that answers. A call kept by its function and
        /// used from another function that it reached (through a kept function it called) would read the stack frame
        /// of that other function, so it reads as a call without arguments until the nested one is over.
        Call* g_running = nullptr;

        /// The same, without one left behind (common/Standing.hpp). On the main thread only, whose stack it compares.
        Call* Running()
        {
            while (g_running && !g_running->noted.Stands()) g_running = g_running->outer;
            return g_running;
        }

        /// The slots a list of values may take beyond its count: a widget and an object are pushed through a table.
        constexpr int kPushSlack = 4;

        Call* Of(WXL_ScriptCall* call)
        {
            auto* c = reinterpret_cast<Call*>(call);
            return Serving() && c && c == Running() && c->busy && c->open && !c->ended ? c : nullptr;
        }

        /// Says once for a name that a list it gave is no table.
        void TellRefused(const char* name)
        {
            if (!g_toldLists.insert(name).second) return;
            WLOG_WARN("script: %s gave a table whose list is refused (not one whole value, a key or a depth no table takes, or "
                      "no memory for it): nil is passed",
                      name);
        }

        /// Copies a value of the extension's; `name` is what the log calls the function that gave it.
        void Hold(Held& held, const WXL_ScriptValue& value, const char* name)
        {
            const bool text = value.type == 4 && value.bytes;
            held.type       = value.type;
            held.boolean    = value.boolean;
            held.number     = value.number;
            held.handle     = value.handle;
            held.text.assign(text ? value.bytes : "", text ? value.size : 0);
            if (value.type != WXL_SCRIPT_TABLE) return;
            if (luavalues::CopyList(held.table, reinterpret_cast<const WXL_LuaValue*>(value.bytes), value.size)) return;
            held.type = 0;
            TellRefused(name);
        }

        /// Pushes the value, nil for one that cannot be pushed: one value in every case it returns from. A table is built in a
        /// protected call of its own, so an error raised while it is built leaves nil in its place and the values after it
        /// follow. Entering that call is not covered in the 32-bit client: the function it runs is a closure made for it, that
        /// push may run a collection step, and a finalizer that raises there raises a script error of the whole call, as in
        /// any other push here.
        void PushHeld(void* state, const Held& held)
        {
            switch (held.type)
            {
                case 1: g_host->PushBoolean(state, held.boolean != 0); break;
                case 3: g_host->PushNumber(state, held.number); break;
                case 4: g_host->PushText(state, held.text.data(), held.text.size()); break;
                case WXL_SCRIPT_WIDGET:
                    if (!held.handle || !g_host->PushWidget(state, held.handle)) g_host->PushNil(state);
                    break;
                case WXL_SCRIPT_OBJECT:
                    if (!held.handle || !g_host->ObjectPush || !g_host->ObjectPush(state, held.handle)) g_host->PushNil(state);
                    break;
                case WXL_SCRIPT_TABLE:
                    if (!luavalues::PushCopy(state, held.table)) g_host->PushNil(state);
                    break;
                default: g_host->PushNil(state); break;
            }
        }

        // ---- the table: a call ------------------------------------------------------------------------------------

        int __cdecl ApiAddFunction(const char* name, WXL_ScriptFn fn)
        {
            if (!name || !*name || !fn || std::strlen(name) > WXL_SCRIPT_MAX_NAME) return WXL_E_INVALID_ARGUMENT;
            // One dot at most, and a name on each side of it: a function in a global table.
            const char* const dot = std::strchr(name, '.');
            if (dot && (dot == name || !dot[1] || std::strchr(dot + 1, '.'))) return WXL_E_INVALID_ARGUMENT;
            const owners::Id owner = owners::Current();
            if (!Serving() || !owners::Running(owner)) return WXL_E_DENIED;
            if (dot && !(g_host->TakesTables && g_host->TakesTables()))
            {
                // Such a client would make a global with a dot in its name.
                if (!g_toldTables) WLOG_WARN("script: this client takes no function in a table: %s is refused", name);
                g_toldTables = true;
                return WXL_E_DENIED;
            }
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
            g_entries.push_back(Entry{ name, owner, fn, nullptr, {} });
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
            if (!Has(c, index)) return 0;
            // A function, or a table or a userdata the host finds a `__call` in.
            const int type = g_host->Type(c->head.state, index);
            if (type != 6 && type != 5 && type != 7) return 0;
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
            for (uint32_t i = 0; i < count; ++i) Hold(c->results[i], values[i], c->entry->name.c_str());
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

        /// A kept function the caller may use: its own, or any when no extension is the current owner. An extension
        /// reached outside the owners' guard (a window procedure, a hook of its own) runs with the core as the current
        /// owner, and the numbers are not guessed: only another extension is refused.
        /// `late`: also while the client refuses its functions, for what waits until it does not.
        Kept* FindKept(WXL_KeptFunction function, bool late = false)
        {
            if (!(Serving() || (late && g_host && owners::Held())) || !function) return nullptr;
            const auto found = g_kept.find(function);
            if (found == g_kept.end()) return nullptr;
            const owners::Id current = owners::Current();
            if (current != owners::kCore && found->second.owner != current) return nullptr;
            return &found->second;
        }

        int __cdecl ApiFunctionAlive(WXL_KeptFunction function)
        {
            const Kept* kept = FindKept(function);
            return kept && kept->host && !kept->dropped ? 1 : 0;
        }

        /// The arguments of one call of a kept function, in the core's own memory. Reused: a call made from inside
        /// another has its own.
        struct Pushing
        {
            bool              busy = false;
            std::vector<Held> values;
            uint32_t          count = 0;
        };
        std::deque<Pushing> g_pushings;

        /// Inside the host's protected call: a push may raise, nothing with a destructor is here, and nothing of the
        /// extension's memory is read.
        int PushArguments(void* state, void* user)
        {
            const auto* p = static_cast<const Pushing*>(user);
            // Before the first push: the function the client runs here is sure of 20 slots only.
            if (p->count > 0x7FFFFFF0u - kPushSlack || !g_host->Room(state, static_cast<int>(p->count) + kPushSlack)) return -1;
            for (uint32_t i = 0; i < p->count; ++i) PushHeld(state, p->values[i]);
            return static_cast<int>(p->count);
        }

        /// A record that holds a copy of the values; the caller sets it free after the call. The extension's memory is read here,
        /// before the client is entered: a bad pointer faults in the extension's own call, under its guard, and no frame of the client is
        /// on the stack. The record then stays taken, which is all that fault leaves behind. The records never move.
        Pushing* Take(const WXL_ScriptValue* values, uint32_t count, const char* name)
        {
            Pushing* pushing = nullptr;
            for (Pushing& p : g_pushings)
                if (!p.busy) pushing = &p;
            if (!pushing) pushing = &g_pushings.emplace_back();
            pushing->busy  = true;
            pushing->count = 0;
            if (!values) count = 0;
            if (pushing->values.size() < count) pushing->values.resize(count);
            for (uint32_t i = 0; i < count; ++i) Hold(pushing->values[i], values[i], name);
            pushing->count = count;
            return pushing;
        }

        /// Calls a kept function with `values`, then the arguments of `from` from `first` on when there is a `from`. `own`:
        /// the security in place is set aside, and there is no `from`.
        int CallKept(WXL_KeptFunction function, const WXL_ScriptValue* values, uint32_t count, const Call* from, int first,
                     bool own = false)
        {
            Kept* kept = FindKept(function);
            if (!kept || !kept->host || kept->dropped || !owners::Running(kept->owner)) return 0;
            const uint64_t host = kept->host;
            Pushing* const pushing = Take(values, count, Running() ? g_running->entry->name.c_str() : owners::Name(kept->owner));
            // Anything may run in the call: a reload, the drop of this function, another keep. No pointer into the
            // table of kept functions is held over it.
            ++g_kept[function].running;
            int        returned = 0;
            const auto call     = [&] {
                returned = from  ? g_host->Forward(host, &PushArguments, pushing, from->head.state, first)
                           : own ? g_host->CallKeptOwn(host, &PushArguments, pushing)
                                 : g_host->CallKept(host, &PushArguments, pushing);
            };
            // A script error may jump over it: the record and the count are given back then too.
            const auto over = [&] {
                pushing->busy    = false;
                const auto found = g_kept.find(function);
                // Dropped while it ran: let go at the host only now.
                if (found != g_kept.end() && --found->second.running == 0 && found->second.dropped) g_dropLater.push_back(function);
            };
            stack::Around(call, over);
            if (!g_dropLater.empty() && Serving()) LetGoLate();
            return returned ? 1 : 0;
        }

        int __cdecl ApiFunctionCall(WXL_KeptFunction function, const WXL_ScriptValue* values, uint32_t count)
        {
            return CallKept(function, values, count, nullptr, 0);
        }

        int __cdecl ApiFunctionCallOwn(WXL_KeptFunction function, const WXL_ScriptValue* values, uint32_t count)
        {
            // FindKept answers for a host only.
            if (!FindKept(function) || !g_host->CallKeptOwn) return 0;
            return CallKept(function, values, count, nullptr, 0, true);
        }

        int __cdecl ApiRunScript(WXL_Widget frame, const char* name, const WXL_ScriptValue* values, uint32_t count)
        {
            // The client's longest name of a type, and its most arguments.
            constexpr size_t   kName = 63;
            constexpr uint32_t kMost = 99;
            if (!Serving() || !g_host->RunScript || !owners::Running(owners::Current()) || !frame || !name || count > kMost) return 0;
            const size_t length = strnlen(name, kName + 1);
            if (length > kName) return 0;
            char copy[kName + 1] = {};
            std::memcpy(copy, name, length);
            Pushing* const pushing = Take(values, count, copy);
            const int      ran     = g_host->RunScript(frame, copy, &PushArguments, pushing);
            pushing->busy          = false;
            return ran ? 1 : 0;
        }

        int __cdecl ApiFunctionIs(WXL_KeptFunction function, WXL_ScriptCall* call, int index)
        {
            const Kept* kept = FindKept(function);
            const Call* c    = Of(call);
            if (!kept || !kept->host || kept->dropped || !g_host->Is || !Has(c, index)) return 0;
            return g_host->Is(kept->host, c->head.state, index) ? 1 : 0;
        }

        int __cdecl ApiFunctionForward(WXL_KeptFunction function, const WXL_ScriptValue* values, uint32_t count,
                                       WXL_ScriptCall* call, int first)
        {
            // A call whose interface ended has no script state to pass anything from.
            const Call* c = Of(call);
            if (!c || first < 1 || !g_host->Forward) return 0;
            return CallKept(function, values, count, c, first);
        }

        void __cdecl ApiFunctionDrop(WXL_KeptFunction function)
        {
            Kept* kept = FindKept(function, true);
            if (!kept || kept->dropped) return;
            if (kept->running || owners::Held())
            {
                kept->dropped = true;
                if (!kept->running) g_dropLater.push_back(function);
                return;
            }
            if (kept->host) g_host->Drop(kept->host);
            g_kept.erase(function);
        }

        // ---- the table: a text of the interface -------------------------------------------------------------------

        int __cdecl ApiGlobalText(WXL_ScriptCall* call, const char* name, char* buffer, uint32_t capacity, uint32_t* size)
        {
            if (buffer && capacity) buffer[0] = '\0';
            if (size) *size = 0;
            const Call* c = Of(call);
            if (!c || !name || !g_host->Global) return 0;
            // The name is read here first: a bad pointer faults in the extension's own call, with no frame of the client
            // on the stack. Nothing of the text is kept: the next read asks the client again, which tells its security.
            const size_t nameSize = std::strlen(name);
            size_t       length   = 0;
            const char*  bytes    = g_host->Global(c->head.state, name, nameSize, &length);
            if (!bytes) return 0;
            if (buffer && capacity)
            {
                const size_t copied = length < capacity ? length : capacity - 1;
                std::memcpy(buffer, bytes, copied);
                buffer[copied] = '\0';
            }
            if (size) *size = static_cast<uint32_t>(length);
            return 1;
        }

        // ---- the table: objects -----------------------------------------------------------------------------------

        /// Whether the caller may use what `owner` made: its own, or anything when no extension is the current owner.
        bool Mine(owners::Id owner)
        {
            const owners::Id current = owners::Current();
            return current == owners::kCore || current == owner;
        }
        const Type* TypeOf(WXL_ObjectType type)
        {
            return Serving() && type && type <= g_types.size() && Mine(g_types[type - 1].owner) ? &g_types[type - 1] : nullptr;
        }
        /// `late` as for FindKept.
        Made* MadeOf(WXL_Object object, bool late = false)
        {
            if (!(Serving() || (late && g_host && owners::Held())) || !object) return nullptr;
            const auto found = g_made.find(object);
            return found != g_made.end() && Mine(found->second.type->owner) ? &found->second : nullptr;
        }

        WXL_ObjectType __cdecl ApiObjectType(const char* name, const WXL_ScriptMethod* methods, uint32_t count,
                                             WXL_ObjectEndFn end)
        {
            if (!name || !*name || std::strlen(name) > WXL_SCRIPT_MAX_NAME || (count && !methods)) return 0;
            const owners::Id owner = owners::Current();
            if (!Serving() || !owners::Running(owner)) return 0;
            if (!g_host->TypeAdd)
            {
                if (!g_toldObjects) WLOG_WARN("script: this client has no script objects: the type %s is refused", name);
                g_toldObjects = true;
                return 0;
            }
            for (const Type& known : g_types)
                if (known.owner == owner && known.name == name) return 0;
            for (uint32_t i = 0; i < count; ++i)
            {
                if (!methods[i].name || !*methods[i].name || !methods[i].fn) return 0;
                for (uint32_t j = 0; j < i; ++j)
                    if (std::strcmp(methods[i].name, methods[j].name) == 0) return 0;
            }
            Type& type = g_types.emplace_back();
            type.name  = name;
            type.owner = owner;
            type.end   = end;
            std::vector<HostMethod> list;
            for (uint32_t i = 0; i < count; ++i)
            {
                const std::string method = type.name + ":" + methods[i].name;
                type.methods.push_back(Entry{ method, owner, methods[i].fn, &type, "Usage: " + method + "()" });
            }
            for (uint32_t i = 0; i < count; ++i) list.push_back(HostMethod{ methods[i].name, &type.methods[i] });
            // The client knows one name per type: the extension's and the type's. The messages keep the type's own.
            const std::string unique = std::string(owners::Name(owner)) + "." + type.name;
            type.host                = g_host->TypeAdd(unique.c_str(), list.data(), count);
            if (!type.host)
            {
                g_types.pop_back();
                WLOG_WARN("script: the type %s is refused by the client", unique.c_str());
                return 0;
            }
            WLOG_DEBUG("script: type %s with %u method(s) added", unique.c_str(), count);
            return static_cast<WXL_ObjectType>(g_types.size());
        }

        WXL_Object __cdecl ApiObjectNew(WXL_ObjectType type, void* self)
        {
            const Type* of = TypeOf(type);
            if (!of || !owners::Running(of->owner)) return 0;
            // An end may be noted inside this call, for another object: the note touches g_ended alone.
            const uint64_t object = g_host->ObjectCreate(of->host);
            if (!object) return 0;
            g_made[object] = Made{ of, self, 1 };
            return object;
        }

        WXL_Object __cdecl ApiObject(WXL_ScriptCall* call, int index, WXL_ObjectType type)
        {
            const Call* c  = Of(call);
            const Type* of = TypeOf(type);
            if (!of || !Has(c, index)) return 0;
            const uint64_t object = g_host->ObjectAt(c->head.state, index, of->host);
            return object && g_made.count(object) ? object : 0;
        }

        void* __cdecl ApiObjectSelf(WXL_Object object, WXL_ObjectType type)
        {
            const Made* made = MadeOf(object);
            return made && type && type <= g_types.size() && made->type == &g_types[type - 1] ? made->self : nullptr;
        }

        int __cdecl ApiObjectAlive(WXL_Object object)
        {
            return MadeOf(object) && g_host->ObjectAlive(object) ? 1 : 0;
        }

        int __cdecl ApiObjectHold(WXL_Object object)
        {
            Made* made = MadeOf(object);
            if (!made) return 0;
            // One that is over is not held again, by a holder of before either.
            if (made->holds ? !g_host->ObjectAlive(object) : !g_host->ObjectHold(object)) return 0;
            ++made->holds;
            return 1;
        }

        void __cdecl ApiObjectRelease(WXL_Object object)
        {
            Made* made = MadeOf(object, true);
            if (!made || !made->holds || --made->holds) return;
            // One held again before the frame has two holds of the host's by then, and this one still goes.
            if (owners::Held()) g_releaseLater.push_back(object);
            else g_host->ObjectRelease(object);
        }

        /// Lets go of what could not be then: nothing calls a dropped function, so none of them runs.
        void LetGoLate()
        {
            for (const uint64_t function : std::exchange(g_dropLater, {}))
            {
                const auto found = g_kept.find(function);
                if (found == g_kept.end()) continue;
                if (found->second.host && g_host) g_host->Drop(found->second.host);
                g_kept.erase(found);
            }
            for (const uint64_t object : std::exchange(g_releaseLater, {}))
                if (g_made.count(object) && g_host) g_host->ObjectRelease(object);
        }

        /// It ends before MouseFocus: a host whose client tells it publishes a longer one.
        const WXL_ScriptApi g_api = {
            offsetof(WXL_ScriptApi, MouseFocus), WXL_SCRIPT_API_VERSION, &ApiAddFunction,   &ApiCount,       &ApiType,
            &ApiNumber,            &ApiBool,               &ApiText,          &ApiWidget,      &ApiFunction,
            &ApiSecure,            &ApiState,              &ApiReturn,        &ApiFail,        &ApiWidgetAlive,
            &ApiWidgetType,        &ApiWidgetIs,           &ApiWidgetName,    &ApiWidgetParent, &ApiWidgetShown,
            &ApiWidgetVisible,     &ApiWidgetRect,         &ApiWidgetScale,   &ApiWidgetAlpha, &ApiFunctionAlive,
            &ApiFunctionCall,      &ApiFunctionDrop,       &ApiObjectType,    &ApiObjectNew,   &ApiObject,
            &ApiObjectSelf,        &ApiObjectAlive,        &ApiObjectHold,    &ApiObjectRelease, &ApiFunctionIs,
            &ApiFunctionForward,  &ApiGlobalText,          &ApiFunctionCallOwn,
            nullptr,               nullptr,                nullptr,           nullptr,         nullptr,
            nullptr,               nullptr,                nullptr,           nullptr,         nullptr,
            nullptr,               nullptr,                nullptr,           nullptr,         &ApiRunScript,
        };

        /// A disabled extension's kept functions are let go; its added functions stay, and answer a script error.
        uint32_t TakeBack(owners::Id owner)
        {
            LetGoLate();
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
            // Its objects are let go: they end once no script holds them, and their end is then told to nobody.
            for (auto& [object, made] : g_made)
                if (made.type->owner == owner && made.holds)
                {
                    made.holds = 0;
                    if (g_host) g_host->ObjectRelease(object);
                }
            return taken;
        }

        /// Whether argument 1 of a call is a live object of `type`. The object is on the script's stack for the whole
        /// call, so it does not end while its method runs.
        bool IsObjectOf(const Type* type, void* state)
        {
            if (!g_host->ObjectAt || g_host->Top(state) < 1) return false;
            const uint64_t object = g_host->ObjectAt(state, 1, type->host);
            return object && g_made.count(object);
        }

        struct Ending
        {
            WXL_ObjectEndFn end;
            void*           self;
        };
        void InvokeEnd(void* context)
        {
            const auto* ending = static_cast<const Ending*>(context);
            ending->end(ending->self);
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

    Call* Open(void* entry, void* state)
    {
        Call* c       = Acquire();
        c->busy       = true;
        c->open       = false;
        c->ended      = false;
        c->entry      = static_cast<const Entry*>(entry);
        c->head.state = state;
        c->count      = 0;
        c->outcome    = Outcome::Returned;
        c->before     = owners::Current();
        return c;
    }

    void Run(Call* c)
    {
        const owners::Id owner = c->entry->owner;
        const char*      why   = nullptr;
        if (!g_host || !owners::Running(owner))
        {
            c->outcome = Outcome::Disabled;
            why        = "its extension is disabled";
        }
        else if (c->entry->type && !IsObjectOf(c->entry->type, c->head.state))
        {
            // A method on anything but a live object of its type: the extension is not entered.
            c->outcome = Outcome::Failed;
            c->count   = 0;
            c->message = c->entry->usage;
        }
        else
        {
            const volatile char place    = 0;
            bool                returned = false;
            c->open                      = true;
            c->outer                     = Running();
            c->noted                     = stack::Noted(&place);
            g_running                    = c;
            // The entry may be replaced while its function runs: the record keeps the entry, the name does not move.
            stack::Around([&] { returned = owners::Call(owner, c->entry->name.c_str(), &Invoke, c); }, [c] { g_running = c->outer; });
            c->open = false;
            if (!returned)
            {
                c->outcome = Outcome::Faulted;
                why        = "its extension faulted and is disabled";
            }
            if (c->ended)
            {
                // The script state the call was made on is gone: nothing is answered and nothing is raised on it.
                c->outcome = Outcome::Returned;
                c->count   = 0;
                why        = nullptr;
            }
            else if (returned && c->outcome == Outcome::Returned && c->count &&
                     (c->count > 0x7FFFFFF0u - kPushSlack || !g_host->Room(c->head.state, static_cast<int>(c->count) + kPushSlack)))
            {
                // The results are pushed by the host from this very frame, after this: the room is asked here, with
                // the extension's function returned, so the error jumps over no frame of an extension.
                c->outcome = Outcome::Failed;
                c->count   = 0;
                c->message = c->entry->name + ": more values returned than the script stack takes";
            }
        }
        if (why)
        {
            c->count   = 0;
            c->message = c->entry->name;
            c->message += ": ";
            c->message += why;
        }
    }

    Outcome     OutcomeOf(const Call* call) { return call->outcome; }
    const char* Message(const Call* call) { return call->message.c_str(); }

    bool Ended(const Call* call) { return call->ended; }

    int Results(Call* call, void* state)
    {
        if (call->ended) return 0;
        for (uint32_t i = 0; i < call->count; ++i) PushHeld(state, call->results[i]);
        return static_cast<int>(call->count);
    }

    void End(Call* call)
    {
        if (call->open)
        {
            // Left by a jump: a script error the function raised by hand, over the owners' guard.
            owners::Resume(call->before);
            WLOG_WARN("script: %s raised a script error by hand and was left by a jump: only Fail raises one",
                      call->entry->name.c_str());
        }
        call->busy = false;
        call->open = false;
    }

    void InterfaceEnded()
    {
        for (auto& [id, kept] : g_kept) kept.host = 0;
        // The calls in progress were made on the state that ends: they read as empty, and describe nothing, from here.
        for (Call& call : g_calls)
            if (call.busy) call.ended = true;
    }

    void ObjectEnded(uint64_t object) { g_ended.push_back(object); }

    void Frame()
    {
        LetGoLate();
        // Those noted by now: an end may make, release or end other objects, and so add notes, which wait for the next frame. Each is off
        // the list before it is told: a script error may jump over this, and those behind it are told the next time.
        for (size_t left = g_ended.size(); left && !g_ended.empty(); --left)
        {
            const uint64_t object = g_ended.front();
            g_ended.pop_front();
            const auto found = g_made.find(object);
            if (found == g_made.end()) continue;
            // The record goes first: for the extension the object is over, its number answers nothing.
            const Made made = found->second;
            g_made.erase(found);
            if (!made.type->end || !owners::Running(made.type->owner)) continue;
            Ending ending{ made.type->end, made.self };
            owners::Call(made.type->owner, made.type->name.c_str(), &InvokeEnd, &ending);
        }
    }

    uint32_t Objects() { return static_cast<uint32_t>(g_made.size()); }
    uint32_t Added() { return static_cast<uint32_t>(g_entries.size()); }

    void Forget()
    {
        g_host = nullptr;
        g_kept.clear();
        g_byName.clear();
        g_entries.clear();
        g_calls.clear();
        g_running = nullptr;
        g_pushings.clear();
        g_made.clear();
        g_dropLater.clear();
        g_releaseLater.clear();
        g_ended.clear();
        g_types.clear();
        g_toldLists.clear();
    }
}
