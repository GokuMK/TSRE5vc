# Ground cover from painted terrain materials (research)

Status: research, started 2026-12-09 on `feature/ground-cover`
(worktree `../TSRE5vc-ground-cover`). Supersedes the 2026-10-18 draft
[terrain vegetation scattering](terrain-vegetation-scattering.md), whose
principles it keeps (cover belongs to the painted material, placement is
deterministic and rebuilt, never saved; a bulk drawing path).

## Goal

A painted route material (`terrainmaterials.dat`) also grows 3D shapes on the
ground: first grass (with flowers) and mountain scree (stones of 30-50 cm).
The task is design and research: build the ways of drawing that look
promising, measure them on the same scenes and choose. The format matters
less than what works and what it costs. TSRE is CPU-bound now (Prudnik:
12,000 draws, the Deck's processor), so main-thread time weighs most.

## Decisions so far (the user, 2026-12-08/09)

- Cover layers live in the material's definition in `terrainmaterials.dat`
  (TSRE's own file, meant to be extended). The file is never refused for
  them: a layer that cannot be used leaves the material its texture alone.
- Track/road clearance is a setting of the material's layer.
- Shapes are glTF in the route's `SHAPES`, like any placed shape (the CPU
  needs their mesh data anyway: collisions, world cells, bakes).
- QRhi only: the OpenGL renderer draws no cover.
- The user's cache idea, by hash levels: small objects (grass, small
  stones) in cells shared by their material-map content; bigger objects
  in cells keyed by their place in the tile (the same map gives different
  shapes within a tile, repeats across tiles); very big ones (trees) by
  world object (Forest and impostors, outside this task). Sharing needs the
  terrain's height in the vertex shader: cells with equal maps lie on
  different ground. No earlier document holds this; the procedural texture
  cache shares patches with equal ID rectangles
  ([procedural materials](terrain-procedural-materials.md), "Local ID-map
  hash"), and the old draft argued against sharing placements by map.

## The variants compared

| | A: queue per clump | B: records per cell | C: baked cells by hash levels | D: shared pattern, instanced |
|---|---|---|---|---|
| What | Forest-like: each clump submitted to the queue each frame, its LOD picked on the CPU | 24 B per clump (place, turn, size, rank, tint) per cell, one draw per cell, shape and LOD band | clumps merged into cell meshes; equal cells share one; height, per-clump turn, size, tilt and thinning in the vertex shader | a position pattern shared by all cells, drawn instanced per shape and LOD band over the visible cells; the vertex shader reads the pattern, the material map and the height |
| Main thread a frame | per clump (the queue: about 0.15 us each on the Deck, task renderer 40) | hundreds of draws | tens of draws, plus edge cells | tens of draws |
| Workers | placement per cell | placement per cell | a bake per distinct cell | none |
| Memory | the queue's, every frame | about 24 B a clump | a few MB per distinct cell | the pattern, under 1 MB a layer |
| Painting shows | after a rebuild | after a rebuild | after a rebuild | at once |
| Repeats | nothing | nothing | the cell (K variants x turns) | the pattern's period |

A is the baseline: cheap to build, the CPU's ceiling, and about B's GPU
cost. B is built only if A's GPU numbers are fine and D's and C's are not.
Order: common base, A, D, C.

## Common base

- A test scene: a copy of EUROPE1 (Settle-Carlisle moorland) in a scratch
  game root, a few tiles made procedural with Meadow and Scree painted
  (edges between them, a track through), fixed cameras (ground, cab height,
  elevated) and a ride. Nothing of it in the repository.
- `GroundCover` layers parsed and saved with their material.
- Placement: candidates on a jittered grid in tile coordinates, their
  random values hashed from (tile, cell, row, column, layer), so cells and
  tiles join without seams and repainting never moves other clumps;
  accepted by the material blend of the four nearest map texels (as the
  terrain shader blends), patch noise, slope, and the track and road
  clearance (the Forest's TDB distance).
- Meshes: tree-gen's meadow clumps (glTF, MSFT_lod); a stone generator
  in tree-gen.
- Stats: `TSRE_COVER_STATS=1`; developer switches `TSRE_COVER_*`.

## Measuring

Same scenes, same settings, back to back: the renderer's CPU on QRhi's
null backend (`scripts/null-measure.sh`), images and GPU pass times on
lavapipe for relative numbers, the Deck for real ones. For each variant:
main-thread time, worker time, GPU (main view and shadows), CPU and GPU
memory, time from paint to screen, and the look (repetition, painted
edges, popping).

## Test scene (2026-12-09)

A copy of EUROPE1 in `~/ground-cover/root` (GLOBAL, TRAINS and SOUND linked
to the MSTS install). `--test-suite ground-cover-fixture` without
`TSRE_COVER_FIXTURE_TILES` lists the tiles the track crosses by relief; with
`TSRE_COVER_FIXTURE_TILES="-6112,-15064;-6112,-15065;-6111,-15065"` it adds
Meadow (UKGGrass.ace: short and tall grass 3:1 at 4 a square metre, patches
6 m 40 %, 30 to 80 m; daisies and buttercups 0.4 a square metre, patches
8 m 90 %, 20 to 60 m) and Scree (UKGScrubRock.ace: eight stones at 3 a
square metre, 40 to 150 m, square on the ground, 15 degrees of lean, a
quarter sunk, shadows), makes the tiles procedural and paints Scree on
ground steeper than about 24 degrees and on rocky patches of the moor
(9-13 % of each tile), Meadow elsewhere; about 2.7 s a tile. The shapes:
tree-gen's meadow clumps (`out-groundcover/internal`) and stones
(`tools/generate_stones.py`, branch `scree-stones`) copied into the route's
SHAPES and TEXTURES. Views: `tests/renderer/ground-cover-views.json`
(along the track at 1.7 m and cab height, both sides, 35 m up).

## Built and measured

### Variant A (2026-12-09)

Placement on this box (Release): a 32 m cell of density 4 on flat test
ground 0.37 ms; on the scene's terrain 3-4 ms (five height lookups a clump
for its slope, the TDB clearance). 89 to 92 cells resident, 356,000 to
368,000 clumps, 38,000 to 39,000 submitted a frame (the rest beyond their
thinning).

Renderer CPU on QRhi's null backend (`scripts/null-measure.sh`, this box's
processor, medians of the settled frames per view), cover off against A:

