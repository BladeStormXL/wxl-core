// SPDX-License-Identifier: GPL-3.0-or-later
// The script functions the words of the interface files use on a 64-bit client (XmlBridge.cpp), as one text: what they do is
// plain Lua 5.1 of the client, so a test runs the same text in the Lua of the 32-bit one.

#pragma once

namespace wxl::host
{
    // Each writes its answer in out[1]. They take what they use before any addon runs, and read and write raw.
    // An answer is written from a local made after the last read, never as a constant: the client marks a value with
    // the taint of the code when it goes through a register, and stores a constant of the source with none.
    // The nil read last is an answer too: one an addon wrote tells its taint to who reads it.
    // getmetatable answers what a `__metatable` hides behind: such a table is not walked further.
    // The last one calls a method. Asked to, it catches the error the method raises and hands it out in out[2], its text in
    // out[3], both written after the method: the taint the error was raised under goes with them.
    inline constexpr const char* kXmlSteps = R"lua(
local rawget, rawset, rawequal, next, type, getmetatable, pcall = rawget, rawset, rawequal, next, type, getmetatable, pcall
WXL_XmlSteps = {
    function(out, t, key)
        local value = rawget(t, key)
        out[1] = value
    end,
    function(out, t, key)
        local value
        for hop = 1, 8 do
            value = rawget(t, key)
            if type(value) ~= "nil" then break end
            local meta = getmetatable(t)
            if type(meta) ~= "table" then break end
            t = rawget(meta, "__index")
            if type(t) ~= "table" then break end
        end
        out[1] = value
    end,
    function(out, t, from, keep)
        local count = 0
        for key, value in next, from do
            if not keep or type(rawget(t, key)) == "nil" then
                rawset(t, key, value)
                count = count + 1
            end
        end
        local answer = count + 0
        out[1] = answer
    end,
    function(out, t, field, value, once)
        local array = rawget(t, field)
        if type(array) ~= "table" then
            array = {}
            rawset(t, field, array)
        end
        if type(value) == "nil" then return end
        local count, answer = #array
        if once then
            for i = 1, count do
                if rawequal(rawget(array, i), value) then
                    answer = 0
                    out[1] = answer
                    return
                end
            end
        end
        rawset(array, count + 1, value)
        answer = 1
        out[1] = answer
    end,
    function(out, t, name, ofType, catches, ...)
        local method, answer
        if not ofType then method = rawget(t, name) end
        if type(method) ~= "function" then
            local meta = getmetatable(t)
            local index = type(meta) == "table" and rawget(meta, "__index")
            method = type(index) == "table" and rawget(index, name)
        end
        answer = 0
        out[1] = answer
        if type(method) ~= "function" then return end
        if catches then
            local ran, text = pcall(method, t, ...)
            if not ran then
                local raised = not ran
                out[2], out[3] = raised, text
                return
            end
        else
            method(t, ...)
        end
        answer = 1
        out[1] = answer
    end,
}
)lua";
}
