// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.characters service over a 64-bit client's "characters" table: the client knows one of each, a function for the list, one
// for the answers, an order, a limit, a look; the host has several extensions share them.
//
// The list. The client tells a state inside another when a function asks for the list again. Told straight on, the second extension
// would hear that later state before the one it comes from. So a state is copied and put behind those that wait, and the outermost
// call tells them one after the other before it goes back into the client. The client counts the depth of its calls to stop
// a function that asks at each failure; here that depth is never reached, so the host counts the states of one outermost call.
//
// The answers are told straight on, one inside the other: the client waits for what is answered to a refusal.
//
// Who holds what. The client has a function of the host only while an extension listens: a list function changes an event of the
// scripts. An order and a limit stay with the client when their extension ends. The client says of the order that taking it back
// loses the character last played, which it keeps as a place; a limit taken back would refuse a longer list whole.
//
// An extension can end inside a call the client is in, where nothing is to be asked of it. So its end is a note, and the client is
// told from its frame: the function no one needs, and the look of a creation.
//
// The end of the login is the client's whole: it runs scripts and tells the two functions inside the call, or puts the work off by
// itself. Nothing is kept here for it.

#include "host/Bridges.hpp"

#include "common/Log.hpp"
#include "common/Standing.hpp"
#include "host/ClientTables.hpp"
#include "host/Listeners.hpp"
#include "runtime/Owners.hpp"
#include "runtime/extensions/Services.hpp"
#include "runtime/script/Interface.hpp"
#include "wxl/abi/Characters.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <deque>
#include <string>
#include <utility>
#include <vector>

namespace
{
    namespace client = wxl::host::client;
    namespace cc     = wxl::host::client::characters;
    namespace owners = wxl::runtime::owners;

    static_assert(cc::kAsked == WXL_CHARACTERS_ASKED && cc::kArrived == WXL_CHARACTERS_ARRIVED && cc::kFailed == WXL_CHARACTERS_FAILED &&
                  cc::kChanged == WXL_CHARACTERS_CHANGED && cc::kEmptied == WXL_CHARACTERS_EMPTIED && cc::kShown == WXL_CHARACTERS_SHOWN);
    static_assert(cc::kCreation == WXL_CHARACTER_CREATION && cc::kDeletion == WXL_CHARACTER_DELETION &&
                  cc::kCustomization == WXL_CHARACTER_CUSTOMIZATION && cc::kRace == WXL_CHARACTER_RACE && cc::kFaction == WXL_CHARACTER_FACTION);
    static_assert(cc::kRefused == WXL_CHARACTER_REFUSED && cc::kDone == WXL_CHARACTER_DONE && cc::kEnded == WXL_CHARACTER_ENDED);
    static_assert(cc::kMost == WXL_CHARACTERS_MAX && cc::kStockLimit == WXL_CHARACTERS_STOCK && cc::kLookBytes == sizeof WXL_Character::look);

    /// The most states told for one outermost call of the client.
    constexpr int kStatesMost = 8;

    bool g_serving = false;

    wxl::host::Listeners<WXL_CharacterListFn>   g_lists;
    wxl::host::Listeners<WXL_CharacterAnswerFn> g_answers;
    bool                                        g_listSet = false, g_answerSet = false; ///< what the client has

    uint32_t   g_limit     = cc::kStockLimit; ///< the largest asked
    owners::Id g_lookOwner = owners::kCore;   ///< whose look the client has
    bool       g_lookSet = false, g_lookEnded = false;

    /// Whether the caller may go on: the main thread, an extension that runs.
    bool May(const char* what)
    {
        const char* const why = wxl::runtime::iface::Refusal();
        if (!why) return g_serving && owners::Running(owners::Current());
        WLOG_WARN("characters: %s called by '%s' %s: refused", what, owners::Name(owners::Current()), why);
        return false;
    }

    // ---- the list ------------------------------------------------------------------------------------------------

    /// One state, with a copy of all the client told of it.
    struct State
    {
        WXL_CharacterList          list;
        std::string                account;
        std::deque<std::string>    names; ///< one that is added moves none
        std::vector<WXL_Character> characters;
    };
    std::deque<State>     g_waiting;
    wxl::stack::Outermost g_telling;

