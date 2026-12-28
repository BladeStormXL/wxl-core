// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.character-look service over a 64-bit client's "looks" table: the client keeps the lists, judges them and
// draws them; the host adds what the service promises and the table does not hold.
//
//   - ClearAll: the table clears one subject, so the host remembers those a list was set for.
//   - An entry set without its option: the client answers it as it was set. Its option is read from the whole look,
//     where its choice stands with it when it is drawn. That of an entry left out is not told by the client.
//   - The listeners: the client has one function to call, the host's, which calls each listener as its extension's
//     code under the owners' guard. A fault in one disables its extension and the next is called.
//
// What an extension gives is copied into the host's memory before the client is entered, and what the client answers
// is written to the extension's memory once the client is left: a pointer that cannot be used faults in the
// extension's call, and disables that extension alone (ClientTables.hpp).
//
// The lists are kept by subject and belong to no extension: those of one that is disabled or ends stay, as does what
// they draw. They go when the client lets its tables go.

#include "host/Bridges.hpp"

#include "common/Log.hpp"
#include "host/ClientTables.hpp"
#include "runtime/Owners.hpp"
#include "runtime/extensions/Services.hpp"
#include "runtime/script/Interface.hpp"
#include "wxl/Core.hpp"
#include "wxl/abi/CharacterLook.h"

#include <algorithm>
#include <cstring>
#include <set>
#include <utility>
#include <vector>

namespace
{
    namespace client = wxl::host::client;
    namespace cl     = wxl::host::client::looks;
    namespace owners = wxl::runtime::owners;

    // The numbers of the two are the same: they pass through as they are.
    static_assert(client::kLookChoicesMax == WXL_LOOK_MAX_CHOICES && client::kLookCreation == WXL_LOOK_SUBJECT_CREATION);
    static_assert(client::kLookKept == WXL_LOOK_KEPT && client::kLookUnknownChoice == WXL_LOOK_UNKNOWN_CHOICE &&
                  client::kLookOtherModel == WXL_LOOK_OTHER_MODEL && client::kLookOptionMismatch == WXL_LOOK_OPTION_MISMATCH &&
                  client::kLookDuplicateOption == WXL_LOOK_DUPLICATE_OPTION && client::kLookNeedsChoice == WXL_LOOK_NEEDS_CHOICE &&
                  client::kLookNotJudged == WXL_LOOK_NOT_JUDGED);

    /// The most listeners at once, of every extension together.
    constexpr size_t kMaxListeners = 16;

    struct Listener
    {
        uint32_t        token;
        owners::Id      owner;
        WXL_LookShownFn fn;
        void*           user;
    };

    // Main thread only, all of it.
    bool                  g_serving = false;
    std::set<uint64_t>    g_subjects; ///< those a list was set for and not cleared since
    std::vector<Listener> g_listeners;
    uint32_t              g_nextToken = 1;

    /// Whether the call may go on: the service there, the main thread, and an extension that still runs.
    bool Allowed(const char* what)
    {
        if (const char* const why = wxl::runtime::iface::Refusal())
        {
            WLOG_WARN("looks: %s called by '%s' %s: refused", what, owners::Name(owners::Current()), why);
            return false;
        }
        return g_serving && owners::Running(owners::Current());
    }

    const char*        Who(const char* who) { return who && *who ? who : owners::Name(owners::Current()); }
    unsigned long long Printed(uint64_t subject) { return static_cast<unsigned long long>(subject); }

    // ---- the lists ----

    uint32_t __cdecl ApiClear(uint64_t subject, const char* who)
    {
        if (!Allowed("Clear")) return 0;
        const uint32_t revision = cl::Clear(subject);
        g_subjects.erase(subject);
        WLOG_DEBUG("looks: %s cleared the list of 0x%016llX: revision %u", Who(who), Printed(subject), revision);
        return revision;
    }

