# Terrain task status

The [procedural terrain format and renderer reference](../../features/procedural-terrain-showcase.html)
summarizes the implemented TSRE data model, compatibility fallback, seasons and
the corresponding Open Rails feature branch in one shareable HTML document.

Reviewed against the source and recorded/user-reported tests on 2026-09-08.
This is a status review, not a fresh exhaustive interactive acceptance run.
The long task files retain historical proposals and rejected alternatives;
their old future-tense checklists do not by themselves mean work is missing.
Includes the ACE v2 integration, procedural save optimizations and independent
detail distance. Test counts in historical sections remain milestone-specific.
KEY_F line-continuity assessment corrected on 2026-09-11; implementation is
intentionally unchanged after reviewing its current callers.

## Current tasks

Planned (2026-10-26): [loading tiles ahead of the camera](../world/tile-streaming.md)
(world and terrain tiles at a tile crossing). Measured there: terrain tile
memory by resolution (256 to 1024 samples, 2048 expected), the paged mesh
build's time at 1024 samples, and about 21 MB held by each procedural tile.

Research (2026-12-09, `feature/ground-cover`): [ground cover from painted
terrain materials](ground-cover.md), grass and scree drawn four ways and
measured; supersedes the scattering draft below.

New draft (2026-10-18): [terrain painting, vegetation scattering and bulk
instance submission](terrain-vegetation-scattering.md). Optional scatter presets
on existing materials, deterministic terrain-fitted instance cells and a generic
renderer bulk path. No implementation or performance acceptance is claimed.

The [B-key creation status](../../features/terrain-tile-creation-status.md)
shows terrain descriptor presence/layout independently of QuadTree population,
including files on disk that are not registered in the tree.

| Task | Implementation status | Remaining work / qualification |
|---|---|---|
| [Complete T-file structure and parser](terrain-tfile-structure-and-parser.md) | Typed binary model/codec and engine/editor migration implemented 2026-09-21; all-set shader edits, effective patch-F resources, procedural extension preservation and CPU/GPU tests | Runtime report records measured overhead and corpus checks. Exhaustive allocation/FPS and interactive external-editor acceptance remain; text codec is a separate milestone. |
| [World transfer mesh](../world/transfer-terrain-conforming-mesh.md) | Terrain-conforming mesh, surface/LOD cache, decal depth handling and separate hole-cover mesh implemented; 53 CPU and 44 OpenGL checks pass; user visual acceptance recorded | Transfers cover holes by default; optional hole-following UI and route-wide transfer ordering remain possible follow-ups, not requirements of this implementation. |
| [Heightmap resolution](terrain-heightmap-resolution.md) | Core support, validation, profiles and shared creation UI implemented | KEY_F callers already submit separate continuous paths; explicit breaks are optional future API cleanup, not a confirmed defect. Deprecated simple lookup is a separate migration below. Older defect descriptions are historical, not current code. |
| [Patch count](terrain-patch-count.md) | Regular grids through P32 load, view, edit and save; picking implemented | Larger/rectangular/custom grids are outside scope, not unfinished P32 work. |
| [Paged mesh/shared maps](terrain-paged-mesh-and-shared-map.md) | Selected 8-byte float-height/derived-coordinate layout, shared vertices, page traversal and dirty-patch updates implemented | Exhaustive interactive gap/map/selection/shadow and Gather coverage is not recorded. Raw-height and 10/12-byte alternatives remain comparison designs, not selected implementation requirements. |
| [Adjacent edges](terrain-adjacent-edge-cache.md) | Native edge sections, interpolation and invalidation implemented; consumed by LOD | User confirmed cross-tile behavior. Full seam/normal test matrix is not recorded. Rare missing diagonal-owner corner uses the agreed best-effort fallback; no forced unload broadcast. |
| [Basic discrete LOD](terrain-basic-discrete-lod.md) | Tile-local and cross-tile milestones implemented and user-tested | Larger-than-2:1 transitions and mixed spacing along one patch edge remain deliberately best effort. No additional ratio templates or E/AS refinement promised. |
| [Height brushes](terrain-height-brush-performance.md) | Direct tile brush, reusable float area, example, profiling and exact normal optimization implemented and tested | User accepted speed. Populated-route/multiplayer performance coverage is not established by empty-route tests. Old brush remains for comparison/unusual-grid fallback; old paged normal implementation is removed. |
| [QuadTree recovery / simple lookup migration](terrain-simple-lookup-migration.md) | Common backend migration, descriptor-derived temporary trees, E&M Fix and ordinary-save adoption implemented 2026-09-21; `TerrainLibSimple` removed | All existing TD footprint levels supported; reconstruction cannot recover populated-without-payload entries. Interactive acceptance remains. |
| [Procedural materials](terrain-procedural-materials.md) | Experimental demo; four-worker loading and synchronous painting tested | Compressed ID plane, F2 tools, shader import, BC1/RGB sharing, tile-level cache release and bounded background generation. Nearest-visible-first requests/uploads within each tile; draw order unchanged. Other production features deferred. |
| [Procedural baked fallback / catalogue](terrain-procedural-baked-fallback.md) | Stage A, DXT1 follow-up and Stage B route catalogue implemented/tested | One 1024-square opaque DXT1 ACE bake on save, incremental saves and independent 2048 m detailed-texture distance. Stage B uses a UTF-16 route material catalogue with stable UiDs; earlier catalogue alternatives are historical. |
| [Procedural seasons and route-wide baking](terrain-procedural-seasons.md) | Completed 2026-09-11; automated checks and user visual acceptance passed | Per-source seasonal/rain fallback, snow-free Winter, per-variant bake revisions, current-variant saves and CLI/Settings-menu batch baking. Optional extended verification is listed in the task. |
| [Procedural token tile migration](procedural-token-tile-migration.md) | Completed 2026-09-09; automated validation and visual Route Editor acceptance passed | Migration backup retained for manual removal when no longer wanted. |
| [Procedural material container](terrain-procedural-material-container.md) | Terrain-level container relocation, 2026-09-29 | Avoid ORTS strict sample-block rejection; read both parents, save only the new container. Runtime interoperability verification pending. |
| [Procedural map resolution and bake sampling](terrain-procedural-map-resolution.md) | Backend implemented/tested; direct TSRE renderer deferred | TSRE and the Open Rails branch accept 2048-8192 maps. TSRE preserves native authoring size and uses a 2 x output bake intermediate while retaining the full-output path; direct GPU map upload/dirty rectangles wait for `feature/gather-renderer`. |

