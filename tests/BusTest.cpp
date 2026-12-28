// SPDX-License-Identifier: GPL-3.0-or-later
// wxl-bus-test.exe: order, connections made or ended mid-walk, releases, subjects, answers, owners.

#include "common/Standing.hpp"
#include "engine/events/Event.hpp"
#include "runtime/Owners.hpp"

#include <windows.h>

#include <csetjmp>
#include <cstdio>
#include <string>

namespace
{
    int g_failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); ++g_failures; } } while (0)

    namespace ev     = wxl::events;
    namespace owners = wxl::runtime::owners;

    std::string g_order;
    int         g_releases = 0;
    WXL_Connection g_self{};

    void __cdecl Mark(void* user, const void*) { g_order += static_cast<const char*>(user); }
    void __cdecl Release(void*) { ++g_releases; }
    void __cdecl EndSelf(void*, const void*)
    {
        g_order += "S";
        CHECK(ev::Disconnect(g_self) == WXL_OK);
        CHECK(g_releases == 1); // not during the walk
    }
    void __cdecl ConnectMore(void*, const void*)
    {
        WXL_Connection id{};
        ev::Connect(ev::Event::OnUpdate, WXL_Handle{}, WXL_PRIORITY_FIRST, &Mark, const_cast<char*>("n"), nullptr, &id);
    }
    void __cdecl Yes(void*, const void* args) { *static_cast<const ev::InputArgs*>(args)->handled = true; }
    void __cdecl YesThenFault(void*, const void* args)
    {
        *static_cast<const ev::InputArgs*>(args)->handled = true;
        *static_cast<volatile int*>(nullptr) = 1;
    }

    // A script error jumps over what stands between it and the call that takes it: a walk, a call of an owner, a Hold.
    jmp_buf g_taken;
    void __cdecl Raise(void*, const void*) { longjmp(g_taken, 1); }
    /// False when `fn` was left by Raise.
    bool Returned(void (*fn)())
    {
        if (setjmp(g_taken)) return false;
        fn();
        return true;
    }

    /// Runs `fn` further in than a buffer nobody wrote: what lay on the stack before may still be read there.
    volatile char* g_room = nullptr;
    template <size_t N>
    WXL_NOINLINE void Covers(void (*fn)())
    {
        char room[N];
        g_room = room;
        __asm__ volatile("" : : "r"(room) : "memory");
        fn();
        __asm__ volatile("" : : "r"(room) : "memory");
    }

    /// Until the stack is used up.
    WXL_NOINLINE int Deep(int depth)
    {
        volatile char pad[4096];
        pad[depth & 4095] = 1;
        return Deep(depth + 1) + pad[(depth + 1) & 4095];
    }

    WXL_Connection Connect(ev::Event e, int32_t priority, ev::Handler fn, const char* tag, WXL_Handle subject = {},
                           WXL_ReleaseFn release = nullptr)
    {
        WXL_Connection id{};
        CHECK(ev::Connect(e, subject, priority, fn, const_cast<char*>(tag), release, &id) == WXL_OK);
        return id;
    }

    void Tick()
    {
        ev::UpdateArgs a{ 0.1f, 0 };
        ev::Emit<ev::Event::OnUpdate>(a);
    }

    // A handler that raises another event inside the walk, and one that connects in that inner walk.
    void __cdecl Nested(void*, const void*)
    {
        g_order += "(";
        const ev::WorldEnterArgs w{};
        ev::Emit<ev::Event::OnWorldEnter>(w);
        g_order += ")";
    }
    void __cdecl ConnectInner(void*, const void*)
    {
        g_order += "i";
        WXL_Connection id{};
        ev::Connect(ev::Event::OnWorldEnter, WXL_Handle{}, WXL_PRIORITY_FIRST, &Mark, const_cast<char*>("j"), nullptr, &id);
    }

    // A release that ends another connection: settled after it, released too.
    WXL_Connection g_other{};
    void __cdecl ReleaseOther(void*)
    {
        ++g_releases;
        CHECK(ev::Disconnect(g_other) == WXL_OK);
    }
}

