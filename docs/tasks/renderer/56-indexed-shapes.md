# Task 56 - Indexed shape meshes

Status: built and checked on `feature/indexed-shapes` (worktree
`../TSRE5vc-indexed-shapes`), 2026-12-09, the user's go ("make this indexed
S/gltf shape rendering a separate task done first. New feature branch from
main. When done, we will test it on Deck"): the same images everywhere, the
shapes' vertex memory 1.45 to 2.5 times smaller (below "Measured on this
box"). Not merged. Waiting for the Deck run (below "On the Deck").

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

- The memory log's mesh line now also gives the VNTA and PBR meshes' data
  and what the same corners take as plain triangle lists (`VNTA and PBR 64
  MB, 93 MB as triangle lists`; `Meshes::RhiMemory`), so the saving shows
  on any machine.

## Measured on this box (2026-12-09)

Main's code (the explore worktree's Release binary, the same code as
ae0a895a, copied to `build/TSRE5vc-base`) against this branch's, back to
back, QRhi Vulkan on lavapipe; runs in `~/indexed-shapes/runs`.

**The same images.** Every capture compared without a difference (RMSE
0.00, 0.00 % of pixels): Prudnik's `perf-views` with shadows (6 views,
the default `SFileLegacy`, pick probes 12 a view the same), `parity-views`
with `TSRE_MSTS_SHAPE_BACKEND=complex` (6 views, 144 pick probes each the
same), the FOREST route's glTF trees (`forest-birch-cascades`, 2 views),
the Khronos samples (`gltf-viewer-views`, 33) and the skinned ones
(`gltf-skin-views`, 9) in the shape viewer.

**Memory** (the new log line, settled views):

| Scene | Shape meshes | As triangle lists (before) | Corners a vertex |
|---|---|---|---|
| Prudnik, `perf-views` | 64 MB | 93 MB | about 1.6 |
| FOREST, glTF trees | 11 MB | 28 MB | about 2.7 |

MSTS content shares few vertices (flat-shaded buildings: a face's own
normals), the glTF trees about as many as their files promised (2.7 to
3.4, measured from the files for the ground cover). The vertex shader runs
at most once a vertex where the GPU's vertex cache holds it, so its work
falls by up to these ratios.

**GPU on lavapipe** (relative only: it runs the vertex shaders on the CPU;
the main view's pass, medians of the 2 to 12 frames the harness times; the
shadow cache's and the cube's passes land on different frames in each run
and are left out):

| View | Main view, ms (main → indexed) |
|---|---|
| Prudnik start | 394 → 295 |
| Prudnik yaw90 / 180 / 270 | 509 → 487, 647 → 627, 523 → 506 |
| Prudnik down / aerial | 451 → 423, 524 → 514 |
| FOREST good / bad | 125.0 → 119.6, 123.5 → 119.0 |

The renderer's CPU the same (the harness's CPU time 6.4-12.7 ms a frame at
Prudnik, 1.0 at FOREST, within 0.3 ms but one view's 12.7 → 11.3).

## On the Deck (to do)

What decides how much room the ground cover has. The user's kit
(`C:\dev\tools\tsre-capture\perf`, `perf-ab.ps1`, `passtimes.py`), A = main,
B = `feature/indexed-shapes`, runs alternated (A B B A), the user's profile
with its frame cap lifted, `TSRE_GPU_PASS_TIMES=1`:

- Prudnik's freight station and the forest corridor
  (`forest-corridor-prudnik.json`): MSTS content, the most draws.
- TREES (`trees-forest-perf.json`): 2,000 spruces of 54,040 triangles at
  their finest level (task 37 measured its forest at 46 ms of the main
  view's GPU and 36 ms in the shadow maps).
- TRAINS (`trains-static-consists.json`): engines and wagons, high-poly
  MSTS shapes.

For each: the main view's pass, the shadow passes (sun cascades, shadow
cache), the cube; and the memory log's `VNTA and PBR` line (B only; its
second number is A's). The shadow passes are where the vertex work counts
most: cheap fragments, every caster's vertices.
