// SPDX-License-Identifier: GPL-3.0-or-later
// None of these functions raises by itself: a bad set, key or value answers nil or false. A push may raise (no
// memory for a string or a table), and that error leaves the script function by a jump: no destructor runs on the
// way. So no object with a destructor lives in a frame that pushes. What a call needs to keep (the lines of
// WXL_Command, the text a Get handed out) lies in storage of its own outside the stack, one for each call in
// progress: a push may run a collection step, a finalizer may call a script function, and that one may be one of
// these.
//
// A callback of a set is given copies: the key, the preset and the text are read from Lua's stack before it runs,
// so it has no pointer into the stack to keep. They go into buffers of the frame and are cut to their size, but the
// key of a Get, which is passed whole and lies with the call's storage. The text a Get hands out is copied as soon as
// the Get returns, inside the same guarded call, and a key of GetAll is pushed before its Get runs.
//
// A set registered under the name of another one takes its place, and the one it replaced is kept under it: it
// comes back when the owner of the new one goes, if its own still runs.

#include "runtime/script/SettingsFunctions.hpp"

#include "common/Log.hpp"
#include "runtime/settings/SettingsService.hpp"
#include "runtime/settings/Store.hpp"

#include <cstdio>
#include <cstring>
#include <deque>
#include <new>
#include <string>
#include <vector>

namespace wxl::runtime::luasettings
{
    namespace
    {
        constexpr int    kTypeBoolean = 1;
        constexpr int    kTypeNumber  = 3;
        constexpr int    kTypeString  = 4;
        constexpr size_t kMaxKey      = 64;
        constexpr size_t kMaxText     = 128;
        constexpr int    kMaxSets     = 32;

        /// A set another one of its name replaced, of another owner.
        struct Under
        {
            const WXL_SettingsSet* set;
            owners::Id             owner;
        };
        struct Entry
        {
            const WXL_SettingsSet* set = nullptr;
            owners::Id             owner = owners::kCore;
            std::string            name;  ///< a copy: what Lua names the set by
            std::vector<Under>     under; ///< what it replaced, the oldest first
        };
        Entry       g_sets[kMaxSets];
        int         g_setCount = 0;
        const Host* g_host     = nullptr;

        /// What one call in progress keeps while it pushes. It lies here and not in the function's frame: see above.
        struct Scratch
        {
            std::string              text;  ///< the text a Get handed out
            std::string              key;   ///< the key of a Get, whole
            std::vector<std::string> lines; ///< the lines of WXL_Command
            uintptr_t                frame; ///< where the frame of its function lies on the stack
        };
        std::deque<Scratch> g_scratch;   ///< one for each depth of call reached so far; they never move
        size_t              g_depth = 0; ///< how many of them are in use

        /// The storage of a new call, null without memory for it. A call that a script error jumped out of never
        /// gave its own back: its frame lay at or under this one, where no call in progress can be.
        Scratch* Take(const char* frame)
        {
            const uintptr_t at = reinterpret_cast<uintptr_t>(frame);
            while (g_depth && g_scratch[g_depth - 1].frame <= at) --g_depth;
            try
            {
                if (g_depth == g_scratch.size()) g_scratch.emplace_back();
            }
            catch (const std::bad_alloc&)
            {
                return nullptr;
            }
            Scratch& scratch = g_scratch[g_depth++];
            scratch.frame    = at;
            return &scratch;
        }

        /// A set found by name: plain values, the entry itself may go while a callback runs.
        struct Found
        {
            const WXL_SettingsSet* set;
            owners::Id             owner;
        };

        /// The set the first argument names.
        bool SetArg(void* state, Found* out)
        {
            if (g_host->top(state) < 1 || g_host->type(state, 1) != kTypeString) return false;
            const char* name = g_host->toString(state, 1);
            if (!name) return false;
            for (int i = 0; i < g_setCount; ++i)
                if (g_sets[i].name == name)
                {
                    *out = Found{ g_sets[i].set, g_sets[i].owner };
                    return true;
                }
            return false;
        }

