/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include "KtxDocument.h"
#include "DdsDocument.h"
#include "DxtCodec.h"
#include <tsre/fileFunctions/RouteFiles.h>
#include <zstd/zstd.h>
#include <miniz/miniz.h>
#include <QFile>
#include <QMutex>
#include <QSaveFile>
#include <QtEndian>
#include <algorithm>
#include <cstring>
#include <numeric>
#include <vector>

namespace {

const unsigned char Identifier[12] = {0xAB, 'K', 'T', 'X', ' ', '2', '0', 0xBB, '\r', '\n', 0x1A, '\n'};
constexpr int HeaderBytes = 80;   // identifier, header and index
constexpr int LevelEntryBytes = 24;
constexpr qint64 MaxKeyValueBytes = 1 << 20;

// vkFormat numbers (Vulkan's).
enum : quint32 {
    VkUndefined = 0,
    VkR8G8B8Unorm = 23, VkR8G8B8Srgb = 29,
    VkR8G8B8A8Unorm = 37, VkR8G8B8A8Srgb = 43,
    VkB8G8R8A8Unorm = 44, VkB8G8R8A8Srgb = 50,
    VkBc1RgbUnorm = 131, VkBc1RgbSrgb = 132, VkBc1RgbaUnorm = 133, VkBc1RgbaSrgb = 134,
    VkBc2Unorm = 135, VkBc2Srgb = 136, VkBc3Unorm = 137, VkBc3Srgb = 138,
    VkBc4Unorm = 139, VkBc7Srgb = 146,
};

quint32 u32(const char *at) {
    return qFromLittleEndian<quint32>(at);
}
quint64 u64(const char *at) {
    return qFromLittleEndian<quint64>(at);
}
void put32(QByteArray &bytes, quint32 value) {
    char word[4];
    qToLittleEndian(value, word);
    bytes.append(word, 4);
}
void put64(QByteArray &bytes, quint64 value) {
    char word[8];
    qToLittleEndian(value, word);
    bytes.append(word, 8);
}
bool fail(QString &error, const QString &message) {
    error = "KTX2: " + message;
    return false;
}
int levelSide(int side, int level) {
    return std::max(1, side >> level);
}

// Decompression contexts, reused by the loader threads.
class DecompressionContexts {
  public:
    ~DecompressionContexts() {
        for (ZSTD_DCtx *context : free)
            ZSTD_freeDCtx(context);
    }
    ZSTD_DCtx *take() {
        QMutexLocker lock(&mutex);
        if (free.empty())
            return ZSTD_createDCtx();
        ZSTD_DCtx *context = free.back();
        free.pop_back();
        return context;
    }
    void give(ZSTD_DCtx *context) {
        QMutexLocker lock(&mutex);
        free.push_back(context);
    }

