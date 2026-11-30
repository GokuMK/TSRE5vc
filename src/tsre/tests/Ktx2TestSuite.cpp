#include "Ktx2TestSuite.h"

#include <aceConverter/KtxPack.h>
#include <tsre/fileFunctions/ContentPath.h>
#include <tsre/maszyna/MaszynaMaterial.h>
#include <tsre/maszyna/MaszynaPaths.h>
#include <tsre/texture/DdsDocument.h>
#include <tsre/texture/DdsLib.h>
#include <tsre/texture/DxtCodec.h>
#include <tsre/texture/KtxDocument.h>
#include <tsre/texture/KtxLib.h>
#include <tsre/texture/TexLib.h>
#include <tsre/texture/Texture.h>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtEndian>
#include <cstring>
#include <functional>

namespace {

int passed = 0, failed = 0;
bool verboseOutput = false;

void check(bool ok, const QString &name) {
    if (ok) {
        ++passed;
        if (verboseOutput)
            qInfo().noquote() << "[tests:ktx2] PASS" << name;
    } else {
        ++failed;
        qWarning().noquote() << "[tests:ktx2] FAIL" << name;
    }
}

void put32(QByteArray &bytes, int at, quint32 value) {
    qToLittleEndian(value, bytes.data() + at);
}
void put64(QByteArray &bytes, int at, quint64 value) {
    qToLittleEndian(value, bytes.data() + at);
}
quint64 get64(const QByteArray &bytes, int at) {
    return qFromLittleEndian<quint64>(bytes.constData() + at);
}

bool write(const QString &path, const QByteArray &bytes) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

int sideAt(int side, int level) {
    return std::max(1, side >> level);
}

// Known RGBA pixels of a level; transparent: some texels alpha 0 (cutout),
// partial: a gradient.
enum class Alpha { Opaque, Cutout, Partial };
QByteArray pattern(int w, int h, int level, Alpha alpha) {
    QByteArray pixels(w * h * 4, '\0');
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uchar *p = reinterpret_cast<uchar *>(pixels.data()) + (y * w + x) * 4;
            p[0] = uchar((x * 37 + level * 50) % 256);
            p[1] = uchar((y * 61 + level * 20) % 256);
            p[2] = uchar((x * y * 7 + 80) % 256);
            p[3] = alpha == Alpha::Opaque ? 255
                   : alpha == Alpha::Cutout ? ((x + y) % 3 == 0 ? 0 : 255)
                                            : uchar((x * 51 + y * 13) % 256);
        }
    return pixels;
}

QByteArray ddsHeader(int w, int h, int mips, quint32 formatFlags, quint32 fourcc, int bits = 0,
                     quint32 r = 0, quint32 g = 0, quint32 b = 0, quint32 a = 0) {
    QByteArray header(128, '\0');
    header.replace(0, 4, "DDS ");
    put32(header, 4, 124);
    put32(header, 8, 0x1007 | (mips > 1 ? 0x20000 : 0));
    put32(header, 12, quint32(h));
    put32(header, 16, quint32(w));
    put32(header, 28, quint32(mips));
    put32(header, 76, 32);
    put32(header, 80, formatFlags);
    put32(header, 84, fourcc);
    put32(header, 88, quint32(bits));
    put32(header, 92, r);
    put32(header, 96, g);
    put32(header, 100, b);
    put32(header, 104, a);
    put32(header, 108, 0x1000 | (mips > 1 ? 0x400008 : 0));
    return header;
}

constexpr quint32 Dxt1 = 0x31545844, Dxt2 = 0x32545844, Dxt3 = 0x33545844, Dxt5 = 0x35545844;

// A block DDS of known pixels: levels levels of the chain (header says
// declared, 0: the same).
QByteArray blockDds(int w, int h, quint32 fourcc, Alpha alpha, int levels, int declared = 0) {
    const DxtCodec::Format format = fourcc == Dxt1 ? DxtCodec::Format::Dxt1
                                    : fourcc == Dxt2 ? DxtCodec::Format::Dxt2
                                    : fourcc == Dxt3 ? DxtCodec::Format::Dxt3
                                                     : DxtCodec::Format::Dxt5;
    QByteArray bytes = ddsHeader(w, h, declared ? declared : levels, 4 | (alpha != Alpha::Opaque ? 1 : 0), fourcc);
    for (int i = 0; i < levels; ++i) {
        const int lw = sideAt(w, i), lh = sideAt(h, i);
        const QByteArray pixels = pattern(lw, lh, i, alpha);
        QByteArray blocks;
        QString error;
        DxtCodec::encode(reinterpret_cast<const uchar *>(pixels.constData()), pixels.size(), lw, lh, 4, format,
                         alpha != Alpha::Opaque, blocks, error);
        bytes.append(blocks);
    }
    return bytes;
}

