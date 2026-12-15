# Task 55 - World cells: the static world baked into 256 m cells

Status: merged into main bd16861c 2026-12-08 (the user's go: "enable
feature by default both for secondary and main render and merge with
main"), on by default: 128 m cells, the main view's beyond 1,024 m
(`TSRE_CELLS=0`, `TSRE_CELL_MAIN=0`, `TSRE_CELL_SIZE=256` to go back; below
"On by default"); branch and worktree kept. History: steps 0 to 4 built and measured on `feature/world-cells` (worktree
`../TSRE5vc-world-cells`), 2026-12-04, the user's go ("start with 0 and then
1 ... Then do 2-5"); step 1 on its own branch `feature/worker-tiles` (task
[world tile-streaming](../world/tile-streaming.md), item 1), merged into this
one. Off by default then (`TSRE_CELLS=1`). Results under "Built and
measured". Night textures and the light kind in the vertex
built 2026-12-05 (283b6461, the user's choice "A", "10th float"); stage
two's upper bound measured (both below "Left, and found"). Baked objects
gathered all round again (2026-12-05, the user: "go back to 300"). Stage
two's prototype built and measured 2026-12-05/06 (the user's go: "if all
clear, build the prototype"): the main view draws cells beyond 1,024 m
(`TSRE_CELL_MAIN`), 1.35 ms less a frame route wide; levels at a distance
left (below "Stage two prototype"). Objects to 5 km measured 2026-12-07:
2.8 ms less with the main view's cells; a leak in the layers' build found
and fixed. Measured on the Deck 2026-12-07, and the cells' per-frame work
made to follow what changes, not the cells held (below "On the Deck").
On by default since 2026-12-08 (the user, after the review of the Deck's
commit: "enable feature by default both for secondary and main render and
merge with main"): 128 m cells, the main view's beyond 1,024 m (below "On
by default"). The design and the user's answers follow.

Related: [task 40](40-cpu-frame-cost.md) (the processor's frame at
Prudnik; its part 4 noted static batches per cell), [task 52](52-ride-stutter.md)
(the Zabrze cab ride: tiles arriving, the cube's CPU),
[task 53](53-view-surfaces.md) (mirrors and cameras drawn from the cube's
gather), [task 17](17-environment-map.md), [task 37](37-vegetation-shadows.md)
(impostors, cached shadow maps), [task 43](43-idle-time-uploads.md).

## Built and measured (2026-12-04)

### What is built

- **Step 0, the baseline**, from main's code (the worktree before any
  change; no images): the frame log's draw calls by phase (shadows, cube,
  reflection, views, the view) and, after step 3, the cube's and the
  reflection's by producer (terrain, world, trains) and cell
  (`env_*`, `refl_*`); `scripts/null-measure.sh` (a capture spec on QRhi's
  null backend with fixed settings: shadows, the cube at 2 faces a frame,
  256 px, 300 m, the shaded water with its reflection, lamps, procedural
  track `Enabled`), `scripts/frame-log-stats.py`; the capture harness's
  `runPaints` now rides the view's train (it never did: only `runLive`).
- **Step 1, world tiles on a worker**: see
  [tile-streaming](../world/tile-streaming.md), item 1.
- **Step 2, the bake** (`src/tsre/world/WorldCells.cpp`): each frame the
  loaded tiles' 256 m squares within reach of the camera (the cube's object
  distance or the water's 500 m, whichever is farther, and a cell) are
  asked for, nearest first. The main thread takes each cell's objects:
  static shapes, gantries, collision objects and MSTS track shapes, not
  animated (`WorldObj::animates`: the Animate flag, signals, level
  crossings, car spawners), not repainted, not drawn procedurally
  (`TrackObj::drawsProcedurally`), not being edited; each object's shape
  file, texture folder and matrix in the cell's space. Two workers bake
  (`QThreadPool`): each shape's last level read once and shared
  (`ComplexShape::readBakeShape`, S files; positions, normals, texture
  coordinates, as its packets draw them; at most 256 MB kept), objects with
  displays, emitters or clock hands left out; the vertices in the cell's
  space (VNTA: the alpha float holds the vertex's layer, vegetation flag and
  surface), grouped by array page. Each texture becomes a layer once,
  shared by the cells and counted: read as TexLib's loaders read it (ACE,
  DDS, images), scaled to 128 x 128 (a non-square one stretched), every mip
  to 1 x 1, BC3 (`DxtCodec`); a texture that fails is a grey layer.
  `TSRE_CELL_STATS=1` logs each cell asked for (what was left out and why)
  and baked (objects, triangles, MB, layers, worker ms), and the sums every
  10 s.
- **Step 3, drawn by the secondary views**: the layers go into array pages
  (`RhiTextures::createLayerArray`, BC3, 1024 layers a page, 21.4 MB; at
  most 64 layers uploaded a frame), each cell becomes one mesh and an item
  per page it uses (`RenderItem::Material::cell`), pushed each frame as
  views-only (`RenderQueue::setViewsOnly`: no shadows, no sky enclosure).
  The objects of a ready cell are marked (`WorldObj::cellBaked` ->
  `RenderQueue::setCellBaked`); `QueueRenderer::drawnInView` leaves them out
  of the secondary views (the cube, the water's reflection, the cameras'
  and mirrors' views) and leaves the cells out of every other view (the
  main view, shadow maps, lamp maps). The cell program is the cube's lit
  program with `TSRE_CELL`: the base texture a `sampler2DArray`, the layer
  and the cut from the vertex (opaque; alpha-tested at 0.51; blended cut
  at 0.9, the shadow casters' rule), the depth pre-pass not used. Marked
  objects were gathered only to 150 m behind the camera here; gathered all
  round as every object again since 2026-12-05 (task 53's distance; the
  measurement under "What else uses objects beyond 1,024 m"). QRhi only: the OpenGL renderer draws as before.
- **Step 4, made and freed as the camera moves**: cells beyond reach and two
  cells are freed (their layers counted down, a page's slot taken again);
  a cell is baked again when one of its objects changed (`changedAt`) or was
  deleted (`Tile::deleteObject` -> `WorldCells::changed`), its objects drawn
  as before meanwhile; an object being edited stays out and its cell is
  baked again a second after the edit; a bake's serial drops an older bake
  of the same cell. `TSRE_CELL_NEAR=<m>`: cells nearer the camera than that
  not drawn, their objects drawn (one radius around the camera, not per
  view). Leaving the route clears everything.
- **Switches** (developer options): `TSRE_CELLS=1` (on by default since
  2026-12-08: `TSRE_CELLS=0` off), `TSRE_CELL_SIZE` (128, 256, 512, 1024;
  256 then, 128 since 2026-12-08), `TSRE_CELL_REACH`, `TSRE_CELL_NEAR`,
  `TSRE_CELL_DRAW=0` (bake only), `TSRE_CELL_STATS=1`,
  `TSRE_CELL_PAGE_LAYERS`.
- **Tests**: suite `world-cells` on PRUDNIK (a shape's last level read;
  the 36 cells around its heaviest tile baked and drawn without a renderer,
  4,919 of 4,919 objects, 690,050 triangles, 775 layers; an edited object
  dropped, left out while edited, baked again once settled; a deleted
  object's cell baked again; far cells freed; nothing left after clearing);
  suite `world-tile-loading`; the build of `all`.

### Measured

This machine, Release, QRhi's null backend (the renderer's CPU without a
GPU: gather, culling, recording; no GPU numbers), `scripts/null-measure.sh`;
results in `~/world-cells`. Medians, ms and draw calls.

Prudnik's freight station (`cpu-profile-prudnik.json`, still, the last 50
of 150 frames; the first two rows run back to back after the light-kind
fix below, the others before it, when a cell drew about a third as many
items: 23 cell draws in the cube against 64, 15 in the reflection against
45):

| | cube | its draws (world) | reflection | its draws (world) | gather | main view |
| --- | --- | --- | --- | --- | --- | --- |
| cells off | 5.2 | 2,473 (1,262) | 6.6 | 3,977 (2,566) | 9.9 | 14.0 |
| cells 256 m | 3.5 | 1,326 (178, 64 cells) | 2.8 | 1,553 (142, 45 cells) | 8.3 | 10.5 |
| cells 128 m | 3.0 | 1,372 (161, 38 cells) | 2.7 | 1,564 (153, 29 cells) | 6.7 | 8.4 |
| cells off, cube 1 km | 9.0 | 3,108 (1,891) | 7.4 | 3,979 | 11.2 | 14.6 |
| cells 256 m, cube 1 km | 3.5 | 1,404 (187, 36 cells) | 2.9 | 1,525 | 9.4 | 12.6 |

The cab ride through Zabrze (`ride-zabrze-prudnik.json`, train 248, 300 s,
the moving frames):

| | cube | its draws: world, trains, terrain | gather | main view |
| --- | --- | --- | --- | --- |
| cells off | 5.4 | 3,656: 1,476, 1,531, 273 | 4.7 | 12.7 |
| cells 256 m | 4.0 | 2,282: 100 + 22 cells, 1,571, 274 | 4.8 | 12.0 |
| cells 128 m | 4.0 | 2,300: 118 + 38 cells, 1,569, 273 | 4.8 | 12.0 |
| cells off, cube 1 km | 6.9 | 4,682: 2,632, 1,594, 278 | 5.2 | 12.1 |
| cells 256 m, cube 1 km | 4.1 | 2,335: 170 + 47 cells, 1,602, 278 | 4.8 | 12.0 |

What the cells hold (the ride, `TSRE_CELL_STATS`): at 256 m and the cube's
300 m (reach 756 m) 57 cells drawn at once, meshes 30.1 MB, 608 layers in
one page (21.4 MB); over the ride 144 cells baked, 4,269 of 4,271 objects,
772,111 triangles, 7.7 s on the workers (6.3 s of it the layers). At 128 m
122 cells, 20.6 MB, 443 layers. With the cube at 1 km (reach 1,256 m): 120
cells, 41.3 MB, 844 layers, one page; 1.0 M triangles baked in 10.2 s. A
dense cell at the freight station: 197 objects, 30,044 triangles, 3.1 MB,
86 ms on a worker (46 of them its new layers). The shapes read: 13 to 17 MB.

- **The objects' share of the secondary views drops by about 85 to 90 %**:
  the cube's world draws 1,262 to 178 (64 of them cells) at the freight
  station, 1,476 to 122 on the ride; the reflection's 2,566 to 142. The
  CPU: the cube 5.2 to 3.5 ms, the reflection 6.6 to 2.8 ms at the station;
  the cube 5.4 to 4.0 ms on the ride.
- **The cube at 1 km costs less with cells than today's at 300 m** (3.5
  against 5.1 ms at the station, 4.1 against 5.4 on the ride); without cells
  9.0 and 6.9.
