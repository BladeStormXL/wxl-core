// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.storage service over a 64-bit client's "files" table: the extensions' redirects answer a file name with
// another one, their providers give the bytes of a file that is on no disk. Nothing reshapes a file the client read:
// a transform is refused.
//
// The client has one resolver and one provider, the host's, given at the first registration of each kind and taken
// back before the first extension's DLL is freed. It asks them on any thread, two at once, and never for what one of
// them opens itself. Each asks the extensions in registration order, each one's function as its own code under its
// guard: a fault or an exception there is a decline, and stops that extension at once (runtime/Owners.hpp). With no
// claim nothing is locked and nothing allocated.
//
// No frame of the client is ever unwound: a provider writes into the host's own memory while it runs, and the client's
// `write` is called once, afterwards, outside every guard. Neither `set_resolver` nor `set_provider` is called from
// inside a resolver or a provider: registering is refused there, and an extension disabled there leaves the lists by
// being skipped.

#include "host/Bridges.hpp"

#include "common/Log.hpp"
#include "common/Standing.hpp"
#include "host/ClientTables.hpp"
#include "runtime/Owners.hpp"
#include "runtime/extensions/Services.hpp"
#include "runtime/script/Interface.hpp"
#include "wxl/abi/Storage.h"

#include <atomic>
#include <cstdlib>
#include <cstring>

namespace
{
    namespace cf     = wxl::host::client::files;
    namespace owners = wxl::runtime::owners;

    /// Registrations kept per kind; one more is refused.
    constexpr uint32_t kMaxRegistrations = 64;

    /// The longest name a redirect may answer with, terminator included.
    constexpr uint32_t kMaxRedirectName = 260;

    /// Written on the main thread, read on any without a lock: an item is whole before the count that shows it, and
    /// none ever moves or goes. One whose owner no longer runs is skipped.
    template <class Fn>
    struct List
    {
        struct Item
        {
            Fn         fn;
            owners::Id owner;
        };

        Item                  items[kMaxRegistrations]{};
        std::atomic<uint32_t> count{ 0 };
        bool                  taken[kMaxRegistrations]{}; ///< counted when its extension ends; the main thread's

        bool Add(Fn fn, owners::Id owner)
        {
            const uint32_t held = count.load(std::memory_order_relaxed);
            if (held == kMaxRegistrations) return false;
            items[held] = Item{ fn, owner };
            count.store(held + 1, std::memory_order_release);
            return true;
        }

        uint32_t TakeBack(owners::Id owner)
        {
            uint32_t       n    = 0;
            const uint32_t held = count.load(std::memory_order_relaxed);
            for (uint32_t i = 0; i < held; ++i)
                if (items[i].owner == owner && !taken[i]) taken[i] = true, ++n;
            return n;
        }
    };

    List<WXL_RedirectFn> g_redirects;
    List<WXL_ProvideFn>  g_providers;

    constexpr owners::Id kMaxOwners = 256;
    std::atomic<bool>    g_serving{ false };
    bool                 g_resolverGiven = false, g_providerGiven = false;
    std::atomic<bool>    g_toldTransform[kMaxOwners + 1];
    bool                 g_toldNoProvider[kMaxOwners + 1];
    thread_local wxl::stack::Outermost t_inside; ///< a redirect or a provider on this thread's stack

    // ---- what the client asks ----

    struct Redirecting
    {
        WXL_RedirectFn fn;
        const char*    name;
        char           out[kMaxRedirectName];
        int            claimed;
    };

    void CallRedirect(void* context)
    {
        auto* r    = static_cast<Redirecting*>(context);
        r->claimed = r->fn(r->name, r->out, kMaxRedirectName);
    }

    /// The client's resolver. Any thread, two at once.
    int Resolve(const char* name, char* other, uint32_t size)
    {
        if (!name || !other || !size) return 0;
        const uint32_t held = g_redirects.count.load(std::memory_order_acquire);
        for (uint32_t i = 0; i < held; ++i)
        {
            const auto& item = g_redirects.items[i];
            if (!owners::Running(item.owner)) continue;
            Redirecting r;
            r.fn      = item.fn;
            r.name    = name;
            r.out[0]  = '\0';
            r.claimed = 0;
            bool returned = false;
            t_inside.Around([&](bool) { returned = owners::Call(item.owner, "a redirect of wxl.storage", &CallRedirect, &r); });
            if (!returned || !r.claimed) continue;
            r.out[kMaxRedirectName - 1] = '\0';
            const size_t length         = std::strlen(r.out);
            // An empty name is a decline, and so is one the client has no room for.
            if (!length || length >= size) continue;
            std::memcpy(other, r.out, length + 1);
            return 1;
        }
        return 0;
    }

    /// What a provider wrote so far, in memory of the host's own: plain, the guard may unwind over its writer.
    struct Gathered
    {
        uint8_t* bytes;
        size_t   size, capacity;
        bool     lost; ///< more than memory or 32 bits hold
    };

    void __cdecl Gather(void* context, const void* data, unsigned int length)
    {
        auto* g = static_cast<Gathered*>(context);
        if (g->lost || !length) return;
        if (length > 0xFFFFFFFFull - g->size)
        {
            g->lost = true;
            return;
        }
        const size_t needed = g->size + length;
        if (needed > g->capacity)
        {
            size_t room = g->capacity * 2 > needed ? g->capacity * 2 : needed;
            if (room > 0xFFFFFFFFull) room = 0xFFFFFFFFull;
            auto* grown = static_cast<uint8_t*>(std::realloc(g->bytes, room));
            if (!grown)
            {
                g->lost = true;
                return;
            }
            g->bytes    = grown;
            g->capacity = room;
        }
        std::memcpy(g->bytes + g->size, data, length);
        g->size = needed;
    }

