# Task 54 - People in the lamps' shadows

Status: merged into main from `feature/people-lamp-shadows` (2026-12-01;
built 2026-11-28, numbered 53 in its commits).

The user (2026-11-28): "Humans don't cast shadows in local lights (lamps
etc). Sun shadows work."

## Why not

The sun's maps are drawn every frame with whatever moves, people among
them (their skinned shadow program). A lamp's map is drawn once and kept
(task 46 B): it holds only what stands still (`DrawInstance::lampStatic`,
`QueueRenderer::planLampCasters`). People are pushed as animated
(`Crowd::push`), so no lamp map ever held them. Moving trains reach the
lamps another way (task 46 A): a lamp reaching a moving car takes a tile,
its map copied in each frame and the cars drawn over it, and a train's
head lamps' maps are drawn each frame. Both know a train by its cars
(`RenderQueue::setLampStatic`'s owner, `CarBox`); people have no car.

## Done

- `RenderQueue::setLampMoving`: following submissions move on their own,
  without a car (`DrawInstance::lampMoving`); `Crowd::push` sets it for
  its people (the station people, the characters' crowd).
- `QueueRenderer::gatherMovingCasters`, once a frame in
  `prepareLampShadows`: those casters (a person's shadow level where it
  has one, else its view's parts; impostors cast none).
- **The tiles** (`prepareLampTiles`): a lamp reaching people in its view
  takes a tile as one reaching a moving car (the same budget: 16 fine,
  the rest of 64 coarse; the nearest 16 every frame, the others every
  other frame), the people drawn over its copied map with their own
  shapes (`planGivenCasters`, the skinned lamp shadow program).
- **The moving lamps' maps** (trains' head lamps, drawn each frame): the
  people in their reach and view among the casters (`planLampCasters`'s
  `moving`).
- `TSRE_LAMP_PEOPLE=0`: none, as before (to compare).
- `TSRE_LAMP_SHADOW_LOG`'s tile line counts the people's parts drawn and
  in all.

Not done: a car's own lamps (task 46 C, the cab's and coaches' maps) take
only their car's parts, so passengers inside cast nothing in them. When
people ride inside trains (humans task 09) they could be pushed with their
car as the owner.

- People's instances are counted as queued (`lampMovingQueued`): with
  none, the gathering's walk through the queue is skipped (0.07 ms a
  frame at Zawiercie's platform when there are people).

## Measured (2026-11-28)

PRUDNIK, `PSK_2026`, with `--set core.rendering.timeOfDay.date=2026-12-21`
(the profile's date is in July: 20:19 is daylight then; the world's clock
follows the simulation's, a view's `"time"` does not hold against it),
the user's profile (lamp shadows High, people quality 2), 1920 x 1080.
Specs in the session's scratchpad (`people-zaw-*.json`).

- **The character under a street lamp** (task 46's lattice pole camera at
  Zawiercie, `-5373,14873,834.27,341.11,926.10,333.13,-58.21`; walked 2.5 s
  forward from it, then seen from it): with people its shadow lies on the
  ground beside its feet, without none; the lamp takes a tile for it (1
  tile, 0.23 ms of the CPU for the tiles' passes). The shadow starts a
  little off the feet (the lamp map's size and bias).
- **Zawiercie's platform, train 147 (1836_KS_S1) standing at 20:19:20,
  from its front**: 12 lamps tiled for people, 19 parts drawn in them; the
  tiles 0.24 ms of the GPU (`TSRE_GPU_PASS_TIMES`; without people the
  standing train needs no tile there), their CPU 1.1 against 1.3 to 1.5 ms
  with the cars' boxes. The image the same as without (two runs each, the
  second pair identical to the pixel): of some 30 people in view 7 parts
  cast (impostors cast nothing), those near the camera under the canopy,
  where the lamps barely reach. A person must stand in a lamp's light and
  near enough to cast for it to show.
- Raszowa (the people's usual test spot) has no shadowed lamps; at 22:07
  the IC 177 starts short of Zawiercie's platform, no people.
- Tests: ctest 11/11, `local-lights` 17/17; `humans-crowd` with the basic
  pack (`TSRE_HUMANS_SHAPES` at appdata's humans) offscreen 50 passed, 16
  failed, the same 16 with main's build.

## Later, if measurements or reports ask for it

**People waiting in the cached maps.** People standing in place (waiting
on a platform) could go into the lamps' cached maps as a standing train
does (2 s still), and only those walking would need tiles. Their idle
animation would stand still in the lamps' shadows, likely unseen at the
maps' size. The risk: a map is drawn again (all its static casters)
whenever someone in its reach starts or stops walking, dearer than a
tile; on a busy platform that could be often. Waits for measurements of
the tiles and for user reports (the user, 2026-11-28).
