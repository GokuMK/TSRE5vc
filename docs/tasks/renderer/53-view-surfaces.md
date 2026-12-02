# Task 53 - Cameras' and mirrors' views into textures

Status: brief (2026-11-30), for the renderer agent; the displays' side
(task scripting 11, `docs/tasks/scripting/11-view-surfaces.md`) is built on
`feature/maszyna-screens`, merged into main 2026-11-30, and shows
placeholders until this is done.

The user (2026-11-30): "it would be nice to prepare a surface for renderer
agent. Propose a solution. Like we should prepare texture a renderer is
supposed to draw into." Answers: mirrors are real reflections, a budget of
one mirror a frame; mirrors follow the reflections setting
(`core.rendering.environmentMap.enabled`); a document showing a camera is
drawn again when the camera has a new picture ("as long as renderer
updated texture in a document makes no issue"; if that turns out slow,
two display layers).

## What is there

- **The requests.** `Ui::ViewSurfaces::due` makes, after each frame's
  gather, the views due: at most one mirror (placed in the frame, the eye
  in front of its glass within 40 m, reflections on) and one camera (shown
  in the frame, due by its `RefreshRate`), the longest waiting first. Each
  is a `ViewRequest` (`src/tsre/renderer/ViewRequest.h`):
  - `view`, `projection`: submission space to camera space to OpenGL's
    clip space, column-major;
  - `frustum`: left, right, bottom, top at a distance of 1, so a band's
    projection is `QMatrix4x4::frustum(l * n, r * n, b * n, t * n, n, f)`;
  - `nearest`, `farthest`, `eye`;
  - a mirror's `clips` and `plane`: the glass's plane, n . p + d >= 0 kept
    (the scene in front of the glass);
  - `flipped`: the projection mirrors the picture (a mirror's mostly), so
    the triangles wind the other way;
  - `texture` (0: make one of `width` x `height`), `bottomRowFirst`, and
    `drawn` set back by the renderer.
- **The call.** `RouteEditorGLWidget` after the water's reflection, before
  the frame's own view (`Ui::RouteDisplays::views`, then
  `renderer->drawViews(views)`, then `viewsDrawn`). `Renderer::drawsViews`
  (false in the base) and `Renderer::drawViews` (draws none) are the two
  entry points to implement in `OpenGL3Renderer` and `RhiRenderer`.
- **The mirror's matrices.** The eye reflected in the glass's plane,
  looking out through the glass; the frustum through the glass's corners,
  its near plane the glass's (`Ui::ViewSurfaces::mirrorMatrices`). So the
  texture lies on the glass square by the square's own texture coordinates,
  right for the eye where it is now: no screen-space sampling, nothing in
  the water's shader. Tested in the displays suite: each texel shows what
  the eye sees through its place on the glass. A glass that is not the
  whole square (`Outline`: an analog mirror's round or cut corners) is
  drawn as that shape's mesh with the square's texture coordinates
  (`Ui::ShapeDisplays`); the view is still the square's, nothing to do
  here for it.
- **Where the textures go.** `RenderItem::Material::textureObject` (the
  mirror's glass square, a `View` display's square or replaced texture) and
  `UiDrawList::objectTextures` (a document's `<img src="view:name"/>`; both
  UI drawers take them: `GlUiDrawer`, `RhiUiDrawer`). Freed with
  `releaseUiTexture` when the surface goes (`Ui::ViewSurfaces::prepare`).

## To do

1. `drawsViews()` true and `drawViews` in both backends: for each request,
   a target (for now the cube's face size, the request's size a
   recommendation: review) made once, kept while the request names it,
   colour and depth; the scene drawn into it from the gathered queue as
   the water's reflection is (`Renderer::renderLayeredView` with a
   `LayeredView` from the request: `view`, the projection from `frustum`
   per band, `limits.maxDistance` from `farthest`, a mirror's `plane` as
   `mirrorPlane`), then its mipmaps; `drawn` set, `texture` the target's.
2. Orientation: the texture's first row the view's top, its first column
   the view's left, as `drawUiTexture`'s (`bottomRowFirst`: the other way);
   a `flipped` request (or a y flip for the rows) culls the other face.
3. Colours: what the glass shows is drawn as painted (`Glass`: unlit, auto
   exposure undone), so the view's final colours, tone-mapped as the main
   view's. Fog yes; the main view's own post passes (motion blur, TAA,
   AO, shafts) no: `secondaryView` already leaves most out.
