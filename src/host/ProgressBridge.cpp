// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.progress service over a 64-bit client's "progress" table: the client makes each window, on a thread of its
// own, and the host keeps who opened which. A handle of the service is the client's: it is never given again.
//
// Any thread, two at once, from the first extension on: the list is under a lock, which is never held during a call
// into the client, and the client takes its own threads in turn. A close while an update runs is safe there.
//
// The texts of the extension are copied into the host's memory before the client is entered, as much of each as the
// client would copy. A pointer that cannot be read then faults here, in the extension's call and outside the client:
// under the owners' guard the extension is disabled and no window was made. A fault inside the client is the
// client's (ClientTables.hpp).
//
// Only a window this service opened is passed on: a number that is another's, or closed, answers nothing. The windows
// of an extension that is disabled or ends are closed with it; those opened on a thread that runs as no extension's
// code belong to none, and are closed when the host lets the client's tables go.

#include "host/Bridges.hpp"

#include "common/Log.hpp"
#include "host/ClientTables.hpp"
#include "runtime/Owners.hpp"
#include "runtime/extensions/Services.hpp"
#include "wxl/abi/Progress.h"

#include <mutex>
#include <vector>

namespace
{
    namespace cp     = wxl::host::client::progress;
    namespace owners = wxl::runtime::owners;
    using wxl::host::client::kProgressText;

    static_assert(WXL_PROGRESS_ALLOW_CANCEL == wxl::host::client::kProgressCancel &&
                  WXL_PROGRESS_INDETERMINATE == wxl::host::client::kProgressNoTotal);

    struct Window
    {
        uint64_t   handle;
        owners::Id owner;
    };

    std::mutex          g_lock;
    std::vector<Window> g_windows;        ///< under g_lock
    bool                g_serving = false; ///< under g_lock: between the publication and the withdrawal

    bool Known(uint64_t handle)
    {
        std::lock_guard<std::mutex> guard(g_lock);
        for (const Window& w : g_windows)
            if (w.handle == handle) return true;
        return false;
    }

    /// Takes a window out of the list; false when it is not there.
    bool Take(uint64_t handle)
    {
        std::lock_guard<std::mutex> guard(g_lock);
        for (size_t i = 0; i < g_windows.size(); ++i)
        {
            if (g_windows[i].handle != handle) continue;
            g_windows.erase(g_windows.begin() + ptrdiff_t(i));
            return true;
        }
        return false;
    }

    /// One text of the extension, in memory of the host: what the client would copy of it.
    struct Text
    {
        char bytes[kProgressText + 1];
    };

    /// Copies `from` up to its end or the client's limit and answers the copy, or null for a null text. Reading a
    /// pointer that is not a text faults here.
    const char* Copy(const char* from, Text& to)
    {
        if (!from) return nullptr;
        size_t length = 0;
        while (length < kProgressText && from[length]) to.bytes[length] = from[length], ++length;
        to.bytes[length] = '\0';
        return to.bytes;
    }

    /// The same for a title or a label: an empty one is none, and the client then shows its own.
    const char* CopyNamed(const char* from, Text& to)
    {
        const char* text = Copy(from, to);
        return text && text[0] ? text : nullptr;
    }

    int __cdecl ApiOpen(const WXL_ProgressDesc* desc, WXL_ProgressHandle* out)
    {
        if (!out) return 0;
        *out = WXL_ProgressHandle{ 0 };
        if (!desc || desc->structSize < sizeof(WXL_ProgressDesc)) return 0;

        const owners::Id owner = owners::Current();
        if (!owners::Running(owner)) return 0;

        // Everything of the extension is read before the client is entered. A flag the service does not name is
        // dropped: the client refuses a description that carries one.
        Text                    title, message, label;
        const ext_progress_desc given = { sizeof(ext_progress_desc),
                                          desc->flags & (WXL_PROGRESS_ALLOW_CANCEL | WXL_PROGRESS_INDETERMINATE),
                                          CopyNamed(desc->titleUtf8, title),
                                          Copy(desc->messageUtf8, message),
                                          CopyNamed(desc->cancelLabelUtf8, label),
                                          desc->total };
        const uint64_t handle = cp::Open(&given);
        if (!handle)
        {
            WLOG_WARN("progress: %s asked for a dialog and the window could not be made", owners::Name(owner));
            return 0;
        }

        bool serving;
        {
            std::lock_guard<std::mutex> guard(g_lock);
            serving = g_serving;
            if (serving) g_windows.push_back(Window{ handle, owner });
        }
        // The owner may have been disabled while the window was made, after its take-back ran; and the host may
        // have let the service go.
        if (!serving || !owners::Running(owner))
        {
            if (!serving || Take(handle)) cp::Close(handle);
            return 0;
        }
        WLOG_DEBUG("progress: dialog %llu opened by %s", static_cast<unsigned long long>(handle), owners::Name(owner));
        out->id = handle;
        return 1;
    }

    void __cdecl ApiUpdate(WXL_ProgressHandle handle, uint32_t current, uint32_t total, const char* messageUtf8)
    {
        if (!Known(handle.id)) return;
        Text message;
        cp::Update(handle.id, current, total, Copy(messageUtf8, message));
    }

    int __cdecl ApiIsCancelled(WXL_ProgressHandle handle) { return Known(handle.id) && cp::IsCancelled(handle.id) ? 1 : 0; }

    void __cdecl ApiClose(WXL_ProgressHandle handle)
    {
        if (Take(handle.id)) cp::Close(handle.id);
    }

    /// Takes out the windows of `owner`, or all of them, and closes each outside the lock; answers how many.
    uint32_t Drop(bool all, owners::Id owner)
    {
        std::vector<uint64_t> dropped;
        {
            std::lock_guard<std::mutex> guard(g_lock);
            for (size_t i = 0; i < g_windows.size();)
            {
                if (!all && g_windows[i].owner != owner)
                {
                    ++i;
                    continue;
                }
                dropped.push_back(g_windows[i].handle);
                g_windows.erase(g_windows.begin() + ptrdiff_t(i));
            }
        }
        for (const uint64_t handle : dropped) cp::Close(handle);
        return uint32_t(dropped.size());
    }

    /// Closes every window an owner opened; answers how many.
    uint32_t DropOwner(owners::Id owner) { return Drop(false, owner); }

    const WXL_ProgressApi g_api = { sizeof(WXL_ProgressApi), WXL_PROGRESS_API_VERSION, &ApiOpen, &ApiUpdate,
                                    &ApiIsCancelled, &ApiClose };
}

namespace wxl::host
{
    bool PublishProgress()
    {
        if (!client::g_progress.load(std::memory_order_acquire)) return false;
        {
            std::lock_guard<std::mutex> guard(g_lock);
            g_serving = true;
        }
        owners::OnDisable("progress dialogs", &DropOwner);
        runtime::extensions::PublishInterface(WXL_PROGRESS_API_NAME, WXL_PROGRESS_API_VERSION,
                                              const_cast<WXL_ProgressApi*>(&g_api));
        return true;
    }

    void WithdrawProgress()
    {
        {
            std::lock_guard<std::mutex> guard(g_lock);
            if (!g_serving) return;
            g_serving = false;
        }
        if (const uint32_t closed = Drop(true, owners::kCore))
            WLOG_INFO("progress: %u dialog(s) no extension closed, closed with the host", closed);
    }
}
