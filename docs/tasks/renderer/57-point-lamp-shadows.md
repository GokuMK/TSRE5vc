# Task 57 - Point lamps' shadows in the scene

Status: planned 2026-12-11 on `feature/point-lamp-shadows` (worktree
`../TSRE5vc-indexed-shapes`), the user's go ("We do 2 and based on result we
correct the guide"). Users ask for it: stations whose lamps are point
lights cast no lamp shadows. Not built.

Related: [task 46](46-local-light-shadows.md) (lamp shadows: the static
maps B, moving trains A, a car's own lamps C), [task 54](54-people-in-lamp-shadows.md)
(people in the lamps' tiles), the user guide
[shape lights](../../guides/shape-lights.md) ("Shadows and fills").

## Today

An `.sd`'s `ESD_TSRELight` (or a glTF light) says its `Type` (`Point`,
`Spot`) and what shadows it (`Shadows ( Scene | Own | None )`; default
`Scene` for a spot, `None` for a point). With Lamp shadows on (QRhi):

| Light | Shadows |
|---|---|
| A spot, `Scene` (street and platform lamps, head lamps) | yes: cached maps, tiles over them for moving trains and people |
| A point on a train car, `Own` (cab, saloon) | yes: a cube in the car's frame (task 46 C) |
| A point on a train car, `Scene` | no, by design (a cube redrawn every frame), told in the log |
| A point on a world object, any `Shadows` | **no**: `RhiRenderer::assignLampShadows` takes a lamp that is not a car's own only when it is a spot |

Point lamps in the scene were set aside on 2026-11-07 ("maybe one day, no
use seen"). The guide reads as if they cast: `Scene` "everything around
the lamp ... a street lamp", a point "shadows all round (six maps, a
cube)", `Own` "on a world object as `Scene`". To correct with this task's
result.

## What there is to build on

- **Static spot maps (46 B)**: a map a lamp in the world's frame, keyed by
  the lamp's tile and place (`lampShadowKey`), drawn from the static
  casters in its reach and redrawn when they change (per-lamp
  signatures); at most `TSRE_LAMP_SHADOWS_PER_FRAME` (2) maps drawn a
  frame; two sets (fine and coarse), sizes and counts by the Lamp shadows
  quality (Low 128 coarse at 256; Medium 16 fine at 512 and coarse at
  256; High 16 fine at 1024 and coarse at 512); maps end 100 m from their
  lamp (`LampShadowFar`).
- **Tiles for moving casters (46 A, 54)**: a lamp whose view holds a moving
  car or a person takes a tile, a layer after the maps': its cached map
  copied in (through a staging layer) and the movers drawn over it (cars
  as boxes, the cab ridden with its shapes, people with theirs); the
  nearest 16 every frame, the rest every other. Measured: nine tiled
  lamps at the standing EMU, the copies 0.5 ms of the GPU, the tiles'
  passes 0.15, the view +0.45 to 0.9; people's tiles at Zawiercie 0.24 ms.
- **Cubes (46 C)**: six layers of the coarse set a cube (`cubeBase`, slots by
  `cubeOwners`), the frame of a car's axes with the lamp at the origin
  (`cubeFrame`), a face's matrix (`cubeFaceMatrix`), the nearest 4
  (`TSRE_LAMP_SHADOWS_CUBES`), one cube drawn a frame; a cube's six faces
  of 512, 1.42 ms of the GPU when drawn. The shader takes any point with
  a shadow layer as a cube (`LocalLights.glsl`, `localLightCubeClip`; the
  fog's `lampCubeClip`): no shader change for world cubes.

## Design (proposed)

1. **Static cubes for world point lamps.** A point lamp on a world object
   with `Scene` (or `Own`, as the guide says: on a world object as
   `Scene`) takes a cube in the world's frame: the world's axes, the lamp
   at the origin (`cubeFrame` with an identity box), its near and far as
   a spot map's. Kept and keyed as a spot map (`lampShadowKey`), drawn
   from the same static casters, redrawn when they change. Its faces count
   as maps against the per-frame limit (a cube drawn over three frames at
   two maps a frame), the lamp unshadowed until its six are in. Slots: the
   coarse set's cubes, shared with the cars' own lamps' (theirs first);
   how many by the quality, to measure (a start: Low 4, Medium 12, High
   24). Memory: six layers a cube, 0.75 MB at 256 and 3 MB at 512 (16-bit
   depth).
2. **Moving casters: trains and people.** A cube's face is a map with a 90
   degree view, so it takes the tiles' way: a lamp whose cube holds a
   moving car or a person (any face's view) takes tiles, its cached faces
   copied in and the movers drawn into the faces whose view holds them.
   The shader finds a face at the cube's first layer and the face's number,
   so either:
   - **a. Whole-cube tiles** (first): six tile layers in a row, all six
     faces copied, the movers drawn only where seen; the light points at
     the tile's first layer. No shader change; six copies a tiled lamp
     (copies were the tiles' main cost).
   - **b. A face table** (if the copies cost): the light holds where each
     face is (its cube's layers and a mask of tiled faces with their
     tiles), only the faces seeing movers copied (a platform lamp: the
     face down and the one toward the track, about two). Light data and
     shader change: measure the ET22 cab view and Prudnik for a branch's
     cost in the lit shaders (task 50's lesson).
   Tiles shared with the spots' (16 every frame, the rest every other).
   The trains' own head lamps stay spots, unchanged.
3. **Points on cars with `Scene`** stay unshadowed (unchanged).
4. **The default** for a point on a world object stays `None` (the user,
   2026-12-11: "Keep none, so that more expensive cube is a well
   rethinked decision"): authors add `Shadows ( Scene )` to the point
   lamps that should cast.
5. **The fog**: its lamp light through world cubes as through cars' (check
   `lampCubeClip` takes any cube).

## Measuring

- Content: our own example (the user, 2026-12-11: "Make your own
  example"), a station lit by point lamps with `Shadows ( Scene )`.
- By night on the Deck, the user's profile with the frame cap lifted: a
  train standing (cached), one passing (tiles), the crowd (tiles); the
  same station with spot lamps (today's path) for comparison. Frame log
  GPU totals and pass times; the frames drawing cubes; memory.
- Images: the platform's shadows under each lamp, the train's shadow
  sweeping the platform, people's shadows; no seam at the cube's faces.

## Steps (one at a time, each on the user's go)

0. Test content and the baseline (points unshadowed, spots as today).
1. Static world cubes (slots, cache, drawing over frames): images, cost,
   memory.
2. Moving casters, whole-cube tiles: a train passing, people; the face
   table only if the copies cost.
3. The default decided; the guide corrected.
4. Merge on the user's word.

## Questions

- Answered 2026-12-11: the default stays `None`; our own example; the
  plan committed and built (the user: "Ok, commit and implement").
- Cubes per quality: how many point lamps a station has within view (to
  measure on the example).
