# TSRE Shapes and Shape Management (Current State)

For on-disk `.s`/`.sd` structure, blocks, fields and unresolved semantics, see the [MSTS shape file format reference](msts-shape-file-format.md). Backend selection and the SFileComplex history are documented in [Task 04](../tasks/shapes/04-sfile-complex-implementation.md).

## Scope
- Project: TSRE5vc
- Goal: document how shapes are represented, loaded, cached, and rendered today.
- Non-goal: implement new formats (see `docs/tasks/shapes/`).

## Terminology (used in this doc)
- **Complex shape (asset/model):** file-backed, multi-part, can have per-instance state (today: `ComplexShape` interface implemented by `SFileLegacy` and `SFileComplex` for MSTS `.s` + optional `.sd`, and `GltfShape` for `.gltf`/`.glb`).
- **Simple shape (render primitive):** a single renderer-owned mesh with a very small material model (today: `OglObj`), typically procedural/editor helpers.

## Evidence Base (Code Anchors)
- Shape cache and lifetime: `src/tsre/shape/ShapeLib.h:19`, `src/tsre/shape/ShapeLib.cpp:70`
- Complex shape abstraction: `src/tsre/shape/ComplexShape.h:32`
- Default MSTS shape implementation: `src/tsre/shape/SFileLegacy.h:36`, `src/tsre/shape/SFileLegacy.cpp:62`
- Opt-in MSTS shape implementation: `src/tsre/shape/SFileComplex.h:11`, `src/tsre/shape/SFileComplex.cpp:195`
- glTF/GLB shape implementation: `src/tsre/shape/GltfShape.h:29`, `src/tsre/shape/GltfShape.cpp:795`
- MSTS `.sd` metadata handling: `src/tsre/shape/SFileLegacy.cpp:468`
- Per-instance state for shared shapes: `src/tsre/shape/SFileLegacy.cpp:845`
- Gather queue submission for shapes: `src/tsre/shape/SFileLegacy.cpp:987`
- World object -> shape submission path: `src/tsre/world/objects/WorldObj.cpp:603`
- Typical world object load path: `src/tsre/world/objects/StaticObj.cpp:82`, `src/tsre/world/objects/TrackObj.cpp:110`
- Simple render primitive contract: `src/tsre/ogl/OglObj.h:21`, `src/tsre/ogl/OglObj.cpp:117`
- Procedural shapes using OBJ templates: `src/tsre/procedural/ProceduralShape.h:39`, `src/tsre/shape/ObjFile.cpp:19`
- Shape viewer depends on `ShapeLib` and renders via `ComplexShape`: `src/shapeViewer/ShapeViewerGLWidget.cpp:229`
- Procedural/in-memory textures via `TexLib`: `src/tsre/ogl/TextObj.cpp:64`, `src/tsre/texture/TexLib.cpp:90`, `src/tsre/texture/PaintTexLib.cpp:20`

---

## 1. Complex Shapes: `ComplexShape` + `SFileLegacy` (MSTS `.s`)

TSRE uses the format-agnostic `ComplexShape` contract for world objects and tools. Implementations currently include:
- `SFileLegacy` (MSTS `.s` + optional `.sd`; the default)
- `SFileComplex` (MSTS `.s` + optional `.sd`; opt-in Complete/Compact backend, see [Task 04](../tasks/shapes/04-sfile-complex-implementation.md))
- `GltfShape` (glTF 2.0 `.gltf` and GLB `.glb`)

The original `SFile` class with its `SFileC`/`SFileX` readers has been removed; `SFileLegacy` replaced it with the same parsing and rendering behavior and separate CPU loading and GL initialization.

### 1.1 What `SFileLegacy` Represents
`SFileLegacy` is both:
1) a **loader/parser** for MSTS shape data (`.s`), and
2) a **renderable asset** with one renderer-owned mesh per subobject (`MeshHandle`) that can submit draw packets.

