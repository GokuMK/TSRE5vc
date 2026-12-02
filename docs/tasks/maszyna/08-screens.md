# Task maszyna 08: MaSzyna screens (review, decisions, task split)

## Objective

MaSzyna vehicles get TSRE's own displays (RML, RCSS and Lua, scripting 02)
in place of their Python screens: the cab's (`pyscreen:`) and the
destination signs outside (`pydestinationsign:`). No Python in TSRE, and
nothing of MaSzyna's changed, so MaSzyna keeps its own screens.

The displays are **new work**. Each device's functions and design are
reviewed into a specification, and TSRE's display is written from that
specification. Our documents should be much shorter than the Python:
HTML and CSS lay out, where the Python draws every pixel. The displays are
made per vehicle, in the vehicle's `DISPLAYS` folder, and shared as packs
that users download and install, as the MaSzyna `.sd` sets are. They are
not in TSRE's repository.

Review: [MaSzyna's Python screens](reports/python-screens.md).

## The question (the user, 2026-11-27)

The preferred way is converting them to RmlUi and TSRE's format:
1. Can it be done at run time?
2. If not, can a converter script do it, as for the seats: read the
   Python screens, write `.sd` entries and `DISPLAYS` folders for the
   MaSzyna vehicles (MaSzyna ignores those files)?
3. Or is it complex enough that converting by hand is needed?

The less preferred way is supporting the Python screens directly. Its big
downside is maintaining another API and format. Would it force TSRE to
ship a full Python?

## The study's answers (2026-11-27)

1. **Converting at run time: no.** A screen is a program, not a layout: a
   Python 2 class over Pillow that draws at pixel positions, keeps memory
   between refreshes, rolls random faults, reads the real date and files,
   and in places computes physics. Converting it while TSRE runs would
   need a Python-to-Lua compiler with Python's semantics and Pillow made
   again. **Binding at run time: yes.** TSRE already reads `pyscreen:`
   (`MaszynaCab::Screen`), so a screen can be matched to a TSRE display
   while TSRE runs.
2. **A converter: no.**
   - Screens are declared exactly in the `.mmd`, so there is nothing to
     find. The seats tool exists because seats must be found and checked
     on plans by a person.
   - A screen belongs to a vehicle, not a model: 13 of the 228 cab models
     with screens carry different screens in different vehicles, and the
     parameters differ by vehicle too.
   - The documents can't be generated, for the reason in answer 1.
3. **By hand, by family.** The timetable book (96 `.mmd`), the logbook (68)
   and the Koliber radios (126) give at least one screen to 208 of the 227
   cabs. The 21 vehicle TFTs (22,541 lines) are the long tail.
4. **Python directly: a full CPython with Pillow.** The pack's scripts are
   Python 2 while MaSzyna's source runs 3.14; there is no sandbox; the
   screens expect MaSzyna's ~1,000-key dictionary; it is a second display
   path. MaSzyna's new Lua screens (2026-11-10) are a raster API of their
   own that nothing in the pack uses yet. Not now.

## Decisions (the user, 2026-11-27)

1. **Displays are made per vehicle, as new work, not ports.** No appdata.
   The review gives each device's functions and design; TSRE's display is
   written from that. Displays are shared as packs, downloaded and
   installed by users like the MaSzyna `.sd` sets, not in TSRE's
   repository. Shared display scripts in appdata may come later, as a
   future step. The simulator's licence is
   <https://eu07.pl/docs/inne/readme_pliki/licencja.html>; the code's is
   in its repository (MPL 2.0).
2. **Fonts:** the fonts RmlUi has now (Noto Sans, regular and bold). More
   fonts in TSRE are an open item of the RmlUi task, and the library can
   grow there.
3. **No `scripts/`.** TSRE's displays follow TSRE's `DISPLAYS` folder rules.
   The user reviewed `scripts/`: its pictures are either not for locos (the
   station boards in `scripts/tablice/`) or can be remade in plain CSS.
4. **The timetable book's columns** (km, line speed, track) are worked out
   from the timetable and the TDB, until custom data is provided.
5. **LED signs:** pixel fonts and an overlay texture (decided in another
   task).
6. **Split into tasks.** First, review the locos and choose one or two as
   good candidates for research and a first development try.

Also from the user, 2026-11-27: MaSzyna's current game root is downloaded
to `/work/b/ORTS/MaSzyna26` (a raw extract, not reviewed yet; TSRE needs
some file names' case fixed there). The native MaSzyna build was tested
and runs well on this machine.

### The user's second reply (2026-11-27)

- **EMUs drive.** TSRE has internal workarounds that let MaSzyna's EMUs
  run, and they seem to drive well; what is missing is a review comparing
  their driving with MaSzyna's. (The first version of this document said
  they waited for control cars: wrong.)
- **Start with a modern unit** such as the Impuls or the Elf. It covers
  more features and lets the display specification be settled early. A
  simple first loco gives a fast first result, but a complex display may
  later turn out to have other expectations.
- **First, review whether they run in MaSzyna**, with screenshots of the
  displays and button clicks.
- **A work folder of its own**, as the humans task has, for the per-loco
  reviews and files: `~/maszyna-displays` (outside the repository, one
  folder per vehicle; the tools later moved to `extra/maszyna-screens/`).

### The user's third reply (2026-11-27)

- **Both bindings** of design 2 are supported: the `.mmd`'s `pyscreen:`
  line and an `.sd` block.
- **Touch for a screen's own buttons.** The Impuls TFT's page buttons are
  cab controls lying on the screen in MaSzyna (`universal4`-`9`, `0`); TSRE
  uses touch instead: a click on a display reaches its document, whose own
  buttons handle it. Touch is not built yet (task 02 left "a click on a
  display" for later): the cab picker's hit on the screen part, its UV,
  the document's coordinates, RmlUi's mouse events. MaSzyna's control
  parts lying on a screen with a TSRE display are then passed over by the
  picker. The user (fourth reply): touch is a core feature and is built
  in this work, continuing the RmlUi (scripting) task group.
- **A shared PC template.** The devices simulate a PC starting (real ones
  often run Windows; the Impuls TFT shows Linux): a shared RML template for
  the start, each display then its own app. In MaSzyna it is a timeline in
  each script: the Impuls TFT counts the seconds since power-on (from
  `state['seconds']`) and shows BIOS pictures at 0 and 2 s, GRUB lines at
  3-4 s, the kernel at 6-8 s, Tux at 8 s, a splash with a progress bar from
  9 s, console lines at 14 s, a cursor at 17 s, the app at 21 s. The
  template takes such a list of timed steps (pictures, lines of text,
  progress bars, blanks) and the time since power-on.
- **A harness for the Python screens outside the game** (the user's
  question): practical, see "A harness for the originals" below. Game runs
  are then for recording real states and checking TSRE against MaSzyna.

## Design (after the decisions)

### 1. Cab displays and touch (generic)

Task scripting 07 (`../scripting/07-cab-displays.md`): displays on the
ridden cab's model (S and `.e3d`), `Input ( Eng )` with the loco script's
`display` table, `E3dShape` texture overrides, and touch (a click on a
display goes to its document, whose own buttons replace MaSzyna's controls
lying on the screen).

### 2. Which display goes where

A vehicle's display replaces the texture of a part of its cab model (or,
for a sign, its outside model's replaceable skin 4). Two ways can say
which part shows which document (question 2):
- **The `.mmd`'s `pyscreen:` line, read at run time.** Its target submodel
  gives the texture, its `updatetime` the refresh, its `parameters` reach
  the document as `params.*`. The document is the vehicle's
  `DISPLAYS/<script>.rml`, named after the screen's script. A pack is then
  only the `DISPLAYS` folder, and the vehicles sharing a cab model with
  different screens each keep their own.
- **An `ESD_TSREDisplay` block in the cab model's `.sd`** (beside the
  `.e3d`, shapes 18), TSRE's syntax as for S shapes, for a part MaSzyna
  has no screen on. It wins over a `pyscreen:` on the same texture. It
  holds for every vehicle with that model.

A screen with no TSRE display keeps its part's own texture; where its
vehicle has a `DISPLAYS` folder, it is logged once (2026-11-29).

### 3. Data

- **What TSRE has keeps TSRE's names:** the clock and date,
  `train.number`, `.name`, `.category`, `.origin`, `.destination`,
  `.stops` (names, times), `train.state` (at a stop), `car.number`.
- **The timetable book's other columns** are worked out from the
  timetable and the TDB until custom data exists: each stop's km along
  the train's path, the line speed there, the track.
- **What only MaSzyna's vehicles have** comes from their scripts as
  `eng.*` (battery, converter, radio, its channel and volume, the main
  switch, motor current, line voltage ...). Each display's specification
  lists the values it needs, and its vehicle's script publishes them.
  The names are chosen in the research, not taken from MaSzyna's
  1,000-key dictionary.
- **Night colours** (the screens switch at a light level of 0.35) come
  from TSRE's sun and sky.

### 4. Destination signs

- `pydestinationsign:` becomes a Train display (`Input ( Car )`) on the
  car's outside model, its texture that of replaceable skin 4.
- Data: the train's number, name, category, origin, destination and
  stops.
- The LED look: pixel fonts and an overlay texture (decision 5). The
  pixel fonts wait for more fonts in TSRE (decision 2).

### 5. Fonts and pictures

- Text in Noto Sans (decision 2).
- Pictures: drawn in CSS where they can be. A display's own pictures live
  in its `DISPLAYS` folder; MaSzyna's pictures in `TEXTURES`
  (`[[Textures]]`) and in the vehicle's folder (`[[Vehicle]]`) may be used
  (the user, 2026-11-28). All read through TexLib.
- Nothing from MaSzyna's `scripts/` (decision 3).

### 6. The originals as reference

Native MaSzyna runs MaSzyna26 here, headless, with its screens
(2026-11-27; details in `extra/maszyna-screens/README.md`):
- `extra/maszyna-screens/maszyna.sh` starts the build
  `../maszyna/cmake-build-review` (Release, Python 3.14) on its own Xvfb
  display with the sound off, and sends keys, clicks and screenshots.
- **Pillow** comes from the build's own environment
  (`cmake-build-review/pyenv`, given as `PYTHONPATH`); the system's Python
  has none, and without it no Python screen draws.
- **36 of the pack's 145 Python files fail under Python 3**, MaSzyna's own
  current build included: `from sys import maxint` (Koliber and its
  variants, ETCS, Macrosystem, Pyrylandia, Traxx ...), tabs mixed with
  spaces (the Impuls TFT), Python 2 `print` (six LED signs). The run gives
  eu07 Python 3 copies of the ones it needs (`py3fix.py`: tabs as
  Python 2 read them, `maxint` as `maxsize`); the content is not touched.
- **Each screen in its own window** at its texture's size
  (`python.displaywindows` with a `python.viewport` line per screen),
  photographed one window at a time.
- **Keys work** (Shift+Q hands the train to MaSzyna's AI driver, which
  powers it up; digits toggle `universal0`-`9`). **Mouse clicks on cab
  controls don't register yet** under Xvfb.
- Slow on this machine's software rendering: about 30 s to the first
  frame, then seconds per frame.

### A harness for the originals

The screens are separate from MaSzyna's C++ except for four things, all of
which a small Python program can provide:
- **The protocol:** MaSzyna runs `abstractscreenrenderer.py` and the
  script into one namespace, builds the class named after the file with
  the script's folder (`lookup_path`), switches it to RGBA, then calls
  `render(state)` (bytes), `get_width`/`get_height` and `getCommands()`
  (`PyInt.cpp`, `fetch_renderer`, `render_task::run`).
- **The state:** one dictionary a refresh. The harness gives a dictionary
  that answers a key it lacks with a default and logs every key read: per
  script and page, the list of the data it needs (the specification's
  data list). States come from hand-written scenarios (timelines: power
  on, speeds, doors), from MaSzyna runs (a small eu07 patch logging
  `GetTrainState` a refresh, as `extra/sound-compare` logs sounds), and
  later from TSRE: the same input then drives the original and TSRE's
  display, side by side.
- **Files:** the MaSzyna root as the working folder (`./textures`,
  `./fonts`, `./dynamic`, `from scripts import ...`), read only; the few
  writes (three Koliber variants keep an odometer in `scripts/kilometry/`,
  the logbook saves itself) go to a scratch folder.
- **Python 3 with Pillow:** the build's `pyenv`, MaSzyna's own base class
  (its Pillow 10 shims), the Python 3 fixes of `py3fix.py`.

Deterministic: random numbers seeded, the real date fixed, time stepped by
the scenario. Touches and the `universal` controls are inputs; the commands
a script sends are logged. A frame costs milliseconds instead of the game's
30 s load and seconds per frame. In `extra/maszyna-screens/`.

### Cost

An Elf cab has up to 7 screens. One redraw took 1-2.5 ms of CPU on QRhi
(Steam Deck, 2026-11-03), on the thread that renders. At a second between
redraws that is 1-2 % of it; at MaSzyna's 200 ms default for every
screen, 4-9 %. Documents keep their own RefreshRate, and RmlUi on its own
thread (the user's important future task, 2026-11-02) becomes relevant
with these cabs.

## Candidates (review, 2026-11-27)

The drivable vehicles with screens, from MaSzyna26 (lines of Python and
keys read in brackets; `.mmd` counts include liveries and variants).

| Vehicle | `.mmd` | TSRE's model | Screens |
|---|---|---|---|
| **Impuls** (`impuls_v1`) | 29 | induction EMU | the main TFT `en63_renderer` (4,762, 133), ETCS, Koliber, the logbook, the mirror cameras' monitor, electronic timetables (Aksel, Ente, Macrosystem), a fire panel: 10,717 lines, 185 keys over its variants |
| **Elf** (`elf_v1`) | 22 | induction EMU | seven TFT renderers (`en76*`, `en96`, `en62`, `skm`, `web`: 744 to 1,487 lines, 73 to 131 keys each), Koliber, the logbook, SRG radios, electronic timetables: 15,775 lines, 230 keys |
| EN57AL/KM/AKL | 10, 8, 3 | induction EMUs | `screen_en57al` (2,129, 155) and similar, Aksel, tablets |
| EP07P (`4e_v1/ep07p.mmd`) | 1 | series-motor electric | Koliber Hasler, R&G STI-4, the timetable book with its backlight |
| ET22-2000 (`et22-2000_v2/201em.mmd`) | 1 | series-motor electric | one TFT with needles (299, 14) |
| ET22 (`et22_v3`) | 14 | series-motor electric | the timetable book ×13, Tramex Koliber ×1 |
| EP09 (`ep09_v1`) | 18 | series-motor electric | Koliber Hasler, Ente EP09, the timetable book, an Ente terminal, VO67, ETCS |
| ST44 (`st44_v2`) | 2 | diesel-electric | the logbook, Pyrylandia, Koliber, Hasler Teloc |
| 218M / SA134 (`21xm_v1`, `sa134_v1`) | 6 + 9 | diesel (`maszyna.diesel`) | 218M TFT (301, 42), ATM, Koliber, Pixel XC4 |

**Chosen direction (the user): a modern unit first, the Impuls or the
Elf.** The Impuls 31WE was run first (below); the Elf follows the same way.

### The Impuls 31WE in MaSzyna (2026-11-27)

`baltyk_skm1.scn`, vehicle `ED78-019A`; review and captures in
`~/maszyna-displays/impuls-31we/`. Six screens: ETCS (`ekran1`), the main
TFT (`ekran_prawy`), the Aksel timetable terminal (`ekran_lewy`), Koliber
(`ekran_wlaczony`), the logbook (`okladka`), the mirror cameras' monitor
(`ekran_lusterka`). Found:
- **A screen is a texture atlas:** a script paints regions of the whole
  texture and the model's UVs pick them (the mirrors' camera grid and
  boot logo in one texture). This fits the displays' rule: the whole
  texture is the canvas.
- **The TFT's buttons are cab controls** in MaSzyna (`universal4`-`9`, `0`:
  train status, faults, devices, brakes, the simplified brake test,
  cruise control, headlights), parts lying on the screen. TSRE uses touch
  instead (scripting 07).
