# Task 24 - A Baked Layout For Detailed glTF Vehicles

## Objective

Draw a train of assets-gen's Y coaches (about two million triangles and ten
thousand parts each) at a frame cost the Steam Deck can pay. A bake step in
TSRE's tools turns the finished, detailed GLB into a runtime GLB laid out
for TSRE: parts merged into few draws, repeated assemblies stored once,
levels of detail per group of parts. The modeling side keeps producing the
detailed file it produces today.

Status: design, 2026-12-15. Its first step is renderer task 58 (copies
within a shape in one draw).

## The User's Decisions (2026-12-15)

- Vertices drop the attributes a part does not use, as the legacy formats
  (V, VNT) do.
- Materials and parts by an index in the vertex: "The index costs no
  memory - great, uniforms have measurable cost on the deck, texture
  bindings even worse."
- Many parts are or will be animated: merging by material alone is not
  enough.
- One quantization grid for the whole coach: "One grid = easy merging."
  Done by assets-gen (its report 94).
- "I would choose a hybrid approach. Parts with high reuse rate, will keep
  their own draw call." Copies within one shape are instanced.
- Levels per group of parts, not per coach, "so that even one don't have to
  draw whole 2 mln triangles"; the level layout is designed with the engine.
- The layout is made by a tool of ours: "I would rather not bother the
  modeling agent with this work."

## What The Coaches Are

Measured 2026-12-15 on the files before report 94. Report 94's have fewer
triangles (1.89 and 2.15 million) and more mesh variants.

| | 174A-10 | 111A-20 |
|---|---:|---:|
| Triangles | 2,077,188 | 2,399,920 |
| Draws in a frame | 9,731 | 9,971 |
| Distinct mesh primitives | 3,492 | 4,141 |
| Materials (untextured) | 180 (98) | 215 |
| Textures | 82 | 112 |
| Triangles in the two bogies | 35 % | 33 % |
| Triangles in a named `TSRE_instance` | 98.4 % | 98.7 % |

- **The assemblies are already named.** Every part but the body, the lining
  and the floor carries `extras.TSRE_instance` (`seat.11`, `compartment.3`,
  `BOGIE1`). Names are unique. 174A-10's 60 seats are one set of meshes of
  6,232 triangles in 31 nodes.
- **Motion** is data (`TSRE_motion` as an object) on 285 and 334 nodes, and
  words on 902 and 838, all of them bogie parts.
- Only two textures of each coach tile (`seat.dot`, `glazing.frit`).

What TSRE does with them today: one draw per node and primitive, with its
own matrix and material uniforms; every attribute stored whether used or
not (76 bytes a vertex); no levels, as the files have none. **glTF parts do
not move:** `GltfShape` has none of the part functions (`partCount`,
`setPartTransform`) by which `CarAnimation` turns wheels and bogies and
opens doors.

## The Layout

### Vertices

On the coach's one grid (24.5 m / 65535, 0.374 mm):

| Bytes | Content |
|---|---|
| 8 | position, three 16-bit codes; the fourth 16 bits: the **part index** |
| 4 | normal, three signed bytes; the fourth byte: the **material index** |
| 8 | texture coordinates, only in textured draws |

Against 76 bytes today. The spare slots are padding the format has anyway.

- **Material index** into a table of the draw: base colour, metallic,
  roughness, emissive. 215 materials fit a byte; a draw needing more than
  256 is split.
- **Part index** into a table of the coach's moving parts: each one's
  matrix relative to its rest pose, and whether it shows or is lit
  (reading lights). Index 0 is the still body. Vertices are stored in the
  rest pose, so a part that does not move costs nothing to update.
- **Where the part table lives:** today's skinned programs hold 64 joints
  in uniforms, too few. A buffer texture works in both renderers, a storage
  buffer only in QRhi. To be measured on the Deck.

In the file the spare slots must be valid glTF: vertex accessors start at
multiples of four bytes, so a custom four-component attribute over the same
bytes (`_TSRE_PART`, `_TSRE_MATERIAL`) rather than a scalar at offset 6 or
3. Check this with the Khronos validator before fixing the format.

### Draws

Three kinds:

1. **Zones:** everything not repeated, merged by what a draw cannot change
   (opaque, alpha-tested or blended; one- or two-sided; texture set), in
   about 20 groups: each bogie, and interior and shell in lengths of about
   3 m. A group is an index range of one shared vertex buffer.
2. **Repeated assemblies:** stored once with a list of placements, one
   instanced draw per level in use. Candidates are the `TSRE_instance`
   names whose meshes and inner placements agree; four or more copies pay.
3. **The whole coach from afar:** one merged mesh in place of all groups.

Blended parts (glass, prints) stay draws of their own, sorted as today.

For 174A-10, estimated from its materials and assemblies but for the first
two rows' draws:

| | Draws | Vertex and index memory |
|---|---:|---:|
| Today | 9,731 | 84 MiB |
| Copies instanced, nothing merged (task 58, measured) | 3,677 | 84 MiB |
| Merged by zone, assemblies instanced, a node per moving part | about 240 | 25 MiB |
| With the part index | about 130 | 25 MiB |
| With an atlas for the textures that do not tile | about 55 | 25 MiB |

### Levels

- **Each group and each assembly copy chooses its own level**, so the seat
  beside the camera is whole while the far end of the same coach is coarse.
