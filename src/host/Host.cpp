// SPDX-License-Identifier: GPL-3.0-or-later
// WarcraftXL64.dll: the core for a 64-bit client that loads it by itself and gives it its tables. The
// client calls ext_host_start once, early in its start, then tells its stages and each frame; the extensions of
// Extensions\ load at the three stages of the loader, get OnUpdate each frame, and are unloaded when the client says
// it is closing.
//
// The host opens one table of the client's world of entities, its own, for OnWorldEnter and OnWorldLeave
// (WorldBridge.cpp), and one for each extension that asks for its own through wxl.ecs (EcsBridge.cpp). It gives the
// client a call guard (set_call): a call into an extension's table runs under the owners' guard
// (runtime/Owners.hpp), as each call the host itself makes into an extension does, and a call into the host's own
// table is the host's code, called like the functions of this file. A fault raised while a function of the client
// runs, of a table of entities or of the tables behind `get`, is the client's and is let through, whichever extension
// called it (ClientTables.hpp).
//
// Lines. A build with every line keeps a log of its own, Logs\wxl-core64.log, and the lines logged through a table go there too. A
// build with the errors alone has no file: its errors, one line for itself and one for each extension that loads go to the client's
// log, through the host's own table. Its file is then for the errors the client cannot take, before that table is open, after it is
// closed, or where it has no log, and is not made before the first of them.
//
// The client asks the host's resolver and provider of file names (StorageBridge.cpp) on any thread. An extension that
// faults there, off the main thread, is stopped at once, and what it holds is taken back at the next frame or at the
// unload, on the main thread, where the client's functions work and the core's lists live.
//
// The client guards none of its calls into this DLL: a fault in a function of this file ends the client.

#include "host/Bridges.hpp"
#include "host/ClientTables.hpp"
#include "host/SaidOnce.hpp"

#include "common/Log.hpp"
#include "common/Standing.hpp"
#include "engine/events/Event.hpp"
#include "runtime/Owners.hpp"
#include "runtime/extensions/Api.hpp"
#include "runtime/extensions/Extensions.hpp"
#include "runtime/script/Interface.hpp"
#include "wxl/abi/Common.h"
#include "wxl/abi/Version.h"

#include <windows.h>

namespace
{
    namespace client = wxl::host::client;
    namespace ext    = wxl::runtime::extensions;
    namespace ev     = wxl::events;

    constexpr char kLog[] = "Logs\\wxl-core64.log";

    bool     g_ran      = false; ///< ext_host_start was accepted once: it is not accepted again
    bool     g_started  = false; ///< between an accepted start and the stop
    bool     g_unloaded = false;
    int64_t  g_lastFrame = 0; ///< the performance counter at the last frame; 0 before the first

    /// A client without the table is an older one, no fault of the core: a build with the errors alone says nothing, and an extension that
    /// cannot do without the service says so itself.
    void Missing(bool published, const char* service, const char* tables)
    {
        if (!published) WLOG_WARN("host: %s is not published: the client lacks %s", service, tables);
    }

    /// A world entered and not left is left first, while the extensions are loaded and every service answers. The
    /// extensions go while the client's tables still answer, then the tables are let go: the services answer that
    /// they are not available and nothing of the client behind `get` is read again. An extension's table of entities
    /// is closed as its DLL goes, before the host's own: the leaves the client still tells reach no extension. Once.
    /// The client's other threads are kept out of every extension before the first DLL goes: the resolver and the provider are taken back
    /// first, then the hooks of all the extensions. A call in a hook that began before is waited for, a second at most; one that lasts
    /// longer, or that stands on this very thread, leaves the DLLs where they are, and the extensions stop without that (HooksBridge.cpp).
    void Unload()
    {
        if (g_unloaded) return;
        g_unloaded = true;
        wxl::host::LeaveWorld();
        wxl::host::WithdrawStorage();
        wxl::runtime::owners::TakeBackLate();
        ext::Unload();
        wxl::host::WithdrawProgress();
        wxl::host::WithdrawGivenSpells();
        wxl::host::WithdrawLooks();
        wxl::host::WithdrawDrawing();
        wxl::host::WithdrawCharacters();
        wxl::host::WithdrawVariables();
        wxl::host::WithdrawSpells();
        wxl::host::WithdrawItems();
        wxl::host::WithdrawAmounts();
        wxl::host::WithdrawSounds();
        wxl::host::WithdrawAddons();
        wxl::host::WithdrawHooks();
        wxl::host::WithdrawStages();
        wxl::host::WithdrawEcs();
        wxl::host::WithdrawWorld();
        wxl::host::WithdrawNet();
        wxl::host::WithdrawInterface();
        wxl::host::WithdrawLuaValues();
        wxl::host::WithdrawXml();
        wxl::host::WithdrawScript();
        wxl::host::ArchivesClosed();
        client::Release();
    }

