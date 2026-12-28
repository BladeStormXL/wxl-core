// SPDX-License-Identifier: GPL-3.0-or-later
// Reading. The walk uses lua_type, lua_toboolean, lua_tonumber on a number, lua_tolstring on a string, lua_rawgeti,
// lua_next, lua_pushnil, lua_settop and lua_checkstack, and none of them raises a script error here:
//  - lua_tolstring converts, allocates and may collect only for a value that is not a string, and it is asked of
//    strings only. A number key is read as a number: converted where it stands it would no longer be the key
//    lua_next was given, and lua_next raises "invalid key to 'next'" for a key the table does not hold. The key it
//    is given back is always the one it pushed, untouched, and nothing runs between two of its calls that could
//    change the table: no metamethod, no script, no allocation in the state, so no collection either.
//  - lua_rawgeti and lua_next read the table without a metamethod and allocate nothing.
//  - lua_checkstack answers zero above the stack's limit; under it, it may grow the stack, and the one error on that
//    path is the memory error of an allocator that answers null. That is the host's to rule out or to accept: see
//    the host's file.
// So the read runs unprotected, and the top is put back on every path.
//
// Pushing. Everything that can be refused is refused by a walk of the list alone, before the state is touched: the
// shape (exactly one value), the types, the keys, the depth. The pushes then allocate (strings, tables, their
// growth), so they run inside the host's protected call: an error there leaves nothing pushed and comes back as a
// status. The frames between the protected call and the pushes hold plain values only.
//
// A push may be entered again from inside itself: an allocation may run a collection step, a finalizer may call a
// script function, and that function may read and push. So each push in progress has storage of its own, and takes
// the list ReadValue handed out when it is given that one: a read made meanwhile fills another.
//
// The core pushes the lists it was given earlier the same way (CopyList, then PushCopy): the copy is its caller's, so
// nothing is held here for it, and no owner is asked for.

#include "runtime/script/LuaValues.hpp"

#include "common/Log.hpp"
#include "runtime/Owners.hpp"
#include "runtime/script/Interface.hpp"

#include <climits>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <exception>
#include <new>
#include <vector>

namespace wxl::runtime::luavalues
{
    namespace
    {
        constexpr int32_t kNil     = 0;
        constexpr int32_t kBoolean = 1;
        constexpr int32_t kNumber  = 3;
        constexpr int32_t kString  = 4;
        constexpr int32_t kTable   = 5;

        /// Slots a table's walk takes above the table: a key and its value, and one of margin.
        constexpr int kSlotsPerTable = 3;
        /// The largest size hint given for a new table; a larger table grows as it is filled.
        constexpr uint32_t kMaxHint = 1u << 20;
        /// The depth a key is read at: a table that is a key is given without its pairs.
        constexpr uint32_t kNeverOpened = UINT32_MAX;

        const Host*               g_host = nullptr;
        std::vector<WXL_LuaValue> g_list;  ///< what ReadValue hands out, until the next call

        /// What one push in progress holds. It lies here and not in PushValue's frame: a host may raise a script
        /// error before its protected call is entered, and that jump crosses PushValue.
        struct Scratch
        {
            std::vector<WXL_LuaValue> list;  ///< the list ReadValue handed out, when that is the one pushed
            std::vector<uint32_t>     array; ///< at a table's place, its pairs 1 to n in order
            uintptr_t                 frame; ///< where the frame of its PushValue lies on the stack
        };
        std::deque<Scratch> g_pushes;    ///< one for each depth of push reached so far; they never move
        size_t              g_depth = 0; ///< how many of them are in use

        /// Whether the call may go on: the main thread, and an extension that still runs.
        bool Allowed(const char* what)
        {
            if (!g_host) return false;
            if (const char* const why = iface::Refusal())
            {
                WLOG_WARN("lua-values: %s called by '%s' %s: refused", what, owners::Name(owners::Current()), why);
                return false;
            }
            return owners::Running(owners::Current());
        }

