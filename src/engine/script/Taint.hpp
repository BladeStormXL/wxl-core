// SPDX-License-Identifier: GPL-3.0-or-later
// The client's taint of the running script code, set aside while the core writes or runs its own.
//
// lua_tainted (0x00D4139C) names whose code runs, null for the client's own; lua_taintexpected (0x00D413A0) counts
// the native scopes open; lua_taintedclosure (0x00D413A4) marks a tainted closure being called. Every value pushed
// takes lua_tainted as its taint, and a global keeps the taint of the value written into it: LoadAddOn (0x005F80B0)
// sets lua_tainted to the addon's name around its FrameXML_CreateFrames (0x00814340), so what is written there
// without this scope belongs to that addon. FrameScript_Execute (0x00819210) clears lua_tainted for a null taint
// only while the mark is not set, and reads of tainted values raise it only then.

#pragma once

#include "wxl/game/Binding.hpp"
#include "wxl/offsets/free/L.hpp"

#include <cstdint>

namespace wxl::script::taint
{
    struct State
    {
        const char* tainted  = nullptr;
        int32_t     expected = 0;
        int32_t     closure  = 0;
    };

    inline State Now()
    {
        namespace off = wxl::offsets;
        return State{ wxl::game::Read<const char*>(off::lua_tainted), wxl::game::Read<int32_t>(off::lua_taintexpected),
                      wxl::game::Read<int32_t>(off::lua_taintedclosure) };
    }

    inline void Set(const State& state)
    {
        namespace off = wxl::offsets;
        wxl::game::Write<const char*>(off::lua_tainted, state.tainted);
        wxl::game::Write<int32_t>(off::lua_taintexpected, state.expected);
        wxl::game::Write<int32_t>(off::lua_taintedclosure, state.closure);
    }

    /// The core's own registrations and chunks: no taint and no mark while it lives, then the three globals exactly
    /// as it found them, whatever the code inside left (a script error leaves a native scope open).
    class Own
    {
    public:
        Own() : m_found(Now()) { Set(State{ nullptr, m_found.expected, 0 }); }
        ~Own() { Set(m_found); }
        Own(const Own&)            = delete;
        Own& operator=(const Own&) = delete;

    private:
        State m_found;
    };
}