    /// A line of an extension table of the client. Any thread, two at once, and possibly after the table is closed:
    /// `table` is never read, the name is the one given, and the log takes its own lock.
    void OnLog(const ext_api*, const char* name, int32_t level, const char* text)
    {
        const wxl::log::Level severity = level >= 2 ? wxl::log::Level::Error
                                         : level == 1 ? wxl::log::Level::Warn : wxl::log::Level::Info;
        if (wxl::log::Enabled(severity)) wxl::log::Write(severity, "%s: %s", name ? name : "extension", text ? text : "");
    }

    /// In a build with the errors alone, its lines are the client's: where they go, once the host's table is open.
    bool ToClient(wxl::log::Level level, const char* line)
    {
        return client::world::Say(level >= wxl::log::Level::Error ? 2 : level == wxl::log::Level::Warn ? 1 : 0, line);
    }

    void OnStage(uint32_t stage)
    {
        switch (stage)
        {
            case client::kStageArchives:
                ext::SetLanguage(client::Language()); // chosen by now, for the extensions of this stage too
                ext::LoadBeforeArchives();
                break;
            case client::kStageEngine:
                wxl::host::ArchivesOpen();
                ext::LoadEngine();
                break;
            case client::kStageClosing:
                WLOG_INFO("host: the client is closing");
                Unload();
                break;
            default: break; // a later client may tell more
        }
    }

    /// Once in every frame, login screen included: OnUpdate, each handler under its owner's guard. A frame is nobody's: what runs here is
    /// the core's own. One may begin while a script runs, whose caller goes on as itself afterwards, also when a script error jumps over
    /// the frame.
    void OnFrame()
    {
        if (g_unloaded) return;
        const wxl::runtime::owners::Id before = wxl::runtime::owners::Current();
        const auto frame = [] {
            wxl::runtime::owners::Resume(wxl::runtime::owners::kCore);
            wxl::runtime::owners::TakeBackLate();
            wxl::host::ScriptFrame();
            wxl::host::DrawingFrame();
            wxl::host::CharactersFrame();
            wxl::host::VariablesFrame();
            wxl::host::SpellsFrame();
            wxl::host::ItemsFrame();
            wxl::host::AmountsFrame();
            wxl::host::SoundsFrame();
            wxl::host::AddonsFrame();
            wxl::host::StagesFrame();
            wxl::host::HooksFrame();
            wxl::host::said::Frame();
            LARGE_INTEGER now, frequency;
            QueryPerformanceCounter(&now);
            QueryPerformanceFrequency(&frequency);
            const float dt = g_lastFrame ? float(double(now.QuadPart - g_lastFrame) / double(frequency.QuadPart)) : 0.0f;
            g_lastFrame    = now.QuadPart;
            const ev::UpdateArgs args{ dt, GetTickCount() };
            ev::Emit<ev::Event::OnUpdate>(args);
        };
        wxl::stack::Around(frame, [before] { wxl::runtime::owners::Resume(before); });
    }
}

