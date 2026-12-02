# Task 01 - MaSzyna models as a shape

## Objective

Draw `.e3d` as another `ComplexShape`, beside MSTS shapes and glTF: opened
in the Shape Viewer, with its hierarchy, materials, liveries and moving
parts available to whatever draws them. Not converted (the decision of
2026-10-24). Reading is TSRE's own and made for speed; MaSzyna's code is only
where the format was learned.

Status: steps 1-4 built 2026-11-09 on `feature/maszyna`, not merged; step 5
(merging parts that never move) left until a measurement asks for it. The
formats are described in the [review](reports/rolling-stock-format-review.md).

`.t3d` is left out (the user, 2026-11-09): obsolete, very slow to load, and
none in the pack. An `.mmd` still names `.t3d`; the name is used without its
extension and the `.e3d` taken. A model that exists only as `.t3d` is
reported and not loaded.

## Design

### One model per file, shared

`E3dFile::read` (new, `src/tsre/maszyna/`, no Qt GUI or renderer) turns a file
into one immutable model:

```cpp
struct E3dModel {
    struct Part {
        int parent;                 // always lower than this part's index
        int firstChild, nextSibling;
        int name;                   // into names, -1 none
        Kind kind;                  // Mesh, Pivot, Spot, Other
        float rest[16];             // relative to the parent, column major
        float world[16];            // at rest, through the parents
        unsigned firstIndex, indexCount; int baseVertex;
        unsigned firstVertex, vertexCount;
        int material;               // into materialNames; 0 colour; -1..-4 slot
        unsigned char passes;       // opaque, blended, blended by slot
        float rangeMin, rangeMax;   // metres
        bool startsHidden;          // "_on", "Light_On"
        ...                         // colours, light threshold, spot data
    };
    std::vector<Part> parts;        // parents first
    std::vector<float> vertices;    // RenderItem::PBR layout
    QByteArray indices;             // uint16 or uint32
    QStringList names, materialNames;
    QHash<QString, int> byName;     // lower case, first in MaSzyna's search order
    float bound[6], radius;
    std::vector<float> levelLimits; // sorted distance limits, metres
};
```

A `weak_ptr` cache by path and modification time shares one model, and one
GPU mesh, between everything using it, as `SimisDocument` shares its trees.
A livery is not a shape: `ShapeLib` gives one `E3dShape` per file and the
livery is in each car's state (below), so the cache only serves a file opened
under another season or texture path. `reload()` goes past the cache.

### Reading

The file is read once into memory, and nothing allocates per vertex or per
submodel beyond the tables above:

1. One pass over the chunk headers, checking every size against the file.
2. `SUB0`: fixed records read in place; the tree is checked (indices in range,
   no cycles) and reordered so parents come first, which makes every later
   matrix update one forward pass.
3. `VNT2` to the PBR layout in one loop over the whole chunk (12 floats to
   19: position, normal, uv, alpha 1, tangent, uv2 0, colour 1). `VNT0` has
   no tangents: they are computed here for all 14 such files, since a livery
   may bring a normal map after the one upload.
4. `IDX2` and `IDX4` are kept as they are; `IDX1` is widened to 16 bits. A
   file with no index chunk draws vertex ranges: a record's index count means
   nothing there (`st44_v1/engine_14d40` has such counts).
5. `TRA0` and `TEX0`, `NAM0`: copied once; names decoded from cp1250.

**One vertex buffer and one index buffer for the whole model.** A part's
record gives a range of them (`firstIndex`, `indexCount`, `baseVertex`),
exactly as the file stores it, so a part costs no copying and the renderer
gets one upload.