- **128 m cells bring nothing over 256 m**: the same CPU, more draws, a
  smaller mesh total (finer reach). 256 m kept.
- **The gather and the main view at the station**: 9.9 to 8.3 and 14.0 to
  10.5 ms, the draws the same (7,821): the marked objects gathered only to
  150 m behind the camera, so fewer instances culled and ordered (task 53's
  all-round gather; that part 0.4-0.8 ms by the later measurement, and
  gathered all round again since 2026-12-05). On the ride (few objects behind the cab) the gather
  and the view stay alike.
- **What is left in the secondary views** is not the static world:
  - trains: 1,531 of the cube's 3,656 draws on the ride (the ridden
    freight's wagons in every face), per object;
  - terrain: 270 draws in the cube, 586 in the reflection (the detailed
    tiles), and about 900 in the cube's other producers at the station
    (the distant terrain, gathered with the overlays, sky and water).
- **Images** (lavapipe, `~/world-cells/images`): the freight station's
  main view the same but for single pixels (PSNR 65 dB outside the cube's
  preview: it draws as before; what reads the cube may shift a pixel); the
  cube's faces (the preview, 256 px) alike, the track textures coarser at
  128 x 128 (PSNR 29 dB within the preview). At Zabrze (the ride's view at
  34.7 s; the main view PSNR 60 dB) the first cells drew the trees dark:
  their foliage (light materials -9, -10) lit by its normals. Fixed: a cell
  has an item per page and light kind (lit, foliage, unlit, half bright),
  lit as the shapes' packets of that material (`MstsMaterials::applyLight`).
  Left: the track. A cell draws the track shapes' last level, whose bed
  texture paints dark sleepers; the cube today shows only ballast near the
  camera (the main view rails and sleepers). Files:
  `~/world-cells/images/` `freight-cells-{off,on}.png`, `cube-off-on.png`,
  `zabrze-cells-{off,on,on2}.png`, `zabrze-cube-off-on2.png` (after the fix).

### Left, and found

- **Next levers for the secondary views**: trains (a lower level or no
  ridden train in the cube's faces), and terrain (the cube draws the
  detailed tiles to 1 km and the distant patches).
- **Procedural track**: off for these measurements; with superelevation
  most of the track (the user). Its geometry is made on the main thread and
  dropped after upload: the bake needs the generators on a worker or a kept
  copy.
