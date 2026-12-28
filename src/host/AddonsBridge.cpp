// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.addons service over a 64-bit client's "addons" table: the client asks one source about the addons it does not list, the host
// is that source and asks the extension that has the name.
//
// The client is given the source with the first name and has it taken away once there is none, so a client whose extensions have no addon
// pays nothing for them.
//
// Load. Every other function runs in the layers of a notice (Listeners.hpp). Load does not: the client takes the files of an extension
// directly inside it, and neither in as_own nor in a protected call. So nothing but the owners' guard is around it here. A script error
// that leaves it jumps to the client, over the guard: this file holds nothing with a destructor on the way. An extension that led there
// goes on as itself (client::Into); where nobody's code led there, this file says so at the next frame.
//
// The same again. An answer may run a script, which may ask the client the same about the same addon: without end, if it were asked
// again. So a question that waits for its answer is not put a second time from inside. There Loadable answers yes, as the client does for
// the addons of its own list, and the other two have no answer. A client of now holds back such a question about the state by itself.

#include "host/Bridges.hpp"

#include "common/Log.hpp"
#include "common/Standing.hpp"
#include "host/ClientTables.hpp"
#include "host/Listeners.hpp"
#include "runtime/Owners.hpp"
#include "runtime/extensions/Services.hpp"
#include "runtime/script/Interface.hpp"
#include "wxl/abi/Addons.h"

#include <cstddef>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <utility>

namespace
{
    namespace client = wxl::host::client;
    namespace ca     = wxl::host::client::addons;
    namespace owners = wxl::runtime::owners;
    namespace stack  = wxl::stack;

    static_assert(ca::kUnknown == WXL_ADDON_UNKNOWN && ca::kNotLoaded == WXL_ADDON_NOT_LOADED && ca::kLoading == WXL_ADDON_LOADING &&
                  ca::kLoaded == WXL_ADDON_LOADED && ca::kNoReason == WXL_ADDON_NO_REASON && ca::kMissing == WXL_ADDON_MISSING &&
                  ca::kIncompatible == WXL_ADDON_INCOMPATIBLE);

    struct Addon
    {
        char             name[WXL_ADDON_MAX_NAME + 1]; ///< as it was added
        owners::Id       owner;
        WXL_AddonAnswers answers;
        void*            user;
    };

    bool                         g_serving = false, g_given = false; ///< the client has the source
    std::map<std::string, Addon> g_addons;                           ///< by the name in lower case
    std::string                  g_text;                             ///< the last line a table of contents answered
    int                          g_loads    = 0;                     ///< the calls of Load that have not come back
    stack::Outermost             g_loading;                          ///< one of them is still open
    owners::Id                   g_lastLoad = owners::kCore;
    std::set<std::string>        g_circles;                          ///< those the log has told of

    bool May(const char* what)
    {
        const char* const why = wxl::runtime::iface::Refusal();
        if (!why) return g_serving && owners::Running(owners::Current());
        WLOG_WARN("addons: %s called by '%s' %s: refused", what, owners::Name(owners::Current()), why);
        return false;
    }

    std::string Key(const char* name)
    {
        std::string key = name;
        for (char& c : key)
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        return key;
    }

    /// The addon of that name, copied into `out`: what is asked may change the list. Holds nothing once it returns.
    bool Find(const char* name, Addon& out)
    {
        if (g_addons.empty() || std::strlen(name) > WXL_ADDON_MAX_NAME) return false;
        const auto found = g_addons.find(Key(name));
        if (found == g_addons.end() || !owners::Running(found->second.owner)) return false;
        out = found->second;
        return true;
    }

    /// One question to the extension of an addon.
    struct Asked
    {
        Addon       addon;
        const char* key       = nullptr;
        bool        demand    = false;
        uint32_t    said      = 0;
        uint32_t    reason    = 0;
        uint32_t    dependencyReason = 0;
    };

    /// A question that waits for its answer. Tell ends a script error raised on the state it runs with; one raised on another state
    /// jumps over the question, which then waits no more (common/Standing.hpp).
    struct Question
    {
        const char* what; ///< one of the texts below: compared as it is
        std::string name, key;
    };
    stack::Kept<Question> g_waiting;
    using Waiting = stack::Kept<Question>::Here;

