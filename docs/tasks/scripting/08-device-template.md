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