extern "C" WXL_EXPORT int32_t ext_host_start(const ext_host_api* api)
{
    // Refused before anything is opened or started: nothing to stop, nothing to give back.
    if (g_ran || !client::Accepts(api)) return 0;
    g_ran = g_started = true;
    if constexpr (wxl::log::kVerbose) wxl::log::Open(kLog);
    else wxl::log::OpenAtError(kLog); // for an error the client's log cannot take
    WLOG_INFO("wxl-core starting as the extension host of a 64-bit client (build %s %s)", __DATE__, __TIME__);

    client::Bind(api);
    // The client calls this on its main thread: the services refuse another one from the first extension on.
    wxl::runtime::iface::MainThread();
    wxl::runtime::owners::MainThread();
    ext::Install();
    wxl::host::said::Open();
    Missing(wxl::host::PublishLua(), "wxl.lua", "the \"lua\" or the \"interface\" table");
    Missing(wxl::host::PublishInterface(), "wxl.interface", "the \"interface\" or the \"lua\" table");
    Missing(wxl::host::PublishLuaValues(), "wxl.lua-values", "the \"lua\" table");
    Missing(wxl::host::PublishScript(), "wxl.script", "the \"lua\" or the \"interface\" table");
    Missing(wxl::host::PublishXml(), "wxl.xml",
            "the \"xml\" table with the moments of a level, or a whole \"lua\", the \"interface\" or the \"widgets\" table");
    Missing(wxl::host::PublishSettingsFunctions(), "WXL_Settings_* and /wxl", "the \"lua\" or the \"interface\" table");
    Missing(wxl::host::PublishNet(), "wxl.net", "the \"net\" table");
    Missing(wxl::host::PublishFiles(), "wxl.files", "the \"files\" table");
    Missing(wxl::host::PublishStorage(), "wxl.storage", "the \"files\" table");
    Missing(wxl::host::PublishProgress(), "wxl.progress", "the \"progress\" table");
    Missing(wxl::host::PublishDbc(), "wxl.dbc", "the \"rows\" table");
    // No warning: an older client takes none, and those that give some do without.
    if (!wxl::host::PublishGivenSpells())
        WLOG_INFO("host: no wxl.given-spells: the client lacks the \"rows\" table, or takes no spells with it");
    // No warning: an extension may be the one that publishes it, and those that use it do without.
    if (!wxl::host::PublishLooks())
        WLOG_INFO("host: wxl.character-look is not published by the core: the client lacks the \"looks\" table");
    // No warning: it is for the clients that draw more than the stock one, and those that use it do without.
    if (!wxl::host::PublishDrawing())
        WLOG_INFO("host: no wxl.drawing: the client lacks a whole \"drawing\" table, or the \"widgets\" or the \"interface\" one");
    if (!wxl::host::PublishCharacters()) WLOG_INFO("host: no wxl.characters: the client lacks the \"characters\" table");
    if (!wxl::host::PublishVariables()) WLOG_INFO("host: no wxl.variables: the client lacks the \"variables\" table");
    if (!wxl::host::PublishSpells()) WLOG_INFO("host: no wxl.spells: the client lacks the \"spells\" table");
    if (!wxl::host::PublishItems()) WLOG_INFO("host: no wxl.items: the client lacks the \"items\" table");
    if (!wxl::host::PublishAmounts()) WLOG_INFO("host: no wxl.amounts: the client lacks the \"amounts\" table");
    if (!wxl::host::PublishSounds()) WLOG_INFO("host: no wxl.held-sounds: the client lacks the \"sound\" table");
    if (!wxl::host::PublishAddons()) WLOG_INFO("host: no wxl.addons: the client lacks the \"addons\" table");
    if (!wxl::host::PublishHooks()) WLOG_INFO("host: no wxl.hooks: the client lacks the \"hooks\" table");
    if (!wxl::host::PublishStages()) WLOG_INFO("host: no wxl.stages: the client lacks the \"stages\" table");

    wxl::host::PublishEcs();
    if constexpr (wxl::log::kVerbose) client::SetLog(&OnLog); // else the client keeps them, with the core's
    client::SetStage(&OnStage);
    client::SetFrame(&OnFrame);
    // The host's own table of the world of entities: opened outside any callback, its first event comes with a frame.
    if (!wxl::host::WatchWorld())
        WLOG_WARN("host: OnWorldEnter and OnWorldLeave are not raised: the client gave no table of its world of entities");
    if constexpr (!wxl::log::kVerbose)
    {
        wxl::log::SetTaker(&ToClient);
        WLOG_KEPT("running, SDK %u.%u, built %s %s", unsigned(WXL_SDK_VERSION_MAJOR), unsigned(WXL_SDK_VERSION_MINOR), __DATE__, __TIME__);
    }
    ext::LoadStartup();
    return 1;
}

extern "C" WXL_EXPORT void ext_host_stop(void)
{
    if (!g_started) return;
    g_started = false;
    Unload(); // only when the closing stage was never told
    wxl::host::ReleaseEcs();
    client::SetFrame(nullptr);
    client::SetStage(nullptr);
    if constexpr (wxl::log::kVerbose) client::SetLog(nullptr);
    client::world::Hush();
    client::Unbind();
    if constexpr (!wxl::log::kVerbose) wxl::log::SetTaker(nullptr);
    // A line that arrives once the log is closed is dropped. Closing does not wait for a thread that is writing a
    // line at this very moment: the file then stays open, and its lines are still written.
    wxl::log::Close("wxl-core stopped");
}
