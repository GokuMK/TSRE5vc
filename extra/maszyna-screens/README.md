# maszyna-screens

MaSzyna's Python screens (the cab's `pyscreen:` and the outside
`pydestinationsign:`), run outside TSRE to review what each device shows and
does (task maszyna 08, `docs/tasks/maszyna/08-screens.md`). TSRE's own
displays are written from those reviews; nothing here goes into TSRE.

- `screens.py`: renders a vehicle's screens **without the game**, from a
  scenario: milliseconds a refresh instead of the game's load and slow frames.
- `maszyna.sh`: runs **native MaSzyna** headless on its own Xvfb display, to
  watch a screen in the cab, send keys and clicks, take screenshots.
- `contact.py`: a contact sheet of one screen across a run's shots or frames.
- `py3fix.py`: the two fixes the pack's Python 2 screens need under Python 3.
- `control-aliases.cpp`: what naming cab controls in a model's `.sd` runs
  into over a whole game root (by label, by part, by both; task scripting
  07 design 4), with TSRE's own `.mmd` reader; build and run in its header.
- `squares.py`: display squares over regions of a cab screen's texture (a
  device's area in the texture's pixels): an `ESD_TSREDisplay` block's
  Position, Rotation and Size from the cab model's geometry (task scripting
  07); `--offset` mm in front of the screen.
- `test-root.py`: a TSRE game root for trying displays: a base root's
  folders linked, overlay folders (a pack, a consist, a timetable) copied
  over it; nothing written into the content.
- TSRE's own `--test --test-suite display-render --test-cases <json>`
  (scripting 08): a display's document drawn into PNGs outside the game,
  frame by frame (its device's power and start time, keys, touches, its
  `eng`/`cab` values); the JSON's form in `DisplayRenderTestSuite.h`. With
  `--game-root` for documents reading `[[Vehicle]]` or `[[Textures]]`.
- `state.py`: the state MaSzyna gives a screen (`TTrain::GetTrainState`), every
  key with its type, off and zero.
- `scenarios/`: one per vehicle reviewed.

## What you need

- MaSzyna's game root (`--content`, `MASZYNA_CONTENT`), read only.
- MaSzyna's source, for its Python 3 base class
  (`staticFiles/python/local/abstractscreenrenderer.py`, with its shims for
  Pillow 10+ and file names in another case), and for `maszyna.sh` its build
  (`cmake-build-review`, with Python).
- A Python 3 with Pillow (FreeType). MaSzyna's build makes one:
  `cmake-build-review/pyenv` (Python 3.14, Pillow 13). The system's Python
  may have no Pillow.

## screens.py

```
PY=~/NetBeansProjects/maszyna/cmake-build-review/pyenv/bin/python
$PY screens.py --content /work/b/ORTS/MaSzyna26 \
    --mmd dynamic/pkp/impuls_v1/31we-a_zachpom.mmd \
    --scenario scenarios/impuls-31we.json --out ~/maszyna-displays/impuls-31we/harness
$PY contact.py ~/maszyna-displays/impuls-31we/harness ekran_prawy-en63_renderer tft.png --crop 0 0 640 480
```

It reads the `.mmd`'s `pyscreen:` lines (`--cab N` for one cab, `--only` for
some screens) and runs each screen as MaSzyna does (`scripting/PyInt.cpp`):
MaSzyna's base class and the scripts in one namespace, the class named after
the file built with the script's folder, RGBA, `render(state)` on each refresh
(the line's `updatetime`, else `pyscreenupdatetime:`, else 200 ms), then
`getCommands()`. The parameters are read as MaSzyna's parser reads them
(quotes taken away, lower case outside them), the state put over them.

The output (`--out`):
- `<shot label>/<target>-<script>.png`: each screen's whole texture, top row
  first, at each `shot` of the scenario; `frames/<screen>/<seconds>.png` for
  its `frames`;
- `keys.json`: per screen, the state's keys it read, wrote, asked about and
  lacked, in all and per shot (since the shot before): its data list;
- `screens.json`, `commands.log`, `errors.log` (tracebacks, once each),
  `run.log`, `writes/` (files the scripts wrote: kept out of the content;
  `writes/user-data` is the scripts' user-data folder, `$XDG_DATA_HOME` and
  `%APPDATA%` for them, where the logbook keeps its journal; `--user-data`
  keeps it across runs);
- with `--draw-log`, `<shot label>/<screen>.draw.json`: what the screen's last
  refresh drew, in order (text, lines and shapes with their points, fill and
  width; pictures pasted with their file names and places). Two shots diffed
  give what one value changes and where: the Impuls TFT's train diagram was
  read so (`~/maszyna-displays/impuls-31we/diagram/extract.py`).

A key a script reads that the state lacks fails, as in MaSzyna (some keys exist
only for what the train has: `compressors_<n>_*` up to `compressors_no`).

Deterministic: `random` seeded (`seed`), Python's `hash` seeded (it re-runs
itself with `PYTHONHASHSEED=0`), `datetime` and `time` give the scenario's date
and clock, which steps with the scenario. Scripts are read with `py3fix.py`'s
fixes (`--no-fix` reads them as they are).