    Question Put(const char* what, const Asked& asked) { return { what, asked.addon.name, asked.key ? asked.key : "" }; }

    /// Whether the same is asked already; the log says so once.
    bool Waits(const char* what, const Asked& asked)
    {
        for (const auto& [noted, one] : g_waiting.Standing())
        {
            if (one.what != what || _stricmp(one.name.c_str(), asked.addon.name) != 0) continue;
            if (asked.key && _stricmp(one.key.c_str(), asked.key) != 0) continue;
            if (g_circles.insert(std::string(what) + asked.addon.name).second)
                WLOG_WARN("addons: '%s' asks the client about %s, in %s, what the client is asking it: it is not asked again there",
                          owners::Name(asked.addon.owner), asked.addon.name, what);
            return true;
        }
        return false;
    }

    constexpr const char kState[]    = "WXL_AddonAnswers::State";
    constexpr const char kLoadable[] = "WXL_AddonAnswers::Loadable";
    constexpr const char kMetadata[] = "WXL_AddonAnswers::Metadata";

    // ---- what the client asks ----------------------------------------------------------------------------------------

    bool Owns(const char* name)
    {
        Addon addon;
        return Find(name, addon);
    }

    uint32_t State(const char* name)
    {
        Asked asked;
        if (!Find(name, asked.addon)) return WXL_ADDON_UNKNOWN;
        if (!asked.addon.answers.State) return WXL_ADDON_NOT_LOADED;
        if (Waits(kState, asked)) return WXL_ADDON_UNKNOWN;
        const Waiting waiting(g_waiting, Put(kState, asked));
        wxl::host::Tell(
            asked.addon.owner, kState,
            [](void* p) {
                auto* const a = static_cast<Asked*>(p);
                a->said       = a->addon.answers.State(a->addon.user, a->addon.name);
            },
            &asked);
        return asked.said <= WXL_ADDON_LOADED ? asked.said : WXL_ADDON_UNKNOWN;
    }

    bool Loadable(const char* name, bool demand, uint32_t* reason, uint32_t* dependencyReason)
    {
        Asked asked;
        *reason = *dependencyReason = WXL_ADDON_NO_REASON;
        if (!Find(name, asked.addon)) return *reason = WXL_ADDON_MISSING, false;
        if (!asked.addon.answers.Loadable) return true;
        if (Waits(kLoadable, asked)) return true;
        const Waiting waiting(g_waiting, Put(kLoadable, asked));
        asked.demand        = demand;
        const bool answered = wxl::host::Tell(
            asked.addon.owner, kLoadable,
            [](void* p) {
                auto* const a = static_cast<Asked*>(p);
                a->said =
                    a->addon.answers.Loadable(a->addon.user, a->addon.name, a->demand ? 1 : 0, &a->reason, &a->dependencyReason) ? 1u : 0u;
            },
            &asked);
        if (answered && asked.said) return true;
        // An answer that did not come has no reason either: the client says that the addon is missing.
        if (answered) *reason = asked.reason, *dependencyReason = asked.dependencyReason;
        return false;
    }

    bool Load(const char* name)
    {
        Asked asked;
        if (!Find(name, asked.addon) || !asked.addon.answers.Load) return false;
        // Where an error jumped over a Load inside this one and a script caught it, nothing is left to be told.
        const stack::Outermost::Here loading(g_loading);
        const int                    loads    = g_loads++;
        const owners::Id             outer    = std::exchange(g_lastLoad, asked.addon.owner);
        const bool                   returned = owners::Call(
            asked.addon.owner, "WXL_AddonAnswers::Load",
            [](void* p) {
                auto* const a = static_cast<Asked*>(p);
                a->said       = a->addon.answers.Load(a->addon.user, a->addon.name) ? 1u : 0u;
            },
            &asked);
        g_loads    = loads;
        g_lastLoad = outer;
        return returned && asked.said;
    }