- **A level states its geometric error** (0, 2, 8, 32 mm), not a distance.
  TSRE draws the coarsest level whose error stays under about a pixel. That
  follows resolution and field of view by itself; LOD bias scales the pixel
  limit, shadow maps take a larger one, and a margin keeps a level from
  flickering at its limit.
- **Levels share the vertices**: a level is another index range, made by
  collapsing edges onto existing vertices. Nothing moves off the grid.
- **Group borders are locked** in simplification: neighbours at different
  levels must not open cracks.

Triangles of 174A-10 by error: 2,077 k at 0, 1,131 k at 0.5 mm, 794 k at
1 mm, 444 k at 2 mm, 232 k at 4 mm, 131 k at 8 mm, 64 k at 16 mm, 28 k at
32 mm. At 800 lines and a 45° view one pixel is 2 mm at about 2 m, 8 mm at
8 m, 32 mm at 31 m.

Thousands of triangles before culling, the nearest coach / a train of ten
(estimated with those levels, the simplifier looking at positions only):

| Camera | No levels | Level per coach | Level per group |
|---|---:|---:|---:|
| On a platform, 3 m | 2,077 / 20,772 | 444 / 655 | 254 / 410 |
| Inside the coach | 2,077 / 20,772 | 2,077 / 2,289 | 520 / 681 |
| 50 m away | 2,077 / 20,772 | 28 / 137 | 28 / 118 |

### Visibility

A group says where it is seen from: outside, inside, or both (doors,
windows, the gangway). Seated inside, the coach's own bogies are skipped;
from afar the interior is.

## In The Engine

1. **Copies within a shape** (renderer task 58): a packet holds a list of
   placements. Each is culled on its own and the visible ones are one draw.
   Lists can be refilled each frame, which levels per copy need.
2. **Compact and packed vertices** (task 23, step 4): only the attributes
   present, then the packed 16-bit and 8-bit ones with both indices and
   their tables. Define variants of the shaders, not branches
   (measured before: a branch never taken cost 9 ms in the cab view).
3. **glTF parts**: the part functions on `GltfShape` (names, parents, rest
   transforms, transforms per state), so `CarAnimation` moves wheels,
   bogies and doors. First as node matrices, which serves every glTF
   vehicle; with the part index as table entries.
4. **Levels per group**: `layoutLods` (`GltfShape.cpp`) lets the first
   `MSFT_lod` group's coverage choose one level for the whole shape and
   refuses a group inside a level of another. Both must change: a choice
   per group and per copy, and the far mesh standing over all of them.
   Picking, motion vectors and shadow levels follow the choice.

## The Bake

A command-line tool in TSRE's repository, because the layout is TSRE's
format and changes with the engine.

- **In:** the finished GLB on the coach grid, before meshopt and BC7
  packing, and a small rules file (which names form a group or zone, which
  nodes move). **Out:** the runtime GLB, then packed as today.
- **The detailed GLB stays the master**: names, metadata and display
  bindings. The runtime file keeps the named nodes TSRE or an `.sd` refers
  to (`WHEELS`, `BOGIE`, `DOOR`, displays, lights) as nodes without meshes.
- **A rule that matches nothing is an error**, as is a moving part no rule
  covers: a renamed node must stop the bake, not quietly freeze a door.
- **Checks in the tool:** at level 0 the same placed triangles as the
  master, on the same codes; every level's error measured; the runtime file
  valid by the Khronos validator.
- **Simplifier:** meshoptimizer's. TSRE has the library's decoder
  (`thirdparty/meshoptimizer`); the simplifier is more files of the same
  release.

## Order Of Work

- [x] 1. Copies within a shape in one draw: [renderer task 58](../renderer/58-copies-within-a-shape.md), on today's files (merged 2026-12-15, the Deck open).
- [ ] 2. The bake's first version on 174A-10: zones and assemblies, level 0
  only, in today's vertex format with a node per moving part. Draw counts and
  images against the master.
- [ ] 3. Compact, then packed vertices with the material index.
- [ ] 4. glTF parts that move, then the part index.
- [ ] 5. Levels per group and per copy, from the bake to the engine.
- [ ] 6. The far mesh and visibility.
- [ ] 7. The atlas, if texture bindings still show on the Deck.

Each step is measured on the Deck before the next is settled; the figures
above are from this PC's analysis of the files.

## Open

- A folding armrest inside a repeated seat: its own assembly (a few draws
  more), or part entries per copy (an offset into the part table per
  placement).
- Coarse levels of thin layers: a print 0.8 mm above its panel can end
  behind it once the panel is simplified by 2 mm. Drop such layers at the
  levels where they are under a pixel, or lock their panel.
- `__coach_grid_<index>` nodes (report 94) are decode leaves like
  `__qpos_`: to hide in the hierarchy and picking (task 23).
- Repeated parts share their meshes already (report 94 snaps their mounts),
  but each part of an assembly is rounded at its own pivot: the offset
  between a seat's parts may differ by one grid step (0.374 mm) from seat to
  seat. The bake takes one copy as the master for all.
- Report 94's files are not built on this PC; the numbers should be taken
  again on them.

What would help from the modeling side is in
[24-wishes-for-assets-gen.md](24-wishes-for-assets-gen.md). No step here
waits for it.