Key capabilities embedded in `SFileLegacy`:
- **Multiple distance levels (LOD):** `distancelevel[]` plus `state[stateId].distanceLevel`, set per object by `ShapeLod` (section 3.2).
- **Subobjects and parts:** each distance level has `subobiekty[]` with `czesci[]` parts, each part has `offset`, `iloscv`, `prim_state_idx`.
- **Matrix/node hierarchy and toggles:** matrix list `macierz[]` and per-instance `enabledSubObjs` mask (see `enableSubObjByName` queue usage).
- **Animations:** parsed into `animations[]` and advanced by `updateSim(deltaTime, stateId)`.
- **Bounds/size:** `bound[6]` and `size` via `getSize()`.

### 1.2 File Variants Parsed by `SFileLegacy`
`SFileLegacy::loadData()` supports both MSTS encodings:
- **Binary** (token stream) path: detected by `FileBuffer::isBinarySimis()`, then parsed by the `odczytaj*c` section readers.
- **Text** path: parsed by the matching `odczytaj*` section readers for the same conceptual sections.

`load()` parses and then runs `initGL()`, which builds renderer-owned meshes and needs no GL context; the renderer uploads them before the first draw. Readiness does not depend on the current context, since all TSRE GL widgets share one context group. The section readers are static members of `SFileLegacy`, so "format support" is still intertwined with its internals; `SFileComplex` separates it into `SFileDocument`.

### 1.3 `.sd` Metadata (`loadSd`)
`SFileLegacy::loadSd()` reads `pathid + "d"` (MSTS `.sd`) and populates:
- `esdDetailLevel` (used by some objects as default detail level),
- `esdAlternativeTexture` and seasonal `texPath` adjustments,
- `esdBoundingBox` (complex bounding boxes),
- `snapable` flag.

This is also where per-season texture path rewriting happens today.

### 1.4 Shared Asset + Per-Instance State (`newState`)
MSTS shape objects are **shared** via `ShapeLib`, but each world object instance can have different runtime state.

This is handled by an internal vector of `State` entries keyed by `stateId`:
- `newState()` allocates a state slot and returns an id.
- world instances store that id as `WorldObj::shapeState` and pass it back on render/update calls.

This is a critical design point to preserve when adding new model formats: shared GPU asset + per-instance state.

### 1.5 Rendering
Shapes draw only through the gather renderer:
`pushRenderItem(queue, selectionId, stateId)` submits persistent `RenderItem`
packets to the `RenderQueue` (see `src/tsre/renderer/RenderQueue.h`).

- **Static states share packets.** A non-animated state submits the packet set
  of every state that draws the same parts. `SFileLegacy` keys the sets by
  distance level and enabled sub-objects; `SFileComplex` by LOD, enabled and
  disabled sub-objects and disabled parts, and also shares the static pose
  matrices of each LOD. Repeated objects of one shape therefore submit the
  same packets, which the renderer draws as one instanced draw call.
- **Shared packets carry bounds.** Each part's bounding sphere, computed when
  the part is uploaded and moved by its static matrix, lets the renderer cull
  it against the camera and each shadow map.
- **Animated states keep their own packets** with per-frame matrices; they are
  neither shared nor culled.
- `GltfShape` packets do not depend on the instance state (glTF animation is
  not drawn yet), so every state submits one shared set; each primitive's
  bounds are computed when it is uploaded. glTF materials are drawn with
  the PBR program and honour `doubleSided`
  (`docs/tasks/shapes/06-gltf-pbr-materials.md`).
- Caches are rebuilt when `invalidateRenderState()` is called or the shape is
  reloaded; `SFileComplex` also drops them when its GL data is released.

---