The `RenderItem::PBR` layout takes 76 bytes a vertex against the file's 48.
That is accepted for now (ET22's model: 9.4 MB, shared by every livery),
since a smaller layout means work in both renderer backends. To revisit if
memory shows it.

Problems in a file (a size past the end, an index out of range) stop that
model with a message, never a crash: the corpus suite below runs every file
in the pack.

### Parts and pose

Each submodel with a name, geometry or children is a part. The shape
implements the part API that `SFileComplex` has:

- `partCount`, `partName`, `partParent`, `partRest`, `partMatrix`.
- `partLastFrame` is -1 and `animationFrames` 0: there are no key frames.
  `setPartFrame` does nothing, and `partAtFrame` gives the rest pose.
- `setPartTransform(state, part, local)`: the local matrix given replaces the
  rest for that state, as it does for the MSTS backends. A caller composes
  `rest × motion`, the order MaSzyna uses.
- A state away from rest holds its parts' local and world matrices. Its
  world matrices are one forward pass over `parts`, and only when something
  changed; a state at rest holds none. A posed state's packets are copies of
  the shared ones only for the parts it moves.
- `matrixByName` and name lookups use `byName`: built once, in MaSzyna's
  order (self, next sibling, then children), so repeated names resolve the
  same way.
- Visibility: `enableSubObjByName(state, name, on)`, per state, starting from
  `startsHidden`. A hidden part hides its children, as a part out of range
  does. `setEnabledSubObjs` is the MSTS mask and is not used.

### Levels

`levelLimits` is the sorted set of all ranges' ends. Level *n* covers one
interval between limits, so the levels are exactly the distances where
something changes (ET22 has eight), and a part is in a level when it and all
its ancestors are in range there.

- `distanceLevelCount`, `distanceLevelDistance`: the limits. `ShapeLod` adds
  the shape's radius when choosing, MaSzyna does not, so the radius is taken
  off the limit given.
- `setCurrentDistanceLevel` per state, as for other shapes. LOD bias and
  forced levels work unchanged.
- Each level's packets are built on first use and kept, as `GltfShape` does.
- Past the largest limit MaSzyna draws nothing. TSRE keeps drawing the last
  level on, like every other shape (`ShapeLod::Extension::Default`); the last
  level is the last non-empty one.

### Drawing

Per level, a packet for each mesh part and pass: the shared mesh, the part's
index range, its material, and its matrix (`msMatrix`). A part in both
passes makes two packets. Unposed states share their packets, as glTF's do,
so repeated objects can be instanced; states with different liveries share
all but the packets of parts that take a skin.

Face winding needs no change. `mirrored` is set where a part's world matrix
turns it inside out (385 matrices in pkp), as for glTF nodes.

Draw calls: 87 packets for ET22 close up, and p90 151 across the pack. A
long train of such vehicles is thousands of packets. The fix would be to
merge parts that never move (same material and pass and range) at load, but
which parts never move is only known from the `.mmd`. It is left as the
last, optional step, done if a measurement says so.

### Materials and liveries

`.e3d` takes the route S files take to PBR (task shapes 13), as the user
expected. `MaszynaMaterial` (new, `src/tsre/maszyna/`) only reads `.mat` and
finds the textures; each file is parsed once. Season and weather blocks pick
by `Game::season`; a `[ a b c ]` set takes its first value, so a model looks
the same every load. A packet is then filled by the same
`MstsMaterials::fill`, as a `PbrTexDiff` or `BlendAPbrTexDiff` primitive, and
`MstsMaterials::tangents` serves the 14 files without tangents.

| MaSzyna | `MstsMaterials` |
|---|---|
| `texture1`, `texture_diffuse` | The packet's texture, base colour |
| `texture_normalmap`, or `texture2` with a `normalmap` shader | `normalTexture` |
| `texture2` with no shader (reflectivity in its alpha) | Ignored at first; a capture decides |
| `param_glossiness` | `Factors::roughness` |
| Nothing given | `Factors`' defaults: a dielectric of roughness 0.5 |
| Colour (no texture, material 0) | `Factors::tint` |
| Opaque pass | `Shader::Pbr`, alpha test if the texture has alpha |
| `.mat` `opacity` | `pbr.alphaCutoff`, set after `fill` |
| Blended pass | `Shader::PbrBlended`; glass is `darkGlass` (below) |
| A baked shadow (`cien`, `cie`, `shadow`) | Not drawn: in no level (below, "Fake shadow planes") |
| `SelfIllum` 2.0, or at or above 1 | `emissive`, its base texture as the emissive map |
| The same in a lit section (below) | None while the state's section light is 0, its start; lit: `emissive` = the light, base texture as the emissive map |
| `SelfIllum` -1 | None |
| `texture_specgloss`, parallax, reflection maps | Not at first |
| Texture `:s`, `:t` traits | Clamp in that direction |

Every part goes this way, on the one vertex buffer. S files keep their plain
materials on `VNTA` with a second buffer for PBR parts; that split is not
needed here, since the file already brings tangents, and the plain route's
alpha test is fixed at 0.51 in the shader while a `.mat` gives its own (ET22's
liveries 0.92). The PBR programme already draws glTF shapes.

TSRE-only values need no `.sd`: a `.mat` takes extra keys that MaSzyna
ignores (`tsre_metalness: 0.2`, a `tsre_orm:` texture), if a livery ever wants
them.

A livery is in the shape's state (the user, 2026-11-09), where texture
replacement already goes (`setTextureOverride`, scripting task 02), so one
`E3dShape` draws every livery of its file. `setTextureOverride` itself does
not fit: it shows one image with a renderer's texture object and drops its
night texture, while a livery is up to four `.mat`s with their normal maps,
gloss and alpha cutoff. `ComplexShape` gets a generic call beside it, which
the ENG and Open Rails' custom definitions can use later too:

```cpp
// A state's repaint: the textures its shape can swap, drawn from the set
// named (E3dShape: a skin name or a|b|c); empty draws the shape's own. Kept
// until changed or the state is released.
virtual void setRepaint(unsigned int stateId, const QString &repaint);
```

The default does nothing, so the other backends are untouched until then.
It is set after load: the geometry, part tree and levels are the same for
every livery, so `E3dShape` has nothing to learn from it while loading. A
backend that does can take a `ShapeLoadOption` as well. For `E3dShape`:

- Slots -1 to -4 take `<skin>,1`..`,4`, or `<skin>` for slot 1 if those are
  absent, as `material_data::assign` does. A state without a repaint draws
  those parts in plain grey.
- A repaint is made once per shape, on its first use: its `.mat`s read (a few
  short files; 912 bytes the largest in the pack), its textures registered,
  and packets made for the parts that take a skin. Every state naming it
  shares them, so cars of one livery still instance, unlike a display's
  override, which copies packets per state.
- A part flagged by a skin slot draws only when a texture of the slots its
  flags name has an alpha channel in its file (`textures_alpha`,
  `material_data::assign`: DXT1 none, DXT3 and DXT5 always), read from the
  file's header. Its pixels only say whether a blended packet is needed; that
  waits until the texture is read.
- Such a part draws in the blended pass only (2026-11-11). MaSzyna's opaque
  pass inverts the slots' alpha flags (`opengl33renderer.cpp`, `Render`:
  `alpha ^= 0x0F0F000F; // odwrócenie flag tekstur, aby wyłapać
  nieprzezroczyste`), so a slot sends its parts to one pass, never both. Its
  translucent pass takes the `.mat` opacity negated (`Bind_Material`): only
  what is below it is kept (`RenderItem::Pbr::alphaKeepBelow`); without an
  opacity every pixel. A slot part is set by `Opacity < 0.999` in the model
  (`TSubModel::Load`: `iFlags |= Opacity < 0.999 ? 1 : 0x10`).
  - TSRE drew it in both passes, the blended one uncut. ET22's and the EP09's
    low-poly interiors hold copies of the body in the livery (`szyby`, 38 m²;
    `Object001`, `Object009`, `Object010`, 16 m²) to show their windows'
    glass, and those copies fought the body: the opaque copy lit by its own
    normals (whole triangles flipping), the blended one as glass (white
    specks), changing as the train moved (the user, 2026-11-11: shimmer at
    the EP09's rear windows, "sometimes looks like second face and z
    fighting").
  - Not changed: with a livery without alpha MaSzyna draws a slot's parts
    in its opaque pass (the same flip); TSRE draws none, as before (the
    user, 2026-11-11: kept; drawn opaque, today's copies would lie on the
    body again). Measured on the pack first (below).
- Every blended packet keeps only what is below its `.mat` opacity
  (2026-11-11, the user's choice): MaSzyna's translucent pass takes it
  negated for every part, not only a slot's. A part in both passes (`0x30`,
  bodywork and windows from one texture) draws each pixel once; a
  blended-only part's solid pixels, which MaSzyna never shows, no longer
  draw as glass, perhaps over another part. On this machine only three
  liveries set an opacity (ET22's two, the EP09's, 0.92), so captures were
  unchanged (CMK activity 2: the same images to 1 level).
- Changing a state's repaint only points it at another set.

#### To measure on the whole pack (a remote agent)

The pack (OR_PSK_NEW's MaSzyna links, about 70 GB extracted) does not fit
this machine (the user, 2026-11-11). On a machine with it, `--game-root
<pack>`:

1. Slot parts with liveries without alpha. For every vehicle (`.mmd`: its
   models, low-poly interior, cabs) and every livery whose slot textures
   have no alpha channel (DXT1): list the parts flagged by those slots
   (`0x01`-`0x08`), which TSRE draws not at all and MaSzyna opaque. For
   each, whether an opaque part of the same vehicle's models covers it: the
   same triangles within 3 mm, facing the same way, overlapping (a
   triangle's centroid inside the other's). Report how many are covered
   (copies, as ET22's `szyby`: right to skip) and list those that are not
   (pieces missing in TSRE). Decides whether to draw the uncovered ones.

   Pack results (2026-12-01), on the machine with the pack (as item 4):
   1,457 types; 4,183 liveries (the sceneries' `dynamic` entries,
   `textures.txt`, `<skin>,N` files by their type's name), slots as
   `repaintMaterials`, alpha as `fileHasAlphaChannel`. A part is checked
   against what MaSzyna draws with it: main model, attachments and low-poly
   interior; a cab's parts also against that cab. The overlap test as
   below (it gives ET22's `pudlo`/`szyby` 38.0 m², `rynny` 2.4 m², the
   EP09's three parts again). 1,008 types have slot-only parts (slot bits,
   no `0x10` or `0x20`): 3,505 parts, 999 of them copies over an opaque
   part (95 % or more covered; 7,693 m²). 1,153 liveries have a slot
   without alpha, yet under them only 17 parts go undrawn (28 types,
   69 m²), and no opaque part covers any of them:
   - F140MS (`e186_v2`: `f140ms.e3d`, `f140ms_2.e3d`): `bogies_lod2`,
     19.7 m² each, its bogies from 300 to 1,000 m, in the 5 liveries with
     a DXT1 slot 1 (`e186-134`, `186-942`, `186-943`, `186-945`). The one
     real case: MaSzyna draws them opaque, TSRE leaves the car without
     bogies there.
   - ST44 `628_178`, `m62-1292`: `glass`, `pglass`. Their `,1.mat` has
     every line commented out: no texture, the body untextured in MaSzyna
     too (broken liveries).
   - ČD 754's interior (`754_int.e3d`): `szyba`, `szyba001` on slot 3,
     which 9 of its 10 liveries lack. MaSzyna draws them with the empty
     slot's material (untextured); TSRE nothing.
   - EN57 (`en57_v1`, `en57-2000_v1`): 9 `wyswietlacz_wl` on slot 4,
     MaSzyna's destination sign (the first part with material -4,
     `find_replacable4`), its texture made at run time, no livery has one:
     task 08's destination signs.
   So no copy would lie on a body again if these were drawn opaque; it
   would bring back the F140MS's far bogies. 39 types with slot-only parts
   have no livery found.
2. Blended parts with an opacity. Count parts in a blended pass (`0x20` or
   `0x30`, or no flags with a blended material) whose own `.mat` sets an
   opacity in (0, 1], and of those how many textures have pixels at or above
   it (pixels TSRE no longer draws, as MaSzyna). Capture a few of those
   vehicles to look for missing pieces.

   Pack results (2026-12-01): parts with their own `.mat` opacity in a
   blended pass: 8, all one load's `windows` (the military Star 200,
   `ladunki/star200military.mat`, 0.5, DXT5): 1.35 of their 4.33 m² at or
   above it, all of it covered by an opaque part. The opacities are in
   liveries: 754 livery slots (733 liveries, 278 types; 0.92 528 times,
   then 0.9, 0.94, 0.61), 749 with alpha, so their slot parts draw blended
   only. Those parts (material -slot, no `0x10`), over all liveries:
   40,728 m², 19,816 m² of it at or above the opacity (four samples a
   triangle, V as written), and all but 411 m² of that covered by an
   opaque part (copies such as `szyby`). 36 parts lose 0.05 m² or more
   uncovered: the 4E's `cien` in a livery slot (46 m²; item 4's rule takes
   it anyway), the 303E low-poly interiors' `windows` (22 of 30 m² in every
   livery), EN57 `toiletwindow` (1.6 and 0.5 m²) and smaller panes (the
   EP09's `Object001`, `Object010`, about 0.5 m²; EN57 `szyba1` to `4`,
   `szyba_wysw_czolo`). Captures with main at 8f908d72 (Shape Viewer): the
   303E (EU07-336, front and three-quarter) has no hole, its windows dark
   panes, the dropped part lying behind opaque panels that are not in its
   plane; the EN57 6bb_840's side shows one window as a plain dark pane,
   perhaps the toilet window. The F140MS at its far level could not be
   told apart under both liveries at that size.
