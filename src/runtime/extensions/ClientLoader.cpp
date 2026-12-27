// SPDX-License-Identifier: GPL-3.0-or-later

#include "runtime/extensions/ClientLoader.hpp"

#include "client/CGxDevice/FrameHooks.hpp"
#include "common/Log.hpp"
#include "engine/dbc/ClientRows.hpp"
#include "engine/events/Event.hpp"
#include "engine/hook/Hook.hpp"
#include "engine/patch/Patch.hpp"
#include "engine/script/Profiles.hpp"
#include "engine/storage/FilesService.hpp"
#include "engine/storage/StorageHook.hpp"
#include "runtime/HookPoints.hpp"
#include "runtime/Owners.hpp"
#include "runtime/dbc/Dbc.hpp"
#include "runtime/extensions/Extensions.hpp"
#include "runtime/extensions/Services.hpp"
#include "runtime/net/Messages.hpp"
#include "runtime/objects/Objects.hpp"
#include "runtime/script/Interface.hpp"
#include "runtime/settings/SettingsService.hpp"
#include "runtime/settings/SettingsSets.hpp"
#include "runtime/ui/ProgressService.hpp"
#include "wxl/game/Boot.hpp"

namespace wxl::runtime::extensions
{
    namespace
    {
        /// The loader's place in the chains it shares: ahead of every other party.
        constexpr int kLoaderPriority = -0x40000000;

        hook::Cost g_hooksBefore; ///< the detours' cost before the extension being loaded

        void ExtensionLoading() { g_hooksBefore = hook::Costs(); }

        /// The share of an extension's cost taken by its detours: an interceptor attached is enabled at once, and
        /// the other threads are frozen each time an address is patched.
        void ExtensionLoaded(const char* name)
        {
            const hook::Cost hooks = hook::Costs();
            if (hooks.attached != g_hooksBefore.attached || hooks.passes != g_hooksBefore.passes)
                WLOG_INFO("extensions: '%s' detours: %u attached, %u addresses patched in %u freezes of the threads "
                          "(%u enable passes), %.1f ms enabling them",
                          name, hooks.attached - g_hooksBefore.attached, hooks.patched - g_hooksBefore.patched,
                          hooks.freezes - g_hooksBefore.freezes, hooks.passes - g_hooksBefore.passes,
                          hooks.ms - g_hooksBefore.ms);
        }

        /// What a stage's extensions attached is enabled: what they attached to the function the stage loads
        /// from runs in that same call.
        void StageLoaded(bool last)
        {
            hook::EnableAll();
            if (!last) return;
            const hook::Cost hooks = hook::Costs();
            WLOG_INFO("extensions: detours in total: %u attached, %u addresses patched in %u freezes of the "
                      "threads (%u enable passes), %.1f ms enabling them",
                      hooks.attached, hooks.patched, hooks.freezes, hooks.passes, hooks.ms);
        }

        /// What is attached from here on is attached in the middle of the session (hook::LatePass).
        void LoadDone() { hook::LoadDone(hook::LoadPart::Extensions); }

        game::boot::EngineInitFn g_origEngineInit = nullptr;

        /// InitializeGlobal (0x004067F0) answers in AL: CommonMain runs the message loop when it is set.
        using InitializeGlobalFn = bool(__cdecl*)();
        InitializeGlobalFn g_origInitializeGlobal = nullptr;

        /// The client's global initialisation starts: Storm is up and the working folder is the game's
        /// (CommonMain, SetPaths), and no archive is open yet (LoadCDKey opens the first one further in).
        /// The startup stage loads, and what it attaches to this function runs in this same call.
        /// CommonMain (0x00406C70) calls it on the thread it then runs the message loop on (EventDoMessageLoop
        /// 0x0047D060, IEvtSchedulerProcess 0x0047F2D0): the client's main thread, named before the first extension
        /// loads. The DLL's own start is no such moment for certain: it runs on the thread that maps the DLL.
        bool __cdecl InitializeGlobalDetour()
        {
            iface::MainThread();
            LoadStartup();
            return g_origInitializeGlobal();
        }

        using InitializeWowConfigFn = void(__cdecl*)();
        InitializeWowConfigFn g_origInitializeWowConfig = nullptr;

        /// The archives are about to be mounted: the before-archives stage loads, and what it attaches
        /// to this function runs in this same call.
        void __cdecl InitializeWowConfigDetour()
        {
            LoadBeforeArchives();
            g_origInitializeWowConfig();
        }

        uint32_t __cdecl EngineInitDetour()
        {
            EnsureLoaded();
            return g_origEngineInit();
        }
    }

    /// The engine stage: the archives are mounted by now and this is the client's main thread, so wxl.files answers
    /// from here on.
    void EnsureLoaded()
    {
        storage::files::ArchivesOpen();
        LoadEngine();
    }

    bool InstallLoader()
    {
        SetHost(Host{ &ExtensionLoading, &ExtensionLoaded, &StageLoaded, &LoadDone });
        owners::OnDisable("last OnDeviceLost", &::wxl::client::frame::ReleaseDisabledOwner);
        owners::OnDisable("subscriptions", &events::DropOwner);
        owners::OnDisable("hooks", &hook::DropOwner, &hook::Resident);
        owners::OnDisable("patches", &patch::DropOwner);
        owners::OnDisable("services", &WithdrawServices);
        storage::Publish();
        PublishInterface(WXL_FILES_API_NAME, WXL_FILES_API_VERSION, const_cast<WXL_FilesApi*>(storage::files::Api()));
        dbc::Use(::wxl::dbc::ClientRows());
        PublishInterface(WXL_DBC_API_NAME, WXL_DBC_API_VERSION, const_cast<WXL_DbcApi*>(dbc::Api()));
        objects::Publish();
        net::Publish();
        settings::OnDeclared(&settings::PublishSet);
        settings::Publish();
        script::profiles::Publish();
        ui::progress::Publish();

        const bool startup = hookpoints::Attach("InitializeGlobal", &InitializeGlobalDetour, &g_origInitializeGlobal,
                                                kLoaderPriority);
        const bool early   = hookpoints::Attach("OpenArchives", &InitializeWowConfigDetour, &g_origInitializeWowConfig,
                                                kLoaderPriority);
        return hookpoints::Attach("InitializeEngineCallback", &EngineInitDetour, &g_origEngineInit) && early && startup;
    }
}