- **Second stage**: the main view's distant scene beyond 1,024 m from the
  cells (the user's next step), needing a change at 1,024 m that does not
  show (layers' mips as the user's setting makes the shapes'); its upper
  bound measured under "Stage two", night layers built.
- **Not in cells yet**: glTF and e3d shapes (S files only), MSTS specular;
  seasons' textures are taken at bake time, a season change does not bake again;
  objects placed after a bake are drawn as objects until their cell is
  baked again; the near radius is one radius around the camera, not per
  view.
- **Objects behind the camera beyond 150 m were not gathered** once their
  cell was ready (no shadows from behind, not in a lamp map drawn then):
  gathered all round again since 2026-12-05.
- **Layers**: 6.3 s of the ride's 7.7 s of baking is decoding and encoding
  textures; files' own mips (a 128 level read directly) would cut it.
- **Hardware**: the GPU cost (one larger mesh a cell, BC3 arrays) to be seen
  on the Deck; nothing here measures it.

## Night textures, the light kind in the vertex (chosen 2026-12-04, built 2026-12-05)

The user's choice (2026-12-04: "A is our choice as recommended"), with the
light kind moved into the vertex; storage (a), the tenth float ("Ok, 10th
float then. If nothing to agree, proceed."). Built on
`feature/world-cells` (283b6461); the design as chosen, then what was
built and measured.

Not a swap of day layers for night ones at dusk, as MSTS and Open Rails
draw night textures: TSRE draws the night texture as emitted light over
the lit day texture (task 35; the user: "day is treated as diffuse and
night as emissivity than just replacement"), so a cell carries both.

- **Night layers**: the night textures of shapes with the night bit
  (0x100 of `ESD_Alternative_Texture`, found by `NightTextures::find`)
  become 128 x 128 BC3 layers in a night array of their own (its own
  pages, smaller than the day ones), shared by the cells as the day layers
  are, bound to `uNightSampler` as an array in the cell variant.
- **In the vertex**: each vertex names its night layer (or none) and its
  light kind, so a cell draws one item per page again (at the freight
  station about 23 cell draws in the cube instead of 64, 15 in the
  reflection instead of 45: the counts before the light-kind split). The
  shared shader code reads `enableNormals`, `colorBrightness` and
  `materialVegetation` as uniforms (`StandardFog.vs/.fs`,
  `ShadowSampling.glsl`, `PbrShading.glsl`); in the cell variant they
  become plain variables set from the vertex at the start of `main`.
- **Self-lit** (-8, -11: `nightFromDay`): the night layer is the part's own
  day layer, shown at all hours as the shapes show it (`unlitScale`; -11 at
  `MstsMaterials::nightStrength`).
- **Shading**: as the shapes': the brighter of the lit day texel and the
  night texel times `nightScale` (`nightEnclosedScale` under cover), the
  glow where the night texel is brighter than the day one.
- **When**: night layers built while night textures are wanted (the sun
  below 20 degrees, released above 23, as the shapes hold theirs). Built:
  a cell's items get their night page only once all the cell's night
  layers are in (a reused layer's old texels never show); until then the
  cell draws its lit day textures, as before.
- **Storage (open)**: (a) a tenth float a vertex, a new layout (VNTA and
  one: an entry in `Mesh.cpp` and in `RhiRenderer.cpp`'s
  `layoutAttribute`), 4 bytes more a vertex (the ride's 30.1 MB of meshes
  about 3 MB more, the 1 km cube's 41.3 MB about 5), room for more
  (specular); or (b) packed into today's float: day layer, night layer,
  surface and light kind in 24 bits, the float's exact limit: no memory,
  but full, and a page capped at 1,024 layers.
- **Cost (estimates, to be measured)**: PRUDNIK has 1,078 of 5,695 `.sd`
  files with the night bit and 1,853 files in `TEXTURES/NIGHT`. If a fifth
  to a third of the ride's 608 layers have night ones: 120 to 210 night
  layers, 3 to 5 MB, 1 to 2 s on the workers at dusk (about 10 ms a
  layer). No draws added (fewer, the light kind in the vertex); by day no
  GPU cost (a uniform branch); by night one more texture read for the
  fragments of parts with a night texture.
- **Lamps' glow discs** (read in the code, no capture): `gatherLights`
  ignores the cell flag, so baked objects' lamps still light every view;
  their discs are queued under the object's cell flag and are likely
  missing from the secondary views. A night capture first; if so, the
  discs queued without the flag.
- **Measured by**: night captures (the freight station and Zabrze: cube
  and reflection with cells off, on as now, on with night layers) and the
  null-backend numbers again with the light kind in the vertex.

### Built and measured (2026-12-05)

- **Vertex**: `RenderItem::CELL`, VNTA and `cellNight` (location 14): the
  ninth float layer * 4 + surface, the tenth (night layer + 1) * 8 + light
  kind (lit, foliage, unlit, half bright, self-lit -8, self-lit -11). The
  cell variant sets `enableNormals`, `colorBrightness`,
  `materialVegetation` and `nightStrength` from it (plain variables in
  `StandardFog.vs/.fs` and `ShadowSampling.glsl` under `TSRE_CELL`); one
  item a page (and night page: parts without a night layer join a page's
  item that has one).
- **Night layers**: `BakePart::night` (the shape's night bit,
  `NightTextures::find`), a second layer registry (`acquireLater`,
  `claimAsked`), built on the bakes' workers in eights while night
  textures are wanted, uploaded with the day layers' budget (64 a frame)
  into night pages of 256 layers (5.4 MB, `TSRE_CELL_NIGHT_PAGE_LAYERS`);
  failed ones black. `TSRE_CELL_NIGHT=0`: none (to compare).
- **Lamp discs**: queued without the cell flag, drawn in every view
  (discs are used only without local lights or on OpenGL; with them the
  lamps come from the light gather, which never looked at the flag). Not
  seen in a capture: no disc in view at the freight station.
- **Measuring**: `cells_ms` in the frame log (the cells' main-thread
  time, `frame-log-stats.py` sums it); `TSRE_CELL_STATS` logs the time
  until every cell in reach is drawn and the night counts;
  `TSRE_CUBE_PREVIEW_FACE=<px>` draws the cube preview larger (captures of
  the cube).
- **Suites**: `world-cells` (one item a cell; around Prudnik's heaviest
  tile 184 night layers in 32 of 36 cells, none built by day, all built
  and drawn 1.1 s after night textures are wanted), `rhi-shaders`
  174/174, `shape-complex-gl`, `mesh-store`, `environment-map-gl`,
  `water-gl`, `route-load`, `world-tile-loading`, ctest 11/11.
- **Images** (lavapipe, 23:00, AgX and auto exposure, overlays hidden,
  the cube preview at 170 px a face; `~/world-cells/images/night/`):
  with cells off the cube shows a lit block of flats and a lit roof; cells
  without night layers draw both dark (`cube-big-three.png`: off, cells
  without, cells with); with night layers the flats' windows are back as
  with cells off, a little softer at 128 px; the far roof's small lit dots
  fainter (small windows averaged into the dark at 128 px); thin bright
  edges along some outlines with night layers only, not explained yet
  (`cube-zoom.png`). Cells off is the same image before and after (PSNR
  infinite).
- **CPU** (null backend, Release; medians): the freight station by day,
  the build before and after alternating twice: cell draws in the cube 64
  to 23, in the reflection 45 to 15; the cube 3.0 to 2.7 ms, the
  reflection 2.5 to 2.3 ms; the gather and the main view the same. Runs
  minutes apart differ by 1 to 2 ms in the gather and the main view (the
  machine), so only back-to-back runs compare. By night the night layers
  add no draws (cube 3.5 against 3.3 ms without them, reflection 3.0
  against 2.9 ms: within the noise); 34 night
  layers there, 162 ms on the workers, one 5.3 MB page, 17 of 51 cells
  drawing theirs. The ride: the cube 4.9 to 3.8 ms, 22 cell draws (one a
  cell).
- **Main thread**: the cells' time a frame 0.04 to 0.07 ms (median); the
  ride's 14,515 frames have 6 over 1 ms, all load or jump frames (0.5 to
  2 s each anyway): 22 ms the first frame (the objects of about 80 cells
  taken at once), 8 ms the jump to the train, 13 ms and 8 ms the harness's
  jumps at the end.
- **Until drawn**: every cell in reach drawn 3.0 s after the start and
  1.6 s after the jump to the train (76 and 78 cells waiting); riding,
  20 to 600 ms (one or two cells waiting).
- **By day on the ride**: 135 night layers asked for; 27 built in its
  first seconds (most likely the clock before the timetable's 15:05),
  none after.

## Stage two: the main view beyond 1,024 m, the upper bound (2026-12-05)

The user: "let's made first measurements 1024 vs 3000 to see theoretical
gain first". `core.rendering.objectLodDistance` turned out to be every
view's far plane (terrain, water, the cube, fog: at 1,024 m the water's
reflection went), so `TSRE_OBJECT_DISTANCE=<m>` gathers world objects only
to that distance, far planes, terrain and water as before; the cube (300
m), the reflection (500 m) and the shadows (under 700 m) reach less, so at
1,024 m only the main view loses objects. Cells off, back to back, null
backend (`~/world-cells/step5`):

| | gather | main view | paint | main view's draws |
| --- | --- | --- | --- | --- |
| freight station, objects to 3,000 m | 9.5 | 12.9 | 18.3 | 7,821 |
| freight station, objects to 1,024 m | 7.2 | 9.3 | 14.3 | 6,122 |
| ride (moving frames), 3,000 m | 4.7 | 11.6 | 25.6 | 7,185 |
| ride, 1,024 m | 3.6 | 9.3 | 21.0 | 5,422 |

Objects beyond 1,024 m cost the main view about 1,700 draws (22 to 25 %
of its draws) and 3.4 to 5.8 ms of the gather and the main view together
(the paint 4 to 4.6 ms less). Cells would give some of it back: about one
draw per visible cell, the ring from 1 to 3 km about 380 cells of 256 m,
some 75 of them in a 70 degree view: 75 to 150 draws in place of 1,700.
Not counted: the cells' memory out to 3 km (about 380 cells, 130 to 200 MB
of meshes at the ride's 0.34 to 0.53 MB a cell, likely a second layer
page) and their bakes; simplified far cells (section 8) would cut both.

### What else uses objects beyond 1,024 m (review, 2026-12-05)

The user: "Maybe first review who use shapes above shadow ? Sky
enclosure ? Effects that could be lost, etc." From the code, no captures.

Within 1,024 m, unaffected:

- **Sun shadows**: the caches draw casters to 250, 600 and 1,000 m
  (`renderShadowMaps` ranges); the far map 140 m ahead, 700 m half width,
  reads to about 840 m. Cells start beyond.
- **Sky enclosure** (task 27): the near map 200 m half width (casters to
  300 m), the far one 600 m (casters to 900 m).
- **Lamp shadow maps** (task 46): the nearest 128 lamps, casters within
  each lamp's reach.
- The cube (300 m; 1 km with cells), the water's reflection (500 m), the
  cameras' and mirrors' views (the cube's gather).
- Passes from the main view's depth and colour: ambient occlusion, fog
  and haze, light shafts, motion vectors (static draws: from depth).
- The scene and shadow signatures and the lamp maps' object list: taken
  for every loaded object before the distance test (`Tile.cpp`).
- Editor picking: its own gather (`RENDER_SELECTION`), no cells.
- Objects never baked stay objects at any distance: animated (signals,
  crossings, car spawners), emitters, displays, clocks, repaints,
  transfers, forests, procedural track, glTF and e3d shapes.

Lost beyond 1,024 m unless stage two keeps them:

- **Distant lamps**: glows (the glow splats), their light in the fog and
  their discs come from gathered instances (`QueueRenderer::gatherLights`);
  a lamp without a view distance glows at any distance (a town's lights
  by night). Baked objects with lights still gathered for their lights
  only (no shape draws), or a light list per cell.
- **Procedural track** is not baked: with superelevation most of the track
  stays objects beyond 1 km, part of the 1,700 draws. Their share to be
  measured first.
- **Editor overlays drawn by objects** (pivot points, snapable marks) and a
  selected object's highlight beyond 1 km: gathered as objects while those
  are shown, a selected object not baked.

The change at 1,024 m, as the user's settings make objects (as for mips):

- Texture mips by `core.rendering.shapeTextures.mipmapSource` (and
  mipmaps on or off); anisotropic filtering (the cells' sampler had it
  already: `RhiRenderer::sampler(true, false)`; this line was wrong).
- The level: objects from 1 to about 1.5 km may still draw a level before
  their last (and `core.rendering.lodBias` moves them): a far cell bakes
  the level its objects draw at its distance, by bands, not the last.
- Objects that vanish past their last level: `TSRE_SHAPE_LOD=2` and
  `ESD_TSREDistanceLevelExtension None` (no PRUDNIK `.sd` has it); cells
  draw them to the end of the view.
- Blended parts: objects draw one with binary alpha as alpha-tested at
  0.51 and one without transparent texels as opaque (the texture's alpha
  class, `core.rendering.blendedParts`); cells cut every blended part at
  0.9 (thinner blended foliage and fences). The layer's alpha class at
  bake. The user (2026-12-05): a developer switch for the main view's cells
  (blended parts per object, as objects draw them, or cut in the cell),
  decided by comparing images; past 1 km dropping the blend for an alpha
  cut may do.
- MSTS specular (-6, -7) is not in cells (glints at a distance); the light
  kind's two spare values (6, 7) would hold specular 25 and 750.
- The main view's program: the cell program as it is (corrected
  2026-12-05; the user: the sky enclosure does not reach 1 km, little
  motion there). The cube's programs differ from the main ones only by
  `TSRE_SHADOW_CHEAP` (one tap a shadow map, no near map), and past the
  shadow maps (the far one 700 m around a point 140 m ahead) neither
  samples them. What matters at that distance comes from the view's
  uniforms, the same in both: haze, the clouds' shadow, the terrain's
  shade (hills, past 700 m), the fog's sun, the night layers and their
  glow, the texture bias. The sky enclosure's maps end at 600 m; static
  draws write no motion (the blur takes it from the depth, cells' too).
- A season change bakes nothing again yet.

Found on the way, today's cells (step 4): baked objects behind the camera
are gathered only to 150 m (300 m with the cube on without cells), and
these draw from the same gather:

- **Sun shadows from behind**: only with a low sun (a 30 m building 200 m
  behind throws its shadow ahead of the camera below about 8 degrees);
  the caches are redrawn on a 30 degree turn.
- **Sky enclosure maps**: redrawn by age (60 and 600 frames) or movement,
  not on a turn: after turning round, roofs 150 to 300 m away missing from
  the near map for up to 60 frames (beyond 300 m from the far map, for up
  to 600 frames, already on main).
- **Lamp shadow maps**: drawn once a lamp, again only when the shadow
  signature changes: a lamp first mapped while its casters were behind the
  camera keeps a map without them.

Options: baked objects behind the camera submitted to their reach as
casters only (shadows, enclosure, lamp maps), or those maps redrawn on a
turn. Not seen in a capture yet.

The 150 m was step 4's own (1460b9f7: the old distance before task 53's
300 m all round), not the user's. Measured against all round
(`TSRE_CELL_GATHER_ALL_ROUND=1`), cells on, back to back
(`~/world-cells/step6`): the freight station's gather 0.4 and 0.8 ms
less with 150 m (two pairs), the shadows 0.2 ms less, the main view and
the paint within the noise, the same draws; the ride's gather 0.09 ms
less (4.48 against 4.57 ms), the paint within the noise, the same draws.
The objects it leaves out are culled by every view anyway; it saves only
their gathering, and the maps above draw from that gather.

The user, 2026-12-05: "Ok, go back to 300." Baked objects are gathered as
every other object (`WorldObj::gatherDirectionDistance`: the cube's object
distance all round while the cube is on, else 150 m); `gatherDistance` and
`TSRE_CELL_GATHER_ALL_ROUND` taken out. The three maps above see what they
saw without cells.

## Stage two prototype: the main view's cells beyond 1,024 m (built 2026-12-05)

The user's go (2026-12-05): "Ok, if al clear, build the prototype", with
the level drawn at 1,025 m in every cell ("we could consider putting in
cache LOD at 1025 ... shouldnt be measurable difference"), blended parts
by a switch decided in images, objects whose levels end before 1 km
(interiors) later. Off by default (`TSRE_CELLS=1 TSRE_CELL_MAIN=1024`).

### What is built

- **The main view's cells** (`TSRE_CELL_MAIN=<m>`): ready cells whose
  square lies beyond the distance and starts within the object distance
  are drawn by the main view in place of their objects. Cells are baked as
  far as the main view draws objects (`objectLodDistance`,
  `TSRE_OBJECT_DISTANCE`) and a cell. Decided in `WorldCells::frame`, now
  called before the gather (`Route::pushRenderItems`); the cells pushed
  after it, not views-only for the main view (no caster list takes a cell:
  `QueueRenderer`'s casters leave `material.cell` out). Such an object
  (`WorldObj::cellFar`) gives out only its lights and their discs
  (`StaticObj::pushCellLights`, `ComplexShape::pushLightsAndDiscs`);
  picking draws every object. By night a far cell is drawn only once its
  night layers are in.
- **Levels**: shapes baked at the level drawn at `TSRE_CELL_LEVEL_DISTANCE`
  (default the main distance and a metre, else 1,025 m; 0 the last), by
  `ShapeLod::levelAtDistance` (`level()`'s rule, the LOD bias given); all
  baked again when the bias changes.
- **Layers by the user's mipmaps**: from the objects' own chain
  (`Texture::shapeRgbaLevels`: `core.rendering.shapeTextures.mipmaps` and
  `mipmapSource`, as `applyShapeMipmaps`), each layer level from the first
  chain level whose longer side fits, stretched square.
- **Blended parts** by their texture's alpha at bake, as
  `RenderItem::drawSurface` takes it (no transparent texels: opaque;
  binary: alpha-tested at 0.51 with `blendedParts` 2 and up); a bake waits
  for another bake's layer once its own are built. The partly transparent
  rest: the secondary views cut at 0.9; the main view by
  `TSRE_CELL_BLENDED`: `object` (the default: their objects give out only
  those parts, `RenderQueue::setBlendedOnly`) or `cut[:alpha]` (0.9). The
  cut is the item's `alphaTest`.
- **MSTS specular** in cells: light kinds 6 and 7 (-6, -7).
- **Per frame**: objects looked at for edits only after one
  (`WorldObj::modifications`); cells to bake looked for after a 32 m move,
  every 15 frames or a cell let go; a tile's objects bucketed once for its
  cells' bakes; cells no view reaches not pushed, far cells wholly behind
  the camera not either.

### Measured (null backend, back to back, one binary)

The freight station (`~/world-cells/freight-main.json`, 1,500 frames, the
last 200; `~/world-cells/step7`), ms:

| | paint | gather | main view | cells' own | main view's draws |
| --- | --- | --- | --- | --- | --- |
| cells for the secondary views | 15.28-15.38 | 7.39-7.90 | 9.82-10.22 | 0.04-0.11 | 7,821 |
| and the main view's beyond 1,024 m | 13.38-13.70 | 6.62-6.87 | 7.96-8.53 | 0.17 | 6,751 |
| the same, blended parts cut at 0.5 | 13.38-13.57 | 6.59-6.74 | 7.80-8.26 | 0.17 | 6,693 |

The cells' own time was 0.40 ms before the per-frame changes above. The
upper bound (no objects past 1,024 m) was 3.4 to 5.8 ms and 6,122 draws:
procedural track, objects not baked and the cells' own draws make the rest.

The Zabrze ride (moving frames, two pairs): paint 22.84 to 22.34 and 22.75
to 20.48 ms; gather 4.69 to 4.11 and 4.61 to 4.02; the main view 11.18 to
10.50 and 11.05 to 9.62; draws 10,512 to 9,111.

Route wide (`~/world-cells/route-stations.json`: the stations of
`memory-jumps.json`, 5 m above the ground, three headings each, the last
200 of 300 frames; A B B A, `~/world-cells/step8`). The first heading of
each station was placed before its ground loaded (underground) and is left
out; Zabrze's views did not match between runs; Bedzin's height is in
doubt. Paint (ms) and the main view's draws:

| station | paint | change | draws |
| --- | --- | --- | --- |
| Prudnik | 8.00 to 7.62 | -0.39 | 2,980 to 2,796 |
| Nysa | 7.66 to 7.65 | 0.00 | 2,256 to 2,198 |
| Glucholazy | 5.55 to 5.53 | 0.00 | 1,622 to 1,580 |
| Opole Gl. | 14.97 to 12.83 | -2.15 | 5,849 to 4,773 |
| Kedzierzyn-Kozle | 12.02 to 10.94 | -1.07 | 3,577 to 3,241 |
| Gliwice | 12.37 to 10.60 | -1.77 | 4,555 to 3,843 |
| Katowice | 11.75 to 9.74 | -2.01 | 5,414 to 4,428 |
| Sosnowiec Gl. | 15.25 to 12.96 | -2.28 | 4,283 to 3,618 |
| Bedzin | 15.08 to 12.74 | -2.34 | 3,945 to 3,338 |
| Myslowice | 12.01 to 10.89 | -1.12 | 4,006 to 3,249 |
| route (31 views) | 11.58 to 10.23 | -1.35 | 3,852 to 3,308 |

Route wide the gather 7.32 to 6.09 ms, the main view 5.70 to 4.37, the cube
2.45 to 2.15, the shadows 0.93 to 0.83; the cells' own 0.03 to 0.19. Small
towns in fields gain nothing, cities 2 ms and more.

The freight station's cells to 3 km: 549 cells, 157 MB of meshes, 802
layers, all drawn 2.7 s after the start (24 s on lavapipe). The level at
1,025 m against the last in the secondary views' cells: 456,061 against
428,257 triangles (+6.5 %), 52.2 against 49.0 MB, 34 of 2,064 objects at a
level before their last; the cube's time the same. Layers from the
objects' chain: about 6 to 9 ms each.

The first frame spends 520 to 540 ms (210 with the secondary views' 756 m)
in `TrackObj::useProceduralShape`, which `eligible()` calls for every track
object in reach; inside the start's frame of 2 s either way. No object came
out procedural there (`proceduralMode=Enabled`). A review (read only):
`OrtsTrackProfileCatalog::selectionNames` rebuilt for every object (a
quadratic case-insensitive dedup and a sort of 118 profile ids, an
estimated 0.15-0.45 ms) and unread in Enabled and Superelevation without a
template; the filters' 28 patterns matched for every object of a shape
file; the catalog's load inside the first call. Fixes without a change of
behaviour: an early return after the filter when there is no template and
the mode is not Forced, the names cached in the catalog, the filter's
answer cached by shape file, the catalog loaded with the route. Not done:
the user's word, here or as a tracks task.

### Images (`~/world-cells/images/stage2`)

The freight station 40 m up, four headings, slightly down (lavapipe,
captures in `build/renderer-horizon/PRUDNIK/h-*`): objects only against the
main view's cells, blended parts by objects, cut at 0.5 and at 0.9. 48 to
62 dB against objects only; the differences only in the horizon band (the
cells' objects, `diff-object-*.png`, eight times); at two times not told
apart (`zoom-horizon-0.png`). Blended parts by objects against cut at 0.5:
three pixels at 16 times (`diff-object-cut05-0.png`): past 1 km the cut
does.

One difference: on heading 3 a forest edge at 2 to 3 km stands higher with
cells, over the distant terrain's band (`zoom-streak-3.png`). The level:
with the last level (`TSRE_CELL_LEVEL_DISTANCE=0`) it is as objects draw
it, cells only to 2,700 m change nothing (`zoom-streak-3-diag.png`; rows:
objects, cells, cells at the last level, cells to 2,700 m). Shapes with
levels past 1 km (191 objects within 3 km there) draw their 1,025 m level
at 3 km in cells, their last as objects.

### Objects to 5 km, and a leak (2026-12-07)

The user: main-view cells still questionable (gain against cost; real GPU
tests to come); the processor and memory with objects to 5 km meanwhile.
The route spec with fixed heights (`~/world-cells/route-stations-5k.json`:
memory-jumps.json's less 20, all 44 views 5 m up; Zabrze's ground is not
found at its spot), `objectLodDistance=5000`, `tileRadius=3`; cells off
(A), for the secondary views only (B), the main view's beyond 1,024 m too
(C); A B C C B A, null backend, one binary (`~/world-cells/step9`,
`queue10.sh`). Each station within 0.2 ms of its repeat but three (Katowice
and Sosnowiec in off-2, Sosnowiec in views-2: twice as slow, something else
on the machine), so each view's lower repeat (ms a frame):

| Station | Off | Views | Main | Main against views |
|---|---|---|---|---|
| Prudnik | 9.51 | 8.76 | 8.34 | -0.42 |
| Nysa | 10.90 | 9.22 | 8.67 | -0.55 |
| Głuchołazy | 8.69 | 8.14 | 7.54 | -0.60 |
| Opole Gł. | 22.05 | 18.90 | 15.67 | -3.23 |
| Kędzierzyn-Koźle | 19.08 | 16.39 | 13.73 | -2.65 |
| Gliwice | 16.35 | 14.53 | 12.18 | -2.35 |
| Zabrze | 11.59 | 10.65 | 8.91 | -1.74 |
| Katowice | 15.47 | 13.97 | 11.55 | -2.42 |
| Sosnowiec Gł. | 26.61 | 23.71 | 17.46 | -6.25 |
| Będzin | 25.25 | 22.69 | 16.80 | -5.89 |
| Mysłowice | 20.95 | 19.19 | 14.43 | -4.76 |
| Route (44 views) | 16.95 | 15.11 | 12.30 | -2.81 |

Route wide: gather 12.74, 12.11, 8.53; the cube 5.83, 3.53, 2.55; shadows
1.32, 1.25, 0.81; the main view's draws 4,872, 4,872, 3,951; cells 0.40 ms
on the main thread. The main view's cells save 2.8 ms here against 1.35 at
3 km.

**The leak**: `buildLayer` left each layer's decoded pixels behind
(`Texture` leaves `imageData` to its caller), day and night layers, again
whenever a cell came back in reach: resident memory at the eleventh station
11.2 GB with views only and 20.5 GB with the main view's, 6.1 GB off.
Fixed: freed on every way out of `buildLayer` (the timing above unaffected).

Memory with the fix (`views-fix`, `main-fix`: `TSRE_CELL_STATS`, resident
memory sampled each second, `~/world-cells/rss-run.sh`, `mem-route.py`). On
the null backend buffers are host copies (textures are not), so the
resident memory counts the cells' meshes too:

- Resident at the eleventh station: off 6.1 to 6.3 GB (the stations'
  shapes, textures and tiles kept), views 6.0, main 6.8 GB.
- The cells' own, by station: views only meshes 21 to 85 MB, layer pages
  21 MB, shapes read 12 to 69 MB; main meshes 113 to 540 MB (Sosnowiec,
  Będzin over 500), pages 21 to 64 MB, shapes read 28 to 142 MB (256 MB
  budget). On a GPU the main view's cells take up to 0.6 GB more (meshes
  and pages; night pages not measured, by day); the processor about
  0.15 GB (shapes).
- Bakes with the main view's cells: 11,541 cells and 23 M triangles over
  the route, 820 s on the workers, 89 % of it layers. The cells' main
  thread at most 1.7 s in one frame (a jump's; not split yet: the track
  decision was 0.5 s at 3 km). Stats runs run three times slower (a log
  line per cell), so their times until all cells are drawn are left out.

### On the Deck, and the cells' per-frame work (2026-12-07)

The user's machine (Steam Deck on Windows, QRhi Vulkan) with the user's
profile, its frame cap lifted (shadows; the cube 256 px, 2 faces a frame,
300 m; the water's reflection; procedural track `Superelevation`), 842 x
755, live frame logs and `TSRE_GPU_PASS_TIMES`; runs alternated (A B B A)
unless one each. The kit is on that machine (`C:\dev\tools\tsre-capture\perf`:
`perf-ab.ps1`, `framestats.py`, `camstats.py`, `passtimes.py`,
`viewpasses.py`, the specs).

- **Cells off against main (e2e700ec)**: the GPU the same in four scenes
  (bbb's start view 12.5 and 12.4 ms, the bbb and CMK ET22 rides 17.1 and
  17.1, 19.3 and 19.2, Prudnik's freight station 38.1 and 38.2): the
  `TSRE_CELL` code is all under its define. The CPU within the runs'
  spread (the rides about 0.3 ms more; not looked into).
- **The secondary views' cells** (`TSRE_CELLS=1` against off): the freight
  station 48.0 to 40.4 ms of CPU (the cube 8.6 to 5.7, the reflection 8.6
  to 4.5; their draws 2,434 to 1,195 and 3,558 to 1,455), its image the
  same. The rides barely change: their cubes hold few static objects (bbb
  44 world draws; CMK 220 to 148 and 8 cells; with `Superelevation` the
  procedural track stays objects). The cube's GPU rose (the station 3.8 to
  4.6 ms, the CMK ride 2.28 to 2.47) while the passes it shares the frame
  with fell: whole 256 m cells reach past its 300 m.
- **The Deck's GPU follows its CPU**: in CPU-bound scenes every timed pass
  shortened 15 to 20 % when the CPU did less, the cube's and the
  reflection's too where their work did not change. A pass's own cost is
  its change beyond the untouched passes'.
- **The main view's cells beyond 1,024 m** (3 km, against the secondary
  views' alone): the freight station 40.5 to 34.5 ms of CPU and 35.7 to
  29.3 of GPU (the view's pass by the untouched passes' ratio: the cells'
  GPU work about neutral); by night (23:30) 39.6 to 33.2 and 34.8 to 29.0,
  the far lights and lit windows the same; the cities (Opole Gł., Gliwice,
  Katowice, Sosnowiec Gł., 5 m up, two headings each) 30.9 to 26.3 ms of
  CPU and 25.8 to 23.2 of GPU on average, up to 10 ms less CPU on a heading
  into a city. Images: the horizon band only.
- **The leak's fix** (29e6ee12) on the Deck: private memory after four city
  jumps 8.2 against 11.5 GB with the main view's cells before it; with it
  5.3 against 6.0 (0.3 to 0.75 GB more, not growing with the jumps).
- **128 m cells**: the cube 4.67 to 4.05 ms of GPU and the reflection 3.25
  to 2.88 at the station (the overreach), the rest the same; the main
  view's draws 20 to 226 more (3 and 5 km); memory the same. But the cells'
  own main-thread time (`cells_ms`) tripled: at 5 km 0.27-0.48 to
  0.94-1.51 ms. Not the draws: `frame()` went over every cell held several
  times a frame, and `push()` submitted every far cell in front of the
  camera for the renderer to cull.

Changed (the user's go, 2026-12-07): the per-frame work follows what
changes, not the cells held.

- `push()` walks a list made when the cells' use is decided, and leaves out
  the main view's far cells outside a cone round the camera's direction as
  wide as its frustum's corners and a degree (`setMainView`: the widget's
  field of view and aspect, before the gather; not given, those behind the
  camera as before). The secondary views' cells are pushed all round.
- `frame()`: each cell's use (the main view's, the secondary views') and
  `push()`'s list are decided again after an 8 m move or a change (a cell
  made ready, freed, near or not, its night layers in; dusk and dawn), not
  every frame; the cells waiting for their layers, their night layers or an
  edit to settle are kept in lists; far cells are freed with the look for
  cells to bake (every 15 frames or 32 m); the cells pending only with the
  stats.

At 5 km (one run each, the old build's pair just before): `cells_ms` at
128 m 0.94-1.51 to 0.17-0.38 ms, at 256 m 0.27-0.48 to 0.07-0.16; the main
view's draws as before (within 8, either way), the images the same but for
specks in the moving clouds. 128 against 256 m now: the CPU 0.2 to 1.6 ms
more in single runs (the 1.6 with the view's GPU pass 1.4 ms higher in that
run, equal in the old pair: the runs' spread), the GPU the same but the
cube's and the reflection's, 0.3 to 0.7 ms less each with 128. Suite
`world-cells` passes.

### Left

- **Levels at a distance**: a far cell's objects at the level each draws
  at its distance (at least 1,025 m), the cell baked again once the
  camera moved more than the nearest of its objects' level boundaries
  (only cells holding shapes with levels past 1 km; their objects drawn
  meanwhile). Proposed, not built; the user (2026-12-07): not needed for
  now.
- Meshes: 40 bytes a vertex and no indices (up to 540 MB at 5 km);
  indices or packed normals would make them smaller.
- Cells straddling the object distance draw their objects past it (by
  whole cells); not seen in the images. A per-object cut in the vertex
  shader (its place in the cell packed into the two codes' free bits)
  would follow the objects' rule.
- The track decision's cost (above).
- Objects whose levels end before 1 km (`ESD_TSREDistanceLevelExtension
  None`, `TSRE_SHAPE_LOD=2`; interiors): drawn on by cells (the user:
  later).
- Editor overlays and a selected object's box past the distance; far
  objects no longer cast into the far shadow map (only with a low sun).
- Layers from full size whatever the texture quality setting; a
  non-square texture's levels a level off along its shorter side; without
  shape mipmaps our levels where the GPU makes them.
- The OpenGL renderer draws no cells (nor bakes them since 2026-12-08).
- A jump's frame (every tile loaded at once) about 0.1 to 1.1 s longer
  with the main view's cells at 5 km (1.0 to 4.4 s against 0.9 to 3.3 s;
  `~/world-cells/step9`), partly the track decision's cost (above); rides
  not touched (the cells' main thread at most 1.6 to 6.8 ms in a frame,
  none over 16 ms in about 27,000 moving frames, `step7`).
- **A crash at exit while cells bake** (found 2026-12-15 on tsre-dev in
  task 58's checks; open, for a session of its own). Two of three
  `renderer-capture` runs of 19 views on PRUDNIK ended in a segmentation
  fault after their last image, one of them main's own build (eebf9a25).
  - The stacks: the main thread is in `exit()`, destroying the statics
    (`State::~State`), while a pool thread is still in `bake()`
    (`Shapes::get` in one, `buildLayer` in the other).
  - The cause, from the code: `state()` is a function's static with its own
    `QThreadPool`, and nothing waits for that pool at exit; only `clear()`
    does (a route's end or switch).
  - Closing the window while cells bake should crash too
    (`RouteEditorWindow::closeEvent` only calls `qApp->quit()`); not
    reproduced.
  - Suggested: on `QCoreApplication::aboutToQuit` drop the queued bakes and
    wait for the running ones, as `TexLib` and `SimulationController`
    already connect to it. Textures were also being read (`rgbaLevels`,
    `keepCoverage`) at exit in both: check that pool as well.

### On by default (2026-12-08)

The user, after the review of the Deck's commit (2d28f2c8: no faults
found; the list of cells pushed is made again after every free, and
`frame()` and `push()` run in the same frames): "128 m cell as default
waited on your review, if all good, we can set it to default. If nothing
else important left, enable feature by default both for secondary and main
render".

- `TSRE_CELLS` on unless `0`; `TSRE_CELL_MAIN` 1,024 m unless given (`0`:
  the main view draws objects only); `TSRE_CELL_SIZE` 128 unless 256, 512
  or 1024.
- Where cells cannot be drawn (the OpenGL renderer, no BC3) nothing is
  baked (before: baked and kept, not drawn); `TSRE_CELL_DRAW=0` still
  bakes without drawing.
- The report counted an object's flag byte (3 for a translucent one), so
  `world-cells` read 14,970 of 13,812 objects baked; now the baked ones
  (13,812 of 13,812).
- The suite `world-cells` passes with the defaults (1,974 cells of 128 m,
  the main view's on).
- The merge (bd16861c, no conflicts) checked under Xvfb with QRhi Vulkan
  (lavapipe, cells drawn): ctest 11 of 11; 49 of the app suites on PRUDNIK
  pass (world, tiles, renderer, shapes, textures, simulation, server,
  route-switch; flex skips without its baseline). `shape-animation` (1 of
  1,694: keyed parts at rest at frame 0) and `simulation-route` (3) fail
  the same on main's own build (the explore worktree's, 153337f8);
  `display-render` wants its cases file (not run).

## The idea (the user, 2026-12-04)

"After adding many rendering targets: env cube maps, reflections, mirrors,
shadows etc, cpu handling all those drawcalls can't keep up with the
framerate. Idea: bake objects into world tile cache. Say a grid of 256x256
m. One cell, one drawcall. So, instead of thousands drawcalls we could have
only 100 or so." Lowest shape level, not impostors; alpha test only; made
on load on a worker ("if we don't made yet this worker tile row loading,
should be done first"); made and freed as the camera moves; a tile draws
the normal way until its cache is there; first only for the reflections,
the environment map, mirrors and cameras. The user's own open points:
impostors, procedural objects, animated shapes. Research work on this
software-render machine, measured on Prudnik.

## What is there today

**Where the CPU goes** (the Deck, from tasks 40 and 52):

- Prudnik's freight station: 8,600 objects in 17 tiles, 5,600 in range
  submitting 59,000 packets, 12,000 draws in the main view; the processor's
  frame 26 ms after task 40's parts 1-3. Its profile: the main view's
  passes 33 %, the world's gather 22 %, the water reflection 18 %, an
  environment face 13 %, shadow maps 4 %, terrain 7 %.
- The Zabrze cab ride (task 52): recording the draws 15 ms, the cube's two
  faces 12 ms by the profile's share (6 ms measured by turning it off), the
  gather 6 ms; 16,700 draws in the main view, about 0.9 µs each to record.
- A view costs about its draw count. The secondary views draw per object
  from the main view's gather: the cube's faces (objects to 300 m,
  `core.rendering.environmentMap.objectDistance`, nothing under a texel),
  the water reflection (500 m, half resolution), the cameras' and mirrors'
  views (the cube's limits). Since task 53 the gather holds objects all
  round to the cube's distance for them (+1.1 ms).

**World tiles** load on the main thread, inside the gather:
`Route::requestTile` makes a `Tile`, whose constructor reads the W file,
makes its objects and asks for their shapes (`Tile::load`,
`wczytajObiekty`). Prudnik's heaviest tiles on this machine (Release, the
explore and uilua logs): tile -5417 14865, 2,734 objects, read in 41 ms
and made in 29 ms; -5418 14866, 2,226 objects, 20 + 36 ms. Task 52 saw
frames of 90 to 130 ms when 4 or 5 tiles came in. World tiles are never
freed. Shapes and textures already load on pools (`ShapeLoader`,
`TexLib`'s loaders).

**Shape geometry** is dropped from the CPU once uploaded (`Meshes`: "uploaded
data is dropped from the CPU"). A shape file's triangles can be read again
on any thread: `ComplexShape::readTriangleParts` (task characters 02,
collisions; S files, glTF, e3d; positions only, the most detailed level).

**Content scale**: OR_PSK loaded whole (the uilua log's r12 captures):
4,162 shapes, 3,515 textures (2.6 GB in the library, 1,065 of them
RGBA8), 204 MB of meshes, 71 world tiles.

**Per-instance flags** at submission exist for such a split
(`RenderQueue::setAnimated`, `setShadowDynamic`, `DrawInstance` bits), and
the secondary views all go through `Renderer::renderLayeredView` with a
`LayeredView`.

## Design

### 1. World tiles on a worker (first, the user's prerequisite)

- `Tile::load` in two halves. On a worker (QThreadPool, never std::thread:
  the MinGW rule): read the W file and its sound file and parse them into
  `WorldObj`s (`createObj` and each kind's `set`; each kind's `set` checked
  for globals). On the main thread, the adoption: each object's `load`
  (shape requests, signal and track database links), `checkForErrors`,
  within a time budget a frame (2 ms to start). The tile is `loaded == 1`
  only when adopted, so the gather sees whole tiles, as now.
- The ring ahead ("tile rows"): when the camera enters a tile, the tiles at
  `tileRadius + 1` towards it are requested on the worker, so they are
  parsed before they come into range. The gather never loads a tile itself;
  a jump or the start (the loading screen) still loads at once.
- The editor's paths stay synchronous: `newTile`, `reloadTile`,
  `ensureWorldTile`, route merging, selecting by range.
- World tiles stay loaded, as now (the user: their memory is minimal);
  only the cells are freed.

### 2. The cells

- **Grid:** 256 m squares on the 2,048 m tile, 8 x 8 a tile, keyed by tile
  and square. An object belongs to the cell of its origin; a cell's box is
  the union of its objects' boxes (a bridge or a long platform reaches
  out of its square: coarser culling only). Vertices in the cell's own
  space (floats: under a millimetre at 256 m); a cell's matrix is the
  tile's offset and the cell's origin, as any instance's.
- **What goes in (the first test):** objects that draw the same every
  frame: `StaticObj`, `TrackObj` with an MSTS track shape, `SpeedpostObj`,
  gantries. Left out, drawn per object as now:
  - `WorldObj::animates()`: the Animate flag, signals, level crossings, car
    spawners; clocks;
  - objects with displays (texture overrides, views), repaints (task
    shapes 18) and emitters' smoke (the shape stays out with them at
    first; later baked with their textures as drawn);
  - vegetation (tree impostors, MSTS light materials -9 and -10, forests):
    see Impostors below;
  - procedural geometry (track profiles, dynamic track, telepoles) and
    transfers (decals blended on the terrain): see below;
  - objects being edited (`recentlyChanged`) and the selection pass: the
    pass never uses cells.
- **Level:** the shape's last mesh level (MSTS's last distance level,
  glTF's last `MSFT_lod` mesh level, never its impostor);
  `TSRE_CELL_LEVEL` to try others.
- **Surfaces:** alpha test only (the user), by the shadow casters' rules
  (`RhiRenderer::shadowAlphaCut`, the user's answer 5): blended parts
  (`RenderItem::drawSurface`, after the blend classes) cut at 0.9, glass
  letting the view through, with a MaSzyna part's `alphaKeepBelow`; PBR
  parts at their own cutoff; the rest at the shared cut. Each vertex
  carries its cut in its flags.
- **Inputs:** the bake never reads a `WorldObj`. Its input is a list per
  cell, made once: each object's shape path, texture directory (the
  season's included), matrix in the cell's space and flags. On a first load
  it comes from the worker's own parse, before adoption; after an edit the
  main thread makes it again for that cell.
- **Geometry:** `readTriangleParts` extended into a reader of a chosen level
  with normals, texture coordinates, the texture's name and the surface;
  a cache of read shapes by path and level, shared by the cells (Prudnik's
  masts and track pieces repeat by the thousand), let go least used first.
- **Vertex:** position 3 floats, normal 10:10:10:2, texture coordinates 2
  floats (MSTS repeats them far past 1), texture layer and flags 2 x 16
  bits: 32 bytes; 32-bit indices.
- **Memory:** a copy per placed object (instancing does not apply to a
  bake). Unknown until step 2 counts it: vertices, triangles and textures a
  cell at the levels chosen. A budget caps it (cells past it are not made
  and draw per object).

### 3. Textures: one draw per cell, from the start

The texture array is part of the first stage (the user, 2026-12-04: MSTS
shapes use many textures, so a draw per texture and cell would cut few
draws, and repeated objects already instance; measurements without it
would say little). No draw-per-texture stage.

- Small copies of the textures in a shared texture array, a layer each,
  128 x 128 (the user's answer 3), mipmapped, BC1 or BC3 (`DxtCodec`), made
  on the worker from the texture file (the ACE and DDS readers), counted
  by the cells using them and freed with the last. Repeating texture
  coordinates work in a layer (an atlas would break MSTS's tiled walls and
  ballast). Pages of the device's layer limit (256 guaranteed, 2,048
  common): a cell draws once per page it uses, mostly one. All of OR_PSK's
  3,515 textures at 128 x 128 BC3 with mips: about 75 MB (RGBA8 would be
  300 MB).
- Images: against per-object drawing at the same level
  (`TSRE_SHAPE_LEVEL`), which shows what the small textures change.
- **The program:** the main lit program with `TSRE_CELL` (an array
  sampler, the layer from the vertex, the alpha test, flags for self-lit
  surfaces and the light materials), the cube's cheap lookups (one shadow
  tap, no near map). QRhi first; the OpenGL renderer draws per object as
  now (cells are only a saving, nothing needs them).

### 4. Drawing: the secondary views first

- Cells are renderer-owned meshes (`Meshes::create`, static) with a box;
  the ready cells in range go to the renderer each frame.
- The gather marks each instance of an object in a ready cell
  (`RenderQueue::setCellBaked`, as `setAnimated`); they go into lists of
  their own, so a view drawing cells never walks them. Views drawing cells:
  the cube's faces, the water reflection, the cameras' and mirrors' views
  (`LayeredView::cells`). The main view draws per object as now.
- Each view culls cell boxes by its frustum and limits (`maxDistance` by
  the box's distance).
- **A near radius** per view (`TSRE_CELL_NEAR_<view>`, metres): cells
  within it draw per object (a mirror's platform beside the train, a
  switch's points close by). 0 for the cube; for mirrors and the water by
  the images.
- Objects in ready cells behind the camera need no submission for the
  views: the gather's all-round (task 53) shrinks back to the per-object
  rest. (Built in step 4, taken back 2026-12-05: shadows, the sky
  enclosure and lamp maps draw from the same gather; it saved 0.1-0.8 ms.)
- Lights, smoke, people, trains: per object, unchanged.
- With cells cheap, the cube's object distance (300 m) could grow:
  measured at 300 m and farther (the user's answer 4).

### 5. Made and freed as the camera moves

- A cell is Missing, Building, Ready or Stale. Built within the farthest
  distance a cell view needs (the water's 500 m today) and a margin, freed
  past a wider ring; nearest first. The worker bakes; the main thread
  uploads within the frame's upload budget (task 43's idle time).
- Ready only when all its objects' shapes and textures were read (a
  missing file counts as read, a grey layer).
- Stale (drawn per object until rebuilt) after: an object edited, added or
  removed in it (a cell signature from the objects' signatures, which
  `Tile` already keeps), a season change (texture directories), a shape
  reloaded in the editor. A route switch frees all.
- Until Ready, or while Stale, its objects draw the normal way (the user).

### 6. The user's points

**Impostors.** Tree impostors pick a frame per tree on the CPU each frame
(the direction to the camera, `ShapeLod::apply`); their packets already
instance (one per tree kind and frame), so trees add few draws, but every
tree costs the gather and culling in every view.

- A. Left out, drawn per object: decided (the user's answer 2). Impostors
  are used only by forests, which instance their trees themselves, and by
  people, who move anyway.
- B. Impostor cells, if placed single trees with impostors become common:
  per cell and tree kind a buffer of the trees' matrices, the vertex
  shader picking each tree's frame by the direction from the view's own
  eye. One draw per tree kind and cell, the right frame in mirrors and the
  reflection. Not needed now.
- C. Baked as crossed quads: a frame of a 16-frame atlas gets about 32
  pixels at a 128 layer, and crossed quads show flat from above (the water
  reflection). Not recommended.

**Procedural objects.** Off for the first test and its measurements
(`core.track.proceduralMode=Enabled`, the default). With `Superelevation`
(task tracks 16) procedural track is most of the track (the user): task 40
part 3's "about 1 %" was without it. So baking procedural track comes soon
after the first measurements. Its meshes are made on the main thread and
dropped after upload, so the bake needs the generators on the worker
(their caches checked for threads, `ComplexTrackCache`) or a kept copy.
Dynamic track with it. MSTS forests stay per object (they instance
themselves); transfers too (blended decals).

**Animated shapes.** `animates()` left out (the Animate flag, signals, level
crossings, car spawners) and clocks. Switches (`TrackObj` junctions, not
flagged animated) baked at rest: their points cannot be seen from a
distance (the user); the near radius covers a mirror beside one. Signals'
posts (250 at the freight station) could be baked later with their moving
parts per object.

### 7. Other issues

1. **Per-object textures:** repaints, displays' overrides, night textures
   at dusk (task 35), seasons and snow. First test: cells draw day
   textures, objects with repaints or displays left out. Night: chosen,
   see "Next: night textures, the light kind in the vertex".
2. **Self-lit and lights:** MSTS full and half bright materials and
   `ESD_TSRESelfLit` as a vertex flag; lights stay per object (the light
   grid takes them from the gather).
3. **Look:** the last level with small textures and one diffuse material
   (MSTS specular and glTF PBR values collapse to base colour) in the
   cube, the reflection and mirrors. Judged by images at each view's size.
4. **Small objects:** the cube skips objects under a texel; a cell draws
   all it holds (triangles only). Very small objects (radius under about
   1 m) could stay out of the bake: by step 2's counts.
5. **Distance level extension** (task shapes 16): objects set `None` vanish
   past their last level per object; in a cell they stay. Leave them out
   or accept.
6. **Large uploads:** a cell of several MB in one frame: the upload budget.
7. **Threads:** the worker reads only its inputs and files; nothing of the
   main thread's objects, no QObjects across threads.
8. **Switches for testing:** `TSRE_CELLS=0/1`, `TSRE_CELL_STATS=1`,
   `TSRE_CELL_LEVEL`, `TSRE_CELL_NEAR_*` (developer options, not settings);
   a user setting only if the look needs a choice.
9. **Memory duplication and cell size:** both 256 m and 128 m measured
   (the user's answer 1: 128 m culls finer, with four times the draws);
   step 2's counts set the budget.

### 8. Later, after the first test

- **Second stage (the user): the main view's distant scene.** Ready cells
  beyond 1,024 m drawn in place of their objects, which the gather then
  skips there: the main view's draws and the gather drop, the larger lever
  for the 26 to 40 ms frames. Needs night layers, lights from a cell's
  list, and the change at 1,024 m not to show (the shapes' own level
  switch, a fade).
- **Procedural track in the bake** (superelevation, above).
- **Cached maps from cells:** the static sun shadow caches (tasks 37, 48),
  the lamps' cached maps (46) and the sky enclosure (27) redraw thousands
  of casters at once (today's spikes); depth only, the alpha test from
  the layer.
- **Simplified far cells** (meshoptimizer: a third-party library, source
  only, to ask first).

### 9. Alternatives

Not pursued (the user, 2026-12-04: "It's a train sim, so all those 'when
not moving' performance gains have little use. Gather is shared between
render targets, so gain would be small"):

1. **Static submissions kept between frames** (task 40 part 4): cuts the
   gather and the queue's ordering, not the draws; the gather runs once a
   frame for all views.
2. **A parallel gather:** the same, the gather once a frame.
3. **The cube's static picture reused** after the eye has moved some
   metres: a ride moves it all the time.

Ruled out by the API:

4. **Instancing across packets, multi-draw:** QRhi (Qt 6.10) has no
   indirect or multi-draw calls (task 40); static batches are the way, and
   cells are static batches.
5. **Fewer views a frame:** already 1-2 faces and one view; the cost per
   view is what this task cuts.

## Measuring on Prudnik

- **Here (no GPU):** QRhi's null backend (`TSRE_RHI_API=null`) runs the
  renderer's whole CPU path (gather, planning, recording into QRhi) without
  drawing: the passes' milliseconds from `TSRE_FRAME_LOG` (`gather_ms`,
  `environment_ms`, `views_ms` for the water's reflection and the views,
  `world_tile_ms`), draws per phase from `RenderStats` (`PhaseEnvironment`,
  `PhaseReflection`; the views' own to add). Images on lavapipe (`xvfb-run`) for
  correctness, at the views' own sizes. A Release build. The Deck later.
- **Where:** `tests/renderer/cpu-profile-prudnik.json` (the freight station,
  still) and task 52's cab ride (`PSK_2026.timetable_or`, train 248
  `1505_Tow_Swie-Nysa`, from 15:05:20) for tiles arriving, the cube at two
  faces a frame and the water reflection on. Game root
  `~/ORTS/OR_PSK` here. Procedural track as the default
  (`core.track.proceduralMode=Enabled`, no superelevation) in every run.
- **Variants:** cells of 256 m and of 128 m; the cube's objects at 300 m
  and farther (1 km), each against the baseline.
- **The baseline** from main (always there to take again; the user): the
  same views and settings before any change.
- **Numbers:** per view its draws and CPU ms (a cube face, the reflection,
  a mirror), the gather, tile-arrival frames before and after step 1;
  cells: count, vertices, CPU and GPU MB, layers and MB of the array, bake
  ms a cell on the worker, the time from a jump until the cells around the
  camera are ready.

## Steps (one at a time, each on the user's go)

0. Baseline on Prudnik from main: draws and CPU per view, tile-arrival
   frames.
1. World tiles on a worker, the ring ahead. Checks: the same objects and
   UiDs as a synchronous load, editor paths unchanged, no tile-arrival
   frames on the ride.
2. The bake on the worker, nothing drawn: inputs, the level reader, the
   shape cache, the 128 x 128 layers, `TSRE_CELL_STATS` at 256 m and 128
   m. Prudnik's counts set the budget and the exclusions.
3. The cells drawn in the secondary views: the texture array and the cell
   program, a draw per cell; images against per object at the same level;
   measure (256 and 128 m, the cube at 300 m and 1 km).
4. Residency and rebuilds (edits, seasons), the upload budget, the near
   radius per view; suites.
5. Report; then the second stage (the main view beyond 1,024 m) and
   procedural track in the bake.

## Tests

- `world-tile-loading`: a tile loaded on the worker equals one loaded at
  once (objects, UiDs, highest UiD); `newTile` and `reloadTile` unchanged.
- `world-cells`: a made-up tile with objects in known cells: assignment,
  boxes, what is left out (animated, signals, clocks), a known shape's level
  baked (vertex count, transform), a cell stale after an edit, freed by
  distance.
- Renderer: the cube's faces and a mirror's view with cells on and off,
  read back.
- Before a merge: the environment map, water, displays (views), shadow
  suites and `simulation-ui`.

## Answers (the user, 2026-12-04)

The questions as asked, then the answers (not a go to build):

1. Cell size 256 m, 128 m tried? "Worth to measure both."
2. Impostors left out first? "Ok, leave them out. For now we use them only
   on Forests that handle instancing itself and humans that are animated
   anyway."
3. Layers 128 x 128? "128".
4. The cube's object distance grown? "Worth to measure".
5. Glass under alpha test only? "We have already rules for conversion
   blend - test in shadow rendering. Could reuse here."
6. The baseline first? "Worth taking baseline. Of course, main is always
   available if you want to take it later."

Also: the texture array in the first stage, not after it; the second
stage the main view's distant scene beyond 1,024 m; world tiles stay, only
cells freed; procedural track off for the first measurements, though with
superelevation it is most of the track. No questions open.

Later the same day (the user, 2026-12-04):

- Night: chosen A, night layers and the light kind in the vertex, the night
  layer in a tenth float ("Ok, 10th float then"); a swap of day layers for
  night ones at dusk does not fit, TSRE drawing night textures as emitted
  light over the lit day texture.
- Layers from the files' own 128 px level (no full decode and scaling):
  for the secondary views another mip style is accepted. For the main
  view's distant cells the levels must come as the user's
  `core.rendering.shapeTextures.mipmapSource` makes them for shapes
  (`Texture::MipmapSource`: the file's own, made again, improved), else
  the change at 1,024 m shows.
- Shadows: the main view's cells start beyond the shadows' reach (under
  700 m), so cells never need to cast.
- Stage two's theoretical gain measured first: the main view's objects to
  1,024 m against 3,000 m.