  private:
    QMutex mutex;
    std::vector<ZSTD_DCtx *> free;
};

DecompressionContexts &decompressionContexts() {
    static DecompressionContexts contexts;
    return contexts;
}

bool unpack(quint32 scheme, const char *source, qint64 sourceBytes, qint64 bytes, QByteArray &out,
            int level, QString &error) {
    out.resize(qsizetype(bytes));
    if (scheme == KtxDocument::None) {
        memcpy(out.data(), source, size_t(bytes));
        return true;
    }
    if (scheme == KtxDocument::Zstandard) {
        ZSTD_DCtx *context = decompressionContexts().take();
        if (context == nullptr)
            return fail(error, "Out of memory for Zstandard.");
        const size_t done = ZSTD_decompressDCtx(context, out.data(), size_t(bytes), source, size_t(sourceBytes));
        decompressionContexts().give(context);
        if (ZSTD_isError(done))
            return fail(error, QString("Level %1: Zstandard: %2").arg(level).arg(ZSTD_getErrorName(done)));
        if (qint64(done) != bytes)
            return fail(error, QString("Level %1 unpacks to %2 bytes, not %3.").arg(level).arg(done).arg(bytes));
        return true;
    }
    mz_ulong length = mz_ulong(bytes);
    const int status = mz_uncompress(reinterpret_cast<unsigned char *>(out.data()), &length,
                                     reinterpret_cast<const unsigned char *>(source), mz_ulong(sourceBytes));
    if (status != MZ_OK || qint64(length) != bytes)
        return fail(error, QString("Level %1: zlib data is damaged.").arg(level));
    return true;
}

// The file's description before its levels: header, level index and
// key/value data checked; levels' places (offset, stored and unpacked
// bytes) from level 0.
struct Layout {
    QVector<qint64> offsets, stored, bytes;
    qint64 kvdOffset = 0, kvdBytes = 0;
};

bool readHeader(const QByteArray &head, qint64 fileSize, KtxDocument &doc, Layout &layout,
                QString &error) {
    if (head.size() < HeaderBytes || memcmp(head.constData(), Identifier, 12) != 0)
        return fail(error, "Not a KTX2 file.");
    const char *h = head.constData();
    const quint32 vkFormat = u32(h + 12);
    const quint32 w = u32(h + 20), hh = u32(h + 24), depth = u32(h + 28), layers = u32(h + 32),
                  faces = u32(h + 36), declared = u32(h + 40), scheme = u32(h + 44);
    doc = KtxDocument();
    layout = Layout();
    doc.format = KtxDocument::formatOf(vkFormat, &doc.srgb);
    if (doc.format == KtxDocument::Format::Unknown) {
        if (vkFormat == VkUndefined)
            return fail(error, "Basis Universal textures (BasisLZ, UASTC) are not supported.");
        if (vkFormat >= VkBc4Unorm && vkFormat <= VkBc7Srgb)
            return fail(error, "BC4 to BC7 are not supported yet.");
        return fail(error, QString("vkFormat %1 is not supported.").arg(vkFormat));
    }
    if (hh == 0)
        return fail(error, "1D textures are not supported.");
    if (depth != 0)
        return fail(error, "3D textures are not supported.");
    if (layers > 1)
        return fail(error, "Texture arrays are not supported.");
    if (faces != 1)
        return fail(error, "Cube maps are not supported.");
    if (!w || w > 16384 || hh > 16384 || quint64(w) * hh > 64 * 1024 * 1024)
        return fail(error, "Dimensions exceed 16384 per side or 64 million pixels.");
    if (scheme == KtxDocument::BasisLz)
        return fail(error, "Basis Universal textures (BasisLZ) are not supported.");
    if (scheme != KtxDocument::None && scheme != KtxDocument::Zstandard && scheme != KtxDocument::Zlib)
        return fail(error, QString("Supercompression scheme %1 is not supported.").arg(scheme));
    doc.width = int(w);
    doc.height = int(hh);
    doc.supercompression = scheme;
    int full = 1;
    for (quint32 side = std::max(w, hh); side > 1; side >>= 1)
        ++full;
    const int levels = declared == 0 ? 1 : int(std::min<quint32>(declared, 1024));
    if (levels > full)
        return fail(error, QString("%1 levels for a %2x%3 texture.").arg(declared).arg(w).arg(hh));
    doc.fileLevels = levels;
    if (head.size() < HeaderBytes + qint64(levels) * LevelEntryBytes)
        return fail(error, "The level index is truncated.");
    struct Range {
        qint64 start, end;
    };
    QVector<Range> ranges;
    for (int i = 0; i < levels; ++i) {
        const char *entry = h + HeaderBytes + i * LevelEntryBytes;
        const quint64 offset = u64(entry), stored = u64(entry + 8), unpacked = u64(entry + 16);
        const qint64 expected = KtxDocument::levelBytes(doc.format, levelSide(doc.width, i), levelSide(doc.height, i));
        if (unpacked != quint64(expected))
            return fail(error, QString("Level %1 holds %2 bytes; a level of its size holds %3.")
                                   .arg(i).arg(unpacked).arg(expected));
        if (stored == 0 || offset > quint64(fileSize) || stored > quint64(fileSize) - offset)
            return fail(error, QString("Level %1 lies outside the file.").arg(i));
        if (scheme == KtxDocument::None && stored != unpacked)
            return fail(error, QString("Level %1 is stored with %2 bytes, not %3.").arg(i).arg(stored).arg(unpacked));
        if (offset < quint64(HeaderBytes + levels * LevelEntryBytes))
            return fail(error, QString("Level %1 overlaps the header.").arg(i));
        layout.offsets.append(qint64(offset));
        layout.stored.append(qint64(stored));
        layout.bytes.append(expected);
        ranges.append({qint64(offset), qint64(offset + stored)});
    }
    std::sort(ranges.begin(), ranges.end(), [](const Range &a, const Range &b) { return a.start < b.start; });
    for (int i = 1; i < ranges.size(); ++i)
        if (ranges[i].start < ranges[i - 1].end)
            return fail(error, "Levels overlap.");
    const quint32 kvdOffset = u32(h + 56), kvdBytes = u32(h + 60);
    if (kvdBytes > 0) {
        if (kvdBytes > MaxKeyValueBytes || quint64(kvdOffset) + kvdBytes > quint64(fileSize))
            return fail(error, "The key/value data lies outside the file.");
        layout.kvdOffset = kvdOffset;
        layout.kvdBytes = kvdBytes;
    }
    return true;
}

// The key/value data: KTXorientation must be rd (rows top to bottom, as in
// DDS); KTXwriter kept apart; the rest kept for a file written again.
bool readKeyValues(const QByteArray &data, KtxDocument &doc, QString &error) {
    qint64 at = 0;
    while (at + 4 <= data.size()) {
        const quint32 length = u32(data.constData() + at);
        if (length == 0 || at + 4 + qint64(length) > data.size())
            return fail(error, "The key/value data is damaged.");
        const QByteArray entry = data.mid(qsizetype(at + 4), qsizetype(length));
        const qsizetype end = entry.indexOf('\0');
        if (end <= 0)
            return fail(error, "A key/value entry has no key.");
        const QByteArray key = entry.left(end);
        QByteArray value = entry.mid(end + 1);
        if (key == "KTXorientation") {
            QByteArray orientation = value;
            while (orientation.endsWith('\0'))
                orientation.chop(1);
            if (!orientation.startsWith("rd"))
                return fail(error, "Orientation " + QString::fromLatin1(orientation)
                                       + " is not supported (rows top to bottom, rd, are).");
        } else if (key == "KTXwriter") {
            while (value.endsWith('\0'))
                value.chop(1);
            doc.writer = value;
        } else {
            doc.keyValues.append({key, value});
        }
        at = (at + 4 + length + 3) & ~qint64(3);
    }
    return true;
}

void wantedLevels(const KtxDocument &doc, const KtxReadOptions &options, int &first, int &count) {
    const int divisor = std::max(1, options.quality);
    const int tw = std::max(1, doc.width / divisor), th = std::max(1, doc.height / divisor);
    first = 0;
    while (first + 1 < doc.fileLevels && levelSide(doc.width, first + 1) >= tw &&
           levelSide(doc.height, first + 1) >= th)
        ++first;
    count = doc.fileLevels - first;
    if (options.levelCount > 0)
        count = std::min(count, options.levelCount);
}

// data: the file's bytes from offset base on.
bool unpackLevels(KtxDocument &doc, const Layout &layout, int first, int count, const char *data,
                  qint64 base, QString &error) {
    doc.firstLevel = first;
    doc.levels.clear();
    doc.levels.reserve(count);
    for (int i = first; i < first + count; ++i) {
        KtxLevel level;
        level.width = levelSide(doc.width, i);
        level.height = levelSide(doc.height, i);
        if (!unpack(doc.supercompression, data + (layout.offsets[i] - base), layout.stored[i],
                    layout.bytes[i], level.data, i, error))
            return false;
        doc.levels.append(std::move(level));
    }
    return true;
}

// The wanted levels' span in the file.
void span(const Layout &layout, int first, int count, qint64 &start, qint64 &end) {
    start = layout.offsets[first];
    end = start;
    for (int i = first; i < first + count; ++i) {
        start = std::min(start, layout.offsets[i]);
        end = std::max(end, layout.offsets[i] + layout.stored[i]);
    }
}

// The data format descriptor (Khronos Data Format 1.3, one basic block).
QByteArray descriptor(KtxDocument::Format format, bool srgb) {
    struct Sample {
        int offset, bits, channel;
        quint32 upper;
    };
    QVector<Sample> samples;
    int model = 1, blockBytes = 0, pixelBytes = 0;
    switch (format) {
    case KtxDocument::Format::Bc1Rgb: model = 128; blockBytes = 8; samples = {{0, 64, 0, 0xFFFFFFFFu}}; break;
    case KtxDocument::Format::Bc1Rgba: model = 128; blockBytes = 8; samples = {{0, 64, 1, 0xFFFFFFFFu}}; break;
    case KtxDocument::Format::Bc2: model = 129; blockBytes = 16; samples = {{0, 64, 15, 0xFFFFFFFFu}, {64, 64, 0, 0xFFFFFFFFu}}; break;
    case KtxDocument::Format::Bc3: model = 130; blockBytes = 16; samples = {{0, 64, 15, 0xFFFFFFFFu}, {64, 64, 0, 0xFFFFFFFFu}}; break;
    case KtxDocument::Format::Rgb8: pixelBytes = 3; samples = {{0, 8, 0, 255}, {8, 8, 1, 255}, {16, 8, 2, 255}}; break;
    case KtxDocument::Format::Rgba8: pixelBytes = 4; samples = {{0, 8, 0, 255}, {8, 8, 1, 255}, {16, 8, 2, 255}, {24, 8, 15, 255}}; break;
    case KtxDocument::Format::Bgra8: pixelBytes = 4; samples = {{0, 8, 2, 255}, {8, 8, 1, 255}, {16, 8, 0, 255}, {24, 8, 15, 255}}; break;
    case KtxDocument::Format::Unknown: break;
    }
    const quint32 blockSize = quint32(24 + 16 * samples.size());
    QByteArray out;
    put32(out, 4 + blockSize);                       // dfdTotalSize
    put32(out, 0);                                   // vendor Khronos, basic descriptor
    put32(out, 2 | (blockSize << 16));               // version 1.3, block size
    put32(out, quint32(model) | (1u << 8) | ((srgb ? 2u : 1u) << 16)); // primaries BT.709, transfer, straight alpha
    put32(out, blockBytes ? (3u | (3u << 8)) : 0u);  // texel block 4x4 (or 1x1)
    // bytesPlane0 sized also when supercompressed (KTX 2.0.4 on; ktx validate
    // warns about 0, the older form).
    put32(out, quint32(blockBytes ? blockBytes : pixelBytes));
    put32(out, 0);
    for (const Sample &sample : samples) {
        // An sRGB texture's alpha is linear.
        const quint32 qualifiers = srgb && sample.channel == 15 ? 0x10u : 0u;
        put32(out, quint32(sample.offset) | (quint32(sample.bits - 1) << 16) | ((quint32(sample.channel) | qualifiers) << 24));
        put32(out, 0);
        put32(out, 0);
        put32(out, sample.upper);
    }
    return out;
}

void keyValue(QByteArray &out, const QByteArray &key, const QByteArray &value) {
    const quint32 length = quint32(key.size() + 1 + value.size());
    put32(out, length);
    out.append(key);
    out.append('\0');
    out.append(value);
    while (out.size() % 4)
        out.append('\0');
}

qint64 alignUp(qint64 value, qint64 alignment) {
    return alignment <= 1 ? value : (value + alignment - 1) / alignment * alignment;
}

} // namespace

