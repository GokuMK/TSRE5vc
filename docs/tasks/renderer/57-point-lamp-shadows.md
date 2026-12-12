# Task 57 - Point lamps' shadows in the scene

Status: planned 2026-12-11 on `feature/point-lamp-shadows` (worktree
`../TSRE5vc-indexed-shapes`), the user's go ("We do 2 and based on result we
correct the guide"). Users ask for it: stations whose lamps are point
lights cast no lamp shadows. Steps 1 and 2 built and measured 2026-12-12
(Results below), the guide corrected; the user, 2026-12-12: "Leave as it
is for now. Let's commit and then merge with main" (the presets and the
tiles' frequency as built; the Questions below left open). Merged into
main 80e94dde (2026-12-12).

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
   two maps a frame), the lamp unshadowed until its six are in (as built:
   a limit of their own, `TSRE_LAMP_CUBE_FACES_PER_FRAME` (2), beside the
   spots' two maps). Slots: the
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
3. **Points on cars with `Scene`** stay unshadowed (unchanged). Changed
   2026-12-12: taken as `Own` (the user: "Probably better fallback than
   none?"), its car's walls stopping its light.
4. **The default** for a point on a world object stays `None` (the user,
   2026-12-11: "Keep none, so that more expensive cube is a well
   rethinked decision"): authors add `Shadows ( Scene )` to the point
   lamps that should cast. Asked again 2026-12-12 with the costs measured
   (the memory taken whether used or not): kept, as point lights are often
   small light points (a window, a sign, a lantern) and the cubes go to
   the nearest lamps, so those would take them from a station's lamps
   farther off.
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

## Built (2026-12-12)

`RhiRenderer::prepareLampShadows`, `prepareCubeTiles`, `assignLampShadows`;
no shader change.

- **World cubes (step 1)**: a point lamp on a world object, `Shadows (
  Scene )` or `( Own )`, not a fill (`Ambient`), takes a cube: the nearest
  `TSRE_LAMP_SHADOWS_WORLD_CUBES` (Low 8, Medium and High 24 since
  2026-12-12; first Low 4, Medium 12, High 24), slots in the
  coarse set after the cars' own cubes, the world's axes, near
  `ownLampNear` (the lamp's `Radius`, 0.1 to 1 m), far its reach (100 m at
  most). Faces drawn `TSRE_LAMP_CUBE_FACES_PER_FRAME` (2) a frame: a cube
  under way first, then one never drawn, then the stale one drawn longest
  ago; a new cube shows with its six faces in, a stale one until drawn
  again. Stale as a spot's map (static casters changed in reach, casters
  loading when drawn). A point with `Scene` on a car with boxes is taken
  as `Own` (`RhiRenderer::carLamp`: its car's cube, task 46 C); never a
  world cube (first built taking one while the car stood, its walls
  stopping the light there and not once it moved). A static consist's
  points keep world cubes. Checked: the ET22's 3D cab (bbb `file1.act`)
  with its ceiling points' `kabina_a.sd` saying `Scene` (a game root of
  links, `overlay-root.ps1`, `carlamp57/`) pixel for pixel as with `Own`
  in three views; with car lamp shadows off 16,000 to 40,000 pixels
  brighter (the ceiling panel, the windscreen's frame).
- **Cube tiles (step 2, design 2 a)**: a lamp whose cube reaches a moving
  car or a person (not a standing car its cube holds) takes a tile of six
  layers after the spots' tiles, the nearest `TSRE_LAMP_CUBE_TILES` (Low 4,
  Medium and High 8); the movers drawn into the faces whose view holds
  them (a frustum test a face), cars as boxes (a car in detail with its
  shapes), people with theirs, each frame. A tile is kept while its lamp
  reaches movers, so a face is copied from the cube again only when it held
  movers last frame or holds them now (all six for a new tile or a cube
  drawn since, `cubeVersion`): the face table's saving (design 2 b, two
  faces at a platform lamp) without its shader change. The light reads the
  tile drawn this frame, else its cube.
- Log: `TSRE_LAMP_SHADOW_LOG=1` adds the world cube faces drawn to the lamp
  shadows' line and a line for the cube tiles (tiled, faces copied and
  drawn, boxes, people's parts, CPU ms).

## Results (2026-12-12, the Deck)

**Example** (`C:\dev\tools\tsre-capture\lamps57\make_specs.py`, placed by
the capture harness's `objects`, a game root of links with the lamps in
SHAPES: `lamp-test-root.ps1`): Zawiercie's platform 2 (PRUDNIK) by night,
PSK_2026 at 20:19:20 (2026-12-21, clouds off); 5 street lamps (the dark
glTF pole and `tests/renderer/lights/tsre_point_lamp_light.s`, a point
with `Shadows ( Scene )`, 60 cd, 30 m) every 15 m on the open part (z 935
to 995), 7 lights hung at 3.5 m under the canopy every 20 m (z 790 to 910);
the spot twin `tsre_street_lamp_light.s`. The user's profile (Lamp shadows
High: 24 world cubes and 8 cube tiles, at 512), the frame cap lifted, the
user's window (842x755), runs alternated.

