// SPDX-License-Identifier: GPL-3.0-or-later
// A scope in which the script state's collector runs no step, for the values the core makes for itself.
//
// Every function of Lua that makes a value runs the collection step that is due first (luaC_step 0x0085B950, when
// totalbytes has reached GCthreshold: lua_newuserdata 0x0084F0F0 at 0x0084F0F7 reads l_G at lua_State + 0x14, then
// totalbytes at global_State + 0x44 and GCthreshold at + 0x40). A step may run a finalizer a script wrote (GCTM
// 0x0085B300), which may raise, call any function and leave lua_tainted set. lua_gc with LUA_GCSTOP puts the
// threshold out of reach (0x0084ED50: `mov esi, [ebx+0x14]`, then case 0 at 0x0084ED74 `mov [esi+0x40], 0xFFFFFFFD`).
// The scope does the same, and puts back the exact value it found, not totalbytes as LUA_GCRESTART does (0x0084ED7F):
// the collector keeps its pace, and the step that came due meanwhile runs at the next allocation of a script.
//
// Nothing of a script and nothing of an extension runs while one is in place: only pushes, raw table writes and
// references. The one error that can jump out of them is Lua's memory error, and a jump runs no destructor: the
// record of the scope is a static one, and Settle, called where the core is entered from the client (a script
// function, a kept function's call, an interface load, the end of the state), puts the threshold back then.

#pragma once

#include "wxl/game/Binding.hpp"

#include <cstdint>

namespace wxl::script::collector
{
    constexpr uintptr_t kGlobalState  = 0x14;       // lua_State::l_G
    constexpr uintptr_t kGcThreshold  = 0x40;       // global_State::GCthreshold
    constexpr uint32_t  kOutOfReach   = 0xFFFFFFFD; // what lua_gc sets for LUA_GCSTOP

    struct Open
    {
        uint32_t* threshold = nullptr;
        uint32_t  found     = 0;
        int       depth     = 0;
    };
    inline Open g_open;

    /// Puts back the threshold a scope left out of reach when an error jumped over it.
    inline void Settle()
    {
        if (!g_open.depth) return;
        *g_open.threshold = g_open.found;
        g_open.depth      = 0;
    }

    /// The place of the threshold in the state's globals.
    inline uint32_t* ThresholdOf(void* state)
    {
        return reinterpret_cast<uint32_t*>(wxl::game::Read<uintptr_t>(reinterpret_cast<uintptr_t>(state) + kGlobalState) + kGcThreshold);
    }

    /// Forgets a scope left open in a state that is gone.
    inline void Forget() { g_open = Open{}; }

    class NoStep
    {
    public:
        explicit NoStep(void* state)
        {
            if (g_open.depth++ != 0) return;
            g_open.threshold  = ThresholdOf(state);
            g_open.found      = *g_open.threshold;
            *g_open.threshold = kOutOfReach;
        }
        ~NoStep() { End(); }
        NoStep(const NoStep&)            = delete;
        NoStep& operator=(const NoStep&) = delete;

        /// Ends the scope before the object does, ahead of a call that leaves by a jump.
        void End()
        {
            if (m_ended) return;
            m_ended = true;
            if (g_open.depth > 0 && --g_open.depth == 0) *g_open.threshold = g_open.found;
        }

    private:
        bool m_ended = false;
    };

    /// The same around code that runs scripts and ends in a protected call: no step runs by itself until the scope ends, so
    /// no finalizer that came due before is run by that code. A script that asks for a collection has it (lua_gc writes a
    /// threshold of its own), and the scope then leaves the threshold as it is. The record is the object's own: Settle, which
    /// each call of the core from such a script makes, does not end it. A fault that unwinds over it is the guard's to repair:
    /// what was found is noted there as each call of an extension begins (owners::SetPlace).
    class Stopped
    {
    public:
        explicit Stopped(void* state) : m_threshold(ThresholdOf(state)), m_found(*m_threshold)
        {
            *m_threshold = kOutOfReach;
        }
        /// `alive`: the state is still the one the scope began in; else nothing of it is touched.
        void End(bool alive)
        {
            if (alive && *m_threshold == kOutOfReach) *m_threshold = m_found;
        }

    private:
        uint32_t* m_threshold;
        uint32_t  m_found;
    };
}
