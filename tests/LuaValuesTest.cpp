// SPDX-License-Identifier: GPL-3.0-or-later
// wxl-lua-values-test.exe: the lua-values walk over a stand-in Lua. The order of a table's keys, the depth and the
// cut, the limit of the list, strings with a zero byte, keys never converted; a list checked whole before anything is
// pushed, nested tables pushed, pairs without a value left out, an error in the middle of a push; the stack as found
// each time; a push entered again from inside itself; a call off the main thread and one from a disabled extension.

#include "runtime/Owners.hpp"
#include "runtime/script/Interface.hpp"
#include "runtime/script/LuaValues.hpp"
#include "tests/FakeLua.hpp"

#include <windows.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace
{
    int g_failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); ++g_failures; } } while (0)

    namespace fl     = fakelua;
    namespace lv     = wxl::runtime::luavalues;
    namespace iface  = wxl::runtime::iface;
    namespace owners = wxl::runtime::owners;

    int         g_state = 0;
    void* const L       = &g_state;
    int         g_protects = 0;
    const char* g_tainted  = nullptr;

    struct Raised
    {
    };
    void Raise() { throw Raised{}; }

    /// The protected call: an error unwinds to here, and the stack is cut back.
    int Protect(void* state, int (*body)(void* state, void* context), void* context)
    {
        ++g_protects;
        const size_t size = fl::g.stack.size();
        const size_t base = fl::g.base;
        fl::g.base        = size; // a frame of its own
        bool kept         = false;
        try
        {
            kept = body(state, context) != 0;
        }
        catch (const Raised&)
        {
        }
        fl::g.base = base;
        if (!kept)
        {
            fl::g.stack.resize(size);
            return 0;
        }
        const fl::Value value = fl::g.stack.back();
        fl::g.stack.resize(size);
        fl::g.stack.push_back(value);
        return 1;
    }
    int IsSecure(void*) { return g_tainted == nullptr ? 1 : 0; }

    const lv::Host g_host = {
        &fl::GetTop,  &fl::SetTop,      &fl::CheckStack, &fl::Type,        &fl::ToBoolean,   &fl::ToNumber, &fl::ToLString, &fl::Next,
        &fl::RawGetI, &fl::PushNil,     &fl::PushBoolean, &fl::PushNumber, &fl::PushLString, &fl::CreateTable, &fl::RawSet, &Protect,
        &IsSecure,
    };

    /// The list printed on one line: n number, s string, b boolean, t<pairs> table, t! a table cut, ? another kind.
    std::string Line(const WXL_LuaValue* v, uint32_t count)
    {
        std::string out;
        for (uint32_t i = 0; i < count; ++i)
        {
            switch (v[i].type)
            {
                case 0: out += "nil"; break;
                case 1: out += v[i].boolean ? "true" : "false"; break;
                case 3: out += std::to_string(static_cast<long long>(v[i].number * 10)); break;
                case 4: out += "'" + std::string(v[i].bytes, v[i].size) + "'"; break;
                case 5: out += v[i].cut ? "t!" : "t" + std::to_string(v[i].pairs); break;
                default: out += "?" + std::to_string(v[i].type); break;
            }
            out += " ";
        }
        return out;
    }

    WXL_LuaValue N(double n)
    {
        WXL_LuaValue v{};
        v.type   = 3;
        v.number = n;
        return v;
    }
    WXL_LuaValue S(const char* s, uint32_t size)
    {
        WXL_LuaValue v{};
        v.type  = 4;
        v.bytes = s;
        v.size  = size;
        return v;
    }
    WXL_LuaValue B(bool b)
    {
        WXL_LuaValue v{};
        v.type    = 1;
        v.boolean = b ? 1 : 0;
        return v;
    }
    WXL_LuaValue T(uint32_t pairs)
    {
        WXL_LuaValue v{};
        v.type  = 5;
        v.pairs = pairs;
        return v;
    }
    WXL_LuaValue Cut()
    {
        WXL_LuaValue v = T(0);
        v.cut          = 1;
        return v;
    }
    WXL_LuaValue Nil() { return WXL_LuaValue{}; }
    WXL_LuaValue Kind(int32_t type)
    {
        WXL_LuaValue v{};
        v.type = type;
        return v;
    }

    /// What a finalizer does in the middle of a push: a script function that reads a value, pushes the list it got,
    /// then pushes a list of its own.
    int       g_finalizer = 0; ///< 1: to run at the next allocation; 2: ran
    fl::Value g_other;         ///< the value it reads
    bool      g_nestedRead = false, g_nestedPush = false, g_nestedOwn = false;
    void Finalizer()
    {
        if (g_finalizer != 1) return;
        g_finalizer                   = 2;
        const WXL_LuaValuesApi* const api = lv::Api();
        const WXL_LuaValue*           out = nullptr;
        uint32_t                      n   = 0;
        fl::g.stack.push_back(g_other);
        g_nestedRead = api->ReadValue(L, -1, 0, 0, &out, &n) == WXL_OK && Line(out, n) == "t3 10 'x' 20 'y' 30 t2 10 70 20 80 ";
        g_nestedPush = api->PushValue(L, out, n) == WXL_OK && fl::Print(fl::g.stack.back()) == fl::Print(g_other);
        // The same places as the list of the push around it, with no pair in order.
        const WXL_LuaValue own[] = { T(3), S("p", 1), N(1), S("q", 1), N(2), S("r", 1), T(2), S("u", 1), N(1), S("v", 1), N(2) };
        g_nestedOwn = api->PushValue(L, own, 11) == WXL_OK;
        fl::g.stack.resize(fl::g.stack.size() - 3);
    }

    struct OffThread
    {
        int read = -1, push = -1, secure = -1;
    };
    DWORD WINAPI CallOffThread(LPVOID p)
    {
        auto*               off = static_cast<OffThread*>(p);
        const WXL_LuaValue* out = nullptr;
        uint32_t            n   = 0;
        const WXL_LuaValue  one = N(1);
        off->read               = lv::Api()->ReadValue(L, 1, 0, 0, &out, &n);
        off->push               = lv::Api()->PushValue(L, &one, 1);
        off->secure             = lv::Api()->IsSecure(L);
        return 0;
    }
}

