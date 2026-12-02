-- TSRE's device template's script (tsre-device.rml, task scripting 08): run
-- once as TSRE loads its templates; its functions are called by the
-- template's own elements in every display on it.
--
-- A hidden game (the user, 2026-12-01: an easter egg that tests a cab
-- screen's touch in practice, with small cells): Miny, mines on a grid over
-- the device's screen. A tap on the screen while the device starts opens it,
-- or five quick taps in the screen's top-left corner once it runs; its close
-- button (or the power going off) gives the screen back to the device, its
-- app as it was. Documents share one Lua state: the globals start with
-- tsreDevice, each display's game kept by an id on its body.

local SIZES = { s = { 9, 9, 10 }, m = { 16, 16, 40 }, l = { 30, 16, 99 } }
local CORNER_TAPS = 5
-- Seconds between two of them (os.time: whole seconds).
local CORNER_SECONDS = 2

local games = {}
local taps = {}
local lastId = 0

-- Its own random numbers: the UI's math.random is every document's.
local seed = (os.time() * 7919 + math.floor(os.clock() * 1000000)) % 2147483647
local function random(n)
    seed = (seed * 48271) % 2147483647
    return seed % n + 1
end

local function idOf(document, make)
    local id = tonumber(document:GetAttribute("tsre-game") or "")
    if id or not make then
        return id
    end
    lastId = lastId + 1
    document:SetAttribute("tsre-game", tostring(lastId))
    return lastId
end

-- An element's place in its document (its offset parents').
local function placeOf(element)
    local x, y, e = 0, 0, element
    for _ = 1, 64 do
        if e == nil then
            break
        end
        x, y = x + e.offset_left, y + e.offset_top
        e = e.offset_parent
    end
    return x, y
end

local function counter(value)
    value = math.max(-99, math.min(999, value))
    return value < 0 and string.format("-%02d", -value) or string.format("%03d", value)
end

