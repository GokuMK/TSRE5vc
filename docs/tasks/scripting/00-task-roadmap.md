# Scripting Task Roadmap

This folder holds the tasks for Lua in TSRE and for RmlUi, the HTML/CSS-like
UI library scripted with Lua. Both are put in once and shared: the game UI,
cab displays, loco scripts and advanced signal scripts (the driving
roadmap's decisions of 2026-10-17 and 2026-10-24) all build on them.

## Execution Order
- [x] `01-lua-and-rmlui-foundations.md` (merged into main 2026-10-26: the
  Lua runtime, RmlUi, each renderer's UI drawer, the play HUD as a
  draggable document scaling with the view, images through TexLib, the
  input router with keyboard focus and actions for a gamepad): Lua 5.5 and
  RmlUi 6.3 vendored, no other new dependency (RmlUi's fonts through Qt,
  not FreeType); the Lua runtime (`src/tsre/script/`): one state per
  thread, a sandbox, time and memory limits, state tables saved and
  restored; RmlUi in TSRE (`src/tsre/ui/`): drawn by each renderer's own UI
  drawer over the finished frame, Lua in documents, data from the ridden
  train; first use: the play mode HUD as an RmlUi document.
- [x] `02-displays.md` (the user's, 2026-11-01; merged into main with task
  03, 2026-11-03): RmlUi documents drawn into textures on shapes, defined
  in the `.sd` (a texture replaced or a square anchored to a matrix):
  station and platform displays (clocks, departures and arrivals, the next
  trains), the platform found from the nearest platform line, shared
  textures; trains' displays; textures freed out of view; the user guide.
- [x] `03-car-data.md` (the user's, 2026-11-02; merged into main with task
  02, 2026-11-03): car numbers
  from the consists' UiDs, a timetable's `#tsre.cars` row overriding them
  (number and tags per vehicle); `train.cars` for Train displays, a `Car`
  input (a document per car), `Eng` reserved; the consist editor keeping
  UiDs (Renumber Cars), the timetable window's Cars table and tags picker;
  a platform's next trains (`trains`, the first two with their cars).
- [x] `04-ui-lua-memory.md` (a build.10 log, 2026-11-05): long drives
  still filled the UI's Lua state, without a leak: Lua's incremental
  collector fell behind the frames' short-lived userdata with finalizers.
  Fixed on `fix/ui-lua-memory` (generational collection, a 16 MB
  backstop), merged into main 2026-11-05 (`56b56f84`).
- [x] `05-module-load-deadline.md` (the user's report, 2026-11-11): after
  tasks maszyna 05 and 06 the ET22's script failed to load on CMK (nothing
  reacted): its 18 modules were read and compiled inside the load's 100 ms,
  and cold files on Windows took most of it. Fixed on
  `fix/lua-load-deadline`, merged into main 2026-11-11: `require`'s
  reading and compiling given back to the deadline, a failed module no
  longer "requires itself", each script's load time logged. Found
  alongside: a MaSzyna electric on a route without `MaxLineVoltage` never
  closed its main switch; decided in task maszyna 07's merge (`8c3d8284`):
  it runs on 0.95 × its MaxVoltage, as ENG locos run.
- [x] `06-lua-cost-windows.md` (the user's, 2026-11-11): a loco's step
  cost 2 to 3 times Linux's on Windows. On `feature/lua-watchdog-windows`,
  merged into main 2026-11-11:
  the watchdog on Windows (driving task 02, open question 6; 1.13 to 1.44
  times faster) and `require` finding a loaded module by its name before
  the file system (the ET22's motor module required every step: 44 % of
  its step); the ET22 125.5 to 49.0 µs a step, `electric.lua` 75.2 to
  20.8. Next by gain: the values' copy, the scripts' per-step tables and
  strings, an allocator.
- [ ] `07-cab-displays.md` (design 2026-11-28, from task maszyna 08's
  decisions of 2026-11-27): displays on the ridden 3D cab's model (S and
  `.e3d`), `Input ( Eng )` from the loco script's `display` table,
  `E3dShape` texture overrides, and touch: a click on a display goes to
  its document (the user: a core feature, built here). Was the Later item
  "Cab displays"; CVF screens and ETCS stay later. Steps 1-4 built and
  merged into main with task maszyna 08 (2026-11-29): the ridden cab's
  displays, squares on `.e3d` cabs, `Input ( Eng )`, touch, named frame
  keys, the `pyscreen:` binding, `sun`, a document load's own Lua limit;
  step 5 (the guide's examples) once the format settles.
- [ ] `08-device-template.md` (design 2026-11-28, the same decisions): a
  shared template in TSRE's appdata for a device starting (BIOS, boot
  loader, the system's messages, a splash), each display then its own
  app; loaded by name when the UI starts, no new root. Steps 1-2 built
  (2026-11-28, `feature/maszyna-screens`): `tsre-device.rml`, the start's
  steps by `device.on_for` at a timescale, the power from `cabPower` or
  `Power ( name )`, five presets, the display-render tool. Merged into
  main with task maszyna 08 (2026-11-29).
- [x] `09-platform-light-board.md` (the user's, 2026-11-28; built on
  `feature/light-board`, merged into main 98f0dfca 2026-11-29): OR_PSK's
  `tablicaswietlna_2.s` at Zawiercie, four squares (the next train, the
  stations on its way, an analog clock at the track's end);
  `platform_number` and `edge` read from platform names (the first number
  and the second); `row.stops`, a row's stops after this one. Left: the
  guide's sections, long lists scrolled, the redraws' cost measured.
- [x] `10-display-focus.md` (the user's, 2026-11-30; built on
  `feature/maszyna-screens`, merged into main 2b3ecc11): E on a display (under the mouse in a cab, aimed
  at while walking) takes the camera in front of it (60 % of the view's
  width); E held moves out gradually, Esc back; the display looked at
  gets the keys; E on a cab's clickable control uses it.

- [ ] `11-view-surfaces.md` (the user's, 2026-11-30; the go the same day,
  on `feature/maszyna-screens`, merged into main 2026-11-30): view
  surfaces, a texture the renderer
  draws a view into, shown where displays are: cameras (monitors) and
  mirrors (reflections), `ESD_TSRECamera` and `ESD_TSREMirror` in `.sd`,
  `View` in display blocks, `view:` pictures in documents; the survey
  (`extra/view-surfaces`); the views drawn by renderer task 53 (in main;
  placeholders only with `TSRE_VIEW_SURFACES=placeholder`). Content: MaSzyna's mirrors (with
  their glass's outlines) and the Impuls's cameras as a set, the Impuls's
  monitor in the user's assets (not applied). Left: the Elf's camera box,
  OR_PSK's mirrors, mirrors found at load (with shapes task 19's hook),
  route cameras.

- [x] `12-ui-clip-masks.md` (the user's go 2026-12-02, "qrhi first"; built
  on `feature/ui-clip-masks`, merged into main ea90fc68 2026-12-02): RmlUi's clip masks (content
  clipped inside a transformed or rounded element), task 01's left-out;
  found with the user's Nebula desktop, a display stress test. QRhi, then
  OpenGL; a display's texture gets a stencil only when its document needs
  one; each mask a stencil value of its own (no clear for each). Our
  documents' pictures unchanged. With it, `TSRE_DISPLAY_LOG` (a display's
  redraw cost).