    WXL_Character Copied(const ext_character& from, const char* name)
    {
        WXL_Character to{};
        to.structSize = sizeof to;
        to.map        = from.map;
        to.guid       = from.guid;
        to.name       = name;
        to.zone       = from.zone;
        to.guild      = from.guild;
        to.flags      = from.flags;
        to.customize  = from.customize;
        to.race       = from.race;
        to.classId    = from.class_id;
        to.sex        = from.sex;
        to.level      = from.level;
        to.firstLogin = from.first_login;
        std::memcpy(to.look, from.look, sizeof to.look);
        return to;
    }

    /// Puts what the client told behind the states that wait.
    void Keep(const ext_character_list& told)
    {
        State& state  = g_waiting.emplace_back();
        state.account = told.account ? told.account : "";
        for (uint32_t i = 0; told.characters && i < told.count; ++i)
        {
            const auto& from = *reinterpret_cast<const ext_character*>(reinterpret_cast<const char*>(told.characters) + size_t(i) * told.character_size);
            state.names.emplace_back(from.name ? from.name : "");
            state.characters.push_back(Copied(from, state.names.back().c_str()));
        }
        WXL_CharacterList& list = state.list;
        list                    = {};
        list.structSize         = sizeof list;
        list.state              = told.state;
        list.characters         = state.characters.empty() ? nullptr : state.characters.data();
        list.count              = static_cast<uint32_t>(state.characters.size());
        list.characterSize      = sizeof(WXL_Character);
        list.code               = told.code;
        list.region             = told.region;
        list.battlegroup        = told.battlegroup;
        list.realm              = told.realm;
        list.account            = state.account.c_str();
    }

    void TellList(const ext_character_list& told, bool first)
    {
        static int s_states = 0; // of the outermost call that runs
        if (first)
        {
            s_states = 0;
            // A script error jumped over the telling of the first: those behind it are still to be told. The functions behind the one
            // that raised it do not hear that one state.
            if (!g_waiting.empty()) g_waiting.pop_front();
        }
        if (++s_states > kStatesMost)
        {
            if (s_states == kStatesMost + 1)
                WLOG_WARN("characters: the list is asked for again and again from inside its own notice: the states after the first %d are not told", kStatesMost);
            return;
        }
        Keep(told);
        if (!first) return;
        while (!g_waiting.empty())
        {
            const WXL_CharacterList* const list = &g_waiting.front().list; // one added behind it moves it not
            g_lists.Each("WXL_CharacterListFn", [list](WXL_CharacterListFn fn, void* user) { fn(user, list); });
            g_waiting.pop_front();
        }
    }

    void OnClientList(const ext_character_list* told)
    {
        if (told && g_serving) g_telling.Around([told](bool first) { TellList(*told, first); });
    }

    // ---- the answers ---------------------------------------------------------------------------------------------

    int OnClientAnswer(const ext_character_answer* told)
    {
        if (!told || !g_serving) return 0;
        const WXL_CharacterAnswer answer = { sizeof answer, told->what, told->guid, told->token, told->code, told->result };
        bool                      shown  = false;
        g_answers.Each("WXL_CharacterAnswerFn", [&](WXL_CharacterAnswerFn fn, void* user) {
            const WXL_CharacterAnswer each = answer; // each its own: what one writes there is not told to the next
            if (fn(user, &each)) shown = true;
        });
        return shown ? 1 : 0;
    }

    /// Gives the client a function while an extension listens, and takes it back when none does.
    void Sync()
    {
        if (g_lists.Any() != g_listSet && cc::SetList(g_listSet ? nullptr : &OnClientList)) g_listSet = !g_listSet;
        if (g_answers.Any() != g_answerSet && cc::SetAnswer(g_answerSet ? nullptr : &OnClientAnswer)) g_answerSet = !g_answerSet;
        if (g_lookEnded && cc::SetCreationLook(nullptr, 0)) g_lookEnded = g_lookSet = false;
    }

    // ---- the table -----------------------------------------------------------------------------------------------

    int __cdecl OnList(WXL_CharacterListFn fn, void* user)
    {
        if (!fn) return WXL_E_INVALID_ARGUMENT;
        if (!May("OnList")) return WXL_E_DENIED;
        g_lists.Add(owners::Current(), fn, user);
        Sync();
        return WXL_OK;
    }

