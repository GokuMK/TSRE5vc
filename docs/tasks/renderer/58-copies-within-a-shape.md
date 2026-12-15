# Task 58 - Copies Within A Shape

## Objective

A glTF mesh that several nodes of one shape draw becomes one instanced draw
instead of one draw per node: bolts, seats, windows, springs. First step of
the layout for detailed vehicles
([shapes task 24](../shapes/24-baked-vehicle-layout.md)).

Status: started 2026-12-15 on `feature/shape-instancing` (worktree
`../TSRE5vc-shape-instancing`). The user, 2026-12-15: "Reused parts need new
TSRE work. [...] yes, it's required", then "Then proceed with first task".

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

- [ ] The queue, both renderers and `GltfShape`.
- [ ] A test suite: copies against single packets in culling, limits, lights,
  motion and shadow casters.
- [ ] The coaches' images as without it; draws and frame times before and
  after, on this PC.
- [ ] The Steam Deck, when the user is there.

## Later

- A level of detail per copy: the copies' lists made each frame, per level
  (shapes task 24).
- `EXT_mesh_gpu_instancing` in glTF files would fill the same lists.