3. Duplicated opaque parts within one model and distance level (ET22's
   `201e.e3d`: `rynny` twice, 2 m², fighting along the roof's edge; left
   as content, the user, 2026-11-11): how many models have them, and the
   area. Decides whether a load-time filter is worth it.

   Pack results (2026-12-01): every `.e3d` alone; pairs of different
   opaque parts (`0x10`, not hidden at the start), their ranges
   overlapping, whose triangles lie on each other as above. Left out:
   parts that move or are placed at run time (self or a parent named as
   MaSzyna moves it, or with an animation type: 7,548 pairs, such as the
   `parts/` bogie models' `bogie1` and `bogie2` in one place) and other
   seasons' variants. `dynamic/` (6,197 files): copies (each part 90 % or
   more on the other) 1,436 pairs in 553 models, 1,680 m², but 427 of
   those models have less than 0.1 m², and 15 have 10 m² or more
   (1,428 m²):
   `134ac_lod2` twice (385 m², in `134ac.e3d` and its
   `components/134ac_pudlo.e3d`), `korytarz00` and `korytarz01` on one
   geometry in `yb_v1`'s interiors (144 m², two lit sections), the
   Impuls's `kabina_2_malopolska` (57 m²), the 22WE's roof covers
   (`22we-d-006`, 53 m²), the 303E-TV's `detale` and `elementy_dach`
   (50 m²), SM41's `fdgdfg` and lamps (31 m² in 3 models), and passengers
   (`passengers05`/`passengers09`, alternatives by load, not drawn
   together). 53 models have 1 to 10 m², 58 0.1 to 1 m². One part lying on
   another (a decal) in 902 models (877 m²) and partial overlaps in 2,587
   (5,062 m²): a filter of copies leaves those. `models/` (3,335 files):
   copies in 96 models (1,382 m²). A filter of copies would mend about 70
   vehicle models (1 m² or more); it must keep alternatives (passengers by
   load, lit sections), so it needs MaSzyna's names, not only geometry.

