# Task 08 - The device template (a computer starting, then its app)

## Objective

The screens in a modern cab are computers: a driver's display, a
timetable terminal, a radio. MaSzyna's screens show them starting (a BIOS
screen, a boot loader, an operating system's messages, a splash with a
progress bar) before the device's own app. TSRE gives this start once, as
a shared template in TSRE's appdata; each display, in its vehicle's pack,
names its steps and holds its app.

Decided by the user, 2026-11-27 (`../maszyna/08-screens.md`): a shared
template for the start, each display then its own app; it lives in TSRE's
appdata beside `hud.rml` (TSRE's own generic work, the first of the shared
display scripts in appdata the user called a future step); no new root
for it.

## MaSzyna's starts

Each script draws its own, as a timeline. The Impuls 31WE's driver's TFT
(`en63_renderer.py`) counts the seconds since power-on (battery or
converter; from `state['seconds']`, simulation time):

| From (s) | Shown |
|---|---|
| 0 | a BIOS picture |
| 2 | a second BIOS picture (the BIOS configuration table) |
| 3, 4 | GRUB lines |
| 5 | a third picture |
| 6 | blank; until 8: "Starting up ...", the kernel's line |
| 8 | Tux and the kernel's lines |
| 9 | a splash (MEDCOM) with a progress bar filling at 72 px a second |
| 14 | console lines (`INIT`, `udevd`, the network, the watchdog, CAN bus) |
| 15 | blank |
| 17 | a cursor |
| 21 | the app |

The Impuls's timetable terminal (Aksel) starts with its own BIOS screen;
the other devices' starts are read with task maszyna 08's harness. Real
devices often run Windows; the Impuls TFT shows Linux.

## TSRE today

- TSRE's UI folder (`appdata/<version>/ui`) holds TSRE's own documents
  (`hud.rml`, `loco.rml`, the explore menus) and its fonts, which load
  when the UI starts. No RmlUi template is loaded.
- RmlUi keeps loaded templates in one global cache by the name in the
  template file (`TemplateCache::GetTemplate`); a document uses one with
  `<body template="name">`, its content going into the template's element
  named by `content="..."`.
- The UI's one Lua state (the HUD and every display) has TSRE's UI folder
  as `require`'s module root (`UiRuntime.cpp:278`); documents may read
  files from the UI folder (`Runtime::reads`, `UiRuntime.cpp:431`).

## Design (proposed)

- **`tsre-device`**, an RML template with its RCSS (and a Lua module if
  needed) in TSRE's UI folder, loaded by TSRE when the UI starts, as its
  fonts are. A display uses it with `<body template="tsre-device">` and
  puts its app in the body. TSRE's template names carry the `tsre-`
  prefix; a document's template of the same name is reported, the first
  loaded kept.
