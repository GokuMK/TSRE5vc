-- MaSzyna's driver's timetable table (its generator, rozklad_tabelka.py,
-- read as a reference), once for TSRE's timetable book (timetable.lua), the
-- Aksel terminals (rozklad_aksel.lua), the KM tablet (screen_tablet_km.lua)
-- and the new Ente (rozklad_nowe_ente_lusterka.lua): require
-- "displays.maszyna_table". A table's columns are 10 lines' x: line number,
-- km, line speeds, station, tracks, arrival and departure, running times,
-- traction (locos, load and Vmax, length and braking %).
local common = require "displays.common"
local M = {}

function M.hline(x1, x2, y, grey)
    return string.format('<div class="ln%s" style="left: %dpx; top: %dpx; width: %dpx; height: 1px;"></div>',
                         grey and " grey" or "", x1, y, x2 - x1 + 1)
end

function M.vline(x, y1, y2, width, grey)
    width = width or 1
    return string.format('<div class="ln%s" style="left: %dpx; top: %dpx; width: %dpx; height: %dpx;"></div>',
                         grey and " grey" or "", x - math.floor(width / 2), y1, width, y2 - y1)
end

-- A text, its RML as given (escape names first), centred in `width`.
function M.text(class, x, y, width, value, centred)
    if centred then
        return string.format('<div class="t c %s" style="left: %dpx; top: %dpx; width: %dpx;">%s</div>',
                             class, x, y, width, value)
    end
    return string.format('<div class="t %s" style="left: %dpx; top: %dpx;">%s</div>', class, x, y, value)
end