### Scenarios

```json
{
 "date": "2026-06-15", "clock": "10:30:00", "step": 0.1, "end": 136, "seed": 0,
 "timetable": {"number": "55324", "category": "R", "stations": [
   {"name": "Baltyk Miasto", "km": 0.0, "vmax": 60, "depart": "10:35", "tracks": 2}, ...]},
 "state": {"name": "31we-027a", "car_no": 4, "code_1": "1a", ...},
 "events": [
  {"at": 0, "shot": "00-off", "frames": {"until": 40, "every": 1}},
  {"at": 1, "set": {"battery": true}, "note": "battery on"},
  {"at": 46, "toggle": "universal4"},
  {"at": 82, "ramp": {"velocity": [0, 80, 40]}},
  {"at": 90, "touch": "ekran_prawy", "uv": [0.5, 0.25]}
 ]
}
```

- `state`: over `state.py`'s neutral values; the keys as MaSzyna names them.
- `parameters`: `{"<target part>": {"key": value}}` over the `.mmd`'s
  `parameters:` of that screen (e.g. another `ciemne_pixy`).
- `set`, `toggle` (a cab control's change: MaSzyna's screens react to the
  change of a `universal<n>`), `ramp` ([from, to, seconds]), `touch` (a click
  on a screen's part: texture coordinates 0-1, y up, as MaSzyna gives them),
  `shot`, `frames` (`until`, `every`, `screens`: target parts), `note`.
- The timetable as `TTrainParameters::serialize` gives it: times `"hh:mm"`,
  none for no stop.

## maszyna.sh

```
PY3FIX="dynamic/pkp/impuls_v1/en63_renderer.py scripts/koliber.py scripts/etcs_180kmh.py" \
MASZYNA_CONTENT=/work/b/ORTS/MaSzyna26 SIZE=960x540 ./maszyna.sh start baltyk_skm1.scn ED78-019A \
  "ui.viewports no" "python.displaywindows yes" \
  "python.viewport scripts/koliber window 512 128 0 0 1 1"
./maszyna.sh key shift+q        # MaSzyna's AI driver powers the train up
./maszyna.sh windows            # python.displaywindows: a window per screen
./maszyna.sh winshot <id> koliber.png
./maszyna.sh stop
```

- On its own Xvfb display (93), `WAYLAND_DISPLAY` unset (eu07's window would
  open on a Wayland desktop), the sound off, the content mounted read only
  (bubblewrap).
- `PYENV` is given to eu07's Python as `PYTHONPATH` (Pillow).
- `PY3FIX`: eu07 gets Python 3 copies of those scripts, through folders of
  links in the run folder.
- Keys go as XTEST keys to the focused window (`xdotool key`); GLFW ignores
  synthetic ones. Digits toggle `universal0`-`9`.
- Mouse clicks on cab controls did not register under Xvfb yet (2026-11-27).
- Slow on software rendering: about 30 s to the first frame, then seconds a
  frame.

## What the pack's screens need

Of the 145 Python files in the pack (2025-12), 36 fail under Python 3 as they
are, in MaSzyna's own build too: `from sys import maxint` (Koliber and its
variants, ETCS, Macrosystem, Pyrylandia, Traxx ...), tabs mixed with spaces
(the Impuls's TFT, gablotki), Python 2 `print` (six LED signs, not fixed by
`py3fix.py`).