- **The steps as data, in the document:** a start block listing steps,
  each with its time from power-on and what it shows: a picture (from the
  display's `DISPLAYS` folder), lines of text in a console style, a
  progress bar, a blank screen, a cursor. The template shows the steps due
  and then the app. Declarative, no Lua run each redraw (the guide's
  advice, task 02).
- **Power:** TSRE gives the display `device.on` and `device.on_for` (seconds
  of simulation time since it came on, 0 while off), from a power value
  of the vehicle's (`eng.*`, task 07) named by the display. Power lost:
  dark; power back: the start again.
- **Lengths** (the user, 2026-11-28): short in the development and test
  stages (MaSzyna's starts take 20 s to over a minute; the Elf's Ente
  terminal 96 s and a 10 s search). The documents' steps keep the real
  times; the template plays them at a scale, one value in the template,
  short for now. What players get is decided before packs are shared.
- **Presets** in the template for the common starts (a BIOS table, a
  Windows-like and a Linux-like start), drawn in CSS so packs need no
  pictures for them; a pack can use its own pictures instead.
- **The maker** (the user, 2026-11-28): the maker's name as text in the
  template's own style (a generic name by default, or none), or a picture
  when the display gives one: from the display's `DISPLAYS` folder,
  `[[Textures]]` (MaSzyna's `textures/`) or `[[Vehicle]]` (a MaSzyna
  vehicle's own folder), through TexLib (PNG, DDS, TGA, BMP, JPEG).

Future extension: SVG pictures (RmlUi's SVG plugin; TSRE's RmlUi build has
Core, Debugger and Lua only).

## Steps (on the user's go)

1. The template, loaded at the UI's start; `device.on`, `device.on_for`.
2. The presets; an example display.
3. Used by the first MaSzyna displays (task maszyna 08).

## Decided for the build (the user, 2026-11-28)

1. **The power value:** one per vehicle by default, published by its loco
   script (battery or converter); a display may name another `eng.*`
   value in its `.sd` block.

## Built (2026-11-28, `feature/maszyna-screens`; steps 1 and 2)

The user's go for scripting 08 (2026-11-28, "Ok, proceed."):
1. **The template:** `appdata/<version>/ui/tsre-device.rml` with
   `tsre-device.rcss`. `Ui::Templates` (`UiDeviceStart.cpp`) loads TSRE's
   `tsre-*.rml` into RmlUi's templates before the first display's document,
   and an RmlUi plugin (`OnDocumentLoad`, before a document's first update)
   puts the template's style sheet in front of the document's own, as
   documents use it by `<body template="tsre-device">` without linking it.
   A template file outside TSRE's UI folder naming itself `tsre-...` is
   refused (the file access's messages); TSRE's is kept.
2. **The start** (`Ui::DeviceStart`, on every display document):
   - `<start end="s">` holds `<step at="s">` elements. Each step shows
     until the next step's time, its own `until`, or the start's end.
   - Any element inside with `at` (and `until`) shows within its step's
     time: a console's lines.
   - A `<progress>` fills over its own time or its step's.
   - `<app>` shows from the end; off, nothing shows.
   - The body's class is `tsre-off`, `tsre-starting` or `tsre-ready`, and
     `tsre-blink` half of each second (`.tsre-cursor-mark`).
   - The times are the real device's, played at `#tsre-device`'s
     `timescale`: 0.2, five times as fast, for now.
   - Without `end`, the app shows a second after the last step (reported).
   - Shown and hidden by an inline `display: none`, set only on a change.
     No Lua runs.
3. **Power:**
   - Every document has `device.on`, `device.on_for` and `device.ready`.
   - An Eng display's power is its vehicle's published value: `cabPower`
     (TSRE's and MaSzyna's loco scripts: the cab's low voltage and its
     key), or the one its `.sd` block names (`Power ( converter )`). A
     flag, a number not 0, or text not empty counts as on. A vehicle
     without values, or without the value, counts as on; a named value it
     lacks is reported.
   - `RouteDisplays` follows each cab display's power every frame, seen
     or not. A vehicle first seen powered has been on for a day, so its
     start is long done; one powered while watched starts.
   - A document is drawn when its power changes, at least every 250 ms
     while starting, and not while it stays off.
4. **Presets** (step 2), drawn in CSS, Noto Sans only:
   - `bios` (the POST screen) and `bios-table` (the configuration table).
   - `windows` (a Windows-like start: the maker, five dots, a line) and
     `linux` (a splash: the maker, a progress bar, a line).
   - `cursor`, and the class `tsre-console` for lines.
   - A step's `maker` (text) or `maker-src` (a picture: `[[Vehicle]]`,
     `[[Textures]]`, its `DISPLAYS`) and `text` fill the preset's
     `.tsre-maker` and `.tsre-text`.
   - An unknown preset is reported.
- **Tool:** `--test-suite display-render --test-cases <json>`
  (`DisplayRenderTestSuite.h`). Documents are drawn into PNGs outside the
  game, frame by frame: power, the start's seconds, keys, touches, and
  `eng`/`cab`/`car`/`train` values. Use it to write displays without the
  cab's capture.
- **Checks:** suite displays (54):
  - `Power` read; the power values.
  - The start drawn by its power's time on OpenGL: off black, its steps, a
    line's own time, the app, and the redraw rules.
  - A preset's content, maker, text and progress.
  - The blink.
  - A document's own `tsre-device` template refused.
  - rmlui 43 (TSRE's other documents untouched).
  - The presets drawn by display-render: BIOS, the table, GRUB lines,
    blank, Windows-like, Linux-like, console, cursor, app.
- **Left:** the example display is the Elf's (step 3, in its pack, outside
  the repository); docs and examples in the guide once the format settles
  (scripting 07 step 5). Shutdown steps (a device staying on a moment after
  its power goes) are not built: off is dark at once.
- **Review fixes (2026-11-29, before the merge):** the start's elements are
  held as RmlUi's observers (one the document's Lua takes away or a
  data-for makes again is passed over, not written through); the start
  shows and hides its `<start>`, steps, timed elements and `<app>` by their
  inline `display`, so those take no `data-if` (a child inside them may);
  TSRE's templates are loaded again after the UI runtime stops and starts;
  a document's whole text is read for a `tsre-` template name (up to 4 MB),
  not its first 4 KB.

## Step 3 (2026-11-28): the first MaSzyna displays

The Elf 22WE's TFT and PESA panel on the template, in its pack
(`~/maszyna-displays/elf-22we/pack/.../elf_v1/DISPLAYS`: `tft.rml`,
`tft.lua`, `pesa.rml`; task maszyna 08). What they needed of TSRE:
- **`devicestate`:** a document gets the event on each change of its
  start's state (`off`, `starting`, `ready`; the first draw's too), so an
  app resets itself there without Lua on every redraw. The TFT's page goes
  back to its main page.
- **`eng.speed` and `eng.distance`** for cab displays, from the train in the
  frame, as the HUD's `train.values` have them (m/s either way; m
  travelled in the run).