// 24-bit BGR or 32-bit BGRA pixels, whole chain.
QByteArray pixelDds(int w, int h, int bits, int levels) {
    QByteArray bytes = bits == 32 ? ddsHeader(w, h, levels, 0x41, 0, 32, 0xff0000, 0xff00, 0xff, 0xff000000)
                                  : ddsHeader(w, h, levels, 0x40, 0, 24, 0xff0000, 0xff00, 0xff);
    for (int i = 0; i < levels; ++i) {
        const int lw = sideAt(w, i), lh = sideAt(h, i);
        const QByteArray rgba = pattern(lw, lh, i, Alpha::Partial);
        for (int t = 0; t < lw * lh; ++t) {
            bytes.append(rgba[t * 4 + 2]);
            bytes.append(rgba[t * 4 + 1]);
            bytes.append(rgba[t * 4]);
            if (bits == 32)
                bytes.append(rgba[t * 4 + 3]);
        }
    }
    return bytes;
}

int fullChain(int w, int h) {
    int levels = 1;
    for (int side = std::max(w, h); side > 1; side >>= 1)
        ++levels;
    return levels;
}

// A KTX2 file made from DDS bytes.
QByteArray ktxFromDds(const QByteArray &dds, quint32 scheme = KtxDocument::Zstandard) {
    DdsDocument source;
    KtxDocument made;
    QString error;
    QByteArray bytes;
    KtxDocument::WriteOptions options;
    options.supercompression = scheme;
    options.zstdLevel = 3;
    if (!DdsDocument::parse(dds, source, error) || !KtxDocument::fromDds(source, made, error) ||
        !made.serialize(bytes, error, options))
        qWarning() << "[tests:ktx2] fixture:" << error;
    return bytes;
}

bool rejected(const QByteArray &bytes, const QString &containing, QString *message = nullptr) {
    KtxDocument doc;
    QString error;
    const bool ok = KtxDocument::parse(bytes, doc, error);
    if (message)
        *message = error;
    return !ok && error.contains(containing, Qt::CaseInsensitive);
}