        /// The string argument at `index`, copied into `out` and cut to its size.
        bool TextArg(void* state, int index, char* out, size_t size)
        {
            if (g_host->top(state) < index || g_host->type(state, index) != kTypeString) return false;
            const char* text = g_host->toString(state, index);
            if (!text) return false;
            std::snprintf(out, size, "%s", text);
            return true;
        }

        /// The string argument at `index`, whole, kept in `scratch`; null without one or without memory for it.
        __declspec(noinline) const char* KeyArg(void* state, int index, Scratch* scratch)
        {
            if (g_host->top(state) < index || g_host->type(state, index) != kTypeString) return nullptr;
            const char* text = g_host->toString(state, index);
            if (!text) return nullptr;
            try
            {
                scratch->key.assign(text);
            }
            catch (const std::bad_alloc&)
            {
                return nullptr;
            }
            return scratch->key.c_str();
        }

        enum class Which { Get, Set, ApplyPreset, Save, IsAvailable };

        /// One callback of a set.
        struct Calling
        {
            const WXL_SettingsSet*  set;
            Which                   which;
            const char*             text;    ///< the key or the preset
            const WXL_SettingValue* value;   ///< for Set
            Scratch*                scratch; ///< for Get
            WXL_SettingValue        out;
            int                     answer;
        };

        void Run(void* context)
        {
            auto*                  c = static_cast<Calling*>(context);
            const WXL_SettingsSet* s = c->set;
            switch (c->which)
            {
                case Which::Get:
                    c->answer = s->Get(s->user, c->text, &c->out);
                    if (c->answer && c->out.type == WXL_SETTING_STRING)
                    {
                        // Copied here, where a bad pointer is the extension's fault.
                        try
                        {
                            c->scratch->text.assign(c->out.string ? c->out.string : "");
                        }
                        catch (const std::bad_alloc&)
                        {
                            c->answer = 0;
                        }
                    }
                    break;
                case Which::Set: c->answer = s->Set(s->user, c->text, c->value); break;
                case Which::ApplyPreset: c->answer = s->ApplyPreset(s->user, c->text); break;
                case Which::Save: c->answer = s->Save(s->user); break;
                case Which::IsAvailable: c->answer = s->IsAvailable(s->user); break;
            }
        }

        /// Runs the callback; false when its extension is not running, before it or after it: the fault disabled
        /// it and took the set back.
        bool Invoke(const Found& found, Calling& c, const char* what)
        {
            c.answer = 0;
            if (found.owner == owners::kCore)
            {
                Run(&c);
                return true;
            }
            if (!owners::Running(found.owner)) return false;
            return owners::Call(found.owner, what, &Run, &c) && owners::Running(found.owner);
        }

        void PushValue(void* state, const WXL_SettingValue& v, const Scratch* scratch)
        {
            switch (v.type)
            {
                case WXL_SETTING_BOOLEAN: g_host->pushBoolean(state, v.boolean != 0); break;
                case WXL_SETTING_NUMBER: g_host->pushNumber(state, v.number); break;
                case WXL_SETTING_STRING: g_host->pushString(state, scratch->text.c_str()); break;
                default: g_host->pushNil(state); break;
            }
        }

        int __cdecl LuaList(void* state)
        {
            g_host->createTable(state, g_setCount, 0);
            for (int i = 0; i < g_setCount; ++i)
            {
                g_host->pushNumber(state, i + 1);
                g_host->pushString(state, g_sets[i].name.c_str());
                g_host->rawSet(state, -3);
            }
            return 1;
        }

        int __cdecl LuaIsAvailable(void* state)
        {
            Found found;
            bool  available = false;
            if (SetArg(state, &found))
            {
                available = !found.set->IsAvailable;
                if (!available)
                {
                    Calling c{ found.set, Which::IsAvailable, nullptr, nullptr, nullptr, {}, 0 };
                    available = Invoke(found, c, "WXL_SettingsSet::IsAvailable") && c.answer != 0;
                }
            }
            g_host->pushBoolean(state, available);
            return 1;
        }

