-- =====================================================================
--  Nebula Linux - desktop mockup for RmlUi + Lua 5.4
--
--  TSRE (task scripting 13): no host loop; OS_Display (below, TSRE only)
--  ticks it on each redraw's `displayupdate`, the clock and dates are the
--  run's (NowText), keys it uses are stopped, the ad board opens it.
--
--  HOST CONTRACT (one line of C++): call OS_Tick(dt_seconds) every frame,
--  before Context::Update(), e.g.
--      Rml::Lua::Interpreter::DoString("OS_Tick(" + std::to_string(dt) + ")");
--  Everything else is driven by inline RML events (mouse/touch/keys).
--
--  This file is written in a deliberately small Lua subset so that
--  build.py can transpile it 1:1 into JavaScript for the browser preview:
--    * one statement per line, no multiple assignment, no varargs
--    * 0-based tables with explicit counters (no '#', ipairs, pairs)
--    * arithmetic inside '..' is always parenthesised
--    * only string.* / math.* / os.* functions are used (no s:method())
-- =====================================================================

D = nil
NOW = 0
Z = 100
ACTIVE = ""
DRAG = nil
WIN = {}
WIDS = {}
NWIN = 0
POPQ = {}
NPOP = 0
HIDEQ = {}
NHIDE = 0
HGEN = {}
PLACE = 0
FPS_N = 0
FPS_T = 0
FPS = 0
CLOCK_T = 0
LOPEN = false
QOPEN = false
SLIDER = {}
THEME = "dusk"
ACCENT = "violet"
TOG = {wifi = true, bt = false, night = false, dnd = false, fx = true, fps = false}
TITLES = {term = "Terminal", files = "Files", mon = "System Monitor", snake = "Snake", set = "Settings", edit = "Text Editor"}

--@lua-only begin
-- Platform layer. The browser preview provides its own versions of these.
function InputGet(el)
    return el:GetAttribute("value")
end
function InputSet(el, v)
    el:SetAttribute("value", v)