int main()
{
    const WXL_LuaValuesApi* const api = lv::Api();
    const WXL_LuaValue*           out = nullptr;
    uint32_t                      n   = 0;
    fl::g.raise                       = &Raise;
    fl::g.tainted                     = &g_tainted;
    CHECK(api->structSize == sizeof(WXL_LuaValuesApi) && api->apiVersion == WXL_LUA_VALUES_API_VERSION);

    // --- no host: refused -------------------------------------------------------------------------
    fl::g.stack.push_back(fl::Number(1));
    CHECK(api->ReadValue(L, 1, 0, 0, &out, &n) == WXL_E_DENIED && api->IsSecure(L) == 0);
    lv::Bind(&g_host);

    // --- reading: scalars, the index, null arguments ------------------------------------------------
    fl::g.stack = { fl::Number(1.5), fl::String(std::string("a\0b", 3)), fl::Boolean(true), fl::Nil() };
    fl::Value function = fl::Nil();
    function.type      = 6;
    fl::g.stack.push_back(function);
    CHECK(api->ReadValue(L, 1, 0, 0, &out, &n) == WXL_OK && Line(out, n) == "15 ");
    CHECK(api->ReadValue(L, 2, 0, 0, &out, &n) == WXL_OK && n == 1 && out[0].size == 3 && std::memcmp(out[0].bytes, "a\0b", 3) == 0);
    CHECK(out[0].bytes == fl::g.stack[1].text->data()); // the state's own bytes
    CHECK(api->ReadValue(L, 3, 0, 0, &out, &n) == WXL_OK && Line(out, n) == "true ");
    CHECK(api->ReadValue(L, -2, 0, 0, &out, &n) == WXL_OK && Line(out, n) == "nil ");
    CHECK(api->ReadValue(L, -1, 0, 0, &out, &n) == WXL_OK && Line(out, n) == "?6 ");
    CHECK(api->ReadValue(L, -5, 0, 0, &out, &n) == WXL_OK && Line(out, n) == "15 ");
    CHECK(api->ReadValue(L, 0, 0, 0, &out, &n) == WXL_E_INVALID_ARGUMENT && out == nullptr && n == 0);
    CHECK(api->ReadValue(L, 6, 0, 0, &out, &n) == WXL_E_INVALID_ARGUMENT && api->ReadValue(L, -6, 0, 0, &out, &n) == WXL_E_INVALID_ARGUMENT);
    CHECK(api->ReadValue(L, -10002, 0, 0, &out, &n) == WXL_E_INVALID_ARGUMENT);
    CHECK(api->ReadValue(nullptr, 1, 0, 0, &out, &n) == WXL_E_INVALID_ARGUMENT && api->ReadValue(L, 1, 0, 0, nullptr, &n) == WXL_E_INVALID_ARGUMENT &&
          api->ReadValue(L, 1, 0, 0, &out, nullptr) == WXL_E_INVALID_ARGUMENT);
    CHECK(fl::g.stack.size() == 5);

    // --- reading a table: 1 to n first and in order whatever the table's own order, then the others; number keys
    // read as numbers ---
    fl::Value inner = fl::NewTable();
    fl::Set(inner, fl::String("deep"), fl::NewTable());
    fl::Value table = fl::NewTable();
    fl::Set(table, fl::String("name"), fl::String("x"));
    fl::Set(table, fl::Number(3), fl::Number(30));
    fl::Set(table, fl::Number(2.5), fl::Boolean(false));
    fl::Set(table, fl::Number(1), fl::Number(10));
    fl::Set(table, fl::Number(5), fl::Number(50)); // after the hole at 4: not of 1 to n
    fl::Set(table, fl::Number(2), inner);
    fl::Set(table, fl::Number(0), fl::Number(0));
    fl::Set(table, fl::Boolean(true), fl::Number(7));
    fl::g.stack = { fl::Number(99), table };
    CHECK(api->ReadValue(L, 2, 0, 0, &out, &n) == WXL_OK);
    CHECK(Line(out, n) == "t8 10 100 20 t1 'deep' t0 30 300 'name' 'x' 25 false 50 500 0 0 true 70 ");
    CHECK(fl::g.stack.size() == 2 && fl::g.conversions == 0 && fl::g.badKeys == 0);

    // The depth: a table deeper than asked is cut, with no pair.
    CHECK(api->ReadValue(L, 2, 0, 2, &out, &n) == WXL_OK);
    CHECK(Line(out, n) == "t8 10 100 20 t1 'deep' t! 30 300 'name' 'x' 25 false 50 500 0 0 true 70 ");
    CHECK(api->ReadValue(L, 2, 0, 1, &out, &n) == WXL_OK && n == 17 && out[4].type == 5 && out[4].cut == 1 && out[4].pairs == 0);
    // The limit: keys and tables counted; one under what the list takes is refused, with the stack as found.
    CHECK(api->ReadValue(L, 2, 19, 0, &out, &n) == WXL_OK && n == 19);
    CHECK(api->ReadValue(L, 2, 18, 0, &out, &n) == WXL_E_DENIED && out == nullptr && n == 0 && fl::g.stack.size() == 2);
    for (uint32_t limit = 1; limit < 19; ++limit)
        CHECK(api->ReadValue(L, 2, limit, 0, &out, &n) == WXL_E_DENIED && fl::g.stack.size() == 2);
    // No room on the stack for a table's walk.
    fl::g.room = 0;
    CHECK(api->ReadValue(L, 2, 0, 0, &out, &n) == WXL_E_DENIED && fl::g.stack.size() == 2);
    CHECK(api->ReadValue(L, 1, 0, 0, &out, &n) == WXL_OK); // a number needs none
    fl::g.room = 1;

    // A table that holds itself, and one nested past the deepest taken: cut at 64.
    fl::Value loop = fl::NewTable();
    fl::Set(loop, fl::Number(1), loop);
    fl::g.stack = { loop };
    CHECK(api->ReadValue(L, 1, 0, 0, &out, &n) == WXL_OK && n == 2 * WXL_LUA_VALUES_MAX_DEPTH + 1);
    CHECK(out[n - 1].type == 5 && out[n - 1].cut == 1 && out[n - 3].cut == 0 && out[n - 3].pairs == 1);
    CHECK(api->ReadValue(L, 1, 0, 1000, &out, &n) == WXL_OK && n == 2 * WXL_LUA_VALUES_MAX_DEPTH + 1);
    CHECK(fl::g.stack.size() == 1 && fl::g.conversions == 0 && fl::g.badKeys == 0);
    loop.table->pairs.clear();

    // A table that is a key is given without its pairs, whatever the depth asked for.
    fl::Value keyTable = fl::NewTable();
    fl::Set(keyTable, fl::Number(1), fl::Number(2));
    fl::Value byTable = fl::NewTable();
    fl::Set(byTable, keyTable, fl::Number(3));
    fl::g.stack = { byTable };
    CHECK(api->ReadValue(L, 1, 0, 0, &out, &n) == WXL_OK && Line(out, n) == "t1 t! 30 ");

    // --- pushing: a list checked whole before the state is touched --------------------------------
    fl::g.stack = { fl::Number(99) };
    g_protects  = 0;
    const char* text = "k\0y";
    {
        const WXL_LuaValue bad[][6] = {
            { Kind(2) },                         // a kind that cannot be pushed
            { Kind(6) },
            { Kind(9) },
            { T(1), N(1) },                      // a pair without its value
            { T(1), Nil(), N(1) },               // a nil key
            { T(1), N(std::nan("")), N(1) },     // a key that is not a number
            { T(1), N(1), Kind(7) },             // deep in the list
            { T(2), N(1), N(1) },                // fewer pairs than said
            { S(nullptr, 3) },                   // bytes missing
            { T(1), T(0), N(1) },                // a table as a key
            { T(1), N(1), Cut() },               // a table a read cut
        };
        const uint32_t counts[] = { 1, 1, 1, 2, 3, 3, 3, 3, 1, 3, 3 };
        for (size_t i = 0; i < sizeof counts / sizeof counts[0]; ++i)
            CHECK(api->PushValue(L, bad[i], counts[i]) == WXL_E_INVALID_ARGUMENT);
        const WXL_LuaValue two[] = { N(1), N(2) }; // more than one value
        CHECK(api->PushValue(L, two, 2) == WXL_E_INVALID_ARGUMENT && api->PushValue(L, two, 0) == WXL_E_INVALID_ARGUMENT);
        CHECK(api->PushValue(L, nullptr, 1) == WXL_E_INVALID_ARGUMENT && api->PushValue(nullptr, two, 1) == WXL_E_INVALID_ARGUMENT);
        const WXL_LuaValue trailing[] = { T(1), N(1), N(2), N(3) };
        CHECK(api->PushValue(L, trailing, 4) == WXL_E_INVALID_ARGUMENT);
        // 64 tables deep is taken, 65 is not.
        std::vector<WXL_LuaValue> deep;
        for (int i = 0; i < WXL_LUA_VALUES_MAX_DEPTH; ++i)
        {
            deep.push_back(T(1));
            deep.push_back(N(1));
        }
        deep.push_back(N(7));
        CHECK(g_protects == 0 && fl::g.stack.size() == 1 && fl::g.allocations == 0);
        CHECK(api->PushValue(L, deep.data(), static_cast<uint32_t>(deep.size())) == WXL_OK && fl::g.stack.size() == 2);
        fl::g.stack.pop_back();
        deep.insert(deep.begin(), { T(1), N(1) });
        g_protects = 0;
        CHECK(api->PushValue(L, deep.data(), static_cast<uint32_t>(deep.size())) == WXL_E_INVALID_ARGUMENT && g_protects == 0);
    }

    // Scalars, and nested tables with a pair left out for its nil value.
    const WXL_LuaValue list[] = {
        T(6), N(1), S("one", 3), N(2), T(2), S(text, 3), B(true), N(1.5), Nil(), S("gone", 4), Nil(), B(false), N(0),
        S("t", 1), T(1), N(1), N(2), N(3), T(0),
    };
    const uint32_t listCount = sizeof list / sizeof list[0];
    g_tainted                = "AnAddon";
    CHECK(api->IsSecure(L) == 0);
    CHECK(api->PushValue(L, list, listCount) == WXL_OK && fl::g.stack.size() == 2);
    CHECK(fl::Print(fl::g.stack[1]) ==
          std::string("{1.0@AnAddon='one'@AnAddon,2.0@AnAddon={'k") + '\0' +
              "y'@AnAddon=true@AnAddon,}@AnAddon,false@AnAddon=0.0@AnAddon,'t'@AnAddon={1.0@AnAddon=2.0@AnAddon,}@AnAddon,"
              "3.0@AnAddon={}@AnAddon,}@AnAddon");
    g_tainted = nullptr;
    CHECK(api->IsSecure(L) == 1);
    // What was pushed reads back as the list given, the pairs left out apart.
    CHECK(api->ReadValue(L, -1, 0, 0, &out, &n) == WXL_OK &&
          Line(out, n) == "t5 10 'one' 20 t1 '" + std::string(text, 3) + "' true 30 t0 false 0 't' t1 10 20 ");
    fl::g.stack.pop_back();
    const WXL_LuaValue scalars[] = { Nil(), B(true), N(-2.5), S("", 0), T(0) };
    for (const WXL_LuaValue& v : scalars) CHECK(api->PushValue(L, &v, 1) == WXL_OK);
    CHECK(fl::g.stack.size() == 6 && fl::Print(fl::g.stack[1]) == "nil" && fl::Print(fl::g.stack[3]) == "-2.5" &&
          fl::Print(fl::g.stack[4]) == "''" && fl::Print(fl::g.stack[5]) == "{}");
    fl::g.stack.resize(1);

    // An error at each allocation of the push in turn: nothing pushed, the stack as found; then it goes through.
    fl::g.allocations = 0;
    CHECK(api->PushValue(L, list, listCount) == WXL_OK);
    const long allocations = fl::g.allocations;
    fl::g.stack.resize(1);
    CHECK(allocations >= 10);
    for (long at = 1; at <= allocations; ++at)
    {
        fl::g.allocations = 0;
        fl::g.failAt      = at;
        CHECK(api->PushValue(L, list, listCount) == WXL_E_INVALID_ARGUMENT);
        CHECK(fl::g.stack.size() == 1 && fl::g.base == 0);
    }
    fl::g.failAt = 0;
    // No room on the stack, at the first table and at a nested one.
    fl::g.room = 0;
    CHECK(api->PushValue(L, list, listCount) == WXL_E_INVALID_ARGUMENT && fl::g.stack.size() == 1);
    fl::g.room = 1;
    CHECK(api->PushValue(L, list, listCount) == WXL_OK && fl::g.stack.size() == 2);
    fl::g.stack.resize(1);

    // --- a push entered again from inside itself: the list a read handed out is pushed, and at its second
    // allocation a finalizer reads another value of the same shape, pushes it, and pushes a list of its own. The
    // push around it goes on with its own list and its own pairs in order. ---
    {
        fl::Value in = fl::NewTable(), value = fl::NewTable(), otherIn = fl::NewTable();
        fl::Set(in, fl::Number(1), fl::Number(1));
        fl::Set(in, fl::Number(2), fl::Number(2));
        fl::Set(value, fl::Number(1), fl::String("a"));
        fl::Set(value, fl::Number(2), fl::String("b"));
        fl::Set(value, fl::Number(3), in);
        g_other = fl::NewTable();
        fl::Set(otherIn, fl::Number(1), fl::Number(7));
        fl::Set(otherIn, fl::Number(2), fl::Number(8));
        fl::Set(g_other, fl::Number(1), fl::String("x"));
        fl::Set(g_other, fl::Number(2), fl::String("y"));
        fl::Set(g_other, fl::Number(3), otherIn);
        fl::g.stack = { value };
        CHECK(api->ReadValue(L, 1, 0, 0, &out, &n) == WXL_OK && Line(out, n) == "t3 10 'a' 20 'b' 30 t2 10 10 20 20 ");
        fl::g.hints.clear();
        g_finalizer       = 0;
        fl::g.allocations = 0;
        // Armed by the first allocation, it runs at the second: inside the push, after its first table.
        fl::g.onAllocate = [] {
            if (g_finalizer == 0 && fl::g.allocations == 1) { g_finalizer = 1; return; }
            Finalizer();
        };
        CHECK(api->PushValue(L, out, n) == WXL_OK && g_finalizer == 2);
        fl::g.onAllocate = nullptr;
        CHECK(g_nestedRead && g_nestedPush && g_nestedOwn);
        CHECK(fl::g.stack.size() == 2 && fl::Print(fl::g.stack[1]) == fl::Print(value));
        // The sizes asked for the two tables of the push around: 3 pairs in order, then 2.
        CHECK(fl::g.hints.size() == 6 && fl::g.hints.front() == std::make_pair(3, 0) && fl::g.hints.back() == std::make_pair(2, 0));
        // A push made after it has its storage as before.
        fl::g.hints.clear();
        CHECK(api->PushValue(L, list, listCount) == WXL_OK && fl::g.hints.size() == 4 && fl::g.hints[0] == std::make_pair(2, 4));
        fl::g.stack = { fl::Number(99) };
        g_other     = fl::Nil();
    }

    // --- who may call ------------------------------------------------------------------------------
    const owners::Id ext = owners::Add("lua-values-check");
    int read = -1, push = -1, secure = -1;
    owners::Run(ext, "call", [&] {
        read   = api->ReadValue(L, 1, 0, 0, &out, &n);
        push   = api->PushValue(L, list, listCount);
        secure = api->IsSecure(L);
    });
    CHECK(read == WXL_OK && push == WXL_OK && secure == 1 && fl::g.stack.size() == 2);
    fl::g.stack.resize(1);
    owners::Disable(ext, "the check");
    owners::Run(ext, "call", [&] {
        read   = api->ReadValue(L, 1, 0, 0, &out, &n);
        push   = api->PushValue(L, list, listCount);
        secure = api->IsSecure(L);
    });
    CHECK(read == WXL_E_DENIED && push == WXL_E_DENIED && secure == 0 && fl::g.stack.size() == 1);

    // The main thread is the one the interface's first load ran on.
    iface::Load(WXL_INTERFACE_GLUE, WXL_INTERFACE_BEFORE_LOAD, "GlueXML.toc", nullptr);
    OffThread    off;
    const HANDLE thread = CreateThread(nullptr, 0, &CallOffThread, &off, 0, nullptr);
    CHECK(thread && WaitForSingleObject(thread, 10000) == WAIT_OBJECT_0);
    if (thread) CloseHandle(thread);
    CHECK(off.read == WXL_E_DENIED && off.push == WXL_E_DENIED && off.secure == 0 && fl::g.stack.size() == 1);
    CHECK(api->ReadValue(L, 1, 0, 0, &out, &n) == WXL_OK);

    std::printf("%d failure(s)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
