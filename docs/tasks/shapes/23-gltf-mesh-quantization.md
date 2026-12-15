# Task 23 - Quantized and meshopt-compressed glTF geometry

Status: being built on `feature/gltf-quantization` (worktree
`../TSRE5vc-gltf-quantization`), started 2026-12-15. The user's request the
same day: implement `KHR_mesh_quantization` for the Y coaches of assets-gen,
then `EXT_meshopt_compression`; "First step review only", then "start branch
and the work". Steps 1, 2, 3 and 5 done 2026-12-15; step 4 deferred:
whole-object shared quantization is being considered ("I would leave
renderer support for later, when it's decided").

## Goal
The Y coaches (assets-gen `trains/pl-hcp-y`) load in TSRE from their
quantized and meshopt-compressed GLBs and look the same as from the Float32
ones, with bounds, culling, picking and the part hierarchy intact. Later the
packed vertex formats stay packed on the GPU, which is where the memory
saving is.

## Inputs
- assets-gen reports `reports/trains/pl-hcp-y/71-quantized.md` (the loader
  contract, the 174A-10 check) and `72-meshopt.md` (the meshopt profile,
  timings), with `63-ktx2.md` for `TSRE_texture_ktx2` (not this task).
- Test files, generated on tsre-dev with the coach README's commands
  (git-ignored): `~/assets-gen/build/trains/pl-hcp-y/packing/` with
  `reuse/` (PNG, Float32), `packed/` (BC7), `quantized-png/`, `quantized/`,
  `meshopt-png/` and `meshopt/`, each with 174a-10 and 111a-20 and their SD
  and DISPLAYS. Local builds differ from the reports' by a few bytes: read
  offsets from the files, not the reports.

### What the files hold
- Positions: Float32 metres, or VEC3 UNSIGNED_SHORT normalized with a stride
  of 8 (two pad bytes). A quantized mesh hangs under an added leaf node
  `__qpos_<original node index>` whose translation is the mesh's minimum and
  whose uniform scale is its longest extent. The original node keeps its
  index, name, transform, extras and children. One mesh may be drawn by
  several nodes; every placement has its own leaf.
- Normals: VEC3 BYTE normalized, stride 4, also on Float32-position meshes.
  UVs stay Float32. Indices are 8-, 16- or 32-bit.
- Meshopt files: buffer 1 has no data and `EXT_meshopt_compression`
  `fallback: true`; compressed views in buffer 0 decode into it.
  `ATTRIBUTES` (strides 4, 8, 12) and `INDICES` (2 and 4 bytes), no filters.
  The views are shared by many accessors. Images stay in buffer 0.
- 174A-10: 19,489 nodes (9,627 leaves), 3,484 meshes, 5,542 views.
  `DOOR_A1` is node 259, its leaf 10113 draws mesh 189 with accessor 355
  (raw maximum [3584, 65535, 25110], scale 2.375: 2.375 m high).
- The BC7 variants also require `TSRE_texture_ktx2`; their geometry is the
  same as the PNG variants'.

## TSRE before (main ba371ca7)
`src/tsre/shape/GltfShape.cpp`:
- Float-only positions: `accessorMinMaxVec3`, the primitive's position guard
  and the generated normals' reader. A quantized primitive was skipped with a
  debug line; its mesh had no bounds.
- Normals other than FLOAT were refused and normals generated instead,
  silently: the Float32 meshes of these files drew with wrong shading.
  TANGENT likewise (generated instead).
- `readVector` normalized every integer component, ignoring the accessor's
  `normalized` flag (right for colours and weights, wrong for the
  extension's non-normalized positions and texture coordinates).
- `extensionsRequired` was not read: a file requiring something TSRE cannot
  read loaded partly.
- A buffer without a `uri` other than the GLB's first failed the whole load
  (the meshopt fallback buffer).
- Already right: one GPU mesh per glTF mesh, shared by its nodes; culling
  scales a packet's radius by its matrix (`RenderItem::setBounds`); emissive
  lights scale their gain and radius by the node's scale (`QueueRenderer`).
- Emissive surfaces are grouped into lights by cells of at least 0.5 m
  (`EmissiveEmitters::MinCell`) measured in mesh space, which is 0..1 for a
  quantized mesh: a small lamp lens split into several lights.
- The hierarchy and picking name the node drawing a primitive: the leaf
  `__qpos_259`, not `DOOR_A1`.
- The GPU vertex is 19 floats (76 bytes, `RenderItem::PBR`), with the
  material's alpha in every vertex and room for a second UV set and a colour
  either way. Qt 6.12's QRhi has no normalized 16-bit and no signed 8-bit
  vertex formats.

Not in TSRE for glTF shapes, so not checkable here: part animation (doors,
bogies: `partCount()` is 0, the files' `TSRE_door` extras unread), displays
and the rest of the `.sd` (`displays()` is empty). The report's door and
display checks wait for glTF rolling stock.

## Design
1. **Decoding** (CPU, into the existing float layout). Positions FLOAT,
   BYTE, UNSIGNED_BYTE, SHORT or UNSIGNED_SHORT, normalized or not, by the
   accessor's flag; accessor min and max decoded the same way before they
   become bounds. Normals and tangents FLOAT or normalized BYTE/SHORT,
   normalized to unit length after decoding (tangent w to its sign).
   Texture coordinates by the accessor's flag in a file using the
   extension; without it as before (integers normalized). Colours and
   weights as before. `extensionsRequired` checked: a file requiring a
   geometry compression TSRE does not decode (Draco, meshopt until step 5)
   is not loaded; any other unread extension is drawn without it, as main
   drew it, with a `glTF:` warning naming it (the BC7 coaches' required
   `TSRE_texture_ktx2`: their geometry, untextured).
2. **Decode leaves.** The leaf stays a node: its matrix decodes the mesh on
   the GPU for free, follows its parent in any pose, and bounds and culling
   already handle its scale. Where a node is shown or picked, a leaf
   (`__qpos_` name, a mesh, no children) is shown as its parent. Emissive
   cells are measured in metres (the scale of the node drawing the mesh).
3. **The coaches in the Shape Viewer**: reuse against quantized-png images,
   bounds, picking names, load time and memory.
4. **Packed GPU vertices** (deferred until the quantization scheme is
   chosen): a packed `MeshData` format, its attributes in the QRhi
   pipelines (`UShort4` positions divided in the shader, `UNormByte4`
   normals with the sign rebuilt) and the native renderer, shader variants
   by define; residency measured on both GPUs. The decoding transform
   lives in node matrices in any `KHR_mesh_quantization` file, per mesh or
   shared, so this step does not depend on that choice.
5. **Meshopt**: each compressed view decoded once into its buffer
   (meshoptimizer 1.3's decoders in `thirdparty/meshoptimizer`), the views
   and accessors then read as usual; every mode (`ATTRIBUTES`,
   `TRIANGLES`, `INDICES`) and filter (octahedral, quaternion, exponential,
   colour), `EXT_` and `KHR_meshopt_compression`; a fallback buffer is
   allocated at its declared size and its own file, if any, never read. A
   view whose ranges, mode, filter or stream are wrong refuses the file with
   a warning. Load time and peak memory measured (`gltf-load`).

## Checks
- `--test-suite=gltf-quantization`: synthetic files (normalized and
  non-normalized positions, BYTE normals on Float32 positions, a mesh drawn
  by two leaves, index widths, required extensions, texture coordinates,
  an emissive lens) against Float32 controls. With
  `TSRE_GLTF_SAMPLE_ASSETS`, Khronos' glTF-Quantized samples (Duck,
  Avocado, Lantern, AnimatedMorphCube) against their glTF. With
  `--test-cases=<assets-gen>/build/trains/pl-hcp-y/packing`, each coach's
  quantized-png file against its reuse file, placement by placement, and
  its BC7 file's triangles against quantized-png's.
- `--test-suite=gltf-load --test-cases="<file or folder>;..."`: cold and
  warm load times, meshopt decoding, staged bytes and peak memory per load
  (Linux: page cache evicted with `posix_fadvise`, peak by
  `/proc/self/clear_refs`); `TSRE_GLTF_LOAD_ROUNDS` rounds, 5 by default.
- The coaches in the Shape Viewer: `tests/renderer/gltf-quantization-views.json`,
  one `shape-viewer-capture` label per variant (`TSRE_Y_COACH_VARIANT` the
  variant's folder), then `shape-viewer-compare` of quantized-png and
  meshopt-png against reuse.

## Results

### Steps 1 and 2 (2026-12-15, tsre-dev)

`gltf-quantization`: 72 checks pass (32 synthetic, 12 on the Khronos
samples, 14 per coach and the two BC7 files). Breaking three of the fixes
(decode leaves in the hierarchy, texture coordinates by the flag, emissive
cells in metres) fails their three checks. gltf-lod 51, gltf-skin 81,
gltf-pbr-gl 21 (the last two on main as well), shape-lights 60,
shape-emitters 15, local-lights 17, walk-areas 22, shape-animation 15,
shape-materials 30, eng-lights 43, shape-axes 19; ctest 11/11.

The coaches, quantized-png against reuse (files generated on tsre-dev, see
`Inputs`):

| | 111A-20 | 174A-10 |
|---|---:|---:|
| Packets (each paired within 0.1 mm) | 9,971 | 9,731 |
| GPU meshes (as in reuse) | 4,141 | 3,492 |
| Hierarchy nodes (no `__qpos_` leaf shown) | 10,047 | 9,862 |
| Triangles compared | 2,399,920 | 2,077,188 |
| Triangles moved (repaired diagonals) | 10 | 6 |
| Largest position difference | 0.0310 mm | 0.0229 mm |
| Largest normal difference | 0.369° | 0.369° |
| Texture coordinates | equal | equal |
| Emitters (same count and places) | 308 | 438 |
| Load, reuse / quantized-png | 376 / 364 ms | 221 / 282 ms |

The position and normal differences are report 71's rounding (0.030458 mm,
0.3686°). The moved triangles cover the same area within what rounding
their corners allows. Emitter strengths differ by up to 0.6 % on lamp
lenses a few millimetres wide: an emitter carries its surface's area, and
rounding to 0.03 mm changes that much. The generated tangents of 1,092
(111A-20) and 131 (174A-10) corners turn by more than 1°: tangents
generated from near-degenerate texture mappings, informational. Both
coaches, reuse and quantized, in one run: 5.7 s, peak 1.66 GB.

Emissive cells now follow the node's scale for every mesh, Float32 too: a
glTF scaled at its nodes (authored in centimetres under a 0.01 scale)
gets cells of 0.5 m rather than 0.5 of its units, so fewer and stronger
emitters than on main. No test content has one; the light suites pass.

### Step 3: the coaches in the Shape Viewer (2026-12-15, tsre-dev)

14 views (the whole coach from the side, a quarter and an end; close-ups of
both end doors, a bogie and the middle; each coach), 1280x800 at a 1:1
pixel ratio, RADV, hidden window. Against reuse, quantized-png and
meshopt-png give identical results: 0.00-0.03 % of pixels beyond a channel
difference of 16, RMSE 0.00-0.60. The differences are single pixels on
edges (window frames, the racks seen through the glass), and one patch: through
174A-10's end door window (`174a-10-other-door`) a small light sign shows
where reuse shows the grey wall behind it, two nearly coplanar layers whose
order the 0.03 mm rounding swaps: for assets-gen, not the loader (TSRE's
positions are report 71's decoder's). Bounds, the hierarchy's names and
parts, and load time and memory: steps 2 and 5.

### Step 5: meshopt (2026-12-15, tsre-dev)

`gltf-quantization` now 94 checks (38 synthetic, 21 on Khronos' samples,
35 on the coaches). Synthetic: the quantized door meshopt-compressed
(`EXT_`, `ATTRIBUTES` and `INDICES`) decodes to exactly the quantized
file; `KHR_` with the vertex codec's version 1, `TRIANGLES` of 32-bit
indices and octahedral normals gives the same triangles (perhaps rotated,
as that mode allows) and normals within 0.0025; two leaves drawing it share
one GPU mesh; a stream cut short refuses the file; a fallback buffer naming
a missing file loads. Khronos: MeshoptCubeTest's 60 views (every mode and
filter) decode to what its glTF variant's fallback file holds, read as a
plain buffer; DragonAttenuation and BrainStem glTF-Meshopt-EXT against
their GLBs (triangles and area, or the corners drawn of the skinned
BrainStem, whose primitives gltfpack merges). The coaches' meshopt-png
files give exactly quantized-png's packets, emitters and every placement's
vertices; their BC7 meshopt files quantized-png's triangles. Skipping the
octahedral filter fails two checks; reading the fallback buffer's file
fails every meshopt load.

Loads (`gltf-load`, 7 rounds, medians; Ryzen 9 3900X, NVMe, PPT 75 W;
offscreen, no GPU upload; PNG textures decoded in the load, BC7 ones not
read, so compare within a texture kind):

| File | MiB | Cold ms | Warm ms | Decode ms | Staged MiB | Peak MiB |
|---|---:|---:|---:|---:|---:|---:|
| 174A-10 reuse | 30.83 | 349.8 | 337.2 | | 30.83 | 160 |
| 174A-10 quantized-png | 20.01 | 404.6 | 387.7 | | 20.01 | 157 |
| 174A-10 meshopt-png | 13.34 | 397.0 | 386.1 | 7.50 | 24.91 | 162-171 |
| 174A-10 quantized (BC7) | 20.18 | 279.6 | 269.0 | | 20.18 | 157 |
| 174A-10 meshopt (BC7) | 13.51 | 268.0 | 264.9 | 6.15 | 25.07 | 163 |
| 111A-20 reuse | 35.88 | 405.1 | 394.7 | | 35.88 | 183 |
| 111A-20 quantized-png | 24.16 | 457.0 | 450.0 | | 24.16 | 183 |
| 111A-20 meshopt-png | 15.03 | 448.7 | 442.3 | 7.67 | 29.94 | 187 |
| 111A-20 quantized (BC7) | 24.42 | 301.3 | 293.5 | | 24.42 | 177 |
| 111A-20 meshopt (BC7) | 15.29 | 294.2 | 284.5 | 7.66 | 30.20 | 180 |

- Meshopt costs no load time here: decoding (4 or 5 views, 12.1 or
  15.6 MB, about 1.6-2.0 GB/s with the fallback buffer's allocation) is
  paid back by the smaller file. It stages more: the compressed streams
  stay in the binary chunk (with the images) beside the decoded buffer,
  +4.9 MiB on 174A-10.
- The peak over a load, 157-187 MiB, is the vertices being built, not the
  file: no variant's peak differs beyond the runs' spread (about 10 MiB).
- A cold load (the file out of the page cache) adds 3-17 ms.
- Quantized loads take 50-55 ms longer than reuse, all of it in the JSON:
  timed by phase (5 rounds, 174A-10 warm), reading the file 15.5 / 11.6 /
  7.2 ms (reuse / quantized-png / meshopt-png), Qt's JSON parser 62 / 83 /
  79 ms, TSRE's walk over the parsed model 50 / 72 / 68 ms, building the
  meshes 192 / 197 / 194 ms (decoding quantized attributes costs nothing
  measurable). The decode leaves double the nodes (9,862 to 19,489) and
  the JSON (5.71 to 7.28 MiB). A scheme with fewer nodes loads faster; so
  would a faster JSON path for every glTF.

## Open

- For assets-gen: the layer behind 174A-10's end door window (step 3),
  closer to the sign than the rounding.
- Step 4 waits for the quantization scheme (whole-object shared or per
  mesh).
- The About window's meshoptimizer line (`route.editor.about.window.label.meshoptimizer`)
  needs its catalogue entries at the merge (lupdate); Polish: "Kompresja
  geometrii: meshoptimizer © 2016-2026 Arseny Kapoulkine, <a
  href="meshoptimizer">licencja MIT</a>."
- JSON parsing is a third to two fifths of a coach's load (above). The
  user's direction (2026-12-15): two paths, as for S shapes (SFileLegacy
  and SFileComplex Compact against SFileComplex's full document): TSRE's
  own read-only loader made to gather the data fast, and the Qt document
  kept for editing. It can wait: shapes load on worker threads (task 08,
  4 by default), so the cost shows only where loads are waited for (the
  first view, 2 s after a camera jump, the consist editor's bulk loads).
  Its own task when glTF rolling stock is common.
- `quantized/` and `meshopt/` (BC7) need `TSRE_texture_ktx2`: textures
  task 05; meanwhile drawn untextured.
