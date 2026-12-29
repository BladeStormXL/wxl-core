// SPDX-License-Identifier: GPL-3.0-or-later

#include "runtime/extensions/Extensions.hpp"

#include "common/Log.hpp"
#include "engine/events/Event.hpp"
#include "runtime/Owners.hpp"
#include "runtime/extensions/Api.hpp"
#include "runtime/extensions/Loader.hpp"
#include "runtime/extensions/Manifest.hpp"
#include "runtime/extensions/Services.hpp"
#include "runtime/settings/SettingsService.hpp"

#include <windows.h>

#include <algorithm>
#include <string>
#include <vector>

namespace wxl::runtime::extensions
{
    namespace
    {
        int  g_loaded = 0; ///< extensions loaded, every stage
        Host g_host;

        /// The DLLs that ran WXL_Load, in load order: what Unload frees.
        struct Loaded
        {
            owners::Id owner;
            HMODULE    module;
            WXL_StopFn stop;
        };
        std::vector<Loaded> g_modules;

        /// Opens, checks and initialises one extension; false when it was refused or declined.
        bool LoadOne(const char* folder)
        {
            const loader::Mark start = loader::Mark::Now();
            loader::Opened ext;
            if (!loader::Open(folder, std::string("Extensions\\") + folder, ext)) return false;

            const owners::Id id = owners::Add(ext.name, folder);
            if (id == owners::kCore)
            {
                WLOG_ERROR("extensions: '%s' refused: too many extensions", ext.name);
                return false;
            }
            if (ext.lowLevel) owners::GrantLowLevel(id);
            owners::HasCode(id, ext.module);
            if (g_host.extensionLoading) g_host.extensionLoading();
            g_modules.push_back(Loaded{ id, ext.module, ext.stop });
            int loaded = 0;
            if (!owners::Run(id, "WXL_Load", [&] { loaded = ext.load(&Api()); })) return false;
            if (!loaded)
            {
                // Left loaded, its code no longer called: the client may still hold a function of it.
                owners::Disable(id, "it declined to initialise (WXL_Load returned 0)");
                return false;
            }
            // Disabled meanwhile by a fault on a thread of its own: the log said so, and it is not loaded.
            if (!owners::Running(id)) return false;
            WLOG_KEPT("extensions: loaded '%s' %s", ext.name, ext.version.empty() ? "(no version)" : ext.version.c_str());
            // What it cost: the DLL (mapping and static initialisers), then WXL_Load (OnStart, what it attached).
            const loader::Mark end = loader::Mark::Now();
            WLOG_INFO("extensions: '%s' cost %.0f ms: LoadLibrary %.0f ms, %+.1f MiB; WXL_Load %.0f ms, %+.1f MiB; "
                      "%.0f ms before LoadLibrary; committed now %.1f MiB",
                      ext.name, end.MsSince(start), ext.afterLibrary.MsSince(ext.beforeLibrary),
                      ext.afterLibrary.MiBSince(ext.beforeLibrary), end.MsSince(ext.afterLibrary),
                      end.MiBSince(ext.afterLibrary), ext.beforeLibrary.MsSince(start),
                      double(end.committed) / (1024.0 * 1024.0));
            if (g_host.extensionLoaded) g_host.extensionLoaded(ext.name);
            return true;
        }

