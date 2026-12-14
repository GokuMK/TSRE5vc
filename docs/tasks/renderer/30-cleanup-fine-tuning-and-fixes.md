# Task 30 - Cleanup, Fine-Tuning and Bug Fixes

Status: open list (2026-10-13). Small renderer items that belong to no
feature task: code to tidy, values to tune, bugs to fix. Each item says where
it came from; done items move to "Done" with the commit.

## Cleanup

### Settings read every frame

`docs/settings-system.md`: hot paths never read settings; they cache them in
simple types in their component, refreshed from
`SettingsManager::runtimeSettingsChanged`, claimed with their registered type
(Game.cpp's claim list). These still read through `Settings::` each frame:

- `core.rendering.water.depth`: `RhiRenderer::copyFrameForWater` and
  `OpenGL3Renderer::copyFrameForWater`, each frame with water (task 18).
- `core.rendering.water.windSpeed`, `core.rendering.water.windDirection`:
  `WaterWaves::settingsWind`, once a frame (task 18).
- `core.rendering.sky.sun`, `core.rendering.sky.moon`,
  `core.rendering.sky.sunSize`: `SkySatellites::push`, each frame (task 22).

The pattern: `RouteEditorGLWidget::lampsByDay` (`981695d`). There it was a
bug, not only a cost: `Settings::integer` on an enum claimed it as an int
each frame and the settings editor showed it unused. The settings suite did
not see it, as it renders no frame; a check of every setting's support state
after a rendered frame (the capture harness) would.

The `Game::` statics that are hot caches are the legacy form of the same
cache: move them to their components when a full rebuild happens anyway
(touching `Game.h` rebuilds about 230 files).

## Fine-tuning

Noted in their tasks:

- Lamp cut-off: stronger by day, weaker at night (task 27, "Lamp cut-off").
- Auto exposure: the 1-stop dead zone and the darkening above the brightest
  ordinary view; the enclosed ambient that sets a deep tunnel's brightness by
  day (task 29, "Later").
- Emissive colour to follow the exposure as night textures do, with
  strengths for lamps seen by day (the user, 2026-11-10; task 29, "Later").
  The choice per part built (`Pbr::emissiveExposure`, task maszyna 04, on
  `feature/maszyna`); glTF's default and the lamps' strengths left.
- Moonlight: the full moon's strength (0.15) and the moonlit clouds (0.18 of
  it); the user is not fully satisfied with either yet (task 31).