- **Pictures in a hidden element** (the app while its device starts) no
  longer count as not loaded: they upload only when drawn, so a dark or
  starting display was drawn every 250 ms. Only the pictures a draw uses
  count now (`Display::draw`).
- **display-render:** pictures uploaded for OpenGL whatever the profile's
  backend (a QRhi profile's never reached the OpenGL drawer); `train.cars`
  as a count.
- **Live** (`~/maszyna-displays/elf-22we/captures/elf-start.json`, the Elf
  in PSK_2026 on PRUDNIK):
  - Both displays show their apps at once: the train was powered when
    first seen.
  - The PESA panel shows the run's clock and date; the TFT turns from its
    main page to the confirmed page by the confirm key.
  - A power cycle could not be made from the capture. Its commands reach
    the cab's own car only: the Elf's pantographs are on other cars, and
    its converter starts by itself and keeps the cab's 110 V while there
    is line voltage (`cabPower` stays on, as MaSzyna's battery-or-converter
    rule has it).
  - The start's sequence is checked by the displays suite and
    display-render instead.

## The Ente terminal's additions (2026-11-28)

The Elf's Ente terminal (`rozklad_ente.rml`, task maszyna 08) needed:
- **`device.time`:** the device's own seconds since power on (`on_for` at
  the template's timescale). An app's own timings after the start, like
  the Ente's 10 s timetable search, play at the start's pace.
- **`countdown(clock)`:** a time left as `H:MM:SS` (the departure
  countdown), in the documents' functions and the guide.
- **`eng.latitude`, `eng.longitude`:** the car's place by the route's
  projection (its front's track pose, the editor's tile convention), for
  the terminal's GPS box. PRUDNIK gives 50.3 N, 17.6 E.
- **display-render:** a train's stops, booked times, delay and car numbers
  in the JSON; a display's `params` (the Impuls's variant).

## The hidden game (2026-12-01)

The user asked for an easter egg that tests a cab screen's touch in
practice, with small cells: a mines game in every display on the template.
It is left out of the guides on purpose.
- **Opening it:** a tap on the screen while the device starts, or five
  taps in the screen's top-left corner (15 % of its width and height, at
  least 24 px) within 2 s of each other once it runs. Only the fifth tap
  is held back from the app.
- **The game:** `Miny`, over the device's screen (`#tsre-device`, so
  the Impuls monitor's game fits the monitor). A title bar with its
  close button, a row with the mines left, New, Dig / Flag (a touch has
  no right button), the sizes S 9 x 9 (10 mines), M 16 x 16 (40) and
  L 30 x 16 (99; turned upright on a screen taller than wide), and the
  seconds. The field is as large as fits: L on the Impuls monitor has
  cells of 18 px. A press darkens the cell under the finger until its
  release, so a miss is visible. The first tap never hits a mine. A tap
  on an opened number with as many flags around it opens the rest
  around it. The size and mode are kept until the document reloads.
- **Closing it:** its close button, or the power going off (hidden while
  off at once). The app was running under it all along.
- **How it is built:** TSRE's files only, no C++. `tsre-device.rml`
  links `tsre-device.lua`, which RmlUi runs once: in the document TSRE
  links the templates with as it loads them. A document using the
  template through its body gets only the template's markup and (from
  TSRE) its style sheet. `#tsre-device`'s `onmousedown` calls
  `tsreDeviceTouch`, and the game's own elements call `tsreDeviceGame`.
  Each display's game is kept under an id on its body
  (`tsre-game`), and its looks are in `tsre-device.rcss`
  (`.tsre-game-*`). The look is TSRE's own: no Windows chrome.
- **Checks:** the displays suite (a tap on a starting device opens it,
  a cell tap opens cells, the close button, four corner taps not, five
  yes, the power off). display-render frames (a test device, a lost
  game, the Impuls monitor and the Aksel) with their JSON are in the
  work folder's `shared/game/` (task maszyna 08's, outside the
  repository).