**Images**: the cubes' shadows as the spot twin's (the lamp's own pole,
cut by the spot's cone), the columns, benches and the station sign
shadowed, no seam at the faces; a person under the canopy shadowed by the
hung lamp (step 2); the S1 EMU leaving at 20:20: its side lit (its boxes'
far sides), the columns' cached shadows over it, 14 lamps' maps and cubes
drawn again once it left its place.

| Measured | GPU | CPU |
|---|---|---|
| World cubes on against off, people standing (12 cubes, no tiles) | view pass +0.4 ms (20.74 against 20.32), frame within noise | the same |
| Cube tiles on against off, people (5 moving parts: 8 lamps tiled, 13 to 15 faces a frame) | lamp tiles pass +1.2 ms (2.79 against 1.40 to 1.73) | shadows +1.2 ms (7.0 against 5.8) |
| Cube tiles on against off, the EMU leaving (7 lamps, about 25 faces, 111 boxes; 10 to 25 s of the run) | +2.0 ms (34.2 against 32.3) | shadows +2.1 ms (7.5 against 5.4) |
| Points against spots, the same layout, people | +1.1 ms, all in the lamp tiles pass (2.80 against 1.74); view the same | shadows +1.5 to 2 ms |

A face seeing movers costs about 0.08 ms of the GPU (its copy through the
staging layer and its pass) and 0.08 ms of the CPU (its pass). Faces drawn
for the cubes: 2 a frame for 1.5 s after a change (12 cubes in 36 frames),
nothing in between.

**A spot's map against a cube, one lamp** (2026-12-12, after the merge;
the user: "how much more expensive memory / gen time is it?"). Task 46's
lattice pole camera at Zawiercie by night, `BKDSlupbetOUS400380V-33mP`
(a spot down, 8.12 m, 150 cd, 40 m, cone 40/75) 6.5 m away, as it is and
with its `.sd` a point with `Scene` (a game root of links,
`overlay-root.ps1`; `lamps57/zaw-lamp-twin*.json`); High, the user's
window, alternated runs:

| | Spot map (1024, fine) | Cube (six faces of 512) |
|---|---|---|
| Memory | 2 MB (fine), 0.5 MB (coarse) | 3 MB |
| Drawn again each frame (`TSRE_LAMP_REDRAW_NEAREST` 1, 2) | 0.74 to 0.77 ms GPU, 0.9 ms CPU, 80 draws | 0.38 to 0.47 ms GPU, 2.8 to 3.6 ms CPU, 247 draws |
| A person standing 10 m off (walked from the camera) | 1 tile: about 0.07 ms GPU, 0.32 to 0.50 ms CPU | 1 face: about 0.06 ms GPU, 0.36 to 0.41 ms CPU |

The cube costs less of the GPU (its upper faces see sky) and three to four
times the CPU (six passes, the casters culled and recorded for each);
with a single mover both cost the same (a pass's fixed cost). On flat
ground under this lamp a texel is 5.9 cm everywhere in the spot's 150
degree map (a map facing down spreads its texels evenly over the ground),
3.2 cm in the cube's face down (to about 8 m from the foot), coarser in
its side faces beyond: as fine as the spot's at about 11 m (54 degrees),
44 cm at the cone's edge. Images (fixed exposure, Lamps by day: Full
strength): the shadows where both light the same; the point lights on past
the spot's cone (the garages' fronts, the tree, the farther roofs), with
its shadows there; with auto exposure the point's view 0.28 EV darker (more
of it lit), the ground under the lamp so about 18 % darker.

**Memory** (six layers a cube or a tile, 16-bit): at 512 (High) 3 MB each:
24 cubes 72 MB and 8 tiles 24 MB, the lamp shadows 284 MB in all against
188 MB without; at 256 (Low, Medium) 0.75 MB each: Medium's 12 cubes and 8
tiles 15 MB. With the stopgap counts (Low 8, Medium 24): Low 6 MB of cubes
and 3 MB of tiles, Medium 18 and 6 MB.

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
  measure on the example). The example's 12 all take cubes at Medium and
  High; High's 24 at 512 cost 72 MB whether used or not (the set is made
  whole). The user, 2026-12-12: "12 is definitely not enough ... 24 is
  'ok' but you can't force users to have high settings"; "let's do 8, 24,
  24 for now and call it done as stopgap": Low 8, Medium and High 24 (a
  preset; Medium's 24 at 256 cost 18 MB). Next, as a task of its own: more
  lamps through coarser cubes (a 128 cube 192 KB, 64 of them 12 MB; a
  third array or an atlas, so a shader change to measure in the ET22 cab),
  their limit the drawing's CPU (about 3 ms a cube whatever its size: 64
  cubes 6 to 9 s at two faces a frame), perhaps with QRhi's multiview (six
  faces in one pass, to check on the Deck).
- The tiles' cost (0.08 ms GPU and CPU a face seeing movers): the nearest
  4 each frame and the rest every other (as the spots' beyond 16)?
- With the default `None` most scenes have no shadowed point lamp: the
  world cubes and their tiles made only once one comes (72 + 24 MB at
  High, 9 + 6 MB at Medium kept otherwise)? The set made again then: its
  maps drawn anew over the next frames.