end
-- TSRE: each redraw sends `displayupdate`; `real` its real seconds (the
-- clock RmlUi's animations run on, going on in the editor), else `time`.
OS_LAST = -1
function OS_Display(event)
    local t = event.parameters.real or event.parameters.time
    local dt = 0
    if OS_LAST >= 0 then dt = t - OS_LAST end
    if dt < 0 then dt = 0 end
    OS_LAST = t
    OS_Tick(dt)
end
-- TSRE: the run's clock and date (its `display` table): "bar" for the top
-- bar, "date" as date(1) prints it, else the time with its seconds.
local TSREDOC = require "tsre.document"
function NowText(kind)
    local d = display
    if d == nil or d.date == nil or d.date == "" then return "" end
    local hms = string.format("%02d:%02d:%02d", d.hours, d.minutes, d.seconds)
    if kind == "bar" then return TSREDOC.format_date(d.date, "ddd dd MMM") .. "   " .. d.time end
    if kind == "date" then return TSREDOC.format_date(d.date, "ddd MMM dd") .. " " .. hms .. " " .. d.year end
    return hms
end
--@lua-only end

-- --------------------------------------------------------------- helpers
function El(id)
    return D:GetElementById(id)
end

function Clamp(v, a, b)
    if v < a then return a end
    if v > b then return b end
    return v
end

function Esc(s)
    s = string.gsub(s, "&", "&amp;")
    s = string.gsub(s, "<", "&lt;")
    s = string.gsub(s, ">", "&gt;")
    return s
end

function Trim(s)
    local a = 1
    local b = string.len(s)
    while a <= b and string.sub(s, a, a) == " " do a = a + 1 end
    while b >= a and string.sub(s, b, b) == " " do b = b - 1 end
    return string.sub(s, a, b)
end

function Lines(s)
    local t = {n = 0}
    local p = 1
    local L = string.len(s)
    while p <= L do
        local q = string.find(s, "\n", p, true)
        if q == nil then
            t[t.n] = string.sub(s, p)
            p = L + 1
        else
            t[t.n] = string.sub(s, p, q - 1)
            p = q + 1
        end
        t.n = t.n + 1
    end
    return t
end

function Pad(s, n)
    local l = string.len(s)
    if l >= n then return s end
    return s .. string.rep(" ", n - l)
end

function SW()
    return El("root").offset_width
end

function SH()
    return El("root").offset_height
end

function SetOn(id, v)
    local e = El(id)
    if e ~= nil then e:SetClass("on", v) end
end

-- ------------------------------------------------- animation helpers
-- Pulse: add a class now, remove it two frames later (lets RCSS transitions run)
function Pulse(el, cls)
    el:SetClass(cls, true)
    POPQ[NPOP] = {el = el, cls = cls, f = 2}
    NPOP = NPOP + 1
end

-- Pop: un-hide an element and animate it in from state 'cls'
function Pop(el, cls, key)
    HGEN[key] = (HGEN[key] or 0) + 1
    el:SetClass("hidden", false)
    Pulse(el, cls)
end

-- HideLater: after t seconds optionally add 'cls' (fade), then hide.
-- Cancelled automatically when Pop() is called again with the same key.
function HideLater(el, t, key, cls)
    HIDEQ[NHIDE] = {el = el, t = t, key = key, g = HGEN[key] or 0, cls = cls}
    NHIDE = NHIDE + 1
end

function Fade(el, key)
    el:SetClass("pre", true)
    HideLater(el, 0.26, key, "")
end

function ProcessQueues(dt)
    local k = 0
    for i = 0, NPOP - 1 do
        local q = POPQ[i]
        q.f = q.f - 1
        if q.f <= 0 then
            q.el:SetClass(q.cls, false)
        else
            POPQ[k] = q
            k = k + 1
        end
    end
    NPOP = k
    k = 0
    local n = NHIDE
    for i = 0, n - 1 do
        local h = HIDEQ[i]
        h.t = h.t - dt
        if h.t <= 0 then
            if (HGEN[h.key] or 0) == h.g then
                if h.cls ~= "" then
                    h.el:SetClass(h.cls, true)
                    h.cls = ""
                    h.t = 0.32
                    HIDEQ[k] = h
                    k = k + 1
                else
                    h.el:SetClass("hidden", true)
                end
            end
        else
            HIDEQ[k] = h
            k = k + 1
        end
    end
    NHIDE = k
end

-- ================================================================ init
function OS_Init(doc)
    D = doc
    BuildStars()
    BuildGraph()
    BuildSnake()
    InitFS()
    RegWin("term", 660, 420)
    RegWin("files", 700, 440)
    RegWin("mon", 720, 470)
    RegWin("snake", 400, 506)
    RegWin("set", 640, 450)
    RegWin("edit", 620, 440)
    SetSlider("vol", 0.65)
    SetSlider("bri", 1.0)
    ApplyToggles()
    FillEditor("README.md", README)
    TermBanner()
    UpdateClock()
    AdStart()
end

function BuildStars()
    local s = ""
    for i = 0, 109 do
        local x = math.random(0, 1000) / 10
        local r = math.random(0, 100)
        local y = math.floor(r * r) / 100
        local cls = "star t" .. math.random(1, 3)
        if math.random(1, 8) == 1 then cls = cls .. " big" end
        s = s .. "<div class=\"" .. cls .. "\" style=\"left: " .. x .. "%; top: " .. y .. "%;\"></div>"
    end
    El("stars").inner_rml = s
end

-- ===================================================== window manager
function RegWin(id, w, h)
    WIN[id] = {el = El("w-" .. id), open = false, min = false, max = false, placed = false, w = w, h = h, sx = 0, sy = 0, sw = 0, sh = 0}
    WIDS[NWIN] = id
    NWIN = NWIN + 1
end

function Geo(wd, x, y, w, h)
    wd.el.style.left = x .. "px"
    wd.el.style.top = y .. "px"
    wd.el.style.width = w .. "px"
    wd.el.style.height = h .. "px"
end

function OpenApp(id)
    CloseOverlays()
    local wd = WIN[id]
    if wd == nil then
        Toast("Not installed", "'" .. id .. "' is not part of this mockup. Try the terminal instead.")
        return
    end
    if wd.placed == false then
        wd.placed = true
        local sw = SW()
        local sh = SH()
        local w = math.min(wd.w, sw - 12)
        local h = math.min(wd.h, sh - 40)
        PLACE = PLACE + 1
        local x = math.floor((sw - w) / 2) + ((PLACE % 5) * 34) - 68
        local y = math.floor((sh - h) / 2) + ((PLACE % 5) * 24) - 64
        x = Clamp(x, 6, math.max(6, sw - w - 6))
        y = Clamp(y, 36, math.max(36, sh - h - 6))
        Geo(wd, math.floor(x), math.floor(y), w, h)
    end
    if wd.open and wd.min == false then
        FocusWin(id)
        return
    end
    local cls = "pre"
    if wd.min then cls = "minim" end
    wd.open = true
    wd.min = false
    Pop(wd.el, cls, id)
    FocusWin(id)
    El("dk-" .. id):SetClass("running", true)
    if id == "term" then TermFocus() end
    if id == "files" then FilesRender() end
end

function DockClick(id)
    local wd = WIN[id]
    if wd.open and wd.min == false and ACTIVE == id then
        MinWin(id)
    else
        OpenApp(id)
    end
end

function FocusWin(id)
    local wd = WIN[id]
    if ACTIVE ~= "" and ACTIVE ~= id then
        WIN[ACTIVE].el:SetClass("active", false)
    end
    ACTIVE = id
    Z = Z + 1
    wd.el.style["z-index"] = "" .. Z
    wd.el:SetClass("active", true)
    El("app-name").inner_rml = TITLES[id]
end

function Unfocus(id)
    if ACTIVE == id then
        WIN[id].el:SetClass("active", false)
        ACTIVE = ""
        El("app-name").inner_rml = "Desktop"
    end
end

function CloseWin(id)
    local wd = WIN[id]
    if wd.open == false then return end
    wd.open = false
    wd.min = false
    wd.el:SetClass("minim", false)
    Fade(wd.el, id)
    El("dk-" .. id):SetClass("running", false)
    if id == "snake" and SSTATE == "run" then SnakeToggle() end
    Unfocus(id)
end

function MinWin(id)
    local wd = WIN[id]
    wd.min = true
    wd.el:SetClass("minim", true)
    HideLater(wd.el, 0.26, id, "")
    if id == "snake" and SSTATE == "run" then SnakeToggle() end
    Unfocus(id)
end

function MaxWin(id)
    local wd = WIN[id]
    local e = wd.el
    if wd.max then
        wd.max = false
        Geo(wd, wd.sx, wd.sy, wd.sw, wd.sh)
        e:SetClass("max", false)
    else
        wd.max = true
        wd.sx = e.offset_left
        wd.sy = e.offset_top
        wd.sw = e.offset_width
        wd.sh = e.offset_height
        Geo(wd, 0, 30, SW(), SH() - 30)
        e:SetClass("max", true)
    end
    Pulse(e, "bump")
end

function CloseAll()
    for i = 0, NWIN - 1 do
        local id = WIDS[i]
        local wd = WIN[id]
        HGEN[id] = (HGEN[id] or 0) + 1
        wd.open = false
        wd.min = false
        wd.el:SetClass("minim", false)
        wd.el:SetClass("pre", true)
        wd.el:SetClass("hidden", true)
        El("dk-" .. id):SetClass("running", false)
    end
    ACTIVE = ""
    El("app-name").inner_rml = "Desktop"
end

-- ============================================= pointer / touch input
function StartDrag(event, id)
    local wd = WIN[id]
    if wd.max then return end
    local p = event.parameters
    DRAG = {mode = "move", id = id, mx = p.mouse_x, my = p.mouse_y, ox = wd.el.offset_left, oy = wd.el.offset_top}
end

function StartResize(event, id)
    local wd = WIN[id]
    if wd.max then return end
    local p = event.parameters
    DRAG = {mode = "size", id = id, mx = p.mouse_x, my = p.mouse_y, ox = wd.el.offset_width, oy = wd.el.offset_height}
end

function SliderDown(event, id)
    DRAG = {mode = "slider", id = id, mx = 0, my = 0, ox = 0, oy = 0}
    SliderAt(id, event.parameters.mouse_x)
end

function SwipeStart(event)
    local p = event.parameters
    DRAG = {mode = "swipe", id = "", mx = p.mouse_x, my = p.mouse_y, ox = 0, oy = 0}
end

function OS_Down(event)
    CloseOverlays()
end

function OS_Move(event)
    if DRAG == nil then return end
    local p = event.parameters
    local dx = p.mouse_x - DRAG.mx
    local dy = p.mouse_y - DRAG.my
    if DRAG.mode == "move" then
        local e = WIN[DRAG.id].el
        e.style.left = math.floor(Clamp(DRAG.ox + dx, 60 - e.offset_width, SW() - 60)) .. "px"
        e.style.top = math.floor(Clamp(DRAG.oy + dy, 30, SH() - 40)) .. "px"
    elseif DRAG.mode == "size" then
        local e = WIN[DRAG.id].el
        e.style.width = math.floor(math.max(340, DRAG.ox + dx)) .. "px"
        e.style.height = math.floor(math.max(240, DRAG.oy + dy)) .. "px"
    elseif DRAG.mode == "slider" then
        SliderAt(DRAG.id, p.mouse_x)
    end
end

function OS_Up(event)
    if DRAG == nil then return end
    if DRAG.mode == "swipe" then
        local p = event.parameters
        local dx = p.mouse_x - DRAG.mx
        local dy = p.mouse_y - DRAG.my
        if math.abs(dx) < 18 and math.abs(dy) < 18 then
            SnakeTap()
        elseif math.abs(dx) > math.abs(dy) then
            if dx > 0 then
                SnakeDir(1, 0)
            else
                SnakeDir(-1, 0)
            end
        else
            if dy > 0 then
                SnakeDir(0, 1)
            else
                SnakeDir(0, -1)
            end
        end
    end
    DRAG = nil
end

function OS_Key(event)
    local k = event.parameters.key_identifier
    local K = rmlui.key_identifier
    if k == K.ESCAPE then
        CloseOverlays()
        return
    end
    if ACTIVE == "snake" then
        local used = true
        if k == K.UP or k == K.W then
            SnakeDir(0, -1)
        elseif k == K.DOWN or k == K.S then
            SnakeDir(0, 1)
        elseif k == K.LEFT or k == K.A then
            SnakeDir(-1, 0)
        elseif k == K.RIGHT or k == K.D then
            SnakeDir(1, 0)
        elseif k == K.SPACE then
            SnakeToggle()
        else
            used = false
        end
        -- TSRE: a key it used goes no further (a cab's driving keys).
        if used then event:StopPropagation() end
    end
end

-- ===================================================== overlays & toast
function ToggleLauncher()
    if LOPEN then
        CloseOverlays()
        return
    end
    CloseOverlays()
    LOPEN = true
    Pop(El("launcher"), "pre", "launcher")
end

function ToggleQS()
    if QOPEN then
        CloseOverlays()
        return
    end
    CloseOverlays()
    QOPEN = true
    Pop(El("qs"), "pre", "qs")
end

function CloseOverlays()
    if LOPEN then
        LOPEN = false
        Fade(El("launcher"), "launcher")
    end
    if QOPEN then
        QOPEN = false
        Fade(El("qs"), "qs")
    end
end

function Toast(title, msg)
    if TOG.dnd then return end
    El("toast-t").inner_rml = Esc(title)
    El("toast-m").inner_rml = Esc(msg)
    local t = El("toast")
    Pop(t, "pre", "toast")
    HideLater(t, 4.5, "toast", "pre")
end

function HideToast()
    Fade(El("toast"), "toast")
end

-- ============================================== settings & quick settings
function SliderAt(id, mx)
    local tr = El("sl-" .. id)
    local f = (mx - tr.absolute_left) / tr.offset_width
    SetSlider(id, Clamp(f, 0, 1))
end

function SliderVis(id, f)
    if El("sl-" .. id) == nil then return end
    local pc = (math.floor(f * 1000) / 10) .. "%"
    El("sl-" .. id .. "-f").style.width = pc
    El("sl-" .. id .. "-k").style.left = pc
end

function SetSlider(id, f)
    local key = id
    if id == "bri2" then key = "bri" end
    SLIDER[key] = f
    SliderVis(key, f)
    SliderVis(key .. "2", f)
    if key == "bri" then
        local v = 0.25 + (f * 0.75)
        El("dim").style.opacity = "" .. (1 - v)
        El("bri-pct").inner_rml = math.floor(v * 100) .. "%"
    end
    if key == "vol" then
        El("vol-pct").inner_rml = math.floor(f * 100) .. "%"
    end
end

function Toggle(name)
    TOG[name] = TOG[name] == false
    ApplyToggles()
end

function ApplyToggles()
    SetOn("tg-wifi", TOG.wifi)
    SetOn("tg-bt", TOG.bt)
    SetOn("tg-night", TOG.night)
    SetOn("sw-night", TOG.night)
    SetOn("tg-dnd", TOG.dnd)
    SetOn("sw-fx", TOG.fx)
    SetOn("sw-fps", TOG.fps)
    El("night"):SetClass("hidden", TOG.night == false)
    El("wp"):SetClass("still", TOG.fx == false)
    El("fps"):SetClass("hidden", TOG.fps == false)
    El("tray-wifi"):SetClass("off", TOG.wifi == false)
end

function SetTheme(t)
    local w = El("wp")
    w:SetClass(THEME, false)
    THEME = t
    w:SetClass(t, true)
    SetOn("th-dusk", t == "dusk")
    SetOn("th-aurora", t == "aurora")
    SetOn("th-midnight", t == "midnight")
end

function SetAccent(a)
    local r = El("root")
    r:SetClass("accent-" .. ACCENT, false)
    ACCENT = a
    r:SetClass("accent-" .. a, true)
    SetOn("ac-violet", a == "violet")
    SetOn("ac-blue", a == "blue")
    SetOn("ac-green", a == "green")
    SetOn("ac-orange", a == "orange")
    SetOn("ac-pink", a == "pink")
end

function SetPanel(p)
    El("pn-look"):SetClass("hidden", p ~= "look")
    El("pn-disp"):SetClass("hidden", p ~= "disp")
    El("pn-about"):SetClass("hidden", p ~= "about")
    El("nav-look"):SetClass("sel", p == "look")
    El("nav-disp"):SetClass("sel", p == "disp")
    El("nav-about"):SetClass("sel", p == "about")
end

function UpdateClock()
    El("clock").inner_rml = NowText("bar")
end

-- ============================================================ boot
BOOT_T = -1
BOOT_I = 0
BOOT_HTML = ""
BOOT_FADE = false
BOOTMSG = Lines([[Started Journal Service.
Reached target Local File Systems.
Started Load Kernel Modules.
Started udev Kernel Device Manager.
Mounted /boot/efi.
Started Network Manager.
Reached target Network.
Started Bluetooth service.
Started Touch Input Daemon (touchd).
Started PipeWire Multimedia Service.
Started Lua 5.4 Runtime.
Started RmlUi Compositor.
Started Nebula Shell.
Reached target Graphical Interface.]])

function Boot()
    CloseOverlays()
    CloseAll()
    BOOT_T = 0
    BOOT_I = 0
    BOOT_HTML = ""
    BOOT_FADE = false
    UPTIME = 0
    El("boot-log").inner_rml = ""
    El("boot-bar").style.width = "0%"
    local b = El("boot")
    b:SetClass("fade", false)
    b:SetClass("hidden", false)
    El("off"):SetClass("hidden", true)
end

function BootSkip()
    if BOOT_T >= 0 and BOOT_T < 2.4 then BOOT_T = 2.4 end
end

function BootTick(dt)
    if BOOT_T < 0 then return end
    BOOT_T = BOOT_T + dt
    local want = math.floor(BOOT_T / 0.14)
    local changed = false
    while BOOT_I < want and BOOT_I < BOOTMSG.n do
        BOOT_HTML = BOOT_HTML .. "<div><span class=\"ok\">[  OK  ]</span> " .. BOOTMSG[BOOT_I] .. "</div>"
        BOOT_I = BOOT_I + 1
        changed = true
    end
    if changed then El("boot-log").inner_rml = BOOT_HTML end
    El("boot-bar").style.width = math.floor(Clamp(BOOT_T / 2.2, 0, 1) * 100) .. "%"
    if BOOT_T > 2.4 and BOOT_FADE == false then
        BOOT_FADE = true
        El("boot"):SetClass("fade", true)
    end
    if BOOT_T > 3.2 then
        BOOT_T = -1
        El("boot"):SetClass("hidden", true)
        Toast("Welcome to Nebula Linux", "Tap the dock, the desktop icons or Activities to get started.")
    end
end

function Restart()
    CloseOverlays()
    Boot()
end

function PowerOff()
    CloseOverlays()
    CloseAll()
    El("off"):SetClass("hidden", false)
end

-- ============================================================ ad board
-- TSRE (task scripting 13): what the screen showed before it crashed, a
-- slide every 3 s, then the player's crash and the reboot into Nebula.
AD_T = -1
AD_SLIDE = -1
AD_SLIDES = 3
AD_CRASH = 9.0
CRASH_I = 0
CRASH_HTML = ""
CRASHMSG = Lines([[adplayer[1337]: segfault at 10 ip 00007f3a2c41d2e1 sp 00007ffd3b8e9c40 error 4 in libslides.so.3
adplayer[1337]: frame 4127 of campaign "AUTUMN" could not be decoded
systemd[1]: adplayer.service: Main process exited, code=dumped, status=11/SEGV
systemd[1]: adplayer.service: Failed with result 'core-dump'.
watchdog: kiosk shell not responding for 30 s
watchdog: initiating system reboot
reboot: Restarting system]])

function AdStart()
    CloseOverlays()
    CloseAll()
    AD_T = 0
    AD_SLIDE = -1
    CRASH_I = 0
    CRASH_HTML = ""
    El("crash-log").inner_rml = ""
    El("crash"):SetClass("hidden", true)
    El("ad"):SetClass("frozen", false)
    El("ad"):SetClass("hidden", false)
    El("boot"):SetClass("hidden", true)
    El("off"):SetClass("hidden", true)
end

function AdTick(dt)
    if AD_T < 0 then return end
    AD_T = AD_T + dt
    if AD_T < AD_CRASH then
        local s = math.floor(AD_T / 3) % AD_SLIDES
        if s ~= AD_SLIDE then
            AD_SLIDE = s
            for i = 0, AD_SLIDES - 1 do El("ad" .. i):SetClass("hidden", i ~= s) end
        end
        return
    end
    if AD_T < AD_CRASH + 0.8 then
        El("ad"):SetClass("frozen", true)
        return
    end
    El("ad"):SetClass("hidden", true)
    El("crash"):SetClass("hidden", false)
    local want = math.floor((AD_T - AD_CRASH - 0.8) / 0.4) + 1
    local changed = false
    while CRASH_I < want and CRASH_I < CRASHMSG.n do
        CRASH_HTML = CRASH_HTML .. "<div>" .. Esc(CRASHMSG[CRASH_I]) .. "</div>"
        CRASH_I = CRASH_I + 1
        changed = true
    end
    if changed then El("crash-log").inner_rml = CRASH_HTML end
    if CRASH_I >= CRASHMSG.n and AD_T > (AD_CRASH + 0.8 + (CRASHMSG.n * 0.4) + 1.5) then
        AD_T = -1
        El("crash"):SetClass("hidden", true)
        Boot()
    end
end

-- ======================================================= file system
FS = {}

function Join(dir, name)
    if dir == "/" then return "/" .. name end
    return dir .. "/" .. name
end

function Parent(p)
    local i = string.len(p)
    while i > 1 and string.sub(p, i, i) ~= "/" do i = i - 1 end
    if i <= 1 then return "/" end
    return string.sub(p, 1, i - 1)
end

function Dir(p)
    FS[p] = {n = 0}
end

function Ent(dir, name, kind, size, text)
    local d = FS[dir]
    d[d.n] = {name = name, kind = kind, size = size, text = text}
    d.n = d.n + 1
    if kind == "dir" then Dir(Join(dir, name)) end
end

function FindEnt(dir, name)
    local d = FS[dir]
    if d == nil then return nil end
    for i = 0, d.n - 1 do
        if d[i].name == name then return d[i] end
    end
    return nil
end

function Pretty(p)
    if p == "/home/nova" then return "~" end
    if string.sub(p, 1, 11) == "/home/nova/" then return "~/" .. string.sub(p, 12) end
    if p == "/trash" then return "Trash" end
    return p
end

README = [[# Nebula Linux 26.10 "Aurora"

This whole desktop is ONE RML document,
ONE RCSS stylesheet and ONE Lua 5.4 script.
No images, no fonts beyond two faces, no shaders.

What it exercises in your RmlUi renderer:
  - ~1000 live elements, nested + rotated transforms
  - vertex-colour gradients and many alpha layers
  - keyframe animations and class transitions
  - border-radius everywhere, overflow clipping
  - inner_rml rebuilds every frame (monitor, snake)
  - drag, resize, sliders, swipe  (mouse == touch)

Try:  open the terminal and type 'neofetch'.]]

TODO = [[[x] boot sequence
[x] window manager (drag, resize, max, min)
[x] terminal with history (arrow up / down)
[x] snake with swipe controls
[ ] hold 144 fps on the tablet
[ ] pinch-zoom on the file grid
[ ] port the dock to the real game HUD]]

NOTES = [[Renderer notes
--------------
* batch the star field: 110 tiny quads
* the wallpaper layers are fully opaque below 80%
* watch scissor regions on rotated children
* transitions only trigger on class changes]]

MAINLUA = [[-- host loop (pseudo code)
local doc = context:LoadDocument("linux.rml")
doc:Show()

while running do
    local dt = clock:Tick()
    OS_Tick(dt)        -- drives clock, monitor, snake
    context:Update()
    context:Render()
end]]

RMLNOTE = [[<rml>
  <body>
    <div class="win">touch me</div>
  </body>
</rml>]]

function InitFS()
    Dir("/")
    Ent("/", "bin", "dir", "", "")
    Ent("/", "etc", "dir", "", "")
    Ent("/", "home", "dir", "", "")
    Ent("/", "usr", "dir", "", "")
    Ent("/", "var", "dir", "", "")
    Ent("/etc", "os-release", "doc", "382 B", "NAME=\"Nebula Linux\"\nVERSION=\"26.10 (Aurora)\"\nID=nebula\nPRETTY_NAME=\"Nebula Linux 26.10\"")
    Ent("/etc", "hostname", "doc", "7 B", "nebula")
    Ent("/bin", "zsh", "bin", "912 KB", "")
    Ent("/bin", "lua5.4", "bin", "274 KB", "")
    Ent("/home", "nova", "dir", "", "")
    local H = "/home/nova"
    Ent(H, "Desktop", "dir", "", "")
    Ent(H, "Documents", "dir", "", "")
    Ent(H, "Downloads", "dir", "", "")
    Ent(H, "Music", "dir", "", "")
    Ent(H, "Pictures", "dir", "", "")
    Ent(H, "Projects", "dir", "", "")
    Ent(H, "README.md", "doc", "612 B", README)
    Ent(H, "todo.txt", "doc", "241 B", TODO)
    Ent(H, "snake", "bin", "48 KB", "")
    Ent(H .. "/Documents", "notes.txt", "doc", "188 B", NOTES)
    Ent(H .. "/Documents", "budget.ods", "doc", "14 KB", "(binary spreadsheet - preview not available)")
    Ent(H .. "/Documents", "talk-slides.odp", "doc", "2.1 MB", "(binary presentation - preview not available)")
    Ent(H .. "/Downloads", "nebula-26.10-x86_64.iso", "iso", "2.4 GB", "")
    Ent(H .. "/Downloads", "rmlui-6.0.zip", "iso", "8.7 MB", "")
    Ent(H .. "/Music", "synthwave-mix.flac", "snd", "48 MB", "")
    Ent(H .. "/Music", "lofi-beats.ogg", "snd", "6.2 MB", "")
    Ent(H .. "/Music", "rain-loop.ogg", "snd", "1.1 MB", "")
    Ent(H .. "/Pictures", "wallpaper-dusk.png", "img", "3.2 MB", "")
    Ent(H .. "/Pictures", "screenshot-01.png", "img", "640 KB", "")
    Ent(H .. "/Pictures", "screenshot-02.png", "img", "702 KB", "")
    Ent(H .. "/Pictures", "tablet-test.jpg", "img", "1.8 MB", "")
    Ent(H .. "/Projects", "rmlui-stress", "dir", "", "")
    Ent(H .. "/Projects/rmlui-stress", "main.lua", "doc", "301 B", MAINLUA)
    Ent(H .. "/Projects/rmlui-stress", "touch-test.rml", "doc", "88 B", RMLNOTE)
    Dir("/trash")
    Ent("/trash", "old-theme.rcss", "doc", "2 KB", "/* nothing to see here */")
    Ent("/trash", "Untitled Folder", "dir", "", "")
end

-- ============================================================ files app
FCWD = "/home/nova"

function OpenFolder(p)
    FCWD = p
    OpenApp("files")
    FilesRender()
end

function OpenDoc(dir, name)
    local e = FindEnt(dir, name)
    if e ~= nil then OpenEditor(e.name, e.text) end
end

function FilesGo(p)
    if FS[p] == nil then return end
    FCWD = p
    FilesRender()
end

function FilesUp()
    if FCWD == "/trash" then
        FilesGo("/home/nova")
    else
        FilesGo(Parent(FCWD))
    end
end

function FileIcon(kind)
    if kind == "dir" then
        return "<div class=\"fic\"><div class=\"fd-tab\"></div><div class=\"fd-body\"></div><div class=\"fd-shine\"></div></div>"
    elseif kind == "img" then
        return "<div class=\"fic\"><div class=\"fp\"></div><div class=\"fi-sky\"><div class=\"fi-sun\"></div><div class=\"fi-m\"></div></div></div>"
    elseif kind == "snd" then
        return "<div class=\"fic\"><div class=\"fp\"></div><div class=\"fs-h\"></div><div class=\"fs-b\" style=\"left: 14dp; top: 26dp; height: 12dp;\"></div><div class=\"fs-b\" style=\"left: 20dp; top: 20dp; height: 18dp;\"></div><div class=\"fs-b\" style=\"left: 26dp; top: 28dp; height: 10dp;\"></div><div class=\"fs-b\" style=\"left: 32dp; top: 23dp; height: 15dp;\"></div></div>"
    elseif kind == "bin" then
        return "<div class=\"fic\"><div class=\"fb\"><div class=\"fb-t\">&gt;_</div></div></div>"
    elseif kind == "iso" then
        return "<div class=\"fic\"><div class=\"fdisc\"></div><div class=\"fdisc2\"></div><div class=\"fdisc3\"></div></div>"
    end
    return "<div class=\"fic\"><div class=\"fp\"></div><div class=\"fl\" style=\"top: 11dp; width: 20dp;\"></div><div class=\"fl\" style=\"top: 17dp; width: 16dp;\"></div><div class=\"fl\" style=\"top: 23dp; width: 20dp;\"></div><div class=\"fl\" style=\"top: 29dp; width: 12dp;\"></div></div>"
end

function FilesRender()
    local d = FS[FCWD]
    local s = ""
    for i = 0, d.n - 1 do
        local e = d[i]
        s = s .. "<div class=\"fitem\" onclick=\"FilesClick(" .. i .. ")\">" .. FileIcon(e.kind) .. "<div class=\"fname\">" .. Esc(e.name) .. "</div></div>"
    end
    if d.n == 0 then s = "<div class=\"fempty\">This folder is empty</div>" end
    El("files-grid").inner_rml = s
    El("files-path").inner_rml = Esc(Pretty(FCWD))
    El("files-status").inner_rml = d.n .. " items"
    El("fs-home"):SetClass("sel", FCWD == "/home/nova")
    El("fs-docs"):SetClass("sel", FCWD == "/home/nova/Documents")
    El("fs-down"):SetClass("sel", FCWD == "/home/nova/Downloads")
    El("fs-music"):SetClass("sel", FCWD == "/home/nova/Music")
    El("fs-pics"):SetClass("sel", FCWD == "/home/nova/Pictures")
    El("fs-proj"):SetClass("sel", FCWD == "/home/nova/Projects")
    El("fs-root"):SetClass("sel", FCWD == "/")
    El("fs-trash"):SetClass("sel", FCWD == "/trash")
end

function FilesClick(i)
    local e = FS[FCWD][i]
    El("files-status").inner_rml = Esc(e.name) .. "  -  " .. e.size
    if e.kind == "dir" then
        FilesGo(Join(FCWD, e.name))
    elseif e.kind == "doc" then
        OpenEditor(e.name, e.text)
    elseif e.kind == "bin" then
        if e.name == "snake" then
            OpenApp("snake")
        else
            OpenApp("term")
            TermRun(e.name)
        end
    elseif e.kind == "snd" then
        Toast("Now playing", e.name .. "  -  volume " .. math.floor(SLIDER.vol * 100) .. "%")
    else
        Toast(e.name, "No application installed to open this kind of file.")
    end
end

-- =========================================================== editor
function OpenEditor(name, text)
    FillEditor(name, text)
    OpenApp("edit")
end

function FillEditor(name, text)
    local L = Lines(text)
    local s = ""
    for i = 0, L.n - 1 do
        s = s .. "<div class=\"eline\"><span class=\"eno\">" .. (i + 1) .. "</span><span class=\"etx\">" .. Esc(L[i]) .. "</span></div>"
    end
    El("edit-body").inner_rml = s
    El("edit-title").inner_rml = Esc(name) .. "  -  Text Editor"
    El("edit-file").inner_rml = Esc(name)
end

-- ========================================================= terminal
TL = {}
TL0 = 0
TL1 = 0
CWD = "/home/nova"
HIST = {}
NH = 0
HP = 0
TSCROLL = 0
UPTIME = 0

LOGO = Lines([[
          .:.
        .:::::.
      .:::' ':::.
    .:::'  *  ':::.
  .:::'   / \   ':::.
   ':::. /   \ .:::'
     ':::.   .:::'
       ':::.:::'
         ':::'
           ']])

function PS()
    return "<span class=\"c-acc c-b\">nova@nebula</span>:<span class=\"c-blue c-b\">" .. Esc(Pretty(CWD)) .. "</span>$ "
end

function TermPrint(rml)
    if rml == "" then rml = " " end
    TL[TL1] = rml
    TL1 = TL1 + 1
    while (TL1 - TL0) > 240 do
        TL[TL0] = nil
        TL0 = TL0 + 1
    end
end

function TermText(t)
    local L = Lines(t)
    for i = 0, L.n - 1 do TermPrint(Esc(L[i])) end
end

function TermFlush()
    local s = ""
    for i = TL0, TL1 - 1 do
        s = s .. "<div class=\"tl\">" .. TL[i] .. "</div>"
    end
    El("term-out").inner_rml = s
    El("term-ps").inner_rml = "nova@nebula:" .. Esc(Pretty(CWD)) .. "$"
    El("term-title").inner_rml = "nova@nebula: " .. Esc(Pretty(CWD))
    TSCROLL = 3
end

function TermFocus()
    El("term-cmd"):Focus()
end

function TermBanner()
    TermPrint("<span class=\"c-acc c-b\">Nebula Linux 26.10</span> <span class=\"c-dim\">(tty1)  -  RmlUi terminal emulator</span>")
    TermPrint("Type <span class=\"c-yellow\">help</span> for commands, or tap a chip above.")
    TermPrint("")
    TermFlush()
end

function TermKey(event)
    local k = event.parameters.key_identifier
    local K = rmlui.key_identifier
    local inp = El("term-cmd")
    if k == K.RETURN or k == K.NUMPADENTER then
        event:StopPropagation()
        local cmd = InputGet(inp)
        InputSet(inp, "")
        TermRun(cmd)
    elseif k == K.UP then
        event:StopPropagation()
        if HP > 0 then
            HP = HP - 1
            InputSet(inp, HIST[HP])
        end
    elseif k == K.DOWN then
        event:StopPropagation()
        if HP < (NH - 1) then
            HP = HP + 1
            InputSet(inp, HIST[HP])
        else
            HP = NH
            InputSet(inp, "")
        end
    end
end

function TermRun(cmd)
    cmd = Trim(cmd)
    TermPrint(PS() .. Esc(cmd))
    if cmd ~= "" then
        HIST[NH] = cmd
        NH = NH + 1
        HP = NH
        TermExec(cmd)
    end
    TermFlush()
end

function Resolve(arg)
    if arg == "" or arg == "~" then return "/home/nova" end
    if arg == ".." then return Parent(CWD) end
    if arg == "." then return CWD end
    local p = arg
    if string.sub(arg, 1, 2) == "~/" then
        p = "/home/nova/" .. string.sub(arg, 3)
    elseif string.sub(arg, 1, 1) ~= "/" then
        p = Join(CWD, arg)
    end
    if string.len(p) > 1 and string.sub(p, -1) == "/" then p = string.sub(p, 1, -2) end
    return p
end

function EntRml(e)
    local n = Esc(e.name)
    if e.kind == "dir" then return "<span class=\"c-blue c-b\">" .. n .. "/</span>" end
    if e.kind == "bin" then return "<span class=\"c-green c-b\">" .. n .. "*</span>" end
    if e.kind == "img" then return "<span class=\"c-mag\">" .. n .. "</span>" end
    if e.kind == "snd" then return "<span class=\"c-cyan\">" .. n .. "</span>" end
    if e.kind == "iso" then return "<span class=\"c-red\">" .. n .. "</span>" end
    return n
end

function CmdLs(arg)
    local long = false
    if string.sub(arg, 1, 1) == "-" then
        long = true
        local sp = string.find(arg, " ", 1, true)
        if sp == nil then
            arg = ""
        else
            arg = Trim(string.sub(arg, sp + 1))
        end
    end
    local p = Resolve(arg)
    local d = FS[p]
    if d == nil then
        TermPrint("ls: cannot access '" .. Esc(arg) .. "': No such file or directory")
        return
    end
    if long then
        TermPrint("total " .. (d.n * 4))
        for i = 0, d.n - 1 do
            local e = d[i]
            local perm = "-rw-r--r--"
            local sz = e.size
            if e.kind == "dir" then
                perm = "drwxr-xr-x"
                sz = "4.0 KB"
            end
            if e.kind == "bin" then perm = "-rwxr-xr-x" end
            TermPrint("<span class=\"c-dim\">" .. perm .. "  nova nova " .. string.format("%8s", sz) .. "  Dec  1 21:21</span>  " .. EntRml(e))
        end
        return
    end
    local s = ""
    for i = 0, d.n - 1 do
        s = s .. EntRml(d[i]) .. "   "
    end
    TermPrint(s)
end

function CmdNeofetch()
    local mins = math.floor(UPTIME / 60)
    local info = {n = 0}
    local acc = "<span class=\"c-acc c-b\">"
    info[0] = acc .. "nova</span>@" .. acc .. "nebula</span>"
    info[1] = "<span class=\"c-dim\">-----------</span>"
    info[2] = acc .. "OS</span>: Nebula Linux 26.10 x86_64"
    info[3] = acc .. "Host</span>: RmlUi Virtual Machine"
    info[4] = acc .. "Kernel</span>: 6.12.4-nebula"
    info[5] = acc .. "Uptime</span>: " .. mins .. " mins"
    info[6] = acc .. "Packages</span>: 1873 (nbpkg)"
    info[7] = acc .. "Shell</span>: zsh 5.9"
    info[8] = acc .. "Resolution</span>: " .. math.floor(SW()) .. "x" .. math.floor(SH())
    info[9] = acc .. "DE</span>: Nebula Shell"
    info[10] = acc .. "Theme</span>: " .. THEME .. " / " .. ACCENT
    info[11] = acc .. "CPU</span>: Virtual 8-core @ 3.60GHz"
    info[12] = acc .. "GPU</span>: RmlUi RenderInterface"
    info[13] = acc .. "FPS</span>: " .. FPS
    for i = 0, 13 do
        local l = ""
        if i < LOGO.n then l = LOGO[i] end
        TermPrint("<span class=\"c-acc\">" .. Esc(l) .. string.rep("&nbsp;", 24 - string.len(l)) .. "</span>" .. info[i])
    end
    local pal = ""
    for i = 0, 7 do pal = pal .. "<span class=\"pb p" .. i .. "\"></span>" end
    TermPrint(string.rep("&nbsp;", 24) .. pal)
end

function CmdTop()
    local mins = math.floor(UPTIME / 60)
    TermPrint("top - " .. NowText("hms") .. " up " .. mins .. " min,  1 user,  load average: 0.42, 0.37, 0.31")
    TermPrint("Tasks: <span class=\"c-b\">214</span> total,   <span class=\"c-b\">1</span> running, <span class=\"c-b\">213</span> sleeping")
    TermPrint("%Cpu(s): " .. string.format("%4.1f", CPU_TOT) .. " us,  3.1 sy,  0.0 ni")
    TermPrint("MiB Mem:  15872.0 total,  " .. string.format("%7.1f", MEM) .. " used")
    TermPrint("")
    TermPrint("<span class=\"c-dim\">    PID USER      %CPU  %MEM  COMMAND</span>")
    TermPrint(string.format("%7d %-8s %5.1f %5.1f  %s", 1337, "nova", PCPU[0], 1.3, "rml-compositor"))
    TermPrint(string.format("%7d %-8s %5.1f %5.1f  %s", 2048, "nova", PCPU[1], 0.3, "lua5.4"))
    TermPrint(string.format("%7d %-8s %5.1f %5.1f  %s", 911, "nova", PCPU[2], 1.0, "nebula-shell"))
    TermPrint(string.format("%7d %-8s %5.1f %5.1f  %s", 433, "root", PCPU[3], 0.1, "touchd"))
    TermPrint(string.format("%7d %-8s %5.1f %5.1f  %s", 702, "nova", PCPU[4], 0.2, "pipewire"))
    TermPrint("<span class=\"c-dim\">(live view: open System Monitor)</span>")
end

function TermExec(cmd)
    local sp = string.find(cmd, " ", 1, true)
    local c = cmd
    local arg = ""
    if sp ~= nil then
        c = string.sub(cmd, 1, sp - 1)
        arg = Trim(string.sub(cmd, sp + 1))
    end
    if c == "help" then
        TermPrint("<span class=\"c-acc c-b\">nebula shell</span> - built-in commands:")
        TermPrint("  <span class=\"c-yellow\">ls cd pwd cat echo clear history whoami hostname</span>")
        TermPrint("  <span class=\"c-yellow\">uname date uptime neofetch top open theme accent exit</span>")
        TermPrint("  apps:   <span class=\"c-green\">snake  files  monitor  settings  edit FILE</span>")
        TermPrint("  themes: dusk aurora midnight    accents: violet blue green orange pink")
    elseif c == "ls" or c == "ll" or c == "dir" then
        if c == "ll" then arg = Trim("-l " .. arg) end
        CmdLs(arg)
    elseif c == "cd" then
        local p = Resolve(arg)
        if FS[p] == nil then
            TermPrint("cd: no such file or directory: " .. Esc(arg))
        else
            CWD = p
        end
    elseif c == "pwd" then
        TermPrint(Esc(CWD))
    elseif c == "cat" or c == "less" or c == "more" then
        local p = Resolve(arg)
        local e = FindEnt(Parent(p), string.sub(p, string.len(Parent(p)) + 2))
        if Parent(p) == "/" then e = FindEnt("/", string.sub(p, 2)) end
        if arg == "" then
            TermPrint("usage: cat FILE")
        elseif e == nil then
            TermPrint("cat: " .. Esc(arg) .. ": No such file or directory")
        elseif e.kind == "dir" then
            TermPrint("cat: " .. Esc(arg) .. ": Is a directory")
        elseif e.kind ~= "doc" then
            TermPrint("cat: " .. Esc(arg) .. ": binary file, not printing")
        else
            TermText(e.text)
        end
    elseif c == "edit" or c == "nano" or c == "vim" or c == "vi" then
        local p = Resolve(arg)
        local e = FindEnt(Parent(p), string.sub(p, string.len(Parent(p)) + 2))
        if e == nil or e.kind ~= "doc" then
            OpenEditor("untitled", "")
        else
            OpenEditor(e.name, e.text)
        end
    elseif c == "echo" then
        TermPrint(Esc(arg))
    elseif c == "clear" or c == "cls" then
        TL0 = TL1
    elseif c == "history" then
        for i = 0, NH - 1 do TermPrint(string.format("%5d  ", i + 1) .. Esc(HIST[i])) end
    elseif c == "whoami" then
        TermPrint("nova")
    elseif c == "hostname" then
        TermPrint("nebula")
    elseif c == "uname" then
        if arg == "" then
            TermPrint("Linux")
        else
            TermPrint("Linux nebula 6.12.4-nebula #1 SMP PREEMPT_DYNAMIC x86_64 GNU/Linux")
        end
    elseif c == "date" then
        TermPrint(NowText("date"))
    elseif c == "uptime" then
        TermPrint(" " .. NowText("hms") .. " up " .. math.floor(UPTIME / 60) .. " min,  1 user,  load average: 0.42, 0.37, 0.31")
    elseif c == "neofetch" or c == "fastfetch" then
        CmdNeofetch()
    elseif c == "top" or c == "htop" or c == "btop" then
        CmdTop()
    elseif c == "snake" or c == "./snake" then
        OpenApp("snake")
    elseif c == "files" or c == "nautilus" or c == "xdg-open" then
        OpenFolder(CWD)
    elseif c == "monitor" then
        OpenApp("mon")
    elseif c == "settings" then
        OpenApp("set")
    elseif c == "open" then
        if arg == "monitor" then arg = "mon" end
        if arg == "settings" then arg = "set" end
        OpenApp(arg)
    elseif c == "theme" then
        if arg == "dusk" or arg == "aurora" or arg == "midnight" then
            SetTheme(arg)
            TermPrint("wallpaper set to <span class=\"c-acc\">" .. arg .. "</span>")
        else
            TermPrint("usage: theme dusk|aurora|midnight")
        end
    elseif c == "accent" then
        if arg == "violet" or arg == "blue" or arg == "green" or arg == "orange" or arg == "pink" then
            SetAccent(arg)
            TermPrint("accent set to <span class=\"c-acc\">" .. arg .. "</span>")
        else
            TermPrint("usage: accent violet|blue|green|orange|pink")
        end
    elseif c == "sudo" then
        TermPrint("[sudo] password for nova: ")
        TermPrint("<span class=\"c-red\">nova is not in the sudoers file. This incident will be reported.</span>")
    elseif c == "rm" then
        TermPrint("rm: cannot remove '" .. Esc(arg) .. "': Read-only file system (it's a mockup)")
    elseif c == "reboot" then
        Restart()
    elseif c == "poweroff" or c == "shutdown" then
        PowerOff()
    elseif c == "exit" or c == "logout" then
        CloseWin("term")
    else
        TermPrint("zsh: command not found: " .. Esc(c))
    end
end

-- ===================================================== system monitor
NG = 60
CPU = {}
CPU_TOT = 20
GV = {}
GCOL = {}
CF = {}
CL = {}
PCPU = {}
MEM = 5200
MON_T = 0
MON_SEC = 0

function BuildGraph()
    local s = ""
    for i = 0, NG - 1 do
        GV[i] = 10
        s = s .. "<div class=\"gcol acc-bg\" id=\"g" .. i .. "\" style=\"left: " .. ((i * 100) / NG) .. "%; height: 10%;\"></div>"
    end
    El("graph").inner_rml = s
    for i = 0, NG - 1 do GCOL[i] = El("g" .. i) end
    for i = 0, 7 do
        CPU[i] = math.random(5, 40)
        CF[i] = El("cf" .. i)
        CL[i] = El("cl" .. i)
    end
    for i = 0, 4 do PCPU[i] = 1 end
end

function MonTick(dt)
    MON_T = MON_T + dt
    if MON_T < 0.125 then return end
    MON_T = 0
    local tot = 0
    for i = 0, 7 do
        local v = CPU[i] + math.random(-11, 11)
        if math.random(1, 25) == 1 then v = v + 35 end
        v = Clamp(v, 2, 98)
        CPU[i] = v
        tot = tot + v
        CF[i].style.height = v .. "%"
        CL[i].inner_rml = v .. "%"
    end
    CPU_TOT = tot / 8
    El("cpu-tot").inner_rml = math.floor(CPU_TOT) .. "%"
    for i = 0, NG - 2 do GV[i] = GV[i + 1] end
    GV[NG - 1] = CPU_TOT
    for i = 0, NG - 1 do GCOL[i].style.height = math.floor(GV[i]) .. "%" end
    MEM = Clamp(MEM + math.random(-60, 60), 4200, 7400)
    El("mem-t").inner_rml = string.format("%.1f GiB", MEM / 1024)
    El("mem-f").style.width = math.floor((MEM * 100) / 15872) .. "%"
    MON_SEC = MON_SEC + 1
    if MON_SEC >= 8 then
        MON_SEC = 0
        for i = 0, 4 do
            PCPU[i] = math.random(0, 180) / 10
            El("pc" .. i).inner_rml = string.format("%.1f%%", PCPU[i])
        end
        El("net-rx").inner_rml = math.random(20, 900) .. " KiB/s"
        El("net-tx").inner_rml = math.random(2, 120) .. " KiB/s"
    end
end

-- ============================================================ snake
GW = 22
GH = 16
CELLS = {}
OCC = {}
SN = {}
SHD = -1
STL = 0
DX = 1
DY = 0
NDX = 1
NDY = 0
FOOD = -1
SCORE = 0
BEST = 0
SSTATE = "ready"
STEP_T = 0
SPEED = 0.13

function BuildSnake()
    local s = ""
    for y = 0, GH - 1 do
        for x = 0, GW - 1 do
            local i = (y * GW) + x
            s = s .. "<div class=\"cell\" id=\"c" .. i .. "\" style=\"left: " .. ((x * 16) + 1) .. "dp; top: " .. ((y * 16) + 1) .. "dp;\"></div>"
        end
    end
    El("board-cells").inner_rml = s
    for i = 0, (GW * GH) - 1 do CELLS[i] = El("c" .. i) end
    SnakeReset()
end

function SnakeReset()
    for i = 0, (GW * GH) - 1 do
        OCC[i] = false
        CELLS[i].class_name = "cell"
    end
    SN = {}
    SHD = -1
    STL = 0
    local y = math.floor(GH / 2)
    for x = 3, 6 do SnakePush((y * GW) + x) end
    DX = 1
    DY = 0
    NDX = 1
    NDY = 0
    SCORE = 0
    SPEED = 0.13
    STEP_T = 0
    SnakeFood()
    SnakeHUD()
end

function SnakePush(i)
    if SHD >= 0 then CELLS[SN[SHD]]:SetClass("h", false) end
    SHD = SHD + 1
    SN[SHD] = i
    OCC[i] = true
    CELLS[i]:SetClass("s", true)
    CELLS[i]:SetClass("h", true)
end

function SnakePop()
    local i = SN[STL]
    SN[STL] = nil
    STL = STL + 1
    OCC[i] = false
    CELLS[i]:SetClass("s", false)
end

function SnakeFood()
    local i = math.random(0, (GW * GH) - 1)
    local tries = 0
    while OCC[i] == true and tries < 800 do
        i = math.random(0, (GW * GH) - 1)
        tries = tries + 1
    end
    FOOD = i
    CELLS[i]:SetClass("f", true)
end

function SnakeHUD()
    El("sn-score").inner_rml = "" .. SCORE
    El("sn-best").inner_rml = "" .. BEST
    if SSTATE == "run" then
        El("sn-pbtn").inner_rml = "Pause"
    else
        El("sn-pbtn").inner_rml = "Play"
    end
end

function SnakeStep()
    DX = NDX
    DY = NDY
    local h = SN[SHD]
    local x = (h % GW) + DX
    local y = math.floor(h / GW) + DY
    if x < 0 then x = GW - 1 end
    if x >= GW then x = 0 end
    if y < 0 then y = GH - 1 end
    if y >= GH then y = 0 end
    local ni = (y * GW) + x
    local eat = ni == FOOD
    if eat == false then SnakePop() end
    if OCC[ni] == true then
        SnakeOver()
        return
    end
    SnakePush(ni)
    if eat then
        CELLS[ni]:SetClass("f", false)
        SCORE = SCORE + 10
        if SPEED > 0.06 then SPEED = SPEED - 0.004 end
        SnakeFood()
        SnakeHUD()
        Pulse(El("board"), "eat")
    end
end

function SnakeOver()
    SSTATE = "over"
    if SCORE > BEST then BEST = SCORE end
    SnakeHUD()
    El("sn-title").inner_rml = "GAME OVER"
    El("sn-sub").inner_rml = "score " .. SCORE .. "  -  tap to play again"
    El("snake-ov"):SetClass("hidden", false)
    Pulse(El("board"), "dead")
end

function SnakeStart()
    if SSTATE == "over" then SnakeReset() end
    SSTATE = "run"
    El("snake-ov"):SetClass("hidden", true)
    SnakeHUD()
end

function SnakeToggle()
    if SSTATE == "run" then
        SSTATE = "pause"
        El("sn-title").inner_rml = "PAUSED"
        El("sn-sub").inner_rml = "tap the board to continue"
        El("snake-ov"):SetClass("hidden", false)
        SnakeHUD()
    else
        SnakeStart()
    end
end

function SnakeTap()
    if SSTATE ~= "run" then SnakeStart() end
end

function SnakeDir(dx, dy)
    if SSTATE ~= "run" then SnakeStart() end
    if dx ~= 0 and DX ~= 0 then return end
    if dy ~= 0 and DY ~= 0 then return end
    NDX = dx
    NDY = dy
end

-- ============================================================= tick
function OS_Tick(dt)
    if D == nil then return end
    if dt > 0.1 then dt = 0.1 end
    NOW = NOW + dt
    UPTIME = UPTIME + dt
    ProcessQueues(dt)
    AdTick(dt)
    BootTick(dt)
    FPS_N = FPS_N + 1
    FPS_T = FPS_T + dt
    if FPS_T >= 0.5 then
        FPS = math.floor((FPS_N / FPS_T) + 0.5)
        FPS_N = 0
        FPS_T = 0
        El("fps").inner_rml = FPS .. " fps"
        El("mon-fps").inner_rml = FPS .. " fps"
        El("disp-hz").inner_rml = FPS .. " Hz"
        El("disp-res").inner_rml = math.floor(SW()) .. " x " .. math.floor(SH())
    end
    CLOCK_T = CLOCK_T + dt
    if CLOCK_T >= 1 then
        CLOCK_T = 0
        UpdateClock()
    end
    if WIN.mon.open and WIN.mon.min == false then MonTick(dt) end
    if SSTATE == "run" then
        STEP_T = STEP_T + dt
        if STEP_T >= SPEED then
            STEP_T = STEP_T - SPEED
            if STEP_T > SPEED then STEP_T = 0 end
            SnakeStep()
        end
    end
    if TSCROLL > 0 then
        TSCROLL = TSCROLL - 1
        local o = El("term-out")
        o.scroll_top = o.scroll_height
    end
end