-- MaSzyna's title row (its generator's, HEADER px), as the tablets show it
-- (the KM tablet, the EP07's): the columns' names from `y`, in the classes
-- head, head tiny and head sub; as RML. Its lines as the generator draws
-- them for its title row: none at the times' middle (the column "Godzina"
-- spans), one between the line speeds V_P and V_L, the last two columns
-- halved.
M.HEADER = 40
function M.header(X, y)
    local h = M.HEADER
    local out = { M.hline(X[1], X[10], y) }
    for i, x in ipairs(X) do
        if i ~= 6 then
            out[#out + 1] = M.vline(x, y, y + h, i == 3 and 3 or 1)
        end
    end
    out[#out + 1] = M.vline(math.floor((X[3] + X[4]) / 2), y, y + h)
    local function label(class, x1, x2, dy, value)
        out[#out + 1] = M.text("head " .. class, x1, y + dy, x2 - x1, value, true)
    end
    -- Lok I, II, III stacked in the traction's first column; the load and
    -- length columns halved.
    out[#out + 1] = M.hline(X[7], X[8] - 1, y + 13)
    out[#out + 1] = M.hline(X[7], X[8] - 1, y + 26)
    out[#out + 1] = M.hline(X[8], X[10], y + h // 2)
    label("tiny", X[7], X[8], 1, "Lok I")
    label("tiny", X[7], X[8], 14, "Lok II")
    label("tiny", X[7], X[8], 27, "Lok III")
    label("sub", X[1], X[2], 5, "Nr<br/>linii")
    label("", X[2], X[3], 9, "Km")
    local q1, q3 = math.floor((X[3] * 3 + X[4]) / 4), math.floor((X[3] + X[4] * 3) / 4)
    label("", q1 - 20, q1 + 20, 9, "V<span class=\"head sub\">P</span>")
    label("", q3 - 20, q3 + 20, 9, "V<span class=\"head sub\">L</span>")
    label("", X[4], X[5], 9, "Stacja")
    label("", X[5], X[7], 9, "Godzina")
    -- Their names over the halving line, their units under it.
    label("sub", X[8], X[9], 3, "Obc. Lok.")
    label("", X[8], X[9], 19, "Vmax")
    label("sub", X[9], X[10], 3, "Dł. Poc.")
    label("", X[9], X[10], 19, "%")
    return table.concat(out)
end

-- MaSzyna's rule for a station (bold): not a stop ("po") nor a junction
-- ("podg") by its name.
function M.isStation(name)
    return not (name:sub(1, 2) == "po" or name:sub(1, 4) == "podg" or name:sub(-2) == "po"
                or name:sub(-4) == "podg")
end

-- A row's height: the timetable's start 72, the others 48.
function M.rowHeight(i)
    return i == 1 and 72 or 48
end

-- The train as the tables read it (`display.train`): its number, else its
-- timetable's id; nil without data.
function M.train()
    local t = display and display.train
    if not t then return nil end
    return { number = t.number ~= "" and t.number or t.id, name = t.name, origin = t.origin,
             destination = t.destination, state = t.state, at = t.at, next = t.next, departs = t.departs,
             delay = t.delay, stops = t.stops or {} }
end

-- The stops as a text that changes when they do (a table drawn again only
-- then).
function M.stopsKey(train)
    local parts = { tostring(#train.stops) }
    for _, stop in ipairs(train.stops) do
        parts[#parts + 1] = stop.station .. stop.arrives .. stop.departs .. (stop.passed and "+" or "-")
    end
    return table.concat(parts, "|")
end

-- The first stop not passed (where it stands or runs to); nil when all are.
function M.firstOpen(train)
    for i, stop in ipairs(train.stops) do
        if not stop.passed then return i end
    end
    return nil
end

-- The index of the stop it stands at, nil running.
function M.standingAt(train)
    if train.state ~= "standing" then return nil end
    for i, stop in ipairs(train.stops) do
        if not stop.passed and stop.station == train.at then return i end
    end
    return nil
end

-- The pages' first stops: a page full when its rows pass `room` px, the
-- first page's title row `first` px, each later page's `each` (the book's
-- on every page, the KM tablet's on the first only).
function M.pages(count, room, first, each)
    local out, used = { 1 }, first
    for i = 1, count do
        local h = M.rowHeight(i)
        if used + h > room then
            out[#out + 1] = i
            used = each
        end
        used = used + h
    end
    return out
end

-- One row (stop i) from `y` on columns X; the green dot where it stands
-- (`dot`, the Aksel's). Returns the next row's y.
function M.row(add, train, X, i, y, dot)
    local stop = train.stops[i]
    local opening = i == 1
    local h = M.rowHeight(i)
    -- Lines: the line number's and the line speed's columns only where they
    -- begin (the timetable's start: TSRE's speed limits are not given to
    -- documents yet), the train's number's box, the running times'
    -- divider, the traction columns (grey where unchanged: after the start).
    if opening then
        add(M.hline(X[1], X[2], y))
        add(M.hline(X[2], X[4], y))
    end
    add(M.hline(X[4], X[10], y))
    if opening then
        add(M.hline(X[5] + 16, X[7] - 16, y + math.floor(h / 3)))
        add(M.hline(X[5] + 16, X[7] - 16, y + math.floor(h * 2 / 3)))
    else
        add(M.hline(X[6], X[7], y + math.floor(h / 2)))
    end
    local grey = not opening
    add(M.hline(X[7], X[8], y + math.floor(h / 3), grey))
    add(M.hline(X[7], X[8], y + math.floor(h * 2 / 3), grey))
    add(M.hline(X[8], X[10], y + math.floor(h / 2), grey))
    add(M.vline(X[1], y, y + h))
    add(M.vline(X[2], y, y + h))
    add(M.vline(X[3], y, y + h, 3))
    add(M.vline(X[4], y, y + h))
    -- The tracks' line: MaSzyna's by the station's tracks (one 7 px, two
    -- 2 px lines); TSRE has no track counts: a thin one.
    add(M.vline(X[5], y, y + h))
    if opening then
        add(M.vline(X[6], y, y + math.floor(h / 3)))
        add(M.vline(X[6], y + math.floor(h * 2 / 3), y + h))
    else
        add(M.vline(X[6], y, y + h))
    end
    add(M.vline(X[7], y, y + h))
    add(M.vline(X[8], y, y + h, 1, grey))
    add(M.vline(X[9], y, y + h, 1, grey))
    add(M.vline(X[10], y, y + h))
    -- The station: its name (" ; ph" where the train stops for
    -- passengers), bold for a station; the green dot where it stands.
    local name = stop.station
    if not opening and stop.arrives ~= "" then name = name .. " ; ph" end
    add(M.text("name" .. (M.isStation(stop.station) and " bold" or ""), X[4] + 4, y + 1, 0, common.escape(name)))
    if dot and dot == i then
        add(string.format('<div class="dot" style="left: %dpx; top: %dpx;"><div></div></div>', X[4] - 3, y + 7))
    end
    -- Arrival and departure; the timetable's start: the train's number in
    -- its box, the departure under it; a pass: a dash.
    local cx, cw = X[5], X[6] - X[5]
    local passing = not opening and stop.arrives == ""
    if opening then
        add(M.hline(X[5] + 8, X[6] - 8, y + 12))
        add(M.text("number", X[5], y + math.floor(h / 2) - 8, X[7] - X[5], common.escape(train.number), true))
    elseif passing then
        add(M.vline(math.floor((X[5] + X[6]) / 2), y + 2, y + 22))
    else
        add(M.text("time", cx, y + 1, cw, common.escape(stop.arrives), true))
    end
    if stop.departs ~= "" then
        add(M.text("time" .. (passing and " pass" or ""), cx, y + h - 24, cw, common.escape(stop.departs), true))
    end
    -- The running time from the stop before's departure to this one's
    -- arrival (its departure where it passes).
    if not opening then
        local before = common.minutesOf(train.stops[i - 1].departs)
        local now = common.minutesOf(stop.arrives ~= "" and stop.arrives or stop.departs)
        if before and now then
            add(M.text("small", X[6] + 4, y + 5, 0, tostring((now - before + 720) % 1440 - 720)))
        end
    end
    return y + h
end

-- Rows `first` to `last` from `y` down while they start within `height`,
-- then the line closing the table; as RML.
function M.rows(train, X, first, last, y, height, dot)
    local out = {}
    local function add(s) out[#out + 1] = s end
    for i = first, last do
        y = M.row(add, train, X, i, y, dot)
        if y > height then break end
    end
    add(M.hline(X[1], X[10], y))
    return table.concat(out)
end

return M
