#ifndef TSRE_TEXTURE_LOAD_BENCHMARK_H
#define TSRE_TEXTURE_LOAD_BENCHMARK_H

#include <QString>

namespace TsreTests {
// How long TSRE's loaders take to read the textures of folders (textures
// task 06: DDS against KTX2). The cases file:
// {"folders": [...], "threads": 0, "cold": false, "quality": 1}
// Every .dds, .ktx2 and .ace under each folder is loaded as TexLib loads it
// (DdsLib, KtxLib, AceLib; display-only, no GPU) on "threads" threads (0:
// the loaders' count); "cold" drops the files from the page cache first
// (Linux only). One line a folder: files, their bytes, the time.
int runTextureLoadBenchmark(const QString &casesFile, bool verbose);
}

#endif
