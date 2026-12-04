# Task 55 - World cells: the static world baked into 256 m cells

Status: design (2026-12-04, the user's idea; the user's answers the same
day, in the text and under Answers), branch `feature/world-cells` (worktree
`../TSRE5vc-world-cells`), nothing built.

Related: [task 40](40-cpu-frame-cost.md) (the processor's frame at
Prudnik; its part 4 noted static batches per cell), [task 52](52-ride-stutter.md)
(the Zabrze cab ride: tiles arriving, the cube's CPU),
[task 53](53-view-surfaces.md) (mirrors and cameras drawn from the cube's
gather), [task 17](17-environment-map.md), [task 37](37-vegetation-shadows.md)
(impostors, cached shadow maps), [task 43](43-idle-time-uploads.md).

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
  rest.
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
   textures, objects with repaints or displays left out. Open: a night
   layer per texture and a flag.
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