    struct Providing
    {
        WXL_ProvideFn       fn;
        const char*         name;
        const WXL_ByteSink* sink;
        int                 claimed;
    };

    void CallProvide(void* context)
    {
        auto* p    = static_cast<Providing*>(context);
        p->claimed = p->fn(p->name, p->sink);
    }

    /// The client's provider. Any thread, two at once. When the client only asks whether the file exists, the
    /// providers run as usual and the bytes are dropped.
    int Provide(const char* name, const cf::Writer* writer)
    {
        if (!name) return 0;
        Gathered           g{ nullptr, 0, 0, false };
        const WXL_ByteSink sink{ &g, &Gather };
        int                claimed = 0;
        const uint32_t     held    = g_providers.count.load(std::memory_order_acquire);
        for (uint32_t i = 0; i < held && !claimed; ++i)
        {
            const auto& item = g_providers.items[i];
            if (!owners::Running(item.owner)) continue;
            // What one wrote before it declined or faulted is not the next one's.
            g.size = 0;
            g.lost = false;
            Providing p{ item.fn, name, &sink, 0 };
            bool      returned = false;
            t_inside.Around([&](bool) { returned = owners::Call(item.owner, "a provider of wxl.storage", &CallProvide, &p); });
            if (!returned || !p.claimed) continue;
            if (g.lost)
            {
                WLOG_WARN("storage: '%s' gave more bytes for '%s' than memory or a size on 32 bits holds: taken as a "
                          "decline",
                          owners::Name(item.owner), name);
                continue;
            }
            claimed = 1;
        }
        // Outside every guard, with nothing of an extension on the stack.
        if (claimed && cf::Wants(writer) && g.size) cf::Write(writer, g.bytes, static_cast<uint32_t>(g.size));
        std::free(g.bytes);
        return claimed;
    }

    // ---- what an extension asks ----

    /// Whether the caller may register: a running extension, on the main thread, outside any redirect and provider.
    bool MayRegister(const char* what, owners::Id owner)
    {
        const char* why = wxl::runtime::iface::Refusal();
        if (!why && !g_serving.load(std::memory_order_acquire)) why = "while the client closes";
        if (!why && t_inside.Stands()) why = "from inside a redirect or a provider";
        if (!why && (owner == owners::kCore || owner > kMaxOwners || !owners::Running(owner))) why = "by no running extension";
        if (!why) return true;
        WLOG_WARN("storage: a %s registered %s (as '%s'): refused", what, why, owners::Name(owner));
        return false;
    }

    void TooMany(const char* what, owners::Id owner)
    {
        WLOG_ERROR("storage: '%s' registered one %s too many (%u at most)", owners::Name(owner), what, kMaxRegistrations);
    }

    void __cdecl RegisterClientRedirect(WXL_RedirectFn fn)
    {
        const owners::Id owner = owners::Current();
        if (!fn || !MayRegister("redirect", owner)) return;
        if (!g_redirects.Add(fn, owner)) return TooMany("redirect", owner);
        // Given once there is something to ask: until then an open costs the client one test.
        if (g_resolverGiven) return;
        g_resolverGiven = true;
        cf::SetResolver(&Resolve);
    }

    void __cdecl RegisterClientProvider(WXL_ProvideFn fn)
    {
        const owners::Id owner = owners::Current();
        if (!fn || !MayRegister("provider", owner)) return;
        if (!cf::HasProvider())
        {
            if (!g_toldNoProvider[owner])
                WLOG_ERROR("storage: '%s' registered a provider: this client takes none (its \"files\" table ends before "
                           "set_provider), nothing is registered",
                           owners::Name(owner));
            g_toldNoProvider[owner] = true;
            return;
        }
        if (!g_providers.Add(fn, owner)) return TooMany("provider", owner);
        if (g_providerGiven) return;
        g_providerGiven = true;
        cf::SetProvider(&Provide);
    }

    void __cdecl RegisterClientTransform(const char*, WXL_TransformFn)
    {
        const owners::Id owner = owners::Current();
        if (owner > kMaxOwners || g_toldTransform[owner].exchange(true)) return;
        WLOG_ERROR("storage: '%s' registered a transform: a 64-bit client reads its files as they are, nothing is "
                   "registered",
                   owners::Name(owner));
    }

    const WXL_StorageApi g_api = {
        sizeof(WXL_StorageApi),   WXL_STORAGE_API_VERSION, &RegisterClientProvider,
        &RegisterClientTransform, &RegisterClientRedirect,
    };
}

namespace wxl::host
{
    bool PublishStorage()
    {
        if (!client::g_files) return false;
        owners::OnDisable("redirects", [](owners::Id owner) { return g_redirects.TakeBack(owner); });
        owners::OnDisable("providers", [](owners::Id owner) { return g_providers.TakeBack(owner); });
        g_serving.store(true, std::memory_order_release);
        runtime::extensions::PublishInterface("wxl.storage", WXL_STORAGE_API_VERSION, const_cast<WXL_StorageApi*>(&g_api));
        return true;
    }

    void WithdrawStorage()
    {
        g_serving.store(false, std::memory_order_release);
        if (g_providerGiven) cf::SetProvider(nullptr);
        if (g_resolverGiven) cf::SetResolver(nullptr);
        g_providerGiven = g_resolverGiven = false;
    }
}
