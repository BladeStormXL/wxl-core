// SPDX-License-Identifier: GPL-3.0-or-later
// A stand-in for the Lua calls the lua-values walk is made of: a stack of values, tables that keep their pairs in
// the order they were set, and an allocation that can be made to raise. It counts what the walk must never do: a
// lua_tolstring asked of a value that is not a string, a lua_next given a key the table does not hold.

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace fakelua
{
    struct Table;
    struct Value
    {
        int                          type = 0; ///< 0 nil, 1 boolean, 2 light userdata, 3 number, 4 string, 5 table, 6 function
        bool                         boolean = false;
        double                       number  = 0;
        std::shared_ptr<std::string> text;
        std::shared_ptr<Table>       table;
        void*                        function = nullptr;
        const char*                  taint    = nullptr; ///< the taint of the code running when it was pushed
    };
    struct Table
    {
        std::vector<std::pair<Value, Value>> pairs;
    };

    struct State
    {
        std::vector<Value> stack;
        size_t             base        = 0;
        const char**       tainted     = nullptr; ///< where the taint of the running code is read, if anywhere
        int                room        = 1;       ///< what lua_checkstack answers
        long               allocations = 0;
        long               failAt      = 0;       ///< the allocation that raises, counted from 1; 0: none
        void (*raise)()                = nullptr; ///< the memory error: it does not return
        int                conversions = 0;       ///< lua_tolstring asked of a value that is not a string
        int                badKeys     = 0;       ///< lua_next given a key the table does not hold
        void (*onAllocate)()           = nullptr; ///< runs at each allocation, as a finalizer of a collection step would
        std::vector<std::pair<int, int>> hints;   ///< the sizes each lua_createtable was given
    };
    inline State g;

    inline const char* Taint() { return g.tainted ? *g.tainted : nullptr; }

    /// Before anything is built: an error leaves no half-made value behind.
    inline void Allocate()
    {
        ++g.allocations;
        if (g.failAt && g.allocations == g.failAt) g.raise();
        if (g.onAllocate) g.onAllocate();
    }

    inline Value* Slot(int index)
    {
        const size_t at = index > 0 ? g.base + static_cast<size_t>(index) - 1 : g.stack.size() - static_cast<size_t>(-index);
        return index != 0 && at >= g.base && at < g.stack.size() ? &g.stack[at] : nullptr;
    }

    inline bool Same(const Value& a, const Value& b)
    {
        if (a.type != b.type) return false;
        switch (a.type)
        {
            case 1: return a.boolean == b.boolean;
            case 3: return a.number == b.number;
            case 4: return *a.text == *b.text;
            case 5: return a.table == b.table;
            default: return true;
        }
    }

    inline Value Nil() { return Value{ 0, false, 0, nullptr, nullptr, nullptr, Taint() }; }
    inline Value Number(double n)
    {
        Value v  = Nil();
        v.type   = 3;
        v.number = n;
        return v;
    }
    inline Value String(const std::string& s)
    {
        Value v = Nil();
        v.type  = 4;
        v.text  = std::make_shared<std::string>(s);
        return v;
    }
    inline Value Boolean(bool b)
    {
        Value v   = Nil();
        v.type    = 1;
        v.boolean = b;
        return v;
    }
    inline Value NewTable()
    {
        Value v = Nil();
        v.type  = 5;
        v.table = std::make_shared<Table>();
        return v;
    }
    inline void Set(const Value& table, const Value& key, const Value& value)
    {
        for (auto& pair : table.table->pairs)
            if (Same(pair.first, key))
            {
                pair.second = value;
                return;
            }
        table.table->pairs.emplace_back(key, value);
    }
    inline const Value* Get(const Value& table, const Value& key)
    {
        for (const auto& pair : table.table->pairs)
            if (Same(pair.first, key) && pair.second.type != 0) return &pair.second;
        return nullptr;
    }

    // --- the calls, with the signatures of Lua 5.1 -----------------------------------------------
    inline int __cdecl GetTop(void*) { return static_cast<int>(g.stack.size() - g.base); }
    inline void __cdecl SetTop(void*, int index)
    {
        g.stack.resize(index >= 0 ? g.base + static_cast<size_t>(index) : g.stack.size() - static_cast<size_t>(-index - 1));
    }
    inline int __cdecl CheckStack(void*, int) { return g.room; }
    inline int __cdecl Type(void*, int index)
    {
        const Value* v = Slot(index);
        return v ? v->type : -1;
    }
    inline int __cdecl ToBoolean(void*, int index)
    {
        const Value* v = Slot(index);
        return v && v->type != 0 && !(v->type == 1 && !v->boolean) ? 1 : 0;
    }
    inline double __cdecl ToNumber(void*, int index)
    {
        const Value* v = Slot(index);
        return v && v->type == 3 ? v->number : 0;
    }
    inline const char* __cdecl ToLString(void*, int index, size_t* length)
    {
        const Value* v = Slot(index);
        if (!v || v->type != 4)
        {
            ++g.conversions;
            if (length) *length = 0;
            return nullptr;
        }
        if (length) *length = v->text->size();
        return v->text->data();
    }
    inline int __cdecl Next(void*, int index)
    {
        const Value  table = *Slot(index);
        const Value  key   = g.stack.back();
        const auto&  pairs = table.table->pairs;
        size_t       at    = 0;
        if (key.type != 0)
        {
            while (at < pairs.size() && !Same(pairs[at].first, key)) ++at;
            if (at == pairs.size())
            {
                ++g.badKeys;
                g.stack.pop_back();
                return 0;
            }
            ++at;
        }
        while (at < pairs.size() && pairs[at].second.type == 0) ++at;
        g.stack.pop_back();
        if (at == pairs.size()) return 0;
        g.stack.push_back(pairs[at].first);
        g.stack.push_back(pairs[at].second);
        return 1;
    }
    inline void __cdecl RawGetI(void*, int index, int n)
    {
        const Value  table = *Slot(index);
        const Value* found = Get(table, Number(n));
        g.stack.push_back(found ? *found : Nil());
    }
    inline void __cdecl PushNil(void*) { g.stack.push_back(Nil()); }
    inline void __cdecl PushBoolean(void*, int value) { g.stack.push_back(Boolean(value != 0)); }
    inline void __cdecl PushNumber(void*, double value) { g.stack.push_back(Number(value)); }
    inline void __cdecl PushLString(void*, const char* bytes, size_t length)
    {
        Allocate();
        g.stack.push_back(String(std::string(bytes, length)));
    }
    inline void __cdecl CreateTable(void*, int array, int records)
    {
        g.hints.emplace_back(array, records);
        Allocate();
        g.stack.push_back(NewTable());
    }
    inline void __cdecl RawSet(void*, int index)
    {
        Allocate();
        const Value table = *Slot(index);
        const Value value = g.stack.back();
        const Value key   = g.stack[g.stack.size() - 2];
        g.stack.resize(g.stack.size() - 2);
        Set(table, key, value);
    }

    /// The value printed: tables with their pairs in the order held, a taint after '@'.
    inline std::string Print(const Value& v)
    {
        std::string out;
        switch (v.type)
        {
            case 0: out = "nil"; break;
            case 1: out = v.boolean ? "true" : "false"; break;
            case 3: out = std::to_string(v.number).substr(0, std::to_string(v.number).find('.') + 2); break;
            case 4: out = "'" + *v.text + "'"; break;
            case 5:
                out = "{";
                for (const auto& pair : v.table->pairs) out += Print(pair.first) + "=" + Print(pair.second) + ",";
                out += "}";
                break;
            default: out = "?"; break;
        }
        if (v.taint) out += std::string("@") + v.taint;
        return out;
    }
}