local function neighbours(game, i)
    local out = {}
    local row, col = (i - 1) // game.cols, (i - 1) % game.cols
    for dr = -1, 1 do
        for dc = -1, 1 do
            local r, c = row + dr, col + dc
            if (dr ~= 0 or dc ~= 0) and r >= 0 and r < game.rows and c >= 0 and c < game.cols then
                out[#out + 1] = r * game.cols + c + 1
            end
        end
    end
    return out
end

local function newGame(game)
    local size = SIZES[game.size]
    game.cols, game.rows, game.mines = size[1], size[2], size[3]
    -- A screen taller than wide: the large field upright.
    if game.h > game.w and game.cols > game.rows then
        game.cols, game.rows = game.rows, game.cols
    end
    game.mine, game.open, game.flag, game.count = {}, {}, {}, {}
    game.placed, game.over, game.boom = false, nil, nil
    game.opened, game.flags = 0, 0
    game.started, game.ended = nil, nil
    game.down, game.pressed = nil, nil
end

-- The mines after the first tap: none on it or (room allowing) around it.
local function place(game, first)
    local total = game.cols * game.rows
    local keep = { [first] = true }
    if total - game.mines >= 9 then
        for _, n in ipairs(neighbours(game, first)) do
            keep[n] = true
        end
    end
    local free = {}
    for i = 1, total do
        if not keep[i] then
            free[#free + 1] = i
        end
    end
    for k = 1, math.min(game.mines, #free) do
        local j = k + random(#free - k + 1) - 1
        free[k], free[j] = free[j], free[k]
        game.mine[free[k]] = true
    end
    for i = 1, total do
        local n = 0
        for _, m in ipairs(neighbours(game, i)) do
            if game.mine[m] then
                n = n + 1
            end
        end
        game.count[i] = n
    end
    game.placed = true
    game.started = os.time()
end

local FLAG = '<div class="tsre-game-cloth"></div><div class="tsre-game-pole"></div><div class="tsre-game-base"></div>'

-- A cell's class and content.
local function look(game, i)
    local class, inner = "tsre-game-cell", ""
    if game.open[i] then
        class = class .. " open"
        if game.mine[i] then
            if game.boom == i then
                class = class .. " boom"
            end
            inner = game.mineRml
        elseif game.count[i] > 0 then
            class = class .. " n" .. game.count[i]
            inner = tostring(game.count[i])
        end
    else
        if game.flag[i] then
            inner = FLAG
            if game.over == "lost" and not game.mine[i] then
                inner = inner .. '<div class="tsre-game-cross">×</div>'
            end
        end
        if game.pressed == i then
            class = class .. " pressed"
        end
    end
    return class, inner
end

local function paint(game, i)
    local class, inner = look(game, i)
    local key = class .. "|" .. inner
    if game.shown[i] == key then
        return
    end
    local cell = game.grid and game.grid.child_nodes[i]
    if cell == nil then
        return
    end
    cell.class_name = class
    cell.inner_rml = inner
    game.shown[i] = key
end

local function paintAll(game)
    for i = 1, game.cols * game.rows do
        paint(game, i)
    end
end

local function elapsed(game)
    if not game.started then
        return 0
    end
    return (game.ended or os.time()) - game.started
end

local function header(document, game)
    local window = document:GetElementById("tsre-game-window")
    if window == nil then
        return
    end
    window.class_name = "tsre-game-window" .. (game.over and (" " .. game.over) or "")
    local name = document:GetElementById("tsre-game-name")
    if name then
        name.inner_rml = game.over == "won" and "Miny: clear" or game.over == "lost" and "Miny: mine" or "Miny"
    end
    local mines = document:GetElementById("tsre-game-mines")
    if mines then
        mines.inner_rml = counter(game.mines - game.flags)
    end
    local time = document:GetElementById("tsre-game-time")
    if time then
        time.inner_rml = counter(elapsed(game))
    end
    for _, key in ipairs({ "dig", "flag", "s", "m", "l" }) do
        local button = document:GetElementById("tsre-game-" .. key)
        if button then
            button:SetClass("on", key == game.mode or key == game.size)
        end
    end
end

local function box(x, y, w, h, font)
    return string.format("left: %dpx; top: %dpx; width: %dpx; height: %dpx; line-height: %dpx; font-size: %dpx;",
        x, y, w, h, h, font)
end

local function call(action)
    return string.format("tsreDeviceGame(event, document, '%s')", action)
end

-- The game's screen, laid out on the device's: a title bar, a row of
-- buttons and counters, the field as large as fits.
local function build(document, game)
    local holder = document:GetElementById("tsre-game")
    if holder == nil then
        return
    end
    local w, h = game.w, game.h
    local bar = math.max(10, math.floor(h * 0.085 + 0.5))
    local pad = math.max(2, math.floor(math.min(w, h) * 0.012 + 0.5))
    local font = math.max(7, math.floor(bar * 0.58 + 0.5))
    local rml = { '<div id="tsre-game-window" class="tsre-game-window">' }
    local close = math.floor(bar * 1.6)
    rml[#rml + 1] = string.format('<div class="tsre-game-title" style="%s"></div>', box(0, 0, w, bar, font))
    rml[#rml + 1] = string.format('<div id="tsre-game-name" class="tsre-game-name" style="%s">Miny</div>',
        box(pad * 2, 0, w - close - pad * 2, bar, font))
    rml[#rml + 1] = string.format('<div class="tsre-game-close" style="%s" onclick="%s">×</div>',
        box(w - close, 0, close, bar, math.floor(font * 1.3)), call("close"))
    local items = { { "mines" }, { "new", "New" }, { "dig", "Dig" }, { "flag", "Flag" }, { "s", "S" }, { "m", "M" },
        { "l", "L" }, { "time" } }
    local slot = math.floor((w - pad * (#items + 1)) / #items)
    for k, item in ipairs(items) do
        local style = box(pad + (k - 1) * (slot + pad), bar + pad, slot, bar, font)
        if item[2] then
            rml[#rml + 1] = string.format('<div id="tsre-game-%s" class="tsre-game-button" style="%s" onclick="%s">%s</div>',
                item[1], style, call(item[1]), item[2])
        else
            rml[#rml + 1] = string.format('<div id="tsre-game-%s" class="tsre-game-count" style="%s"></div>',
                item[1], style)
        end
    end
    local top = 2 * bar + 2 * pad
    local cell = math.max(3, math.floor(math.min((w - 2 * pad) / game.cols, (h - top - pad) / game.rows)))
    local gw, gh = cell * game.cols, cell * game.rows
    game.mineRml = string.format('<div class="tsre-game-mine" style="border-radius: %dpx;"></div>',
        math.max(1, cell // 4))
    rml[#rml + 1] = string.format('<div id="tsre-game-grid" class="tsre-game-grid" style="left: %dpx; top: %dpx; '
        .. 'width: %dpx; height: %dpx;" onmousedown="%s" onmousemove="%s" onmouseup="%s">',
        (w - gw) // 2, top, gw, gh, call("down"), call("move"), call("up"))
    local digits = math.max(4, math.floor(cell * 0.68))
    game.shown = {}
    for i = 1, game.cols * game.rows do
        local class, inner = look(game, i)
        game.shown[i] = class .. "|" .. inner
        rml[#rml + 1] = string.format('<div id="tsre-game-c%d" class="%s" style="%s">%s</div>', i, class,
            box(((i - 1) % game.cols) * cell, ((i - 1) // game.cols) * cell, cell, cell, digits), inner)
    end
    rml[#rml + 1] = '</div></div>'
    holder.inner_rml = table.concat(rml)
    game.grid = document:GetElementById("tsre-game-grid")
    header(document, game)
end

local function finish(game, over)
    game.over = over
    game.ended = os.time()
    for i = 1, game.cols * game.rows do
        if game.mine[i] then
            if over == "won" then
                game.flag[i] = true
            elseif not game.flag[i] then
                game.open[i] = true
            end
        end
    end
    if over == "won" then
        game.flags = game.mines
    end
    paintAll(game)
end

local function reveal(game, i)
    if game.open[i] or game.flag[i] or game.over then
        return
    end
    if not game.placed then
        place(game, i)
    end
    if game.mine[i] then
        game.open[i] = true
        game.boom = i
        finish(game, "lost")
        return
    end
    local queue, first = { i }, 1
    game.open[i] = true
    game.opened = game.opened + 1
    paint(game, i)
    while first <= #queue do
        local at = queue[first]
        first = first + 1
        if game.count[at] == 0 then
            for _, n in ipairs(neighbours(game, at)) do
                if not game.open[n] and not game.flag[n] and not game.mine[n] then
                    game.open[n] = true
                    game.opened = game.opened + 1
                    paint(game, n)
                    queue[#queue + 1] = n
                end
            end
        end
    end
    if game.opened == game.cols * game.rows - game.mines then
        finish(game, "won")
    end
end

-- An opened number with as many flags around it: the rest around it opened.
local function chord(game, i)
    local flags, around = 0, neighbours(game, i)
    for _, n in ipairs(around) do
        if game.flag[n] then
            flags = flags + 1
        end
    end
    if flags ~= game.count[i] then
        return
    end
    for _, n in ipairs(around) do
        reveal(game, n)
    end
end

local function act(game, i)
    if game.over then
        return
    end
    if game.open[i] then
        if game.count[i] > 0 then
            chord(game, i)
        end
    elseif game.mode == "flag" then
        game.flag[i] = not game.flag[i] or nil
        game.flags = game.flags + (game.flag[i] and 1 or -1)
        paint(game, i)
    else
        reveal(game, i)
    end
end

local function cellOf(element)
    for _ = 1, 8 do
        if element == nil then
            return nil
        end
        local i = (element.id or ""):match("^tsre%-game%-c(%d+)$")
        if i then
            return tonumber(i)
        end
        element = element.parent_node
    end
    return nil
end

local function press(game, i)
    local before = game.pressed
    game.pressed = i
    if before then
        paint(game, before)
    end
    if i then
        paint(game, i)
    end
end

local function close(document, id)
    local holder = document:GetElementById("tsre-game")
    local game = games[id]
    if game then
        game.grid, game.shown = nil, nil
    end
    if holder then
        holder:SetClass("open", false)
        holder.inner_rml = ""
    end
end

local function open(document)
    local holder, device = document:GetElementById("tsre-game"), document:GetElementById("tsre-device")
    if holder == nil or device == nil then
        return
    end
    local id = idOf(document, true)
    local game = games[id] or { size = "s", mode = "dig" }
    games[id] = game
    game.w, game.h = math.floor(device.offset_width), math.floor(device.offset_height)
    if game.w < 16 or game.h < 16 then
        return
    end
    newGame(game)
    holder:SetClass("open", true)
    build(document, game)
    -- Its clock as the display redraws; closed when the power goes off.
    if not game.listening then
        game.listening = true
        document:AddEventListener("displayupdate", function(event, element, owner)
            local g = games[id]
            if g and g.grid and g.started and not g.over then
                local time = owner:GetElementById("tsre-game-time")
                if time then
                    time.inner_rml = counter(elapsed(g))
                end
            end
        end, false)
        document:AddEventListener("devicestate", function(event, element, owner)
            if event.parameters.state == "off" then
                close(owner, id)
            end
        end, false)
    end
end

-- Every press on the device's screen (#tsre-device's onmousedown, after the
-- app's own): the game's ways in. In the shared globals (_G): this file runs
-- once, in the document TSRE loads its templates with, and each document has
-- its own environment (task scripting 13); the template's markup in every
-- display's document calls it.
function _G.tsreDeviceTouch(event, document)
    local holder = document:GetElementById("tsre-game")
    if holder == nil or holder:IsClassSet("open") or document:IsClassSet("tsre-off") then
        return
    end
    if document:IsClassSet("tsre-starting") then
        open(document)
        event:StopPropagation()
        return
    end
    local device = document:GetElementById("tsre-device")
    local x, y = tonumber(event.parameters.mouse_x), tonumber(event.parameters.mouse_y)
    if device == nil or x == nil or y == nil then
        return
    end
    local left, top = placeOf(device)
    local width = math.max(24, device.offset_width * 0.15)
    local height = math.max(24, device.offset_height * 0.15)
    local id = idOf(document, true)
    local t = taps[id] or { count = 0, at = 0 }
    taps[id] = t
    local now = os.time()
    if x >= left and y >= top and x < left + width and y < top + height then
        if now - t.at > CORNER_SECONDS then
            t.count = 0
        end
        t.count, t.at = t.count + 1, now
        if t.count >= CORNER_TAPS then
            t.count = 0
            open(document)
            event:StopPropagation()
        end
    else
        t.count = 0
    end
end

-- The game's own buttons and field (the shared globals too: the game's
-- markup is written into each display's document).
function _G.tsreDeviceGame(event, document, action)
    event:StopPropagation()
    local id = idOf(document, false)
    local game = id and games[id]
    if game == nil or game.grid == nil then
        return
    end
    if action == "close" then
        close(document, id)
        return
    elseif action == "new" then
        newGame(game)
        build(document, game)
        return
    elseif action == "dig" or action == "flag" then
        game.mode = action
    elseif SIZES[action] then
        game.size = action
        newGame(game)
        build(document, game)
        return
    elseif action == "down" then
        game.down = true
        press(game, (not game.over) and cellOf(event.target_element) or nil)
    elseif action == "move" then
        if game.down then
            press(game, (not game.over) and cellOf(event.target_element) or nil)
        end
    elseif action == "up" then
        local i = cellOf(event.target_element)
        game.down = false
        press(game, nil)
        if i then
            act(game, i)
        end
    end
    header(document, game)
end