void ddsDocumentTests() {
    // Every level of each kind, sizes that are not a multiple of 4, 1x1.
    struct Case {
        const char *name;
        QByteArray bytes;
        int w, h;
    };
    const QVector<Case> cases = {
        {"DXT1 64x32", blockDds(64, 32, Dxt1, Alpha::Opaque, fullChain(64, 32)), 64, 32},
        {"DXT1 cutout 6x10", blockDds(6, 10, Dxt1, Alpha::Cutout, fullChain(6, 10)), 6, 10},
        {"DXT3 16x16", blockDds(16, 16, Dxt3, Alpha::Partial, fullChain(16, 16)), 16, 16},
        {"DXT5 1x1", blockDds(1, 1, Dxt5, Alpha::Partial, 1), 1, 1},
        {"RGB24 5x3", pixelDds(5, 3, 24, fullChain(5, 3)), 5, 3},
        {"BGRA32 8x8", pixelDds(8, 8, 32, fullChain(8, 8)), 8, 8},
    };
    for (const Case &c : cases) {
        DdsDocument doc;
        QString error;
        const bool ok = DdsDocument::parse(c.bytes, doc, error);
        bool sizes = ok && doc.levels.size() == fullChain(c.w, c.h) && doc.warnings.isEmpty();
        for (int i = 0; sizes && i < doc.levels.size(); ++i)
            sizes = doc.levels[i].width == sideAt(c.w, i) && doc.levels[i].height == sideAt(c.h, i);
        check(sizes, QString("DdsDocument reads every level: %1 %2").arg(c.name, error));
    }
    // Pixels as stored decode to the pattern.
    {
        DdsDocument doc;
        QString error;
        QByteArray rgba;
        DdsDocument::parse(pixelDds(8, 8, 32, 4), doc, error);
        check(doc.decode(2, 4, rgba, error) && rgba == pattern(2, 2, 2, Alpha::Partial), "DdsDocument BGRA level 2 decodes");
    }
    // A header declaring more levels than the file holds: read, warned.
    {
        DdsDocument doc;
        QString error;
        const bool ok = DdsDocument::parse(blockDds(16, 16, Dxt5, Alpha::Opaque, 3, 5), doc, error);
        check(ok && doc.levels.size() == 3 && doc.declaredLevels == 5 && !doc.warnings.isEmpty(),
              "DdsDocument: levels missing from the file are warned, the rest read");
    }
    // Truncated level 0 and a short header are rejected.
    {
        DdsDocument doc;
        QString error;
        QByteArray bytes = blockDds(8, 8, Dxt5, Alpha::Opaque, 1);
        check(!DdsDocument::parse(bytes.left(bytes.size() - 1), doc, error), "DdsDocument: truncated level 0 rejected");
        check(!DdsDocument::parse(bytes.left(100), doc, error), "DdsDocument: short header rejected");
    }
    // Texture quality 2: the first level read is the half size.
    {
        DdsDocument doc;
        QString error;
        DdsReadOptions options;
        options.quality = 2;
        DdsDocument::parse(blockDds(64, 64, Dxt5, Alpha::Opaque, fullChain(64, 64)), doc, error, options);
        check(doc.firstLevel == 1 && doc.levels.first().width == 32 && doc.levels.size() == fullChain(64, 64) - 1,
              "DdsDocument: quality 2 starts at level 1");
    }
    // The opaque DXT1 rule.
    {
        DdsDocument opaque, cutout;
        QString error;
        DdsDocument::parse(blockDds(16, 16, Dxt1, Alpha::Opaque, 5), opaque, error);
        DdsDocument::parse(blockDds(16, 16, Dxt1, Alpha::Cutout, 5), cutout, error);
        bool any = false;
        for (const DdsLevel &level : opaque.levels)
            any = any || DxtCodec::dxt1HasTransparentTexel(level.data);
        check(opaque.dxt1Transparent() == any && cutout.dxt1Transparent(), "DXT1 transparency found in any level");
    }
}

