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

## Steps

- [ ] 1. Test scene and base (layers, placement, stats).
- [ ] 2. Variant A and its numbers.
- [ ] 3. Heights on the GPU and the shader's per-clump work; variant D.
- [ ] 4. Variant C.
- [ ] 5. Stones (tree-gen generator), the Scree material.
- [ ] 6. Results and choice.