bool KtxDocument::isKtx2(const QByteArray &start) {
    return start.size() >= 12 && memcmp(start.constData(), Identifier, 12) == 0;
}

quint32 KtxDocument::vkFormatOf(Format format, bool srgb) {
    switch (format) {
    case Format::Bc1Rgb: return srgb ? VkBc1RgbSrgb : VkBc1RgbUnorm;
    case Format::Bc1Rgba: return srgb ? VkBc1RgbaSrgb : VkBc1RgbaUnorm;
    case Format::Bc2: return srgb ? VkBc2Srgb : VkBc2Unorm;
    case Format::Bc3: return srgb ? VkBc3Srgb : VkBc3Unorm;
    case Format::Rgb8: return srgb ? VkR8G8B8Srgb : VkR8G8B8Unorm;
    case Format::Rgba8: return srgb ? VkR8G8B8A8Srgb : VkR8G8B8A8Unorm;
    case Format::Bgra8: return srgb ? VkB8G8R8A8Srgb : VkB8G8R8A8Unorm;
    case Format::Unknown: break;
    }
    return VkUndefined;
}

KtxDocument::Format KtxDocument::formatOf(quint32 vkFormat, bool *srgb) {
    bool isSrgb = false;
    Format format = Format::Unknown;
    switch (vkFormat) {
    case VkBc1RgbSrgb: isSrgb = true; [[fallthrough]];
    case VkBc1RgbUnorm: format = Format::Bc1Rgb; break;
    case VkBc1RgbaSrgb: isSrgb = true; [[fallthrough]];
    case VkBc1RgbaUnorm: format = Format::Bc1Rgba; break;
    case VkBc2Srgb: isSrgb = true; [[fallthrough]];
    case VkBc2Unorm: format = Format::Bc2; break;
    case VkBc3Srgb: isSrgb = true; [[fallthrough]];
    case VkBc3Unorm: format = Format::Bc3; break;
    case VkR8G8B8Srgb: isSrgb = true; [[fallthrough]];
    case VkR8G8B8Unorm: format = Format::Rgb8; break;
    case VkR8G8B8A8Srgb: isSrgb = true; [[fallthrough]];
    case VkR8G8B8A8Unorm: format = Format::Rgba8; break;
    case VkB8G8R8A8Srgb: isSrgb = true; [[fallthrough]];
    case VkB8G8R8A8Unorm: format = Format::Bgra8; break;
    default: break;
    }
    if (srgb)
        *srgb = isSrgb;
    return format;
}

