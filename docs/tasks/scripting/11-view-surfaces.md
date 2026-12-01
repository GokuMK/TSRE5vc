# Task 11 - View surfaces: camera monitors and mirrors

Status: the go (2026-11-30, "After review, proceed with 11"); steps 1
(the survey) and 2 (the surface) built on `feature/maszyna-screens`, merged
into main 2026-11-30 (the user: "check if ready to merge with main and
merge") with step 4's tools and mirror outlines; step 3 is renderer task 53
(`docs/tasks/renderer/53-view-surfaces.md`); step 4 (content) begun:
MaSzyna's mirrors and the Impuls's monitor (the user: "I guess renderer
needs content to have anything to test on"), a set and a test kit outside
the repository. Until the renderer draws the views, cameras and mirrors
show placeholders.

The user (2026-11-30): "Regarding mirrors, it would be nice to prepare a
surface for renderer agent. Propose a solution. Like we should prepare
texture a renderer is supposed to draw into. Also ways to find mirrors etc."

## Why

- MaSzyna's mirror monitors are fakes: still photographs per unit and
  backgrounds by season (the Impuls's `newag_lusterka`), icons only (the
  Elf's camera box). The user (2026-11-28): skip them; TSRE goes the real
  route, a view rendered into a texture (task maszyna 08, "Mirror and
  camera monitors").
- Mirrors reflect nothing in MaSzyna or Open Rails. MaSzyna animates the
  mirror arms (the `.mmd`'s `animmirrorprefix`, folded at speed or by
  `mirrors_sw`); looking in a mirror is a camera jump to its place. Open
  Rails animates matrices named `MIRROR*` (TSRE reads them: `TS::Mirrors`).

## What TSRE has

- **Displays:** a document drawn into a texture, shown on a square (a quad
  hung on a matrix) or as a model part's replaced texture (S and `.e3d`:
  `setTextureOverride`; the `pyscreen:` binding); the cab's picker and the
  closer look (E, task 10) work on both.
- **The renderer:** `PlanarReflection` (the scene mirrored in water's
  horizontal plane, drawn into a mipmapped target that water samples at its
  screen position; a storage per backend), `EnvironmentMap` (cube
  captures), the view bands; OpenGL and QRhi.

## Proposal

### 1. The surface (the displays' side, this task)

A **view surface**: a texture of a given size that the renderer draws a
view into, shown where displays are shown. Two kinds:

- **A camera** (monitors): a fixed camera on a car or a route object.
- **A mirror**: a glass the renderer fills with the scene reflected in it,
  seen from the eye.

Declared in the shape's `.sd` (no side files), in the shape's axes
(`ESD_TSREAxes`), hung on a matrix so it moves with it (a folding mirror
arm takes its camera and its glass along):

```
ESD_TSRECamera ( "rear-left"
    Matrix ( "LUSTERKO_L" ) Position ( -1.62 2.9 0.4 ) Rotation ( 0 180 0 )
    Fov ( 60 ) Size ( 512 384 ) Rate ( 15 ) Far ( 300 ) )
ESD_TSREMirror ( "mirror-left"
    Part ( "lusterko_l_szyba" ) Size ( 256 512 ) Far ( 200 ) )
```

A mirror's glass is a model part (its plane from its triangles, as the
closer look finds a replaced texture's face) or a square (`Position`,
`Rotation`, `Size`, as a display's).

Shown:
- **Directly:** a display block names a view instead of a document,
  `View ( "rear-left" )`: its square or part shows the camera's picture.
- **In a document:** a picture `<img src="view:rear-left"/>`: a monitor's
  own layout (two cameras side by side with their icons, the Impuls; the
  Elf's camera box) is a document with live pictures. TexLib gives the
  surface's texture for a `view:` name, the owner's cameras first.

What the renderer reads, each frame, from a registry of surfaces:
- the name, the owner (a car or a route object) and its matrix;
- the kind and the pose: a camera's place, look and field of view; a
  mirror's plane (centre, normal, up, width, height);
- the size, the rate, the far distance;
- whether it is wanted: seen in the last frame, or shown by a document
  that is drawn;
- the texture slot it draws into.

Until the renderer draws into it, a surface shows a placeholder (a test
pattern with its name), so the content side is done and checked first. A
developer switch, `TSRE_VIEW_SURFACES=off|placeholder`, for tests.
(Renderer task 53, the user 2026-12-01: with the views drawn, the
placeholders only with `placeholder`, to place cameras and mirrors; by
default nothing before a surface's first view.)

### 2. The renderer's part (a brief for the renderer agent)

- **Cameras:** for each wanted surface due by its rate (round robin, a
  budget a frame, e.g. one camera view a frame): a camera from its pose,
  the scene drawn into the surface's target at its size, mipmaps. A light
  pass: the shadow maps as they are, no new cascades, a level-of-detail
  bias, its own far distance; particles and lamps' glows as settings
  allow. Both backends.
- **Mirrors:** the eye's camera reflected in the glass's plane, its near
  plane cut at the glass (an oblique clip plane), drawn into the mirror's
  target; the glass samples it at its screen position, as water samples
  `PlanarReflection`: that class generalised from a horizontal plane to
  any plane. Only mirrors seen and near, at a reduced size. A cheaper
  fallback: a fixed camera from the head's default place, sampled by the
  glass's texture coordinates (no parallax when the head moves).
- What is drawn: the world and the trains; the owner's own car from
  outside (a side camera sees its train), its interior not.

### 3. Finding mirrors and cameras

A survey tool in `extra/` (as `extra/maszyna-screens/control-aliases.cpp`
counted cab controls), with TSRE's own readers, over the user's game roots:

- **MaSzyna:** the mirror arms by `animmirrorprefix` (64 `.mmd`: `lusterko`
  27, `lusterko0` 20, `mirror` 15, `wysiegnik_lustra0` 2); their glass a
  part under the arm (part names seen in the models: `lusterka` 95 times,
  `lusterko1` to `4`, `mirror1`, `mirror2`), to be told by its material or
  shape. Folding: `mirrors_sw` (27 `.mmd`) and speed (MaSzyna's
  `MirrorVelClose`; TSRE reads `MirrorMaxShift`). The monitors:
  `newag_lusterka` on `ekran_lusterka` (18 `.mmd`, the Impuls; its
  `monitor_x`, `monitor_y`), the Elf's camera box (the third device of its
  TFT's texture).
- **MSTS and Open Rails:** matrices named `MIRROR*` and the primitives
  under them; OR_PSK's shapes are mostly compressed (3,423 of 3,637
  vehicle shapes), so the tool reads them with TSRE's shape reader, not as
  text.
- Its output: per vehicle, the mirror candidates (the part, its glass, its
  normal and size), the monitors and their screens.
- **Defaults at load** where the content is unambiguous (no side files): a
  MaSzyna mirror whose glass is found gets a mirror surface without an
  `.sd`. Cameras need an `.sd` (the author's, or a pack's for the Impuls's
  and the Elf's monitors).

### 4. Steps

1. The survey: the tool and its report.
2. The surface: the registry, the `.sd` blocks, `View` in display blocks,
   `view:` pictures, the placeholder, the cab's picker and the closer look
   on them, tests.
3. The renderer's brief (a renderer task): cameras into surfaces, then
   mirrors (planar reflections in any plane).
4. Content: the Impuls's monitor and the Elf's camera box as documents,
   mirrors on MaSzyna vehicles and OR_PSK.

## The user's answers (2026-11-30)

1. Mirrors: real reflections; start with a budget of one mirror a frame.
2. Cameras declared by authors in `.sd`, defaults at load for mirrors only:
   "probably yes".
3. Monitors as documents with `view:` pictures: "makes sense, as long as
   renderer updated texture in a document makes no issue". A display is
   drawn into its own texture; a `view:` picture in it is read when the
   display is drawn, so a surface's new picture marks the displays showing
   it to be drawn again (a document's redraw is cheap beside the view's
   scene pass), after the renderer's pass in the same frame (else a frame
   late). The user: "ok, we can try that first, if performance is ok. If
   turns out bad, I recommend two display layers": the view's picture as
   a layer of its own under the document's (the document's texture with
   its picture's place left clear, the two drawn together on the square or
   part), so a new picture does not redraw the document.
4. Route cameras: later.
5. No setting of their own: mirrors follow the reflections setting
   (`core.rendering.environmentMap.enabled`, Rendering, Reflections).
- The go (2026-11-30): "After review, proceed with 11."

## Built (2026-11-30)

What changed against the proposal above:

- **The blocks' entries** as the other `.sd` blocks have them: `Name ( )`
  (as lights and emitters), `ShapeHierarchy` (as displays) for the matrix,
  `Resolution` for pixels and `RefreshRate` for seconds between pictures
  (as displays), `Fov`, `Far`. A camera is a square's place and turn (its
  look the way a square faces, +z; its up +y), a mirror a square (its
  glass). The guide's section 12 (en, pl) has them.
- **Mirrors are cameras.** The eye reflected in the glass's plane looks out
  through the glass, its frustum through the glass's corners, its near
  plane the glass's (`Ui::ViewSurfaces::mirrorMatrices`). The texture lies
  on the glass square by the square's own texture coordinates and is right
  for the eye where it is now: no sampling at screen positions, nothing in
  the water's shader. So the renderer gets one kind of request for both
  (`ViewRequest`: view, projection, its frustum at a distance of 1 for the
  bands, a mirror's glass plane to clip, `flipped`), drawn as the water's
  reflection is (`renderLayeredView`).
- **A mirror's glass is a square for now**, not a model part: finding a
  part's plane at load needs its triangles, which a drawn shape does not
  keep; reading the model again is what shapes task 19 (extras made at
  load, parked) is to end. With task 19's hook, defaults at load for
  MaSzyna's mirrors (the survey's `named` glass). Until then content gets
  `.sd` squares (step 4, written by the survey's findings).
- **The surfaces** (`Ui::ViewSurfaces`, `src/tsre/ui/UiViewSurfaces.*`):
  made by a shape's displays for its camera and mirror blocks, placed each
  frame (the queue's transform and the square: `ViewSurface::pose`), owned
  by a car (its train and place, set by `RouteDisplays`), else by a placed
  object or the Shape Viewer (its own registry: its renderer's textures).
  A camera by name: its car's own, then its train's nearest car's (a Train
  display's: its first). Each frame (after the gather) at most one mirror
  (placed, the eye in front within 40 m, reflections on) and one camera
  (placed and shown: a View display or a document showing it was drawn),
  the longest waiting first.
- **Shown:** a `View` display (a square, or a replaced texture: glass
  unless its `Surface` says) and `<img src="view:name"/>` in documents (a
  texture object in the UI draw list, `UiDrawList::objectTextures`, both UI
  drawers; the document drawn again when a camera it shows has a new
  picture, and its cameras marked shown when it is seen). A mirror's square
  only while reflections are on.
- **Placeholders** (`appdata/0.7/ui/view-placeholder.rml`: colour bars, the
  name, camera or mirror) drawn once per surface while the renderer draws
  no views; `TSRE_VIEW_SURFACES=placeholder|off` for tests.
- **The survey** (`extra/view-surfaces/survey.py`, step 1): on OR_PSK_NEW's
  trainset (MaSzyna's pkp linked in), MaSzyna 124 mirrors in 72 models
  (glass named 66: `szybka_lusterko_*`, `zwierciadlo*`; the only flat piece
  8; by facing 25; several 10; none 15), MSTS and OR 246 `MIRROR` matrices
  in 87 shapes (194 with one flat piece, a candidate only: an MSTS glass is
  mostly a texture's region on its housing), 19 Impuls monitors
  (`newag_lusterka`). Report: `~/view-surfaces/survey-or_psk_new`.
- **Checked:** the displays suite (84): the blocks by both readers, a
  camera's and a mirror's matrices by what they show (each texel what the
  eye sees through its place on the glass), the frustum per band, the
  registry's names and owners, the budget's order, `view:` sources; with
  OpenGL a picture of a view, a document showing its car's camera (shown
  when seen, due on a new picture), a mirror's placeholder drawn once and
  freed; with QRhi (Vulkan) a picture of a view. The Shape Viewer: the
  ED78 with a View square showing a camera's placeholder.
- **Not yet:** a closer look (E) at a View display and touch on it; route
  cameras (task 4: later); MaSzyna's mirrors without an `.sd`.

## Content (step 4, 2026-11-30)

- **The set's writer:** `survey.py write <folders> --root <game root>
  --stage <dir> --archive <prefix>` (the seats tool's staging, merging and
  packing): each MaSzyna model whose glass the survey found (named, the
  only flat piece, by facing) gets an `ESD_TSREMirror` per glass, a square
  on the glass part (so it folds with its arm), 2 mm out of its face; the
  vehicles with the Impuls's monitor (`newag_lusterka`) get an
  `ESD_TSRECamera` on each glass part too, 5 cm out, named by the cab's
  letter and side (`a-left`, `d-right`: the type's letter after its first
  `-`; the side from the part's name, `_l`/`_p`, else its place). Values in
  the model's own axes (a new `.sd`: `ESD_TSREAxes ( glTF )`), else in the
  `.sd`'s. A two-sided glass on a folding arm reflects on the face that
  looks back along the car once the arm is out as TSRE's rig turns it
  (about the arm's y by the `.fiz`'s `MirrorMaxShift`, else 90 degrees);
  first written outward when folded, which faced front when out (the
  user, 2026-11-30, from the Impuls's cab: "Opposite should be on other
  mirror side"); others away from their housing, else back along the car.
  Checked in the game (`impuls-views5`): folded, hidden against the body;
  out, facing the driver through the cab's side window.
- **Which face is the mirror** (the user, 2026-11-30, a picture from the
  Impuls's cab: "Red rectangle I drew where it should be, blue is your
  location"): the Impuls's `szybka_lusterko_l` is a small pane beside the
  mirror (its camera's window), the optical glass a face of the arm itself
  (`lusterko1`), welded to the head's shell, so no piece of its own. The
  writer finds flat faces (coplanar triangles joined, 8 degrees, 1 cm) on
  the arm's parts and puts the mirror on a face of a part named as a
  mirror's glass (`zwierciad...`, the Elf's), else the largest one that
  looks back along the car once out, 8 to 45 cm a side (not the head's
  whole side, 0.54 x 0.50 m) and filling 60 % of its rectangle (not the
  frame's ring); the camera on a pane (`szyb...`) of the arm, else on the
  mirror. The set again: 61 `.sd`, 111 mirrors, 32 cameras; the Impuls's
  placeholder now covers its glass from the driver's seat.
- **The glass's shape** (the user, 2026-11-30: "how will be the square
  rendered frame cut to the analog mirror shape? Is that our part or
  renderer part?"): ours. `ESD_TSREMirror`'s `Outline ( x1 y1 x2 y2 ... )`
  gives the glass's edge in the square's own units (-0.5 to 0.5);
  `ShapeDisplays::triangulate` (ear clipping, either winding, a fan where
  none clips) makes its triangles and `Ui::ShapeDisplays` draws the mirror
  as that mesh (cached by outline), its texture coordinates the square's.
  The view is still the square's (the frustum through its corners), so the
  renderer task does not change: the picture is drawn for the square and
  only the part inside the outline is shown. The writer takes each glass's
  outline from its face: the face's edges used once chained into loops
  (the widest kept), corners within 3 mm of their neighbours' line
  dropped, at most 48; none written where it fills 98 % of the square. It
  first turns the square in the glass's plane to the smallest rectangle
  round the edge where that saves 3 % (the Impuls's glass is set 12
  degrees off upright: 0.26 x 0.39 m square to 0.18 x 0.36 m, its outline
  then nearly the square, one corner cut; the Elf's 15 degrees, its round
  corners within 2 %), so the picture's pixels go to the glass; cameras
  stay upright. The set again: 81 of the 111 mirrors with an outline (4 to
  14 points). Checked in the Impuls's cab: the placeholder on the glass,
  its slant too.
- **The set:** `~/view-surfaces/sets/maszyna-sd-views-20261130.zip` (and
  `-backup.zip`, `NEW-SD.txt`): unzip over MaSzyna's root (paths
  `dynamic/...`); not applied (MaSzyna's content is the user's to change).
- **The Impuls's monitor** (`newag_lusterka.rml`, `.lua`: shared, in the
  user's assets): MaSzyna's layout (spec: its script): the terminal's
  texture, the monitor at `monitor_x`, `monitor_y`, its start (36 s), four
  views over MaSzyna's "no camera" picture: in front the cab's own cameras
  shown as mirror images, behind the train's other end's crossed (its
  right on the left), the labels (the vehicle's name to its last digit,
  the date, the time, Lusterko PL/PP/TL/TP), the frame and its button bar
  (EZT 1/2; Wagon 4 and 5 grey by the first unit's cars, MaSzyna's rule).
  Rendered (`render/newag-lusterka.json`: start, one unit, two units, off).
- **Checked:** the Impuls's cab car in the Shape Viewer with the set's
  `.sd`: the mirrors' placeholders on the folded glass (a capture's
  `focus` frames a part of a shape now).
- **Left:** OR_PSK's mirrors (an MSTS glass is mostly a texture's region:
  by hand or by a texture region tool), the Elf's camera box.

## Questions for the user (answered above)

1. Mirrors: real reflections (from the eye; a scene pass a visible mirror,
   reduced in size) or fixed cameras (cheaper, no parallax)? Proposed:
   reflections for mirrors seen and near, the fixed camera as a setting's
   cheaper choice.
2. Cameras declared by authors in `.sd`; defaults computed at load for
   mirrors only?
3. The monitors (the Impuls, the Elf) as documents with `view:` pictures,
   their layouts in the packs?
4. Route cameras (platform monitors for drivers at stations): later?
5. A setting for view surfaces (off, mirrors, all; their size)?
