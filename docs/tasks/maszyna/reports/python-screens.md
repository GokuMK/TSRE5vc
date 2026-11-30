# MaSzyna's Python screens: a review (2026-11-27)

Read for task maszyna 08 (`../08-screens.md`). Sources: the pack in
`~/ORTS/maszyna` (`scripts/` dated 2025-12-19, `eu07.exe` 2026-05-05) and
MaSzyna's source in `../maszyna` at 0cf9c4ec. Counts are from small
scripts reading the files' text (`//` comments left out of the `.mmd`);
they ran in a session's scratchpad and are not kept.

MaSzyna's current game root, `/work/b/ORTS/MaSzyna26` (the user's raw GOG
extract, 2026-11-27), gives the same counts: its `scripts/` is identical
to the pack's, it has the same 174 `dynamic/pkp` folders, and it still
bundles Python 2.7. The native MaSzyna build, `../maszyna/cmake-build-review`
(Release, Python 3.14, built 2026-11-27), runs here; the user's run that
day drove the EP07P `ep07-32920` on `baltyk_skm1`, with `dynamic/` and
`scripts/` linked to `~/ORTS/maszyna`.

## How MaSzyna runs a screen

- **Declared in the vehicle's `.mmd`**, not in a model:
  - in a cab section, `pyscreen: <submodel> <script>` or the block
    `pyscreen: { <script> target: <submodel> updatetime: <ms>
    parameters: a=1&b=2 }` (`TTrain::screen_entry::deserialize`,
    `Train.cpp:97`), and `pyscreenupdatetime:`;
  - in `internaldata:`, `pydestinationsign: { <script> parameters: ...
    instance: name }` for the outside of the vehicle, with a blank sign
    `background:` (or `destinationsignbackground: make:<script>?...`).
- **The script** is a Python file defining a class of the file's name,
  derived from `abstractscreenrenderer` (`python/local/`). Its
  `_render(state)` returns a PIL image; the base class flips it and hands
  RGBA bytes to the game. `getCommands()` may return commands
  (`name;p1;p2`) for the cab's vehicle.
- **Where it shows:** in the cab, the target submodel's texture is
  replaced (`find_screen_surface`, the texture object, so every part with
  that texture shows it); outside, the vehicle's replaceable skin 4
  (`DynObj.cpp:3169`). A touch on the target submodel arrives as
  `touches`.
- **When:** every `updatetime` milliseconds, on one worker thread holding
  Python's lock (`python_taskqueue`, `WORKERCOUNT 1`), only while the
  player sits in that cab; signs while the vehicle is drawn.
- **The input** is one flat dictionary (`TTrain::GetTrainState`,
  `Train.cpp:710`) rebuilt each refresh, about 1,000 keys: battery, main
  switch, converter, compressor, lights; controller positions; brakes;
  per-car arrays for 20 cars (doors, door steps, slip, car names, codes);
  per-unit arrays for 8 units (inverters, induction motor and diesel
  parameters), brake pressures for 20 cars; the AI driver's speeds
  (`velnext`, `velsignalnext`, `actualproximitydist`); the timetable
  (`TTrainParameters::serialize`, `mtable.cpp:654`: number, category,
  name, from, to, and per station name, facilities, km, line speed,
  arrival, departure, track); the world (`hours`, `minutes`, `seconds`,
  `air_temperature`, `light_level`, `scenario`), and the block's
  `parameters`.

## What the screens are

93 distinct scripts are named by 329 `.mmd` files (a vehicle's variants
and liveries each have their own `.mmd`): 62 cab screens (227 `.mmd`,
33,278 lines) and 31 destination signs (206 `.mmd`, 3,072 lines), plus
two shared libraries, `rozklad_tabelka.py` (456 lines, the timetable
table) and `led_util.py` (411, LED signs). A cab has up to 7 screens: 91
`.mmd` have one, 136 have 2 to 7.