void ktxDocumentTests() {
    const QByteArray dds = blockDds(32, 16, Dxt5, Alpha::Partial, fullChain(32, 16));
    DdsDocument source;
    QString error;
    DdsDocument::parse(dds, source, error);
    for (quint32 scheme : {quint32(KtxDocument::None), quint32(KtxDocument::Zstandard), quint32(KtxDocument::Zlib)}) {
        const QByteArray bytes = ktxFromDds(dds, scheme);
        KtxDocument back;
        bool same = KtxDocument::parse(bytes, back, error) && back.format == KtxDocument::Format::Bc3 &&
                    back.levels.size() == source.levels.size() && back.supercompression == scheme;
        for (int i = 0; same && i < back.levels.size(); ++i)
            same = back.levels[i].data == source.levels[i].data;
        check(same, "KTX2 round trip keeps every level's blocks, supercompression " +
                        KtxDocument::supercompressionName(scheme) + ' ' + error);
    }
    // Formats from DDS.
    struct Format {
        const char *name;
        QByteArray dds;
        KtxDocument::Format expected;
    };
    QByteArray opaqueDxt1 = blockDds(16, 16, Dxt1, Alpha::Opaque, 5);
    DdsDocument opaqueDoc;
    DdsDocument::parse(opaqueDxt1, opaqueDoc, error);
    const QVector<Format> formats = {
        {"opaque DXT1", opaqueDxt1, opaqueDoc.dxt1Transparent() ? KtxDocument::Format::Bc1Rgba : KtxDocument::Format::Bc1Rgb},
        {"cutout DXT1", blockDds(16, 16, Dxt1, Alpha::Cutout, 5), KtxDocument::Format::Bc1Rgba},
        {"DXT3", blockDds(16, 16, Dxt3, Alpha::Partial, 5), KtxDocument::Format::Bc2},
        {"DXT5", blockDds(16, 16, Dxt5, Alpha::Partial, 5), KtxDocument::Format::Bc3},
        {"RGB24", pixelDds(4, 4, 24, 3), KtxDocument::Format::Rgb8},
        {"BGRA32", pixelDds(4, 4, 32, 3), KtxDocument::Format::Rgba8},
    };
    for (const Format &f : formats) {
        KtxDocument back;
        const bool ok = KtxDocument::parse(ktxFromDds(f.dds), back, error) && back.format == f.expected;
        check(ok, QString("DDS %1 becomes %2").arg(f.name, back.encoding()));
    }
    check(!opaqueDoc.dxt1Transparent(), "the opaque DXT1 fixture has no transparent texel (BC1 without alpha)");
    {
        DdsDocument premultiplied;
        KtxDocument made;
        QString reason;
        DdsDocument::parse(blockDds(8, 8, Dxt2, Alpha::Partial, 1), premultiplied, error);
        check(!KtxDocument::fromDds(premultiplied, made, reason) && reason.contains("DXT2"), "DXT2 stays DDS");
        DdsDocument missing;
        DdsDocument::parse(blockDds(16, 16, Dxt5, Alpha::Opaque, 3, 5), missing, error);
        check(!KtxDocument::fromDds(missing, made, reason), "a DDS with levels missing stays DDS");
    }
    // Pixels: decoded RGBA equals the DDS's.
    {
        DdsDocument bgra;
        KtxDocument back;
        QByteArray fromDds, fromKtx;
        DdsDocument::parse(pixelDds(8, 4, 32, 4), bgra, error);
        KtxDocument::parse(ktxFromDds(pixelDds(8, 4, 32, 4)), back, error);
        check(bgra.decode(1, 4, fromDds, error) && back.decode(1, 4, fromKtx, error) && fromDds == fromKtx,
              "KTX2 RGBA8 level 1 decodes as its DDS");
    }
    // The header written: identifier, vkFormat, levels, orientation, writer.
    {
        const QByteArray bytes = ktxFromDds(dds);
        KtxDocument back;
        KtxDocument::parse(bytes, back, error);
        check(KtxDocument::isKtx2(bytes) && qFromLittleEndian<quint32>(bytes.constData() + 12) == 137 &&
                  qFromLittleEndian<quint32>(bytes.constData() + 40) == quint32(fullChain(32, 16)) &&
                  bytes.contains(QByteArray("KTXorientation\0rd\0", 18)) && back.writer == "TSRE5",
              "KTX2 header: BC3, its levels, orientation rd, writer");
        // Smallest level first in the file.
        check(get64(bytes, 80) > get64(bytes, 80 + 24), "levels stored smallest first");
    }
    // Rejects.
    const QByteArray good = ktxFromDds(blockDds(16, 16, Dxt5, Alpha::Opaque, 5));
    auto patched = [&](const std::function<void(QByteArray &)> &change) {
        QByteArray bytes = good;
        change(bytes);
        return bytes;
    };
    // Each case: the damaged bytes, a word its message must hold.
    struct Reject {
        const char *name;
        QByteArray bytes;
        const char *word;
    };
    const QVector<Reject> rejects = {
        {"truncated header", good.left(60), "Not a KTX2"},
        {"truncated level index", good.left(80 + 30), "level index"},
        {"a level outside the file", patched([&](QByteArray &b) { put64(b, 80, quint64(good.size())); }), "outside"},
        {"overlapping levels", patched([&](QByteArray &b) { put64(b, 80 + 24, get64(b, 80)); }), "overlap"},
        {"an unpacked length not of its level", patched([&](QByteArray &b) { put64(b, 80 + 16, get64(b, 80 + 16) + 1); }), "holds"},
        {"too many levels", patched([&](QByteArray &b) { put32(b, 40, 9); }), "levels"},
        {"Basis (vkFormat 0)", patched([&](QByteArray &b) { put32(b, 12, 0); }), "Basis"},
        {"BC7", patched([&](QByteArray &b) { put32(b, 12, 145); }), "BC4 to BC7"},
        {"a cube map", patched([&](QByteArray &b) { put32(b, 36, 6); }), "Cube"},
        {"a texture array", patched([&](QByteArray &b) { put32(b, 32, 2); }), "arrays"},
        {"a 3D texture", patched([&](QByteArray &b) { put32(b, 28, 1); }), "3D"},
        {"an orientation other than rd",
         patched([&](QByteArray &b) { b.replace(QByteArray("KTXorientation\0rd", 17), QByteArray("KTXorientation\0ru", 17)); }),
         "Orientation"},
        {"a damaged Zstandard frame", patched([&](QByteArray &b) {
             const int at = int(get64(b, 80)) + int(get64(b, 88)) / 2;
             b[at] = char(b[at] ^ 0x5a);
             b[at + 1] = char(b[at + 1] ^ 0x5a);
         }),
         "Zstandard"},
    };
    for (const Reject &reject : rejects) {
        QString message;
        const bool ok = rejected(reject.bytes, QLatin1String(reject.word), &message);
        check(ok, QString("%1 rejected: %2").arg(reject.name, message));
    }
    // Quality 2 neither reads nor unpacks level 0: a damaged level 0 is
    // never seen.
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("damaged.ktx2");
        QByteArray bytes = good;
        const int at = int(get64(bytes, 80)) + int(get64(bytes, 88)) / 2;
        bytes[at] = char(bytes[at] ^ 0x5a);
        write(path, bytes);
        KtxDocument doc;
        KtxReadOptions half;
        half.quality = 2;
        check(KtxDocument::read(path, doc, error, half) && doc.firstLevel == 1 && doc.levels.first().width == 8,
              "quality 2 reads from level 1, level 0 not read " + error);
        check(!KtxDocument::read(path, doc, error), "the full read finds level 0 damaged");
        KtxDocument info;
        check(KtxDocument::readInfo(path, info, error) && info.width == 16 && info.fileLevels == 5 && info.levels.isEmpty(),
              "readInfo: the header alone");
    }
}