int main()
{
    // Priority, then connection order.
    const WXL_Connection b = Connect(ev::Event::OnUpdate, 0, &Mark, "b", {}, &Release);
    Connect(ev::Event::OnUpdate, WXL_PRIORITY_LAST, &Mark, "z");
    Connect(ev::Event::OnUpdate, WXL_PRIORITY_FIRST, &Mark, "a");
    Connect(ev::Event::OnUpdate, 0, &Mark, "c");
    Tick();
    CHECK(g_order == "abcz");

    // Ended: not called again, released once, Connected says so.
    CHECK(ev::Connected(b) == WXL_OK);
    CHECK(ev::Disconnect(b) == WXL_OK && g_releases == 1);
    CHECK(ev::Disconnect(b) == WXL_E_EXPIRED && ev::Connected(b) == WXL_E_EXPIRED);
    g_order.clear();
    Tick();
    CHECK(g_order == "acz");

    // Ended inside its own handler: released after the walk. Connected during a walk: from the next.
    g_self = Connect(ev::Event::OnUpdate, 1, &EndSelf, "", {}, &Release);
    Connect(ev::Event::OnUpdate, 2, &ConnectMore, "");
    g_order.clear();
    Tick();
    CHECK(g_order == "acSz" && g_releases == 2);
    g_order.clear();
    Tick();
    CHECK(g_order == "ancz" || (std::printf("order %s\n", g_order.c_str()), false));

    // A subject: only events about it; its connections end when it expires, with their releases.
    const WXL_Handle wolf{ 7, 1 }, boar{ 8, 1 };
    Connect(ev::Event::OnTargetChanged, 0, &Mark, "w", wolf, &Release);
    Connect(ev::Event::OnTargetChanged, 0, &Mark, "*");
    ev::TargetChangedArgs t{ nullptr };
    g_order.clear();
    ev::EmitFor(ev::Event::OnTargetChanged, boar, &t);
    ev::EmitFor(ev::Event::OnTargetChanged, wolf, &t);
    ev::EmitRaw(ev::Event::OnTargetChanged, &t);
    CHECK(g_order == "*w**" || (std::printf("order %s\n", g_order.c_str()), false));
    CHECK(ev::DropSubject(wolf) == 1 && g_releases == 3);
    g_order.clear();
    ev::EmitFor(ev::Event::OnTargetChanged, wolf, &t);
    CHECK(g_order == "*");

    // About an object or not, one order: priority, then connection order, across both.
    {
        const WXL_Handle fox{ 9, 1 };
        Connect(ev::Event::OnObjectDestroy, 5, &Mark, "3", fox);
        Connect(ev::Event::OnObjectDestroy, 0, &Mark, "2");
        Connect(ev::Event::OnObjectDestroy, 0, &Mark, "x", WXL_Handle{ 10, 1 });
        Connect(ev::Event::OnObjectDestroy, -5, &Mark, "1", fox);
        Connect(ev::Event::OnObjectDestroy, 5, &Mark, "4");
        Connect(ev::Event::OnObjectDestroy, 0, &Mark, "b", fox);
        const int m = 0;
        g_order.clear();
        ev::EmitFor(ev::Event::OnObjectDestroy, fox, &m);
        CHECK(g_order == "12b34" || (std::printf("order %s\n", g_order.c_str()), false));
        g_order.clear();
        ev::EmitRaw(ev::Event::OnObjectDestroy, &m);
        CHECK(g_order == "24");
        CHECK(ev::DropSubject(fox) == 3);
        g_order.clear();
        ev::EmitFor(ev::Event::OnObjectDestroy, fox, &m);
        CHECK(g_order == "24");
    }

    // A walk inside a walk: what the inner one connects joins once both have ended.
    {
        Connect(ev::Event::OnSoundPlay, 0, &Nested, "");
        Connect(ev::Event::OnWorldEnter, 0, &ConnectInner, "");
        const int l = 0;
        g_order.clear();
        ev::EmitRaw(ev::Event::OnSoundPlay, &l);
        CHECK(g_order == "(i)" || (std::printf("order %s\n", g_order.c_str()), false));
        g_order.clear();
        ev::EmitRaw(ev::Event::OnSoundPlay, &l);
        CHECK(g_order == "(ji)" || (std::printf("order %s\n", g_order.c_str()), false));
    }

    // A release that ends another connection.
    {
        const int before = g_releases;
        g_other = Connect(ev::Event::OnDoodadSpawn, 0, &Mark, "", {}, &Release);
        const WXL_Connection first = Connect(ev::Event::OnDoodadSpawn, 0, &Mark, "", {}, &ReleaseOther);
        CHECK(ev::Disconnect(first) == WXL_OK && g_releases == before + 2);
        CHECK(ev::Connected(g_other) == WXL_E_EXPIRED && !ev::Any(ev::Event::OnDoodadSpawn));
    }

    // With no connection about an object, an expiry has nothing to drop.
    CHECK(ev::DropSubject(WXL_Handle{ 11, 1 }) == 0);

    // Answers: an extension that wrote and then faulted leaves the answer as it found it.
    const owners::Id ext = owners::Add("faulty");
    owners::Run(ext, "test", [] { Connect(ev::Event::OnInput, WXL_PRIORITY_LAST, &YesThenFault, ""); });
    bool handled = false;
    ev::InputArgs in{ 1, 0, 0, &handled };
    ev::Emit<ev::Event::OnInput>(in);
    CHECK(!handled && !owners::Running(ext));
    Connect(ev::Event::OnInput, 0, &Yes, "");
    ev::Emit<ev::Event::OnInput>(in);
    CHECK(handled);

    // An owner's connections are dropped without their releases.
    const owners::Id other = owners::Add("other");
    owners::Run(other, "test", [] { Connect(ev::Event::OnUpdate, 0, &Mark, "o", {}, &Release); });
    const int releases = g_releases;
    CHECK(ev::DropOwner(other) == 1 && g_releases == releases);

    // Left by a jump, a walk is over: what is connected is heard, and what is ended is released at once.
    {
        static const int l    = 0;
        static bool      s_inside = false;
        const auto       jump = [] {
            owners::Run(owners::Add("raising"), "test", [] {
                owners::Hold("while it raises", [] {
                    CHECK(owners::Held() && owners::Current() != owners::kCore);
                    ev::EmitRaw(ev::Event::OnDoodadSpawn, &l);
                });
            });
        };
        const WXL_Connection raising = Connect(ev::Event::OnDoodadSpawn, 0, &Raise, "");
        g_releases                   = 0;
        g_order.clear();
        CHECK(!Returned(jump) && owners::Current() == owners::kCore && !owners::Held() && !owners::RefusedHere("test"));
        const WXL_Connection heard = Connect(ev::Event::OnDoodadSpawn, -1, &Mark, "h", {}, &Release);
        CHECK(!Returned(jump) && g_order == "h");
        CHECK(ev::Disconnect(heard) == WXL_OK && g_releases == 1);
        // One further out goes on: nothing is released inside it, and its owner and its Hold are its own again.
        static WXL_Connection s_ended;
        s_ended = Connect(ev::Event::OnDoodadSpawn, 1, &Mark, "", {}, &Release);
        Connect(ev::Event::OnSoundPlay, 2, [](void*, const void*) {
            s_inside              = true;
            const owners::Id mine = owners::Current();
            owners::Hold("while the outer one runs", [mine] {
                CHECK(!Returned([] { ev::EmitRaw(ev::Event::OnDoodadSpawn, &l); }) && owners::Current() == mine && owners::Held());
            });
            CHECK(ev::Disconnect(s_ended) == WXL_OK && g_releases == 1);
        }, "");
        ev::EmitRaw(ev::Event::OnSoundPlay, &l);
        CHECK(s_inside && g_releases == 2 && !owners::Held());
        CHECK(ev::Disconnect(raising) == WXL_OK && !ev::Any(ev::Event::OnDoodadSpawn));
    }

    // What takes a note back runs once for each call, the innermost first, however it ends.
    {
        static std::string s_over;
        const auto         ends = [](void (*last)()) {
            wxl::stack::Around([last] { wxl::stack::Around(last, [] { s_over += "i"; }); }, [] { s_over += "o"; });
        };
        static void (*s_last)() = nullptr;
        static auto s_ends      = ends;
        ends([] { s_over += "r"; });
        CHECK(s_over == "rio");
        CHECK(!Returned([] { s_ends([] { Raise(nullptr, nullptr); }); }) && s_over == "rioio");
        const owners::Id faults = owners::Add("faulting there");
        CHECK(!owners::Run(faults, "test", [] { s_ends([] { *static_cast<volatile int*>(nullptr) = 1; }); }) && s_over == "rioioio");
        try
        {
            ends([] { throw 1; });
        }
        catch (int)
        {
            s_over += "c";
        }
        CHECK(s_over == "rioioioioc" || (std::printf("over %s\n", s_over.c_str()), false));
        // By a stack overflow, twice as the guard page is back, and by the exception of Microsoft's C++ runtime.
        s_over.clear();
        for (const char* name : { "overflowing", "overflowing again" })
            CHECK(!owners::Run(owners::Add(name), "test", [] { s_ends([] { Deep(0); }); }));
        CHECK(s_over == "ioio");
        CHECK(!owners::Run(owners::Add("throwing"), "test", [] { s_ends([] { RaiseException(0xE06D7363, 0, 0, nullptr); }); }));
        CHECK(s_over == "ioioio" && owners::Current() == owners::kCore);
        // A jump inside one that goes on ends that one alone.
        s_last = [] { CHECK(!Returned([] { s_ends([] { Raise(nullptr, nullptr); }); })); s_over += "l"; };
        s_over.clear();
        ends(s_last);
        CHECK(s_over == "iolio" || (std::printf("over %s\n", s_over.c_str()), false));
    }

    // Nor is a call that was jumped over taken for an open one from a frame that covers its place with memory it has not written yet.
    {
        static const int         l = 0;
        static bool              s_raises = true;
        static WXL_Connection    s_self;
        static wxl::stack::Outermost s_kind;
        CHECK(!Returned([] { s_kind.Around([](bool) { Raise(nullptr, nullptr); }); }) && !s_kind.Stands());
        for (const auto covers : { &Covers<512>, &Covers<1024>, &Covers<4096> }) covers([] { CHECK(!s_kind.Stands()); });
        const auto jump = []
        {
            Covers<512>(
                []
                { owners::Run(owners::Add("covered"), "test", [] { owners::Hold("while it runs", [] { Raise(nullptr, nullptr); }); }); });
        };
        CHECK(!Returned(jump));
        for (const auto covers : { &Covers<1024>, &Covers<2048>, &Covers<4096> })
            covers([] { CHECK(owners::Current() == owners::kCore && !owners::Held()); });
        // The walk is a new one, so what ends in it is not freed under it by a walk inside.
        s_self = Connect(ev::Event::OnDoodadSpawn, 0, [](void*, const void*) {
            if (s_raises) Raise(nullptr, nullptr);
            for (size_t i = 0; i < 2048; ++i) g_room[i] = 0x55;
            CHECK(ev::Disconnect(s_self) == WXL_OK);
            ev::EmitRaw(ev::Event::OnObjectDestroy, &l);
            CHECK(g_releases == 0);
        }, "", {}, &Release);
        g_releases = 0;
        CHECK(!Returned([] { Covers<512>([] { ev::EmitRaw(ev::Event::OnDoodadSpawn, &l); }); }));
        s_raises = false;
        Covers<2048>([] { ev::EmitRaw(ev::Event::OnDoodadSpawn, &l); });
        CHECK(g_releases == 1);
    }

    // A release left by a script error: those behind it are released the next time.
    {
        static WXL_Connection s_one, s_two;
        static const int      l = 0;
        const auto            raises = [](void*) { ++g_releases, Raise(nullptr, nullptr); };
        s_one =
            Connect(ev::Event::OnDoodadSpawn, 0, [](void*, const void*) { ev::Disconnect(s_one), ev::Disconnect(s_two); }, "", {}, raises);
        s_two      = Connect(ev::Event::OnDoodadSpawn, 1, &Mark, "", {}, &Release);
        g_releases = 0;
        CHECK(!Returned([] { ev::EmitRaw(ev::Event::OnDoodadSpawn, &l); }) && g_releases == 1);
        CHECK(!ev::Any(ev::Event::OnDoodadSpawn) && ev::Connected(s_one) == WXL_E_EXPIRED && ev::Connected(s_two) == WXL_E_EXPIRED);
        ev::EmitRaw(ev::Event::OnDoodadSpawn, &l);
        CHECK(g_releases == 2);
    }

    std::printf("%d failure(s)\n", g_failures);
    return g_failures ? 1 : 0;
}