        /// The folders under Extensions\, sorted: load order must not depend on the file system.
        std::vector<std::string> Folders()
        {
            std::vector<std::string> folders;
            WIN32_FIND_DATAA         entry{};
            HANDLE                   search = FindFirstFileA("Extensions\\*", &entry);
            if (search == INVALID_HANDLE_VALUE) return folders;
            do
            {
                if (!(entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || entry.cFileName[0] == '.') continue;
                folders.emplace_back(entry.cFileName);
            } while (FindNextFileA(search, &entry));
            FindClose(search);
            std::sort(folders.begin(), folders.end());
            return folders;
        }

        /// The stage's wording in the summary line of LoadStage.
        const char* When(manifest::Stage stage)
        {
            switch (stage)
            {
            case manifest::Stage::Startup:        return "at startup";
            case manifest::Stage::BeforeArchives: return "before the archives";
            default:                              return "at engine start";
            }
        }

        /// Loads the extensions of one stage. A folder without its DLL is reported at the first stage;
        /// a manifest that cannot be read goes to the engine stage, where the loader refuses it.
        void LoadStage(manifest::Stage stage)
        {
            const bool first  = stage == manifest::Stage::Startup;
            int        loaded = 0;
            for (const std::string& folder : Folders())
            {
                const std::string dir = "Extensions\\" + folder;
                if (GetFileAttributesA((dir + "\\" + folder + ".dll").c_str()) == INVALID_FILE_ATTRIBUTES)
                {
                    if (first) WLOG_ERROR("extensions: '%s' holds no %s.dll", folder.c_str(), folder.c_str());
                    continue;
                }
                const manifest::Manifest m  = manifest::Read(dir + "\\wxl.json");
                const manifest::Stage    at = m.status == manifest::Status::Ok ? m.stage : manifest::Stage::Engine;
                if (at == stage && LoadOne(folder.c_str())) ++loaded;
            }
            g_loaded += loaded;
            if (loaded) WLOG_INFO("extensions: %d loaded %s", loaded, When(stage));
        }

        /// Loads a stage on its first call; `done` is that stage's own flag.
        void LoadOnce(bool& done, manifest::Stage stage)
        {
            if (done) return;
            done = true;
            LoadStage(stage);
            const bool last = stage == manifest::Stage::Engine;
            if (g_host.stageLoaded) g_host.stageLoaded(last);
            if (!last) return;
            const events::ExtensionsLoadedArgs args{ uint32_t(g_loaded) };
            events::Emit<events::Event::OnExtensionsLoaded>(args);
            if (g_host.loadDone) g_host.loadDone();
        }
    }

    void SetHost(const Host& host) { g_host = host; }

    void Install()
    {
        owners::OnDisable("subscriptions", &events::DropOwner);
        owners::OnDisable("services", &WithdrawServices);
        settings::Publish();
    }

    uint32_t Unload()
    {
        uint32_t           freed = 0;
        std::vector<void*> modules, busy;
        for (const Loaded& one : g_modules) modules.push_back(one.module);
        if (g_host.extensionsLeaving) busy = g_host.extensionsLeaving(modules);
        while (!g_modules.empty())
        {
            const auto [owner, module, stop] = g_modules.back();
            g_modules.pop_back();
            const bool runs = std::find(busy.begin(), busy.end(), module) != busy.end();
            if (!busy.empty())
            {
                // It stops all the same, or what it saves then is lost. Its static objects are left, for the code that still runs.
                if (stop) owners::CallLast(owner, "WXL_Stop", [](void* p) { (*static_cast<const WXL_StopFn*>(p))(); }, const_cast<WXL_StopFn*>(&stop));
                if (!stop)
                    WLOG_ERROR("extensions: '%s' is not unloaded, nor told to stop, for it has no WXL_Stop: %s", owners::Name(owner),
                               runs ? "a thread may still be in its code" : "a thread that is in the code of another may come to its");
                else if (runs) WLOG_ERROR("extensions: '%s' is not unloaded: a thread may still be in its code", owners::Name(owner));
                else WLOG_INFO("extensions: '%s' stops and stays loaded: a thread that is in the code of another may come to its", owners::Name(owner));
                owners::Retire(owner);
                continue;
            }
            // The DLL's own end (its static objects, where an extension stops) runs inside FreeLibrary: as its code, still
            // running for the core, so the services answer it as before.
            // Always made, under the guard: an extension disabled a moment ago on another thread goes too.
            struct Freeing
            {
                HMODULE module;
                bool    freed;
            } freeing{ module, false };
            owners::CallLast(
                owner, "its unload",
                [](void* p) {
                    auto* f  = static_cast<Freeing*>(p);
                    f->freed = FreeLibrary(f->module) != 0;
                },
                &freeing);
            // What it did not give back itself: only the core's own records, none of its code is called.
            owners::Retire(owner);
            if (freeing.freed) ++freed;
        }
        if (freed) WLOG_INFO("extensions: %u unloaded, the last loaded first", freed);
        return freed;
    }

    void LoadStartup()
    {
        static bool done = false;
        LoadOnce(done, manifest::Stage::Startup);
    }

    void LoadBeforeArchives()
    {
        static bool done = false;
        LoadOnce(done, manifest::Stage::BeforeArchives);
    }

    void LoadEngine()
    {
        static bool done = false;
        LoadOnce(done, manifest::Stage::Engine);
    }
}
