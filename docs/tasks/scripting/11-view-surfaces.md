# Task 11 - View surfaces: camera monitors and mirrors

Status: proposal (2026-11-30); the user's answers 1 to 5 in; nothing
built, no go.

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
- No go for the build yet.

## Questions for the user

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