    const char* Metadata(const char* name, const char* key)
    {
        Asked asked;
        if (!Find(name, asked.addon) || !asked.addon.answers.Metadata) return nullptr;
        asked.key = key;
        if (Waits(kMetadata, asked)) return nullptr;
        const Waiting waiting(g_waiting, Put(kMetadata, asked));
        const bool    answered = wxl::host::Tell(
            asked.addon.owner, kMetadata,
            [](void* p) {
                auto* const       a    = static_cast<Asked*>(p);
                const char* const text = a->addon.answers.Metadata(a->addon.user, a->addon.name, a->key);
                if (text) g_text = text, a->said = 1; // read here: a bad pointer is the extension's own fault
            },
            &asked);
        return answered && asked.said ? g_text.c_str() : nullptr;
    }

    const ca::Source g_source = { &Owns, &State, &Loadable, &Load, &Metadata };

    // ---- the service -------------------------------------------------------------------------------------------------

    int __cdecl Add(const char* name, const WXL_AddonAnswers* answers, void* user)
    {
        if (!name || !answers || answers->structSize < offsetof(WXL_AddonAnswers, Metadata) + sizeof answers->Metadata)
            return WXL_E_INVALID_ARGUMENT;
        Addon        addon{};
        const size_t length = strnlen(name, sizeof addon.name);
        if (!length || length == sizeof addon.name) return WXL_E_INVALID_ARGUMENT;
        std::memcpy(addon.name, name, length);
        if (std::strpbrk(addon.name, "\\/:")) return WXL_E_INVALID_ARGUMENT;
        addon.owner              = owners::Current();
        addon.answers            = *answers;
        addon.answers.structSize = sizeof addon.answers;
        addon.user               = user;
        if (!May("Add")) return WXL_E_DENIED;
        const std::string key   = Key(addon.name);
        const auto        found = g_addons.find(key);
        if (found != g_addons.end() && found->second.owner != addon.owner && owners::Running(found->second.owner))
        {
            WLOG_WARN("addons: '%s' does not get the name %s: '%s' has it", owners::Name(addon.owner), addon.name,
                      owners::Name(found->second.owner));
            return WXL_E_DENIED;
        }
        if (!g_given && !(g_given = ca::SetSource(&g_source) != 0)) return WXL_E_DENIED;
        g_addons[key] = addon;
        return WXL_OK;
    }

    int __cdecl Remove(const char* name)
    {
        if (!name) return WXL_E_INVALID_ARGUMENT;
        if (!May("Remove")) return WXL_E_DENIED;
        const auto found = g_addons.find(Key(name));
        if (found == g_addons.end() || found->second.owner != owners::Current()) return WXL_E_NOT_FOUND;
        g_addons.erase(found);
        return WXL_OK;
    }

    uint32_t DropAddons(owners::Id owner)
    {
        return static_cast<uint32_t>(std::erase_if(g_addons, [owner](const auto& one) { return one.second.owner == owner; }));
    }

    const WXL_AddonsApi g_api = { sizeof(WXL_AddonsApi), WXL_ADDONS_API_VERSION, &Add, &Remove };
}

namespace wxl::host
{
    bool PublishAddons()
    {
        if (!client::g_addons || !client::g_lua) return false;
        g_serving = true;
        owners::OnDisable("addons", &DropAddons);
        runtime::extensions::PublishInterface(WXL_ADDONS_API_NAME, WXL_ADDONS_API_VERSION, const_cast<WXL_AddonsApi*>(&g_api));
        return true;
    }

    void AddonsFrame()
    {
        // One may still be open: a frame can begin while a script runs.
        if (g_loads && !g_loading.Stands())
        {
            g_loads = 0;
            WLOG_WARN("addons: the Load of an addon of '%s' let a script error out: the log of the client says which",
                      owners::Name(g_lastLoad));
        }
        if (g_given && g_addons.empty()) g_given = ca::SetSource(nullptr) == 0;
    }

    void WithdrawAddons()
    {
        if (!g_serving) return;
        g_serving = false;
        if (g_given) ca::SetSource(nullptr);
        g_given = false;
        g_addons.clear();
        g_text.clear();
        g_circles.clear();
        g_loads = 0;
    }
}