void loaderTests(const QString &dir) {
    // The same file as DDS and KTX2 gives the same texture content.
    struct Case {
        const char *name;
        QByteArray dds;
    };
    const QVector<Case> cases = {
        {"opaque DXT1", blockDds(32, 32, Dxt1, Alpha::Opaque, fullChain(32, 32))},
        {"cutout DXT1", blockDds(32, 32, Dxt1, Alpha::Cutout, fullChain(32, 32))},
        {"DXT5", blockDds(32, 32, Dxt5, Alpha::Partial, fullChain(32, 32))},
        {"BGRA32", pixelDds(16, 16, 32, fullChain(16, 16))},
    };
    int n = 0;
    for (const Case &c : cases) {
        const QString ddsPath = dir + QString("/loader%1.dds").arg(n);
        const QString ktxPath = dir + QString("/loader%1.ktx2").arg(n++);
        write(ddsPath, c.dds);
        write(ktxPath, ktxFromDds(c.dds));
        Texture fromDds, fromKtx;
        QString error;
        const bool ok = DdsLib::load(ddsPath, fromDds, DdsReadOptions(), error) &&
                        KtxLib::load(ktxPath, fromKtx, KtxReadOptions(), error);
        bool same = ok && fromDds.width == fromKtx.width && fromDds.height == fromKtx.height &&
                    fromDds.bytesPerPixel == fromKtx.bytesPerPixel &&
                    fromDds.compressedGLFormat == fromKtx.compressedGLFormat &&
                    fromDds.compressedData == fromKtx.compressedData &&
                    fromDds.sourceMipmaps.size() == fromKtx.sourceMipmaps.size() &&
                    fromDds.alphaClass.load() == fromKtx.alphaClass.load();
        for (int i = 0; same && i < fromDds.sourceMipmaps.size(); ++i)
            same = fromDds.sourceMipmaps[i].data == fromKtx.sourceMipmaps[i].data &&
                   fromDds.sourceMipmaps[i].compressedFormat == fromKtx.sourceMipmaps[i].compressedFormat;
        if (same && fromDds.imageData && fromKtx.imageData)
            same = memcmp(fromDds.imageData, fromKtx.imageData, size_t(fromDds.width * fromDds.height * fromDds.bytesPerPixel)) == 0;
        check(same, QString("DdsLib and KtxLib load the same %1 (levels %2, GL format 0x%3) %4")
                        .arg(c.name).arg(fromKtx.sourceMipmaps.size() + 1).arg(fromKtx.compressedGLFormat, 0, 16).arg(error));
    }
    {
        Texture opaque;
        QString error;
        DdsLib::load(dir + "/loader0.dds", opaque, DdsReadOptions(), error);
        DdsDocument doc;
        DdsDocument::parse(cases[0].dds, doc, error);
        check(opaque.compressedGLFormat == (doc.dxt1Transparent() ? 0x83f1 : 0x83f0),
              "an opaque DXT1 DDS loads as DXT1 without alpha (BC1 on the GPU)");
        check(opaque.sourceMipmaps.size() == fullChain(32, 32) - 1, "DdsLib keeps the file's mipmaps");
        Texture cutout;
        DdsLib::load(dir + "/loader1.dds", cutout, DdsReadOptions(), error);
        check(cutout.compressedGLFormat == 0x83f1, "a cutout DXT1 DDS keeps its alpha");
    }
}

