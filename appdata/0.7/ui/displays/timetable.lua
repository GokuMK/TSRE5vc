-- TSRE's timetable book (timetable.rml): the Polish railways' driver's
-- timetable as printed, a header row, then the stations; pages split by
-- their rows' heights, the one holding the train's current stop shown.
-- Its rows MaSzyna's table generator's (displays.maszyna_table), its data
-- `display` (TSRE's). Documents share one Lua state, so the globals are
-- named timetable...

-- The columns' lines, from the table's left at 50 (where MaSzyna's cabs
-- print them on their 900x1274 page): line number, km, line speeds Vp | VL,
-- station, tracks, arrival and departure, running times, traction (locos,
-- load and line speed, length and braking %).
local X = { 50, 95, 174, 259, 549, 626, 666, 726, 786, 850 }
local TOP = 75
-- The page's room for rows (the table's 1224 px less its offset).
local ROOM = 1149
local HEADER = 40

local common = require "displays.common"
local tables = require "displays.maszyna_table"
local escape, hline, vline, text = common.escape, tables.hline, tables.vline, tables.text

local function header(add, y)
    local h = HEADER
    add(hline(X[1], X[10], y))
    -- "Godzina" spans the times and the running times: no line between.
    for _, x in ipairs({ X[1], X[2], X[4], X[5], X[7], X[8], X[9], X[10] }) do add(vline(x, y, y + h)) end
    add(vline(X[3], y, y + h, 3))
    add(vline(math.floor((X[3] + X[4]) / 2), y, y + h))
    add(hline(X[7], X[8], y + math.floor(h / 3)))
    add(hline(X[7], X[8], y + math.floor(h * 2 / 3)))
    add(hline(X[8], X[10], y + math.floor(h / 2)))
    add(text("head14", X[1], y + 4, X[2] - X[1], "Nr<br/>linii", true))
    add(text("head20", X[2], y + 8, X[3] - X[2], "Km", true))
    local q1, q3 = math.floor((X[3] * 3 + X[4]) / 4), math.floor((X[3] + X[4] * 3) / 4)
    add(text("head20", q1 - 10, y + 8, 20, "V<span class=\"small\">P</span>", true))
    add(text("head20", q3 - 10, y + 8, 20, "V<span class=\"small\">L</span>", true))
    add(text("head20", X[4], y + 8, X[5] - X[4], "Stacja", true))
    add(text("head20", X[5], y + 8, X[7] - X[5], "Godzina", true))
    for i = 1, 3 do
        add(text("small", X[7], y + math.floor(h * (2 * i - 1) / 6) - 7, X[8] - X[7], "Lok " .. string.rep("I", i), true))
    end
    add(text("small", X[8], y + 2, X[9] - X[8], "Obc. Lok.", true))
    add(text("head14", X[8], y + 22, X[9] - X[8], "Vmax", true))
    add(text("small", X[9], y + 2, X[10] - X[9], "Dł. Poc.", true))
    add(text("head14", X[9], y + 22, X[10] - X[9], "%", true))
    return y + h
end

function timetableUpdate(event, document)
    local train = tables.train()
    if not train then return end
    local key = train.number .. "|" .. train.name .. "|" .. train.origin .. "|" .. train.destination .. "|"
                .. tables.stopsKey(train)
    if document:GetAttribute("timetable-key") == key then return end
    document:SetAttribute("timetable-key", key)
    local title = document:GetElementById("title")
    local pageNo = document:GetElementById("page-no")
    local box = document:GetElementById("table")
    if #train.stops == 0 then
        if title then title.inner_rml = "" end
        if pageNo then pageNo.inner_rml = "" end
        if box then box.inner_rml = "" end
        return
    end
    local starts = tables.pages(#train.stops, ROOM, HEADER, HEADER)
    -- The stop the book is open at: the first not passed (where it stands
    -- or runs to).
    local at = tables.firstOpen(train) or #train.stops
    local page = 1
    for p, first in ipairs(starts) do
        if first <= at then page = p end
    end
    local first = starts[page]
    local last = (starts[page + 1] or (#train.stops + 1)) - 1
    if title then
        -- its name in capitals (CSS: Lua's upper() leaves letters like ł)
        local name = train.name ~= "" and (' <span class="upper">' .. escape(train.name) .. '</span>') or ""
        title.inner_rml = escape(train.number) .. name .. escape(" Relacja " .. train.origin .. " - " .. train.destination)
    end
    if pageNo then pageNo.inner_rml = tostring(page) end
    local out = {}
    local function add(s) out[#out + 1] = s end
    header(add, TOP)
    if box then box.inner_rml = table.concat(out) .. tables.rows(train, X, first, last, TOP + HEADER, math.huge) end
end
