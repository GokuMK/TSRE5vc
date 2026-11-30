# TSRE Textures and Texture Management (Current State)

Updated 2026-09-08 for the [new ACE library](ace-library.md). That guide contains
API examples, memory policy, format qualifications and verification commands.

## Scope
- Project: TSRE5vc
- Goal: document how textures are identified, loaded (threaded), cached, and uploaded to OpenGL today.
- Non-goal: fully generalize the texture pipeline for all encodings (see `docs/tasks/textures/`).

## Evidence Base (Code Anchors)
- Texture cache and loader dispatch: `src/tsre/texture/TexLib.cpp:68`
- Texture identity/de-dup mechanism: `src/tsre/texture/TexLib.cpp:94`, `src/tsre/texture/Texture.cpp:22`
- OpenGL upload path: `src/tsre/texture/Texture.cpp:351`
- ACE worker/document adapter: `src/tsre/texture/AceLib.cpp`
- ACE container and codecs: `src/tsre/texture/AceDocument.cpp`, `src/tsre/texture/DxtCodec.cpp`
- DDS document and loader (every level; DXT blocks kept, an opaque DXT1 as BC1; pixels decoded): `src/tsre/texture/DdsDocument.cpp`, `src/tsre/texture/DdsLib.cpp`
- KTX2 document and loader (BC1 to BC3 or pixels, Zstandard or zlib per level): `src/tsre/texture/KtxDocument.cpp`, `src/tsre/texture/KtxLib.cpp` (zstd in `thirdparty/zstd`)
- Standard image loader (QImage -> RGB/RGBA): `src/tsre/texture/ImageLib.cpp:21`
- Procedural/in-memory texture example (text rendering): `src/tsre/ogl/TextObj.cpp:64`, `src/tsre/texture/PaintTexLib.cpp:20`

---

## 1. Core Types

### 1.1 `TexLib`
`TexLib` is the global texture cache:
- store: `std::unordered_map<int, Texture*> TexLib::mtex`
- id allocation: monotonic `jesttextur`
- API shape:
  - `addTex(path, name)` and `addTex(pathid)` for cache + load dispatch
  - `addTex(Texture*)` for registering pre-populated in-memory textures (content-hash, procedural, embedded)
  - `getTex(pathid)` for lookup by identity
  - `cloneTex(id)` and `save(...)` for editor flows

Loader dispatch is based on file extension (or pseudo extension):
- `.ace` -> `AceLib`
- `.dds` -> `DdsLib`
- `.ktx2` -> `KtxLib`
- `.png/.bmp/.jpg/.tga` -> `ImageLib`
- `.:paintTex` -> `PaintTexLib` (procedural/in-memory)
- `.:mapTex` -> `MapLib` (procedural/in-memory)

### 1.2 `Texture`
`Texture` represents a single texture resource with:
- identity: `pathid` and `hashid[]` (multiple aliases supported)
- CPU-side pixels: `imageData`, `bytesPerPixel`, `type` (GL_RGB/GL_RGBA), `loaded`, `editable`
- optional encoded blocks for direct GPU upload: `compressedData` + `compressedGLFormat`
- transient authored mip staging: `sourceMipmaps`; released after successful upload
- small ACE metadata: `aceMetadata`; full source document: explicit opt-in `aceDocument`
- GPU-side handle: `tex[0]`, `glLoaded`

`hashid[]` is used for identity matching in `TexLib::getTex/addTex`. Example: `Texture(pathid)` adds `pathid` and may add an alias (e.g. `.dds` adds a corresponding `.ace` alias; `addTex` adds the name asked for when the file loaded is the other one, a `.dds` name with only its `.ace` there) (`src/tsre/texture/Texture.cpp:22`).

---

## 2. Identity, Hashing, and De-duplication