void nameTests(const QString &dir) {
    const QString base = dir + "/names";
    QDir().mkpath(base);
    const QByteArray ktx = ktxFromDds(blockDds(8, 8, Dxt5, Alpha::Opaque, 4));
    const QByteArray dds = blockDds(8, 8, Dxt5, Alpha::Opaque, 4);
    write(base + "/only.ktx2", ktx);
    check(ContentPath::textureSource(base + "/only.ace") == base + "/only.ktx2", "an .ace name finds its .ktx2 when nothing else is there");
    check(ContentPath::textureSource(base + "/only.dds") == base + "/only.ktx2", "a .dds name finds its .ktx2 when nothing else is there");
    write(base + "/both.ktx2", ktx);
    write(base + "/both.ace", QByteArray("SIMISA@@@@@@@@@@"));
    check(ContentPath::textureSource(base + "/both.ace") == base + "/both.ace", "an existing .ace wins over the .ktx2");
    write(base + "/dds.ktx2", ktx);
    write(base + "/dds.dds", dds);
    check(ContentPath::textureSource(base + "/dds.ace") == base + "/dds.dds", "an existing .dds wins over the .ktx2");
    check(ContentPath::textureSource(base + "/only.ktx2") == base + "/only.ktx2", "a .ktx2 name loads its file");
    check(ContentPath::textureSource(base + "/none.ace") == base + "/none.ace", "nothing there: the name as given");
    // One TexLib entry by either name.
    const int byAce = TexLib::addTex(base + "/only.ace", false, TexLib::Display, TexLib::Loading::Now);
    const int byKtx = TexLib::addTex(base + "/only.ktx2", false, TexLib::Display, TexLib::Loading::Now);
    const Texture *texture = byAce >= 0 ? TexLib::mtex[byAce] : nullptr;
    check(byAce >= 0 && byAce == byKtx && texture && texture->pathid.endsWith(".ktx2") && texture->loaded && !texture->error,
          "one TexLib entry for the .ace name and its .ktx2, loaded");
    check(TexLib::imageSize(base + "/only.ktx2") == QSize(8, 8), "TexLib::imageSize reads a KTX2 header");
    if (byAce >= 0)
        TexLib::delRef(byAce);
    if (byKtx >= 0)
        TexLib::delRef(byKtx);
}

