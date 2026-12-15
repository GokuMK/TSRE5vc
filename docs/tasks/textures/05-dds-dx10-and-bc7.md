# 05 - DDS with the DX10 header, BC7 and the other block formats

Status: planned (the user, 2026-11-10). Its first part, BC7 in KTX2 for
the Y coaches, is handed over to its own session (the user, 2026-12-15:
"merge, write handoff task"); see "First part" below. The rest of the plan
waits.

## First part: BC7 in KTX2 for the Y coaches (handoff, 2026-12-15)

Branch `feature/bc7-textures` from main at a3fc5cb9 or later, in a new
worktree `~/TSRE5vc-bc7-textures` with its own Ninja Release build
(`~/.claude/CLAUDE.md` gives the build and test commands on this PC). Main
is the user's checkout: never build or edit it, never push.

### The files

assets-gen's Y coaches (`~/assets-gen`, `trains/pl-hcp-y`) come with
textures as PNG or as BC7 in KTX2. They were generated on this PC and are
not in git: `~/assets-gen/build/trains/pl-hcp-y/packing/`, each GLB with
its `.sd` and `DISPLAYS` folder. Keep each variant in its own asset root:
the coaches share names.

| BC7 file | Its PNG twin | Geometry |
|---|---|---|
| `packed/174a-10.glb`, `111a-20.glb` | `reuse/` | Float32 |
| `quantized/…` | `quantized-png/…` | `KHR_mesh_quantization` |
| `meshopt/…` | `meshopt-png/…` | `EXT_meshopt_compression` |

Shapes task 23 (merged a3fc5cb9) reads all three geometries; only the
textures are missing. Start with `packed/174a-10.glb`, then the quantized
and meshopt files. assets-gen's report
`~/assets-gen/reports/trains/pl-hcp-y/63-ktx2.md` is the spec; its offsets
differ slightly from these local builds, so read them from the files.

### What the files hold

- `TSRE_texture_ktx2`, assets-gen's private extension, in
  `extensionsUsed` and `extensionsRequired`. Each texture has
  `extensions.TSRE_texture_ktx2.source`, an index into `images`, and no
  core `source`; there is no PNG fallback.
