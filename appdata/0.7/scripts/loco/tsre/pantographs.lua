-- A loco's pantographs (task driving 02): two at least, four at most, each
-- raised and lowered over its ORTSPantographs ( Pantograph ( Delay ) )
-- time, with Open Rails' sounds.
--
-- In the state: s.pantographs, { state, time, delay, missing } each, state
-- down, raising, up or lowering. A missing one (c.pantographsMissing[i]: a
-- MaSzyna car without it, tsre.fiz) stays down and gives no values; its
-- commands still give their result, for the train's other units (the
-- unit's car that has it).

local util = require "tsre.util"

local sound = util.sound

local M = {}

local UP_SOUND = { 45, 66, 169, 171 }
local DOWN_SOUND = { 46, 67, 170, 172 }
local ORDER = { down = 0, lowering = 1, raising = 2, up = 3 }

-- Its config read from an ENG (tsre.eng), then set up.
function M.init(s, vehicle)
    require("tsre.eng").pantographs(s.config, vehicle)
    M.setup(s)
end

-- Its state, from s.config (task maszyna 03: from any source): a
-- pantograph for each of c.pantographDelays (s).
function M.setup(s)
    s.pantographs = {}
    local missing = s.config.pantographsMissing or {}
    for i, delay in ipairs(s.config.pantographDelays) do
        s.pantographs[i] = { state = "down", time = 0, delay = delay, missing = missing[i] == true }
    end
end

-- The highest pantograph's state.
function M.state(s)
    local best = "down"
    for _, p in ipairs(s.pantographs) do
        if ORDER[p.state] > ORDER[best] then best = p.state end
    end
    return best
end

-- Pantograph i raised or lowered; whether it began to move.
function M.raise(s, i, up)
    local p = s.pantographs[i]
    if not p or p.missing then return false end
    if up and (p.state == "down" or p.state == "lowering") then
        p.state = "raising"
        sound(UP_SOUND[i])
        sound(47)
        return true
    elseif not up and (p.state == "up" or p.state == "raising") then
        p.state = "lowering"
        sound(DOWN_SOUND[i])
        sound(47)
        return true
    end
    return false
end

-- Pantograph i up at once.
function M.up(s, i)
    local p = s.pantographs[i]
    if p.missing then return end
    p.state, p.time = "up", p.delay
end

function M.step(s, dt)
    for _, p in ipairs(s.pantographs) do
        if p.state == "raising" then
            p.time = p.time + dt
            if p.time >= p.delay then
                p.time = p.delay
                p.state = "up"
            end
        elseif p.state == "lowering" then
            p.time = p.time - dt
            if p.time <= 0 then
                p.time = 0
                p.state = "down"
            end
        end
    end
end

-- Its first pantograph that is not missing (1 without any): the one a hot
-- start raises.
function M.first(s)
    for i, p in ipairs(s.pantographs) do
        if not p.missing then return i end
    end
    return 1
end

-- Whether pantograph i is wanted up: raising or up; a missing one, as its
-- commands last left it (`wanted`, as a cab's switch stands).
function M.wanted(s, i)
    local p = s.pantographs[i]
    if p == nil then return false end
    if p.missing then return p.wanted == true end
    return p.state == "raising" or p.state == "up"
end

-- pantograph1 to pantograph4: up, down or toggle; the other units given
-- which.
M.commands = {}
for i = 1, 4 do
    M.commands["pantograph" .. i] = function(s, value)
        local p = s.pantographs[i]
        local up = util.switched(value, M.wanted(s, i))
        if p ~= nil and p.missing then p.wanted = up end
        M.raise(s, i, up)
        return up
    end
end

function M.values(s, o)
    for i, p in ipairs(s.pantographs) do
        if not p.missing then
            o["pantograph" .. i] = p.state == "raising" or p.state == "up"
            o["pantograph" .. i .. "State"] = p.state
        end
    end
    o.pantographs = M.state(s)
end

return M