void maszynaTests(const QString &dir) {
    const MaszynaPaths::Name ktx2 = MaszynaPaths::clean("Tabor/Skin.KTX2:st");
    check(ktx2.text == "tabor/skin" && ktx2.ktx2 && ktx2.clampS && ktx2.clampT, "clean() strips .ktx2 (5 characters) and remembers it");
    const MaszynaPaths::Name dds = MaszynaPaths::clean("tabor/skin.dds");
    check(dds.text == "tabor/skin" && !dds.ktx2, "clean() strips .dds");
    check(MaszynaPaths::clean("x.ktx").text == "x" && MaszynaPaths::clean("y.mat").text == "y", "clean() .ktx and .mat");
    const QString folder = dir + "/maszyna";
    QDir().mkpath(folder);
    const QByteArray ktx = ktxFromDds(blockDds(8, 8, Dxt5, Alpha::Opaque, 4));
    write(folder + "/tga.tga", QByteArray("x"));
    write(folder + "/tga.ktx2", ktx);
    write(folder + "/only.ktx2", ktx);
    write(folder + "/dds.dds", blockDds(8, 8, Dxt5, Alpha::Opaque, 4));
    write(folder + "/dds.ktx2", ktx);
    const QString place = folder + '/';
    for (const char *mode : {"checks", "listing", "lazy"}) {
        MaszynaPaths::setLookupModeForTests(mode);
        const QString m = QLatin1String(mode);
        check(MaszynaPaths::findTexture({place + "tga"}) == place + "tga.tga", m + ": a .tga wins over the .ktx2");
        check(MaszynaPaths::findTexture({place + "tga"}, true) == place + "tga.ktx2", m + ": a written .ktx2 is tried first");
        check(MaszynaPaths::findTexture({place + "only"}) == place + "only.ktx2", m + ": a .ktx2 alone is found");
        check(MaszynaPaths::findTexture({place + "dds"}) == place + "dds.dds", m + ": a .dds wins over the .ktx2");
        check(MaszynaPaths::findTexture({place + "missing"}).isEmpty(), m + ": nothing there, nothing found");
        check(MaszynaPaths::findTexture({folder + "/nofolder/x", place + "only"}) == place + "only.ktx2",
              m + ": the next place after a missing folder");
    }
    // Listing: one listing a folder, then no file checks; a file added is
    // seen after the folders are forgotten.
    MaszynaPaths::setLookupModeForTests("listing");
    MaszynaPaths::findTexture({place + "only"});
    const MaszynaPaths::LookupCounts before = MaszynaPaths::lookupCounts();
    for (int i = 0; i < 20; ++i)
        MaszynaPaths::findTexture({place + "missing"});
    const MaszynaPaths::LookupCounts after = MaszynaPaths::lookupCounts();
    check(after.checks == before.checks && after.listings == before.listings, "listing: no file check once a folder is read");
    write(folder + "/late.ktx2", ktx);
    check(MaszynaPaths::findTexture({place + "late"}).isEmpty(), "listing: a file added is not seen before the folders are forgotten");
    MaszynaPaths::forgetFolders();
    check(MaszynaPaths::findTexture({place + "late"}) == place + "late.ktx2", "listing: seen after the folders are forgotten");
    // Lazy: file checks first, the listing from the 8th lookup.
    MaszynaPaths::setLookupModeForTests("lazy");
    const MaszynaPaths::LookupCounts lazyStart = MaszynaPaths::lookupCounts();
    for (int i = 0; i < 7; ++i)
        MaszynaPaths::findMaterial({place + "missing"});
    const MaszynaPaths::LookupCounts lazySeven = MaszynaPaths::lookupCounts();
    MaszynaPaths::findMaterial({place + "missing"});
    const MaszynaPaths::LookupCounts lazyEight = MaszynaPaths::lookupCounts();
    MaszynaPaths::findMaterial({place + "missing"});
    const MaszynaPaths::LookupCounts lazyNine = MaszynaPaths::lookupCounts();
    check(lazySeven.checks - lazyStart.checks == 7 && lazySeven.listings == lazyStart.listings &&
              lazyEight.listings == lazySeven.listings + 1 && lazyNine.checks == lazyEight.checks,
          "lazy: 7 file checks, the 8th lookup lists the folder, then none");
    MaszynaPaths::setLookupModeForTests(QString());
    // Alpha from a KTX2 header, as from its DDS.
    struct AlphaCase {
        const char *name;
        QByteArray dds;
        bool alpha;
    };
    const QVector<AlphaCase> alphas = {
        {"bc1", blockDds(8, 8, Dxt1, Alpha::Opaque, 4), false},
        {"bc1a", blockDds(8, 8, Dxt1, Alpha::Cutout, 4), false},
        {"bc2", blockDds(8, 8, Dxt3, Alpha::Partial, 4), true},
        {"bc3", blockDds(8, 8, Dxt5, Alpha::Opaque, 4), true},
        {"rgb8", pixelDds(4, 4, 24, 3), false},
        {"rgba8", pixelDds(4, 4, 32, 3), true},
    };
    for (const AlphaCase &a : alphas) {
        write(folder + "/alpha-" + a.name + ".ktx2", ktxFromDds(a.dds));
        const auto material = MaszynaMaterial::find(QString("alpha-") + a.name, MaszynaPaths::Lookup::maszyna(folder));
        check(material && material->base.endsWith(".ktx2") && material->alphaChannel == a.alpha,
              QString("MaSzyna alpha of a KTX2 %1: %2").arg(a.name).arg(material ? material->alphaChannel : -1));
    }
}

