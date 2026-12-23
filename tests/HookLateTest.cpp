// SPDX-License-Identifier: GPL-3.0-or-later
// wxl-hook-late-test.exe: a pass that patches an address after the load is told in the log, once the threads run
// again, with who asked and what the freeze took; a pass at load, or one with nothing to patch, is not.

#include "common/Log.hpp"
#include "engine/hook/Hook.hpp"

#include <windows.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

namespace
{
    int g_failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); ++g_failures; } } while (0)

    constexpr uint32_t kTargets  = 72;
    constexpr uint32_t kIdle     = 6;    ///< threads that wait: frozen and resumed at each pass that patches
    constexpr int      kDetoured = 1000;
    constexpr char     kLine[]   = "hook: late enable pass #";

    using IntFn = int(__cdecl*)(int);

    volatile int g_salt = 0;

    template <uint32_t I>
    __declspec(noinline) int __cdecl Target(int x)
    {
        int r = x * 2 + int(I);
        if (g_salt) r += g_salt * 3 + (r >> 1);
        return r;
    }

    IntFn g_next[kTargets] = {};

    template <uint32_t I>
    int __cdecl Detour(int x)
    {
        return g_next[I](x) + kDetoured;
    }

    template <uint32_t... I>
    constexpr std::array<IntFn, sizeof...(I)> Targets(std::integer_sequence<uint32_t, I...>)
    {
        return { &Target<I>... };
    }
    template <uint32_t... I>
    constexpr std::array<IntFn, sizeof...(I)> Detours(std::integer_sequence<uint32_t, I...>)
    {
        return { &Detour<I>... };
    }
    constexpr auto kTarget = Targets(std::make_integer_sequence<uint32_t, kTargets>{});
    constexpr auto kDetour = Detours(std::make_integer_sequence<uint32_t, kTargets>{});

    HANDLE g_stop = nullptr;

    DWORD WINAPI Idle(LPVOID)
    {
        WaitForSingleObject(g_stop, INFINITE);
        return 0;
    }

    bool Attach(uint32_t i)
    {
        return wxl::hook::Install("late test", reinterpret_cast<void*>(kTarget[i]), reinterpret_cast<void*>(kDetour[i]),
                                  reinterpret_cast<void**>(&g_next[i]));
    }

    /// The log's lines that tell a late pass.
    std::vector<std::string> LateLines(const std::string& path)
    {
        std::vector<std::string> lines;
        std::ifstream            in(path);
        for (std::string line; std::getline(in, line);)
            if (line.find(kLine) != std::string::npos) lines.push_back(line);
        return lines;
    }
}

int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    char folder[MAX_PATH];
    GetTempPathA(MAX_PATH, folder);
    const std::string path = std::string(folder) + "wxl-hook-late-test.log";
    DeleteFileA(path.c_str());
    wxl::log::Open(path.c_str());

    CHECK(wxl::hook::Init());
    g_stop = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    std::vector<HANDLE> threads;
    for (uint32_t i = 0; i < kIdle; ++i) threads.push_back(CreateThread(nullptr, 0, &Idle, nullptr, 0, nullptr));

    // At load: patched, the threads frozen, and no line. Half of the load told is still the load.
    uint32_t next = 0;
    CHECK(Attach(next++) && wxl::hook::EnableAll());
    wxl::hook::LoadDone(wxl::hook::LoadPart::Extensions);
    CHECK(Attach(next++) && wxl::hook::EnableAll());
    CHECK(wxl::hook::Costs().freezes == 2);
    CHECK(wxl::hook::LastLatePass().number == 0);
    CHECK(LateLines(path).empty());

    // After it: one line for the pass, with plausible figures.
    wxl::hook::LoadDone(wxl::hook::LoadPart::Features);
    CHECK(Attach(next++) && Attach(next++) && wxl::hook::EnableAll());
    const wxl::hook::LatePass first = wxl::hook::LastLatePass();
    std::vector<std::string>  lines = LateLines(path);
    CHECK(lines.size() == 1);
    if (!lines.empty()) std::printf("%s\n", lines[0].c_str());
    CHECK(first.number == 1 && first.told);
    CHECK(std::string(first.owner) == "core");
    CHECK(first.addresses == 2);
    CHECK(first.threads >= kIdle && first.threads < 64);  // the idle threads, and what the system adds to a process
    CHECK(first.slowestThread != 0 && first.slowestThread != GetCurrentThreadId());
    CHECK(first.slowestMs >= 0 && first.slowestMs <= first.freezeMs);
    CHECK(first.freezeMs > 0 && first.freezeMs <= first.ms);
    CHECK(first.ms < 10000.0);
    char expected[160];
    std::snprintf(expected, sizeof expected, "%s1 asked by 'core': 2 address(es) patched with %u thread(s) frozen, %.2f ms in all",
                  kLine, first.threads, first.ms);
    CHECK(!lines.empty() && lines[0].find(expected) != std::string::npos);
    CHECK(g_next[2] && kTarget[2](5) == 5 * 2 + 2 + kDetoured);

    // A pass with nothing to patch freezes nothing and tells nothing.
    CHECK(wxl::hook::EnableAll());
    CHECK(wxl::hook::LastLatePass().number == 1);
    CHECK(LateLines(path).size() == 1);

    // The first 32 are told one by one, then one each time their count doubles: 64 is, 33 to 63 and 65 are not.
    while (wxl::hook::LastLatePass().number < 65 && next < kTargets) CHECK(Attach(next++) && wxl::hook::EnableAll());
    CHECK(wxl::hook::LastLatePass().number == 65 && !wxl::hook::LastLatePass().told);
    lines = LateLines(path);
    CHECK(lines.size() == 33);
    CHECK(lines.size() == 33 && lines[31].find("pass #32 ") != std::string::npos && lines[32].find("pass #64 ") != std::string::npos);

    SetEvent(g_stop);
    WaitForMultipleObjects(DWORD(threads.size()), threads.data(), TRUE, 10000);
    std::printf("%d failure(s)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