    int __cdecl SetOrder(const uint64_t* guids, uint32_t count)
    {
        if ((count && !guids) || count > cc::kMost) return WXL_E_INVALID_ARGUMENT;
        if (!May("SetOrder")) return WXL_E_DENIED;
        // Read here first: an array that cannot be read is the extension's fault, not the client's.
        const std::vector<uint64_t> own(guids, guids + count);
        return cc::SetOrder(own.data(), count) ? WXL_OK : WXL_E_DENIED;
    }

    int __cdecl SetLimit(uint32_t most)
    {
        if (most < cc::kStockLimit || most > cc::kMost) return WXL_E_INVALID_ARGUMENT;
        if (!May("SetLimit")) return WXL_E_DENIED;
        if (most <= g_limit) return WXL_OK;
        if (!cc::SetLimit(most)) return WXL_E_DENIED;
        g_limit = most;
        return WXL_OK;
    }

    int __cdecl OnAnswer(WXL_CharacterAnswerFn fn, void* user)
    {
        if (!fn) return WXL_E_INVALID_ARGUMENT;
        if (!May("OnAnswer")) return WXL_E_DENIED;
        g_answers.Add(owners::Current(), fn, user);
        Sync();
        return WXL_OK;
    }

    int __cdecl SetCreationLook(const uint8_t* look, uint32_t mask)
    {
        if ((mask && !look) || mask >> cc::kLookBytes) return WXL_E_INVALID_ARGUMENT;
        if (!May("SetCreationLook")) return WXL_E_DENIED;
        const owners::Id owner = owners::Current();
        uint8_t          own[cc::kLookBytes]{};
        if (mask) std::copy_n(look, cc::kLookBytes, own);
        else if (!g_lookSet || g_lookOwner != owner) return WXL_OK; // another's, or none
        if (!cc::SetCreationLook(own, mask)) return WXL_E_DENIED;
        g_lookSet   = mask != 0;
        g_lookOwner = owner;
        g_lookEnded = false;
        return WXL_OK;
    }

    int __cdecl CheckName(const char* name, uint32_t* code, const char** token)
    {
        if (!name) return WXL_E_INVALID_ARGUMENT;
        if (!May("CheckName")) return WXL_E_DENIED;
        const std::string own      = name;
        uint32_t          said     = 0;
        const char*       textName = nullptr;
        if (!cc::CheckName(own.c_str(), &said, &textName)) return WXL_E_NOT_FOUND;
        if (code) *code = said;
        if (token) *token = textName;
        return WXL_OK;
    }

    int __cdecl EndConnection()
    {
        if (!May("EndConnection")) return WXL_E_DENIED;
        if (!cc::HasEnd()) return WXL_E_UNSUPPORTED;
        return cc::EndConnection() ? WXL_OK : WXL_E_DENIED;
    }

    uint32_t DropLook(owners::Id owner)
    {
        if (!g_lookSet || g_lookEnded || g_lookOwner != owner) return 0;
        g_lookEnded = true;
        return 1;
    }

    const WXL_CharactersApi g_api = { sizeof(WXL_CharactersApi), WXL_CHARACTERS_API_VERSION, &OnList, &SetOrder, &SetLimit, &OnAnswer,
                                      &SetCreationLook, &CheckName, &EndConnection };
}

namespace wxl::host
{
    bool PublishCharacters()
    {
        if (!client::g_characters) return false;
        g_serving = true;
        owners::OnDisable("character list listeners", [](owners::Id owner) { return g_lists.Drop(owner); });
        owners::OnDisable("character answer listeners", [](owners::Id owner) { return g_answers.Drop(owner); });
        owners::OnDisable("looks of a creation", &DropLook);
        // It ends before EndConnection for a client that has it not: what an extension asks at its start.
        static WXL_CharactersApi table = g_api;
        if (!cc::HasEnd()) table.structSize = offsetof(WXL_CharactersApi, EndConnection);
        runtime::extensions::PublishInterface(WXL_CHARACTERS_API_NAME, WXL_CHARACTERS_API_VERSION, &table);
        return true;
    }

    void CharactersFrame()
    {
        if (g_serving) Sync();
    }

    void WithdrawCharacters()
    {
        if (!g_serving) return;
        g_lists.Clear();
        g_answers.Clear();
        g_lookEnded = g_lookSet;
        Sync();
        g_serving = false;
    }
}
