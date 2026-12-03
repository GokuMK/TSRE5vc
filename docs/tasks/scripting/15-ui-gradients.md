# Task 15 - Shader gradients

Status: the user's go 2026-12-03 ("Do 1 and 2 gradients"); built on
`feature/ui-gradients` (worktree `../TSRE5vc-gradients`), 2026-12-03;
merged into main 5abbad52 (2026-12-03).

## Why

- RmlUi 6 draws `linear-gradient`, `radial-gradient`, `conic-gradient` and
  their `repeating-` forms with a shader its render interface compiles
  (`CompileShader`, `RenderShader`). TSRE's had none: such a decorator drew
  nothing. Only RmlUi's own `vertical-gradient` and `horizontal-gradient`
  (vertex colours) drew.
- The user (2026-12-02): "we missed gradients lately, I assumed rmlui
  doesnt support then at all". Task 12 (clip masks) left them for later;
  the roadmap's Later item listed them.

## Design

As RmlUi's own GL3 backend (`RmlUi_Renderer_GL3.cpp`), so a document draws
as in RmlUi's samples:
- `CompileShader` reads the decorator's values: the function (linear,
  radial, conic), `repeating`, the points (linear: `p0` and `p1 - p0`;
  radial: the middle and `1 / radius`; conic: the middle and the start
  angle's cosine and sine) and the colour stops (colours premultiplied,
  positions as fractions). Up to 16 stops (RmlUi's GL3 has 16); more are
  cut. The gradient is kept in the draw list by its handle.
- `RenderShader` adds a draw as `RenderGeometry` does, with the gradient's
  handle: the element's geometry, its texture coordinates its own pixels.
- Both UI drawers (`GlUiDrawer`, `RhiUiDrawer`) colour such a draw in the
  fragment shader: `t` along the gradient (linear: the point's share along
  `p1 - p0`; radial: its scaled distance from the middle; conic: its angle
  from the start, clockwise from the top), repeating wraps `t` between the
  first and the last stop, the colour mixed between neighbouring stops with
  `smoothstep` (as RmlUi's GL3), times the vertex colour.
- Clip masks, scissors and transforms as for any draw.
- Not in this task: RmlUi's layers (`filter`, `backdrop-filter`,
  `mask-image`, `box-shadow`), still drawn as without them; and the shader
  decorator RmlUi leaves to the application (`shader(…)`).

## Built (2026-12-03)

- `UiDrawList::Gradient` (function, repeating, points, up to 16 stops) and
  `UiDrawList::gradients` by handle; `Draw::gradient`.
- `Ui::RenderInterface::CompileShader`, `RenderShader`, `ReleaseShader`
  (the shader counts as before, for the logs).
- `GlUiDrawer`: the gradient's uniforms (set only when the draw's gradient
  changes), a white texture under it.
- `RhiUiDrawer`: the draw's uniform block grows to 432 bytes (the gradient,
  16 colours, 16 positions packed as 4 `vec4`), a white texture under it.

## Checked (2026-12-03)

- displays 107 (+2: a 64 x 64 document with a linear, a radial, a conic and
  a repeating gradient, read back on OpenGL and on QRhi), on QRhi's OpenGL
  (offscreen) and Vulkan (lavapipe, Xvfb): the same values on all three,
  as RmlUi's GL3 formula gives (the linear's middle 125 0 130, the radial's
  corner 6 6 6 with `smoothstep`); rmlui 44; built all, ctest 11/11.
- Our documents (the 74 display-render case files and the 9 examples, GL
  and QRhi): all 2,518 pictures the same, byte for byte, as main's build
  before this task (`feature/display-share`, d571cc13). None of them uses a
  shader gradient (Nebula's and the Koliber's are `vertical-gradient` and
  `horizontal-gradient`).
- A showcase (the work folder's `gradients.rml`, 960 x 540: a 170 degree
  linear of four stops, a radial `circle at 50% 60%` ending transparent, a
  conic gauge `from 225deg`, repeating linear hazard stripes, repeating
  radial rings, a repeating conic): as CSS draws them; the GL and QRhi
  pictures the same, byte for byte.
