// SPDX-License-Identifier: GPL-3.0-or-later
// Test extension over wxl::Hook, for a client that has functions to hook by name. Built under several names, and told by the test what to
// do, which runs as this extension's code under the core's guard. Its hooks are its own code, so its DLL must not go under them.

#include <wxl/Hook.hpp>
#include <wxl/LuaValues.hpp>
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
    void*            script = nullptr; ///< the script state of the test
    HANDLE           inside = nullptr, go = nullptr;
    int*             stopped = nullptr; ///< of the test: what an Attach in OnStop answered
    HANDLE           ends = nullptr, ended = nullptr; ///< of a thread of this extension, which waits in its code until it stops
    void (*meanwhile)() = nullptr;                    ///< of the test: what the hook does before it goes on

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
    /// Stands for a function of a service of this extension, which another one calls from its hook.
    WXL_EXPORT __attribute__((noinline)) int Test_Service(HANDLE entered, HANDLE released)
    {
        static volatile int served = 0;
        if (entered) SetEvent(entered);
        if (released) WaitForSingleObject(released, 20000);
        served = served + 1;
        return served;
    }
    /// A hook that calls the service of hooked-f, and waits there or, `before`, on its way to it.
    WXL_EXPORT int Test_HeldThrough(HANDLE entered, HANDLE released, int before)
    {
        static int (*service)(HANDLE, HANDLE);
        static bool first;
        service = reinterpret_cast<int (*)(HANDLE, HANDLE)>(GetProcAddress(GetModuleHandleA("hooked-f.dll"), "Test_Service"));
        inside = entered, go = released, first = before != 0;
        return Do([] {
            return held.Attach([](int x) {
                if (!first) return held.Next(x) + service(inside, go);
                SetEvent(inside);
                WaitForSingleObject(go, 20000);
                return held.Next(x) + service(nullptr, nullptr);
            }).Code();
        });
    }
    /// A hook that asks a service of the core for something, with no guard of its own.
    WXL_EXPORT int Test_Asks(void* state)
    {
        script = state;
        return Do([] {
            return held.Attach([](int x) {
                static Service<LuaValues> values;
                const bool                pushed = values && values->Push(script, LuaList().String("a value"));
                return held.Next(x) + (pushed ? 1 : 0);
            }).Code();
        });
    }
    /// A hook that has the test do something, and goes on.
    WXL_EXPORT int Test_Meanwhile(void (*what)())
    {
        meanwhile = what;
        return Do([] { return held.Attach([](int x) { return meanwhile(), held.Next(x) + 1; }).Code(); });
    }
    /// A hook that guards its own work, which faults the first time.
    WXL_EXPORT int Test_Careful()
    {
        return Do([] {
            return held.Attach([](int x) {
                const bool fine = Guarded([] { *static_cast<volatile int*>(nullptr) = 1; });
                return held.Next(x) + (fine ? 0 : 1000);
            }).Code();
        });
    }
    /// A Hook that ends while it is on.
    WXL_EXPORT int Test_Short(int mark, void (*what)())
    {
        static std::atomic<int> added;
        static Hook<hooks::Plain>* one;
        added = mark;
        return Do([what] {
            Hook<hooks::Plain> shorter;
            one = &shorter;
            const int why = static_cast<int>(shorter.Attach([](int x) { return one->Next(x) + added; }).Code());
            what();
            return why;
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