- Each image is `image/ktx2` in a bufferView that covers exactly one KTX2
  file (its level offsets count from the view's start).
- 2D base colour maps: `VK_FORMAT_BC7_SRGB_BLOCK` (146), straight alpha,
  Zstd supercompression, complete mip chains. A level holds
  `16 * ceil(w/4) * ceil(h/4)` bytes.

### What TSRE does today

The file loads; every material draws untextured, in its white base colour.
The log says `requires "TSRE_texture_ktx2" which TSRE does not read: drawn
without it`. The gaps, in order:

1. `GltfShape.cpp`, `parseModelFromRoot`: textures read only the core
   `source`. Take `TSRE_texture_ktx2.source` when it is there, and add the
   extension to the `readable` set of the required-extension check, so the
   warning goes.
2. `TexLib::decodeFromBytes`: KTX2 from bytes fails ("KTX2 from bytes is
   not supported yet"). `KtxDocument::parse(const QByteArray &, …)` exists
   and handles Zstd; external `.ktx2` files already load through `KtxLib`.
3. `KtxDocument::formatOf`: BC4 to BC7 fail ("BC4 to BC7 are not supported
   yet"). Add BC7 (145, 146).
4. `RhiTextures.cpp`: uploads BC1 to BC3 only (`Blocks`). Add `QRhiTexture::BC7`,
   checked once with `isTextureFormatSupported`. The RX 5600 XT (RADV) and
   the Steam Deck take BC7 under Vulkan.
5. The native OpenGL renderer (`Texture.cpp`, `glCompressedTexImage2D` with
   the S3TC formats): BC7 is `GL_COMPRESSED_RGBA_BPTC_UNORM` (0x8E8C),
   core in OpenGL 4.2, else `ARB_texture_compression_bptc`. Check how the
   renderer's context and its DXT path decide, and what happens without
   it (see "For the user" below).

Keep what the existing paths do:
- **Colour:** `KtxDocument` reads the sRGB flag but nothing uses it. BC1
  to BC3 KTX2 files upload as plain UNORM, and PNG base colour textures
  are not sampled as sRGB either. Upload BC7 the same way, so the BC7
  coach matches its PNG twin. Report 63 asks for sRGB sampling; that would
  change every texture's look, so it is the user's call, not this task's.
- **Texture quality:** `Game::textureQuality` skips the top levels without
  reading them (textures task 06); BC7 levels follow the same path, so
  skipped levels are never inflated.
- **Caching:** embedded images are keyed by the SHA-256 of their bytes
  (`registerEmbeddedImage`); hash only the bufferView's bytes, as now.

### Checks

- A suite (a new one or `texture-readback`'s) with a KTX2 BC7 file made in
  the test from known blocks: parse, size, mip count, upload as blocks
  where supported; a glTF using `TSRE_texture_ktx2` from bytes.
- The six coach files load with every material textured, no warning in
  the log. `gltf-quantization --test-cases=<packing>` still passes.
- The Shape Viewer: each BC7 coach against its PNG twin, with
  `tests/renderer/gltf-quantization-views.json` (7 views a coach; one
  `shape-viewer-capture` label per variant, `TSRE_Y_COACH_VARIANT` the
  variant's folder, then `shape-viewer-compare`, as shapes task 23's
  "Checks" ran them). Expect BC7's block error over the whole image, not
  missing or swapped textures. Look at window markings and small
  lettering.
- Load time (`--test-suite=gltf-load --test-cases=<files>`, which also
  reports peak memory) and texture memory (textures task 02's stats),
  BC7 against PNG, for both coaches.
- `texture-readback`, `texture-residency`, `content-path` and ctest still
  pass.

### For the user to decide (ask, do not guess)

- **CPU decode** for GPUs without BC7, the native renderer without BPTC,
  thumbnails and readback: `bcdec` (plan step 3 below) is third-party code;
  the user decides before it is added. Without it, a BC7 texture there is
  missing, logged once.
- **sRGB sampling** (above).
- **Releasing embedded images under the texture budget**: report
  `59-tsre-handoff.md` (embedded reload) describes it. Today embedded
  images count toward the budget but are never released. That is
  separate work, not this part.
- Whether DX10 DDS (plan step 1) comes on the same branch.

### Working beside another session

Shapes task 23's step 4 (packed GPU vertices) runs at the same time, on
`feature/gltf-quantization` in `~/TSRE5vc-gltf-quantization`. It is paused
until the user restarts it. Both change `GltfShape.cpp`, but in different
places: texture lookup here, vertex building there. Whichever branch
merges second takes main in first. Builds can overlap. Time loads or
measure memory only when no other build or capture runs: check
`pgrep -af 'ninja|TSRE5vc'` first. Every TSRE run rewrites `log.txt` in
its worktree's root, never in another's.

### When done

Write results in this file (a "Results" section, the open items under
"Open") and update the textures roadmap entry. Ask the user before
merging, following the merge steps the user's notes describe.

## Why

Since 2026-11-10 TSRE picks a texture's file as Open Rails does: the `.dds`
of an `.ace` or `.dds` name when there is one, else the `.ace`
(`ContentPath::textureSource`, `docs/features/textures-and-texlib.md`). Newer
Open Rails content made with modern tools ships `.dds` files TSRE cannot
read yet: the DX10 header (`DDS_HEADER_DXT10`, a DXGI format code), which
such tools also write for plain BC1 to BC3, and the block formats behind it
(BC7 above all, BC4 and BC5 for single and two channel maps, BC6H for HDR).
Today such a file fails, and TSRE loads its `.ace` in its place when there
is one (`loadAceForUnreadableDds` in `TexLib.cpp`, logged once a file);
without an `.ace` the texture is missing.

## Where things stand

- `DdsLib` (`src/tsre/texture/DdsLib.cpp`): legacy headers only; DXT1, DXT3
  and DXT5 kept as blocks, uncompressed 24 and 32-bit decoded. An unknown
  FourCC (`DX10`, `ATI1`, `ATI2`, `BC4U`, `BC5U`...) marks the texture
  missing.
- `DdsImage.cpp` (the CPU-only reader for image tools) rejects DX10
  outright ("DX10 DDS formats are not supported").
- GPU: QRhi uploads BC1 to BC3 (`RhiTextures.cpp`, BC1 support checked at
  startup; DXT1 with alpha uploaded as BC3). No BC4, BC5, BC6H or BC7 yet.
- CPU decode (`DxtCodec`): DXT1, DXT3, DXT5, for editing, thumbnails,
  readback and the native OpenGL renderer.
- On this machine (2026-11-10): 5,927 `.dds` files, all DXT1/3/5 or
  uncompressed (none with the DX10 header): nothing to see yet; the gap is
  for other content.
- BC7 encoding was benchmarked for on-load compression (task 04,
  "Compression benchmark"): a different job (encoding), but its GPU upload
  is the one this task adds.

## Plan

1. **Read the DX10 header** in `DdsLib` and `DdsImage`: after the legacy
   header when the FourCC is `DX10`, the DXGI format, the resource
   dimension (2D only; arrays and cube maps rejected with a message), the
   array size (1). Map DXGI formats: BC1-BC3 (`_UNORM` and `_UNORM_SRGB`) to
   the paths there are; BC4, BC5, BC6H (UF16), BC7 (and `_SRGB`) to new
   ones; `R8G8B8A8`/`B8G8R8A8` to the uncompressed path. Legacy FourCCs
   `ATI1`/`BC4U` and `ATI2`/`BC5U` too.
2. **GPU upload of the new blocks** through QRhi (`QRhiTexture::BC4`,
   `BC5`, `BC6H`, `BC7`), each checked with `isTextureFormatSupported`
   once; where one is not supported, decode on the CPU and upload RGBA8
   (memory and time logged). The Deck's AMD GPU takes all of them under
   Vulkan. sRGB: as the BC1-BC3 paths treat it today (check how the
   shaders expect colour textures).
3. **CPU decode** for what needs pixels (editing, thumbnails, readback, the
   native OpenGL renderer, mip regeneration): `bcdec` (Sergii Kudlai,
   single header, public domain or MIT) for BC4 to BC7, behind `DxtCodec`.
   A third-party file: the user decides before it is added.
4. **Keep the `.ace` fallback** for files still unreadable (corrupt, a
   format left out such as BC6H if not done, a texture array).
5. **Mipmaps:** the file's own levels kept as blocks; the shape-texture
   mipmap settings (`core.rendering.shapeTextures.*`) "regenerate" and
   "improve" decode, make the levels and upload uncompressed, as for DXT
   today (or skip for BC6H/BC7: to decide).

## Tests

- Fixture files (small, made in the test from known pixels where a
  writer exists; else a few bytes of known BC7 blocks checked in): DX10
  BC1, BC3, BC4, BC5, BC7, BC7 sRGB, R8G8B8A8; legacy ATI1, ATI2.
- Each: loads, size and mip count right, decoded pixels against the
  reference within the format's error, uploaded as blocks where supported.
- A DX10 cube map or array: rejected with a message, the `.ace` loaded if
  there is one.
- `texture-readback`, `texture-residency`, `content-path` suites still
  pass; a capture with a BC7 texture in a shape, against the same texture
  as BC3.

## Open

- BC6H (HDR): content uses it rarely for shapes; it needs a float upload
  path on the CPU fallback.
- The ACE converter (`tsre_ace_tool`) could then convert to and from DX10
  DDS; BC7 encoding is task 04's question (encoder, time).