    uint32_t __cdecl ApiSet(uint64_t subject, const WXL_LookChoice* choices, uint32_t count, const char* who)
    {
        if (!count) return ApiClear(subject, who);
        if (!Allowed("Set") || !choices || count > WXL_LOOK_MAX_CHOICES) return 0;
        ext_look_choice list[WXL_LOOK_MAX_CHOICES];
        for (uint32_t i = 0; i < count; ++i) list[i] = ext_look_choice{ choices[i].optionId, choices[i].choiceId };
        const uint32_t revision = cl::Set(subject, list, count);
        if (revision) g_subjects.insert(subject);
        WLOG_DEBUG("looks: %s set %u choice(s) on 0x%016llX: revision %u%s", Who(who), count, Printed(subject), revision,
                   revision ? "" : " (the client has no newer looks, or has not read its tables yet)");
        return revision;
    }

    uint32_t __cdecl ApiClearAll(const char* who)
    {
        if (!Allowed("ClearAll")) return 0;
        uint32_t had = 0;
        for (const uint64_t subject : std::exchange(g_subjects, {}))
        {
            if (!cl::List(subject, nullptr, nullptr, 0)) continue;
            cl::Clear(subject);
            ++had;
        }
        WLOG_DEBUG("looks: %s cleared every list: %u subject(s)", Who(who), had);
        return had;
    }

    // ---- what is read ----

    /// The whole look of the subject's character, in the host's memory; empty without one of a newer model.
    std::vector<ext_look_choice> LookOf(uint64_t subject)
    {
        std::vector<ext_look_choice> look(cl::Shown(subject, nullptr, 0));
        if (!look.empty()) look.resize(std::min<size_t>(look.size(), cl::Shown(subject, look.data(), uint32_t(look.size()))));
        return look;
    }

    /// One entry as the service answers it, from the whole look it was judged with.
    WXL_LookEntry EntryOf(const ext_look_choice& set, uint32_t fate, const std::vector<ext_look_choice>& look)
    {
        WXL_LookEntry entry{ set.option, set.choice, fate, 0 };
        for (const ext_look_choice& shown : look)
        {
            // A choice is of one option: where the look has it, it stands with its own.
            if (!entry.optionId && shown.choice == set.choice) entry.optionId = shown.option;
            if (entry.optionId && shown.option == entry.optionId) entry.shownChoice = shown.choice;
        }
        return entry;
    }

    uint32_t __cdecl ApiGetSet(uint64_t subject, WXL_LookEntry* out, uint32_t capacity)
    {
        if (!Allowed("GetSet")) return 0;
        if (!out || !capacity) return cl::List(subject, nullptr, nullptr, 0);
        ext_look_choice list[WXL_LOOK_MAX_CHOICES] = {};
        uint32_t        fates[WXL_LOOK_MAX_CHOICES] = {};
        const uint32_t  count   = cl::List(subject, list, fates, WXL_LOOK_MAX_CHOICES);
        const uint32_t  written = std::min({ count, capacity, uint32_t(WXL_LOOK_MAX_CHOICES) });
        const std::vector<ext_look_choice> look = count ? LookOf(subject) : std::vector<ext_look_choice>();
        for (uint32_t i = 0; i < written; ++i) out[i] = EntryOf(list[i], fates[i], look);
        return count;
    }

    uint32_t __cdecl ApiGetShown(uint64_t subject, WXL_LookChoice* out, uint32_t capacity)
    {
        if (!Allowed("GetShown")) return 0;
        if (!out || !capacity) return cl::Shown(subject, nullptr, 0);
        const std::vector<ext_look_choice> look = LookOf(subject);
        for (size_t i = 0; i < look.size() && i < capacity; ++i) out[i] = WXL_LookChoice{ look[i].option, look[i].choice };
        return uint32_t(look.size());
    }

