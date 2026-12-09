# Task 56 - Indexed shape meshes

Status: built on `feature/indexed-shapes` (worktree `../TSRE5vc-indexed-shapes`),
2026-12-09, the user's go ("make this indexed S/gltf shape rendering a
separate task done first. New feature branch from main. When done, we will
test it on Deck"). Not merged. Measured on the Deck 2026-12-09 (below "On
the Deck"): with MSTS content no frame-time gain, 100 to 150 MB less
process memory, 24 to 108 MB less mesh data; in the TREES glTF spruce
forest 6 to 7 ms less GPU a frame (17 %, the environment cube's pass
almost halved; at 1920 x 1080 6.5 to 7.7 ms, 9 %).

Why: the ground cover research ([terrain ground-cover](../terrain/ground-cover.md))
asked how much of the GPU the shapes already take. TSRE read every shape's
indices and then wrote one vertex per index corner: a vertex shared by six
triangles was stored and shaded six times. Only MaSzyna's e3d shapes and the
terrain drew indexed. This task draws MSTS and glTF shapes from their
indices, to learn what that frees on the Deck before the ground cover
chooses its way.

## What changed

The three loaders keep each source vertex a part uses once and draw the part
by its indices into them. The renderers already drew indexed meshes (both
backends, with a base vertex, from the shared buffers), so nothing changed
there.

- **MSTS, `SFileLegacy`** (the default backend): a sub-object's mesh holds
  each of its vertices once for each alpha its parts give it (the VNTA
  layout writes the material's alpha test into every vertex, so a vertex
  that parts of different alpha share is kept once for each). The parts'
  indices keep their order; a part's `offset` is now its first index. Its
  PBR mesh (task shapes 13) the same, one copy a vertex. Bounds as before:
  over the same points.
- **MSTS, `SFileComplex`** (`TSRE_MSTS_SHAPE_BACKEND=complex`, the shape
  viewer): the same; its index order stays reversed, as its vertices were.
- **glTF, `GltfShape`**: an indexed primitive keeps the source vertices it
  uses, in the order first used (primitives may share one accessor), and
  its indices into them; an index past the accessor's end reads one vertex
  of defaults, as before. Primitives without indices stay as they are.
  Readers that want a triangle list get one: the collision triangles
  (`readTriangles`) and the skinned sources (the crowd's impostor bakes)
  expand from the indices; the emissive lights (`EmissiveEmitters`) read
  the indices.
- 16-bit indices while a mesh has fewer than 65,535 vertices, else 32-bit
  (`Meshes::setIndices`); `Meshes::setIndexedRange` fills a packet's range.

What stays: the CPU copies other code reads (world cells' bake parts,
collisions, walk areas, ShapeTriangles) come from the files, not from these
buffers.

## Measured

(Being filled in.)

## On the Deck (2026-12-09)

The user's machine (Steam Deck on Windows, QRhi Vulkan): this branch
(1463c9d9) against main (ae0a895a, world cells on by default for the
secondary and the main view, 128 m), both Release builds of that day. The
user's profile with its frame cap lifted (shadows; the cube 256 px, 2 faces
a frame, 300 m; the water's reflection; procedural track `Superelevation`),
842 x 755, live frame logs, `TSRE_GPU_PASS_TIMES=1`, `TSRE_MEMORY_LOG=10`.
Each scene four runs alternated (main, branch, branch, main); the kit on
that machine, `C:\dev\tools\tsre-capture\perf` (`perf-ab.ps1`, scenes
`pruStill`, `bbbRide`, `cmkRide`, `cityMem`; `framestats.py`,
`passtimes.py`, `memsum.py`).

**Frame times** (medians, ms; the rides' moving frames, the freight
station's last 18 s):

| Scene | GPU, main → branch | CPU, main → branch |
| --- | --- | --- |
| Prudnik's freight station (10,879 draws) | 29.5-31.1 → 31.7-31.8 | 33.4-34.1 → 34.5-34.9 |
| bbb, the ET22's cab, riding | 16.8-16.9 → 16.7 | 13.9-14.2 → 13.9-14.2 |
| CMK, the ET22's cab, riding | 18.7-18.9 → 18.7 | 16.2-16.3 → 16.4-16.5 |

- The rides: every timed pass within 0.05 ms, the sun's shadow maps (the
  passes most made of vertex work) too.
- The freight station: main's first run was 1.6 ms of GPU faster than its
  last; against the main run beside them the branch's runs drew the view
  pass the same (16.30 against 16.23), the cube and the reflection 0.1 to
  0.2 ms longer. Within the runs' spread: no gain, no clear cost.
- So the shapes' vertex work is not what limits these frames on the Deck.
  With the world cells on, everything beyond 1 km in the main view and
  beyond the cube's object distance draws from cells (plain triangle lists,
  not changed here).

