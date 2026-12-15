#pragma once

#include <QString>

namespace TsreTests {
// Quantized glTF geometry (task shapes 23): KHR_mesh_quantization's
// positions (normalized and not, under assets-gen's decode leaves), BYTE
// normals on Float32 positions, texture coordinates by the normalized flag,
// a mesh drawn by two leaves, index widths, required extensions, the
// hierarchy without the leaves and emissive cells in metres, each against
// the same geometry in Float32. With TSRE_GLTF_SAMPLE_ASSETS, Khronos'
// glTF-Quantized samples against their glTF; with packing (--test-cases:
// assets-gen's build/trains/pl-hcp-y/packing), each coach's quantized-png
// file against its reuse file.
int runGltfQuantizationSuite(const QString &packing, bool verbose);
}