    int __cdecl ApiGetState(uint64_t subject, WXL_LookState* out, uint32_t outSize)
    {
        if (!Allowed("GetState") || !out || !outSize) return 0;
        ext_look_state now;
        if (!cl::State(subject, now)) return 0;
        WXL_LookState state{};
        state.revision      = now.revision;
        state.shownRevision = now.shown_revision;
        // The client's own count is 0 while nobody of the subject is there; the list's is not.
        state.setCount = cl::List(subject, nullptr, nullptr, 0);
        if (state.setCount) state.flags |= WXL_LOOK_STATE_SET;
        if (now.drawn)
        {
            state.flags |= WXL_LOOK_STATE_CHARACTER;
            state.race = now.race, state.sex = now.sex, state.classId = now.class_id;
        }
        if (now.drawn && now.newer)
        {
            state.flags |= WXL_LOOK_STATE_RETAIL;
            if (now.shown_revision == now.revision) state.flags |= WXL_LOOK_STATE_READY;
            state.chrModel  = now.model;
            state.keptCount = now.kept_count;
        }
        std::memcpy(out, &state, std::min<size_t>(outSize, sizeof state));
        return 1;
    }

    // ---- the listeners ----

    uint32_t __cdecl ApiListen(WXL_LookShownFn shown, void* user)
    {
        if (!Allowed("Listen") || !shown) return 0;
        const owners::Id owner = owners::Current();
        if (g_listeners.size() >= kMaxListeners)
        {
            WLOG_WARN("looks: '%s' asked for one listener too many (%zu at most)", owners::Name(owner), kMaxListeners);
            return 0;
        }
        g_listeners.push_back(Listener{ g_nextToken, owner, shown, user });
        return g_nextToken++;
    }

    void __cdecl ApiUnlisten(uint32_t token)
    {
        if (!Allowed("Unlisten")) return;
        std::erase_if(g_listeners, [token](const Listener& held) { return held.token == token; });
    }

    struct Telling
    {
        Listener listener;
        uint64_t subject;
        uint32_t revision;
    };

    /// An exception ends here and goes on as the fault the owners' guard catches.
    void CallListener(void* context)
    {
        const auto& t = *static_cast<const Telling*>(context);
        wxl::detail::Boundary([&t] { t.listener.fn(t.subject, t.revision, t.listener.user); });
    }

    /// A character shows a look whole. Those listening as the call begins are told, each looked for again right
    /// before: one taken off by a listener called before it is not called, one added meanwhile hears the next look.
    void OnShown(uint64_t subject, uint32_t revision)
    {
        std::vector<uint32_t> tokens;
        for (const Listener& held : g_listeners) tokens.push_back(held.token);
        for (const uint32_t token : tokens)
        {
            const auto held = std::find_if(g_listeners.begin(), g_listeners.end(),
                                           [token](const Listener& l) { return l.token == token; });
            if (held == g_listeners.end()) continue;
            Telling telling{ *held, subject, revision };
            owners::Call(telling.listener.owner, "a listener of looks shown", &CallListener, &telling);
        }
    }

    uint32_t DropOwner(owners::Id owner)
    {
        return uint32_t(std::erase_if(g_listeners, [owner](const Listener& held) { return held.owner == owner; }));
    }

    const WXL_CharacterLookApi g_api = {
        sizeof(WXL_CharacterLookApi), WXL_CHARACTER_LOOK_API_VERSION, &ApiSet,      &ApiClear,  &ApiClearAll,
        &ApiGetSet,                   &ApiGetShown,                   &ApiGetState, &ApiListen, &ApiUnlisten,
    };
}

namespace wxl::host
{
    bool PublishLooks()
    {
        if (!client::g_looks) return false;
        g_serving = true;
        owners::OnDisable("look listeners", &DropOwner);
        cl::SetShown(&OnShown);
        runtime::extensions::PublishInterface(WXL_CHARACTER_LOOK_API_NAME, WXL_CHARACTER_LOOK_API_VERSION,
                                              const_cast<WXL_CharacterLookApi*>(&g_api));
        return true;
    }

    void WithdrawLooks()
    {
        if (!g_serving) return;
        g_serving = false;
        cl::SetShown(nullptr);
        g_listeners.clear();
        g_subjects.clear();
    }
}