- [x] `13-nebula-route-display.md` (the user's go 2026-12-02; built on
  `feature/nebula-display`, merged into main 640856ae 2026-12-02): a Lua environment per document
  (documents' globals their own; `tsre-device.lua` shares its two through
  `_G`); the mouse on a route display looked at while walking; E typed
  while looking (held: out); the user's Nebula desktop as TSRE's shared
  `nebula.rml` (an ad board crashed onto its desktop), shown on EUROPE1 for
  the test; `displayupdate`'s `real` seconds. Fixed with it: task 12's QRhi
  display stencil (made after its pass: no masks on Vulkan in the game).

- [ ] `14-display-share.md` (the user's go 2026-12-03, part 1; built on
  `feature/display-share`, part 1 merged into main 343edba2 2026-12-03):
  which displays share a document. Part 1, an
  `.sd` block's `Share ( Object | Station | Platform | Train | Car | Route )`
  (it only splits the input's own pooling; without it, as before). Part 2,
  a proposal left open: a placed object's display group in the W file
  (`TSREDisplayGroup`), its documents sharing one Lua table
  (`display.group`, the "station computer").

- [x] `15-ui-gradients.md` (the user's go 2026-12-03, "Do 1 and 2
  gradients"; built on `feature/ui-gradients`, merged into main 5abbad52
  2026-12-03): RmlUi's shader
  gradients, `linear-gradient`, `radial-gradient`, `conic-gradient` and
  their `repeating-` forms, drawn by both UI drawers (OpenGL and QRhi) as
  RmlUi's own GL3 backend draws them. Our documents' pictures unchanged.

- [x] `16-fonts.md` (the user's go 2026-12-03, after the font research;
  built on `feature/fonts`, merged into main d5645e8a 2026-12-03): kerning from GPOS (the legacy
  `kern` table for fonts without), glyphs filled by the nonzero rule,
  fallback faces (`fonts/fallback`: DejaVu Sans, Noto Emoji), italic drawn
  (Noto Sans' own, other families' upright faces slanted), and 19 more font
  files: Liberation Sans and Serif, DejaVu Sans, DINish (and Condensed),
  DSEG7 and DSEG14, Doto, PxPlus IBM VGA, Pixellari, Noto Emoji.

## Later (other tasks, to be laid out)
- **The models' messages to the UI** (task 04's "Later"): a frame's
  messages as one list, `train.messages`, instead of an event each;
  `sound` triggers apart.
