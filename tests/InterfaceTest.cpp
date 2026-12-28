// SPDX-License-Identifier: GPL-3.0-or-later
// wxl-interface-test.exe: the interface service's registry over a fake host. Events declared, joined and found, the
// names appended to a table, who may raise, the order around a load, what a disabled extension gives back, a call
// from another thread.

#include "runtime/Owners.hpp"
#include "runtime/script/Interface.hpp"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace
{
    int g_failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); ++g_failures; } } while (0)

    namespace iface  = wxl::runtime::iface;
    namespace owners = wxl::runtime::owners;

    // --- the fake host: the interface in place is a table of names -------------------------------
    std::vector<const char*> g_inPlace;
    int                      g_searches = 0; ///< IndexOf calls the hint did not answer
    std::string              g_order;        ///< what ran, in order
    int                      g_ownScopes = 0;
    bool                     g_inOwnScope = false;

    struct Raised
    {
        uint32_t          index;
        std::string       name;
        owners::Id        owner;
        WXL_PushArguments push;
        void*             user;
    };
    std::vector<Raised> g_raised;

    int32_t HostIndexOf(const char* name, int32_t hint)
    {
        const auto count = static_cast<int32_t>(g_inPlace.size());
        if (hint >= 0 && hint < count && g_inPlace[hint] && _stricmp(g_inPlace[hint], name) == 0) return hint;
        ++g_searches;
        for (int32_t i = 0; i < count; ++i)
            if (g_inPlace[i] && _stricmp(g_inPlace[i], name) == 0) return i;
        return -1;
    }

    int HostRaise(uint32_t index, const char* name, owners::Id owner, WXL_PushArguments push, void* user)
    {
        g_raised.push_back(Raised{ index, name, owner, push, user });
        return WXL_OK;
    }

    void HostExecute(const char* name, const char* source)
    {
        g_order += "[";
        g_order += name;
        g_order += "=";
        g_order += source;
        g_order += "]";
    }

    void HostAsOwn(void (*fn)(void*), void* context)
    {
        ++g_ownScopes;
        g_inOwnScope = true;
        fn(context);
        g_inOwnScope = false;
    }

    const iface::Host g_host = { &HostIndexOf, &HostRaise, &HostExecute, &HostAsOwn };

    /// The client creates its events from the table it is given.
    void Create(const char** names, uint32_t count) { g_inPlace.assign(names, names + count); }

    const WXL_InterfaceApi* Api() { return iface::Api(); }

    WXL_InterfaceEvent Declare(const char* name, uint32_t where)
    {
        WXL_InterfaceEvent event = 0;
        CHECK(Api()->AddEvent(name, where, &event) == WXL_OK);
        CHECK(event != 0);
        return event;
    }

    int __cdecl PushNothing(void*, void*) { return 0; }

    // --- load handlers ---------------------------------------------------------------------------
    struct Seen
    {
        uint32_t    structSize, where, when;
        std::string toc;
        bool        hasAddon;
        std::string addon;
        bool        own;
    };
    std::vector<Seen> g_seen;

    void __cdecl Handler(void* user, const WXL_InterfaceLoad* load)
    {
        g_order += static_cast<const char*>(user);
        g_seen.push_back(Seen{ load->structSize, load->where, load->when, load->toc ? load->toc : "", load->addon != nullptr,
                               load->addon ? load->addon : "", g_inOwnScope });
    }
    void __cdecl Faults(void* user, const WXL_InterfaceLoad*)
    {
        g_order += static_cast<const char*>(user);
        *static_cast<volatile int*>(nullptr) = 1;
    }
    void __cdecl RegistersMore(void* user, const WXL_InterfaceLoad*)
    {
        g_order += static_cast<const char*>(user);
        static bool done = false;
        if (done) return;
        done = true;
        CHECK(Api()->OnLoad(WXL_INTERFACE_GAME, &Handler, const_cast<char*>("late")) == WXL_OK);
        CHECK(Api()->AddScript("late", "L", WXL_INTERFACE_GAME, WXL_INTERFACE_BEFORE_LOAD | WXL_INTERFACE_AFTER_LOAD) == WXL_OK);
    }

    void Fresh()
    {
        iface::Forget();
        iface::Bind(&g_host);
        g_inPlace.clear();
        g_raised.clear();
        g_order.clear();
        g_seen.clear();
        g_searches  = 0;
        g_ownScopes = 0;
    }

    void CheckArguments()
    {
        Fresh();
        WXL_InterfaceEvent event = 7;
        const std::string longest(WXL_INTERFACE_MAX_EVENT_NAME, 'A');
        const std::string tooLong(WXL_INTERFACE_MAX_EVENT_NAME + 1, 'A');
        CHECK(Api()->structSize == offsetof(WXL_InterfaceApi, LoadFiles) && !Api()->LoadFiles && !Api()->OnClose && Api()->apiVersion == WXL_INTERFACE_API_VERSION);
        CHECK(Api()->AddEvent(nullptr, WXL_INTERFACE_GAME, &event) == WXL_E_INVALID_ARGUMENT && event == 0);
        CHECK(Api()->AddEvent("", WXL_INTERFACE_GAME, &event) == WXL_E_INVALID_ARGUMENT);
        CHECK(Api()->AddEvent(tooLong.c_str(), WXL_INTERFACE_GAME, &event) == WXL_E_INVALID_ARGUMENT);
        CHECK(Api()->AddEvent("CHECK_A", 0, &event) == WXL_E_INVALID_ARGUMENT);
        CHECK(Api()->AddEvent("CHECK_A", WXL_INTERFACE_ADDON, &event) == WXL_E_INVALID_ARGUMENT);
        CHECK(Api()->AddEvent("CHECK_A", WXL_INTERFACE_GAME | WXL_INTERFACE_ADDON, &event) == WXL_E_INVALID_ARGUMENT);
        CHECK(Api()->AddEvent("CHECK_A", 8, &event) == WXL_E_INVALID_ARGUMENT);
        CHECK(Api()->AddEvent("CHECK_A", WXL_INTERFACE_GAME, nullptr) == WXL_E_INVALID_ARGUMENT);
        CHECK(iface::Declared(WXL_INTERFACE_GAME | WXL_INTERFACE_GLUE) == 0);
        CHECK(Api()->AddEvent(longest.c_str(), WXL_INTERFACE_GAME, &event) == WXL_OK && event == 1);

        CHECK(Api()->AddScript(nullptr, "x", WXL_INTERFACE_GAME, WXL_INTERFACE_AFTER_LOAD) == WXL_E_INVALID_ARGUMENT);
        CHECK(Api()->AddScript("n", nullptr, WXL_INTERFACE_GAME, WXL_INTERFACE_AFTER_LOAD) == WXL_E_INVALID_ARGUMENT);
        CHECK(Api()->AddScript("n", "x", 0, WXL_INTERFACE_AFTER_LOAD) == WXL_E_INVALID_ARGUMENT);
        CHECK(Api()->AddScript("n", "x", 8, WXL_INTERFACE_AFTER_LOAD) == WXL_E_INVALID_ARGUMENT);
        CHECK(Api()->AddScript("n", "x", WXL_INTERFACE_GAME, 0) == WXL_E_INVALID_ARGUMENT);
        CHECK(Api()->AddScript("n", "x", WXL_INTERFACE_GAME, 4) == WXL_E_INVALID_ARGUMENT);
        CHECK(Api()->OnLoad(WXL_INTERFACE_GAME, nullptr, nullptr) == WXL_E_INVALID_ARGUMENT);
        CHECK(Api()->OnLoad(0, &Handler, nullptr) == WXL_E_INVALID_ARGUMENT);
        CHECK(Api()->OnLoad(16, &Handler, nullptr) == WXL_E_INVALID_ARGUMENT);

        CHECK(Api()->EventReady(0) == 0 && Api()->EventReady(99) == 0);
        CHECK(Api()->Signal(0, &PushNothing, nullptr) == WXL_E_INVALID_ARGUMENT);
        CHECK(Api()->Signal(99, &PushNothing, nullptr) == WXL_E_INVALID_ARGUMENT);
        CHECK(g_raised.empty());
    }

    void CheckEventsAndTables()
    {
        Fresh();
        const char* glue[] = { "SET_GLUE_SCREEN", "START_GLUE_MUSIC", nullptr, "DISCONNECTED_FROM_SERVER" };
        const char* game[] = { "UNIT_PET", "PLAYER_LOGIN", nullptr, "Chat_Msg_Say", "PLAYER_LOGOUT" };
        const uint32_t glueCount = 4, gameCount = 5;

        // Nothing declared: the table goes to the client as it came.
        const char** names = glue;
        uint32_t     count = glueCount;
        CHECK(!iface::Extend(names, count, WXL_INTERFACE_GLUE) && names == glue && count == glueCount);

        const WXL_InterfaceEvent game1 = Declare("CHECK_GAME", WXL_INTERFACE_GAME);
        const WXL_InterfaceEvent both  = Declare("CHECK_BOTH", WXL_INTERFACE_GLUE | WXL_INTERFACE_GAME);
        const WXL_InterfaceEvent known = Declare("chat_msg_say", WXL_INTERFACE_GAME); // the client's own, another case
        const WXL_InterfaceEvent join  = Declare("CHECK_JOINED", WXL_INTERFACE_GLUE);
        CHECK(game1 == 1 && both == 2 && known == 3 && join == 4);
        // The same name again, in any case: the same number, the interfaces joined.
        CHECK(Declare("check_game", WXL_INTERFACE_GAME) == game1);
        CHECK(Declare("Check_Joined", WXL_INTERFACE_GAME) == join);
        CHECK(iface::Declared(WXL_INTERFACE_GLUE) == 2 && iface::Declared(WXL_INTERFACE_GAME) == 4);

        // No interface yet: nothing is ready, nothing raised, `push` not called.
        CHECK(!Api()->EventReady(game1) && !Api()->EventReady(known));
        CHECK(Api()->Signal(game1, &PushNothing, nullptr) == WXL_E_NOT_FOUND && g_raised.empty());

        // The glue table: its own names where they were, then the two declared for it, in declaration order.
        names = glue;
        count = glueCount;
        CHECK(iface::Extend(names, count, WXL_INTERFACE_GLUE) && names != glue && count == glueCount + 2);
        for (uint32_t i = 0; i < glueCount; ++i) CHECK(names[i] == glue[i]);
        CHECK(std::strcmp(names[4], "CHECK_BOTH") == 0 && std::strcmp(names[5], "CHECK_JOINED") == 0);
        const char* const bothName = names[4];
        Create(names, count);
        CHECK(Api()->EventReady(both) && Api()->EventReady(join) && !Api()->EventReady(game1) && !Api()->EventReady(known));
        CHECK(Api()->Signal(game1, &PushNothing, nullptr) == WXL_E_NOT_FOUND && g_raised.empty());
        int user = 0;
        CHECK(Api()->Signal(both, &PushNothing, &user) == WXL_OK);
        CHECK(g_raised.size() == 1 && g_raised[0].index == 4 && g_raised[0].name == "CHECK_BOTH" &&
              g_raised[0].owner == owners::kCore && g_raised[0].push == &PushNothing && g_raised[0].user == &user);

        // The game table, to which another party appended before: its name stays where it put it, the client's
        // own name is not added again, and the name given is the same pointer as before (the client keeps it).
        std::vector<const char*> theirs(game, game + gameCount);
        theirs.push_back("ANOTHER_PARTY");
        names = theirs.data();
        count = static_cast<uint32_t>(theirs.size());
        CHECK(iface::Extend(names, count, WXL_INTERFACE_GAME) && count == gameCount + 1 + 3);
        for (uint32_t i = 0; i < gameCount + 1; ++i) CHECK(names[i] == theirs[i]);
        CHECK(std::strcmp(names[6], "CHECK_GAME") == 0 && names[7] == bothName && std::strcmp(names[8], "CHECK_JOINED") == 0);

        // Another party appending after: it is given the copy, and gives its own to the client.
        std::vector<const char*> after(names, names + count);
        after.push_back("A_LATER_PARTY");
        Create(after.data(), static_cast<uint32_t>(after.size()));
        g_raised.clear();
        CHECK(Api()->EventReady(game1) && Api()->EventReady(both) && Api()->EventReady(known) && Api()->EventReady(join));
        CHECK(Api()->Signal(game1, nullptr, nullptr) == WXL_OK && Api()->Signal(known, nullptr, nullptr) == WXL_OK &&
              Api()->Signal(both, nullptr, nullptr) == WXL_OK);
        CHECK(g_raised.size() == 3 && g_raised[0].index == 6 && g_raised[1].index == 3 && g_raised[2].index == 7);
        CHECK(g_raised[1].name == "chat_msg_say");

        // An index found once is asked again without a search, and searched again when the table changed.
        g_searches = 0;
        CHECK(Api()->Signal(game1, nullptr, nullptr) == WXL_OK && Api()->EventReady(game1) && g_searches == 0);
        // A reload in which a party that appends before is there no more: every index moved.
        names = game;
        count = gameCount;
        CHECK(iface::Extend(names, count, WXL_INTERFACE_GAME) && count == gameCount + 3);
        Create(names, count);
        g_raised.clear();
        CHECK(Api()->Signal(game1, nullptr, nullptr) == WXL_OK && Api()->Signal(join, nullptr, nullptr) == WXL_OK);
        CHECK(g_raised.size() == 2 && g_raised[0].index == 5 && g_raised[1].index == 7 && g_searches == 2);
        // Handed its own copy back (a chain called twice): the same names, none added twice.
        const uint32_t before = count;
        CHECK(!iface::Extend(names, count, WXL_INTERFACE_GAME) && count == before);
        // The table emptied (the script context destroyed): nothing is ready.
        g_inPlace.clear();
        CHECK(!Api()->EventReady(game1) && Api()->Signal(game1, nullptr, nullptr) == WXL_E_NOT_FOUND);

        // No room: what does not fit is left out, the table never grows past its room.
        names = glue;
        count = glueCount;
        CHECK(iface::Extend(names, count, WXL_INTERFACE_GLUE, 1) && count == glueCount + 1 &&
              std::strcmp(names[4], "CHECK_BOTH") == 0);
        names = glue;
        count = glueCount;
        CHECK(!iface::Extend(names, count, WXL_INTERFACE_GLUE, 0) && names == glue && count == glueCount);
    }

    void CheckOwners()
    {
        Fresh();
        const owners::Id a = owners::Add("declares");
        const owners::Id b = owners::Add("declares-too");
        const owners::Id c = owners::Add("stranger");
        WXL_InterfaceEvent mine = 0, shared = 0, sharedAgain = 0;
        owners::Run(a, "declare", [&] {
            mine   = Declare("CHECK_MINE", WXL_INTERFACE_GAME);
            shared = Declare("CHECK_SHARED", WXL_INTERFACE_GAME);
        });
        owners::Run(b, "declare", [&] { sharedAgain = Declare("CHECK_SHARED", WXL_INTERFACE_GAME); });
        CHECK(shared == sharedAgain && mine != shared);
        const char*  game[] = { "UNIT_PET" };
        const char** names  = game;
        uint32_t     count  = 1;
        CHECK(iface::Extend(names, count, WXL_INTERFACE_GAME) && count == 3);
        Create(names, count);

        // Raised by one that declared it, as its code; by the core's own stack, as its first declarer's; never
        // by one that did not declare it.
        int answer = -1;
        owners::Run(a, "signal", [&] { answer = Api()->Signal(mine, &PushNothing, nullptr); });
        CHECK(answer == WXL_OK && g_raised.size() == 1 && g_raised[0].owner == a);
        owners::Run(b, "signal", [&] { answer = Api()->Signal(shared, &PushNothing, nullptr); });
        CHECK(answer == WXL_OK && g_raised.size() == 2 && g_raised[1].owner == b);
        CHECK(Api()->Signal(shared, &PushNothing, nullptr) == WXL_OK && g_raised.size() == 3 && g_raised[2].owner == a);
        owners::Run(c, "signal", [&] { answer = Api()->Signal(mine, &PushNothing, nullptr); });
        CHECK(answer == WXL_E_INVALID_ARGUMENT && g_raised.size() == 3);
        owners::Run(b, "signal", [&] { answer = Api()->Signal(mine, &PushNothing, nullptr); });
        CHECK(answer == WXL_E_INVALID_ARGUMENT && g_raised.size() == 3);

        // Disabled: its events stay in the tables and ready, and are no longer raised for it; the one another
        // extension declared too still is, for that one.
        owners::Disable(a, "the check");
        names = game;
        count = 1;
        CHECK(iface::Extend(names, count, WXL_INTERFACE_GAME) && count == 3);
        CHECK(Api()->EventReady(mine) && Api()->EventReady(shared));
        CHECK(Api()->Signal(mine, &PushNothing, nullptr) == WXL_E_DENIED && g_raised.size() == 3);
        CHECK(Api()->Signal(shared, &PushNothing, nullptr) == WXL_OK && g_raised.size() == 4 && g_raised[3].owner == b);
        // A disabled extension raises nothing, whatever the event, and declares nothing more.
        WXL_InterfaceEvent late = 0;
        int                declared = -1, scripted = -1, handled = -1, signalled = -1, none = -1;
        owners::Run(a, "declare", [&] {
            signalled = Api()->Signal(shared, &PushNothing, nullptr);
            none      = Api()->Signal(9999, &PushNothing, nullptr);
            declared = Api()->AddEvent("CHECK_LATE", WXL_INTERFACE_GAME, &late);
            scripted = Api()->AddScript("n", "x", WXL_INTERFACE_GAME, WXL_INTERFACE_AFTER_LOAD);
            handled  = Api()->OnLoad(WXL_INTERFACE_GAME, &Handler, nullptr);
        });
        CHECK(declared == WXL_E_DENIED && late == 0 && scripted == WXL_E_DENIED && handled == WXL_E_DENIED);
        CHECK(signalled == WXL_E_DENIED && none == WXL_E_DENIED && g_raised.size() == 4);
        // An event nobody declared, and one a running extension did not declare, are still a wrong argument.
        CHECK(Api()->Signal(9999, &PushNothing, nullptr) == WXL_E_INVALID_ARGUMENT);
        owners::Run(c, "signal", [&] { answer = Api()->Signal(mine, &PushNothing, nullptr); });
        CHECK(answer == WXL_E_INVALID_ARGUMENT);
    }

    void CheckLoads()
    {
        Fresh();
        const owners::Id first  = owners::Add("first");
        const owners::Id faulty = owners::Add("faulty");
        const auto text = [](const char* s) { return const_cast<char*>(s); };

        // Nothing declared: a load runs nothing.
        iface::Load(WXL_INTERFACE_GAME, WXL_INTERFACE_BEFORE_LOAD, "Interface\\FrameXML\\FrameXML.toc", nullptr);
        CHECK(g_order.empty() && g_ownScopes == 0);

        owners::Run(first, "register", [&] {
            CHECK(Api()->AddScript("s1", "after", WXL_INTERFACE_GAME, WXL_INTERFACE_AFTER_LOAD) == WXL_OK);
            CHECK(Api()->OnLoad(WXL_INTERFACE_GAME | WXL_INTERFACE_GLUE, &Handler, text("h1 ")) == WXL_OK);
            CHECK(Api()->AddScript("s2", "before", WXL_INTERFACE_GAME, WXL_INTERFACE_BEFORE_LOAD) == WXL_OK);
        });
        CHECK(Api()->OnLoad(WXL_INTERFACE_ADDON, &Handler, text("h2 ")) == WXL_OK);
        CHECK(Api()->AddScript("s3", "both", WXL_INTERFACE_GAME | WXL_INTERFACE_ADDON,
                               WXL_INTERFACE_BEFORE_LOAD | WXL_INTERFACE_AFTER_LOAD) == WXL_OK);
        CHECK(Api()->OnLoad(WXL_INTERFACE_GAME, &Handler, text("h3 ")) == WXL_OK);

        // The handlers of the interface in registration order, then the scripts of the moment in theirs.
        iface::Load(WXL_INTERFACE_GAME, WXL_INTERFACE_BEFORE_LOAD, "Interface\\FrameXML\\FrameXML.toc", nullptr);
        CHECK(g_order == "h1 h3 [s2=before][s3=both]");
        CHECK(g_seen.size() == 2 && g_seen[0].structSize == sizeof(WXL_InterfaceLoad) &&
              g_seen[0].where == WXL_INTERFACE_GAME && g_seen[0].when == WXL_INTERFACE_BEFORE_LOAD &&
              g_seen[0].toc == "Interface\\FrameXML\\FrameXML.toc" && !g_seen[0].hasAddon);
        // Each handler in a scope of its own, with the client's taint set aside.
        CHECK(g_ownScopes == 2 && g_seen[0].own && g_seen[1].own);
        g_order.clear();
        g_seen.clear();
        iface::Load(WXL_INTERFACE_GAME, WXL_INTERFACE_AFTER_LOAD, "Interface\\FrameXML\\FrameXML.toc", nullptr);
        CHECK(g_order == "h1 h3 [s1=after][s3=both]" && g_seen[1].when == WXL_INTERFACE_AFTER_LOAD);
        g_order.clear();
        g_seen.clear();
        iface::Load(WXL_INTERFACE_GLUE, WXL_INTERFACE_BEFORE_LOAD, "Interface\\GlueXML\\GlueXML.toc", "ignored");
        CHECK(g_order == "h1 " && g_seen.size() == 1 && g_seen[0].where == WXL_INTERFACE_GLUE && !g_seen[0].hasAddon);
        g_order.clear();
        g_seen.clear();
        iface::Load(WXL_INTERFACE_ADDON, WXL_INTERFACE_AFTER_LOAD, "Interface\\AddOns\\AnAddOn\\AnAddOn.toc", "AnAddOn");
        CHECK(g_order == "h2 [s3=both]" && g_seen.size() == 1 && g_seen[0].where == WXL_INTERFACE_ADDON &&
              g_seen[0].hasAddon && g_seen[0].addon == "AnAddOn");

        // A handler that faults: its extension is disabled, its scripts and handlers are taken back at once, the
        // walk goes on with the others, and the next load has none of its own.
        owners::Run(faulty, "register", [&] {
            CHECK(Api()->OnLoad(WXL_INTERFACE_GAME, &Faults, text("f1 ")) == WXL_OK);
            CHECK(Api()->OnLoad(WXL_INTERFACE_GAME, &Handler, text("f2 ")) == WXL_OK);
            CHECK(Api()->AddScript("fs", "faulty", WXL_INTERFACE_GAME, WXL_INTERFACE_BEFORE_LOAD) == WXL_OK);
        });
        CHECK(Api()->OnLoad(WXL_INTERFACE_GAME, &Handler, text("h4 ")) == WXL_OK);
        g_order.clear();
        iface::Load(WXL_INTERFACE_GAME, WXL_INTERFACE_BEFORE_LOAD, "t", nullptr);
        CHECK(g_order == "h1 h3 f1 h4 [s2=before][s3=both]");
        CHECK(!owners::Running(faulty) && owners::Running(first) && owners::Current() == owners::kCore);
        g_order.clear();
        iface::Load(WXL_INTERFACE_GAME, WXL_INTERFACE_BEFORE_LOAD, "t", nullptr);
        CHECK(g_order == "h1 h3 h4 [s2=before][s3=both]");

        // Disabled from outside: the same.
        owners::Disable(first, "the check");
        g_order.clear();
        iface::Load(WXL_INTERFACE_GAME, WXL_INTERFACE_AFTER_LOAD, "t", nullptr);
        CHECK(g_order == "h3 h4 [s3=both]");

        // A handler that registers during the walk: what it adds starts at the next walk.
        CHECK(Api()->OnLoad(WXL_INTERFACE_GAME, &RegistersMore, text("more ")) == WXL_OK);
        g_order.clear();
        iface::Load(WXL_INTERFACE_GAME, WXL_INTERFACE_BEFORE_LOAD, "t", nullptr);
        CHECK(g_order == "h3 h4 more [s3=both]");
        g_order.clear();
        iface::Load(WXL_INTERFACE_GAME, WXL_INTERFACE_AFTER_LOAD, "t", nullptr);
        CHECK(g_order == "h3 h4 more late[s3=both][late=L]");

        // Without a host the handlers still run, the scripts cannot.
        iface::Bind(nullptr);
        g_order.clear();
        iface::Load(WXL_INTERFACE_GAME, WXL_INTERFACE_AFTER_LOAD, "t", nullptr);
        CHECK(g_order == "h3 h4 more late");
    }

    struct OffThread
    {
        WXL_InterfaceEvent event;
        int                declared, ready, signalled, scripted, handled;
    };
    DWORD WINAPI CallOffThread(void* context)
    {
        auto* off = static_cast<OffThread*>(context);
        WXL_InterfaceEvent event = 0;
        off->declared  = Api()->AddEvent("CHECK_OFF_THREAD", WXL_INTERFACE_GAME, &event);
        off->ready     = Api()->EventReady(off->event);
        off->signalled = Api()->Signal(off->event, &PushNothing, nullptr);
        off->scripted  = Api()->AddScript("n", "x", WXL_INTERFACE_GAME, WXL_INTERFACE_AFTER_LOAD);
        off->handled   = Api()->OnLoad(WXL_INTERFACE_GAME, &Handler, nullptr);
        return 0;
    }

    void CheckThreads()
    {
        Fresh();
        const WXL_InterfaceEvent event = Declare("CHECK_THREAD", WXL_INTERFACE_GAME);
        const char*  game[] = { "UNIT_PET" };
        const char** names  = game;
        uint32_t     count  = 1;
        CHECK(iface::Extend(names, count, WXL_INTERFACE_GAME)); // the main thread is known from here on
        Create(names, count);
        OffThread off{ event, -1, -1, -1, -1, -1 };
        const HANDLE thread = CreateThread(nullptr, 0, &CallOffThread, &off, 0, nullptr);
        CHECK(thread != nullptr);
        CHECK(WaitForSingleObject(thread, 10000) == WAIT_OBJECT_0);
        CloseHandle(thread);
        CHECK(off.declared == WXL_E_DENIED && off.ready == 0 && off.signalled == WXL_E_DENIED &&
              off.scripted == WXL_E_DENIED && off.handled == WXL_E_DENIED);
        CHECK(g_raised.empty() && iface::Declared(WXL_INTERFACE_GAME) == 1);
        CHECK(Api()->EventReady(event) && Api()->Signal(event, &PushNothing, nullptr) == WXL_OK && g_raised.size() == 1);
    }
}

int main()
{
    CheckArguments();
    CheckEventsAndTables();
    CheckOwners();
    CheckLoads();
    CheckThreads();
    std::printf("%d failure(s)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
