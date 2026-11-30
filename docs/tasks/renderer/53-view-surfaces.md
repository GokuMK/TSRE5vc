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
   a target of its size (made once, kept while the request names it),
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
   are; a level-of-detail bias for the small target. Check that the gather
   holds what a mirror looking back or a camera on another car sees (the
   environment map's faces suggest it does: culling per view at draw
   time).
5. The cab: while the eye is in a cab, check what of its own train a
   mirror shows (the train's exterior may not be drawn in the cab view).
6. Cost: per view at a mirror's 171 x 256 and a camera's 512 x 384, on
   llvmpipe and on the Deck; the budget (one mirror, one camera a frame)
   is `Ui::ViewSurfaces::MirrorBudget` and `CameraBudget`.
7. Tests: a check that a request is drawn into its texture the right way
   up and round (a coloured object in front of a camera, read back), both
   backends; a capture with a mirror and a camera on a vehicle.

## Trying it

A scratch game root: `ROUTES/`, `GLOBAL/tsection.dat` (a link), and a
vehicle folder linking an MSTS shape and its textures, with an `.sd`:

```
ESD_TSREMirror ( Name ( left ) Position ( -1.45 2.49 8.0 ) Rotation ( 0 180 0 ) Size ( 0.3 0.4 0 ) )
ESD_TSRECamera ( Name ( "rear-left" ) Position ( -1.5 3.0 8.2 ) Rotation ( 0 180 0 ) )
ESD_TSREDisplay ( View ( "rear-left" ) Position ( -1.46 1.8 4.0 ) Rotation ( 0 -90 0 ) Size ( 1.2 0.9 0 ) )
```

(the ED78's left side, `OR_PSK_NEW/TRAINS/TRAINSET/ED78_31WE`); the Shape
Viewer's capture (`--test-suite shape-viewer-capture`) shows the
placeholders today.

Content to test on: the set `~/view-surfaces/sets/maszyna-sd-views-20261130.zip`
(MaSzyna's mirrors on their glass, the Impuls's four mirror cameras; unzip
over MaSzyna's root or a copy of it) and the Impuls's monitor document
(`newag_lusterka.rml` in the user's `assets/displays`): an Impuls driven or
ridden, its cab's monitor showing the cameras, its mirrors the scene. In the route view the vehicle in a consist, driven or
ridden. `TSRE_VIEW_SURFACES=placeholder` keeps the placeholders,
`TSRE_VIEW_SURFACES=off` leaves the surfaces out.