| Family | Scripts | `.mmd` | Lines | What it is |
|---|---|---|---|---|
| Timetable book | 2 (`timetable`, `timetable_ep07p`) | 96 | 90 + 456 | the driver's timetable on paper: header, a table of stations with km, line speed, times, tracks |
| Vehicle logbook | 1 (`ksiazka_wozu`) | 68 | 581 | the logbook's cover and pages; inspection dates from `pk_days`, `pk_dist` and the real date; names from a text file |
| Radio sets | 10 (`koliber` ×5, `pyrylandia`, `srg3000p`, `srg5000p`, `srg6000p`, `radiotelefon_gsmr`) | 160 | 2,123 | a small LCD: clock, channel, volume, the train's number; night colours by `light_level`; Koliber's rare random fault |
| Electronic timetables and terminals | 15 (`rozklad_aksel*`, `rozklad_ente*`, `rozklad_macrosystem*`, `sterownik_macrosystem*`, `screen_tablet*`, `pixel_xc4`, `ente_ep09`) | 123 | 6,174 | TFT devices: boot screens, the timetable with the next stops, delays, the clock |
| ETCS | 1 (`etcs_180kmh`) | 20 | 168 | a simple DMI over a picture of one: boot screens, the speed, the speed control's setting (`speedctrl`) |
| Camera monitors | 1 (`newag_lusterka`) | 18 | 378 | the mirror cameras' monitor: boot, "no camera" pictures |
| Small devices | 11 (`sa134_atm` ×2, `centralka_pozarowa_csp1`, `polgard`, `sod_ekran`, `sod_en71`, `woltomierz_nn`, `vo67`, `gsp_ft95`, `rg_sti4`, `hasler_teloc_12xx`) | 44 | 1,223 | a fire alarm panel, a voltmeter, door panels, a speed recorder and other small panels, each a picture or two with a few values |
| Vehicle TFTs | 21 (`en63_renderer` 4,762 lines on 29 Impuls `.mmd`, `screen_en57al` 2,129, the Elf's `en76*`, `en96`, `en62`, `skm`, `web`, `screen_218m*`, `screen_en57akl`, `screen_en71aks`, Traxx, Dragon, ET22-2000, ST45 ...) | 95 | 22,541 | the vehicle's own diagnostic screens: menus, per-car doors and inverters, brake tests, faults |
| LED destination signs | 31 (`led_*`) | 206 | 3,072 + 411 | front and side signs in LED bitmap fonts, each pixel drawn as a glowing diode |

The timetable book, the logbook and the four Koliber radios together
reach 208 of the 227 cab `.mmd` (at least one screen each), all of the
screens of 82.

## How they draw

Imperative Python over Pillow, at pixel positions on a fixed-size image
(counted over the 145 `.py` files of the pack, libraries included):

- TrueType text (`ImageFont.truetype` in 88 files, `draw.text` in 70,
  text measured in 32): fonts from the pack's `fonts/` (Arial, Arial Bold,
  Times, Verdana, Myriad Pro, Pixellari, Alterebro, Unifont, DejaVu,
  Liberation Sans and others);
- pictures pasted with masks (`paste` 114, `openimage`/`Image.open` 92):
  PNG, TGA, DDS, BMP from `textures/tabor/...`, the vehicle folder and
  `scripts/...`;
- rectangles, lines, ellipses, polygons (70), bitmaps as masks (7),
  rotation (2: needles), scaling with `ANTIALIAS` (70, mostly the LED
  signs);
