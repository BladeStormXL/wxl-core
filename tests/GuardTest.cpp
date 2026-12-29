// SPDX-License-Identifier: GPL-3.0-or-later
// wxl-guard-test.exe: a call of an extension that faults: what the host puts back, what the log says, the owner disabled.

#include "common/Log.hpp"
#include "host/SaidOnce.hpp"
#include "runtime/Owners.hpp"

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
        const owners::Id  one   = owners::Add("asks in vain");
        const auto        run   = [&](int which) {
            lines = 0;
            owners::Run(one, "a handler", [] {
                for (int i = 0; fails && i < 3; ++i) lines += said::FirstAsked(i == 2 ? "values" : "words");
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