        // --- reading ------------------------------------------------------------------------------
        struct Reading
        {
            void*    state;
            uint32_t maxValues;
            uint32_t maxDepth;
            int      answer; ///< why the walk stopped
        };

        bool ReadTable(Reading& r, int table, size_t slot, uint32_t depth);

        /// Appends the value at `index` (absolute); a table lies at `depth`, and is cut past the deepest one asked for.
        bool Read(Reading& r, int index, uint32_t depth)
        {
            if (r.maxValues && g_list.size() >= r.maxValues)
            {
                r.answer = WXL_E_DENIED;
                return false;
            }
            WXL_LuaValue v{};
            v.type = g_host->type(r.state, index);
            switch (v.type)
            {
                case kBoolean: v.boolean = g_host->toBoolean(r.state, index) ? 1 : 0; break;
                case kNumber: v.number = g_host->toNumber(r.state, index); break;
                case kString:
                {
                    size_t size = 0;
                    v.bytes     = g_host->toLString(r.state, index, &size);
                    v.size      = static_cast<uint32_t>(size);
                    break;
                }
                default: break;
            }
            const size_t slot = g_list.size();
            g_list.push_back(v);
            if (v.type != kTable) return true;
            if (depth > r.maxDepth)
            {
                g_list[slot].cut = 1;
                return true;
            }
            return ReadTable(r, index, slot, depth);
        }

        /// The pairs of the table at `table` (absolute), whose own entry is g_list[slot]: keys 1 to n in order,
        /// then every other key as lua_next gives it.
        bool ReadTable(Reading& r, int table, size_t slot, uint32_t depth)
        {
            if (!g_host->checkStack(r.state, kSlotsPerTable))
            {
                r.answer = WXL_E_DENIED;
                return false;
            }
            uint32_t pairs = 0;
            int      last  = 0; // n
            for (int i = 1; i < INT_MAX; ++i)
            {
                g_host->rawGetI(r.state, table, i);
                const int value = g_host->top(r.state);
                if (g_host->type(r.state, value) == kNil)
                {
                    g_host->setTop(r.state, -2);
                    break;
                }
                if (r.maxValues && g_list.size() >= r.maxValues)
                {
                    r.answer = WXL_E_DENIED;
                    return false;
                }
                WXL_LuaValue key{};
                key.type   = kNumber;
                key.number = i;
                g_list.push_back(key);
                if (!Read(r, value, depth + 1)) return false;
                g_host->setTop(r.state, -2);
                last = i;
                ++pairs;
            }
            g_host->pushNil(r.state);
            while (g_host->next(r.state, table))
            {
                const int value = g_host->top(r.state);
                const int key   = value - 1;
                if (g_host->type(r.state, key) == kNumber)
                {
                    const double k = g_host->toNumber(r.state, key);
                    if (k >= 1 && k <= last && k == std::floor(k))
                    {
                        g_host->setTop(r.state, -2); // read above
                        continue;
                    }
                }
                if (!Read(r, key, kNeverOpened) || !Read(r, value, depth + 1)) return false;
                g_host->setTop(r.state, -2);
                ++pairs;
            }
            g_list[slot].pairs = pairs;
            return true;
        }

        int __cdecl ReadValue(void* state, int index, uint32_t maxValues, uint32_t maxDepth, const WXL_LuaValue** out,
                              uint32_t* count)
        {
            if (out) *out = nullptr;
            if (count) *count = 0;
            if (!state || !out || !count) return WXL_E_INVALID_ARGUMENT;
            if (!Allowed("ReadValue")) return WXL_E_DENIED;
            const int top = g_host->top(state);
            if (index < 0) index = index >= -top ? top + index + 1 : 0;
            if (index < 1 || index > top) return WXL_E_INVALID_ARGUMENT;
            if (!maxDepth || maxDepth > WXL_LUA_VALUES_MAX_DEPTH) maxDepth = WXL_LUA_VALUES_MAX_DEPTH;

            Reading r{ state, maxValues, maxDepth, WXL_OK };
            g_list.clear();
            bool read = false;
            try
            {
                read = Read(r, index, 1);
            }
            catch (const std::bad_alloc&)
            {
                r.answer = WXL_E_DENIED; // no memory for the list
            }
            g_host->setTop(state, top);
            if (!read)
            {
                g_list.clear();
                return r.answer;
            }
            *out   = g_list.data();
            *count = static_cast<uint32_t>(g_list.size());
            return WXL_OK;
        }