**Memory** (each scene loaded; the memory log's last line and the capture's
per-view line):

| | Freight station | bbb ride | CMK ride |
| --- | --- | --- | --- |
| Shape meshes, indexed against as triangle lists (this branch's count) | 115 / 140 MB | 206 / 352 MB | 153 / 303 MB |
| All meshes, uploaded and waiting, main → branch | 311 → 287 MB | about 340 → 245 MB | about 340 → 232 MB |
| Process private memory, main → branch | 2.93 → 2.83 GB | 3.47 → 3.35 GB | 4.07 → 3.92 GB |
| QRhi used | the same within 20 MB | the same | the same |

- QRhi's use does not drop: the mesh buffers are about 130 MB of the 1.2 to
  1.4 GB it holds, allocated in blocks.
- Four city jumps (Opole Gł., Gliwice, Katowice, Sosnowiec Gł., one run
  each, measured while still loading): meshes after the last 926 → 818 MB,
  as this branch counts (633 → 528 MB as triangle lists against indexed);
  the process's and QRhi's memory varied either way with the loading's
  progress.
- Loading: the meshes' making the same over the city run (676 against
  684 ms in all); the slowest frames are the jumps' loading in both builds.

**The glTF spruce forest** (the user, 2026-12-09: MSTS shapes share few
vertices, their normals split them; the heavy glTF forest asked for): route
TREES, 2000 `norway-spruce-v2-edge.glb` (54,040, 22,308 and 1,580 triangles
a level), noon, clear; task 37's camera inside the forest
(`96,-118,142.12,8.32,320.64,-626.51,7.15`) and the heavy performance view
of [vegetation objects](../world/vegetation-objects.md)
(`96,-118,314.17,8.05,303.92,656.38,7.15`). Each settled, then 15 s live at
its camera; four runs alternated (scene `trees`, `perf-trees.json`).
Medians, ms:

| View | GPU, main → branch | The view's pass | The environment cube's | CPU |
| --- | --- | --- | --- | --- |
| Inside the forest | 41.5 → 34.5 | 27.5 → 24.7 | 10.0 → 5.8 | 5.8 → 6.0 |
| The performance view | 33.5 → 27.7 | 20.8 → 18.9 | 8.7 → 4.8 | 5.4 → 5.4 |

- The same draws (454 and 282); the frames GPU-bound and the processor's
  time the same, so the saving is the GPU's own work, not its clock (the
  Deck raises its GPU clock when the processor does less). The sun's
  shadow maps are cached there (task 37) and show nothing either way.
- The cube draws the forest all round: its pass almost halves; the main
  view's falls a tenth.
- Memory: the shape meshes 18 MB indexed against 48 MB as triangle lists;
  all meshes, uploaded and waiting, 53 → 29 MB; the process about 55 MB
  less; QRhi's use the same.
- So the gain follows the content: a spruce's vertices are shared (2.7
  times fewer vertex bytes indexed), the MSTS scenes' 1.2 to 2 times. For
  the ground cover: glTF vegetation drawn indexed costs the GPU a sixth
  less here.

The same at 1920 x 1080 (the user, 2026-12-09; `perf-trees-1080.json`,
four runs alternated), ms:

| View | GPU, main → branch | The view's pass | The environment cube's | CPU |
| --- | --- | --- | --- | --- |
| Inside the forest | 83.3 → 75.6 | 62.4 → 58.8 | 10.4 → 5.9 | 6.3-6.6 → 6.6-6.7 |
| The performance view | 69.9 → 63.4 | 51.0 → 48.3 | 8.9 → 5.0 | 5.6-5.7 → 5.8-5.9 |

- The saving in ms the same or a little more (7.0 → 7.7 and 5.8 → 6.5); as
  a share of the frame half (17 → 9 %): the frame's added time is the
  pixels'.
- The cube's the same (its faces 256 px whatever the window).
- The view's own grew (2.8 → 3.6 and 1.9 → 2.7 ms): glTF levels go by the
  screen's coverage, so more spruces draw their 54,040-triangle level at
  1080 lines (the draws 454 → 493 and 282 → 309; the levels not counted),
  more vertex work to save.