bool KtxDocument::blockFormat(Format format) {
    return format == Format::Bc1Rgb || format == Format::Bc1Rgba || format == Format::Bc2 || format == Format::Bc3;
}

bool KtxDocument::alphaFormat(Format format) {
    return format == Format::Bc1Rgba || format == Format::Bc2 || format == Format::Bc3 ||
           format == Format::Rgba8 || format == Format::Bgra8;
}

qint64 KtxDocument::levelBytes(Format format, int width, int height) {
    const qint64 blocks = ((qint64(width) + 3) / 4) * ((qint64(height) + 3) / 4);
    switch (format) {
    case Format::Bc1Rgb:
    case Format::Bc1Rgba: return blocks * 8;
    case Format::Bc2:
    case Format::Bc3: return blocks * 16;
    case Format::Rgb8: return qint64(width) * height * 3;
    case Format::Rgba8:
    case Format::Bgra8: return qint64(width) * height * 4;
    case Format::Unknown: break;
    }
    return 0;
}

QString KtxDocument::encoding() const {
    QString name;
    switch (format) {
    case Format::Bc1Rgb: name = "BC1 / DXT1"; break;
    case Format::Bc1Rgba: name = "BC1 / DXT1 with 1-bit alpha"; break;
    case Format::Bc2: name = "BC2 / DXT3"; break;
    case Format::Bc3: name = "BC3 / DXT5"; break;
    case Format::Rgb8: name = "RGB8 (uncompressed)"; break;
    case Format::Rgba8: name = "RGBA8 (uncompressed)"; break;
    case Format::Bgra8: name = "BGRA8 (uncompressed)"; break;
    case Format::Unknown: name = "unknown"; break;
    }
    return srgb ? name + ", sRGB" : name;
}

