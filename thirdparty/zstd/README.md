# zstd

Zstandard compression and decompression, used by TSRE's KTX2 textures
(`src/tsre/texture/KtxDocument`): each mip level of a `.ktx2` is one
Zstandard frame (KTX2 supercompression scheme 2). TSRE reads them when it
loads a texture and writes them in the texture converter.

- Version: 1.6.0
- Source: https://github.com/meta/zstd (formerly facebook/zstd), release
  `v1.6.0` (`zstd-1.6.0.tar.gz`, SHA-256
  `2ba599ae2a257976278e7e71e998433a387bfd18aa7b78678229fd5d84f5e9b8`, as
  the release's `.sha256` file gives it)
- Licence: BSD (`LICENSE`, from the release). zstd is dual-licensed BSD or
  GPLv2; TSRE takes it under the BSD licence.

Unchanged. Only part of the release's `lib/` is here, as it is there:

- `zstd.h` and `zstd_errors.h`, the public headers
- `common/`, `compress/` and `decompress/`

Left out: `dictBuilder/`, `legacy/` (old frame formats), `deprecated/`,
`dll/`, the build files, and everything outside `lib/`.

How TSRE builds it (`tsre_zstd` in `CMakeLists.txt`): as C, warnings off,
with `ZSTD_DISABLE_ASM` (the x86-64 assembly decoder,
`decompress/huf_decompress_amd64.S`, is not built, so Linux and MinGW
compile the same code), without `ZSTD_MULTITHREAD` (TSRE compresses one
level per call and spreads files over its own threads).

To update: download the release's `.tar.gz` and its `.sha256`, check it,
copy the same files from its `lib/` over these, and change the version and
checksum above.