- **The devices boot** after power-up: the TFT and the Aksel terminal like
  PCs (BIOS, GRUB, the kernel, a splash with a progress bar).
- Captured so far: the boots, the logbook, the mirrors, the radio's blank
  panel. Not yet: the TFT's pages, ETCS running, the radio on, the
  timetable.

## Tasks (the split)

- **Maszyna 08 (this): review.** The families and candidates above; the
  Impuls run in MaSzyna (feasibility: yes, with the limits of design 6);
  the harness (`extra/maszyna-screens/`); the Impuls's and the Elf's
  screens reviewed in `~/maszyna-displays/<vehicle>/review.md`.
- **Then their specification:** per device, what it shows in each state
  (off, starting, working, night, faults), its fields and their data, its
  pages and touch buttons, the layout in words (pictures stay in the work
  folder), and what TSRE has for each value.
- **Scripting 07, cab displays and touch;** **scripting 08, the device
  template** (generic, for ENG cabs too).
- **The first displays:** written from the specifications, the binding of
  design 2, the scripts' `eng.*` values, the pack.
- **Later, each its own task:** more vehicles; the LED signs (after pixel
  fonts); ETCS (shared with ENG cabs); a review comparing MaSzyna's EMUs'
  driving in TSRE with MaSzyna's; the logbook (a journal across runs, its
  drivers, handwriting fonts).

## Mirror and camera monitors (the user, 2026-11-28)

MaSzyna's mirror monitors are fakes: the Impuls's (`newag_lusterka`) is
composed of still photographs per unit number and backgrounds chosen by
season, tracks and platform; the Elf's camera box shows icons only. MaSzyna
renders no camera into a texture (its "mirror" is a camera jump to the
mirror's place). The user: **skip the fake mirrors**; TSRE goes the real
render route (a view rendered into a texture), a later task: task scripting
11 (2026-11-30, cameras and mirrors as view surfaces: `ESD_TSRECamera`,
`ESD_TSREMirror`, `View` displays, `view:` pictures; placeholders until
renderer task 53 draws the views). The Impuls's and the Elf's monitors as
documents with `view:` pictures are its content step.

## Makers' names and logos (the user, 2026-11-28)

MaSzyna's screens show makers' names and logos (MEDCOM, PESA, Ente, NEWAG,
Deuta, Windows) as pictures pasted on the canvas (PNG, DDS), never drawn;
only text lines (GRUB, the kernel, the console) and simple shapes (a
progress bar) are drawn.
- **The pictures may be used where TSRE reads them anyway:** MaSzyna's
  `textures/` is TSRE's game-root `TEXTURES` (`[[Textures]]`: e.g.
  `[[Textures]]/tabor/python/ente_boot.png`), and the vehicle's own folder
  (the `.mmd`'s, `[[Vehicle]]`: e.g. `impuls_v1/screen/bootowanie_medcom_1-5.png`,
  `elf_v1/ekran/bootowanie.png`). TEXTURES and SOUNDS are the global
  folders TSRE supports. MaSzyna's `scripts/` is not one (decision 3).
- **Without a picture**, the maker's name as text in the display's own
  style (no logo artwork), or a generic name.
- **The template** (scripting 08) takes the name as text and, if an author
  gives one, a picture.

The user, on the mirrors: skipping them also saves depending on MaSzyna's
assets (their photographs per unit).

## The displays' rules (the user, 2026-11-28, on the Impuls TFT's specification)

- **Touch is the display's**, all of it in the document: every touch goes
  to the document and its own buttons handle it; page changes stay in the
  document; a button acting on the train makes the document's Lua send a
  command to the loco script (the form the cab's controls already use: a
  label and an action, e.g. `{"speedbutton3", "press"}`). MaSzyna's touch
  zone parts are not used.
- **Faults:** only those the simulation really has, at least for now; not
  the random faults MaSzyna's scripts make up.
- **Values a MaSzyna script models itself** (a motor temperature, air-spring
  pressures, an odometer): the loco script gives them (`eng.*`).
- **Variants:** all of a device's variants when they differ little (the
  Impuls TFT's seven operator variants and dark theme: yes).
- **Tabs MaSzyna only draws:** pages later, after a small research of what
  the real devices show.

## The specs' questions (the user, 2026-11-28, on the Elf)

- **Several devices in one texture** (the Elf's `ekrany`: the TFT, the PESA
  panel, the camera box): one display per device, each a square (task
  scripting 02: a quad TSRE makes, placed by `Position`, `Size` and
  `Rotation` on a matrix) in the cab model's `.sd`, lying over its device's
  area of the screen part; each its own document at its device's
  resolution (640×480, 800×600). It also exercises the `.sd` binding on a
  MaSzyna (`.e3d`) cab. One document drawing all three: not modular. The
  camera box's square waits for the real camera views (above): two squares
  now. The screen part keeps its own texture under them; its `pyscreen:`
  gets no document of its own.
- **The logbook:** not in the first version; its part keeps its own
  texture. The journal across runs, its drivers and handwriting fonts are
  decided later, in a task of their own.