QString KtxDocument::supercompressionName(quint32 scheme) {
    switch (scheme) {
    case None: return "none";
    case BasisLz: return "BasisLZ";
    case Zstandard: return "Zstandard";
    case Zlib: return "zlib";
    }
    return QString::number(scheme);
}

bool KtxDocument::parse(const QByteArray &bytes, KtxDocument &out, QString &error,
                        const KtxReadOptions &options) {
    if (bytes.size() > options.maxBytes)
        return fail(error, "The file exceeds the reader's limit.");
    KtxDocument doc;
    Layout layout;
    if (!readHeader(bytes, bytes.size(), doc, layout, error))
        return false;
    if (layout.kvdBytes > 0 &&
        !readKeyValues(bytes.mid(qsizetype(layout.kvdOffset), qsizetype(layout.kvdBytes)), doc, error))
        return false;
    int first = 0, count = 0;
    wantedLevels(doc, options, first, count);
    if (!unpackLevels(doc, layout, first, count, bytes.constData(), 0, error))
        return false;
    out = std::move(doc);
    error.clear();
    return true;
}

namespace {
// Header, level index and key/value data from a file; false with error.
bool readFront(QFile &file, KtxDocument &doc, Layout &layout, QString &error) {
    QByteArray head = file.read(HeaderBytes);
    if (head.size() == HeaderBytes && KtxDocument::isKtx2(head)) {
        const quint32 declared = u32(head.constData() + 40);
        const int levels = declared == 0 ? 1 : int(std::min<quint32>(declared, 32));
        head.append(file.read(qint64(levels) * LevelEntryBytes));
    }
    if (!readHeader(head, file.size(), doc, layout, error))
        return false;
    if (layout.kvdBytes > 0) {
        if (!file.seek(layout.kvdOffset))
            return fail(error, file.errorString());
        const QByteArray kvd = file.read(layout.kvdBytes);
        if (kvd.size() != layout.kvdBytes)
            return fail(error, "Cannot read the key/value data.");
        if (!readKeyValues(kvd, doc, error))
            return false;
    }
    return true;
}
} // namespace

