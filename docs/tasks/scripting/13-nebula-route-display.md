# Task 13 - Nebula: a route display to test touch

Status: the user's go 2026-12-02 ("Then I would go with 2-4"; the Lua
environments: "ok, go for it. Fix existing documents then"); built on
`feature/nebula-display` (worktree `../TSRE5vc-nebula`), 2026-12-02; merged
into main 640856ae (2026-12-02, the user: "Ok, worth to merge").

## Why

The user's Nebula desktop (2026-12-01; their files: `~/Desktop/HTML_MINI_APPS`)
is an RmlUi document written to stress-test TSRE's displays: a fake Linux
desktop with windows, a terminal, a system monitor and a snake game, about
1,500 elements, animated. The plan: a display in the world that crashed
("an ad board crashed and rebooted onto its desktop"), to test documents,
touch and keys on a route display. The review (2026-12-01/02) found what
TSRE lacks for it: clip masks (task 12, merged), touch on route displays,
E typed into a text field, and documents' globals sharing one Lua table.

## The parts

1. **A Lua environment per document.** RmlUi's Lua plugin runs every
   document's scripts and inline handlers in the one global table (task
   01), so documents' globals clash (the guide asks for unique names) and
   two copies of a document share their state. Each document gets its own
   environment instead, as TSRE's `require` already gives each module
   (`ScriptState.cpp`).
2. **Touch on a route display looked at.** Task 10 lets a walking player
   look at a route display's square with E, keys only ("reading only").
   The mouse now works it as in a cab.
3. **E typed while looking at a display** (the user's answer, 2026-12-02:
   "E tap should be allowed to type when zoomed in, just long press quits
   close up").
4. **Nebula in TSRE's appdata** (the user: "It could go into tsre
   appdata"), changed as the review found, opening with an ad board's
   crash; shown on EUROPE1 for the test (the user: "just a test, some
   walking accessible place").

## Design

### 1. Lua environments

- In the RmlUi Lua plugin (`thirdparty/rmlui/Source/Lua`, TSRE's patch
  listed in its README): a document's `<script>` (inline and `src`) and the
  inline handlers of its elements (`onclick="..."`, also those in RML a
  script writes) run with the document's environment as `_ENV`: a table
  whose missing names are read from the shared globals.
- What a document defines at its top level is its own. `_G` is the shared
  table: a document shares on purpose with `_G.name = value`, or through a
  `require` module (one per state, as now). TSRE's globals (`display`,
  `train`, `tr`, `rmlui`, the libraries) are read as before.
- The environment goes with its document. Handlers given as Lua functions
  (`element:AddEventListener("click", f)`) keep their own. An element
  without a document: the shared table, as before.
- **Our documents** (the review of 2026-12-02: 75 documents in TSRE's
  appdata, the examples, TSRE's `assets/displays`, OR_PSK, the MaSzyna packs'
  sets, the view-surfaces kit): none reads another document's globals, none
  keeps data in globals. The one change: `tsre-device.lua` runs once in the
  document TSRE loads its templates with, and the 35 documents on the
  `tsre-device` template call its `tsreDeviceTouch` and `tsreDeviceGame`
  from the template's markup: it puts them in `_G`.
- The guide's Lua section: no unique names needed; sharing through `_G` or
  a module.

### 2. Touch on a route display looked at

- Looking at a route display's square while walking (task 10's E), the
  pointer is let go (the cursor shown); going back (E held, Esc, the end),
  it is captured again if it was before.
- While looking, the mouse works the document looked at, as a cab's: its
  hover (moves), press, release, wheel, and leave (the cursor off it). The
  cursor's ray (the walking view's camera and zoom) meets the document's
  squares drawn in the last frame (`RouteDisplays`), the nearest. Other
  displays are not touched; a click beside the display does nothing (no
  "use", no capture).
- Squares only, as task 10's walking looks (replaced textures in the world
  later).

### 3. E typed while looking

- E pressed while looking at a display: the document gets the key at once
  (RmlUi's keydown; `e` typed into a focused text field).
- Let go before 250 ms: the key's release; nothing more.
- Held 250 ms: the document gets the release, then the camera moves out as
  now (held, part way).
- In a cab, the mouse over another display as E is pressed: a tap goes to
  that display, as now; the document looked at does not get the key.

### 4. Nebula in TSRE's appdata

- `appdata/<version>/ui/displays/nebula.rml`, its RCSS and Lua beside it
  (`nebula/`): a shared document, `Document ( "nebula.rml" )`.
- The review's changes: TSRE's fonts (Noto Sans, Noto Sans Mono); sized
  scrollbars; its tick on `displayupdate`; the clock and dates from the
  run's (`display.date`, `display.time`); keys it uses stopped (WASD and the
  arrows in the snake, Return and the arrows in the terminal); spaces as
  `&nbsp;` where a line starts with them.