- **Frame keys** (the user's second answer): lines of their own in the
  cab model's `.sd` name the cab's controls by the model's part, the
  control's label as an optional check (`ESD_TSREControlAlias ( name part
  [control] )`, scripting 07 design 4, with the counts over the game root
  that chose the part), not the display's block, so the names serve other
  controls too (the windows and doors guessed today); a display takes the
  keys named for it.
  A document may also read a control by its own label (`universal1`):
  fine for a display made for one vehicle, not for shared ones.
- **The Ente's passenger-information page:** live, from TSRE's data, not
  MaSzyna's static picture (`~/maszyna-displays/elf-22we/spec-ente.md`
  section 7).
- **Starts and shutdowns:** short in the development and test stages
  (scripting 08: the real times kept in the steps, played at a scale).

## Where the work lives (the user, 2026-11-27)

Decided after two proposals (a top-level `displays/` task folder would be
confused with the station and train displays in `scripting/`):
- **The generic parts continue the scripting (RmlUi) group**, beside
  `02-displays.md` and `03-car-data.md`: `scripting/07-cab-displays.md`
  (displays on the ridden 3D cab for S and `.e3d` cabs, `Input ( Eng )`,
  touch, `E3dShape` texture overrides) and
  `scripting/08-device-template.md` (the shared PC start template and the
  app frame). The scripting roadmap's Later item "Cab displays" becomes
  task 07.
- **What is MaSzyna's stays in `maszyna/`:** this document (the bindings,
  the packs) and its report, `reports/python-screens.md`.
- **`extra/maszyna-screens/`** for the tools, as `extra/sound-compare/`
  runs MaSzyna: the harness, `maszyna.sh`, `py3fix.py`, the state-log
  patch, the scenarios.
- **`~/maszyna-displays/<vehicle>/`**, outside the repository, for each
  loco's review (`review.md`), its pictures, recorded states and the pack
  being made. The Impuls 31WE's is `~/maszyna-displays/impuls-31we/`.

## The shared PC template (the user, 2026-11-27)

Task scripting 08 (`../scripting/08-device-template.md`): a template in
TSRE's appdata for a device starting (BIOS, boot loader, the system's
messages, a splash), each display then its own app. No new root: TSRE
loads its templates when the UI starts and documents use them by name
(RmlUi's template cache is global); Lua modules in TSRE's UI folder are
already reachable with `require` (`UiRuntime.cpp:278`). The 2026-11-03
rule stands: no root of TSRE's UI folder for content's paths.

## Status

2026-11-28, the user's go for: the layout applied (scripting 07 and 08,
the roadmaps), the tools in `extra/maszyna-screens/`, the harness, then
the Impuls's review from it and the Elf's.

- Done on `feature/maszyna-screens`: `extra/maszyna-screens/` (`screens.py`
  the harness, `state.py`, `py3fix.py`, `contact.py`, `maszyna.sh`,
  scenarios for the Impuls 31WE and the Elf 22WE). The harness draws
  shapes as Pillow 4 did: the Elf's TFT froze in Pillow 9+ (MaSzyna's own
  build too) whenever its traction bar was negative.
- Reviews: `~/maszyna-displays/impuls-31we/review.md` (six screens: the
  driver's TFT and its pages, ETCS, Aksel, Koliber, the logbook, the mirror
  monitor) and `~/maszyna-displays/elf-22we/review.md` (the TFT, a speed and
  recorder panel and a camera monitor in one texture, Ente, Koliber, the
  logbook; against the Impuls). Starts seen: BIOS, GRUB and Linux with a
  splash (Impuls TFT), Windows Embedded (Elf TFT), a Linux console log, a
  maker's logo.
- The Impuls TFT's specification: `~/maszyna-displays/impuls-31we/spec-tft.md`
  (2026-11-28): every reachable page from the script's full reading and
  the harness (scenarios `impuls-31we-pages`, `impuls-31we-dark`), the
  start, touch (`zones.py` maps MaSzyna's touch zones on a screen), the
  messages, the train diagram, the parameters, MaSzyna's faults not to
  copy, the 153 keys and where TSRE has them.
- The Impuls's other devices (2026-11-28): `spec-aksel.md` (the timetable
  terminal: the driver's timetable table, the departure countdown),
  `spec-koliber.md` (the radio), `spec-logbook.md` (a journal kept per
  vehicle across sessions, each session's entry handwritten by a made-up
  driver: questions on keeping data between runs), `spec-etcs.md`
  (reference). The harness gives the scripts' user-data folder its own
  place (the logbook wrote to the user's `~/.local/share/MaSzyna` before;
  removed).
- The Elf 22WE (2026-11-28): `~/maszyna-displays/elf-22we/spec-ekrany.md`
  (the TFT with frame keys, the PESA speed and recorder panel, the camera
  box: three devices in one texture), `spec-ente.md` (the Ente terminal: a
  start, a search, the timetable, a passenger-information page, a shutdown
  and a login console), notes of both scripts' full reading, a two-unit
  scenario (`elf-22we-pages`). Against the Impuls in its `review.md`.
- The research for the Impuls TFT's drawn-only tabs (2026-11-28,
  `~/maszyna-displays/impuls-31we/research-tabs.md`): no public description
  of those pages found; nearest evidence per tab (MEDCOM's EN57AKM terminal,
  its converter and charger datasheets, a Polish tender's monitor
  requirements) and marked assumptions. The terminal is probably by MEDCOM
  (the train's control system) on a DEUTA MFT (640×480, Linux; inferred
  from MaSzyna's boot menu). Sources an agent could not read (the MaSzyna
  forum's 31WE thread, cab videos) are listed there.
- The user's answers of 2026-11-28 (above, "The specs' questions"): the
  Elf's three devices as squares in the cab's `.sd`; the logbook later;
  frame keys named by part in the cab's `.sd` (`ESD_TSREControlAlias`);
  the Ente's
  passenger-information page live; starts short while in development.
- The specs' questions are answered. The user's go for the build
  (2026-11-28, "Ok, proceed."): scripting 07 steps 1-4 built
  (`../scripting/07-cab-displays.md`, Built): the cab's displays, squares
  on `.e3d` cabs, `Input ( Eng )`, touch on squares, `ESD_TSREControlAlias`
  frame keys. Tried live on the Elf 22WE with test documents
  (`~/maszyna-displays/elf-22we/pack`: the cab's `.sd` with the TFT and
  PESA squares from `extra/maszyna-screens/squares.py`, the TFT's frame
  keys named): drawn in their bezels, touched, keys reaching the TFT's
  document. Then scripting 08 steps 1-2 (`../scripting/08-device-template.md`,
  Built): the `tsre-device` template, the start's steps by the device's
  power (`cabPower`, or the display's `Power`), five presets drawn in CSS,
  the display-render tool (documents to PNGs outside the game). Then the
  Elf's first displays, the TFT and the PESA panel, on the template, in its
  pack (`~/maszyna-displays/elf-22we/pack`, `tft.rml`, `tft.lua`,
  `pesa.rml`):
  - **PESA:** its Linux console log, then the vehicle's `tacho.png` with a
    CSS needle, the speed, the clock, the date, and the run's distance (the
    odometer, `eng.odometer`, since 2026-11-29: below).
  - **TFT:** a Windows-like start (the template's preset, maker PESA),
    then the pages over the vehicle's page pictures, turned by the frame
    keys as MaSzyna turns them. Every page has the four bars (demand,
    force, HV current, line voltage), the indicators TSRE has values for
    (main switch, doors, sanding, converter, direction) and cruise
    control. The train strip shows units by four cars; the car views show
    car numbers and doors.
  - **Not shown yet, TSRE has no value:** the door lock, compartment
    lights, wheel slip. Shown since (below): the brake setting P/R
    (`eng.brakeDelay`), other cars' and units' states
    (`train.cars[i].eng`), the light dots (`lamps1`, `lamps2`), the
    odometer (`eng.odometer`). Vmax stays fixed in `tacho.png`: TSRE
    reads the vehicle's (`VehicleDefinition::maxSpeedMps`, the `.fiz`'s
    `Vmax`), documents don't get it yet.
  - Checked by display-render sequences (`~/maszyna-displays/elf-22we/render`).
  - The TFT starts on the vehicle's own `bootowanie.png` (the user,
    2026-11-28: "if it is available there, why not").
- **The Ente terminal** (`rozklad_ente.rml`, `rozklad_ente.lua`), bound by
  its `.mmd` line through TSRE's new `pyscreen:` binding (scripting 07),
  so the pack is only its `DISPLAYS` folder for every `elf_v1` vehicle
  with that screen:
  - its 96 s start (black, grey, MaSzyna's console log in its colours,
    white flashes, the Ente logo with its version line), then 10 s
    searching for the timetable;
  - the timetable page over MaSzyna's `podklad_ente.png`: the cab, the
    train's number, the stop it stands at or runs to, the countdown to its
    departure, TSRE's real delay, and the stops left with the current one
    marked;
  - the system state, live and drawn in CSS: lamps from the device's
    power (PA and DVR grey), Wylogowany, GPS speed and position, the
    units' numbers, an empty message box (only real faults);
  - the route page;
  - touch: Zamknij to the system state, the bottom bar's Trasa and
    Rozkład. Live in the cab, a press on Zamknij turned the page.
  - Not shown: the shutdown and login console (MaSzyna's cab activation
    isn't modelled; MSTS/OR locos have Open Rails' master key,
    `eng.masterKey`, folded into `eng.cabPower`); MaSzyna's made-up line
    numbers, running times and faults; the km and line speed columns
    (TSRE has the TDB's mileposts and the simulation's speed limits,
    `SimulationInput::limits`, `allowedSpeedOf`; documents don't get them
    yet); the track column (no value).
- **The Impuls 31WE's driver's TFT** (`impuls_v1/DISPLAYS/en63_renderer.rml`
  with its `.lua`, in `~/maszyna-displays/impuls-31we/pack`), bound by the
  `.mmd`'s line on `ekran_prawy` for all 29 Impuls `.mmd` with that screen,
  the variant from `params.zakladki`:
  - its 21 s start on the vehicle's own pictures (`bootowanie_medcom_1-5`:
    BIOS, the configuration table, GRUB, the boot menu, the kernel, Tux,
    the MEDCOM splash with its progress bar, the init log, the cursor);
  - the status page over `terminal.png`: clock, date, the speedometer's
    needle and figures, the cruise mark and icon, direction, Mz, Ut and
    Σ Idc bars, the current, the run's distance, the unit's diagram by its
    cars, the status block (Kabina aktywna, Załączanie WS, Gotowy do
    jazdy), the three newest messages;
  - the tab bars: the main one by variant (all seven, the messages' count
    where the variant shows it), the devices' on the device pages; by
    touch: status, messages, inverters, cruise control; brakes and
    headlights from the device bar;
  - the cruise keypad: its keys send the loco script `speedbutton0`-`8`,
    `speedinc_bt`, `speeddec_bt` (`train.command`);
  - the messages from the train's real state, with the time each came
    (D09 emergency, line voltage out of range, the controller in drive
    with the main switch open, doors open, sanding);
  - the headlights page from `lamps1` and `lamps2`;
  - the inverters and brakes pages: their backgrounds, title and speed
    only.
  - Not yet: the dark theme (`ciemne_pixy`), per inverter and per car
    values, the brake squares and the simplified brake test, motor
    temperature, other units, the diagram's marks (car letters, main
    switches, pantographs, wheels, doors).
  - Live in the Impuls's cab (`~/maszyna-displays/impuls-31we/captures`):
    the status page; a press on the Komunikaty tab, through MaSzyna's
    touch-zone part lying on the screen, opened the messages.
- **More values for the screens** (the user, 2026-11-28: "ok, go ahead"):
  - A cab display reads each of its train's cars' values:
    `train.cars[i].eng.<name>`, as `eng` has its own car's.
  - The MaSzyna brake publishes its setting: `brakeDelay`, MaSzyna's
    flags G 1, P 2, R 4, Mg 8.
  - Every car of a driven train has `epBrake`, the EP wire's demand (-1
    without an EP cab).
  - Already there, and now used: each car's `brakePipe`, `brakeCylinder`,
    `auxiliaryReservoir` and `airBrakeForce` (Pa, N); the lamp values
    `lamps1` and `lamps2`. A documents' function `bit(mask)` tests their
    bits.
  - With them:
    - the Impuls's brake squares, wheels braked standing, main switches;
    - its inverters page (each motor car's values: TSRE models no
      inverters one by one);
    - its brakes page (each car's pipe, cylinder, auxiliary reservoir,
      setting, force);
    - the simplified brake test (its five steps on the last car, 30 s
      each; started standing, released, without cruise control: TSRE
      has no spring brakes);
    - the Elf's unit marks from cars A and D, its car view's per-car
      marks, the P/R setting, the lights' dots.
  - Still none: spring brakes, the door lock, wheel slip.
- **The inverters** (2026-11-29, task 03's note, built): MaSzyna's
  inverters in `maszyna.eimc`, numbered along the unit from the driven
  cab's end through a new `inputs.place` (each vehicle's place in the
  cab's control group). The Impuls TFT's inverters page has a panel per
  inverter (FT1-FT4 for a 31WE: state, permission, its share of its car's
  current and force), and its FT n włącz / wyłącz buttons switch them
  (`inverterenableN_bt`, `inverterdisableN_bt`). Its three-phase icon
  follows them. The Elf's TFT marks an inverter off (`odl_s_1`,
  `odl_s_2`) and both off (`przetwornica`). The Elf's cab switches
  (`invertertoggle1_bt`, `invertertoggle2_bt`) turn its car's inverters,
  checked live (task 03).
- **An odometer** (the user, 2026-11-29: "set default 100k km at start and
  then increase by distance traveled"): each driven car's `odometer` value,
  in metres, 100 000 km plus the train's distance this run
  (`SimulationCore::OdometerStart`, beside its `brakePipe`). Nothing is kept
  between runs. The Elf's PESA panel and the Impuls TFT show it. (A first
  version added it on the displays' side; moved to the vehicles' values,
  where modelled values belong, the same day.)
- **The motors' temperature** (the user asked whether MaSzyna's formula
  makes sense):
  - MaSzyna's Impuls TFT script makes it up on the screen: a random start
    of 20-35 °C, then `T += ((10 − T + Tout)·0.000236 + 2.5·I²·9.17e‑7)·dt
    − 1.94e‑5·Tout·dt` (I the unit's largest motor current). It settles at
    10 + 0.92·Tout + 0.0097·I² over a 70.6 min time constant.
  - It doesn't make sense held: at 210 A it heads for over 400 °C, and
    without current it settles about 10 K above the air.
  - TSRE's (`maszyna.eimc`, `motorTemperature`) is one thermal mass over the
    air. It heads for air + 270 K · (I / Imax)²: 120 K at Imax / 1.5, a
    continuous rating's rise. It follows that over MaSzyna's time constant
    and cools to the air without current. It starts at the air's
    temperature (cold motors).
  - Checked by maszyna-scripts: an EU44 at full current gains 154.6 K in
    an hour from 10 °C air, as the formula gives.
  - The Impuls TFT shows it.
- **Screens without a document** (the user, 2026-11-29: log info for
  vehicles that have a DISPLAYS folder, hidden from end users): a
  `pyscreen:` line whose vehicle has a `DISPLAYS` folder but no document
  for its script is logged once (`[displays] ... has no TSRE document`),
  never shown in the messages window. Vehicles without the folder stay
  silent.
- **The Impuls's Aksel timetable terminal** (the user, 2026-11-29: the small
  items first, then the merge): `impuls_v1/DISPLAYS/rozklad_aksel.rml` with
  its `.lua`, bound by the `.mmd`'s line on `ekran_lewy` (the Elf's,
  EN57AKL's and EN57AL's `.mmd` name the same script and can take a copy):
  - its 37 s start on MaSzyna's pictures (`[[Textures]]/tabor/python`:
    MEDCOM's BIOS, Windows, Deuta-Werke);
  - the header: the clock, the train's number, its route, "Tryb GPS"; while
    it stands at a stop, every 3 s of 6, a band with "Do odjazdu: N min.",
    "Odjazd!" or "Opóźnienie: N min." (minutes to the booked departure,
    rounded up);
  - the driver's timetable from the stop it stands at or runs to: the
    stations (bold, by MaSzyna's name rule; " ; ph" where it stops),
    arrivals and departures, a dash where it passes, the train's number on
    the first row, the running times, the green dot where it stands;
  - night while the sun is below the horizon: the night background, a
    black table. For that, displays read a new `sun`, the sun's elevation in
    degrees, from the view (`Game::sunElevation`; a day's 45° before any
    view; the display-render tool's `sun`);
  - without a timetable the login picture.
  - Blank, TSRE has no value yet: the line number, tracks, facilities,
    braking %. Blank, TSRE has them but documents don't get them yet: the
    km (the TDB's mileposts), the line speed (the simulation's speed
    limits, `SimulationInput::limits`, `allowedSpeedOf`), the train's mass
    and length (`Sim::Vehicle::mass()`, `length()`). Blank though
    documents read them: the locos (`train.cars[i].kind`, `.name`).
    MaSzyna's made-up order number and shortened running times are left
    out.
  - Checked by display-render (`~/maszyna-displays/impuls-31we/render/aksel.json`)
    and live in the Impuls's cab (`captures/impuls-aksel.json`).
- **The Impuls TFT's train diagram and dark theme** (2026-11-29, the small
  items):
  - The diagram read from MaSzyna's own drawing: the harness's new
    `--draw-log` notes every drawing call; `diagram/extract.py` (in the
    work folder) runs the TFT for each unit size (2-6 cars) and theme,
    switching one value on per shot, and diffs the shots; `gen.py` makes
    the marks from that into the TFT's Lua (a table of RML by size and
    theme, the one shown put into the document).
  - Marks from TSRE's cars' values (`train.cars[i].eng`), the cars from the
    cab's end (the display's own car first): the cars' letters from their
    names, each motor car's main switch, pantographs and compressors of the
    unit's front and rear halves (an odd unit's middle car counts for
    both), wheels braked standing (each car's on its bogies), doors open
    (the 45WE's middle car with two), heating icons (`sniezki=1`, the
    unit's train heating).
  - Not in TSRE: compartment lights, door locks and steps, wheel slip,
    spring brakes. Not drawn: 2-3 units (one unit's diagram, up to six
    cars; `train.cars` has every unit's cars, but where a unit ends isn't
    given).
  - The dark theme (`ciemne_pixy=1`: 31WE kmal, 45WE kmal and km): the
    pages' `_ciemny` pictures, a white speedometer disc with its needle,
    the speed in black and the set speed's triangle (blue on, grey off),
    the brake squares on navy, the odometer's place, the door step icon
    (off: no steps in TSRE), black labels on the white active tabs, the
    diagram and the inverters' and brakes' panels mirrored (the cab's car
    on the right), the extra functions page (Sterowanie; its step button
    off).
  - Checked by display-render (`render/diagram.json`: TSRE's diagrams
    under MaSzyna's for every size and theme; `render/tft-dark.json`) and
    live in the Impuls's cab (`captures/impuls-diagram.json`).
  - Found on the way: a document's load ran under the Lua call limit;
    loads now have their own (`../scripting/07-cab-displays.md`).
- **Merged into main** (d03b773b, 2026-11-29, the user's order: "the small
  things first, then merge, then koliber and timetable").
- **The Koliber radio** (2026-11-29, after the merge; `spec-koliber.md` in
  the Impuls's work folder): `DISPLAYS/koliber.rml` with its `.lua` in both
  packs (the same day made one shared document: Shared documents, below) (the Impuls's `scripts/koliber`, the Elf's own `koliber`), bound by
  the `.mmd`'s line on `ekran_wlaczony`:
  - the panel's lit picture always; while the radio is on (the Impuls's
    copy: and the cab has power): the train's number, the clock, the three
    icons tinted with the text's colour, the channel with its name
    (Pociagowy R1-R7, Ratunkowy, Manewrowy, Radiostop), the volume's bar
    for 3 s after it changes (not at power-on, unlike MaSzyna), the five
    soft keys (drawn: the radio's keys are cab controls); night below the
    horizon (the dimmed picture, the colours swapped). Noto Sans for
    MaSzyna's pixel fonts; its random fault left out.
  - The cab radio's channel and volume, new in `tsre.controls`
    (`radioChannel` 1-10, `radioVolume` 0-1 in eighths from 0.75, as
    MaSzyna's TTrain; their buttons act only with the radio on), worked by
    MaSzyna's `radiochannelnext_sw`, `radiochannelprev_sw`,
    `radiovolumenext_sw`, `radiovolumeprev_sw` (maszyna.cab).
  - Checked by mmd-cab-script (the Elf's radio buttons off and on, the
    channel at most 10), display-render (`render/koliber.json`, since in
    `shared/render/`) and live in
    the Elf's cab (`captures/elf-koliber.json`: its power key pressed, the
    panel lit with channel 1).
  - Its variants (Hasler, Unicontrols Tramex) with their vehicles later.
- **The timetable book** (2026-11-29; `~/maszyna-displays/et22/spec-timetable.md`):
  the paper `timetable` of 96 `.mmd`: the title (number, name in capitals,
  route), the page's number, a header row, the stations as the Aksel's
  rows, pages split as MaSzyna splits them and the one holding the current
  stop shown; the line number, km, line speed, tracks and traction columns
  blank, as the Aksel's (what TSRE has for them: the Aksel, above).
  - **Ships with TSRE** (the user, 2026-11-29: the Polish railways'
    timetable design, not a MaSzyna layout):
    `appdata/0.7/ui/displays/timetable.rml` with its `.lua` and TSRE's own
    paper, `timetable-paper.png` (made by `extra/displays/paper.py`; no
    MaSzyna picture). A `pyscreen:` screen whose vehicle has no
    `DISPLAYS/<script>.rml` takes the shared document of that name
    (below), so every cab with the book shows it; the ET22 pack's first
    copy is gone.
  - **Paper:** a document declares its own surface on its body
    (`surface="paper"`; `DisplayDocument::surface`), over the glass the
    `pyscreen:` binding gives screens; an `.sd` block's own `Surface`
    comes first (`DisplayDocument::shownSurface`, the user: the shape's
    author knows the part).
  - Checked by displays (the declared surface, an `.sd`'s first), display-
    render (`render/book.json`) and live in the ET22's cab
    (`captures/et22-book.json`: the sheet on its clip, lit as the cab).
- **Shared documents** (2026-11-29, the user: "route dir - assets humans -
  appdata humans", the same for displays; MSTS and OR vehicles reach them
  too):
  - The order: the vehicle's or route's own `DISPLAYS`, then
    `assets/displays` (TSRE's local folder: neither in git nor in
    releases, a download, as the full humans set), then
    `appdata/<version>/ui/displays` (TSRE's own)
    (`ShapeDisplays::sharedDocument`). A `pyscreen:` screen by its
    script's name; an `.sd`'s `Document` by a plain name (no folder, no
    root) its folder lacks, a `GLOBAL` shape's too
    (`ShapeDisplays::documentFile`).
  - A shared document's paths go down from its own folder (pictures too);
    its roots are the game being run's (`Game::root`: `[[Textures]]`,
    `[[Game]]`), no `[[Vehicle]]` (`ShapeDisplays::roots`, `isShared`;
    RmlUi gives a picture's base as the document's folder, so the folder
    itself counts). The documents' rule no longer checks the game folder
    (no `..`: a path stays below its folder or root); includes keep it.
    Its own folder becomes readable when it loads (`Runtime::loadsFrom`).
  - **The Koliber** is one shared document in the user's assets, not in
    vehicle packs: `~/maszyna-displays/shared/pack/assets/displays/`
    (`koliber.rml`, `koliber.lua`), installed into TSRE's
    `assets/displays`; bound by every `.mmd` naming a `koliber` script
    (`scripts/koliber` 81, the Elf's own `koliber` 20). It draws
    MaSzyna's pictures from the game being run, so it stays out of
    appdata (the user). The Impuls's and the Elf's copies are gone.
  - Its rule (the user left it to me): the cab's power and the radio
    (`device.on && eng.cabRadio`), MaSzyna's base copy; the Elf's own
    reads no battery, but a radio needs power, and a vehicle publishing
    no `cabPower` counts as powered.
  - Found on the way: the volume's bar showed now and then when the
    panel lit (live in the Elf, one run in two): a value not yet
    published reads 0, so the first real value looked like a change.
    The volume is now tracked only while the panel works (the radio's
    buttons act only then).
  - Checked by displays (the order with two folders, links, the roots,
    the `.sd`'s fallback, a shared document's paths), display-render
    (`shared/render/koliber.json`: 15, the values arriving late and the
    radio on again without the bar) and live in the Elf's cab
    (`elf-22we/captures/elf-koliber.json`, twice).
- **TSRE's own Koliber** (2026-11-29, the user: a generic one in pure
  HTML/CSS for appdata, working in TSRE alone and for Open Rails locos;
  named `koliber` so MaSzyna cabs without the assets pack fall back to it):
  `appdata/0.7/ui/displays/koliber.rml` with its `.lua` (globals
  `koliberTsre...`: one Lua state with the assets copy's `koliber...`).
  - The same layout and data as the MaSzyna copy, no pictures: the panel
    a vertical gradient (backlit; dark blue at night), unlit grey while not
    working (the MaSzyna copy keeps its lit picture as MaSzyna does), a
    loudspeaker drawn with borders, a framed "GPS", signal bars, frames
    for the soft keys. TSRE's renderer has no shaders or layers, so
    `vertical-gradient` and rounded borders, no `linear-gradient` or
    `box-shadow`. Noto Sans only (pixel fonts with the template later).
  - Checked by display-render (`shared/render/koliber-tsre.json`, 15) and
    live in the Elf (`shared/captures/elf-koliber-sd.json`, its root with
    `shared/sd-overlay`: a test `.sd` square `Document ( "koliber.rml" )`
    at the PESA screen's place): with the assets pack both the `pyscreen:` radio and
    the `.sd` square show MaSzyna's look, without it TSRE's.
  - An `.sd` naming `koliber.rml` takes the assets copy where installed,
    whose pictures need MaSzyna's textures in the game folder (the user
    chose the shared name knowing it).
- **The Koliber's variants** (2026-11-30, the user: "ok, let's do those
  koliber variants"; `~/maszyna-displays/impuls-31we/spec-koliber.md`
  section 4, the work in `~/maszyna-displays/shared/variants`): MaSzyna's
  three Koliber scripts with a speed indicator, each one shared document in
  the user's assets beside `koliber.rml`, bound by its script's name:
  `koliber_hasler_elektroniczny` (15 `.mmd`: eleven EP09s, two EP07s, an
  EU07, the ST45), `koliber_unicontrols_tramex_ic` (9: EU07s and an EP07,
  screen `ekran_wlaczony_dorsz`), `koliber_unicontrols_tramex` (1: the
  ET22 201ek).
  - Their texture is 512x256: the Koliber's panel on top, as the base
    copy, an electronic speed indicator below it: an LCD (the Hasler: the
    date, the time HH:MM, the odometer in km; the Tramex: "Czas:" and
    HH:MM:SS) and the speed on three seven-segment digits with a point
    after it. The Tramex IC differs by its picture and a darker red.
  - The panel is one RmlUi template for the four documents,
    `koliber-panel.rml` (`maszyna-koliber`); a document gives its own
    picture (the template's content, drawn under the panel).
  - The digits are lit over the ones printed in the picture, slanted as
    they are (about 10 degrees; MaSzyna draws a slanted LCD font beside
    them): blocks in CSS, each digit's lit segments its classes from TSRE's
    new `seven_segment` function (the user, 2026-11-30: a TSRE function, so
    documents without Lua draw digits without a font;
    `../scripting/rml-functions.md`), whole km/h without leading zeros. The
    LCD's pixel font is Noto Sans bold.
  - Rules: the speed indicator while the cab has power (`device.on`); the
    panel as the base copy (the power and the radio). MaSzyna's variants
    draw both with the battery or the converter and read no radio switch;
    the indicator is not the radio's.
  - Night by the sun, as the base copy: MaSzyna's variants turn the
    panel's night colours on with the cab control `universal3`, which only
    the ET22 201ek has, as its right door.
  - The odometer is TSRE's (`eng.odometer`); MaSzyna's script makes one up
    (a random 1 to 499,000 km kept in a file per vehicle).
  - Found: MaSzyna's DDS pictures are stored bottom row first (its
    screens' `openimage` turns them over); TSRE draws a picture as its file
    stores it, so the documents turn theirs over (`transform: scale(1,
    -1)`, the template's `flipped`; the guide says so). The base copy's
    plain panel picture was upside down until now, unseen.
  - Checked by display-render (`shared/render/koliber-variants.json`: 27
    frames; `koliber.json` again for the base copy: its 12 frames within
    40 levels of a pixel of the last renders, the picture turned over)
    against MaSzyna's scripts in the harness
    (`extra/maszyna-screens/scenarios/koliber-variants.json`;
    `shared/compare/koliber-variants-tsre-vs-maszyna.png`).
  - The harness: a ramp no longer holds its key after a later `set`
    (`screens.py`). The capture harness's key actions take modifiers
    (`["key", "Alt+R"]`: the cab radio).
  - No copies of the variants in appdata: an `.mmd` naming one without
    the assets pack keeps its texture.
  - Against MaSzyna itself (the user asked, 2026-11-30: the Tramex IC's
    picture looked off): native MaSzyna on the EP07-1024
    (`wrzosy_eie8310.scn`, `extra/maszyna-screens/maszyna.sh`): its in-game
    Tramex IC screen (a `python.viewport` window) has the same pixels as
    the harness's and TSRE's document at every point sampled
    (`shared/variants/maszyna-live/`): the IC's dark green panel, striped
    below, is MaSzyna's own picture. In that cab the IC script is a second
    radio part (`ekran_wlaczony_dorsz`) beside the base Koliber
    (`ekran_wlaczony`). MaSzyna's camera could not be turned onto it under
    Xvfb (its scenario panel takes the keys; panning with the mouse
    overshoots). TSRE's cab of the same vehicle
    (`shared/variants/captures/tramex-ic-find.json`): the texture's lower
    half lies on the Unicontrols speedometer left of the windscreen, the
    LCD line ("Czas:" and the time) on the strip under its dial, the red
    digits in the dial's small window; no part seen shows its upper half
    (the radio panel's area), so that part's look is not seen in this cab.
  - Found on the way: the Python 3 base class in the MaSzyna checkout
    (`staticFiles/python/local/abstractscreenrenderer.py`) uses `time`,
    which a screen's `from time import time` replaces in the namespace the
    screens share (the EP07's `screen_tablet.py`): every later picture load
    fails. Fixed there on the user's word (2026-11-30): its own branch
    `fix/python-screens-time-name` (0bcb02b4, `monotonic` imported under
    its own name), merged into `workbench`, follow-up 17 in its notes; not
    pushed. `maszyna.sh` gives the variants a writable
    `scripts/kilometry` (their odometer files; the content is read only).
- **Other vehicles** (2026-11-30, the user: "proceed with other vehicles
  screens"; the timetable's data is the user's meanwhile). By how many
  `.mmd` name each script over the pack: `koliber` 101, `timetable` 98,
  `ksiazka_wozu` 68 (the logbook, later), `en63_renderer` 33,
  `etcs_180kmh` 20 (ETCS, later), `rozklad_aksel` 18, `newag_lusterka` 18
  (the mirrors, skipped), `screen_tablet_km` 17, `sa134_atm` 17,
  `pyrylandia` 17, `koliber_hasler_elektroniczny` 15, `screen_en57al` 14,
  `pixel_xc4` 14, `screen_218md` 13, `rozklad_ente` 13, `srg5000p` 11,
  `sterownik_macrosystem` 10, `rozklad_aksel_dotykowy` 10.
  - **The Ente and the Aksel shared** (first step): `rozklad_ente` and
    `rozklad_aksel`, made for the Elf and the Impuls in their packs, moved
    to the user's assets as shared documents (as the Koliber), so every
    `.mmd` naming them shows them (the EN57AL, AKL and AKM too). Their
    paths were `[[Textures]]` only. Rendered as before
    (`~/maszyna-displays/shared/render/ente-shared.json`,
    `aksel-shared.json`; the Ente's route line now has its dash, a font
    fixed since).
  - **The touch Aksel** (`rozklad_aksel_dotykowy`, 10 `.mmd`: eight
    Impulses, two Elfs; a variant differing little, the user's rule of
    2026-11-28): MaSzyna's script is the Aksel's with the touch panel's
    backgrounds (a button bar on the right, drawn only), a narrower table
    with its own columns and the band's box over the GPS mark only. A
    shared document `rozklad_aksel_dotykowy.rml` beside the Aksel's, its
    columns given on its body (`aksel-columns`, read by
    `rozklad_aksel.lua`). Rendered against MaSzyna's script in the harness
    (the Impuls scenario on `31we-a_pr.mmd`); the Aksel's own renders
    unchanged.
  - **Pyrylandia** (`pyrylandia`, 17 `.mmd`: the EP07s 4e, the CD 181,
    the EN57AKM 2011, the ST44-12xx; 84 lines of Python): a radio's
    256x64 LCD, the channel ("KANAL: 00n") and its name (Pociagowy PKP
    R1-R7, RATUNKOWY PKP, MANEWROWY PKP, Test Radio-Stop), for 4 s after
    the volume changes "Sila glosu", a bar and two loudspeakers (MaSzyna's
    lines, drawn as CSS lines). A shared document `pyrylandia.rml` with
    MaSzyna's LCD picture; the Koliber's rule (the cab's power and the
    radio: MaSzyna's script reads only the battery or the converter; all
    17 have a radio switch) and its volume tracking (`koliber.lua`, held
    `koliber-volume-seconds`). Rendered against the harness's run (its off
    frame equal within 1 level).
  - **The SRG-5000P** (`srg5000p`, 11 `.mmd`: Elfs, EN57AL, EN57KM; 168
    lines): a passenger information controller. A shared document
    `srg5000p.rml` with its Lua: the start on the device template (6 s
    white, MaSzyna's boot picture to 108 s: its 30 s wait for the active
    cab folded in: no MaSzyna cab activation in TSRE), then MaSzyna's main
    picture with "Kierunek:" and the destination, the clock, "Linia:" and
    the train's number, "Przystanek:" and the stop's place (from 0, the
    origin not counted), the stop (the first not left), the minutes to its
    departure floored, "+" ahead; two stops or fewer: "Nie znaleziono
    kursówki". Arial is Noto Sans bold. Rendered against the harness (the
    Elf scenario).
  - **The Macrosystem controller** (`sterownik_macrosystem`, 10 `.mmd`:
    Elfs, Impulses, EN57AKM; 123 lines): a shared document
    `sterownik_macrosystem.rml`, no Lua: 70 s its start picture (the device
    template), then its working picture with the clock (HH:MM), the
    destination and the train's number. Rendered against the harness.
  - **The KM tablet** (`screen_tablet_km`, 17 `.mmd`: EN57KM, AL, AKM,
    Elfs, Impulses, an E186; 182 lines and MaSzyna's table generator
    `rozklad_tabelka.py`, 456): a shared document `screen_tablet_km.rml`
    with its Lua. Its 1366x768 page stretched onto the texture as MaSzyna
    stretches it (1.4963 x 1.3281); the bars, the battery full (the user,
    2026-11-30: "We can show it as full for now"; MaSzyna makes a charge
    up), the date, the train's number, the clocks, "<number> Relacja
    <origin> - <destination>" (the made-up order number left out), the
    page; the driver's timetable in pages as the generator's page mode (the
    title row on the first page only, rows of 72 and 48 px, a page to 490
    px, the page holding the stop the train is at or runs to). Its rows are
    the Aksel's (`rozklad_aksel.lua` now gives `akselRows` and
    `akselReadStops` as globals: MaSzyna's tables come from one generator;
    the Aksels' renders unchanged). The km, line speed and traction columns
    blank, as on the Aksel (see there what TSRE has). Night: white on black.
    Rendered against the harness (the Impuls scenario on `en71km_ra.mmd`)
    and a 15-stop timetable on its second page.
  - **The Ente with the mirror monitor** (`rozklad_ente_lusterka`, 8
    `.mmd`: Impulses, Elfs): MaSzyna's Ente with its fake mirror monitor
    (four photographs) below it on the same texture (`monitor_x`,
    `monitor_y`: 0, 654). The user (2026-11-30): "build just the part": the
    Ente, a copy of `rozklad_ente.rml` under the script's name (a
    `pyscreen:` binds by name), written by
    `~/maszyna-displays/shared/tools/make-copies.py`; the monitor's area
    dark (real views: task scripting 11). Its renders the Ente's.
  - **The new Ente with the mirror monitor** (`rozklad_nowe_ente_lusterka`,
    4 `.mmd`, Impulses): another look (a blue header, tabs along the
    bottom, buttons on the right, its own table's columns): its Ente part
    a shared document `rozklad_nowe_ente_lusterka.rml` with its Lua (built
    by a subagent, checked against the harness: text within 1 px of
    MaSzyna's draw log): the old Ente's start (the same in both scripts),
    the timetable page (the date, clock, train and destination, "W punkcie"
    or "Do punktu", the delay, red when late; the table by `akselRows` on
    its columns, the stop at green, red when late), "Trasa nie wybrana"
    without a timetable; the tabs and keys drawn only (pages later); the
    monitor dark. Its rows stay 48 px where MaSzyna's grow at a line speed
    change (TSRE's speed limits, `SimulationInput::limits`, are not given
    to documents yet).
  - Found building it: the old Ente's console showed every line white (the
    white of `.console-lines line` won over a colour class alone); fixed
    with `line.<colour>` rules, the console's colours now MaSzyna's.
  - **The SA134 and 218M family reviewed** (2026-11-30, specification
    only; `~/maszyna-displays/sa134-218m/`: `review.md` and `spec-atm.md`,
    `spec-218md.md`, `spec-218mc.md`, `spec-pixel_xc4.md`, scenarios and
    harness runs): four devices, the ATM recorder's panel (560x128), the
    218Md driver's display (640x480, pages by `universal0` and `9`, 19
    icons), the 218Mc's (a console, a self-test, one page of dials), the
    Pixel XC4 (480x272, a menu, a route page). The documents follow the
    `21xm_v1` scripts: 28 of the 34 lines run them; the 6 naming the older
    `sa134_v1` copies are the 214M, 214MB and 401M, whose models are not in
    the pack. Values TSRE lacks: wheel slip, door permits, air
    conditioning, blower and Webasto states, the recorder's hours; the
    heating it has: `eng.trainHeating` (on), `eng.trainheating_sw`,
    `eng.heatingVoltage` (MaSzyna's generator heating, auxiliaries). The
    Pixel's pictures are in MaSzyna's `scripts/` (decision 3: nothing from
    there). The user's answers (2026-11-30, `review.md`): a pyscreen line
    naming a vehicle folder (`dynamic/pkp/21xm_v1/sa134_atm`) looks there
    first, `dynamic/` as `[[Trainset]]` (task 02's table; never `..`):
    `[[Trainset]]/pkp/21xm_v1/DISPLAYS/sa134_atm.rml`, read as a display
    block's `Document` with a root; the 218Md's vehicle name from
    `car.name` (a MaSzyna car's is its row, `<type>|<skin>`: the part after
    the `|`); oil pressure in MaSzyna's MPa from Pa; the Pixel in CSS; the
    recorder's hours from a fixed start; the door icon lit while the doors
    are open; no random flicker, no snake game. No go yet.
  - **The SA134 and 218M family built** (2026-12-01, the user: "continue
    with next displays"): four documents, in the work folder's pack
    (`~/maszyna-displays/sa134-218m/pack`, `21xm_v1/DISPLAYS`:
    `sa134_atm`, `screen_218md`, `screen_218mc`, each with its Lua) and the
    user's assets (`pixel_xc4`, shared). Checked with display-render
    against MaSzyna's harness frames (the same rows within a few pixels)
    and live in the SA132's cab (`TSRE_SA132_MS` as train 1 of the PSK
    timetable: the Pixel, the ATM and the 218Md upright on the desk).
    - The ATM: MaSzyna's pixel font as Noto Sans Mono 40 px (the panel's
      24-px cells), stretched 2 x and 4 x 2 for the wide digits; the grid
      picture over everything, while off as `#tsre-device`'s decorator.
      The recorder's hours start at 3,000 when the display is first drawn
      and go down with each hour of the clock (as MaSzyna counts its
      random start).
    - The 218Md: the welcome page (the car's skin from `car.name`) and the
      main page by its own ">>" and "<<"; the cars' air is each car's
      `compartmentTemperature` where TSRE heats it, else the outside air
      (the railbuses' `.fiz` have no `HeatingP`: today the outside air, as
      MaSzyna shows). The 218Mc: the self-test's bars and checks as the
      start's timed elements, CSS-turned needles, each needle and name
      its own engine's and car's.
    - Dark until TSRE has them: wheel slip; air conditioning, blower and
      Webasto (`eng.airConditioning`, `eng.blower`, `eng.webasto`, read
      but published by no loco script: their source is for the user).
    - **The Pixel's texture** lies in MaSzyna's `scripts/`, which TSRE does
      not reach (the user's choice c): `E3dShape::partImage` now gives a
      part's written texture name when its file was not found (the drawn
      parts already matched a display by it), and the `pyscreen` binding
      gives such a screen a 512 x 512 canvas (logged). The document draws
      the pages in CSS: the status bar, the menu's tiles (their pictures as
      a few shapes), the route page's header, stops and keys.
  - **Small screens** (2026-12-01, the user: "continue with next
    displays"; the scripts finishing the most vehicles first, the logbook
    and ETCS left for their own tasks; `~/maszyna-displays/status.md`
    ranks them). Each checked with display-render against MaSzyna's own
    frames from the harness (`~/maszyna-displays/small-screens`:
    scenarios, harness runs; vehicle documents in its `pack`, shared ones
    in the user's assets):
    - `ente_ep09` (the EP09's locked Ente, 9 `.mmd`, shared): the
      terminal's texture, the information bar with the clock and "the
      system's functions are locked" while powered.
    - `screen_tablet` (the EP07's tablet, 9 `.mmd`, `303e_v1/DISPLAYS`):
      the KM tablet's portrait sibling (the app's bar picture, the timetable
      in pages, the zoom and page keys drawn only). MaSzyna's black page
      number and white "Brak rozkładu!" (gone at night and by day) take the
      page's text colour.
    - `sod_ekran` (the EN57-2000's door control panel, 8 `.mmd`,
      `en57-2000_v1/DISPLAYS`): a lamp panel, each unit's green lamp, each
      car's red lamps where its doors are open (the train's doors, the
      driver's sides).
    - `centralka_pozarowa_csp1` (the Impuls's fire alarm panel, 6 `.mmd`,
      `impuls_v1/DISPLAYS`): its unlit and lit LCD pictures, "AKTYWNY",
      the date and time, its mark drawn in CSS.
    - `woltomierz_nn` (the EN57KM's and AKL's low voltage meter, 3
      `.mmd`, `en57km_v1/DISPLAYS`): `eng.lowVoltage` in TSRE's
      `seven_segment` digits, slanted.
    - `hasler_teloc_12xx` (the ST44-12xx's speed recorder, shared): the
      time and the speed on its green LCD.
    - `sterownik_macrosystem_km` (the KM variant of the Macrosystem
      controller, 4 `.mmd`, shared): black, dark blue from 1 s, the page
      from 60 s (the template's start): the time, the train's number and
      destination, "KONIEC PRZEWOZÓW" without a timetable, its keys drawn
      only.
    - `rozklad_macrosystem` (the EN57AL's Macrosystem timetable terminal,
      shared): the Aksel's start, then the terminal's picture with the
      weekday, date, time and MaSzyna's fixed "RJ pobrany" line.
    - `rozklad_macrosystem_pomorze` (its Pomorze variant on two Impulses'
      left screen, shared): the train number's entry page without a
      timetable; with one the header (number, route, next stop, the
      minutes from its departure) and the timetable from the next stop on
      (the generator in GPS mode, `displays.maszyna_table`). MaSzyna's own
      script fails on that page (`journeyTimeSecs` is not defined: it
      never shows there); its random "RJ pobrany" date is the run's day
      before at 21:00 here.
    - `polgard` (the EN71KM's CCTV recorder, shared): a recorder that
      never finishes starting, as MaSzyna's: its start's steps, the
      timeout's message from 60 s.
    - `sod_en71` (the EN71KM's door control panel, shared): its lamps
      drawn over the plate as MaSzyna's (each unit of 3 or 4 cars, the
      orange lamp for a 3-car unit, each car's door lamps; dimmer at
      night). MaSzyna draws on the 256 x 256 `sod_blaszka.png`, TSRE's
      part has the 1024 x 1024 DDS: the places 4 times.
    - `srg3000p` (the EN57KM's SRG-3000P radio, shared): its green LCD,
      the greeting for 20 s, then the train's line and destination or
      "R&G" with the date.
    - **MaSzyna's table generator's title row** is now one function,
      `displays.maszyna_table`'s `header(X, y)`, for the KM tablet and the
      EP07's (the KM tablet's own copy gone). Checked against the
      generator, its lines are now MaSzyna's: none through "Godzina", one
      between V_P and V_L, the load and length columns halved with "Vmax"
      and "%" under the line (the KM tablet had them wrong).
    - `timetable_ep07p` (the EP07P's backlit book, MaSzyna's generator on
      its own paper, 6 lines on its book and its backlit part): TSRE's own
      timetable book stands for it, as for MaSzyna's book (the user,
      2026-12-01: "I guess tsre timetable?"). The binding has a short list
      of MaSzyna scripts a TSRE document stands for, used where no
      document of the script's own name is found (a pack may still bring
      one).
    - `rg_sti4` (the EP07P's R&G STI-4 radio, `4e_v1/DISPLAYS`): two
      lines of 16 characters; without a train "R&G STI-4" and the date
      and time, with one the route text (">" the channel, the train's
      number, its destination in capitals) running a character every
      half second, the channel under it. MaSzyna picks the channel at
      random (1 to 15); here it comes from the train's number.
    - `vo67` (the EP09's VO67 radio, `ep09_v1/DISPLAYS`): with the radio
      on (`eng.cabRadio`) the T-CZ start 35 s, then the train's number,
      channel, volume step and frequency; switched off, MaSzyna's train
      driving off 15 s and "Systém vypnut" 5 s, then dark. Its Lua keeps
      MaSzyna's two counters (seconds on, seconds off); the radio on when
      first drawn is working at once. MaSzyna's slips not copied: the
      volume's V5 and V6 overlap (both drawn from 0.8 to 0.9), and the
      train's counter is never reset (a second switching off draws it off
      the screen).
    - `gsp_ft95` (the EU47's GSP FT95 display, `e186_v2/DISPLAYS`):
      "ID:" with the train's number, "GPS", its destination, the station
      it stands at or its next stop, the date and the time.
    - `macrosystem_skm` (the EN57AKM's SKM Macrosystem display, shared):
      the time for its 20 s start, then the train's number and destination
      or the time and dots. MaSzyna's colon after the minutes before 10
      past is a slip, not copied.
    - `screen_en57km` (the EN57KM's traction screen, `en57km_v1/DISPLAYS`):
      the state line by MaSzyna's rules (choppers off, charging, ready,
      the drive working or not), the 24 V, 3x400 V and 110 V lines, the
      choppers' charge, the force, line voltage and current bars with
      MaSzyna's fixed-width numbers, ALARM! on an overload.
    - `radiotelefon_gsmr` (the GSM-R radio of the EU47 and the BR285,
      `e186_v2` and `br285_v1/DISPLAYS`): MaSzyna's `2011plus` variant,
      the only one any `.mmd` uses, drawn in CSS (its lines, icons and
      the volume's triangle); always lit, as MaSzyna's; night colours by
      the cab's knob `universal3` (`cab.universal3`); the first car's name
      its skin (`car.name` after "|"), as MaSzyna's `car_name1`.
    - `srg6000p` (the Elf's SRG-6000P terminal, `elf_v1/DISPLAYS`, on
      the Impuls's `terminal4` texture as MaSzyna's): its 33 s start on
      the device template (dark, Toradex, its middle cut out, the boot
      picture over a timed `<progress>` filling 117 px a second, the
      test and start texts), then the online page: the time, the
      minutes to the departure from the first stop not passed, the
      station it stands at or its next stop, the train's number and
      MaSzyna's table (`displays.maszyna_table` on its full columns, the
      blue dot where it stands), light grey by day, black at night; the
      offline page without a timetable.
    - `rozklad_ente_lok` (the EP09's Ente, shared): the Elf's Ente's start
      (its `<start>` block written from `rozklad_ente.rml` by
      `make-copies.py` in the work folder, which now also splices starts),
      the search for 10 s, then MaSzyna's locomotive page (light by day,
      dark at night: the train's details, clock, date, delay, the table on
      its short columns with the green fill or line, the keys' names) or
      the login page (clock, date, speed, the vehicle's name). MaSzyna's
      own script fails while it searches (its header reads a table row not
      drawn yet). Its made-up values (order number, braking %, engine
      series and load) are left out, as the other Entes'. TSRE has no
      italic face: Liberation Sans Italic is Noto Sans slanted.
    - `st45_renderer` (the ST45's display, `st45_v2/DISPLAYS`): the
      Medcom start, then the engine's RPM, current, power and water
      temperature bars, the demand's dial and digits, the speed, the
      direction, Start or Stop and the marks; field shunting, wheel slip
      and the spring brake have no value yet (dark).
    - `et22_2000_renderer` (the ET22-2000's screen, `et22-2000_v2`): the
      login picture with the main switch open, else the JAZDA page (dial
      with set speed, bars, NJ and NB, messages). Its NJ follows what
      MaSzyna's script means (Python's `&` makes it position - 3
      throughout); "Kabina A/B" is blank: TSRE gives documents no cab
      end. Speeds from m/s get a hair before truncating (80 km/h set
      showed 79).
    - `dragon_renderer` (the E6ACT Dragon, `e6act_v1`): its three areas
      in one texture (the driver's screen, the Koliber radio strip, the
      measurements page). Blank where TSRE has no value: the realised
      force's share (MR), the cab end, the auxiliary compressor, spring
      brake and resistors' cooling, MaSzyna's made-up bearing, inverter
      and chopper temperatures, the motors' moment and current.
    - `traxx_renderer` (the TRAXX's screens on the BR285 and the EU47,
      both packs): the 80 s start on the device template, then the
      diagnostics screen (date, train, fuel, analog clock, bars, status)
      and the TDD driver's screen (speedometer, set speed, RPM,
      temperature, force, demand arrow, fuel, main reservoir, status,
      marks); its CCD page is switched off in the script. MaSzyna's
      fixed fuel (2169 l) is TSRE's `eng.fuel`, its fixed range (853 km)
      left out; the vehicle's three digits are the skin's (MaSzyna's
      name parsing gives "285" twice).
    - **The Elf's TFT and PESA panel on every KS and KM cab**: the
      squares for the other seven cab models (`kabina_b_ks`,
      `kabina_a/b_ks_006`, `kabina_a/b_ks_p4`, `kabina_a/b_km`) computed
      by `squares.py` as `kabina_a_ks`'s (the B cabs the A cabs turned
      round, every square flat on its quad); MaSzyna's `en76km_renderer`
      draws the TFT and PESA as `en76ks_renderer` (it differs in the
      camera box only). Rendered, not yet checked live in a KM or B cab.
      The work folder's status list now counts a script done when all its
      `.mmd`'s cab models have squares.
    - **The cab's end for documents** (the user, 2026-12-01: "Publish the
      cab end"): the driven cab's vehicle publishes `cabFacing` (1: the
      driver at its front cab, MaSzyna's cab 1, "Kabina A"; -1 its rear,
      "Kabina B"; the simulation's own `facing`, flip against the train's
      reversal), other vehicles not. The ET22-2000's "Kabina A/B" and the
      Dragon's cab mark use it.
    - **The EN57AL TFT** (`screen_en57al`, 34 `.mmd` with includes): its
      spec `~/maszyna-displays/en57al/spec-screen_en57al.md` (pages, keys,
      the Impuls's MEDCOM start, every element, 151 values mapped, MaSzyna's
      slips, reference frames of every page). The user's answers
      (2026-12-01): the force bars TSRE's real force on the printed ±70 kN
      scale; the cab's end published (above), the rest TSRE lacks dark;
      three cars a unit; al-km_ra/rb the status page only.
      - OPEN, a TSRE fix required: `ESD_TSREControlAlias` names only a
        control the cab's `.mmd` already has (`Eng::nameCabControls`: "no
        control of the cab uses that part"). On al-km_ra/rb the screen's
        own buttons (`bt-ekran_num_1-9`) have no controls (MaSzyna gives
        `universal1-3` to the blind and the windows), so they cannot be
        its keys; an alias on a part without a control should make it a
        key for its display.
    - **The cars' lengths and doors for documents** (the user,
      2026-12-01: draw the cars from real lengths and door positions,
      "if the door routing is safe, go for it"): `train.cars[i].length`
      (the body, m) and `train.cars[i].doors` (each door's middle from
      the car's end that leads, its width, its side as the driver sees
      it), and `train.reversed`. The doors are the people's
      (`StationPeople::doorsOfVehicle`, now taking a vehicle's definition:
      its `.sd`'s Door lines, else its door parts, a MaSzyna car's by its
      `.mmd`), read on the Qt pool behind the people's mutex-guarded
      caches, so the drawing thread never waits; none until read, none
      made up. A car turned round or a train driven from its rear cab is
      mirrored (`RouteDisplays::doorsOnCar`). The Elf's real cars give two
      doors a side each (A at -5.95 and -0.40 m along it, the middle cars
      at -3.67 and 3.83 m). Guides (English, Polish, Markdown, HTML).
    - **The EN57AL TFT built** (`screen_en57al`, in the work folder's
      `en57al/pack`; one document for all 34 `.mmd`, which name it in
      `en57al_v1`): MaSzyna's MEDCOM start, the status page (1, 2 or 3
      units of three cars), alarms, doors, brakes (IPSZ or Knorr) and
      headlights pages by its `zadajnik` and `ipsz` variants; the screen's
      keys by `ESD_TSREControlAlias` lines in 16 cab models' `.sd`
      (al-km_ra/rb: none, the status page only). Rendered page by page
      against MaSzyna's harness frames (`en57al/render/cmp-*.png`); the
      force bars on the printed scale, the cab's end from `cabFacing`, door
      states per car; left dark where TSRE has no value (spec section 11)
      and MaSzyna's made-up values out. Not yet checked live.
    - **Device template fix:** in a start, an element with `until` but no
      `at` was never hidden (`UiDeviceStart` timed only elements with
      `at`; found by the EN57AL's TFT). It now shows from its span's start
      until its `until`; the Impuls TFT's first "Starting up ..." no longer
      stays over Tux.
    - **Cars drawn from their real data** (the user, 2026-12-01: "ok
      redraw"; MaSzyna's pictures redrawn in CSS where easy, kept only for
      icons). The EN57AL TFT's doors page and units strip, and the Elf
      TFT's car pages (its gauges, keys and car row; `prawy.png` kept only
      clipped to its pictograms), draw each car scaled from
      `train.cars[i].length` with its doors at `train.cars[i].doors`,
      ordered from the driver's end (`cabFacing`, `train.reversed`); a car
      not read yet at the train's average length without doors. One Elf
      document now serves KS, KM and KW (the KW's one-door cars come from
      its models), the KW cab models' `.sd` squares added. The EN57AL's
      Knorr squares green as MaSzyna's (the user). RmlUi here clips an
      element's children only with `clip: always` (`overflow: hidden`
      alone does not). Open: the Elf TFT shows no per-car marks with two
      units (as before). Rendered against MaSzyna's frames
      (`en57al/render/cmp-diagrams-*.png`, `elf-22we/render/cmp-cars-*.png`),
      not yet live.
    - **The remaining large screens** (the user, 2026-12-01: "I would
      proceed with this"), each in the work folder with its spec, kit and
      sheets against MaSzyna's frames, not yet live:
      - `screen_en57akl` (EN57AKL and the EN57KM's AKM 2011 cabs,
        `en57akl/`): its own document (same maker's start as the
        EN57AL's, otherwise its own pages), keys by four cab `.sd`.
      - `screen_en71aks` (`en71aks/`): one page, no keys, four-car units;
        the same part also holds a CCTV recorder monitor, drawn too.
      - The Elf variants (`elf-variants/`): the 34WE (`en96_renderer`) and
        27WE (`skm_renderer`) on the shared Elf TFT and PESA (their unit
        sizes from the first car's type), the 22WEc (`en76kp_renderer`,
        two screens redrawn in CSS), the 21WE (`en62_renderer`) and 27WEb
        (`web_renderer`, pictures kept, the train diagram from real cars);
        all bound by `.sd` squares on their cab models; KS/KM/KW renders
        unchanged.
      - TSRE limits found on the way: data expressions' `&&`/`||` do not
        short-circuit (a car index past the train's end logs errors
        unless guarded), no string-prefix function, no vehicle V max for
        documents, MaSzyna cars all get two pantographs whatever their
        `.fiz` layout, small rounded boxes with a border draw square.
    - **The user's answers on the remaining large screens** (2026-12-02):
      a cab B's train diagram as each MaSzyna script draws it (the
      EN57AL's doors page goes to its script's view, the vehicle's);
      unit strips with a symbol per real door (the EN57AKL's too); the
      Elf TFT draws each unit's marks with two units and redraws every
      0.25 s; the Elf's force and current bars sum the driver's unit
      (only cars A and D are motor cars on the 22WE); the EN71AKS draws
      this unit's rows with three units and keeps its recorder's timeout
      line; rounded boxes are RmlUi's (being worked on elsewhere). The
      user asked whether pressure was already averaged: nothing in TSRE
      averages a car's values (`train.cars[i].eng` are each car's own);
      the Elf TFT's pressure mark already looks at every car of the unit,
      as MaSzyna's does. Two TSRE changes:
      - **A car's top speed for documents:** `train.cars[i].maxSpeed` and
        `car.maxSpeed` (m/s, 0 not known), from the vehicle's file (an
        ENG's or WAG's `MaxVelocity`, a MaSzyna car's `.fiz` `Vmax`);
        `eng` holds only the simulation's values, so it was not there.
        For the 22WEc's and 27WEb's "V max".
      - **A MaSzyna car has only the pantographs its `.fiz` has** (the
        user: "if car have one pantograph, should have one"): MaSzyna's
        `PhysicalLayout` (a mask, 1 the front, 2 the rear, 3 both and its
        default; Mover.cpp's PantographsCheck) decides; `tsre.fiz` gave
        every car two (`CollectorsNo` clamped to 2 to 4). 150 of the
        pack's `.fiz` set it: 37 the front only (the 22WE's car A, the
        EN71's sa), 30 the rear only (the 22WE's car D, the EN71's sb), 1
        none, 82 both. The missing one (`tsre.pantographs`) is never raised and
        gives no `pantographN` value; its commands still give their
        result to the train's other units, so a cab's switch for the
        unit's other car's pantograph works (the cab's switch shows where
        it was left, `pantographs.wanted`), and a hot start raises the
        car's first one it has. Not done: MaSzyna turns front and rear
        for a car coupled the other way, except in multiple units
        (`noswap` for EMUs and the ET41) and by the sender's cab end
        (Mover.cpp `PantValve`); TSRE passes `pantograph1` and `2` as
        numbered, as Open Rails does.
      - **The documents** (work folder, kits dated 20261202, the older
        kept; rendered against MaSzyna's frames, not yet live):
        - EN57AL: its doors page in cab B now as its script draws it
          (`screen_en57al.py` 1942-2104: each car's own left on the top
          row, cars counted from the active cab, never turned by `cab`; so
          in cab B the top row is the driver's right); a unit turned
          against unit 1 (by its cars' names) takes the other side; the
          cars keep their real letters (MaSzyna's picture always prints Ra
          by the cab). The status strip was already as its script draws it.
        - EN57AKL: the strip a symbol per real door; with no MaSzyna types
          on a unit's cars, cab B no longer draws the unit from the driver's
          end (the spec's view).
        - Elf TFT (22WE, 34WE, 27WE): each unit's marks with two units at
          MaSzyna's places (`en76ks_renderer.py` 649-838, `en96`, `skm`),
          from each car's own values counted from the driver's end, those
          TSRE lacks dark (spring brakes, earthing, 400 V, faults); the
          force and current bars the driver's unit summed (each car's
          `force` times its own `direction`, so a unit coupled the other
          way pulls +), the lines under them as MaSzyna lays them out
          (one unit: each motor car's own; two: each unit's); the summed
          bars peg at full power on MaSzyna's ±100 kN and 700 A scales
          (22WE 2 × 100 kN, up to 2 × 430 A). MaSzyna's second current
          line repeats car 1's (1427-1428, taken for a slip): car D's here.
        - Redraws every 0.25 s (`RefreshRate` in 22 cab `.sd` squares, as
          their `.mmd`'s `pyscreenupdatetime: 250`; the KW, KW-1P4 and
          22WEc 0.2, MaSzyna's default 200 ms without one).
        - V max on the 22WEc's and 27WEb's screens from `car.maxSpeed`,
          MaSzyna's fixed number while it is 0.
        - The EN71AKS document copes with one pantograph a car as it was
          (a missing value reads off); only its comment changed.
      - **Follow-up** (the user, 2026-12-02: 1a, 1b and 2 "ok as
        recommended"; no patching RmlUi): the Elf's force and current
        bars back to MaSzyna's per car (each scale was drawn for one motor
        car: the 22WE's F0 100 kN, about 470 A at full power; the summing
        was recommended on a wrong count of motor cars), the current's
        second line car D's (MaSzyna's repeat of car A's taken for a
        slip), the two-unit force bar the driver's motor car (MaSzyna's
        unit total pegs), the 27WE's current as its script sums it.
        `train.cars[i].flipped` and `car.flipped` for documents (the
        user: "we already should know the way car is standing"): the
        EN57AL and EN57AKL take each car's way from it, no longer from
        the cars' names (a car turned within its unit drawn its own way).
        A display's key on a part no control uses is a key of its own
        (`Eng::resolveCabAliases`, `CabPicker::Part::key`; scripting 07's
        alias rules): the EN57AL's al-km cabs' screen buttons bound by
        their `.sd` (`cab_km_a/b.sd` in the work folder). The 34WE did not
        need it: its `.mmd` gives the frame keys controls (`universal1`,
        `2`, `4`, `5` on `pixy_8`, `pixy_0`, `pixy_dol`, `pixy_f`) and
        `en96_renderer` reads them; the variants' note that it had none was
        wrong, its `.sd` now names them as the 27WE's.
    - **Off is the texture** on screens with the device template whose
      picture shows while off (`srg3000p`, `macrosystem_skm`): the
      template hides its content and paints the device black while off,
      so they show their content again (`#tsre-device-content`) and clear
      the black; the start and the app stay hidden (`UiDeviceStart`).
      `srg3000p` was black while off before (its comment said the
      texture).
    - **Text values read as flags** (found on the EN57KM's screen): the
      simulation publishes the main switch as text (`circuitBreaker`
      "open", "closed", "closing") and the pantographs too (`pantographs`
      "down", "raising", "up"). A data expression reads text as true only
      for "true" or "1", so the Impuls's TFT (its status "Gotowy do
      jazdy", its three-phase mark) and the Elf's TFT (its main switch and
      pantograph marks) never showed them with the switch closed or the
      pantographs up; `displays.common`'s `on()` took any text for on, so
      "open" read as on. Their render tests had given flags and numbers.
      Fixed: the documents compare the text (`eng.circuitBreaker ==
      'closed'`, `== 'up'`), their tests give the published text (the
      renders the same as before with flags, the Impuls's diagram now
      draws raised pantographs green), and `on()` takes text as on only
      for TSRE's on words (`Sim::Message::flag`: on, up, close, closed,
      true, yes, pressed). The user's hardware test kit
      (`testkit-20261201`) has the Impuls's TFT replaced.

## Review: claims and duplicates (2026-11-30)

The user (2026-11-30), after `car.name` and the cars' inside air were
called missing: "it would be good of review the whole mmd displays features
if we didn't miss more things like that and duplicate them." Two reviews of
everything since task 07 (the specs, these docs, the documents and their
Lua, the code).

**Claims.** Corrected in these docs, the specs and reviews in the work
folder and the documents' comments (the user's assets copied again):
- Wrong: the heating (`eng.trainHeating`, `trainheating_sw`,
  `heatingVoltage`: MaSzyna's generator heating, `maszyna/auxiliaries.lua`),
  the Elf TFT's and the Impuls TFT's "no value" lists (P/R as
  `eng.brakeDelay`, other cars as `train.cars[i].eng`, the light dots as
  `lamps1`/`lamps2`, `eng.motorTemperature`, the inverters as
  `eng.inverters` and `inverter<i>Active`), the timetables' locos
  (`train.cars[i].kind`, `.name`), the oil pressure's settings
  (`OilMinPressure`/`OilMaxPressure` are read: auxiliaries models MaSzyna's
  MPa, `a.pressure`, not published), wheel slip given as a value in two
  specs (TSRE has none).
- TSRE has them, documents don't get them yet: the line speed (the
  simulation's speed limits, `SimulationInput::limits`,
  `SimulationCore::allowedSpeedOf`), the km (the TDB's mileposts, which the
  simulation leaves out), mass and length (`Sim::Vehicle::mass()`,
  `length()`), Vmax and wheel size (`VehicleDefinition::maxSpeedMps`,
  `wheelRadius`), MaSzyna's oil pressure in MPa.
- Partly: cab activation (MSTS/OR's master key, `eng.masterKey`, folded
  into `eng.cabPower`; MaSzyna's not modelled), units (`train.cars` has
  every unit's cars, not where a unit ends).

**Duplicates** (the user, 2026-11-30: "all points sounds good to fix as
proposed"; fixed the same day, see "Duplicates fixed" below):
1. Lua copied between documents: the timetable book's table
   (`appdata/.../timetable.lua`) and the Aksel's (`akselRows`) are one
   generator twice (already drifted by a line), the KM tablet's header a
   third; `escape` four times, `minutesOf` three, page switching three;
   the Koliber's Lua twice (TSRE's and the assets'), with prefixed globals.
   The UI's Lua state has TSRE's `require` (task scripting 08's notes:
   `UiRuntime.cpp`, the UI folder its module root); no document uses it.
   Fix: one module in TSRE's UI folder, required by them; the shared
   displays' folders as module roots too.
2. The model's data reaches Lua through hidden elements bound to it
   (`#stops` six times with three parsers, `#values` three times, the
   Impuls TFT's 23 attributes): justified today (`displayupdate` passes
   the time only; RmlUi's Lua cannot read a C++ data model). Fix: a Lua
   table from the document's data before `displayupdate`, as the HUD's
   `LocoControls` fills `train.values`.
3. Lua doing what document functions do (`cycle`, `minutes_until`, a
   clock's format): `minutes_until` rounds down where MaSzyna rounds up.
   Fix: a rounding argument; the functions in Lua as a native module.
4. The pyscreen binding finds its document by hand
   (`MaszynaCabControls::displays`: the vehicle's DISPLAYS, then shared),
   which `ShapeDisplays::documentFile` does (with `SimisDocument::resolve`);
   its absolute path needed a bypass in `Ui::ShapeDisplays::documentPath`.
   Fix: call `documentFile` with the `.mmd`'s path; the SA134's
   `dynamic/...` lines (the user's answer 1) then are `[[Trainset]]/...`
   given to the same call.
5. `ESD_TSREControlAlias` read by a second read of the `.sd`
   (`ShapeControls::read` from `Eng::nameCabControls`) where
   `ShapeMetadata` is the one reader at load. Fix: the aliases in
   `ShapeMetadata`, the legacy reader too.
6. Whole documents copied: `rozklad_ente_lusterka.rml` (a generated copy,
   the title differs), `rozklad_aksel_dotykowy.rml` (4 lines differ).
   Templates do not fit (both use `tsre-device`, a body takes one
   template); fix: a shared `.rcss` and the module of 1.
7. "Is this path inside that folder" three times (`UiRuntime.cpp`,
   `ShapeDisplays::isShared`, `UiDeviceStart.cpp`); a display's typing
   rules repeat `Ui::Screen::keyPress` (to `UiKeys`); `powerOf` a
   truthiness test beside `Sim::Message::flag()` (text differs);
   `Ui::ShapeDisplays::pick` repeats `eachSquare`; `E3dShape::imageKey`'s
   texture extensions beside `MaszynaPaths::clean`'s (they differ); the
   MaSzyna run's preparation in `extra/maszyna-screens/maszyna.sh` and
   `extra/sound-compare/maszyna/run.sh`.
- Checked, not duplicates: `UiKeys` (moved, not copied), the GPS position
  (`OsmMapLayer::toLatLon`), the odometer (moved into the simulation),
  `CameraFree::ownOf`, the display focus beside the character's aim,
  `DeviceStart`'s steps (on the simulation's power-on time, not RmlUi's
  clock).
- The SA134's oil pressure (answer 2: MaSzyna's MPa from an SI value): with
  auxiliaries' MPa model there, publishing it (in Pa) would replace Open
  Rails' model on MaSzyna diesels; for the user.

### Duplicates fixed (2026-11-30)

- C++ (e110c7c2): the pyscreen binding through `ShapeDisplays::documentFile`
  (and `dynamic/` lines as `[[Trainset]]`, the named folder's DISPLAYS
  first); `ESD_TSREControlAlias` read with the shape's `.sd` blocks
  (`ComplexShape::controlAliases`); `ContentPath::within` once;
  `UiKeys::isTextField`, `typesText`; `pick` through `eachSquare`.
- Documents' Lua: their data as `display` (Lua tables of the data model,
  set before their Lua runs: no hidden elements; 6 `#stops`, 3 `#values`,
  the Impuls TFT's parameters, conditions, brake test, lamps and diagram
  values gone); TSRE's document functions as `require "tsre.document"`
  (`minutes_until` with `'up'`: the Aksel's band, the SRG's offset, the
  Impuls's clock by `format_time`); shared modules in TSRE's UI folder:
  `displays.common` (escape, minutes, on, pages, text) and
  `displays.maszyna_table` (MaSzyna's table generator: the timetable book,
  the Aksel and the touch Aksel, the KM tablet, the new Ente), the
  Koliber's volume `displays.koliber_volume` (TSRE's and the assets'
  Koliber); the user's `assets` a module root after TSRE's UI folder.
- Copies: the Aksel's style `rozklad_aksel.rcss` (the touch Aksel's two
  rules its own), the Ente's `rozklad_ente.rcss`; the Ente's mirror copy is
  still generated by `make-copies.py` (its markup: a body takes one
  template, `tsre-device`).
- Checked by rendering every document touched (19 cases, 195 pictures)
  before and after: 180 identical; 15 differ by the table's tracks line
  (MaSzyna draws it from the stations' tracks; TSRE has no track counts:
  the timetable book drew a thin one, the Aksel none; now both the thin
  one, the Aksel and the KM tablet closer to MaSzyna's).