| View | gather off / A (ms) | environment cube off / A | scene off / A |
|---|---|---|---|
| along the track, 1.7 m | 1.8 / 26.9 | 0.44 / 5.9 | 1.5 / 5.5 |
| cab height | 1.8 / 19.5 | 0.44 / 5.9 | 1.5 / 5.5 |
| left side | 2.4 / 10.5 | 0.55 / 2.6 | 1.9 / 3.0 |
| right side | 2.5 / 9.4 | 0.58 / 3.4 | 2.3 / 2.9 |
| 35 m up | 2.7 / 9.6 | 0.59 / 2.9 | 2.5 / 2.6 |

The cover's own push is 8.2 ms of it (38,000 clumps: about 0.2 us each for
the level and the submission), the queue's per-instance work the rest; the
environment cube draws the clumps too (A goes through the queue as Forest
does). As expected, far too much for the main thread: the baseline.

Look (lavapipe captures): grass clear of the ballast, patches and flowers
show; the clumps darker than the meadow's texture (no ground tint in A),
and the full-density band ends in a hedge-like edge at 30 m at grazing
views. Neither is tuned yet.

### Variant D, as built (2026-12-09)

`TSRE_COVER_MODE=d`. A layer's places in one 32 m cell on the jittered grid
(the same rows as A), each with its shape, a rank and a random number, kept
in one RGBA32F texture, a shape's places in rows of their own sorted by
rank. Each frame, per tile in reach, per layer, shape, level and keep
share: one instanced draw of the clump's level mesh over the cells (at most
128, uniform vectors), instances = places x cells. The vertex shader
(`GroundCover.glsl`, the PBR program's `TSRE_COVER` variant, and the shadow
program's) finds its cell and place, turns and mirrors the place by the
cell's hash, and rejects it by the distance band, the thinning (rank),
the material (the tile's material map, already on the GPU for the
terrain: painting shows at once), the patches (value noise on a lattice
counted in whole tiles), the clearance (a per-tile R8 texture of
distances to track and road lines, 1 m, filled per 32 m cell from the TDB
the first time the cell is drawn) and the slope (the tile's heights as an
RGBA32F texture, interpolated as `Terrain::getHeight`); a kept one stands
on the ground, turned, sized, aligned and leaning by its own hash. Cover
is kept out of the cube, reflections and camera views
(`RenderQueue::setCellBaked`), drawn in the main view and the sun's maps.
Thinning by cell: a cell draws only the first share of its places it may
keep at its nearest point (sixteenths), so far cells send fewer instances;
`TSRE_COVER_THIN=0` draws all and lets the shader thin.

### Variant C, as built (2026-12-09)

`TSRE_COVER_MODE=c`, the user's hash levels for small objects. 8 m cells.
A cell wholly of the layer's material uses one of four meshes of the layer
(by its place's hash), turned and mirrored by the vertex shader; a cell
with some of it (an edge) a mesh of its own content: the places its
material keeps (bilinear weight against the place's own random number),
shared by cells of equal content (the hash of which texels carry the
material). A mesh a level: the clumps' vertices (`GltfShape::
readLevelVertices`, the glTF's every level on the CPU) one after another
by rank, each vertex its place in the cell (second texture coordinates)
and its rank and random number (alpha). Each frame, per mesh, level and
keep share, one draw instanced over the cells using it (the vertex range
up to the share's last place); the vertex shader (`TSRE_COVER_BAKED`) does
what D's does but the material. Meshes are made within the frame's budget
and freed after 600 frames unused.

### The PROCEDURAL scene (2026-12-09)

The user's PROCEDURAL test route (painted material patterns), copied into
`~/ground-cover/root`: its `terrain` material (UiD 2) carries the meadow's
grass and flowers, `city5` (UiD 4) the scree stones
(`TSRE_COVER_FIXTURE_MATERIALS=2,4`). Tile -5354 -14849: a striped beet field
with irregular edges in grass, a rye field, the track; tile -5354 -14850: a
steep hill ringed at its foot by city5 (the stones on the ring, none on
the wall: the slope limit). Views `tests/renderer/ground-cover-procedural.json`
(a lighter `-gpu.json` for pass times).

### Measured on PROCEDURAL (2026-12-09)

Renderer CPU on QRhi's null backend (this box, medians of settled frames):

| View | gather off / A / D / C (ms) | paint off / A / D / C |
|---|---|---|
| beet edge, 1.7 m | 2.8 / 8.5 / 3.1 / 2.5 | 2.5 / 11.5 / 2.8 / 2.9 |
| beet edge, 32 m up | 2.2 / 12.6 / 2.5 / 2.5 | 2.5 / 14.4 / 2.8 / 2.9 |
| hill, 60 m off | 1.7 / 8.2 / 1.6 / 1.9 | 2.1 / 11.4 / 2.9 / 3.2 |
| hill, 20 m off | 1.7 / 8.8 / 1.7 / 10.2* | 2.1 / 9.8 / 3.0 / 10.2* |
| hill, 40 m up | 1.7 / 17.8 / 1.6 / 2.2 | 2.0 / 14.8 / 2.7 / 2.6 |

\* frames baking C's meshes. A submits 30,000-35,000 clumps a frame (its
push alone 6-9 ms); D and C push in 0.1-0.5 ms and add 100-400 draws
(more on the hill: eight stone shapes x three levels x keep shares).

GPU on lavapipe (view pass, ms; relative only, a software rasterizer):

| View | off | A | D | C |
|---|---|---|---|---|
| beet edge, 1.7 m | 216 | 818 | 4,235 | 4,728 |
| beet edge, 32 m up | 196 | 524 | 3,779 | 4,057 |
| hill, 20 m off | 124 | 380 | 4,892 | 1,948 |

D draws 138,000-259,000 places a frame, C 54,000-76,000 (its cells are
8 m), A 30,000-35,000 clumps. C's meshes: 17 for the beet edge (the four
grass and four flower meshes of uniform cells and the edges) 515 MB; 200
on the hill (its thin ring is all edge cells) 3.2 GB, 8-30 MB a mesh, about
8 ms to make one.

### What the numbers say (2026-12-09)

- A (queue per clump) is the CPU's ceiling, as expected: 6-16 ms more a
  frame on this box for 30,000-35,000 clumps.
- D and C take the CPU out (0.1-0.5 ms) but cost the GPU 5-13 times A on
  lavapipe: their vertex shader runs every vertex of every place it may
  reject (beyond the band, thinned, another material, the patches, the
  slope, the clearance) and of every place of a level band's cells; A's
  CPU rejects before the GPU and picks each clump's level. Thinning by
  cell (a keep share's first places) cut D's instances by a third; the
  rest is the shader's to reject.
- TSRE expands every glTF primitive (and every MSTS shape part,
  `SFileComplexGL`) into a plain triangle list, so each triangle runs the
  vertex shader three times. For the cover's own shapes this costs little:
  the short grass has 576 vertices for 288 triangles (1.5 times), the
  stones 960 for 320 (1.0: each triangle its own vertices). Trees are 2.7
  to 3.4 times, the Khronos samples 3 to 5 (renderer-wide, not cover's).
- C's memory, with TSRE's PBR vertices (19 floats) expanded: 8-30 MB a
  baked 8 m cell, GBs where painting leaves many edge cells (the hill's
  ring). It would need a compact, indexed vertex format (estimate: 5 to 6
  times less) and still pays a mesh per edge cell; its draws are no fewer
  than D's here (the keep shares multiply both).
- The material map on the GPU (D) shows painting at once; A and C rebuild
  cells (A 3-4 ms a 32 m cell with its height lookups, C 8 ms a mesh).

Where this pointed: rejecting on the CPU (A's placement) while drawing
without A's per-clump queue work, B (records per cell, instanced), should
keep A's GPU cost and D's CPU cost; GPU culling into compacted lists (a
compute pass with indirect draws, Qt 6.12) would do the same on the GPU.

### Variant B, built and measured (2026-12-09)

`TSRE_COVER_MODE=b`: A's placement (and its 3-4 ms a cell on this box);
each made cell's matrices by layer, shape and rank in its slot of a pool
texture (RGBA32F 2048 x 2560, 84 MB; four texels a clump); each frame one
draw per tile, shape and level over runs of the cells in reach (a cell's
first clumps by the share its nearest point keeps), the vertex shader
(`TSRE_COVER_RECORDS`) finding its run by binary search and rejecting by
the band and the thinning only. CPU: gather 1.7-5.7 ms (off 1.7-2.8; the
higher views still making cells), 36-60 draws, push 0.15-0.2 ms. GPU on
lavapipe: 2,330-3,320 ms (A 380-818) for 74,000-94,000 instances (A's
30,000-35,000 clumps): a cell spanning two levels is drawn at both, the
finer level's mesh for all its clumps. One level a cell
(`TSRE_COVER_CELL_LOD=1`, no band test): 42,000-58,000 instances,
1,790-2,600 ms, still 3-5 times A for 1.5 times the clumps.

What lavapipe cannot say: it runs the vertex shader on the CPU, where B's
binary search, four texel fetches and matrix make every vertex several
times dearer than A's plain per-instance attributes; on a GPU those are
cheap next to the alpha-tested grass's fragments, which are the same in
every variant. The variants' GPU costs must be measured on the Deck before
choosing; on this box only their CPU costs and memory are settled:

| | A | B | C | D |
|---|---|---|---|---|
| Main thread a frame | +6-16 ms | +0-3 ms | +0-1 ms (+8 ms a bake) | +0-1 ms |
| Draws (cover) | queue-instanced | 36-60 | 120-320 | 85-230 |
| Instances to the GPU | 30-35k (exact) | 42-94k | 54-76k places | 138-259k places |
| Memory | cells' clumps | + 84 MB pool | 0.5-3.2 GB of meshes | none |
| Painting shows | cell rebuild (3-4 ms) | cell rebuild | mesh rebuild (8 ms) | at once |

The user (2026-12-09) on C: its 8 ms on the main thread for each new mesh
may rule it out with a fast train. The merging itself needs no main thread
(it could go to workers, as world cells bake there); what stays is a mesh
for each new edge cell to hold and upload (8-30 MB each as built).

### Indexed shapes merged in (2026-12-09)

`feature/indexed-shapes` ([renderer task 56](../renderer/56-indexed-shapes.md))
merged into this branch (97967223, the user's go), with main up to ae0a895a:
the clumps of A, B and D (the glTF packets) now draw indexed; C's baked
meshes stay triangle lists (`readLevelVertices` expands from the indices).
PROCEDURAL's five views against the images before the merge: B, C and D
the same (RMSE 0.00), A within the tolerance (RMSE 0.01-0.02 in the meadow
views: its cells made within a frame budget, or A's code changed since
those images).

### Thinning, shrinking and the ground's colour (2026-12-09)

The user, on PROCEDURAL's images: the grass sparse near the camera and very
dense at the far edge; games thin it with distance and let the terrain's
texture carry it. Built (395600d1, d16d7b0e), the same in every variant:

- **Thinning as the square of the distance** (`GroundCover::keepShare`,
  `coverKeep`): past the full distance the kept share is (full / d)^2, so a
  row of pixels across the ground keeps about as many clumps as near (a
  row covers ground deepening as d^2), times a straight fall to none at the
  end distance. It was a straight fall alone: at a grazing view the far
  clumps piled into a band.
- **Shrinking, not popping** (`clumpSize`, `coverSize`): a clump is whole
  until the last quarter of the way to the distance its rank is cut at,
  then shrinks to nothing there (A on the CPU, B, C, D in the shader).
- **`GroundTint` built** (B, C, D; A draws plain glTF packets): from the
  full distance to half way to the end, the clump's base colour goes to the
  ground's by that share, and its shading normal to the ground's (in the
  fragment shader, after a back face's flip, so a card's back stays lit).
  The ground's colour: each material's texture average times its detail
  texture's twice (as the terrain shader multiplies them), taken when the
  tile's material arrays are built (`Terrain::coverGroundColor`).
- The fixture's layers: grass density 4 to 8, full to 12 m (was 30), none
  at 70 m (80); flowers 10 to 50 m; stones 25 to 120 m; tints 0.9, 0.9, 0.5.
- `rhi-shaders` now bakes the six cover programs: a first build hid the
  cell's `size` and every cover program failed (nothing drew); the suite
  had not compiled them.

Images: `~/ground-cover/images/fade-b.png` and `fade-d.png` (before left,
after right; meadow edge, meadow high, scree near, scree high). The near
grass is denser, the far band gone, the grass fading into the ground's
colour; the near clumps still darker than the ground's texture (no tint to
the full distance), a tuning matter.

Instances, the same views (last stats before each view's capture):

| Variant | Before | After |
|---|---|---|
| A, clumps submitted (push) | 30,000-34,900 (6.2-10.3 ms) | 11,400-12,600 (3.4-4.8 ms) |
| B, instances | 74,000-97,000 | 44,600-55,600 |
| C, places | 54,500-81,300 | 28,000-38,200 |
| D, places | 138,000-259,000 | 83,000-149,000 |

Twice the clumps a cell near the camera: making a cell (A, B) 8.5 ms here,
was 4.

### Levels and impostors (the user's question, 2026-12-09)

A layer's `Distance ( full end )` sets how far it reaches and thins; which
mesh a clump draws comes from the shape's own levels (glTF MSFT_lod, picked
by ShapeLod for the screen's coverage, the LOD bias and the field of view),
each level's band cut at the layer's end. Impostors (a `.impostor` beside a
glTF, the trees' extra last level): A takes them as Forest does (ShapeLod
picks each clump's frame facing the camera); B, C and D capture each
level's packets once, so a shape with an impostor would draw one frame for
every clump, turned with the clump like a card. Not needed for grass and
stones; for bushes in cover, the impostor's frame would be picked in the
vertex shader per instance (the frames' directions and atlas cells as
values, the quad built from them).

### On the Deck (2026-12-09)

First [renderer task 56](../renderer/56-indexed-shapes.md) (MSTS and glTF
shapes drawn from their indices), the user's word (2026-12-09): measured on
the Deck before this, to know how much of the GPU the shapes leave for the
cover. Done: merged into main 6a4de5df and into this branch (6989cdce). On
the Deck the MSTS scenes drew in the same time (their vertices shared
little), the TREES glTF spruce forest 6 to 7 ms (17 %) less GPU, the cube's
pass almost halved: glTF vegetation drawn indexed costs the GPU about a
sixth less. The cover's clumps (A, B, D) draw indexed; C's baked meshes
do not.

The kit (2026-12-09, the user: "what data should I provide? Can you make a
zip for me?"): `~/ground-cover/ground-cover-deck-kit-20261209.zip` here (47
MB, too big to send) and `-lite.zip` (1.2 MB, sent: only the cover's files;
the script copies the Deck's own PROCEDURAL in with `-Procedural` and
checks its 310 files against this box's, `procedural-base.sha256`), their
folders beside them. In it: the PROCEDURAL copy as measured here (its
`terrainmaterials.dat` with cover on `terrain`, UiD 2, and `city5`, UiD 4;
the meadow clumps and stones in SHAPES and TEXTURES) under its own root,
which takes GLOBAL, TRAINS and SOUND from the Deck's MSTS folder by
junctions; `tests/renderer/ground-cover-deck.json` (PROCEDURAL's five
views at 1280 x 720, each settled and timed over 30 frames, then 15 s live
on screen with the frame log); `run-ground-cover.ps1` (ten runs alternated,
off, a, b, c, d and back, `TSRE_COVER_MODE`, `TSRE_COVER_STATS=1`,
`TSRE_GPU_PASS_TIMES=1`, `TSRE_MEMORY_LOG=10`, `TSRE_FRAME_LOG`,
`--set core.system.fpsLimit=0`; the logs, frame logs and each variant's
first images zipped; `-Look <mode>` opens the scene to look around; written
without PowerShell here, not run); and its README (what to send back: the
results zip, notes on the look, the commit built). Not in it: a ride at a
train's speed (PROCEDURAL has no activity); the cells' making on the
Deck's processor shows in each place's first stats lines.

Measured (the user's machine: Steam Deck on Windows, QRhi Vulkan; this
branch at 744c9f75). The lite kit with the Deck's own PROCEDURAL, which is
older than this box's: 9 of its 310 files differ (the track database,
`sigcfg.dat`, tile `-11dbfba0`'s heights, paint and texture, the scree
tile's world file, two `.sd`); the hash check was set aside at the user's
word, so the variants compare with each other, not one to one with this
box. 1280 x 720, the user's profile with clouds off, the clock stopped and
the frame cap lifted (`-Set core.system.fpsLimit=0
core.rendering.timeOfDay.running=false core.rendering.clouds=0`: with the
clock or the clouds running no view settles, the harness waiting for
identical frames, and a run took 14 minutes; with them, 2.5 to 3.5). The
kit's ten runs alternated, each variant's two within a few percent. The
results on that machine: `C:\dev\ground-cover-kit\results-20261209-1915.zip`.

The main view's GPU pass in the 15 s live windows (ms, the mean of a
variant's two runs):

| Place | off | A | B | C | D |
|---|---|---|---|---|---|
| meadow edge | 5.2 | 12.1 | 59.4 | 46.7 | 93.2 |
| meadow from above | 6.3 | 6.6 | 39.5 | 41.8 | 66.9 |
| scree foot | 5.4 | 11.4 | 57.5 | 54.2 | 87.5 |
| scree near | 5.1 | 8.7 | 50.4 | 44.3 | 109.0 |
| scree from above | 5.7 | 5.7 | 50.8 | 8.9 | 81.9 |

| | A | B | C | D |
|---|---|---|---|---|
| Instances a frame | 11,400-12,600 clumps submitted | 44,600-55,600 | 28,000-38,600 places | 83,000-149,000 places |
| CPU of a timed frame (off 4.8-6.8 ms) | 11.6-13.8 ms (push 5-6) | 5.6-9.5 | 5.7-7.2 | 5.3-9.4 |
| The near sun map, scree near (off 0.03 ms) | 0.02 | 2.6 | 1.6 | 10 |
| QRhi at a run's end (off 571-587 MB) | 594 MB | 674-682 (the pool) | 1,015-1,047 (process +800 MB) | 584-608 |

- On the Deck the instances reaching the GPU decide its cost. An instance
  costs about the same in every variant: A about 0.6 us, B and D 0.9 to 1.0,
  C 1.5 a place. B, C and D send 3 to 13 times A's.
- A, the only one with an acceptable GPU cost (+0 to +7 ms), rejects each
  clump on the CPU, picks its level and leaves the frustum to the queue's
  per-instance culling; its cost is the main thread's 5 to 6 ms a frame.
  B, C and D leave out only cells wholly behind the camera (a half plane)
  and reject in the shader; B draws a cell spanning two levels at both, the
  finer level for all its clumps.
- D's and C's clumps cast heavily into the sun's near map (D 10 ms at
  scree near); C holds about 0.8 GB more.
- So the way on: A's rejection, per-clump level and frustum without A's
  per-clump queue work (B's records written each frame with only the kept
  clumps, on a worker; or culling on the GPU into compact lists).

Run unchanged, the kit's script needed from outside on that machine
`QT_ENABLE_HIGHDPI_SCALING=0` (at the screen's 250 % the 1280 x 720 views
render 3200 x 1800), Qt's folders on `PATH` and its plugin paths (the build
folder holds no DLLs), and the `-Set` values above.

### Why B sends so much: checks on the Deck (2026-12-09)

The user: "Anything we can check to make those optimisation proposals more
solid?" On the same machine and settings, the kit's meadow edge and scree
near (`gc-two-720.json`, `-360.json`, `gc-five-720.json` and `gc-ab.ps1` in
`C:\dev\tools\tsre-capture\perf` there), two runs a variant at 1280 x 720,
one at 640 x 360. The main view's GPU pass, ms (meadow edge, scree near):

| | Pass | B's instances |
|---|---|---|
| B | 58.2-58.5, 49.4-49.6 | 55,327, 50,788 |
| B, cells within the view (a switch since removed) | 58.2, 48.5 (the first runs 80.7 and 68.2, outliers) | 53,284, 48,484 |
| B, one level a cell (`TSRE_COVER_CELL_LOD=1`) | 49.8-50.2, 41.5-42.8 | 36,835, 31,921 |
| B at 640 x 360 | 48.7, 42.3 | the same |
| A (its clumps submitted) | 12.9, 8.7 | 11,453, 12,615 |
| A at 640 x 360 | 7.4, 5.4 | the same |

- **Not the frustum**: a switch built for this (B's cells within a cone
  holding the main view's frustum, its field of view and aspect from the
  widget, as world cells' far ones; 2ef06f79, removed again as it gave
  nothing) left out 4 % of the instances and none of the time: within the
  cover's 70 to 120 m a 32 m cell in front nearly always meets the view.
- **Per instance, not per pixel**: a quarter of the pixels takes about 15 %
  off B's pass (58 → 49, 50 → 42), about 1 us an instance either way.
- **The shader's rejections**: B's stats now count what its vertex shader
  will do with each instance (`TSRE_COVER_STATS`: "the shader keeps N,
  rejects M by band and T thinned", the shader's band and rank tests on the
  CPU). At the five places it keeps 19.5 to 24.6 % (10,807 to 12,211), about
  A's clumps submitted; 48 to 59 % lie outside the level's band (each
  level's draw carries the cell's whole run) and 19 to 28 % are thinned (a
  cell sends its nearest point's share). One level a cell moves the waste to
  the thinning (61 to 69 %; band 0.5 to 1.8 %), the same clumps kept.

So B draws A's clumps and runs the vertex shader for four to five times as
many: an instance rejected in the shader still runs it for every vertex of
its mesh. The way on holds: the GPU given only the kept clumps, each at its
own level, the band and thinning tested before (CPU on a worker, or a
compute pass into compact lists). Estimated, not measured: near A's GPU
cost (A about 0.6 us a clump, B 1 us an instance kept or not), without A's
5 to 6 ms of queue work.

### What A's GPU time is made of (2026-12-09)

The user, on A's 6 to 10 ms: too much for grass; it should be detailed
clumps near the player, two-dimensional shapes or cruciforms further. The
same machine and settings, the kit's meadow edge and scree near at 1280 x
720 (`gc-ab.ps1`), the cover's share as A less off in the frame log's GPU
time per frame (the main view's pass alone in brackets where it differs).

- **What it includes**: the main view only. The sun's maps are cached in
  these still views (every sun pass 0.01-0.03 ms with or without cover),
  so the clumps' shadows show only when they redraw (a moving camera or
  train, the sun moving): not measured, PROCEDURAL has no activity. The
  cube and reflections leave cover out. The CPU: A's push 5-6 ms and its
  queue work about 6-7 ms a frame in all.
- **The clumps' levels** (`TSRE_SHAPE_LEVEL` forces one for every shape;
  the off runs with the same, the clumps the same 11,453 and 12,615): at
  their own levels 8.7 and 5.2 ms (9.0, 5.3); all at level 2 (58-80
  triangles) 6.8 and 4.2; all at level 0 (234-464) 9.1 and 6.6. Four times
  fewer triangles save a fifth: about 1 ms a million triangles. The
  shapes' levels: grass 288/144/72 and 234/122/66 triangles, the flowers
  394-464/116-160/58-80, the stones 320/80/20; levels at coverage 0.03,
  0.01, 0.002 (for a 30-40 cm clump about 12 and 35 m).
- **Pixels against clumps**: off and A at 640 x 360 and 1280 x 720 in one
  batch: the cover 4.9 and 3.7 ms at 640 x 360, 8.6-8.7 and 5.3-5.4 at
  1280 x 720. Taken as a part growing with the pixels and a part that does
  not: at 1280 x 720 the meadow edge 5.0 ms of pixels and 3.6 of clumps,
  scree near 2.2 and 3.2 (about 0.3 us a clump, their triangles in it).
  The pixels are the blades' own (thin triangles shade in 2 x 2 blocks); at
  1920 x 1080 they would be about 2.25 times.
- **Not the alpha test**: the glTF mask materials drawn opaque (a switch
  for the run, not committed) cost the same (17.6 against 17.5-17.6 ms,
  14.2 against 13.9-14.0; 11.3 against 11.2 and 8.8 at 640 x 360). The
  clumps' blades are geometry; the mask trims only their tips and the tall
  grass's seed heads, which showed as solid cards.
- **The near band against the far**: a second game root
  (`C:\dev\ground-cover-kit\root-near`, junctions to the MSTS folders: take
  them out before deleting it) with each layer's end at its full distance
  and a metre (grass 12-13 m, flowers 10-11, stones 25-26; the clumps
  within their full distance the same). The off runs the same on both
  roots (8.9, 8.6 ms). The meadow edge: the whole cover 8.6 ms (11,453
  clumps), the near band 6.0 (4,157), so the far band 2.6 (about 7,300);
  scree near 5.4 (12,615), 2.7 (4,485), 2.7 (about 8,100). A's push 1.5-2.2
  ms with the near band alone. Captures from above (`gc-top.json`, 45 and
  160 m up, `cap/PROCEDURAL/gc_topK`, `gc_topNear` in the scratchpad there):
  the near band a disc of about 13 m round the point below the camera; the
  meadow camera stands on a patch line (z = 0, patches 128 m), x = 512 eight
  metres ahead of it, so the disc crosses that line; the scree camera faces
  south, the stones within 25 m on the city5 ring.

So for the user's plan (detailed clumps near, cards or cruciforms
further): the far band is what cards can save, here 2.6-2.7 ms at most
(less their own cost); the near detailed band costs as much or more (6.0 ms
at the meadow edge), mostly its pixels. Its levers: the clumps' shading per
pixel (the full PBR program: normal map, diffuse transmission, the shadow
cascades), the full-density radius, and the screen's size. A look item
found on the way: the stones end at 120 m, the grass at 70 m, so from
scree foot and above stones show where the grass has gone; the layers' end
distances want to agree, or the stones to fade earlier.

## Steps

- [x] 1. Test scene and base (layers, placement, stats).
- [x] 2. Variant A and its numbers.
- [x] 3. Heights on the GPU and the shader's per-clump work; variant D.
- [x] 4. Variant C.
- [x] 5. Stones (tree-gen generator, branch `scree-stones`), the Scree material.
- [ ] 6. Results and choice: CPU and memory settled here; GPU on the Deck
  measured (2026-12-09, above: A's rejection decides it).