- The near shadow map's edge at 2048 (the default): large shadows' edges
  show the map's 7.8 cm texels as steps (Prudnik's platform roof); the
  filter (6.4 cm, tuned for 4096) is under a texel. A wider filter blurs
  the steps without hiding them and weakens the rails' shadows; for now a
  4096 near map with the middle one at 2048 (its own setting since
  2026-10-29) is the answer for those who mind (task 10, "The middle map's
  own size").

## Bug fixes

Noted in their tasks:

- QRhi Vulkan: glow lost after depth-only passes, seen on lavapipe; to check
  on the Steam Deck at dusk (task 27).
- The lamps' glow splats read the near enclosure map only (task 27).
- An S file's PBR part loses its night texture and bright light material
  (`MstsMaterials::fill` resets them; to be PBR emission that follows the
  exposure; from the code; task 35, "PBR parts lose their night texture").
- The cloud shadow map's 47 m texels show as a grid edge on the terrain;
  slight steps at bright cloud edges by the sun, in motion (task 28, "Still
  open").
- The cost of glTF draws in the environment map's faces (task 17). In a
  forest a face draws the trees within 300 m at the view's level, up to
  1.4 M triangles (task 37).
- `shape-complex-gl` crashes offscreen (`QT_QPA_PLATFORM=offscreen`, access
  violation) after "SFileLegacy: level 0 within its distance", with main's
  build of 2026-10-20 too; it passes on the real platform (task 37,
  2026-10-21).
- On QRhi, `RenderStats` counts indices as primitives (3 times the
  triangles): `RhiRenderer::recordDraw` passes primitive 0 (task 37).
- `StaticObj::pushRenderItems` skips objects behind the camera beyond their
  size and 150 m (a CPU saving from the immediate renderer; the queue culls
  each instance against the view anyway). Their shadows are missing from
  the middle and far maps (long shadows of a low sun), and the cached
  shadow maps redraw in turn when the view has turned 30 degrees so that
  those that appear cast (task 37).

- Painted text (`TextObj` through `PaintTexLib`) takes a 24 pt font, so its
  size follows the screen's dpi: 80 px at 240 dpi in a 32 px high texture,
  the text cut at top and bottom (markers, consist names, the HUD). Track
  node and car numbers now come from the digit texture at a fixed 32 px
  (2026-10-26, "Tile crossing" in `docs/tasks/textures/04-texture-memory.md`);
  other text could take a pixel size the same way.

## Done

- Fractional scaling on Wayland (user, 2026-12-14, the new PC: CachyOS,
  KDE Plasma on Wayland, a 4K TV at 250 %, RX 5600 XT with RADV; fine on
  the Steam Deck and on NVIDIA under Windows; CMK,
  `core.startup.camera=-5352,14855,13.38,224.82,-756.59,-126.43,0.96`):
  the water mirrored the banks far below them, with sky where the trees'
  reflection belonged. Wayland gives the application the screen's whole
  scale (`devicePixelRatio 3` in the log), which `Game::PixelRatio` took
  at start. The window draws at KDE's fractional 2.5, so its frame was
  3200 x 1800 while the view sized everything for 3840 x 2160: the
  viewport (the scene enlarged 1.2 times from the bottom left corner,
  the compass cut off, the sky passes right), the water's reflection
  target and the scale from the screen to it, and the pointer.
  Windows gives 2.5 in both places. `RouteEditorGLWidget::surfacePaint`
  now sets `Game::PixelRatio` to the view's own `devicePixelRatioF()` at
  each paint (the swapchain's ratio as well: 3200 x 1800, window and host
  both 2.5). The Shape Viewer takes its own ratio for the pointer.
  - Captures: with the window hidden, Qt gives it the screen's 3, so the
    bug shows only on screen. To reproduce it without covering the
    desktop, use a nested KWin:
    `kwin_wayland --virtual --width 3840 --height 2160 --socket wayland-tsretest`.
    Then run `WAYLAND_DISPLAY=wayland-tsretest kscreen-doctor output.Virtual-0.scale.2.5`.
    Run the capture with `"onScreen": true`, `DISPLAY` unset and
    `WAYLAND_DISPLAY=wayland-tsretest`. The images come out at 3200 x 1800.
  - At a whole-number ratio (the hidden window's 3), main and the fix give
    the same images (none differ beyond 2 %).
  - `QT_ENABLE_HIGHDPI_SCALING=0` does not reach the hidden window there.
    `QT_SCALE_FACTOR=0.3333334` gives 1:1 pixels.

- Anisotropic filtering (2026-10-29; an NVIDIA user: forcing it in the
  driver changed nothing): QRhi's samplers have no setting for it (Qt
  6.10), so mipmapped textures on surfaces at a slant (roofs, track,
  ground) blurred to flat colour. `core.rendering.anisotropicFiltering`
  (Off, 2x to 16x; 16x by default, capped by the device): on Vulkan each
  mipmapped sampler `RhiRenderer::wrapSampler` makes gets its `VkSampler`
  made again with anisotropy (`RhiAnisotropy`, through Qt's private
  `QVkSampler`; to check when Qt is updated). The log says the level taken.
  Prudnik's platform roof (`-5373,14874,789.06,338.62,-925.42,-167.34,-6.92`,
  shape mipmaps on) keeps its corrugation and ridges sharp to the far end;
  40 frames there cost the same off, at 8x and at 16x (median 68-72 ms,
  noise 2 ms; Steam Deck, 1280x720). No validation messages (Qt enables the
  device's `samplerAnisotropy`). OpenGL and D3D: none yet.

- Static terrain texture painting under QRhi (user, 2026-10-26): only the
  first stroke showed. `Texture::update` sent the edited pixels to OpenGL
  only; under QRhi the clone made at the first stroke was uploaded once
  (with that stroke), the upload dropped its CPU pixels, and each later
  stroke read them back from the GPU, painted, and stayed on the CPU. Under
  QRhi `update` now replaces the texture's level 0 in place
  (`RhiTextures::replaceLevel0`, its mipmaps made again) or makes it again
  as RGBA, and keeps the CPU pixels for the next stroke, as OpenGL does
  (`texture-readback`). Present since the QRhi renderer, not a recent change.
- Alpha-tested edges (user, 2026-10-24, Prudnik's birches,
  `core.startup.camera=-5421,14871,-413.93,163.80,219.24,363.01,21.10`):
  pale blue-white rings round the holes of cruciform trees. Alpha-tested
  texels (vertex alpha -0.51) passed the cutoff and then blended at their
  filtered alpha, depth written; the alpha-test pass draws in texture
  order, not back to front, so a hole's edge drawn before the leaves
  behind it took the sky's colour and then hid them. `StandardFog` and
  `StandardFast` draw what passes opaque, as Open Rails and glTF's MASK
  do. Hard edges then showed the colour of the texels beyond them, black
  or chroma-key blue in MSTS textures: dark outlines round the leaves.
  Binary-alpha textures are bled at upload (`Texture.cpp`
  `bleedTransparent` for uncompressed ACE, `DxtCodec::bleedBc3Transparent`
  for DXT1 converted to BC3): transparent texels take the colour of the
  opaque ones beside them (one texel out at each mip level, all bilinear
  filtering reaches), the rest the mean of the opaque texels (what
  generated mipmaps mix in); alpha kept. It runs on the render thread at
  upload, on the GPU copy only (texture editing never sees it): at
  Prudnik's first view 66 ms over 52 uncompressed cutouts (worst 7 ms, a
  1024x1024 with its mipmaps) and 56 ms over 98 DXT1 textures (worst
  5 ms), beside the DXT1 to BC3 conversion's 34 ms. A first version, four
  texels out and every block decoded, took 632 and 119 ms (worst 79 ms).
  Off the render thread (the ACE loaders) if it ever shows as a hitch,
  without changing the texture an editor saves. The shapes' MSTS mip LOD
  bias (-3 on the birches, the exporters' usual value) is still ignored:
  it would sharpen every texture eightfold with no antialiasing to hide
  the shimmer.
  Only where the transparent texels hold a fill (2026-11-10, a user's
  report, in releases since 0.7.8 build 10): one colour, 5 bits a channel,
  for half of them or more (BIRKE_01.ACE: all black). Prudnik's
  `Nast_Lazy_LA1.ACE` (`Nast_Lazy_LA1.s`, the Łazy signal box,
  `core.startup.camera=-5373,14872,-491.30,359.85,-332.02,55.82,-30.26`)
  holds its whole facade under alpha 0 beside 98 white opaque texels, and
  its walls use `TexDiff`, which ignores alpha: bled, they drew white. An
  image under alpha 0 is kept (it filters into no dark outline either).
  The bleed works on the texture, not knowing the shader that draws it.

- Terrain drawn opaque (user, 2026-10-24, Prudnik,
  `core.startup.camera=-5422,14872,-705.89,268.45,735.38,72.63,-48.93`):
  both terrain paths kept the texture's alpha (paged terrain's vertex
  alpha 0, the legacy mesh's -0.01) while the view blends, so fields and
  forest floors paled with the sky behind them, and the legacy mesh cut
  holes where the alpha was under 0.01. `StandardFog`/`StandardFast` set
  alpha 1 for terrain outside the map's terrain pass, as Open Rails draws
  it; the whole terrain a little more saturated (it was washed with sky
  wherever its alpha was below 1). Terrain casts no sun shadows (task 10),
  but the sky enclosure maps draw it with the shadow program, which drops
  texels under alpha 0.3: holes in terrain covering a tunnel or underpass
  let the sky in. Paged terrain is whole there now (`Shadows.vs/fs`,
  `vOpaque`); the legacy mesh is still tested (Prudnik's views, with no
  covered terrain, are unchanged to the pixel).