        int __cdecl LuaGet(void* state)
        {
            Found found;
            char  here = 0;
            Scratch* const scratch = SetArg(state, &found) ? Take(&here) : nullptr;
            if (!scratch)
            {
                g_host->pushNil(state);
                return 1;
            }
            const size_t      depth = g_depth - 1;
            const char* const key   = KeyArg(state, 2, scratch);
            Calling           c{ found.set, Which::Get, key, nullptr, scratch, {}, 0 };
            if (key && Invoke(found, c, "WXL_SettingsSet::Get") && c.answer)
                PushValue(state, c.out, scratch);
            else
                g_host->pushNil(state);
            g_depth = depth;
            return 1;
        }

        int __cdecl LuaSet(void* state)
        {
            Found found;
            char  key[kMaxKey];
            bool  ok = false;
            if (SetArg(state, &found) && found.set->Set && g_host->top(state) >= 3 && TextArg(state, 2, key, sizeof key))
            {
                WXL_SettingValue v = {};
                char             text[kMaxText] = {};
                switch (g_host->type(state, 3))
                {
                    case kTypeBoolean:
                        v.type    = WXL_SETTING_BOOLEAN;
                        v.boolean = g_host->toBoolean(state, 3) ? 1 : 0;
                        break;
                    case kTypeNumber:
                        v.type   = WXL_SETTING_NUMBER;
                        v.number = g_host->toNumber(state, 3);
                        break;
                    case kTypeString:
                        v.type = WXL_SETTING_STRING;
                        TextArg(state, 3, text, sizeof text);
                        v.string = text;
                        break;
                    default: v.type = WXL_SETTING_NIL; break;
                }
                if (v.type != WXL_SETTING_NIL)
                {
                    Calling c{ found.set, Which::Set, key, &v, nullptr, {}, 0 };
                    ok = Invoke(found, c, "WXL_SettingsSet::Set") && c.answer != 0;
                }
            }
            g_host->pushBoolean(state, ok);
            return 1;
        }

        int __cdecl LuaGetAll(void* state)
        {
            Found found;
            char  here = 0;
            Scratch* const scratch = SetArg(state, &found) ? Take(&here) : nullptr;
            if (!scratch)
            {
                g_host->pushNil(state);
                return 1;
            }
            const size_t depth = g_depth - 1;
            g_host->createTable(state, 0, static_cast<int>(found.set->keyCount));
            for (uint32_t i = 0; i < found.set->keyCount; ++i)
            {
                const char* key = found.set->keys[i];
                if (!key) continue;
                g_host->pushString(state, key);
                Calling c{ found.set, Which::Get, key, nullptr, scratch, {}, 0 };
                if (!Invoke(found, c, "WXL_SettingsSet::Get"))
                {
                    // Its extension is disabled: no table, and nothing more of the set is read.
                    g_host->pushNil(state);
                    g_depth = depth;
                    return 1;
                }
                if (!c.answer)
                {
                    g_host->setTop(state, -2);
                    continue;
                }
                PushValue(state, c.out, scratch);
                g_host->rawSet(state, -3);
            }
            g_depth = depth;
            return 1;
        }

        int __cdecl LuaApplyPreset(void* state)
        {
            Found found;
            char  name[kMaxKey];
            bool  ok = false;
            if (SetArg(state, &found) && found.set->ApplyPreset && TextArg(state, 2, name, sizeof name))
            {
                Calling c{ found.set, Which::ApplyPreset, name, nullptr, nullptr, {}, 0 };
                ok = Invoke(found, c, "WXL_SettingsSet::ApplyPreset") && c.answer != 0;
            }
            g_host->pushBoolean(state, ok);
            return 1;
        }

        int __cdecl LuaSave(void* state)
        {
            Found found;
            bool  ok = false;
            if (SetArg(state, &found) && found.set->Save)
            {
                Calling c{ found.set, Which::Save, nullptr, nullptr, nullptr, {}, 0 };
                ok = Invoke(found, c, "WXL_SettingsSet::Save") && c.answer != 0;
            }
            g_host->pushBoolean(state, ok);
            return 1;
        }

        /// The lines /wxl shows for `text`, kept in `scratch`; how many. The list is built and moved here, in a
        /// frame that has returned before the first push.
        __declspec(noinline) int Lines(Scratch* scratch, const char* text)
        {
            try
            {
                scratch->lines = settings::Shared().Command(text);
            }
            catch (const std::bad_alloc&)
            {
                scratch->lines.clear();
            }
            return static_cast<int>(scratch->lines.size());
        }

