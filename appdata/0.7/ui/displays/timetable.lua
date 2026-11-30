-- TSRE's timetable book (timetable.rml): the Polish railways' driver's
-- timetable as printed, a header row, then the stations; pages split by
-- their rows' heights, the one holding the train's current stop shown.
-- Documents share one Lua state, so the globals are named timetable...

-- The columns' lines, from the table's left at 50 (where MaSzyna's cabs
-- print them on their 900x1274 page): line number, km, line speeds Vp | VL,
-- station, tracks, arrival and departure, running times, traction (locos,
-- load and line speed, length and braking %).
local X = { 50, 95, 174, 259, 549, 626, 666, 726, 786, 850 }
local TOP = 75
-- The page's room for rows (the table's 1224 px less its offset).
local ROOM = 1149
local HEADER = 40

local function escape(text)
    return (tostring(text):gsub("&", "&amp;"):gsub("<", "&lt;"):gsub(">", "&gt;"))
end

local function hline(x1, x2, y, grey)
    return string.format('<div class="ln%s" style="left: %dpx; top: %dpx; width: %dpx; height: 1px;"></div>',
                         grey and " grey" or "", x1, y, x2 - x1 + 1)
end

local function vline(x, y1, y2, width, grey)
    width = width or 1
    return string.format('<div class="ln%s" style="left: %dpx; top: %dpx; width: %dpx; height: %dpx;"></div>',
                         grey and " grey" or "", x - math.floor(width / 2), y1, width, y2 - y1)
end

local function text(class, x, y, width, value, centred)
    if centred then
        return string.format('<div class="t c %s" style="left: %dpx; top: %dpx; width: %dpx;">%s</div>',
                             class, x, y, width, value)
    end
    return string.format('<div class="t %s" style="left: %dpx; top: %dpx;">%s</div>', class, x, y, value)
end

local function minutesOf(time)
    local h, m = tostring(time or ""):match("^(%d+):(%d+)")
    if not h then return nil end
    return tonumber(h) * 60 + tonumber(m)
end

-- MaSzyna's rule for a station (bold): not a stop ("po") nor a junction
-- ("podg") by its name.
local function isStation(name)
    return not (name:sub(1, 2) == "po" or name:sub(1, 4) == "podg" or name:sub(-2) == "po"
                or name:sub(-4) == "podg")
end

local function readTrain(document)
    local box = document:GetElementById("stops")
    if not box then return nil end
    local train = { number = box:GetAttribute("number") or "", name = box:GetAttribute("name") or "",
                    origin = box:GetAttribute("origin") or "", destination = box:GetAttribute("destination") or "",
                    state = box:GetAttribute("state") or "", at = box:GetAttribute("at") or "",
                    next = box:GetAttribute("next") or "", stops = {} }
    for _, e in ipairs(box:GetElementsByTagName("div")) do
        local station = e:GetAttribute("station")
        if station then
            train.stops[#train.stops + 1] = { station = station, arrives = e:GetAttribute("arrives") or "",
                                              departs = e:GetAttribute("departs") or "",
                                              passed = e:GetAttribute("passed") == "true" }
        end
    end
    return train
end

local function rowHeight(i)
    return i == 1 and 72 or 48
end

-- The pages: each one's first stop (MaSzyna's: a page full when its header
-- and rows pass the room).
local function pages(count)
    local out = { 1 }
    local used = HEADER
    for i = 1, count do
        local h = rowHeight(i)
        if used + h > ROOM then
            out[#out + 1] = i
            used = HEADER
        end
        used = used + h
    end
    return out
end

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

local function row(add, train, i, y)
    local stop = train.stops[i]
    local opening = i == 1
    local h = rowHeight(i)
    -- Lines: the line number's and line speed's columns where they begin
    -- (the timetable's start; TSRE's speed limits, SimulationInput::limits,
    -- are not given to documents yet), the train's number's box, the
    -- running times' divider, the traction columns (grey where unchanged:
    -- after the start).
    if opening then
        add(hline(X[1], X[2], y))
        add(hline(X[2], X[4], y))
    end
    add(hline(X[4], X[10], y))
    if opening then
        add(hline(X[5] + 16, X[7] - 16, y + math.floor(h / 3)))
        add(hline(X[5] + 16, X[7] - 16, y + math.floor(h * 2 / 3)))
    else
        add(hline(X[6], X[7], y + math.floor(h / 2)))
    end
    local grey = not opening
    add(hline(X[7], X[8], y + math.floor(h / 3), grey))
    add(hline(X[7], X[8], y + math.floor(h * 2 / 3), grey))
    add(hline(X[8], X[10], y + math.floor(h / 2), grey))
    add(vline(X[1], y, y + h))
    add(vline(X[2], y, y + h))
    add(vline(X[3], y, y + h, 3))
    add(vline(X[4], y, y + h))
    add(vline(X[5], y, y + h))
    if opening then
        add(vline(X[6], y, y + math.floor(h / 3)))
        add(vline(X[6], y + math.floor(h * 2 / 3), y + h))
    else
        add(vline(X[6], y, y + h))
    end
    add(vline(X[7], y, y + h))
    add(vline(X[8], y, y + h, 1, grey))
    add(vline(X[9], y, y + h, 1, grey))
    add(vline(X[10], y, y + h))
    local name = stop.station
    if not opening and stop.arrives ~= "" then name = name .. " ; ph" end
    add(text("name" .. (isStation(stop.station) and " bold" or ""), X[4] + 4, y + 1, 0, escape(name)))
    local passing = not opening and stop.arrives == ""
    if opening then
        add(hline(X[5] + 8, X[6] - 8, y + 12))
        add(text("number", X[5], y + math.floor(h / 2) - 8, X[7] - X[5], escape(train.number), true))
    elseif passing then
        add(vline(math.floor((X[5] + X[6]) / 2), y + 2, y + 22))
    else
        add(text("time", X[5], y + 1, X[6] - X[5], stop.arrives, true))
    end
    if stop.departs ~= "" then
        add(text("time" .. (passing and " pass" or ""), X[5], y + h - 24, X[6] - X[5], stop.departs, true))
    end
    if not opening then
        local before = minutesOf(train.stops[i - 1].departs)
        local now = minutesOf(stop.arrives ~= "" and stop.arrives or stop.departs)
        if before and now then
            add(text("small", X[6] + 4, y + 5, 0, tostring((now - before + 720) % 1440 - 720)))
        end
    end
    return y + h
end

-- The stop the book is open at: the first not passed (where it stands or
-- runs to).
local function current(train)
    for i, stop in ipairs(train.stops) do
        if not stop.passed then return i end
    end
    return #train.stops
end

function timetableUpdate(event, document)
    local train = readTrain(document)
    if not train then return end
    local key = train.number .. "|" .. train.name .. "|" .. train.origin .. "|" .. train.destination .. "|"
                .. #train.stops
    for _, stop in ipairs(train.stops) do
        key = key .. "|" .. stop.station .. stop.arrives .. stop.departs .. (stop.passed and "+" or "-")
    end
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
    local starts = pages(#train.stops)
    local at = current(train)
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
    local y = header(add, TOP)
    for i = first, last do y = row(add, train, i, y) end
    add(hline(X[1], X[10], y))
    if box then box.inner_rml = table.concat(out) end
end