4. Fake shadow planes (`cien`; the user, 2026-12-01; see "Fake shadow
   planes" below). Run `scripts/maszyna_shadow_planes.py <pack> --csv
   parts.csv` over the pack's whole trainset (every `.e3d`: models,
   low-poly interiors, cabs, components) and report:
   - every part whose lower-cased name is exactly `cien` (also `cień` in
     CP-1250, and `cien` with digits or spaces, `cien1`, `cien `): how many,
     their flags and materials, and any that are not a flat (at most 5 cm
     thick), upward (mean normal y at least 0.9) mesh at rail level (top
     below 0.6 m) or a zero-size placeholder (the Impuls components'), with
     its file;
   - any `cien` part with children (hiding it would hide them) or under a
     moving part (a bogie's, a door's);
   - shadow planes under another name: the script's `plane` sign without
     `name`, but with no vertex limit (the E6ACT's has 22 vertices): flat,
     upward, at rail level, at least 2 m^2; and any part not named `cien`
     whose own texture's name holds `cien` or `shadow`;
   - the names that hold `cien` but are not it (`pierscien_lamp01`, a
     lamp's ring), so the rule stays the exact name;
   - models only in text form (`.t3d` without `.e3d`): how many, and their
     `cien` submodels by name if the text is easy to read.
   - If MaSzyna's source is at hand (eu07): does it treat `cien` specially
     (hidden with shadow maps on, a material of its own)?
   The rule wanted: hide by name, no false positive in the pack. Decides
   the rule in `E3dShape` (below).

   Pack results (2026-12-01), on a machine with the whole pack (its
   `/work/b/ORTS/maszyna`, the folder OR_PSK_NEW's links point at):
   `dynamic/`, 6,197 `.e3d` (253,643 mesh parts), and `models/`, 3,335
   (18,135), since `E3dShape` loads route models too. The script's
   `parts_of` ran in 8 processes: no file unread, all 292,345 records
   reached.
   1. Name variants: `cien` 1,263 and `Cien` 24 in `dynamic/`, `cien` 23
      in `models/`, at most one a file; no `cień`, none with spaces. Other
      shadows' names: `shadow` 22, `cie` 9 (408W, 412W), `cien-s` 3 (TEM2),
      `cien001` 1. Materials of the 1,310 `cien`: `tabor/cien` 925, the
      vehicle's own `cien*` 204, the livery's slot 1 174 (flags `0x…201`,
      `0x…281`, no 0x20: the 14xa coach's shine, on 174 models), the
      livery's texture 3 (ČD 754), a load's texture 4; all but the slot
      ones have 0x20. Names holding `cien` but not it:
      `napiecienast_on`/`_off` 332 (a cab's voltage lamp),
      `pierscien_lamp*` 18, `lampa_scienna_*` 2, so the exact name; the
      prefix `cien` would add only `cien-s` and `cien001`.
   2. False positives: none. 1,254 are rail-level planes (top -0.08 to
      0.05 m, normal y 1.00, 4 to 25 vertices), 23 zero-size (Impuls 21,
      EN57KM 2). The other 33 are shadows too: a load's on a flat wagon's
      deck (y 1.24 to 1.34: Rosomak, Humvee, Leopard, T-54, Star 200, tank
      containers, steel beams; `rs_v2`, `res_v1`, `smms_v1`, `slmmps_v1`,
      `sgs_v2`, `426za_v1/loads`), sheets between stacked rails
      (`szyny.e3d`: 1.24, 1.49 and 1.73 m), and a station building's
      (`koscierzyna_budynekstacyjny_magazyn`, 7 cm out of flat).
   3. Children or moving parents: in `rs_v2/rosomak.e3d` and
      `res_v1/rosomak.e3d` `cien` is record 0, the root, holding the
      model's matrix, with the whole load under it (`rosomak`, two LODs,
      `pasy`, `kliny`): the rule must leave out the part's own triangles
      only, keeping its matrix and children. No `cien` under a moving part
      (`bogie1/2`, `boogie01/02`, the `.mmd` prefixes: wheels, pantographs,
      doors, steps, mirrors, wipers, pendulums; or any animation type);
      only two `shadow`s (`622za_rails`, `622za_slabs`) hang under load
      nodes typed `at_Undefined`.
   4. Shadows under other names: in `dynamic/` 50 planes known only by
      their texture (EN57's `Plane109`/`Plane110`, `cien6ba`/`cien6bs`, 32;
      `plane01` 18: ET21, SP45, SP42 and SU42, SM03, five road cars), the
      9 `cie`, and one plane that is no shadow (`sr61_v2/lamp.e3d`'s root
      `banan`, a colour, 1,328 m^2). The one other user of a shadow
      texture is no shadow: EM120's `line09`, a cable 3.5 m up textured
      `cien`, so no rule by texture. `models/`: 95 planes not so named,
      nearly all roads, platforms, ground, bridge decks and lamps' light
      pools, so no rule by shape; its other shadows go by texture only
      (`linia61/cien` 2, `barak_sam_cien`, `wiatacien` 2). The exact name
      misses 35 named shadows and 55 by texture.
   5. `.t3d`-only models: none; no `.t3d` in the whole install.
   6. MaSzyna's own treatment (eu07 at 2225dee1, `model/Model3d.cpp`:
      `TSubModel::Load` for `.t3d`, `BinInit` for `.e3d`): a submodel
      named exactly `cien`, case-sensitive, has its specular zeroed
      ("crude workaround to kill specular on shadow geometry of legacy
      models") and is otherwise drawn as any part; `betterRenderer`
      neither reads that specular nor names `cien`. MaSzyna fought the
      same shine; `Cien` keeps its specular there.

   The rule holds: leave out the triangles of parts named `cien`, any case
   (1,310 in the pack), never their subtree. `shadow`, `cie` and the
   prefix `cien` (35 more) were shadows every time too, if wanted.

   Taken (the user, 2026-12-01: "our idea is accepted"), with those 35:
   see "Fake shadow planes" below.

The check used for ET22 and the EP09 (a temporary dump, not committed):
`E3dFile::read`, each model's level-0 parts, their triangles in model space
through `Part::world`, bucketed by plane (normal to 0.05, distance to 3 mm,
the neighbouring distance buckets too), pairs with normals within 0.999 and
planes within 3 mm overlapping as above, summed by part pair. ET22 with its
`lowpoly.e3d`: `pudlo`/`szyby` 38 m², `rynny`/`rynny` 2 m²; the EP09 with
`lowpoly]old.e3d`: `main` against `Object009`, `Object010`, `Object001`.

Lookups follow MaSzyna's order (vehicle's folder, pack root, `textures/`),
with its folders mapped by `MaszynaPaths`: a name in `dynamic/` is under
`[[Trainset]]`, shared textures under `[[Textures]]`, with or without
`textures/` written in the name
([task 02](02-vehicles-as-eng.md#files-outside-the-vehicles-folder)). For a
bare file in the viewer, the vehicle's folder is the nearest parent holding
an `.mmd`, at most two levels up, else the file's own. A texture found nowhere
draws in the missing-texture colour, reported once.

Names are lower-cased before opening, since that is how the format is
defined; this is a spelling rule, not a search, so no folder is listed for
it. Files whose real names have capitals are reported as content problems.

#### Dark glass (the user, 2026-12-01)

MaSzyna draws no reflections, and its liveries paint windows as dark glass:
the Impuls's skin (slot 1, `parallax_specgloss`) holds a dark grey (19 of
255) at alpha 0.8 in its windows (the `szyby` parts, by slot), its
specgloss map glossy there (R 201, G 230, B 0). TSRE's glass
(`RenderItem::Pbr::glass`, MSTS's) lets alpha cover the diffuse light only
and adds the reflection whole, so from outside the windows were a sheet of
reflected sky and grass over a fifth of the interior (MaSzyna's old
renderer: dark windows, the interior seen). MaSzyna's blended glass is now
`darkGlass`: its reflection, and its share in the glass's coverage, times
1 - alpha, as much as what lies behind (`PbrShading.glsl`, bit 65536 with
glass's 16384); the sun's highlights as before. In the shader, not the
material: windows and bodywork are one material (the slot's skin), told
apart only by each texel's alpha. The user: "now windows look great.
Reflection fits the rest very well now."

The low-poly interior's glass behind the car's own (the same day): the
Impuls from the front showed its cab door (`kabina_drzwi`, blended, in
`int_36wea-a_zachpom`) drawn over the windscreen, a dark pane without the
windscreen's reflection. Blended packets are sorted back to front by their
pivots, and the body's `szyby` (every window of the car, one packet) and
the interior's parts pivot about the car's middle: which came last was
chance. The interior lies inside the shell, so from outside its glass is
always behind the car's: `VehicleDefinition::FreightAnim::interior` marks
the `lowpolyinterior:` model, and `Eng` pushes it with
`RenderQueue::setBlendedBehind` at the car's length while the viewer is not
inside the car (its cab, walking in it). Every part's pivot lies within half
a length of the middle, so a length always sorts it behind.

#### Fake shadow planes (the user, 2026-12-01)

MaSzyna cars carry a baked shadow: a part `cien` ("shadow"), one flat quad
under the body at rail level, black with alpha. TSRE draws real shadows (the
sun's maps, the lamps', the sky enclosure), so it doubles them, and on bbb's
activity 1 (`et22-mmd-os1`: the 14xa coaches, `174a.e3d`) it shone: a light
sheet on the ballast under each coach, where the shade is darkest.

Why it shines: the coach's `cien` has no texture of its own; its flags
(`0x10000201`) put it in skin slot 1, the livery (`b10nouz_2078793-0,1.mat`:
`texture1` and `texture2`, no shader, opacity 0.94). Two textures without a
shader are MaSzyna's reflective family here (`MaszynaMaterial::family`):
reflection 1, roughness 0.15, the bodywork polished. The shadow's texels are
black, alpha 86 to 167, so it is a polished black half-transparent sheet,
seen at a grazing angle: the sky's Fresnel reflection, which nothing under
the train occludes (screen-space AO is the only specular occlusion, off in
the user's profile, and the sky enclosure leaves animated objects out).
Checked: with the environment map off still shining (the physical sky
reflected instead); with the environment reflection zeroed on blended
non-glass packets (a temporary shader), gone. The Impuls's `cien` has its
own texture (`tabor/cien`, one texture: no reflection).

On this machine (318 `.e3d` files, `scripts/maszyna_shadow_planes.py`): 87
parts named exactly `cien`, all of them shadow planes (85 with their own
texture: `tabor/cien` 82, `cien`, `cien104e`, `cien6d`; 2 in a livery slot:
the 14xa coach, `0x10000201`, and one `0x8201`) or zero-size placeholders
(21 in the Impuls's `components/pudlo_*`); no texture named so is used by
another part; no flat upward plane at rail level of 2 m^2 or more under
another name. None has children, none hangs under a moving part (their
parents: the model's root or frame, `banan` 81 times, `main`, `ostoja`).
Names holding `cien` but not it: `pierscien_lamp01` and five like it (a
lamp's ring), so the rule is the exact name, case-insensitive.

Done (2026-12-01, the pack checked: item 4 above). `E3dFile` marks a mesh
part a baked shadow (`Part::fakeShadow`) by its name, in any case: `cien`
alone or with a digit or a dash after it (`cien001`, `cien-s`), `cie`,
`shadow`; never a word holding it (`pierscien_lamp01`, `napiecienast_on`,
`cienki`). `computeLevels` puts it in no level, so nothing draws it: no
packet, no shadow caster, not in `cpuTriangleParts`. Its matrix and children
stay: the Rosomak's load hangs under its `cien` (`rs_v2`, `res_v1`). Its
bounds still count in the model's. The blended `cien`'s exception from
glass in `E3dShape::addPacket` went with it. Not by texture (EM120's
`line09`, a cable, is textured `cien`) nor by shape (roads, platforms and
bridge decks in `models/`): the 50 planes known only by their texture
(EN57's `Plane109`/`Plane110`, the `plane01`s) are still drawn. bbb activity
1, the user's view: the sheet under the 14xa coaches is gone, the ballast in
the coach's real shadow. e3d-file: a load under its shadow, the pack's
shadow names, and words holding `cien` (75 checks).

Left, the gap it showed: anything glossy under a train reflects open sky.
To occlude the environment light under cars (their boxes as covers in the
sky enclosure's `under` term, a car's footprint in the shader, or the sun's
shadow map at high sun: it shows where the sun is hidden, not the sky, so
only a stand-in) is a renderer task of its own; a moving train is not in
the sky enclosure.

#### Lit sections (the user, 2026-11-10)

A vehicle's low-poly interior marks its cabs as always lit (ET22's
`lowpoly.e3d`: `cab0`, `cab1`, `cab2` and the drivers under them at
`SelfIllum` 2.0), and TSRE drew them so: the interior through the windows
glowed like a lamp, day and night. MaSzyna takes that value only as a start.
`TDynamicObject::init_sections` registers the interior's sections, and every
frame sets the glow of each section and everything under it to the section's
light level (`SetLightLevel`, the alpha of `f4Emision`). That level starts at
0; a cab's rises with its cab light switch, corridors and compartments with
the carriage lights (0.75; a compartment 0.10 a quarter of the time), and
while lit the section is tinted by the vehicle's `InteriorLight` colour. With
the lights off a section is shaded like any part.

`E3dFile` finds the sections as `init_sections` names them: `cab0` to `cab2`,
then the chains `corridor`, `korytarz`, `compartment`, `przedzial` and
`external_load`, each counted from 0 or 1, below 10 also with two digits
(`przedzial01`), up to the chain's first gap. A part under a section is in
it. MaSzyna looks for them only in the low-poly interior (and
`external_load` in the main model); TSRE looks in every model, since the pack
uses those names only in interiors and loads (2,550 always-lit parts are in
or under a section; the one other model with such a name, a road van's
`cab1`, is never lit).

The light is in the shape's state, beside the repaint:

```cpp
// A state's light in a class of its shape's parts (a group lit as one,
// which a shape provider defines; E3dShape: MaSzyna's lit sections): 0, the
// start, leaves the class unlit; up to 1 its glow. Kept until changed or
// the state is released; shapes without classes ignore it.
virtual void setClassLight(unsigned int stateId, const QString &partClass, float level);
```

(Named `setSectionLight` at first; the user, 2026-11-10, task 04: "section"
is MaSzyna's word, "class" one any shape provider can use to group its
parts.)

The default does nothing, so S files and glTF are untouched. In `E3dShape`
the shared packets draw every section unlit; a state with a section lit
draws copies of that section's packets with `emissive` at the light (the
pool posed parts already use), so other states keep sharing. Lights are kept
by name, so one set before the model has loaded, or across a reload, holds.

Nothing raises a light yet: the cab light switch belongs with cabs and their
controls, the carriage lights with the physics task (MaSzyna switches them
with the mover's compartment lights device, and keeps them off in a vehicle
nobody drives). Left with them: the `InteriorLight` tint while lit.

The glow's route (the user, 2026-11-10): `.e3d` takes S files' PBR route
for its materials (`MstsMaterials::fill`) but glTF's for its glow
(`pbr.emissive`, the base texture as the emissive map), which shows the
texture as painted at any exposure: a lit section or lamp is as bright at
noon as at night. S files' night textures follow the exposure instead (task
renderer 35). Two renderer issues, noted in their tasks:

- S files' PBR parts lose their night texture (task renderer 35, "PBR parts
  lose their night texture"): to be PBR emission, following the exposure
  as night textures do.
- PBR emissive undoes the exposure (task renderer 29, "Later"): to follow
  it as night textures do, with strengths for lamps seen by day.

Both end in one rule for PBR emission; `.e3d` keeps its emissive glow
(the section's light as its strength) and follows the exposure with it.

Either way MaSzyna's thresholds map as:

| `SelfIllum` | Then |
|---|---|
| Between 0 and 1 (dusk; 7,694 parts at 0.35) | Lit with the lamps' rule, as a night texture, approximately at MaSzyna's threshold |
| 1 or more (lamps `_on`, shown by state) | Always on, at a lamp's strength so it reads as on by day |
| In a lit section | As its threshold says, scaled by the section's light; 0 off |

Until then they stay as they are.

Two smaller differences found on the way, not changed:

- Thresholds between 0 and 1 (7,694 parts at 0.35) light a part when the
  scene is darker than that in MaSzyna; TSRE draws them unlit always. This
  wants TSRE's sun as the scene's light.
- An always-lit colour part glows white in TSRE; MaSzyna's glow is the
  part's colour (ET22's lamps: warm white, 1.0/0.8/0.58).

### Threading

As `GltfShape`: `detachedCopy()`, `loadDetached()` on a worker reads the model
(or takes it from the cache) and the materials and lists the textures needed;
`adopt()` registers the textures on the main thread and builds the packets.
The mesh is created once for the shared model and released with its last
user on the main thread. A repaint is made later, on the main thread, on
first use (above).

### `ComplexShape` in full

| Method | Here |
|---|---|
| `getPathId`, `getTexPath`, `isLoaded`, `hasLoadFailed`, `getSize`, `getBound`, `getBoxPoints` | As for glTF |
| `load`, `reload`, `setLoadOptions`, `detachedCopy`, `loadDetached`, `adopt` | Above |
| `newState`, `releaseState`, `setAnimated`, `updateSim` | State holds pose, visibility, level, repaint, section lights; no time-based animation |
| Distance level methods | Above |
| Part and pose methods | Above |
| `enableSubObjByName`, `enableSubObjByNameQueue` | Above |
| `pushRenderItem` (both) | Above |
| `invalidateRenderState` | Rebuild packets |
| `enablePart`, `disablePart` | By part, for the viewer |
| `drawnPrimitiveCount`, `drawnPrimitiveMaterial`, `pushPrimitiveHighlight` | A packet is a primitive |
| `fillShapeTextureInfo`, `fillShapeHierarchyInfo`, `fillContentHierarchyInfo`, `imageNames` | For the viewer windows |
| `getFloorBorderLinePoints`, `isSnapable`, `addSnapablePoints`, `displays`, `emitters`, `lights` | Default (none) in this task |
| `setRepaint` (new) | Above |
| `setClassLight` (new; `setSectionLight` at first) | Above, lit sections |
| `setTextureOverride` | With displays, not in this task |

`ShapeLib::addShape` picks the class by extension. `.e3d` goes to `E3dShape`,
and the Shape Viewer's two extension lists (`ShapeViewerWindow.cpp:599`,
`ShapeViewerNavigatorWidget.cpp:125`) take it.

## Not in this task

- Lights (the spot submodels), emitters, displays: the data is there; they
  belong with the tasks that switch them.
- Time-driven built-in animations (`seconds`, `wind`...): none on pkp's
  rolling stock.
- Text and star submodels: none in pkp.
- Models from `models/` and `scenery/` placed on a route.

## Steps

Each step ends with `build all`, `ctest` and the app suites.

1. **Reader.** `E3dFile` + suite `e3d-file` (small files built in the test:
   each chunk type, bad sizes, cycles) + `e3d-corpus --game-root <pack>`
   (every `.e3d` read: no failures, totals of the review reproduced, time in
   Release).
2. **Drawn.** `E3dShape` with parts' rest poses, levels, no materials
   (lit grey); viewer opens `.e3d`; capture of ET22 close up and at 300 m.
3. **Materials.** `MaszynaMaterial` through `MstsMaterials::fill`, repaints
   in the state, passes, alpha, normal maps; capture with two liveries of one
   model side by side; suite: states of one livery share packets. The
   `:traits`, the V direction of textures and the `texture2` question are
   settled here on the captures.
4. **Parts.** Pose and visibility, name lookup, the viewer's hierarchy
   window; suite: a posed part moves its children, states do not disturb
   each other, a hidden part hides its children.
5. **Optional, if measured to matter:** merge parts that never move.

## Results (2026-11-09, Release)

- `e3d-corpus` over the whole pack: 6,197 files, 18.6 GB, 52.6 s with their
  file reads, conversion to the PBR layout, bounds and levels (352 MB/s). No
  failures; `dynamic/pkp` matches the review exactly: 5,698 files, 243,857
  meshes, 11,262 pivots, 5,643 spot lights, VNT0 14, VNT2 5,684, IDX1/2/4
  380/4,461/843. At most 20 levels and 744 parts in a model.
- Suites: `e3d-file`, `e3d-shape`. Shape Viewer captures of ET22 in two
  liveries, close up and at a far level. The V direction needs no flip.
- Settled on the captures: `texture2` without a shader stays ignored.
- 5,345 parts in 1,321 of the 6,197 models are flagged by a skin slot and no
  other pass; no mesh part in the pack has no pass flag at all.

## Done when

The Shape Viewer opens any `.e3d` in the pack and the cab models, shows its
parts and textures, and ET22 looks right from close up to a kilometre,
with a livery. Loading times in Release in this document.
