# meshoptimizer

Decoding meshopt-compressed glTF geometry (shapes task 23): TSRE's glTF
loader (`src/tsre/shape/GltfShape.cpp`) decodes each buffer view compressed
by `EXT_meshopt_compression` or `KHR_meshopt_compression` once, when the
file loads, with meshoptimizer's vertex and index codecs and its filters.

- Version: 1.3
- Source: https://github.com/zeux/meshoptimizer/archive/refs/tags/v1.3.tar.gz
  (SHA-256 `ca4f47d451201593904b9e3067fa54b65db94bc34ab5173864950862b748a145`)
- Files: from the archive, unchanged:
  - `src/meshoptimizer.h`, the public header;
  - `src/vertexcodec.cpp` (`meshopt_decodeVertexBuffer`),
    `src/indexcodec.cpp` (`meshopt_decodeIndexBuffer`,
    `meshopt_decodeIndexSequence`) and `src/vertexfilter.cpp` (the
    octahedral, quaternion, exponential and colour filters), all directly
    in this folder;
  - `LICENSE.md`.

  Their encoders come along in the same files; TSRE calls them only in its
  tests (`gltf-quantization` builds compressed files). Left out: the rest
  of `src/` (simplifier, clusterizer and the other optimizers), `gltf/`
  (gltfpack), `js/`, `demo/`, `tools/` and the build files.
- Licence: MIT, see `LICENSE.md`

TSRE builds it as the static library `tsre_meshopt` (`CMakeLists.txt`),
warnings off, with `thirdparty/` as a system include root:
`<meshoptimizer/meshoptimizer.h>`. The decoders choose their SSE, AVX or
NEON paths themselves. To update, replace these five files with a new
release's and update this file.