### 1.6 Materials (Shapes Task 13)
- MSTS light materials -6 and -7 draw a specular highlight of the sun (powers 25 and 750, `MstsSpecular.glsl`).
- PBR materials: primitive states with the shader names `PbrTexDiff` and `BlendAPbrTexDiff`, textures base colour, ORM(C) and normal map, factors from the `.sd` (`ESD_TSREMaterial`, keyed by the base colour texture), drawn through the glTF shading (`MstsMaterials`, both MSTS backends).
- Displays (task scripting 02): the `.sd`'s `ESD_TSREDisplay` blocks (`ShapeDisplays`, both MSTS backends), documents drawn into textures shown through a state's texture overrides or on squares hung on matrices (`Ui::ShapeDisplays`, `Ui::RouteDisplays`). See the [displays guide](../guides/displays.md).
- Shape parts: on a `SelectionIdCodec::Kind::ShapePart` id a shape submits each primitive of its drawn level with its number; the Shape Viewer picks and highlights them.
- The Shape Viewer's materials window (View > Shape Materials) edits a complete MSTS shape's materials (`SFileComplex::setMaterial`, `assignMaterial`...), saved with File > Save, the `.sd` too. See `docs/tasks/shapes/13-msts-pbr-materials-and-editor.md`.

## 2. Shape Cache / Manager: `ShapeLib`

`ShapeLib` is the central cache of complex shapes used by both the editor and runtime:
- primary store: `std::unordered_map<int, ComplexShape*> shape` (`src/tsre/shape/ShapeLib.h:12`)
- id allocation: monotonic `jestshape` counter
- de-duplication: `addShape(path, texPath)` normalizes `pathid` and linearly scans existing shapes to match `ComplexShape::getPathId()` (`src/tsre/shape/ShapeLib.cpp:64`)
  - note: `texPath` does **not** participate in de-duplication today; if the same `pathid` is requested with different texture roots, the first cached shape wins. If we ever need per-instance texture roots, consider keying by `(pathid, texRoot)` or moving `texRoot` into instance state.
- format dispatch: `addShape(...)` loads `.gltf/.glb` with `GltfShape`; other extensions use the configured MSTS backend, `SFileLegacy` by default or `SFileComplex` when `TSRE_MSTS_SHAPE_BACKEND` is `complex` or `complex-compact` (with a warning for unknown extensions).

Notable characteristics:
- **The cache is keyed by pathid string**, but stored by int id.
- `ShapeLib::delRef/addRef` are currently stubs (shape lifetime is effectively "process lifetime" today).

---

## 3. World Objects: How Route Instances Bind to Shapes

### 3.1 Data Stored on `WorldObj`
Each placed world object typically stores:
- `int shape` (ShapeLib id)
- `ComplexShape* shapePointer` (direct pointer; may be set in `load`)
- `unsigned int shapeState` (per-instance shape state id)

See `src/tsre/world/objects/WorldObj.h:82`.

### 3.2 Common Render Submission Path
The base implementation `WorldObj::pushRenderItems(queue, ...)` targets the `ComplexShape` contract:
1) resolve `shapePointer` or lookup `Game::currentShapeLib->shape[shape]`
2) compute size/LOD cull; `ShapeLod::apply()` sets the distance level for the object's distance (Open Rails' selection; `TSRE_SHAPE_LOD=0` always draws level 0, `2` also hides objects past their last level's distance; [task 11](../tasks/shapes/11-msts-distance-levels.md))
3) multiply instance transform into `queue.transform()`
4) call `shapeToRender->pushRenderItem(queue, selectionId, shapeState)`

See `src/tsre/world/objects/WorldObj.cpp:603`.

### 3.3 Typical Load Flow (example: `StaticObj`)
`StaticObj::load` shows the most common binding pattern:
- `shape = Game::currentShapeLib->addShape(resPath + "/" + fileName)`
- `shapePointer = Game::currentShapeLib->shape[shape]`
- `shapeState = shapePointer->newState()`
- `shapePointer->setAnimated(shapeState, isAnimated())`

See `src/tsre/world/objects/StaticObj.cpp:82`.

This exact pattern is what a new model format must fit into if we want "use glTF in route files" without changing route object semantics.

---

## 4. Simple Shapes: `OglObj` + Procedural Generation