        // --- pushing ------------------------------------------------------------------------------
        /// Whether the list holds a whole value at `at`, a table lying at `depth`; `at` then stands after it.
        /// Fills `array` for each table.
        bool Check(const WXL_LuaValue* values, uint32_t count, uint32_t* array, uint32_t& at, uint32_t depth, bool key)
        {
            if (at >= count) return false;
            const uint32_t      slot = at++;
            const WXL_LuaValue& v    = values[slot];
            switch (v.type)
            {
                case kNil: return !key;
                case kBoolean: return true;
                case kNumber: return !key || !std::isnan(v.number);
                case kString: return v.bytes || !v.size;
                case kTable:
                {
                    if (key || v.cut || depth > WXL_LUA_VALUES_MAX_DEPTH) return false;
                    uint32_t inOrder = 0;
                    for (uint32_t i = 0; i < v.pairs; ++i)
                    {
                        const uint32_t keyAt = at;
                        if (!Check(values, count, array, at, depth + 1, true)) return false;
                        const uint32_t valueAt = at;
                        if (!Check(values, count, array, at, depth + 1, false)) return false;
                        if (inOrder == i && values[keyAt].type == kNumber && values[keyAt].number == double(i) + 1 &&
                            values[valueAt].type != kNil)
                            ++inOrder;
                    }
                    array[slot] = inOrder;
                    return true;
                }
                default: return false;
            }
        }

        struct Pushing
        {
            const WXL_LuaValue* values;
            const uint32_t*     array; ///< the Scratch's
            uint32_t            at;
        };

        /// Pushes the value at p.at. False when the stack has no room left: the caller drops what was pushed.
        /// Called inside the protected call: plain values only in this frame.
        bool Push(void* state, Pushing& p)
        {
            const uint32_t      slot = p.at++;
            const WXL_LuaValue& v    = p.values[slot];
            switch (v.type)
            {
                case kBoolean: g_host->pushBoolean(state, v.boolean ? 1 : 0); return true;
                case kNumber: g_host->pushNumber(state, v.number); return true;
                case kString: g_host->pushLString(state, v.bytes ? v.bytes : "", v.size); return true;
                case kTable: break;
                default: g_host->pushNil(state); return true;
            }
            if (!g_host->checkStack(state, kSlotsPerTable)) return false;
            const uint32_t array = p.array[slot];
            const uint32_t other = v.pairs - array;
            g_host->createTable(state, static_cast<int>(array < kMaxHint ? array : kMaxHint),
                                static_cast<int>(other < kMaxHint ? other : kMaxHint));
            const int table = g_host->top(state);
            for (uint32_t i = 0; i < v.pairs; ++i)
            {
                if (!Push(state, p)) return false;
                if (p.values[p.at].type == kNil)
                {
                    // A pair with no value is left out, its key dropped.
                    ++p.at;
                    g_host->setTop(state, -2);
                    continue;
                }
                if (!Push(state, p)) return false;
                g_host->rawSet(state, table);
            }
            return true;
        }

        int PushBody(void* state, void* context)
        {
            return Push(state, *static_cast<Pushing*>(context)) ? 1 : 0;
        }

        /// The storage of a new push, null without memory for it. A push that a script error jumped over was never
        /// given back: its frame lay at or under this one, where no push in progress can be.
        Scratch* Take(uintptr_t frame)
        {
            while (g_depth && g_pushes[g_depth - 1].frame <= frame) --g_depth;
            try
            {
                if (g_depth == g_pushes.size()) g_pushes.emplace_back();
            }
            catch (const std::bad_alloc&)
            {
                return nullptr;
            }
            Scratch& scratch = g_pushes[g_depth++];
            scratch.frame    = frame;
            return &scratch;
        }

