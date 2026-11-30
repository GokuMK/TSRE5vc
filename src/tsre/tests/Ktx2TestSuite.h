#ifndef TSRE_KTX2_TEST_SUITE_H
#define TSRE_KTX2_TEST_SUITE_H

namespace TsreTests {
// KTX2 textures and the DDS reader (docs/tasks/textures/06-ktx2.md):
// DdsDocument, KtxDocument (formats, supercompression, rejects, levels
// skipped), the loaders, texture names, MaSzyna's lookup in its three modes
// and the DDS to KTX2 converter. Fixtures made from known pixels; no GPU.
int runKtx2Suite(bool verbose);
}

#endif
