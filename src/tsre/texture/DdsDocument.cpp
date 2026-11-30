/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include "DdsDocument.h"
#include <tsre/fileFunctions/RouteFiles.h>
#include <QFile>
#include <QtEndian>
#include <algorithm>
#include <cstring>

namespace {

constexpr qint64 HeaderBytes = 128;
constexpr quint32 FourCcDx10 = 0x30315844;

quint32 word(const QByteArray &data, int offset) {
    return qFromLittleEndian<quint32>(data.constData() + offset);
}

bool fail(QString &error, const QString &message) {
    error = "DDS: " + message;
    return false;
}

bool validMask(quint32 mask, int bits) {
    if (!mask || (bits < 32 && (mask >> bits)))
        return false;
    while (!(mask & 1))
        mask >>= 1;
    return (mask & (mask + 1)) == 0;
}

int channel(quint32 pixel, quint32 mask) {
    if (!mask)
        return 255;
    int shift = 0;
    while (!(mask & 1)) {
        mask >>= 1;
        ++shift;
    }
    return int((quint64((pixel >> shift) & mask) * 255 + mask / 2) / mask);
}

int maskBits(quint32 mask) {
    int count = 0;
    for (; mask; mask &= mask - 1)
        ++count;
    return count;
}

int levelSide(int side, int level) {
    return std::max(1, side >> level);
}

// Where the file's whole levels are, from the end of the header, and level
// 0's stored row pitch (pixels).
struct Layout {
    QVector<qint64> offsets, sizes;
    qint64 pitch0 = 0;
};

bool readHeader(const QByteArray &header, qint64 fileSize, DdsDocument &doc, Layout &layout,
                QString &error) {
    if (header.size() < HeaderBytes || header.left(4) != "DDS " || word(header, 4) != 124 ||
        word(header, 76) != 32)
        return fail(error, "Invalid header.");
    const quint32 w = word(header, 16), h = word(header, 12);
    if (!w || !h || w > 16384 || h > 16384 || quint64(w) * h > 64 * 1024 * 1024)
        return fail(error, "Dimensions exceed 16384 per side or 64 million pixels.");
    if ((word(header, 112) & (0xfe00u | 0x200000u)) || word(header, 24) > 1)
        return fail(error, "Cubemaps and volume textures are not supported; supply a 2D texture.");
    doc = DdsDocument();
    layout = Layout();
    doc.width = int(w);
    doc.height = int(h);
    const quint32 flags = word(header, 80), fourcc = word(header, 84);
    doc.alphaFlag = (flags & 1) != 0;
    int full = 1;
    for (quint32 side = std::max(w, h); side > 1; side >>= 1)
        ++full;
    int declared = int(std::min<quint32>(std::max(1u, word(header, 28)), 1024u));
    if (declared > full) {
        doc.warnings.append(QString("The header declares %1 mipmap levels; a %2x%3 texture has %4.")
                                .arg(declared).arg(w).arg(h).arg(full));
        declared = full;
    }
    doc.declaredLevels = declared;
    if (flags & 4) {
        if (fourcc == FourCcDx10)
            return fail(error, "DX10 DDS formats are not supported (use legacy DXT1-5 or RGB DDS).");
        switch (fourcc) {
        case 0x31545844: doc.blockFormat = DxtCodec::Format::Dxt1; break;
        case 0x32545844: doc.blockFormat = DxtCodec::Format::Dxt2; break;
        case 0x33545844: doc.blockFormat = DxtCodec::Format::Dxt3; break;
        case 0x34545844: doc.blockFormat = DxtCodec::Format::Dxt4; break;
        case 0x35545844: doc.blockFormat = DxtCodec::Format::Dxt5; break;
        default: return fail(error, "Unsupported FOURCC 0x" + QString::number(fourcc, 16) + '.');
        }
        doc.storage = DdsDocument::Storage::Blocks;
        doc.fourCC = fourcc;
    } else if (flags & 0x40) {
        const quint32 bits = word(header, 88);
        if (bits != 16 && bits != 24 && bits != 32)
            return fail(error, "Only 16-, 24- and 32-bit RGB pixels are supported.");
        const quint32 r = word(header, 92), g = word(header, 96), b = word(header, 100);
        const quint32 a = (flags & 1) ? word(header, 104) : 0;
        if (!validMask(r, int(bits)) || !validMask(g, int(bits)) || !validMask(b, int(bits)) ||
            ((flags & 1) && !validMask(a, int(bits))) || (r & g) || (r & b) || (g & b) ||
            (a & (r | g | b)))
            return fail(error, "Invalid or overlapping channel masks.");
        doc.storage = DdsDocument::Storage::Pixels;
        doc.bitCount = int(bits);
        doc.redMask = r;
        doc.greenMask = g;
        doc.blueMask = b;
        doc.alphaMask = a;
        const qint64 tight = qint64(w) * (bits / 8);
        layout.pitch0 = (word(header, 8) & 8) ? qint64(word(header, 20)) : tight;
        if (layout.pitch0 < tight)
            return fail(error, "Invalid row pitch or truncated pixels.");
    } else {
        return fail(error, "Unsupported pixel format; expected RGB or DXT1-5.");
    }
    const qint64 room = fileSize - HeaderBytes;
    qint64 offset = 0;
    for (int i = 0; i < declared; ++i) {
        const int lw = levelSide(doc.width, i), lh = levelSide(doc.height, i);
        const qint64 size = doc.blocks() ? DxtCodec::byteSize(lw, lh, doc.blockFormat)
                            : i == 0     ? layout.pitch0 * lh
                                         : qint64(lw) * (doc.bitCount / 8) * lh;
        if (size <= 0 || offset + size > room)
            break;
        layout.offsets.append(offset);
        layout.sizes.append(size);
        offset += size;
    }
    if (layout.offsets.isEmpty())
        return fail(error, doc.blocks() ? "Truncated compressed pixels."
                                        : "Invalid row pitch or truncated pixels.");
    doc.fileLevels = int(layout.offsets.size());
    if (doc.fileLevels < declared)
        doc.warnings.append(QString("The file holds %1 of the %2 mipmap levels its header declares.")
                                .arg(doc.fileLevels).arg(declared));
    return true;
}

// The first level and how many, for the options.
void wantedLevels(const DdsDocument &doc, const DdsReadOptions &options, int &first, int &count) {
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

// data: the bytes from the first wanted level's offset on.
void fillLevels(DdsDocument &doc, const Layout &layout, int first, int count, const char *data) {
    doc.firstLevel = first;
    doc.levels.clear();
    doc.levels.reserve(count);
    const qint64 base = layout.offsets[first];
    for (int i = first; i < first + count; ++i) {
        DdsLevel level;
        level.width = levelSide(doc.width, i);
        level.height = levelSide(doc.height, i);
        const char *at = data + (layout.offsets[i] - base);
        const qint64 tight = qint64(level.width) * (doc.bitCount / 8);
        if (doc.blocks() || i > 0 || layout.pitch0 == tight) {
            level.data = QByteArray(at, qsizetype(layout.sizes[i]));
        } else {
            level.data.resize(qsizetype(tight * level.height));
            for (int y = 0; y < level.height; ++y)
                memcpy(level.data.data() + y * tight, at + y * layout.pitch0, size_t(tight));
        }
        doc.levels.append(std::move(level));
    }
}

} // namespace

bool DdsDocument::parse(const QByteArray &bytes, DdsDocument &out, QString &error,
                        const DdsReadOptions &options) {
    if (bytes.size() < HeaderBytes || bytes.size() > options.maxBytes)
        return fail(error, "File is truncated or exceeds the 512 MiB limit.");
    DdsDocument doc;
    Layout layout;
    if (!readHeader(bytes.left(int(HeaderBytes)), bytes.size(), doc, layout, error))
        return false;
    int first = 0, count = 0;
    wantedLevels(doc, options, first, count);
    fillLevels(doc, layout, first, count, bytes.constData() + HeaderBytes + layout.offsets[first]);
    out = std::move(doc);
    error.clear();
    return true;
}

bool DdsDocument::read(const QString &path, DdsDocument &out, QString &error,
                       const DdsReadOptions &options) {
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
    if (file.size() < HeaderBytes || file.size() > options.maxBytes)
        return fail(error, "File is truncated or exceeds the 512 MiB limit.");
    const QByteArray header = file.read(HeaderBytes);
    DdsDocument doc;
    Layout layout;
    if (!readHeader(header, file.size(), doc, layout, error))
        return false;
    int first = 0, count = 0;
    wantedLevels(doc, options, first, count);
    const int last = first + count - 1;
    const qint64 start = layout.offsets[first];
    const qint64 length = layout.offsets[last] + layout.sizes[last] - start;
    if (!file.seek(HeaderBytes + start))
        return fail(error, file.errorString());
    const QByteArray data = file.read(length);
    if (data.size() != length)
        return fail(error, "Cannot read the pixels.");
    fillLevels(doc, layout, first, count, data.constData());
    out = std::move(doc);
    error.clear();
    return true;
}

QString DdsDocument::encoding() const {
    if (!blocks())
        return QString("%1-bit %2 (uncompressed)").arg(bitCount).arg(alphaMask ? "RGBA" : "RGB");
    switch (blockFormat) {
    case DxtCodec::Format::Dxt1: return "DXT1 / BC1";
    case DxtCodec::Format::Dxt2: return "DXT2 (premultiplied)";
    case DxtCodec::Format::Dxt3: return "DXT3 / BC2";
    case DxtCodec::Format::Dxt4: return "DXT4 (premultiplied)";
    case DxtCodec::Format::Dxt5: return "DXT5 / BC3";
    }
    return QString();
}

int DdsDocument::alphaBits() const {
    if (!blocks())
        return maskBits(alphaMask);
    switch (blockFormat) {
    case DxtCodec::Format::Dxt1: return alphaFlag ? 1 : 0;
    case DxtCodec::Format::Dxt2:
    case DxtCodec::Format::Dxt3: return 4;
    case DxtCodec::Format::Dxt4:
    case DxtCodec::Format::Dxt5: return 8;
    }
    return 0;
}

bool DdsDocument::decode(int index, int components, QByteArray &pixels, QString &error) const {
    if (index < 0 || index >= levels.size() || (components != 3 && components != 4))
        return fail(error, "No such level.");
    const DdsLevel &level = levels[index];
    pixels.resize(qsizetype(level.width) * level.height * components);
    auto *out = reinterpret_cast<unsigned char *>(pixels.data());
    if (blocks())
        return DxtCodec::decodeInto(level.data, level.width, level.height, blockFormat,
                                    components == 4, out, pixels.size(), error);
    const int bytes = bitCount / 8;
    const auto *in = reinterpret_cast<const unsigned char *>(level.data.constData());
    const qsizetype texels = qsizetype(level.width) * level.height;
    if (level.data.size() < texels * bytes)
        return fail(error, "Truncated pixels.");
    for (qsizetype t = 0; t < texels; ++t) {
        quint32 pixel = 0;
        for (int c = 0; c < bytes; ++c)
            pixel |= quint32(in[t * bytes + c]) << (8 * c);
        *out++ = uchar(channel(pixel, redMask));
        *out++ = uchar(channel(pixel, greenMask));
        *out++ = uchar(channel(pixel, blueMask));
        if (components == 4)
            *out++ = uchar(channel(pixel, alphaMask));
    }
    error.clear();
    return true;
}

bool DdsDocument::dxt1Transparent() const {
    if (!blocks() || blockFormat != DxtCodec::Format::Dxt1)
        return false;
    for (const DdsLevel &level : levels)
        if (DxtCodec::dxt1HasTransparentTexel(level.data))
            return true;
    return false;
}
