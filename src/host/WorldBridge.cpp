// SPDX-License-Identifier: GPL-3.0-or-later
// OnWorldEnter and OnWorldLeave over a 64-bit client's world of entities, through a table of the host's own. The
// client tells a world as soon as it exists, frames before the player of this client is complete in it: OnWorldEnter
// waits for that player and is raised once for each world. OnWorldLeave is raised once for each OnWorldEnter, when the
// client leaves the world, with the map still loaded; a world the player never came into raises nothing, and neither
// does a player that leaves and comes back inside the same world.
//
// The client calls the function below unguarded, like every function of the host: each handler runs under its owner's
// guard, and a fault of the host's own code ends the client.

#include "host/Bridges.hpp"

#include "common/Standing.hpp"
#include "engine/events/Event.hpp"
#include "host/ClientTables.hpp"

namespace
{
    namespace ev    = wxl::events;
    namespace world = wxl::host::client::world;

    bool     g_entered = false; ///< OnWorldEnter was raised and its OnWorldLeave is still to come
    bool     g_over    = false; ///< the last OnWorldLeave is behind: nothing is raised again
    uint32_t g_map     = 0;     ///< the map of the OnWorldEnter raised

    wxl::stack::Outermost g_inside; ///< a call of OnLife on the stack

    void RaiseLeave()
    {
        if (!g_entered) return;
        g_entered = false;
        const ev::WorldLeaveArgs leave{ g_map };
        ev::Emit<ev::Event::OnWorldLeave>(leave);
    }

    void Raise(uint32_t event, uint32_t mapId, bool self)
    {
        if (event == world::kEnter && self && !g_entered)
        {
            g_entered = true;
            g_map     = mapId;
            const ev::WorldEnterArgs enter{ mapId };
            ev::Emit<ev::Event::OnWorldEnter>(enter);
        }
        else if (event == world::kWorldLeave)
            RaiseLeave();
    }

    void OnLife(uint32_t event, uint32_t mapId, bool self)
    {
        if (!g_over) g_inside.Around([&](bool) { Raise(event, mapId, self); });
    }
}

namespace wxl::host
{
    bool WatchWorld() { return world::Watch("wxl-core", &OnLife); }

    void LeaveWorld()
    {
        g_over = true;
        RaiseLeave();
    }

    void WithdrawWorld()
    {
        g_over = true;
        // Inside one of its own callbacks the table stays open: the client closes what is left at its end.
        if (!g_inside.Stands()) world::Close();
    }
}