- **Its time:** TSRE gives `displayupdate` a `real` parameter, seconds of
  real time (the clock RmlUi's animations run on), so a document's own
  animation runs where the world's clock stands (the editor, a paused run).
- **The opening:** an ad board's player (generic adverts), its crash (the
  player's error, a kernel message), the reboot into Nebula's boot and
  the desktop; when the document first loads (its display first seen).
- The user's browser preview kept working: what is TSRE's only stays
  between `--@lua-only` markers; their `build.py` and `rmlshim.js` in
  `extra/nebula-preview/`.
- **The test place:** EUROPE1's station1 (tile 6113/15058), the west
  building's platform wall between its door and window: a scratch game
  root linking EUROPE1 with an `.sd` of our own (outside the repository,
  the work folder `~/nebula-display`):
  `ESD_TSREDisplay ( Document ( "nebula.rml" ) Position ( -7.35 3.2 1.26 )
  Rotation ( 0 90 0 ) Size ( 0.5 0.3125 0 ) Resolution ( 1280 800 )
  Surface ( Glass ) RefreshRate ( 0.05 ) )`.

## Built (2026-12-02)

As designed:
- **Lua environments:** the RmlUi Lua plugin's patch (its README lists it);
  `tsre-device.lua`'s two functions in `_G`; the guide's Lua section.
- **Touch:** `RouteDisplays::touchedAt` (the document's squares drawn in the
  last frame, the nearest the ray meets), the cursor's ray from the view as
  drawn (`viewRay`: the projection with the view's zoom, then the camera's
  matrix), the game view's mouse while a walking look lasts
  (`walkLookMouse`); the pointer let go as the look begins, captured again
  as it ends (if it was).
- **E:** at the display (`DisplayFocus::on`) its press goes to the document
  at once; a tap's release follows; held 250 ms, the release goes, then out.
  In a cab, the mouse over another display as E goes down: a tap goes there.
- **Nebula:** `appdata/0.7/ui/displays/nebula.rml`, `.rcss`, `.lua`, made from
  the user's files by the work folder's `make_tsre_copy.py` (every change
  listed there); the browser preview in `extra/nebula-preview` (their
  `build.py`, reading TSRE's copy; `rmlshim.js` with a `NowText`).
- **`real`** in `displayupdate`'s parameters; the guides (English, Polish;
  the HTML editions' existing sections: they were already behind the
  Markdown, without its "Looked at closer" and shared documents).
- **Found:** task 12's display stencil on QRhi was made after the pass that
  describes it; Vulkan picks a depth-stencil buffer's format as it is made,
  so the pass had no stencil and no mask worked in the game (the displays
  suite and display-render make theirs first, so they passed; task 12's
  live picture was too small to show it). The buffer is now made first
  (`RhiRenderer::drawUiTextures`).

### 5. E let go on the way out (the user's, 2026-12-02)

"If he stops before animation finishes, he ends with a 'broken' state. Not
at the display, not out ... if stopped [under] 30 % of the animation,
camera goes back to display, of above, goes to out (like esc does)."
- Let go under `DisplayFocus::OutCommit` (0.3) of the way out: back to the
  display (`Return`, eased); at or over it: on out to the head (`Back`, as
  Esc). No more resting part way.
- How far out follows E's time held past the tap (`outHeld`), not the
  frames: on this machine a frame took 0.9 s and carried a 0.4 s hold past
  30 %. Held with no frame between (a slow one), the release decides by the
  time held, not as a tap typed.
- The capture harness: `["hold", key, ms]`, a key held that long with no
  frame between.
- Checked: displays 103 (the way out, let go half way: on out; a fifth of
  the way, under a 2 s frame: back); live on EUROPE1 (`hold` E 400 ms: 0.1
  of the way, back at the display; 1,000 ms: 0.5, on out to the walking
  view; `TSRE_CAB_LOG` logs each let-go's share and choice).

## Checked (2026-12-02)

- displays 103 (+3: the environments), on QRhi's OpenGL (offscreen) and
  Vulkan (lavapipe, Xvfb); rmlui 44; built all, ctest 11/11.
- Our documents (the 74 display-render case files and the 9 examples): all
  1,259 pictures the same, byte for byte, as main's build before this task
  (the clip masks branch with main merged in, e530a66d).
- Nebula (display-render): the opening (the three adverts, the crash, the
  boot), the desktop, a tap on the dock (the terminal), `neofetch` with its
  lines indented, the run's clock in the top bar.
- Live (QRhi on Vulkan; EUROPE1, `homestre.act` at 11:48, the work folder's
  scratch root): walking at station1's west building, the view aimed at the
  screen 3.5 m away, E: looked at; the opening played; the mouse over the
  dock's terminal, a tap: the terminal opened; `neofetch` typed (its E's
  the document's) and Return; the terminal's lines clipped to its window.

## Notes

- station1's platform has no collision here: walking stands on the terrain
  beside it (1.7 m lower), so the test aims up at the screen.
- A tap without a hover first can miss: the dock's icons rise as they are
  hovered, and RmlUi's `click` needs the press and the release on one
  element. A mouse hovers first; the capture moves over the icon first.
- Nebula's opening is about 17 s of its own time, ticked at most 0.1 s a
  redraw (the user's design): on a slow machine it takes longer.

## Checks (planned)

- The displays suite: two documents defining the same global function each
  calling their own; `_G` shared; `display` read; the device template's
  touch (its game) as before.
- rmlui; the 74 display-render case files and the examples: the same
  pictures.
- Live (the capture harness, EUROPE1): walking to the screen, E, a tap on
  the dock (the terminal opens), `neofetch` typed and Return, E held out;
  the snake played with the arrows.

## Left (not in this task)

- `Unique ( )` in an `.sd` block: a document per placed object (later).
- Replaced textures in the world looked at and touched.
- Shader gradients (`linear-gradient`), the next drawing task.
