# Task 56 - Indexed shape meshes

Status: built on `feature/indexed-shapes` (worktree `../TSRE5vc-indexed-shapes`),
2026-12-09, the user's go ("make this indexed S/gltf shape rendering a
separate task done first. New feature branch from main. When done, we will
test it on Deck"). Not merged. Waiting for the Deck run (below "On the
Deck").

Why: the ground cover research ([terrain ground-cover](../terrain/ground-cover.md))
asked how much of the GPU the shapes already take. TSRE read every shape's
indices and then wrote one vertex per index corner: a vertex shared by six
triangles was stored and shaded six times. Only MaSzyna's e3d shapes and the
terrain drew indexed. This task draws MSTS and glTF shapes from their
indices, to learn what that frees on the Deck before the ground cover
chooses its way.

## What changed

The three loaders keep each source vertex a part uses once and draw the part
by its indices into them. The renderers already drew indexed meshes (both
backends, with a base vertex, from the shared buffers), so nothing changed
there.

- **MSTS, `SFileLegacy`** (the default backend): a sub-object's mesh holds
  each of its vertices once for each alpha its parts give it (the VNTA
  layout writes the material's alpha test into every vertex, so a vertex
  that parts of different alpha share is kept once for each). The parts'
  indices keep their order; a part's `offset` is now its first index. Its
  PBR mesh (task shapes 13) the same, one copy a vertex. Bounds as before:
  over the same points.
- **MSTS, `SFileComplex`** (`TSRE_MSTS_SHAPE_BACKEND=complex`, the shape
  viewer): the same; its index order stays reversed, as its vertices were.
- **glTF, `GltfShape`**: an indexed primitive keeps the source vertices it
  uses, in the order first used (primitives may share one accessor), and
  its indices into them; an index past the accessor's end reads one vertex
  of defaults, as before. Primitives without indices stay as they are.
  Readers that want a triangle list get one: the collision triangles
  (`readTriangles`) and the skinned sources (the crowd's impostor bakes)
  expand from the indices; the emissive lights (`EmissiveEmitters`) read
  the indices.
- 16-bit indices while a mesh has fewer than 65,535 vertices, else 32-bit
  (`Meshes::setIndices`); `Meshes::setIndexedRange` fills a packet's range.

What stays: the CPU copies other code reads (world cells' bake parts,
collisions, walk areas, ShapeTriangles) come from the files, not from these
buffers.

## Measured

(Being filled in.)

## On the Deck (to do)

(Recipe below once the local runs are in.)