bool KtxDocument::read(const QString &path, KtxDocument &out, QString &error,
                       const KtxReadOptions &options) {
    // A server client's route images are its server's.
    if (RouteFiles::served(path)) {
        QByteArray bytes;
        QString readError;
        if (!RouteFiles::read(path, bytes, &readError))
            return fail(error, readError);
        return parse(bytes, out, error, options);
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return fail(error, file.errorString());
    if (file.size() > options.maxBytes)
        return fail(error, "The file exceeds the reader's limit.");
    KtxDocument doc;
    Layout layout;
    if (!readFront(file, doc, layout, error))
        return false;
    int first = 0, count = 0;
    wantedLevels(doc, options, first, count);
    qint64 start = 0, end = 0;
    span(layout, first, count, start, end);
    if (!file.seek(start))
        return fail(error, file.errorString());
    const QByteArray data = file.read(end - start);
    if (data.size() != end - start)
        return fail(error, "Cannot read the levels.");
    if (!unpackLevels(doc, layout, first, count, data.constData(), start, error))
        return false;
    out = std::move(doc);
    error.clear();
    return true;
}

bool KtxDocument::readInfo(const QString &path, KtxDocument &out, QString &error) {
    QByteArray bytes;
    if (RouteFiles::served(path)) {
        QString readError;
        if (!RouteFiles::read(path, bytes, &readError))
            return fail(error, readError);
        KtxDocument doc;
        Layout layout;
        if (!readHeader(bytes, bytes.size(), doc, layout, error))
            return false;
        out = std::move(doc);
        return true;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return fail(error, file.errorString());
    KtxDocument doc;
    Layout layout;
    if (!readFront(file, doc, layout, error))
        return false;
    out = std::move(doc);
    error.clear();
    return true;
}

bool KtxDocument::serialize(QByteArray &bytes, QString &error, const WriteOptions &options) const {
    if (format == Format::Unknown)
        return fail(error, "No format to write.");
    if (firstLevel != 0 || levels.isEmpty())
        return fail(error, "Every level from the full size is needed to write a file.");
    if (options.supercompression != None && options.supercompression != Zstandard &&
        options.supercompression != Zlib)
        return fail(error, "Only none, Zstandard and zlib are written.");
    const int count = int(levels.size());
    for (int i = 0; i < count; ++i) {
        const KtxLevel &level = levels[i];
        if (level.width != levelSide(width, i) || level.height != levelSide(height, i) ||
            level.data.size() != levelBytes(format, level.width, level.height))
            return fail(error, QString("Level %1 does not match the texture's size.").arg(i));
    }
    // The levels as stored.
    QVector<QByteArray> stored(count);
    for (int i = 0; i < count; ++i) {
        const QByteArray &raw = levels[i].data;
        if (options.supercompression == None) {
            stored[i] = raw;
        } else if (options.supercompression == Zstandard) {
            ZSTD_CCtx *context = ZSTD_createCCtx();
            if (context == nullptr)
                return fail(error, "Out of memory for Zstandard.");
            ZSTD_CCtx_setParameter(context, ZSTD_c_compressionLevel, std::clamp(options.zstdLevel, 1, ZSTD_maxCLevel()));
            ZSTD_CCtx_setParameter(context, ZSTD_c_checksumFlag, 1);
            stored[i].resize(qsizetype(ZSTD_compressBound(size_t(raw.size()))));
            const size_t done = ZSTD_compress2(context, stored[i].data(), size_t(stored[i].size()),
                                               raw.constData(), size_t(raw.size()));
            ZSTD_freeCCtx(context);
            if (ZSTD_isError(done))
                return fail(error, QString("Zstandard: %1").arg(ZSTD_getErrorName(done)));
            stored[i].resize(qsizetype(done));
        } else {
            mz_ulong length = mz_compressBound(mz_ulong(raw.size()));
            stored[i].resize(qsizetype(length));
            if (mz_compress2(reinterpret_cast<unsigned char *>(stored[i].data()), &length,
                             reinterpret_cast<const unsigned char *>(raw.constData()), mz_ulong(raw.size()),
                             MZ_BEST_COMPRESSION) != MZ_OK)
                return fail(error, "zlib compression failed.");
            stored[i].resize(qsizetype(length));
        }
    }
    const QByteArray dfd = descriptor(format, srgb);
    QVector<QPair<QByteArray, QByteArray>> entries = keyValues;
    entries.append({"KTXorientation", QByteArray("rd", 3)});
    entries.append({"KTXwriter", options.writer + QByteArray(1, '\0')});
    std::sort(entries.begin(), entries.end(),
              [](const QPair<QByteArray, QByteArray> &a, const QPair<QByteArray, QByteArray> &b) { return a.first < b.first; });
    QByteArray kvd;
    for (const auto &entry : entries)
        keyValue(kvd, entry.first, entry.second);
    const qint64 dfdOffset = HeaderBytes + qint64(count) * LevelEntryBytes;
    const qint64 kvdOffset = dfdOffset + dfd.size();
    qint64 at = kvdOffset + kvd.size();
    // Levels from the smallest; aligned to the texel block (and 4) when not
    // supercompressed.
    const qint64 unit = blockFormat(format) ? (format == Format::Bc1Rgb || format == Format::Bc1Rgba ? 8 : 16)
                                            : (format == Format::Rgb8 ? 3 : 4);
    const qint64 alignment = options.supercompression != None ? 1 : std::lcm(unit, qint64(4));
    QVector<qint64> offsets(count);
    for (int i = count - 1; i >= 0; --i) {
        at = alignUp(at, alignment);
        offsets[i] = at;
        at += stored[i].size();
    }
    bytes.clear();
    bytes.reserve(qsizetype(at));
    bytes.append(reinterpret_cast<const char *>(Identifier), 12);
    put32(bytes, vkFormatOf(format, srgb));
    put32(bytes, 1);                          // typeSize
    put32(bytes, quint32(width));
    put32(bytes, quint32(height));
    put32(bytes, 0);                          // pixelDepth
    put32(bytes, 0);                          // layerCount
    put32(bytes, 1);                          // faceCount
    put32(bytes, quint32(count));
    put32(bytes, options.supercompression);
    put32(bytes, quint32(dfdOffset));
    put32(bytes, quint32(dfd.size()));
    put32(bytes, quint32(kvdOffset));
    put32(bytes, quint32(kvd.size()));
    put64(bytes, 0);                          // no supercompression global data
    put64(bytes, 0);
    for (int i = 0; i < count; ++i) {
        put64(bytes, quint64(offsets[i]));
        put64(bytes, quint64(stored[i].size()));
        put64(bytes, quint64(levels[i].data.size()));
    }
    bytes.append(dfd);
    bytes.append(kvd);
    for (int i = count - 1; i >= 0; --i) {
        while (bytes.size() < offsets[i])
            bytes.append('\0');
        bytes.append(stored[i]);
    }
    error.clear();
    return true;
}

bool KtxDocument::write(const QString &path, QString &error, const WriteOptions &options) const {
    QByteArray bytes;
    if (!serialize(bytes, error, options))
        return false;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return fail(error, file.errorString());
    if (file.write(bytes) != bytes.size()) {
        file.cancelWriting();
        return fail(error, file.errorString());
    }
    if (!file.commit())
        return fail(error, file.errorString());
    error.clear();
    return true;
}

bool KtxDocument::decode(int index, int components, QByteArray &pixels, QString &error) const {
    if (index < 0 || index >= levels.size() || (components != 3 && components != 4))
        return fail(error, "No such level.");
    const KtxLevel &level = levels[index];
    const qsizetype texels = qsizetype(level.width) * level.height;
    pixels.resize(texels * components);
    auto *out = reinterpret_cast<unsigned char *>(pixels.data());
    if (blocks()) {
        DxtCodec::Format codec = format == Format::Bc2 ? DxtCodec::Format::Dxt3
                                 : format == Format::Bc3 ? DxtCodec::Format::Dxt5
                                                         : DxtCodec::Format::Dxt1;
        // BC1 without alpha: a three-colour block's fourth index is black,
        // not transparent.
        const bool alpha = format != Format::Bc1Rgb && components == 4;
        if (alpha || components == 3)
            return DxtCodec::decodeInto(level.data, level.width, level.height, codec, components == 4,
                                        out, pixels.size(), error);
        QByteArray rgb;
        if (!DxtCodec::decode(level.data, level.width, level.height, codec, false, rgb, error))
            return false;
        const auto *in = reinterpret_cast<const unsigned char *>(rgb.constData());
        for (qsizetype t = 0; t < texels; ++t) {
            *out++ = in[t * 3];
            *out++ = in[t * 3 + 1];
            *out++ = in[t * 3 + 2];
            *out++ = 255;
        }
        return true;
    }
    const auto *in = reinterpret_cast<const unsigned char *>(level.data.constData());
    const int stride = format == Format::Rgb8 ? 3 : 4;
    const bool bgra = format == Format::Bgra8;
    for (qsizetype t = 0; t < texels; ++t) {
        const unsigned char *p = in + t * stride;
        *out++ = bgra ? p[2] : p[0];
        *out++ = p[1];
        *out++ = bgra ? p[0] : p[2];
        if (components == 4)
            *out++ = stride == 4 ? p[3] : 255;
    }
    error.clear();
    return true;
}

bool KtxDocument::fromDds(const DdsDocument &dds, KtxDocument &ktx, QString &reason) {
    if (!dds.warnings.isEmpty()) {
        reason = dds.warnings.join(' ');
        return false;
    }
    if (dds.firstLevel != 0 || dds.levels.size() != dds.fileLevels) {
        reason = "Not every level was read.";
        return false;
    }
    KtxDocument out;
    out.width = dds.width;
    out.height = dds.height;
    out.fileLevels = int(dds.levels.size());
    int components = 0;
    if (dds.blocks()) {
        switch (dds.blockFormat) {
        case DxtCodec::Format::Dxt1: out.format = dds.dxt1Transparent() ? Format::Bc1Rgba : Format::Bc1Rgb; break;
        case DxtCodec::Format::Dxt3: out.format = Format::Bc2; break;
        case DxtCodec::Format::Dxt5: out.format = Format::Bc3; break;
        default:
            reason = "Premultiplied alpha (DXT2, DXT4) has no KTX2 format here.";
            return false;
        }
    } else {
        components = dds.alphaMask ? 4 : 3;
        out.format = components == 4 ? Format::Rgba8 : Format::Rgb8;
    }
    for (int i = 0; i < dds.levels.size(); ++i) {
        KtxLevel level;
        level.width = dds.levels[i].width;
        level.height = dds.levels[i].height;
        if (components == 0) {
            level.data = dds.levels[i].data;
        } else {
            QString error;
            if (!dds.decode(i, components, level.data, error)) {
                reason = error;
                return false;
            }
        }
        out.levels.append(std::move(level));
    }
    ktx = std::move(out);
    reason.clear();
    return true;
}