`OglObj` is a lightweight render primitive:
- keeps one renderer-owned mesh (`MeshHandle`, see `docs/tasks/renderer/16-renderer-owned-meshes.md`); `init()` needs no GL context
- supports a small material set: `NONE | TEXTURE | COLOR`
- can submit a `RenderItem` via `pushRenderItem(queue, selectionId, lod)` (`src/tsre/ogl/OglObj.cpp:117`)
- is widely used for procedural/editor visuals (lines, quads, markers, selection boxes, etc.)

Procedural track shapes and helpers are often built from OBJ templates:
- `ObjFile` parses a very small subset of Wavefront `.obj` (v/vt/vn + triangle faces), producing interleaved VNTA-like arrays (`src/tsre/shape/ObjFile.cpp:19`)
- `ProceduralShape` loads/caches these templates and emits `QVector<OglObj*>` batches (`src/tsre/procedural/ProceduralShape.h:39`)

This is conceptually a *different abstraction layer* than `ComplexShape`:
- `OglObj` is "a draw primitive"
- `ComplexShape` is "a shared model asset with per-instance state"

---

## 5. Shape Viewer Dependency

`ShapeViewerGLWidget::showShape(...)` uses `ShapeLib::addShape(...)` and stores the result as a `ComplexShape*` for rendering.
Hierarchy/texture/content panels call the `ComplexShape::fillShape*Info(...)` methods, so the viewer can work with any complex-shape format that implements the contract.

Texture lookup is the same for `.s` and glTF/GLB files. Route objects use the route's `TEXTURES` directory (`ShapeLib::addShape(path)`). A shape opened on its own in the Shape Viewer uses the route's `TEXTURES` when it lies in a route `SHAPES` directory, otherwise its own directory (`ShapeViewerGLWidget::textureDirectory`). glTF external image URIs resolve against that directory.

Any attempt to add **non-MSTS** complex shapes to the shape viewer UI will need a deliberate compatibility plan for:
- the shape viewer UI (hierarchy/texture inspection),
- any other tools that assume MSTS-only shapes.

---

## 6. glTF/GLB Notes (Current Implementation + Constraints)

glTF/GLB is implemented as a `ComplexShape` (`GltfShape`) and is loadable through `ShapeLib` like MSTS shapes.

Major constraints to plan for:
- **Shared asset + per-instance state must remain** (world objects already rely on `shapeState`).
- **Renderer packet contract:** a renderer-owned mesh (`MeshHandle`) plus a vertex or index range. Indexed draws are supported; the MSTS loaders and glTF/GLB still expand indexed geometry into non-indexed vertex arrays.
- **Texture system is pathid + hashid based** (`Texture::hashid` is used for de-duplication in `TexLib`). While most textures are file-backed, TSRE already supports procedural/in-memory textures (e.g. `TextObj` uses `.:paintTex` handled by `PaintTexLib`). This means GLB embedded images can be supported by registering them in `TexLib` under a content hash (and optionally decoding in a worker, similar to other texture loaders).
- **Material/alpha model is simple and shader-driven**. The current shader uses the `alpha` vertex attribute with sign semantics:
  - positive value (e.g. `1.0`) forces opaque output alpha
  - negative value encodes an alpha cutoff (`discard` when `texAlpha < -vAlpha`)
  This maps naturally to glTF `OPAQUE` and `MASK`. glTF `BLEND` is supported with known limitations (ordering/sorting is renderer work); current best-effort behavior is closer to "alpha test + blend" than a fully sorted transparency pass.
- **PBR:** glTF metallic-roughness materials, normal maps and image-based light are drawn by the PBR program variant; see `docs/tasks/shapes/06-gltf-pbr-materials.md` for the simplifications and what needs a new renderer.
- **Compressed geometry** (`docs/tasks/shapes/23-gltf-mesh-quantization.md`): `KHR_mesh_quantization` attributes are decoded into the usual float vertices (packed GPU vertices are not done); `EXT_meshopt_compression` and `KHR_meshopt_compression` views (every mode and filter) are decoded once into their buffers at load, by meshoptimizer's decoders (`thirdparty/meshoptimizer`). A file requiring Draco is not loaded; another required extension TSRE does not read is drawn without it, with a warning.