        /// WXL_Command(text): the lines to show, as the function's results. A number is taken as its text.
        int __cdecl LuaCommand(void* state)
        {
            const int   type = g_host->top(state) >= 1 ? g_host->type(state, 1) : -1;
            const char* text = type == kTypeString || type == kTypeNumber ? g_host->toString(state, 1) : "";
            char        here = 0;
            Scratch* const scratch = Take(&here);
            if (!scratch) return 0;
            const size_t depth  = g_depth - 1;
            const int    count  = Lines(scratch, text ? text : "");
            int          pushed = 0;
            if (count && g_host->checkStack(state, count))
                for (; pushed < count; ++pushed) g_host->pushString(state, scratch->lines[static_cast<size_t>(pushed)].c_str());
            g_depth = depth;
            return pushed;
        }

        const Function g_functions[kFunctions] = {
            { "WXL_Settings_List", &LuaList },   { "WXL_Settings_IsAvailable", &LuaIsAvailable },
            { "WXL_Settings_Get", &LuaGet },     { "WXL_Settings_Set", &LuaSet },
            { "WXL_Settings_GetAll", &LuaGetAll }, { "WXL_Settings_ApplyPreset", &LuaApplyPreset },
            { "WXL_Settings_Save", &LuaSave },   { "WXL_Command", &LuaCommand },
        };
    }

    const char* const kSlashName = "WarcraftXL /wxl";
    const char* const kSlashSource =
        "if SlashCmdList then SLASH_WXL1 = '/wxl'; SlashCmdList['WXL'] = function(msg) "
        "for _, line in ipairs({ WXL_Command(msg) }) do DEFAULT_CHAT_FRAME:AddMessage('|cff66bbffwxl|r ' .. line) end "
        "end end";

    void Bind(const Host* host) { g_host = host; }

    const Function* Functions() { return g_functions; }

    bool Add(const WXL_SettingsSet* set, owners::Id owner)
    {
        if (!set || set->structSize < sizeof(WXL_SettingsSet) || !set->name || !*set->name || !set->Get) return false;
        for (int i = 0; i < g_setCount; ++i)
            if (g_sets[i].name == set->name)
            {
                Entry& entry = g_sets[i];
                // Another owner's stays under the new one; an owner has one set of a name, the last it registered.
                std::erase_if(entry.under, [&](const Under& u) { return u.owner == owner; });
                if (entry.owner != owner) entry.under.push_back(Under{ entry.set, entry.owner });
                entry.set   = set;
                entry.owner = owner;
                return true;
            }
        if (g_setCount == kMaxSets) return false;
        Entry& added = g_sets[g_setCount];
        added.name   = set->name;
        added.set    = set;
        added.owner  = owner;
        ++g_setCount;
        WLOG_INFO("lua: settings set \"%s\" registered (%u key(s))", set->name, set->keyCount);
        return true;
    }

    uint32_t Count() { return static_cast<uint32_t>(g_setCount); }

    const WXL_SettingsSet* At(uint32_t index)
    {
        return index < static_cast<uint32_t>(g_setCount) ? g_sets[index].set : nullptr;
    }

    uint32_t TakeBack(owners::Id owner)
    {
        if (owner == owners::kCore) return 0;
        int      kept  = 0;
        uint32_t taken = 0;
        for (int i = 0; i < g_setCount; ++i)
        {
            Entry& entry = g_sets[i];
            taken += static_cast<uint32_t>(std::erase_if(entry.under, [&](const Under& u) { return u.owner == owner; }));
            if (entry.owner == owner)
            {
                ++taken;
                // The last one it replaced whose owner still runs takes the place back; with none the name goes.
                while (!entry.under.empty() && !owners::Running(entry.under.back().owner)) entry.under.pop_back();
                if (entry.under.empty()) continue;
                entry.set   = entry.under.back().set;
                entry.owner = entry.under.back().owner;
                entry.under.pop_back();
            }
            if (kept != i) g_sets[kept] = std::move(entry);
            ++kept;
        }
        for (int i = kept; i < g_setCount; ++i) g_sets[i] = Entry{};
        g_setCount = kept;
        return taken;
    }
}