### 2.1 Current De-dup Key
`TexLib` de-duplicates by **string identity**, not by image content:
- it scans existing textures and compares `pathid` against each `Texture::hashid[]` entry.
- this supports aliases: an `.ace` and a `.dds` name of one texture find it.
- which file a name loads is Open Rails' choice (`SharedTextureManager.Get`, since 2026-11-10): for an `.ace` or `.dds` name its `.dds` when there is one, else its `.ace` (`ContentPath::textureSource`; an `.ace` name's `.dds` in lowercase, a `.dds` name as spelt). For an `.ace` key a texture loaded from the `.dds` wins over one loaded from the `.ace` (both cached when the `.ace` was loaded before its `.dds` came), without a disk probe; a cache hit by either name probes nothing.
- a `.dds` TSRE cannot read (`DdsLib`: DXT1 to DXT5 and uncompressed ones, not DX10's such as BC7) beside its `.ace`: the `.ace` loads into the same texture, its `pathid` kept, logged once; one with no `.ace` beside it is logged once with its error.
- a `.ktx2` (section 8) loads when it is named, or as TSRE's last step for an `.ace` or `.dds` name: its `.ktx2` only when none of the files the name could load is there, so an existing `.ace` or `.dds` always wins; no name is swapped for `.ktx2`. The same in a server client's `RouteFiles::textureSource`.
- names written into MSTS files stay `.ace` (`ContentPath::authoredTextureName`): a terrain `.t`'s materials (`Terrain::setTexture`), the legacy procedural paint's match. An `.ace` written beside a `.dds` of its name (`AceLib::save`) logs that the `.dds` hides it; the terrain material library's imports take another name rather than make such a pair.
- a texture that failed to load (`missing` or `error`) is remembered: `addTex` returns its id again (a usable texture of the same identity wins) instead of making a new entry and loading the file again for every shape that asks. `getTex` still finds only usable textures. A reload tries it again, at once and in place, so every holder of the id gets it: `addTex(..., true)` (legacy shape reload), `reloadTexIfPresent`, and `TexLib::retryIfFailed(id)`, which complex and glTF shape reloads call for their textures. `TexLib::reset()` (a route load) forgets them. A failed texture is found again by either of its names; a file added later is picked up by a reload, not by the next request.

### 2.2 Procedural/In-memory Textures Already Exist
`TextObj` creates textures via a pseudo path ending with `.:paintTex` (e.g. `"Hello.size:32.color:#ffffff.:paintTex"`) (`src/tsre/ogl/TextObj.cpp:64`).
`TexLib` routes that to `PaintTexLib`, which fills `Texture::imageData` directly using `QImage/QPainter` (`src/tsre/texture/PaintTexLib.cpp:20`).

This pattern is important for GLB embedded images: TSRE already has a mechanism for non-file-backed textures.

---

## 3. Threading Model (Load vs Upload)

### 3.1 Loader Threads
Most loaders (`AceLib`, `DdsLib`, `ImageLib`) write into a shared `Texture*`:
- they read from disk (or generate pixels)
- they fill `Texture` fields (`width/height/type/imageData/...`) and may also fill `compressedData` for encoded sources
- they set `loaded = true` (and often `editable = true`)

`TexLib::addTex` runs them as tasks on one `QThreadPool` (`loaderPool()` in `TexLib.cpp`, one thread fewer than the CPU has, at least two), not as a `QThread` each: a route asks for thousands of textures, and every thread object started was kept. The pool belongs to the application; queued loads are dropped when it quits, running ones finished. A second request for a texture already registered returns its id and starts nothing. A reload runs at once on the calling thread, and a load of the same texture still queued is then skipped, so it cannot write the texture while the render thread uploads it. `MapLib` keeps its own thread.

A requester says whether it only displays a file texture or may edit it (`TexLib::addTex(..., TexLib::Display)`, the default, or `TexLib::Editable`: terrain, the procedural terrain material, terrain brushes). Under QRhi a display-only texture (`Texture::displayOnly`) is prepared on its loader thread (`Texture::prepareForRhi`: GPU-ready levels in `preparedLevels`, the source dropped); its upload only creates the GPU texture. It is never edited: `setEditable` does nothing, and `getImageData`/`readPixels`/copies read its pixels into a copy (CPU pixels, the prepared level, or a GPU readback). Asked for later as Editable, it loads again from its file with its source kept.

### 3.2 Memory Residency (QRhi)
Library textures stay under a memory budget (`core.rendering.textureMemoryBudget`; automatic by default: 60% of a discrete GPU's own memory, else an eighth of the RAM; `docs/tasks/textures/04-texture-memory.md`). `TexLib::residencyFrame` runs once a frame from the renderer; over the budget it releases the least recently used textures loaded from files and unchanged since (`Texture::reloadable`), unused for 30 s or more. A released texture (`Texture::released`) keeps its object, id and GPU handle; it loads again when used. Code that checks `Texture::loaded` itself must call `TexLib::request(id)` (or `TexLib::reloadReleased`) so a released texture comes back; code that needs the CPU pixels at once goes through `setEditable`/`decodeToCpu`, which reload it first (`TexLib::reloadNow`). Any change of a texture's pixels clears `reloadable`: edited textures are never released. `RhiTextures::release` retires a texture; the renderer deletes it once it dropped the resource sets made with it.

The budget also follows the GPU's memory (renderer task 42). Once a second the residency pass asks the renderer how much memory the GPU has left for TSRE: what its driver allows TSRE beyond what TSRE uses (Vulkan's `VK_EXT_memory_budget`; the system decides what to allow, other programs counted), plus what QRhi's memory blocks hold unused, since a released texture's memory goes back to its block and the block stays counted as used. A discrete GPU's own memory counts; an integrated GPU's own and shared memory together. The budget becomes what the textures could hold with a margin left free, when that is less than the setting: what they have on the GPU (pixels waiting for their first draw are not there yet) plus the room, less the margin (a 16th of the allowed, 512 MB to 1 GB: QRhi's unused memory includes its blocks in the RAM too), and at least an eighth of the budget (512 MB at most). That stays the same while textures come and go, and falls when something else takes the memory (meshes, buffers, other programs). It is lowered on two answers in a row (one taken amid uploads reads their staging buffers), and again only 3 s and 6 passes after the last time, as the driver tells released memory a few frames late; it goes back up as the room returns, at most to the setting. Without the driver's figures (OpenGL, other QRhi backends, drivers without the extension), a GPU resource TSRE could not create (`MemoryLog::created`) lowers it to three quarters of what the textures hold, until a minute passes without another failure; with the figures the room decides, as a create can fail for other reasons (an image too large, a lost device). Only textures unused for 30 s go, as always. `TSRE_GPU_ROOM=off` turns it off; `TSRE_GPU_ROOM=<MB>` tries it on a pretend GPU allowing that much, QRhi's allocations as TSRE's use (on lavapipe, whose figures are the computer's RAM). The log says when the budget is lowered and when it is back (`docs/features/log.md`).

### 3.2.1 Mipmaps on Shape Textures
Shapes sample their textures without mipmaps by default (`GLTextures()`: many MSTS textures' own mipmaps are ugly, and plain generated ones thin out alpha-tested foliage). `core.rendering.shapeTextures.mipmaps` turns them on for shapes (`SFileComplex::syncTextures`, legacy shapes through `RhiRenderer::packetTexture`). Under QRhi a display-only texture's levels come from `core.rendering.shapeTextures.mipmapSource`, made on its loader thread (`applyShapeMipmaps` in `Texture::prepareForRhi`):
- `file`: the file's own while they chain, ours below.
- `regenerate`: ours from level 0: 2x2 means with colours in linear light, and for cutouts (binary alpha) alpha scaled to keep level 0's coverage at the shapes' alpha test (0.51), so trees and fences stay dense at a distance. The scale is never under 1: blended parts draw with cutouts too, and the smallest scale reaching the coverage made opaque texels 131 (2026-10-27: a Vectron's DXT1 body texture, a cutout for a few holes, drawn half transparent on its blended body at CMK).
- `improve` (default): the file's own while each is within 12 (mean colour difference, 0 to 255) of ours made from the level above and, for a cutout, its coverage (scaled) within 0.1 of level 0's; ours from the first that is not.
Block-compressed textures keep level 0 as it is; their levels are decoded, made or kept, and encoded again (`DxtCodec::encode`, a bounding-box fit) when changed. `regenerate` and `improve` cost load time (decoding and encoding); off, nothing changes. `core.rendering.textureLodBias` shifts the base texture's mip level in `StandardFog.fs` and `StandardFast.fs` (QRhi; the OpenGL renderer leaves it at 0). All three apply after a restart; the OpenGL renderer has the switch only (its upload keeps the file's mipmaps or generates them). Open (user, 2026-10-27, for later): at Glucholazy (Prudnik, memory-jumps view 03) a young planted forest thins out more with `improve` than with `regenerate`. Likely fix: for cutouts keep the file's colours but always take ours, coverage-keeping, alpha (the file's alpha is what thins out).

### 3.2.2 Data Textures
`TexLib::addTex(..., TexLib::Data)` requests a display texture whose texels are data, not colour (PBR maps of MSTS shapes, shapes task 13: ORM(C), normal maps; `Texture::data`): a binary alpha is not treated as a cutout (its transparent texels keep their colour: an ORM's clearcoat mask), and made mipmaps average the values instead of colours in linear light.

### 3.3 OpenGL Upload Happens Later
OpenGL upload is not performed in the loader threads.
Instead, render code checks `Texture::loaded` and calls `Texture::GLTextures()` on demand (e.g. `SFileLegacy::pushRenderItem`, `OglObj::pushRenderItem`, terrain gather) to upload to GPU on the GL context thread.

---

## 4. Conversion and Upload (Current Behavior)

### 4.1 CPU Decode/Conversion Happens Per-Format
Each loader converts its input into CPU-side RGB/RGBA8:
- `AceLib` structurally parses ACE with `AceDocument`, decodes planar/packed/indexed images to RGB/RGBA, and keeps DXT1/3/5 blocks for direct upload. DXT2/4 normalize premultiplied colors on CPU. CPU-only callers explicitly request pixels. Authored mip staging is independent of eventual filtering.
- `DdsLib` reads through `DdsDocument`, as `AceLib` through `AceDocument`: the file's levels are kept (level 0 and `sourceMipmaps`), the texture quality skips the top ones, DXT1/DXT3/DXT5 stay blocks, and a DXT1 with no transparent texel in any level is DXT1 without alpha (`0x83f0`), so it goes to the GPU as BC1 rather than being expanded to BC3. DXT2/DXT4 and 16, 24 and 32-bit pixels are decoded to RGB/RGBA `imageData` (a 32-bit file's alpha only with its alpha flag).
- `KtxLib` reads through `KtxDocument` the same way: BC1 (with or without alpha), BC2 and BC3 stay blocks, RGB8/RGBA8 pixels as they are, BGRA8 swizzled; only the levels kept are read and unpacked.
- `ImageLib` uses `QImage` conversion to RGB888/RGBA8888.

### 4.2 GPU Upload is Usually Uncompressed (But Can Be Compressed)
`Texture::GLTextures()` uploads either:
- uncompressed pixels via `glTexImage2D(..., GL_UNSIGNED_BYTE, imageData)`, or
- compatible DXT1/3/5 blocks via `glCompressedTexImage2D`, with CPU decoding when unsupported.

After successful upload, `Texture::GLTextures()` deletes `imageData`, clears `compressedData` and `sourceMipmaps`, and sets `editable = false`. Small metadata remains; a full document remains only when explicitly requested. `GLTextures(true)` uses authored mips when staged, otherwise generates them. `false` uploads only the base level.

Note:
- `Game::AARemoveBorder` (alpha-border clearing) is not applied for the compressed upload path (we do not decode/patch/re-encode compressed blocks).

Implications:
- GPU textures can stay **compressed** for sources that provide compatible blocks (ACE and DDS DXT1/3/5, KTX2 BC1 to BC3).
- `editable` becomes `false` after upload (but `setEditable()` can read pixels back from GPU later; resident DXT3 uses compressed-byte readback plus CPU decoding, other formats use `glGetTexImage`).

---

## 5. Remaining Texture-Pipeline Work

ACE, DDS, KTX2 and Texture share CPU DXT decoding through `DxtCodec`; DDS and
KTX2 stage their authored mip chains, as ACE does (textures task 06).
Other image formats remain decoded RGB/RGBA sources. Full cache lifetime,
deferred GPU deletion and concurrent reload ownership are not redesigned here.

`editable` still means that CPU pixels are ready now. `setEditable()` decodes
retained blocks or reads back an existing GPU texture; it does not require
permanent duplicate storage. Pixel edits invalidate source blocks/document/mips.
`update()` regenerates mips only for a texture that uses them.

`TexLib::addTex(Texture*, true)` now moves content through
`Texture::takeContentFrom()` instead of manually copying selected fields.
Cache identity/aliases/reference count remain cache-owned. GPU replacement,
upload and readback require the owning context.

---

## 6. Texture Saving (Editor)
`TexLib::save(type, path, id)` is currently ACE-focused:
- it ensures the texture is editable (CPU decode, or existing-GPU readback; DXT3 bypasses driver decompression),
- then calls `AceLib::save(...)` to write RGB or RGBA ACE without mips by default;
- explicit `AceWriteOptions` select encoding/mips/zlib through the new API. Procedural baking now uses the document API with opaque DXT1, preserving unchanged blocks during incremental saves.

This is used by terrain/map-texture workflows; saving other formats is not implemented today.

---

## 7. Debugging / Memory Stats
TSRE can dump a quick texture summary to the console/debug output:
- hotkey: `Ctrl+Shift+F10` (Route Editor and Shape Viewer)
- output: total texture count + CPU pixel bytes, other CPU source bytes, and estimated GPU bytes (the existing `cpuEncodedMB` label includes staged mips/ACE metadata now)

Notes:
- GPU bytes are estimated from the uploaded internal format recorded at upload time (`Texture::gpuInternalFormat`).
- The dump is intended for quick comparisons (e.g. before/after refactors), not as a precise GPU profiler.

---

## 8. KTX2 Textures

Since textures task 06 (`docs/tasks/textures/06-ktx2.md`): Khronos KTX 2.0
files, for MaSzyna's pack above all (its DDS converted without loss), read
and written by TSRE's own `KtxDocument`.

What is read: a 2D texture (one layer, one face) of `BC1_RGB`, `BC1_RGBA`,
`BC2`, `BC3`, `R8G8B8`, `R8G8B8A8` or `B8G8R8A8` (each `_UNORM`, its `_SRGB`
twin read as the same: TSRE's shaders convert colour themselves), with
supercompression Zstandard, zlib or none, rows top to bottom
(`KTXorientation` `rd`, as DDS). The header, level index and key/value data
are checked before anything is allocated. Basis Universal, BC4 to BC7, cube
maps, arrays and 3D textures fail with a message naming them.

What is written (the texture converter): the DDS's blocks and mip chain as
they are, one Zstandard frame a level (level 19 by default, with its
checksum), levels stored smallest first, `KTXorientation` `rd` and
`KTXwriter`. A DXT1 becomes `BC1_RGB` when no texel of any level is
transparent, else `BC1_RGBA` (both engines decode the same pixels; MaSzyna
counts any BC1 as having no alpha, as it counts DXT1); DXT3 `BC2`, DXT5
`BC3` (an opaque DXT5 stays BC3: MaSzyna counts it as translucent);
uncompressed DDS `R8G8B8` or `R8G8B8A8`.

Names: section 2.1. MaSzyna's names (`MaszynaPaths`) try `.ktx2` after their
own list (`.dds .tga .ktx .png .bmp .jpg .tex`), a name written with `.ktx2`
first; `MaszynaMaterial` takes a KTX2's alpha from its format as from the DDS
it came from (any BC1 none, BC2 and BC3 yes). How the lookup finds a file is a
developer switch while its Windows timings choose: `TSRE_MASZYNA_LOOKUP`
`checks` (the default, file by file), `listing` (each folder's names read
once) or `lazy` (listed from a folder's 8th lookup); with it set, `log.txt`
has a summary line after the trainset scan and after each model's materials.

Converting: `docs/features/ace-converter.md` (`--folder FOLDER --to ktx2`).
Checks: the app suite `ktx2`.
