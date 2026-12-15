#pragma once

#include <QString>

namespace TsreTests {
// How long glTF files take to load and what they hold meanwhile (task
// shapes 23): files (paths or folders of .glb/.gltf, separated by ';' in
// --test-cases), each loaded in rounds (TSRE_GLTF_LOAD_ROUNDS, 5) in
// alternating order after one uncounted load of each, cold (the file out
// of the page cache first, Linux) and warm; the median times, the meshopt
// decoding, the bytes staged and the process's peak memory over each load
// (Linux). A benchmark: fails only when a file does not load.
int runGltfLoadBenchSuite(const QString &paths, bool verbose);
}