        /// Whether `values` lies in the list ReadValue handed out last.
        bool HandedOut(const WXL_LuaValue* values)
        {
            const uintptr_t at = reinterpret_cast<uintptr_t>(values), first = reinterpret_cast<uintptr_t>(g_list.data());
            return !g_list.empty() && at >= first && at < first + g_list.size() * sizeof(WXL_LuaValue);
        }

        /// No object with a destructor lives in this frame, and no try block is open around the protected call: see
        /// Scratch.
        int __cdecl PushValue(void* state, const WXL_LuaValue* values, uint32_t count)
        {
            if (!state || !values || !count) return WXL_E_INVALID_ARGUMENT;
            if (!Allowed("PushValue")) return WXL_E_DENIED;
            char           here    = 0;
            Scratch* const scratch = Take(reinterpret_cast<uintptr_t>(&here));
            if (!scratch) return WXL_E_INVALID_ARGUMENT;
            const size_t depth = g_depth - 1; // its place: the pushes made from inside this one lie above it
            bool         room  = true;
            try
            {
                scratch->array.assign(count, 0);
            }
            catch (const std::bad_alloc&)
            {
                room = false;
            }
            int      answer = WXL_E_INVALID_ARGUMENT;
            uint32_t at     = 0;
            if (room && Check(values, count, scratch->array.data(), at, 1, false) && at == count)
            {
                // The list handed out is kept as it is, without a copy: the buffers change hands, and a read made
                // from inside this push fills the other one.
                if (HandedOut(values)) scratch->list.swap(g_list);
                Pushing p{ values, scratch->array.data(), 0 };
                if (g_host->protect(state, &PushBody, &p)) answer = WXL_OK;
            }
            g_depth = depth;
            return answer;
        }

        int __cdecl IsSecure(void* state)
        {
            if (!state || !g_host || !iface::IsMainThread() || !owners::Running(owners::Current())) return 0;
            return g_host->isSecure(state) ? 1 : 0;
        }

        const WXL_LuaValuesApi g_api = { sizeof(WXL_LuaValuesApi), WXL_LUA_VALUES_API_VERSION, &ReadValue, &PushValue, &IsSecure };
    }

    void Bind(const Host* host) { g_host = host; }

    bool CopyList(Copy& copy, const WXL_LuaValue* values, uint32_t count)
    {
        if (!values || !count) return false;
        try
        {
            // The copy is checked, and not what the caller holds: what is pushed is what was checked.
            copy.values.assign(values, values + count);
            copy.array.assign(count, 0);
            uint32_t at = 0;
            if (!Check(copy.values.data(), count, copy.array.data(), at, 1, false) || at != count) return false;
            uint64_t total = 0; // of a list that names one long string many times, more than an address holds
            for (const WXL_LuaValue& v : copy.values)
                if (v.type == kString) total += v.size;
            if (total > static_cast<uint64_t>(PTRDIFF_MAX)) return false;
            copy.bytes.resize(static_cast<size_t>(total));
            char* to = copy.bytes.data();
            for (WXL_LuaValue& v : copy.values)
            {
                if (v.type != kString || !v.size) continue;
                std::memcpy(to, v.bytes, v.size);
                v.bytes = to;
                to += v.size;
            }
            return true;
        }
        catch (const std::exception&)
        {
            return false; // no memory for the copy
        }
    }

    int PushCopy(void* state, const Copy& copy)
    {
        if (!g_host || copy.values.empty()) return 0;
        Pushing p{ copy.values.data(), copy.array.data(), 0 };
        return g_host->protect(state, &PushBody, &p) ? 1 : 0;
    }

    const WXL_LuaValuesApi* Api() { return &g_api; }
}
