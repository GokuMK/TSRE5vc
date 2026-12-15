# meshoptimizer

The decoders of meshoptimizer's vertex and index codecs, used by TSRE's glTF
loader (`src/tsre/shape/GltfShape.cpp`) for `EXT_meshopt_compression` and
`KHR_meshopt_compression`: each compressed buffer view is decoded once into
its buffer when the file loads (shapes task 23).

- Version: 1.3
- Source: https://github.com/zeux/meshoptimizer, tag `v1.3` (commit
  `9e1f07b159d3cb777f1c67ed31fc11fd117986f4`); the files' git blob ids:
  `meshoptimizer.h` ff69785b, `vertexcodec.cpp` e6ccef02, `indexcodec.cpp`
  8dead634, `vertexfilter.cpp` a8d89d1a, `LICENSE.md` 468827f4
- Licence: MIT (`LICENSE.md`, from the repository)

Unchanged. Only these files of its `src/` are here:

- `meshoptimizer.h`, the public header
- `vertexcodec.cpp` (`meshopt_decodeVertexBuffer`), `indexcodec.cpp`
  (`meshopt_decodeIndexBuffer`, `meshopt_decodeIndexSequence`) and
  `vertexfilter.cpp` (the octahedral, quaternion, exponential and colour
  filters)

Their encoders come along in the same files; TSRE does not call them. Left
out: the rest of `src/` (simplifier, clusterizer and so on), `gltf/`
(gltfpack), `js/`, `tools/` and the build files.

How TSRE builds it (`tsre_meshopt` in `CMakeLists.txt`): as C++, warnings
off. The decoders pick SSE, AVX or NEON paths themselves.

To update: check out the new tag, copy the same five files over these, and
change the version, commit and blob ids above (`git hash-object`).
