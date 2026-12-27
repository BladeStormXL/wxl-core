// SPDX-License-Identifier: GPL-3.0-or-later
// The script functions wxl.drawing asks on a 64-bit client (DrawingBridge.cpp), as one text: plain Lua 5.1 of the client, so a
// test runs the same text in the Lua of the 32-bit one.

#pragma once

namespace wxl::host
{
    // Each writes its answer, a number, in out[1], and nothing when it has none. They take what they use before any addon
    // runs. The first tells a combat by what the client holds its protected frames by, not by the state of the player, which
    // changes just before or after it: 1 while a script may not change them, 0 else. The second is the level of a frame, by
    // the method of its type.
    inline constexpr const char* kDrawingSteps = R"lua(
local InCombatLockdown, getmetatable, rawget, type = InCombatLockdown, getmetatable, rawget, type
WXL_DrawingSteps = {
    function(out)
        if type(InCombatLockdown) ~= "function" then return end
        local locked = InCombatLockdown() and 1 or 0
        out[1] = locked
    end,
    function(out, frame)
        local meta = getmetatable(frame)
        local index = type(meta) == "table" and rawget(meta, "__index")
        local read = type(index) == "table" and rawget(index, "GetFrameLevel")
        if type(read) ~= "function" then return end
        local level = read(frame)
        out[1] = level
    end,
}
)lua";
}
