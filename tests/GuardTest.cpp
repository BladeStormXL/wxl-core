// SPDX-License-Identifier: GPL-3.0-or-later
// wxl-guard-test.exe: a call of an extension that faults: what the host puts back, what the log says, the owner disabled.

#include "common/Log.hpp"
#include "host/SaidOnce.hpp"
#include "runtime/Owners.hpp"

#include <windows.h>

#include <csetjmp>
#include <cstdio>
#include <string>
#include <utility>

namespace
{
    int g_failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); ++g_failures; } } while (0)

    namespace owners = wxl::runtime::owners;
}

int main(int argc, char** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc != 2)
    {
        std::printf("usage: wxl-guard-test <folder for its log>\n");
        return 2;
    }
    const std::string folder = argv[1];
    wxl::log::EnableConsole("core: ");

    // The mark of a host is off in every Call of an extension, and back however it ends; a jump included.
    {
        static std::string  order;
        static jmp_buf      out;
        static uintptr_t    mark = 0;
        const owners::Id    one  = owners::Add("marked");
        owners::SetHostFault([] { return mark != 0; });
        owners::SetHostMark([] { return std::exchange(mark, 0); }, [](uintptr_t before) { order += "back;", mark = before; });
        mark = 5;
        CHECK(owners::Run(one, "a call that returns", [] { order += mark ? "on;" : "off;"; }) && mark == 5 && order == "off;back;");
        CHECK(owners::Call(owners::kCore, "the core's own", [](void*) { order += mark ? "on;" : "off;"; }, nullptr) && order == "off;back;on;");
        order.clear();
        if (!setjmp(out)) owners::Call(one, "a call that is jumped over", [](void*) { longjmp(out, 1); }, nullptr);
        CHECK(mark == 5 && order == "back;" && owners::Running(one));
        CHECK(!owners::Run(one, "a call that faults", [] { *static_cast<volatile int*>(nullptr) = 1; }) && mark == 5 && !owners::Running(one));
        owners::SetHostMark(nullptr, nullptr);
        owners::SetHostFault(nullptr);
    }

    // What a handler asks for in vain is said once for it, whatever it asks and how often, until it has run without that.
    {
        namespace said = wxl::host::said;
        static bool       fails = true;
        static int        lines = 0;
        static int        mine[3]; // the places of three handlers
        static const auto one   = owners::Add("asks in vain");
        const auto        run   = [&](int which) {
            lines = 0;
            owners::Run(one, "a handler", [] {
                for (int i = 0; fails && i < 3; ++i) lines += said::FirstAsked(i == 2 ? "values" : "words") != nullptr;
            }, { &mine[which] });
            return lines;
        };
        CHECK(run(0) == 2 && run(0) == 0 && run(1) == 2 && run(1) == 0 && run(0) == 0);
        fails = false;
        CHECK(run(0) == 0);
        fails = true;
        CHECK(run(0) == 2 && run(1) == 0 && run(2) == 2);
        fails = false;
        for (const int which : { 0, 1, 2 }) run(which);
        CHECK(said::detail::g_failing.empty() && owners::RunningHandler() == owners::Handler{});

        // One that runs inside another is over when it returns, while the other goes on: it fails, runs well, and fails again.
        owners::Run(one, "around", [] {
            const auto again = [](bool failsNow) {
                lines = 0, fails = failsNow;
                owners::Run(one, "a handler", [] { if (fails) lines += said::FirstAsked("words") != nullptr; }, { &mine[0] });
                return lines;
            };
            CHECK(again(true) == 1 && again(false) == 0 && again(true) == 1 && again(true) == 0 && again(false) == 0);
        }, { &mine[1] });
        CHECK(said::detail::g_failing.empty());

        // One that runs inside itself, there straight away or through another, is one run: whichever of the two asks in vain.
        static int  failing = 0; ///< 1 the outer, 2 the inner
        static auto ask     = [](int run) { if (failing == run) lines += said::FirstAsked("words") != nullptr; };
        for (const bool through : { false, true })
        {
            const auto nested = [&](int fails) {
                lines = 0, failing = fails;
                static bool between;
                between = through;
                owners::Run(one, "a handler", [] {
                    static const auto inner = [] { owners::Run(one, "a handler", [] { ask(2); }, { &mine[0] }); };
                    if (between) owners::Run(one, "another", [] { inner(); }, { &mine[1] });
                    else inner();
                    ask(1);
                }, { &mine[0] });
                return lines;
            };
            CHECK(nested(1) == 1 && nested(1) == 0 && nested(2) == 0 && nested(2) == 0 && nested(1) == 0);
            CHECK(nested(0) == 0 && said::detail::g_failing.empty() && nested(2) == 1 && nested(2) == 0 && nested(0) == 0);
        }
        CHECK(!owners::Runs(one, { &mine[0] }) && said::detail::g_failing.empty());

        // The code of an extension outside any Call: named by its DLL, and told by frames.
        CHECK(owners::OnStack().owner == owners::kCore && !std::strcmp(said::FirstAsked("words"), "core"));
        said::detail::g_failing.clear();
        const owners::Id bare = owners::Add("bare");
        owners::HasCode(bare, GetModuleHandleA(nullptr));
        CHECK(owners::OnStack().owner == bare && owners::OnStack().fn);
        const char* const who = said::FirstAsked("words");
        CHECK(who && !std::strcmp(who, "bare") && !said::FirstAsked("words"));
        const auto frame = [](bool asks, bool fine) {
            said::Frame();
            if (fine) said::Answered("words"), said::Answered("values");
            return asks && said::FirstAsked("words") != nullptr;
        };
        CHECK(!frame(true, false) && !frame(true, true) && !frame(true, true) && !frame(false, false) && !frame(true, false));
        CHECK(!frame(false, true) && frame(true, false) && !frame(true, false) && !frame(false, true));
        said::Frame();
        CHECK(said::detail::g_failing.empty());
        // One that asks for nothing for a while is forgotten; not one that goes on failing, nor what a handler asked.
        const auto frames = [](uint32_t count) {
            while (count--) said::Frame();
            return said::detail::g_failing.size();
        };
        constexpr uint32_t kQuiet = said::detail::kQuiet;
        CHECK(said::FirstAsked("words") && frames(kQuiet) == 1 && !said::FirstAsked("words") && frames(kQuiet) == 1 && frames(1) == 0);
        CHECK(said::FirstAsked("words") && frames(1) == 1);

        // Nothing is kept of one that stops, whether a hook or a handler of it asked.
        said::Open();
        owners::HasCode(bare, nullptr); // `one` has its code in the same program
        fails = true;
        CHECK(run(0) == 2 && said::detail::g_failing.size() == 3 && frames(kQuiet) == 2);
        owners::HasCode(bare, GetModuleHandleA(nullptr));
        CHECK(said::FirstAsked("words") && said::detail::g_failing.size() == 3);
        owners::Disable(bare, "the test ends it");
        owners::HasCode(bare, nullptr);
        CHECK(said::detail::g_failing.size() == 2 && run(0) == 0);
        owners::Disable(one, "the test ends it");
        CHECK(said::detail::g_failing.empty());

        // Looked for in what the innermost Call runs, and with none open on the whole stack, however deep: a thread begins in that DLL.
        static const auto last  = owners::Add("last");
        const owners::Id  below = owners::Add("below");
        static owners::Id inside, further;
        static const auto deep = [](auto& self, int left) -> owners::Id {
            volatile int       here  = left;
            const owners::Id found = left ? self(self, left - 1) : owners::OnStack().owner;
            return here == left ? found : owners::kCore;
        };
        owners::HasCode(below, GetModuleHandleA("ntdll.dll"));
        CHECK(owners::OnStack().owner == below && deep(deep, 40) == below);
        owners::Run(last, "a call", [] {
            inside = owners::OnStack().owner;
            owners::Run(last, "another", [] {});
            further = deep(deep, 40);
        });
        CHECK(inside == owners::kCore && further == owners::kCore && owners::OnStack().owner == below);
        owners::HasCode(below, nullptr);
        CHECK(owners::OnStack().owner == owners::kCore);
    }

    // What a host puts back after a fault: once the log has the fault, before the owner is disabled. A fault in it is told, the
    // part that needs no state is asked for, and the owner is disabled all the same.
    {
        static owners::Id  one = owners::kCore;
        static std::string order;
        static bool        again = false; ///< the second call faults too
        const auto         crash = [](void*) {
            volatile int* nowhere = nullptr;
            *nowhere              = 1;
        };
        owners::SetPlace([](owners::Place& place) { place.words[0] = 7; },
                         [](const owners::Place& place, bool damaged) {
                             order += std::to_string(place.words[0]) + (damaged ? "damaged" : "whole") + (owners::Running(one) ? ":running;" : ":disabled;");
                             volatile int* nowhere = nullptr;
                             if (!damaged || again) *nowhere = 1;
                         });
        const std::string path = folder + "\\guard-place.log";
        wxl::log::Open(path.c_str());
        for (const char* name : { "damages", "damages more" })
        {
            order.clear();
            one = owners::Add(name);
            CHECK(!owners::Call(one, "a call that faults", crash, nullptr) && !owners::Running(one) && owners::Current() == owners::kCore);
            CHECK(order == "7whole:running;7damaged:running;");
            again = true;
        }
        owners::SetPlace(nullptr, nullptr);
        wxl::log::Close("guard: the log is read");
        std::string all;
        if (FILE* f = std::fopen(path.c_str(), "rb"))
        {
            char buffer[4096];
            for (size_t n; (n = std::fread(buffer, 1, sizeof buffer, f)) > 0;) all.append(buffer, n);
            std::fclose(f);
        }
        size_t at = 0;
        for (const char* line : { "'damages' faulted: an access violation writing", "after the fault of 'damages', the client's state could not be put back whole",
                                  "'damages' is disabled: an access violation writing", "'damages more' faulted: ",
                                  "after the fault of 'damages more', the client's state could not be put back whole",
                                  "after the fault of 'damages more', the client's state could not be put back at all", "'damages more' is disabled: " })
        {
            const size_t found = all.find(line, at);
            CHECK(found != std::string::npos);
            if (found != std::string::npos) at = found + 1;
        }
    }

    std::printf("%d failure(s)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
