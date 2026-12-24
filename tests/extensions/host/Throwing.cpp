// SPDX-License-Identifier: GPL-3.0-or-later
// Test extension without a hook or a client address: a C++ exception nothing catches, out of each thing wxl::Interface
// gives the core: a script function, a method, the end of an object, the push of an event, a load handler. One copy of
// it is disabled by each, so its functions are named after its DLL: "throws-a.dll" adds TA_Throw.

#include "wxl/wxl.hpp"

#include <stdexcept>
#include <string>

using namespace wxl;

namespace
{
    struct Bomb
    {
        bool ends = false;
        explicit Bomb(int fuse)
        {
            if (fuse < 0) throw fuse;
        }
        ~Bomb() noexcept(false)
        {
            if (ends) throw std::runtime_error("the end");
        }
    };

    Service<Interface> ui;
    ScriptType<Bomb>   bombs;
    InterfaceEvent     event;
    int                alive  = 0;
    bool               atLoad = false; ///< the next load notice throws

    /// Alive when the exception leaves: its destructor runs all the same.
    struct Counted
    {
        Counted() { ++alive; }
        ~Counted() { --alive; }
    };

    char Letter()
    {
        char    path[MAX_PATH] = {};
        HMODULE module         = nullptr;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(&Letter), &module);
        GetModuleFileNameA(module, path, MAX_PATH);
        const std::string name = path;
        return static_cast<char>(name[name.size() - 5] - 'a' + 'A');
    }
}

/// For the test, once the extension is disabled: how many objects its functions left alive.
extern "C" WXL_EXPORT int Test_Alive(void) { return alive; }

class Throwing : public Extension
{
    void OnStart() override
    {
        const std::string prefix = std::string("T") + Letter() + "_";
        const auto        add    = [&prefix](const char* name, auto f) { (void)ui->AddFunction((prefix + name).c_str(), f); };
        event                    = ui->AddEvent("TEST_THROWN");
        (void)ui->OnLoad(Interface::Game, [](const WXL_InterfaceLoad&) {
            const Counted counted;
            if (atLoad) throw 7;
        });
        bombs = ui->AddType<Bomb>((prefix + "bomb").c_str(), ScriptMethod("Throw", [](Bomb&, ScriptCall&) -> ScriptResult {
                                      const Counted counted;
                                      throw 7;
                                  }));
        add("One", [](ScriptCall& call) { return call.Return(1); });
        add("Throw", [](ScriptCall& call) -> ScriptResult {
            const Counted counted;
            (void)call.Return("described before");
            throw std::runtime_error("nothing catches it");
        });
        add("New", [](ScriptCall& call) {
            const Counted counted;
            const auto    made = bombs.New(static_cast<int>(call.Number(1)));
            made->ends         = call.Bool(2);
            return call.Return(made);
        });
        add("Event", [](ScriptCall& call) {
            const Counted counted;
            return call.Return(event.Raise([](void*) -> int {
                const Counted inner;
                throw 7;
            }).HasValue());
        });
        add("AtLoad", [](ScriptCall& call) {
            atLoad = true;
            return call.Return();
        });
        // A script error raised by hand leaves by a jump, over the same frames: it is no exception, and disables nothing.
        add("Raise", [](ScriptCall& call) -> ScriptResult {
            static const auto* const lua =
                static_cast<const WXL_LuaApi*>(Api()->GetInterface(WXL_LUA_API_NAME, WXL_LUA_API_VERSION));
            lua->Error(call.State(), "raised by hand");
            return call.Return();
        });
        Log::Info("loaded");
    }
};

Export<Throwing> extension;
