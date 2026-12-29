// SPDX-License-Identifier: GPL-3.0-or-later
// Test extension over wxl::Hook, for a client that has functions to hook by name. Built under several names, and told by the test what to
// do, which runs as this extension's code under the core's guard. Its hooks are its own code, so its DLL must not go under them.

#include <wxl/Hook.hpp>
#include <wxl/wxl.hpp>

#include <atomic>
#include <functional>

using namespace wxl;

namespace wxl::hooks
{
    struct Plain
    {
        using Function = int(int);
        static constexpr const char* Name      = "Client::Plain";
        static constexpr uint64_t    Signature = 0x11, Layout = 0x21;
    };
    struct Held
    {
        using Function = int(int);
        static constexpr const char* Name      = "Client::Held";
        static constexpr uint64_t    Signature = 0x12, Layout = 0x22;
    };
    /// Plain as an older header had it.
    struct PlainBefore : Plain
    {
        static constexpr uint64_t Layout = 0x99;
    };
}

namespace
{
    Hook<hooks::Plain>                    plain, twice;
    Hook<hooks::PlainBefore, ReadsFields> before;
    Hook<hooks::PlainBefore>              passing;
    Hook<hooks::Held>                     held;

    std::atomic<int> digit{ 0 };
    HANDLE           inside = nullptr, go = nullptr;
    int*             stopped = nullptr; ///< of the test: what an Attach in OnStop answered
    HANDLE           ends = nullptr, ended = nullptr; ///< of a thread of this extension, which waits in its code until it stops

    template <class F>
    int Do(F f)
    {
        int said = -1;
        return Guarded([&] { said = static_cast<int>(f()); }) ? said : -1;
    }
}

class Hooked : public Extension
{
    void OnStop() override
    {
        // It cannot end while the loader is held, as it is here: once it has said so it only waits for that, in the code of Windows.
        if (ends) SetEvent(ends), WaitForSingleObject(ended, 5000), Sleep(50);
        if (stopped) *stopped = static_cast<int>(twice.Attach([](int x) { return x; }).Code());
    }
};

Export<Hooked> extension;

extern "C"
{
    WXL_EXPORT int Test_Plain(int order, int mark)
    {
        digit = mark;
        return Do([=] { return plain.Attach([](int x) { return plain.Next(x * 10 + digit); }, order).Code(); });
    }
    WXL_EXPORT int Test_Fields(int reads)
    {
        return Do([=] {
            return reads ? before.Attach([](int x) { return before.Next(x); }).Code() : passing.Attach([](int x) { return passing.Next(x); }).Code();
        });
    }
    /// A hook that says it is entered and waits before it goes on.
    WXL_EXPORT int Test_Held(HANDLE entered, HANDLE released)
    {
        inside = entered, go = released;
        return Do([] {
            return held.Attach([](int x) {
                SetEvent(inside);
                WaitForSingleObject(go, 20000);
                return held.Next(x) + 1;
            }).Code();
        });
    }
    WXL_EXPORT int  Test_Off() { return Do([] { return plain.Detach(), plain ? 1 : 0; }); }
    WXL_EXPORT void Test_Fault()
    {
        Guarded([] { *static_cast<volatile int*>(nullptr) = 1; });
    }
    WXL_EXPORT void Test_Stopped(int* where) { stopped = where; }
    WXL_EXPORT void Test_Thread()
    {
        ends = CreateEventA(nullptr, TRUE, FALSE, nullptr), ended = CreateEventA(nullptr, TRUE, FALSE, nullptr);
        CloseHandle(CreateThread(nullptr, 0, [](void*) -> DWORD {
            WaitForSingleObject(ends, INFINITE);
            SetEvent(ended);
            ExitThread(0);
        }, nullptr, 0, nullptr));
    }
}