- **RmlUi on its own thread** (the user, 2026-11-02: an important future
  task, unavoidable as cab displays may become complex; the first
  releases keep RmlUi on the GUI thread, which renders). All of RmlUi
  moves together, as it is one global instance shared by the HUD, the UI
  drawers and the displays: a UI thread owns RmlUi and its Lua state,
  updates the documents and builds their draw lists; the render thread
  only uploads and draws finished lists (double-buffered in both
  renderers' UI drawers, which today hold the live list and its release
  queues). The documents' inputs as snapshots (`SimulationFrame` is one
  already); the HUD's mouse and keyboard posted to the UI thread (a frame
  later); TexLib's image checks made thread-safe. Loads, Lua and
  `ReleaseRenderManagers` then leave the frame. To be done with the
  shared render interface for displays (task 02's open items).
- **Fonts and documents' file access** (design 2026-11-03, in task 02's
  "Fonts and file access"): documents' paths kept to their folders, the
  include roots (`[[Trainset]]` ...) and `[[Route]]` (in the includes
  too), no `..`: built 2026-11-03 on `feature/file-access`, merged into
  main (c01e0d41), font files opened only by TSRE. Kerning from `GPOS`
  and more fonts: task 16. Left: content's fonts in `DISPLAYS/FONTS`,
  loaded by TSRE (not `@font-face`), TSRE's own staying in
  `appdata/<version>/ui/fonts`.
- CVF screens and ETCS (task 02 left them out with the cab displays,
  which are task 07 now).
- Loco scripts on the simulation's Lua state (driving tasks, after the
  vehicle definitions).
- Advanced signal scripts in Lua (MSTS `sigscr` stays on its own
  interpreter).
- Game menus and dialogs in RmlUi; RmlUi's layers (`filter`,
  `backdrop-filter`, `mask-image`, `box-shadow`) when a document needs
  them; clip masks are task 12, shader gradients task 15.