4. What is drawn: the world and the trains, shadows from the maps as they
   are; a level-of-detail bias for the small target. The gather is the
   environment cube's, and it does not yet hold what lies behind the
   camera past 150 m (review: the user's decision, one fix for both).
5. The cab: while the eye is in a cab, check what of its own train a
   mirror shows (the train's exterior may not be drawn in the cab view).
6. Cost: per view at a mirror's 171 x 256 and a camera's 512 x 384, on
   llvmpipe and on the Deck, the CPU's as well as the GPU's (review,
   below); one budget a frame for mirrors and cameras together (the
   user's, review below), not `Ui::ViewSurfaces::MirrorBudget` and
   `CameraBudget` apart.
7. Tests: a check that a request is drawn into its texture the right way
   up and round (a coloured object in front of a camera, read back), both
   backends; a capture with a mirror and a camera on a vehicle.

## Review (2026-12-01)

The user's points first, then what the code showed.

- **One budget for mirrors and cameras** (the user): a frame draws at most
  N views of either kind (`Ui::ViewSurfaces::due` picks from one list),
  not one mirror and one camera apart. The Impuls's cab wants two mirrors
  and four cameras on its monitor at once: with N = 1 each is drawn about
  every sixth frame. The order then matters: a mirror's picture goes stale
  with every frame (the eye and the train move: 8 m a 5 frames at 120
  km/h and 20 fps), a camera's only against its `RefreshRate`, so the
  most overdue first with a mirror's lateness counted in frames and a
  camera's against its rate. N and the order are the user's to settle on
  measurements (step 6).
- **Motion blur smears the mirrors' squares while the train moves** (the
  user). Not the view's picture: the square's own velocity. A car's
  displays are pushed inside its push, with the car as the motion owner
  (`Eng`, `RouteDisplays::pushCar`), but `Ui::ShapeDisplays::push` gives
  the square a matrix from the frame's storage (`s.square->msMatrix =
  queue.frameMatrix(...)`), a new pointer each frame; the motion key holds
  `packet->msMatrix` (`QueueRenderer::motionOf`), so the square never
  finds its last frame, is taken as new (its last matrix this frame's)
  and the blur moves it as still world by the camera's motion. Every
  display square on a moving car (the cab's screens too) has it. Fix: the
  square's matrix in the display's own storage (`Shown`), the same pointer
  each frame (or a motion part per display); check with motion blur 60 in
  the Impuls's cab, moving.
- **The gather leaves out what lies behind the camera** (step 4 assumed
  the environment map shows it does not): `WorldObj`, `StaticObj` and
  `TrackObj::pushRenderItems` drop an object more than its size + 150 m
  away when it is behind the camera (`zz > 0`), and with `skipLevel == 1`
  when it is outside the view's cone. The cube draws to 300 m
  (`core.rendering.environmentMap.objectDistance`), so its back faces
  already miss 150 to 300 m. A mirror looks back by its nature: past
  150 m behind the eye its picture would have terrain and trains (and no
  buildings, signals, catenary). Terrain's own cut is commented out.
  **Decided (the user, 2026-12-01):** the views share the environment
  cube's gather, so the gather holds what the cube needs all round, to
  its object distance (one fix for the cube's back faces and the views).
  An `.sd`'s `Resolution` and `Far` are recommendations only: for now the
  views take the cube's values (`core.rendering.environmentMap.faceSize`,
  `objectDistance`, the cube's `ViewLimits`: `minAngularRadius` by the
  target's texels, terrain's distance). Performance work is done with the
  cube's, later.
- **Four cameras on the Impuls's monitor, not two** (checked,
  `newag_lusterka.lua`): its top row the cab's own `-left` and `-right`,
  its bottom row the train's other end's (`c-right`, `c-left` on the
  36WEa), cameras a train's length apart: four pictures to draw, besides
  the cab's two mirrors.
- **The CPU's cost** (renderer task 52, the user's Prudnik ride): the
  draws' recording is about 0.9 µs a draw on the Deck (by the profile's
  share: 15 ms for 16,700 draws), and the cube's two faces about 6 ms of
  CPU measured (turned off), 12 ms by the profile's share. A view
  costs about its draw count times that, on top of a CPU already at 41 ms
  there. Measure with `TSRE_FRAME_LOG` (paint) on a moving ride, not only
  the GPU; savings come later with the cube's (above).
- **Exposure:** the view tone-mapped with the main view's exposure of the
  frame (no adaptation of its own, or a mirror would pump against the cab
  view), no bloom; the lamps' glow splats are a pass of the main view
  (decide: in or out).
- **Order in the frame:** the views use the lamps' maps and tiles
  (`prepareLampShadows`, once a frame, under the cube's first face), so
  they come after it.

## Built (2026-12-01, `feature/view-surfaces`)

- **The squares' motion blur:** a display square's matrix in the display's
  own storage (`Ui::ShapeDisplays::Shown::matrix`), the same pointer each
  frame. The Impuls's mirror squares at 100 km/h with motion blur on:
  smeared before, sharp now, the world through the window still blurred.
- **One budget:** `Ui::ViewSurfaces::due` picks from one list, the most
  overdue first (a mirror's lateness since it was drawn, a camera's past
  its rate); `ViewBudget` 1, `TSRE_VIEW_BUDGET=n` to try more.
- **`drawViews`, both renderers** (`RhiRenderer`, in `RhiReflections.cpp`;
  `OpenGL3Renderer`): a target per request, kept while the request names
  it (QRhi: a `RhiTextures` half-float texture and a depth, all sharing a
  1 x 1 template's pass so their pipelines are one set; OpenGL: a
  framebuffer, half floats); drawn with `renderLayeredView`, then
  mipmapped. `LayeredView` gained `clipPlane` and `flipped` (the water's
  `mirrorPlane` ties the two): a glass clips at 1 cm in front of it (not
  its own square, 2 mm out, nor its housing), its flip turns the triangles.
  A view leaves out the draws using its own texture (QRhi: sampled where
  drawn is not allowed). OpenGL's rows are flipped in the projection for
  the top row first. The views share the cube's cheap shadow lookups and
  its draws within its limits (`cubeLikeTarget`), not its band-uniform
  shortcut (the water's reflection changes the frame's uniforms between).
- **Colours (step 3 corrected):** the texture holds the scene's display
  colour with the main view's exposure in it, before the tone curve: the
  glass shows a texel as painted (`unlitScale` undoes the exposure) and the
  final pass applies the curve once with the rest. A tone-mapped picture
  there would be curved twice. (The exposure itself was added later the
  same day, below.)
- **The cube's values for now** (review): the cube's face size along a
  view's longer side (the `.sd`'s aspect kept), its limits
  (`RouteEditorGLWidget::environmentLimits`). **The gather all round:**
  `WorldObj::gatherDirectionDistance`, the cube's object distance while the
  cube is on (`TSRE_GATHER_ALL_ROUND=0`: 150 m, as before), for `WorldObj`,
  `StaticObj`, `TrackObj`.
- **The frame log:** `views_ms` (the water's reflection and the views, out
  of `scene_ms`).

Measured:
- The gather all round, task 52's Prudnik cab ride (no view surfaces), 180 s
  rides back to back: CPU paint +1.1 and +0.4 ms (the cube's faces +0.9 and
  +0.1), the GPU the same: within the runs' spread.
- A view at bbb (the Impuls driven, one view a frame, the user's profile's
  cube face): 0.64 ms of the CPU (`views_ms`, paint +0.8 ms), 1.06 ms of the
  GPU (`TSRE_GPU_PASS_TIMES`); the frame cap hides it in the GPU's total.
  A heavy scene costs more (about a cube face's): later, with the cube's.
- Tests: the displays suite's camera and mirror drawn and read back on
  OpenGL (each marker where the request's matrices put it: top row first,
  left left, the mirror's flip); 87 passed, 2 failed (`QFile::link` makes
  a `.lnk` on Windows, not a link: unrelated).

Seen (the user, the same day):
- **QRhi's orientation:** the right Impuls's monitor shows its cameras
  upright (QRhi). The captures had a different Impuls.
- **The Impuls's mirrors** are folded by default (the cab's `mirrors`
  switch, Shift+V, unfolds them); folded, a glass faces the cab. Unfolded,
  they show the train's side and the ground, not angled for the driver's
  eye (content): `Aim` below turns the glass in its housing.

## Later the same day (2026-12-01)

- **`Aim ( x y )`** (the user: for models whose mirror arm does not turn):
  an `ESD_TSREMirror`'s glass turned in its housing, degrees about the
  square's own x, then y, as its `Rotation` (`ShapeDisplays::Display::aim`,
  mirrored with it for glTF axes). `Ui::ShapeDisplays::squareMatrix(...,
  aimed)` gives the turned glass's face (`ViewSurface::aimedFace`);
  `ViewSurfaces::mirrorMatrices` reflects the eye in that plane through the
  glass's centre, the frustum, near plane and clip still the glass's own
  (the picture fits the square, the housing stays out). Exact for the eye,
  approximate at the glass's edges: a few degrees.
- **Clouds in the views (QRhi):** each view a `CloudView` of its own (its
  history; drawn every few frames from its own camera) at the cube's preset,
  `applySecondaryClouds` for `TargetViewSurface`; the first view's owns the
  pipelines the others share, all freed with it (`releaseViewClouds`, also
  from `releaseCloudBuffers`). `TSRE_VIEW_CLOUDS=0` leaves them out (to
  measure). The OpenGL renderer draws no clouds anywhere. Checked that they
  are made and drawn (a trace); not seen in a picture: from the driver's
  seat and from every eye tried outside, the Impuls's mirrors show the train
  and the ground, not open sky.
- **The views' exposure:** the glass's light material (-8) and the PBR
  unlit preset undo the exposure (`unlitScale`), so a texel reached the
  screen without it: right at noon (exposure 1.19), far too dark by dusk and
  night. `RhiRenderer::exposeView` scales a view's colour by
  exposure^(1/2.2) after it is drawn (a blend pass, its constant; one
  pipeline for all views). The same for the monitor's `view:` pictures.
- **A crash, found and fixed:** the user saw Windows' "memory at
  0xFFFFFFFFFFFFFFFF could not be read". amdvlk64 at the frame's end; the
  validation layer: a pipeline barrier on a freed buffer. In about a third
  of the captures with views (none without): a view's placeholder drawn at
  the frame's start (`drawUiTextures`, several times in a frame of the first
  view's loading) and let go in the same frame once its view was drawn
  (`ViewSurfaces::prepare` → `releaseUiTexture`): its `RhiUiDrawer` deleted
  its buffers at once, and QRhi's pass tracking read them at the frame's
  end. The drawer's destructor now uses `deleteLater` (deferred within a
  frame, a plain delete outside one). After it: 0 of 6 runs with the
  error, all written. Found with gdb at the validation layer's break and a
  log of `QRhiBuffer`s made and deleted (`C:\dev\tools\tsre-capture`:
  `capgdb.ps1`, `qrhibuffers.py`).
- **No placeholders by default** (the user): before a surface's first view
  nothing is shown (a mirror's glass is the model's, a monitor its own
  picture); `TSRE_VIEW_SURFACES=placeholder` shows them instead of the
  views, to place cameras and mirrors (`ViewSurfaces::forceMode` for
  tests).
- The guide (`docs/guides/displays.md`, `.pl.md`, section 12): `Aim`, the
  views drawn, the budget, the environment map's values, the placeholders.
- Tests: the displays suite, `Aim` read from the `.sd`; a glass turned 10
  degrees shows the ray reflected in it at its centre (20 degrees), each
  texel still on the glass; no placeholder by default, one with
  `placeholder`: 89 passed, 2 failed (the `.lnk` ones).

Not yet: the lamps' glow splats in the views, a level-of-detail bias, the
own train's exterior from the cab (step 5), a QRhi readback test; the
views' cost with the cube's (later, the user).

## Trying it

**On bbb (the user, 2026-12-01):** activity 3 (`file3.act`, "New
Activity3", 12:00, path `rond`) drives the service `impuls`, the consist
`36WEa-019 maszyna` (MaSzyna's Impuls, `36wea-a_pk`, `-b_pgz`, `-c_pk`),
with the test kit's `.sd` (mirrors, the cab's cameras) already in
`TRAINS/trainset/pkp/impuls_v1/main` of `C:\trainsim`.

Elsewhere:

A scratch game root: `ROUTES/`, `GLOBAL/tsection.dat` (a link), and a
vehicle folder linking an MSTS shape and its textures, with an `.sd`:

```
ESD_TSREMirror ( Name ( left ) Position ( -1.45 2.49 8.0 ) Rotation ( 0 180 0 ) Size ( 0.3 0.4 0 ) )
ESD_TSRECamera ( Name ( "rear-left" ) Position ( -1.5 3.0 8.2 ) Rotation ( 0 180 0 ) )
ESD_TSREDisplay ( View ( "rear-left" ) Position ( -1.46 1.8 4.0 ) Rotation ( 0 -90 0 ) Size ( 1.2 0.9 0 ) )
```

(the ED78's left side, `OR_PSK_NEW/TRAINS/TRAINSET/ED78_31WE`); the Shape
Viewer's capture (`--test-suite shape-viewer-capture`) shows the
placeholders with `TSRE_VIEW_SURFACES=placeholder`.

Content to test on: the set `~/view-surfaces/sets/maszyna-sd-views-20261130.zip`
(MaSzyna's mirrors on their glass, the Impuls's four mirror cameras; unzip
over MaSzyna's root or a copy of it) and the Impuls's monitor document
(`newag_lusterka.rml` in the user's `assets/displays`): an Impuls driven or
ridden, its cab's monitor showing the cameras, its mirrors the scene. In the route view the vehicle in a consist, driven or
ridden. `TSRE_VIEW_SURFACES=placeholder` shows placeholders instead of
the views, `TSRE_VIEW_SURFACES=off` leaves the surfaces out.
