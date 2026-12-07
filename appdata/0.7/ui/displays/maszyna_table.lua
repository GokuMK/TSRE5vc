-- MaSzyna's driver's timetable table (its generator, rozklad_tabelka.py,
-- read as a reference), once for TSRE's timetable book (timetable.lua), the
-- Aksel terminals (rozklad_aksel.lua), the KM tablet (screen_tablet_km.lua)
-- and the new Ente (rozklad_nowe_ente_lusterka.lua): require
-- "displays.maszyna_table". A table's columns are 10 lines' x: line number,
-- km, line speeds, station, tracks, arrival and departure, running times,
-- traction (locos, load and Vmax, length and braking %).
--
-- Its rows: an Eng display's train's driver's timetable (`train.book`, task
-- explore 09) where it has one: every point of its path (stations bold by
-- TSRE's junction rule, stops, the posts its markers name), each with its
-- km under its name (grey counted from the train's start, where no
-- mileposts are), the line speed's changes from it to the next point in
-- the Km and V columns (the row taller for each, as MaSzyna's), booked
-- times, else passing times worked out, and the train's traction (black
-- where it starts or changes, else grey, as MaSzyna's). Without a book (an
-- older TSRE, another display's train): its stops, the columns blank.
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

-- A text, its RML as given (escape names first), centred in `width`; `style`
-- more of its style (the documents share their classes: name, time, small,
-- number, bold; sizes the generator's own are given here).
function M.text(class, x, y, width, value, centred, style)
    style = style and (" " .. style) or ""
    if centred then
        return string.format('<div class="t c %s" style="left: %dpx; top: %dpx; width: %dpx;%s">%s</div>',
                             class, x, y, width, style, value)
    end
    return string.format('<div class="t %s" style="left: %dpx; top: %dpx;%s">%s</div>', class, x, y, style, value)
end

-- The generator's other sizes: its 14 px (a speed's km, the locos), its 18
-- px bold (a line speed), grey (traction unchanged, km from the start).
local SIZE14 = "font-size: 14px; line-height: 17px;"
local SIZE18 = "font-size: 18px; line-height: 22px; font-weight: bold;"
local GREY = "color: #696969;"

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
-- ("podg") by its name (a train without a book; with one, TSRE's own).
function M.isStation(name)
    return not (name:sub(1, 2) == "po" or name:sub(1, 4) == "podg" or name:sub(-2) == "po"
                or name:sub(-4) == "podg")
end

-- The points of a book (its rows of these kinds) are the table's rows.
local POINTS = { start = true, station = true, stop = true, marker = true }

-- The train's traction from a book's train row: up to three locos' names
-- (a name with its count once, "SM42 ×2"), mass and length (whole), its
-- top speed's text.
local function tractionOf(r)
    local locos = {}
    for name in tostring(r.locos or ""):gmatch("[^,]+") do
        if #locos < 3 then locos[#locos + 1] = name:match("^%s*(.-)%s*$") end
    end
    return { locos = locos, mass = math.floor((r.mass or 0) + 0.5), length = math.floor((r.length or 0) + 0.5),
             vmax = r.top_speed_text or "" }
end

-- The table's rows of a book: each point with its `station`, `kind`,
-- `arrives`, `departs` (a passing time where it runs through, as MaSzyna
-- writes it, under a dash), their halves and seconds, `passed`, `km` and
-- `km_from_posts`, `speeds` (the line speed's changes from it to the next
-- point: `km`, `speed`; the first point's line speed), `traction` and
-- `train_change`, `height`.
function M.bookRows(book)
    local rows, waiting, traction, changed = {}, {}, nil, true
    for _, r in ipairs(book.rows) do
        if r.kind == "train" then
            traction = tractionOf(r)
            -- Cars cut off at a stop: that stop's row has the new traction.
            local last = rows[#rows]
            if last and math.abs((last.distance or 0) - (r.distance or 0)) < 1 then
                last.traction = traction
                last.train_change = true
            else
                changed = true
            end
        elseif r.kind == "speed" then
            local entry = { km = r.km_text, speed = r.speed_text }
            local last = rows[#rows]
            if last then
                last.speeds[#last.speeds + 1] = entry
            else
                waiting[#waiting + 1] = entry
            end
        elseif POINTS[r.kind] then
            local stopping = (r.stop or 0) > 0
            local row = {
                station = r.name or "", kind = r.kind, distance = r.distance,
                km = r.km_text, km_from_posts = r.km_from_posts,
                arrives = stopping and r.arrives or "", arrives_half = stopping and r.arrives_half or false,
                departs = stopping and r.departs or (r.passes or ""),
                departs_half = (stopping and r.departs_half or r.passes_half) or false,
                arrival = stopping and r.arrival or -1, departure = stopping and r.departure or (r.passing or -1),
                passed = r.passed or false, speeds = waiting, traction = traction, train_change = changed,
            }
            if r.speed_changes then row.speeds[#row.speeds + 1] = { km = r.km_text, speed = r.speed_text } end
            waiting, changed = {}, false
            rows[#rows + 1] = row
        end
    end
    -- MaSzyna's heights: 48 px, 72 with a line speed (and the first row);
    -- 24 more for each other change.
    for i, row in ipairs(rows) do
        local k = #row.speeds
        row.height = k > 0 and 48 + 24 * k or 48
        if i == 1 and row.height < 72 then row.height = 72 end
    end
    return rows
end

-- The train as the tables read it (`display.train`): its number, else its
-- timetable's id; its rows (`stops`: its book's points where it has a book,
-- else its stops); nil without data. The tables' functions below read the
-- train last made where they are given none (a document's update makes it
-- first).
function M.train()
    local t = display and display.train
    if not t then return nil end
    local out = { number = t.number ~= "" and t.number or t.id, name = t.name, origin = t.origin,
                  destination = t.destination, state = t.state, at = t.at, next = t.next, departs = t.departs,
                  delay = t.delay, stops = t.stops or {} }
    if t.book and t.book.rows and #t.book.rows > 0 then
        local rows = M.bookRows(t.book)
        if #rows > 0 then
            out.stops = rows
            out.book = true
        end
    end
    M.current = out
    return out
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

-- A row's height: its own (a book's), else the timetable's start 72, the
-- others 48.
function M.rowHeight(i, train)
    local t = train or M.current
    local stop = t and t.stops and t.stops[i]
    if stop and stop.height then return stop.height end
    return i == 1 and 72 or 48
end

-- The pages' first stops: a page full when its rows pass `room` px, the
-- first page's title row `first` px, each later page's `each` (the book's
-- on every page, the KM tablet's on the first only).
function M.pages(count, room, first, each, train)
    local out, used = { 1 }, first
    for i = 1, count do
        local h = M.rowHeight(i, train)
        if used + h > room then
            out[#out + 1] = i
            used = each
        end
        used = used + h
    end
    return out
end

-- A time with its half minute (the generator's small 5 after it).
local function timeText(value, half)
    value = common.escape(value or "")
    if half and value ~= "" then
        value = value .. '<span style="font-size: 13px; vertical-align: super;">5</span>'
    end
    return value
end

-- The running time (minutes, halves as .5) from the row before's departure
-- (its passing time) to this one's arrival (its passing time); nil not
-- known.
local function runningTime(before, stop)
    if before.departure and stop.departure then
        local from = before.departure
        local to = (stop.arrival and stop.arrival >= 0) and stop.arrival or stop.departure
        if from >= 0 and to >= 0 then
            local half = math.floor(((to - from) % 86400) / 30 + 0.5)
            if half > 43200 / 30 then half = half - 86400 / 30 end
            return half % 2 == 0 and tostring(half // 2) or string.format("%.1f", half / 2)
        end
        return nil
    end
    local a = common.minutesOf(before.departs)
    local b = common.minutesOf(stop.arrives ~= "" and stop.arrives or stop.departs)
    if a and b then return tostring((b - a + 720) % 1440 - 720) end
    return nil
end

-- One row (stop i) from `y` on columns X; the green dot where it stands
-- (`dot`, the Aksel's). Returns the next row's y.
function M.row(add, train, X, i, y, dot)
    local stop = train.stops[i]
    local opening = i == 1
    local h = M.rowHeight(i, train)
    local speeds = stop.speeds or {}
    -- Lines: the line number's column where the table begins (no line
    -- numbers in TSRE: they belong to the mileposts), the km and line
    -- speed's columns at each change of the line speed (and the start),
    -- the train's number's box, the running times' divider, the traction
    -- columns (grey where unchanged).
    if opening then add(M.hline(X[1], X[2], y)) end
    if opening or #speeds > 0 then add(M.hline(X[2], X[4], y)) end
    for j = 2, #speeds do add(M.hline(X[2], X[4], y + 24 * (j - 1))) end
    add(M.hline(X[4], X[10], y))
    if opening then
        add(M.hline(X[5] + 16, X[7] - 16, y + math.floor(h / 3)))
        add(M.hline(X[5] + 16, X[7] - 16, y + math.floor(h * 2 / 3)))
    else
        add(M.hline(X[6], X[7], y + math.floor(h / 2)))
    end
    local grey = not (opening or stop.train_change)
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
    -- The line speed's changes: where (km) and the speed from there.
    for j, change in ipairs(speeds) do
        local top = y + 24 * (j - 1)
        add(M.text("", X[2] + 4, top + 4, 0, common.escape(change.km or ""), false, SIZE14))
        add(M.text("", X[3], top + 2, X[4] - X[3], common.escape(change.speed or ""), true, SIZE18))
    end
    -- The station: its name (" ; ph" where the train stops for
    -- passengers), bold for a station; its km under it; the green dot
    -- where it stands.
    local name = stop.station
    if not opening and stop.arrives ~= "" then name = name .. " ; ph" end
    local bold
    if stop.kind then bold = stop.kind == "station" else bold = M.isStation(stop.station) end
    add(M.text("name" .. (bold and " bold" or ""), X[4] + 4, y + 1, 0, common.escape(name)))
    if stop.km then
        add(M.text("name", X[4] + 4, y + h - 23, 0, common.escape(stop.km), false,
                   not stop.km_from_posts and GREY or nil))
    end
    if dot and dot == i then
        add(string.format('<div class="dot" style="left: %dpx; top: %dpx;"><div></div></div>', X[4] - 3, y + 7))
    end
    -- Arrival and departure; the timetable's start: the train's number in
    -- its box, the departure under it; a pass: a dash, its time under it.
    local cx, cw = X[5], X[6] - X[5]
    local passing = not opening and stop.arrives == ""
    if opening then
        add(M.hline(X[5] + 8, X[6] - 8, y + 12))
        add(M.text("number", X[5], y + math.floor(h / 2) - 8, X[7] - X[5], common.escape(train.number), true))
    elseif passing then
        add(M.vline(math.floor((X[5] + X[6]) / 2), y + 2, y + 22))
    else
        add(M.text("time", cx, y + 1, cw, timeText(stop.arrives, stop.arrives_half), true))
    end
    if stop.departs ~= "" then
        add(M.text("time" .. (passing and " pass" or ""), cx, y + h - 24, cw, timeText(stop.departs, stop.departs_half),
                   true))
    end
    -- The running time from the row before.
    if not opening then
        local run = runningTime(train.stops[i - 1], stop)
        if run then add(M.text("small", X[6] + 4, y + 5, 0, run)) end
    end
    -- The traction: up to three locos, the train's mass and top speed, its
    -- length (braking %: TSRE has none).
    local traction = stop.traction
    if traction then
        local colour = grey and GREY or nil
        for k, loco in ipairs(traction.locos) do
            add(M.text("", X[7], y + math.floor(h * (2 * k - 1) / 6) - 8, X[8] - X[7], common.escape(loco), true,
                       SIZE14 .. " overflow: hidden;" .. (colour and (" " .. colour) or "")))
        end
        local function figure(x1, x2, dy, value)
            if value and value ~= "" and value ~= "0" then
                add(M.text("name", x1, y + dy, x2 - x1, common.escape(value), true, colour))
            end
        end
        figure(X[8], X[9], math.floor(h / 4) - 12, tostring(traction.mass))
        figure(X[8], X[9], math.floor(h * 3 / 4) - 12, traction.vmax)
        figure(X[9], X[10], math.floor(h / 4) - 12, tostring(traction.length))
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
