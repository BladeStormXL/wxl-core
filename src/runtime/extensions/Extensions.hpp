// SPDX-License-Identifier: GPL-3.0-or-later
// Loading the extensions of Extensions\, in three stages of the host's startup. The host calls each stage where
// its own startup reaches it.

#pragma once

#include <cstdint>
#include <vector>

namespace wxl::runtime::extensions
{
    /// What the host does around the loads; each may be null.
    struct Host
    {
        /// Just before an extension's WXL_Load.
        void (*extensionLoading)() = nullptr;
        /// Just after an extension loaded, its cost logged: what else the host has to say about it.
        void (*extensionLoaded)(const char* name) = nullptr;
        /// The extensions of a stage have loaded; `last` for the engine stage, before OnExtensionsLoaded is raised.
        void (*stageLoaded)(bool last) = nullptr;
        /// OnExtensionsLoaded has been raised: the load is over.
        void (*loadDone)() = nullptr;
        /// Before the first of the extensions stops, every DLL there: which of `modules`, those of the extensions, a thread still runs and
        /// will not have left. With one, no DLL is freed: that thread may go on into any of them. Each is told to stop by its WXL_Stop.
        std::vector<void*> (*extensionsLeaving)(const std::vector<void*>& modules) = nullptr;
    };

    /// Names the host's part; before the first stage.
    void SetHost(const Host& host);

    /// For a host with nothing of its own to give back when an extension is disabled: registers what the common
    /// part takes back (subscriptions, services) and publishes its service (wxl.settings). Once, before the
    /// first stage, on the thread that runs the stages.
    void Install();

    /// The "startup" stage: at the host's global initialisation, before it opens any archive. Each stage loads on
    /// its first call only, in folder-name order; a failure stops none.
    void LoadStartup();

    /// The "before-archives" stage: before the host mounts its archives.
    void LoadBeforeArchives();

    /// The "engine" stage, the default: at engine initialisation, before the graphics device. Raises
    /// OnExtensionsLoaded once its extensions have loaded.
    void LoadEngine();

    /// For a host that ends before its process does: frees every extension's DLL, the last loaded first, each as its
    /// owner's code under the guard, a disabled one included. The services answer an extension until its DLL has gone.
    /// Answers how many.
    uint32_t Unload();
}
