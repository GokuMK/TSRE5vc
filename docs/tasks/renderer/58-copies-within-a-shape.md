# Task 58 - Copies Within A Shape

## Objective

A glTF mesh that several nodes of one shape draw becomes one instanced draw
instead of one draw per node: bolts, seats, windows, springs. First step of
the layout for detailed vehicles
([shapes task 24](../shapes/24-baked-vehicle-layout.md)).

Status: built and measured on tsre-dev and merged 2026-12-15 (from
`feature/shape-instancing`); the Steam Deck is open. The user, 2026-12-15:
"Reused parts need new TSRE work. [...] yes, it's required", then "Then
proceed with first task".

## Why

assets-gen's Y coaches draw about 10,000 node and primitive pairs a frame
from 3,492 (174A-10) and 4,141 (111A-20) distinct primitives. Until now only
several objects of the same shape shared a draw: each node's matrix is the
packet's `msMatrix`, a uniform, so two nodes could not.

## Design

- **A packet can hold copies** (`RenderItem::Copies`): a matrix and a
  bounding sphere each, in the shape's space, in place of `msMatrix`. The
  packet's own bounds enclose them all.
- **The queue works out each copy once**, at submission: its full matrix and
  its sphere. The entry stays one in the queue, in its sorting and in the
  first test of every view.
- **Every view and shadow map culls the copies one by one**, by the tests
  each part had as a packet of its own: the frustum, the view distance, the
  smallest size drawn, a lamp's reach. So a small bolt still drops out at its
  own distance, not at its coach's.
- **Nothing changes in the shaders.** The instance matrix is the object's
  times the copy's; `uMSMatrix` is the identity. Several objects of one shape
  still share the draw, now with all their copies.
- **Left as one packet per node:**
  - blended and transmissive parts, sorted back to front on their own;
  - shapes with animations or skins, whose nodes each have a pose;
  - part picking in the Shape Viewer, which needs an id per part.
- Mirrored copies are separate from unmirrored ones (the front face turns).
- **A queue says whether it draws copies** (`RenderQueue::drawsCopies`); one
  that does not gets a packet per node, as before.
- `TSRE_SHAPE_COPIES=0` turns it off, for comparisons.

## Plan

- [x] The queue, both renderers and `GltfShape`.
- [x] A test suite: copies against single packets in culling, limits, lights,
  motion and shadow casters.
- [x] The coaches' images as without it; draws and frame times before and
  after, on this PC.
- [ ] The Steam Deck, when the user is there.

## Results (2026-12-15, tsre-dev: Ryzen 9 3900X, RX 5600 XT)

Baseline: main eebf9a25, the same build options. assets-gen's
`quantized-png` files, built before its report 94.

**Draws in one view, Shape Viewer:**

| | Before | After |
|---|---:|---:|
| 174A-10 | 9,731 | 3,677 |
| 111A-20 | 9,971 | 4,178 |

A little above the 3,492 and 4,141 distinct primitives: mirrored copies and
blended parts stay apart.

**Ten coaches beside PRUDNIK's start**, 1280 x 800, shadows and the
environment map on, the camera moving 1.5 m a view: medians of 110 views, two
runs of each build in turn. The route alone draws about 2,900.

| | Draws | CPU (ms) | Whole frame (ms) |
|---|---:|---:|---:|
| Along the platform, before | 25,800 | 71.3, 75.1 | 92.9, 96.3 |
| Along the platform, after | 12,800 | 42.6, 43.8 | 59.3, 61.8 |
| Through the coaches, before | 23,900 | 68.7, 69.2 | 92.4, 93.7 |
| Through the coaches, after | 11,900 | 39.7, 40.6 | 59.8, 60.8 |

The whole frame includes the harness's wait for the GPU and its readback, so
it is longer than a frame on screen; its difference is the gain.

**Content without copies:** Prudnik's freight station
(`cpu-profile-prudnik.json`, QRhi's null backend), the CPU's paint 16.3 and
15.9 ms before, 16.1 and 16.0 ms after.

**Images:** with `TSRE_SHAPE_COPIES=0` every view is the baseline's, pixel
for pixel. With copies, at most 0.05 % of the pixels differ by more than 16
levels on QRhi and 0.07 % on the native renderer: single pixels along edges,
as the matrices are now multiplied on the CPU. Looked at enlarged where they
differ most (a window's seal): one row of pixels rounds the other way.

**Native OpenGL renderer:** draws halve as well. Its counts depend on which
faces of the reflections the counted frame drew; compare runs of one phase
(`away` equal).

**MSTS content** (the user, 2026-12-15: "Do you think that there could be a
resonable risk of regression on standard msts content with those changes?"):
MSTS shapes never make copies, but their packets go through the same changed
queue code. Baseline against new build, 1280 x 800, shadows, environment map,
water reflection, fixed and moving lamp shadows and motion blur on, 144 pick
points a view:

| Scenes | Views | QRhi | Native OpenGL |
|---|---:|---|---|
| TRAINS: standing consists, day, evening, night | 3 | identical | identical |
| BBB `file2.act`: inside cars, cab end, side | 5 | identical | identical |
| PRUDNIK timetable: in a car, behind a train, two with motion, Katowice | 6 | within the noise | within the noise |
| PRUDNIK: 8 places by day and night, forest, freight station | 19 | within the noise | not run |

No pick differs anywhere. The noise is the baseline against itself: at most
RMSE 0.03 on QRhi. On the native renderer the two views behind a train differ
more from run to run, with either build: seven runs of each give at most RMSE
3.10 and 1.01 % of the pixels within the baseline, within the new build and
between them.

The 19-view run ends in a segmentation fault after its last image, with the
baseline as well: the program exits while `WorldCells` still bakes on its
pool. Not from this task: noted in [task 55](55-world-cells.md) under "Left".

## Checks

- `--test-suite=shape-copies` (22 checks): the same objects submitted with
  copies and as single packets give the same draws in views all round, under
  the view's limits, in the sun's, the enclosure's, the lamps' and the cars'
  shadow maps, with the same lights and motion; the packets a glTF makes.
- gltf-lod 51, gltf-quantization 38, gltf-skin 81, e3d-shape 89,
  car-animation 18, shape-lights and shape-materials as the baseline; ctest
  11/11.
- The train: `tests/renderer/y-coach-train/`. `coach-root.sh` makes a game
  root of links with the coaches; `stills.json` for images, `moving.json` for
  times (`--test-suite=renderer-capture`, then `renderer-compare`). Start it
  with `QT_SCALE_FACTOR=0.3333334` on this screen and
  `--set core.rendering.timeOfDay.running=false`, else no view settles.

Not tested with content: copies on a moving train. glTF rolling stock is not
on this PC; the suite covers their motion vectors and shadows.

## What is left for the next steps

About 3,700 draws a coach are its distinct parts. Only merging them (the
bake, shapes task 24) goes further. The triangles are as many as before:
levels of detail are for those.

## Later

- A level of detail per copy: the copies' lists made each frame, per level
  (shapes task 24).
- `EXT_mesh_gpu_instancing` in glTF files would fill the same lists.