- pixel access (51: `led_util`'s bitmap fonts and diodes);
- memory between refreshes in `self` (menus, boot sequences, brake tests,
  a volume bar shown for 3 s), random numbers (75), the real date and
  clock (`datetime.now`, 76), Python's `hash` of the train number as a
  fake identifier (the timetable's header), file reads (the logbook's
  names);
- some compute physics: `en63_renderer` works out air-suspension
  pressures from the cars' masses;
- interaction is rare: `touches` read by 2 files (SA134/218M), commands
  sent by 1 (Vectron).

396 distinct keys are read. 53 of the 93 scripts read 15 or fewer. By
the number of `.mmd` reading them, the most read are the timetable
(`trainnumber` 585, `train_stationcount`, `train_station*`, `from`,
`to`, `trainname`, `traincategory`, `train_stationindex`,
`train_atpassengerstop`), the clock (`hours`, `minutes`, `seconds`),
`battery` 434, `converter`, `light_level`, `radio_channel`,
`radio_volume`, `velocity`, `cab`, `cabactive`, `scenario`, and the
signs' parameters (`kod_e`, `kod_p`, `kod_o`, `margin1`, `margin2`,
`_id2`). The many others (`eimp_*`, `diesel_param_*`, `doors_*_N`, brake
pressures per car) are read by the vehicle TFTs.

## Python versions

- The pack bundles Python 2.7 (`python27.dll`, `python64/Lib`) with
  Pillow 4.0. Its `abstractscreenrenderer.py` has `print lookup_path`;
  24 of the 145 files have lines only Python 2 reads (`print x`,
  `sys.maxint` in Koliber, `xrange` and the like).
- MaSzyna's source builds against Python 3.14 since 2026-05 (`3786ecd9`)
  and ships its own `abstractscreenrenderer.py`
  (`staticFiles/python/local`) with shims for Pillow 10+ (`eb75089b`,
  2026-11-08) and for file names in another case on Linux (`827db544`,
  2026-11-24).
- Run on that build (2026-11-27), **36 of the pack's 145 Python files fail**:
  `from sys import maxint` (Koliber and its variants, ETCS, Macrosystem,
  Pyrylandia, Polgard, VO67, Traxx, the EN71AKS screen ...), tabs mixed with
  spaces (the Impuls TFT `en63_renderer`, both SA134 ATMs, the station
  cases), Python 2 `print` (six LED signs). So MaSzyna's current build shows
  none of those screens with this content.

## MaSzyna's script screens (2026-11-10)

`c4924f75` and `e433b43f` (Hirek193) add Lua screens (LuaJIT) and
WebAssembly screens (WAMR) beside the Python ones: `luascreen:`,
`wasmscreen:`, `luadestinationsign:`, `wasmdestinationsign:`
(`script_screens_doc.md`). They keep the raster model: a script gets the
same dictionary and returns an RGBA image each refresh, through about 25
functions (`eu07.image`, `fill_rect`, `draw_text` with the LED bitmap
fonts, `draw_sprite`, `led_post` and `resize` run natively or on the
GPU, `eu07.command`), sandboxed, refreshed every few frames. Nothing in
the pack uses them yet (no `.lua` or `.wasm` screen, no `luascreen:`
line), and no Python screen has been ported to them in the source.

## TSRE today

- `MaszynaCab` reads `pyscreen:` in both syntaxes into
  `MaszynaCab::Screen` (target, script, the block's keys) and
  `pyscreenupdatetime:`; nothing uses them yet. `pydestinationsign:` is
  not read.
- Displays (scripting 02) come from a shape's `.sd`
  (`ComplexShape::displays`); `E3dShape` reads `x.sd` beside `x.e3d`
  (shapes 18) but has no texture override (`ComplexShape`'s default does
  nothing).
- Displays are pushed for a car's outside shape only
  (`Eng.cpp:1891`, `RouteDisplays::pushCar`); a ridden 3D cab's shape has
  none. `Input ( Eng )` is reserved, not built.
- 13 of the 228 cab models with screens are used by vehicles with
  different screens: the 4E/303E corridor model `components/korytarz`
  in six screen sets, the 4E's `102e_2]kabina_a`/`_b`, the EN57AL's
  low-poly cabs. Screens belong to the vehicle, not to its model.
