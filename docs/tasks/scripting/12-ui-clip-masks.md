# Task 12 - Clip masks in TSRE's RmlUi drawing

Status: the user's go 2026-12-02 ("Ok, but qrhi first"); built on
`feature/ui-clip-masks` (worktree `../TSRE5vc-display-timing`), QRhi then
OpenGL, 2026-12-02; merged into main ea90fc68 (2026-12-02, the user: "I
would merge with main first").

## Why

- RmlUi clips an element's content with a rectangle (a scissor), except
  where the clipping element is transformed or has rounded corners
  (`border-radius` with an `overflow` other than `visible`): there it asks
  the render interface for a clip mask (`ElementUtilities.cpp:157-168`).
  Task 01 left clip masks out, so TSRE drew such content unclipped.
- Found with the user's Nebula desktop (2026-12-01), a document written to
  stress-test displays: every window has a `transform` (its opening and
  closing animation), so the terminal's scrolled lines showed above its
  window.
- Our documents ask for none today: `TSRE_DISPLAY_LOG` over the 74
  display-render case files and the 9 examples (33 documents) counted no
  clip mask, shader, layer or filter. Nebula with windows open asks for
  26 a redraw.

## RmlUi's calls

- `EnableClipMask(bool)`: draws after it tested against the mask, or not.
- `RenderToClipMask(operation, geometry, translation)`, the geometry under
  the transform and scissor set at the time:
  - `Set`: the mask is the geometry;
  - `SetInverse`: the mask is all but the geometry;
  - `Intersect`: the mask is what it was and the geometry.
- RmlUi's own OpenGL 3 backend does it with a stencil: `Set` and
  `SetInverse` clear it to 0 and write 1 under the geometry, then test
  equal to 1 (or to 0, the inverse); `Intersect` adds 1 under the geometry
  and tests equal to the last value plus 1.
- `SetInverse` comes only from `box-shadow` (`GeometryBoxShadow.cpp`), drawn
  into a layer, which TSRE does not draw: built, not reached by a document.

## Design

- **The draw list** (`UiDrawList`): a mask is an entry in draw order
  (`Draw::mask`: `Set`, `SetInverse` or `Intersect`, with its geometry,
  translation, transform and scissor as a draw has them); each draw says
  whether it is tested and against which value; the list says whether it
  holds masks. The render interface keeps the value as RmlUi's backend
  does.
- **QRhi** (first, the user's):
  - Pipelines for a pass: the draw as now; the draw tested (equal to the
    value, `setStencilRef`); the mask written (no colour, always, replace);
    the mask intersected (no colour, always, add one). The last three made
    only for a list holding masks.
  - `Set` and `SetInverse` clear the stencil by a quad over the whole
    target writing 0 (a pass cannot be cleared midway), then the geometry.
  - Targets: the screen's swapchain has a depth-stencil buffer, cleared as
    its pass begins. A display's texture gets one (QRhi's depth-stencil
    render buffer) the first time its list holds masks, its target and
    pass made again; the others none, as now.
  - A list with masks drawn where there is no stencil: drawn unclipped, as
    before (logged once).
- **OpenGL** (after QRhi): the same with OpenGL's stencil. Until then its
  drawer leaves the mask entries out (drawn as before).
- `TSRE_UI_CLIP_MASKS=0`: masks left out, for comparisons.

## Built (2026-12-02)

As designed, with one change found by measuring:
- **No clear for each mask:** RmlUi's backend clears the stencil for each
  `Set`. Nebula with three windows open sets 26 masks a redraw: on this
  machine's software rasterizer, 26 clears of a 1280 x 800 stencil cost
  11 ms (22.5 to 33.6 ms of QRhi's drawing). Instead each mask takes a value
  of its own, counting up from 1 (the stencil cleared to 0 as the list
  begins): `Set` writes it under the geometry, `SetInverse` writes it over
  the whole target and 0 under the geometry, `Intersect` adds 1 where the
  stencil holds the mask before it; the draws pass where it holds their
  mask's value; older masks keep lower values. Past 255 the stencil is
  cleared and counted again (`Draw::clearStencil`).
- **QRhi:** four pipelines (the draw; tested, equal; the mask replaced,
  always; the mask added to, equal); a value over the whole target by a
  unit square (a pass cannot be cleared midway).
- **OpenGL:** the same with OpenGL's stencil (`GlUiDrawer`); a display's
  framebuffer gets a depth-stencil buffer the first time its list holds
  masks; the screen's documents use the bound framebuffer's stencil where
  it has one (otherwise left out, logged once).
- `TSRE_DISPLAY_LOG` (the commit before): a display's redraw times and what
  RmlUi asks for that TSRE does not draw (layers, filters, shaders).
- display-render: `"renderer": "rhi"` draws each frame with QRhi too
  (`<document>-<frame>-rhi.png`, pictures left out), `repeat` times it.

## Checked (2026-12-02)

- displays 99 (+5): a rounded box, a turned box and a turned box inside a
  rounded one (`Set`, `Intersect`), their content clipped (QRhi on OpenGL
  and on Vulkan, OpenGL), and unclipped without a stencil (QRhi: the check
  tells the two apart); 320 rounded boxes, past the 255 values (all three).
  rmlui 44; ctest 11/11.
- Our documents: the 74 display-render case files and the 9 examples
  (33 documents) ask for no clip mask; their pictures with masks off and on
  the same, byte for byte: QRhi 1,259, OpenGL 1,259 (against the drawer
  before the task).
- The user's Nebula desktop (display-render, QRhi on OpenGL and Vulkan):
  the terminal's lines clipped to its window.
- Cost, Nebula with the terminal, monitor and snake open (1280 x 800, this
  machine, llvmpipe, medians of 100 redraws): RmlUi and its Lua 1.3 ms with
  or without masks; QRhi's drawing 22.5 to 25.5 ms, OpenGL's 15.7 to
  19.7 ms with masks (26 masks, 36 mask draws). A GPU's drawing not
  measured here.
- Live: Nebula on a square on EUROPE1's station1 (tile 6113/15058, the west
  building's platform wall, between its door and window; a scratch root
  linking EUROPE1 with our own `station1.sd`), QRhi on Vulkan and OpenGL:
  the desktop drawn, its windows' content clipped.

## Left

- **Found by task 13 (2026-12-02):** on QRhi a display's stencil buffer was
  made after the pass describing it, so on Vulkan no mask worked in the game
  (the suite and display-render made theirs first; the live picture above
  was too small to show it). Fixed on `feature/nebula-display`, merged
  into main 640856ae.

- `SetInverse` not reached (`box-shadow` needs layers).
- The screen's documents (HUD, menus) on OpenGL: clipped where the view's
  framebuffer has a stencil; none of ours uses masks today.

## Checks (planned)

- The displays suite: a rotated box and a rounded box with hidden overflow,
  their content's pixels outside them not drawn (QRhi, then OpenGL).
- display-render drawing with QRhi (`"renderer": "rhi"` in the case file):
  Nebula's terminal clipped; QRhi on OpenGL and on Vulkan.
- The 74 case files and the examples, masks off and on: the same pictures.
- Cost: Nebula with its windows open, masks off and on.
- Live: Nebula on a square in EUROPE1 (a scratch game root with our own
  `.sd`; the user: "it's just a test, some walking accessible place").
