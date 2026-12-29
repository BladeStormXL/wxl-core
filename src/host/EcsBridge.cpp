// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.ecs service over a 64-bit client's world of entities: one table of the client for each extension that
// asks, opened under the extension's name and handed over as it is. The extension calls the client directly; the
// host copies nothing and stands in no call.
//
// The client's calls the other way, into an extension, all come through one function (set_call), one call for one
// batch. The table of the call says whose code it is: the batch runs as that extension's, under its owner's guard,
// and a fault in it disables that extension alone and answers the client 0. The host's own table (WorldBridge.cpp)
// is called as before, unguarded.
//
// A table is closed once: when its extension is disabled, and at its normal end, once its DLL has stopped and gone
// (owners::Retire). A disable may come from inside a batch of that very table, at the fault: the client then only
// notes the close, makes no other call into the table and removes what it registered at its next frame. Nothing of
// the extension is on the stack by then, the fault has unwound it, and a disabled extension's DLL stays loaded until
// the extensions are unloaded, which the client never asks from inside a batch.

#include "host/Bridges.hpp"

#include "common/Log.hpp"
#include "host/ClientTables.hpp"
#include "runtime/Owners.hpp"
#include "runtime/extensions/Services.hpp"
#include "runtime/script/Interface.hpp"
#include "wxl/abi/Ecs.h"

#include <vector>

namespace
{
    namespace client = wxl::host::client;
    namespace owners = wxl::runtime::owners;
    namespace tables = wxl::host::client::tables;

    static_assert(sizeof(WXL_EcsTable) == sizeof(ext_api) &&
                  offsetof(WXL_EcsTable, OnLife) == offsetof(ext_api, on_life) &&
                  offsetof(WXL_EcsTable, Self) == offsetof(ext_api, self) && WXL_ECS_ABI == client::kAbi);
    static_assert(sizeof(WXL_EcsLife) == sizeof(ext_life) && offsetof(WXL_EcsLife, table) == offsetof(ext_life, api));

    /// A table opened for an extension. Kept once the table is closed: the client gives its address to no other
    /// table, so a call that names it is known for what it is.
    struct Opened
    {
        const ext_api* table;
        owners::Id     owner;
        bool           open;
    };

    /// What an extension was answered: asked once, the same answer after.
    struct Asked
    {
        bool asked  = false;
        int  status = WXL_E_DENIED;
        int  at     = -1; ///< its place in g_opened, when it got a table
    };

    constexpr owners::Id kMaxOwners = 256;
    Asked               g_asked[kMaxOwners + 1];
    std::vector<Opened> g_opened;
    bool                g_serving = false;

    /// The client's rule for the name of a table: [a-z0-9_-], 1 to 31 characters.
    bool Fits(const char* name)
    {
        size_t length = 0;
        for (; name[length]; ++length)
        {
            const char c = name[length];
            if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-') || length == 31)
                return false;
        }
        return length >= 1;
    }

    int Ask(owners::Id owner, Asked& asked)
    {
        const char* name = owners::Name(owner);
        if (!Fits(name))
        {
            WLOG_ERROR("ecs: '%s' gets no table of entities: the client takes a name of 1 to 31 characters among a-z, "
                       "0-9, _ and -",
                       name);
            return WXL_E_INVALID_ARGUMENT;
        }
        const ext_api* table = tables::Open(name);
        if (!table)
        {
            WLOG_ERROR("ecs: '%s' gets no table of entities: the client opened none under that name (it is taken, or "
                       "this client gives none)",
                       name);
            return WXL_E_NOT_FOUND;
        }
        if (!tables::Accepts(table))
        {
            WLOG_ERROR("ecs: '%s' gets no table of entities: the client's is of another layout (abi %u, %u bytes)",
                       name, table->abi, table->struct_size);
            tables::Close(table);
            return WXL_E_MISMATCH;
        }
        asked.at = static_cast<int>(g_opened.size());
        g_opened.push_back(Opened{ table, owner, true });
        WLOG_INFO("ecs: a table of entities is open for '%s'", name);
        return WXL_OK;
    }

    int __cdecl Open(const WXL_EcsTable** out)
    {
        if (!out) return WXL_E_INVALID_ARGUMENT;
        *out = nullptr;
        // The caller is the extension whose code runs: the core's own code and another thread have no table.
        const owners::Id owner = owners::Current();
        if (!g_serving || !wxl::runtime::iface::IsMainThread() || owner == owners::kCore || owner > kMaxOwners ||
            !owners::Running(owner))
            return WXL_E_DENIED;
        Asked& asked = g_asked[owner];
        if (!asked.asked)
        {
            asked.asked  = true;
            asked.status = Ask(owner, asked);
        }
        if (asked.status == WXL_OK) *out = reinterpret_cast<const WXL_EcsTable*>(g_opened[size_t(asked.at)].table);
        return asked.status;
    }

    /// The owner is disabled or ends: its table is closed, once, and its address is read no more.
    uint32_t CloseOf(owners::Id owner)
    {
        if (owner == owners::kCore || owner > kMaxOwners) return 0;
        Asked& asked = g_asked[owner];
        if (asked.at < 0 || !g_opened[size_t(asked.at)].open) return 0;
        Opened& opened = g_opened[size_t(asked.at)];
        opened.open    = false;
        asked.status   = WXL_E_DENIED;
        tables::Close(opened.table);
        return 1;
    }

    /// Every call of the client into a table. `table` is compared, never read.
    int32_t OnCall(const ext_api* table, void (*thunk)(void*), void* data)
    {
        for (const Opened& opened : g_opened)
        {
            if (opened.table != table) continue;
            // A table that is closed gets no call, whatever the client asks.
            if (!opened.open || !owners::Running(opened.owner)) return 0;
            return owners::Call(opened.owner, "a callback of its table of entities", thunk, data) ? 1 : 0;
        }
        // The host's own table: its one callback is the host's code.
        thunk(data);
        return 1;
    }

    WXL_EcsApi g_api = { sizeof(WXL_EcsApi), WXL_ECS_API_VERSION, &Open };
}

namespace wxl::host
{
    bool PublishEcs()
    {
        owners::OnDisable("tables of entities", &CloseOf);
        owners::SetHostFault(&client::Faulting);
        owners::SetHostMark(&client::Leave, &client::Return);
        client::SetCall(&OnCall);
        g_serving = true;
        runtime::extensions::PublishInterface(WXL_ECS_API_NAME, WXL_ECS_API_VERSION, &g_api);
        return true;
    }

    void WithdrawEcs() { g_serving = false; }

    void ReleaseEcs()
    {
        client::SetCall(nullptr);
        owners::SetHostFault(nullptr);
        owners::SetHostMark(nullptr, nullptr);
    }
}