## Tracked milestone and sub-task checklist

This is the current checklist. Unchecked items are not implied authorization to
implement them; deferred designs are not blockers for the working terrain tools.

- [x] Heightmap resolutions, validation and shared tile-profile UI.
- [x] Regular patch grids through P32, including editing/picking/saving.
- [x] Paged shared terrain/map meshes with the selected 8-byte layout.
- [x] Native adjacent-edge cache and cross-tile discrete LOD stitching.
- [x] Fast height brushes, reusable float-area API and exact normal optimization.
- [x] Procedural ID-map painting/fills, cross-tile shader import and shared output.
- [x] Four-worker lazy generation, per-tile nearest-first scheduling and residency release.
- [x] Stage A bake/disable fallback, miniature caching and incremental saves.
- [x] Independent 2048 m detailed-texture distance and load-time bake prefetch.
- [x] DXT1 baked fallback, now 1024-square: 421 CPU checks in both near-output modes and procedural GL pass; old-size regeneration, legacy RGB loading and unchanged-block preservation covered.
- [x] [Stage B route material catalogue](../../features/terrain-material-library.md): UTF-16 `.dat`, stable UiDs, tile-local byte-ID mapping, Choose/From image, legacy no-table fallback and mapping-aware undo. User confirmed the revised separate-button and mixed-material history workflow works.
- [x] [Procedural undo](terrain-procedural-materials.md#procedural-undo-follow-up): one deep ID-map snapshot per tile/action; existing two-second stroke segmentation; background level-1 compression; restore IDs, toggle/palette/UV state, not generated textures. Region deltas remain an alternative.
- [x] [Procedural settings JSON/editor](../../features/terrain-procedural-settings.md): master enable switch, detail distance, output sizes and optional debug/restore validation. Boundary sampling belongs to material definitions, not global settings.
- [x] [Procedural seasons and route-wide baking](terrain-procedural-seasons.md): directory fallback, per-variant records, CLI and route-filtered Settings-menu dialog; automated checks passed and user confirmed seasonal visual acceptance.
- [x] [Shared terrain seasons and startup dropdown](../../features/terrain-procedural-seasons.md#season-setting-and-static-editing): static terrain and transfers use the procedural fallback policy; seasonal painting protects fallback sources. Shape rain support remains deferred; this follow-up awaits interactive acceptance.
- [x] [QuadTree recovery](terrain-simple-lookup-migration.md): remove `TerrainLibSimple`, use descriptor-derived temporary trees, and adopt repairs through E&M Fix/auto-fix before ordinary Save.
- [x] [Complete T-file structure and parser](terrain-tfile-structure-and-parser.md): binary preservation and direct typed caller migration, including all-set shader edits and external patch flags. See its separate acceptance/future-text checklist.
- [x] After separate approval, update procedural test/local-route tiles that use
  the three prototype SIMIS token IDs; no runtime compatibility aliases added.

Deferred production features / testing (not requirements to close Stage A):

- [ ] Richer material/UV/detail/mixing properties, source alpha and physical-scale policy.
- [x] [Dynamic procedural-map resolution and smaller bake intermediates](terrain-procedural-map-resolution.md) backend: native-size load/edit/undo/save and optimized 2 x bake cache misses. Direct TSRE GPU-map rendering remains renderer-dependent.
- [ ] Live source reload (seasonal implementation now has its own agreed task above).
- [ ] Procedural route merge, portable export/sidecar cleanup and multiplayer support.
- [ ] Broader Gather, gap/seam/shadow and populated-route/multiplayer acceptance coverage.
- [ ] E/AS-driven adaptive triangulation.
- [ ] Quantized heights/rebasing and other retained vertex-layout experiments, if measurements justify them.
- [ ] Global memory management and expanded/custom-layout policies, as separate tasks.

## Actual follow-up implementation

### Procedural settings implemented (2026-09-10)

- First control: enable/disable procedural materials globally. Disabled means
  bypassing procedural functionality and displaying the tile's static textures;
  it is not the F2 conversion tool and must not remove the tile's procedural
  references or material-ID data. Disabled mode skips procedural loading/saving
  and protects texture edits; ordinary height editing/saving remains available.
- Expose detailed-texture distance and generated patch/baked tile output sizes
  through the existing JSON settings registry/editor, preserving current defaults.
  Distance applies live; the master switch, sizes and validation require an
  application restart. See the linked feature documentation for keys and choices.
- Do not add a global boundary-sampling selector: this belongs to future material
  properties. Current scattering remains until that material work is implemented.
- Optional advanced validation hashes the entire ID map plus generation/source
  metadata. A mismatch requests rebaking but does not hide the existing fallback.
  Default remains off; its purpose and cost must be clear in the editor.
- `.pmap` v1 dimensions are now honored for square power-of-two maps from 2048
  through 8192. Loading, addressing, painting, generation, undo and saving retain
  the native authoring size. Newly created maps still default to 4096, so existing
  route creation behavior is unchanged.

### Other implementation work

- QuadTree recovery migration is implemented using temporary reconstructed trees,
  rather than the earlier arithmetic 2 km facade. Remote clients retain the
  server-supplied index. Interactive recovery acceptance is described in its task.
- More area tools can adopt `TerrainHeightArea`, but only where useful or
  measured; universal conversion is not required to finish height painting.

### KEY_F line continuity — reviewed, leave unchanged

The earlier claim that current KEY_F inputs concatenate unrelated track paths
was incorrect. `Route::setTerrainToTrackObj()` submits each static TrackShape
path separately; dynamic-track sections form one continuous path. Group members
are processed separately too. `TSection::getPoints()` samples straight and curved
sections at intervals of 4 m or less, including endpoints. Generic shape borders
use point-stamping mode, not connected segments.

`TerrainLibQt::setTerrainToTrackObj()` has no explicit line-break markers. Its
connected-path mode retains a defensive 8 m **3D distance** guard: consecutive
points within that distance form a segment; more distant pairs are stamped at
their endpoints without a connecting strip. This threshold is independent of
terrain sample resolution and normally should not trigger for current track
inputs.

No current in-editor reproduction of an erroneous path connection was found.
A hypothetical caller passing several disconnected paths in one flat array
could defeat the guard, but that is not how current KEY_F track callers work.
The user chose to retain the code as-is. Explicit strip boundaries remain an
optional API improvement if future callers need disjoint paths in one call,
not an outstanding correctness fix. See the
[heightmap task](terrain-heightmap-resolution.md#7-height-brushes-and-track-bed-deformation)
for implementation references.

## Deferred designs, not blockers for current terrain

- Quantized GPU height, tile/patch-local floor/scale and rebase policies;
  10-byte SoA, 12-byte baseline and the other 8-byte candidates. Keep their
  descriptions in the paged-mesh task for future comparisons.
- E/AS/error-bias-driven adaptive triangulation. Basic distance LOD is already
  implemented independently. The
  [MSTS analysis report](../../msts/msts-terrain-adaptive-lod-analysis.md)
  contains a static-analysis milestone; it is not an implemented TSRE renderer.
- Global memory management, expanded custom layouts, and exact stitching for
  deliberately unsupported configurations.

## Related renderer tasks

[High-resolution Gather](../renderer/04-terrain-highres-gather.md) has terrain
packet submission in the current source, including paged geometry and LOD.
Its full visual acceptance cannot be inferred from that alone.
[Distant terrain/water/sky](../renderer/05-terrain-distant-water-sky.md) is a
separate renderer-integration task and is not marked complete here. Gather
itself remains unfinished; terrain completion does not close that workstream.

## Historical text corrected by this review

The heightmap task formerly described fixed-grid route-merge loops, equal-grid-
only seam filling, fixed-size AS loading, and spacing-validation decisions as
current problems. Code now uses destination sample/patch steps, cached world-
space edge sampling, opaque length-driven AS/unknown-buffer preservation, and
explicit integral-spacing/zero-rotation validation. Those original review
sections must not trigger duplicate implementation. For ErrorBias, distinguish
code execution from its practical effect: the recovered MSTS path does not
explicitly bypass E/error calculations when ErrorBias is zero, but multiplying
the error contribution by zero removes its effect on LOD selection, yielding
maximum detail. This is consistent with the MSRE dialog descriptions reported
by the user: **0 = maximum detail, 1 = standard detail, 2 = half detail**. The
absence of a special bypass branch must not be interpreted as disproving that
zero effectively disables error-based mesh simplification. These UI descriptions
are not a claim that triangle counts scale exactly with the value.