void converterTests(const QString &dir) {
    const QString pack = dir + "/pack";
    QDir().mkpath(pack + "/sub");
    const QByteArray dxt5 = blockDds(16, 16, Dxt5, Alpha::Partial, 5);
    write(pack + "/a.dds", dxt5);
    write(pack + "/sub/b.dds", blockDds(16, 16, Dxt1, Alpha::Opaque, 5));
    write(pack + "/shadowed.dds", dxt5);
    write(pack + "/Shadowed.TGA", QByteArray("x"));
    write(pack + "/premultiplied.dds", blockDds(8, 8, Dxt2, Alpha::Partial, 1));
    write(pack + "/missing-levels.dds", blockDds(16, 16, Dxt5, Alpha::Opaque, 3, 5));
    KtxPack::Options options;
    options.zstdLevel = 3;
    options.dryRun = true;
    KtxPack::Report dry = KtxPack::convertFolder(pack, options);
    check(dry.files.size() == 5 && dry.converted() == 2 && dry.kept() == 3 && !QFile::exists(pack + "/a.ktx2") &&
              QFile::exists(pack + "/a.dds"),
          QString("dry run: 2 would convert, 3 stay, nothing written (%1/%2/%3)")
              .arg(dry.converted()).arg(dry.kept()).arg(dry.failed()));
    options.dryRun = false;
    options.keepSource = true;
    KtxPack::Report kept = KtxPack::convertFolder(pack, options);
    check(kept.converted() == 2 && QFile::exists(pack + "/a.ktx2") && QFile::exists(pack + "/a.dds"), "--keep-source keeps the DDS");
    options.keepSource = false;
    KtxPack::Report run = KtxPack::convertFolder(pack, options);
    KtxDocument back;
    DdsDocument source;
    QString error;
    DdsDocument::parse(dxt5, source, error);
    const bool readBack = KtxDocument::read(pack + "/a.ktx2", back, error);
    bool same = readBack && back.levels.size() == source.levels.size();
    for (int i = 0; same && i < back.levels.size(); ++i)
        same = back.levels[i].data == source.levels[i].data;
    check(run.converted() == 2 && run.failed() == 0 && !QFile::exists(pack + "/a.dds") && !QFile::exists(pack + "/sub/b.dds") &&
              QFile::exists(pack + "/sub/b.ktx2") && same,
          "the converted DDS are deleted, their .ktx2 hold the same blocks");
    check(QFile::exists(pack + "/shadowed.dds") && !QFile::exists(pack + "/shadowed.ktx2"),
          "a DDS with another file of its name (any case) stays");
    check(QFile::exists(pack + "/premultiplied.dds") && QFile::exists(pack + "/missing-levels.dds"),
          "DXT2 and a DDS with levels missing stay");
    const QString text = run.text();
    check(text.contains("Converted: 2") && text.contains("shadowed.dds") && text.contains("Shadowed.TGA"),
          "the report names the kept files and why");
    // A failed write leaves the DDS.
    write(pack + "/c.dds", dxt5);
    const KtxPack::FileResult failedWrite = KtxPack::convertFile(pack + "/c.dds", pack + "/no/such/folder/c.ktx2", options);
    check(failedWrite.outcome == KtxPack::Outcome::Failed && QFile::exists(pack + "/c.dds"), "a failed write leaves the DDS");
}

} // namespace

int TsreTests::runKtx2Suite(bool verbose) {
    passed = failed = 0;
    verboseOutput = verbose;
    QTemporaryDir dir;
    if (!dir.isValid()) {
        qWarning() << "[tests:ktx2] no temporary folder";
        return 1;
    }
    const bool ddsThreads = DdsLib::IsThread, ktxThreads = KtxLib::IsThread;
    DdsLib::IsThread = KtxLib::IsThread = false;
    ddsDocumentTests();
    ktxDocumentTests();
    loaderTests(dir.path());
    nameTests(dir.path());
    maszynaTests(dir.path());
    converterTests(dir.path());
    DdsLib::IsThread = ddsThreads;
    KtxLib::IsThread = ktxThreads;
    qInfo().noquote() << QString("[tests:ktx2] %1 passed, %2 failed").arg(passed).arg(failed);
    return failed == 0 ? 0 : 1;
}
