/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef TSRE_KTX_DOCUMENT_H
#define TSRE_KTX_DOCUMENT_H

#include <QByteArray>
#include <QPair>
#include <QString>
#include <QVector>

class DdsDocument;

// A KTX2 file (Khronos KTX 2.0), the part TSRE uses
// (docs/tasks/textures/06-ktx2.md): a 2D texture, one layer and one face,
// BC1 to BC3 blocks or 8-bit RGB, RGBA or BGRA pixels (their sRGB twins read
// as the same), levels stored as they are, with Zstandard or zlib, or
// neither. Read without a GPU or a Texture: the loader (KtxLib), the tools'
// import and the texture converter use it.

struct KtxReadOptions {
    // A lower texture quality: the first level read is the smallest one
    // still at least 1/quality of the full size (1: the full size).
    int quality = 1;
    // Levels read from the first (0: every level the file holds).
    int levelCount = 0;
    qint64 maxBytes = 1024LL * 1024 * 1024;
};

struct KtxLevel {
    int width = 0, height = 0;
    // Blocks or pixels, unpacked.
    QByteArray data;
};

class KtxDocument {
  public:
    enum class Format { Unknown, Bc1Rgb, Bc1Rgba, Bc2, Bc3, Rgb8, Rgba8, Bgra8 };
    enum Supercompression : quint32 { None = 0, BasisLz = 1, Zstandard = 2, Zlib = 3 };

    Format format = Format::Unknown;
    // The file's vkFormat is an _SRGB one; TSRE reads it as its _UNORM twin.
    bool srgb = false;
    quint32 supercompression = None;
    int width = 0, height = 0;
    // Levels the file holds, and which of them levels[0] is.
    int fileLevels = 1;
    int firstLevel = 0;
    QVector<KtxLevel> levels;
    // The file's key/value data other than KTXorientation and KTXwriter,
    // kept for a file written again.
    QVector<QPair<QByteArray, QByteArray>> keyValues;
    // KTXwriter as read.
    QByteArray writer;

    static bool parse(const QByteArray &bytes, KtxDocument &out, QString &error,
                      const KtxReadOptions &options = {});
    // Reads only the levels wanted (a server client's file whole, through
    // RouteFiles).
    static bool read(const QString &path, KtxDocument &out, QString &error,
                     const KtxReadOptions &options = {});
    // The header alone, no levels: format, size, level count.
    static bool readInfo(const QString &path, KtxDocument &out, QString &error);
    // Whether the bytes start as a KTX2 file.
    static bool isKtx2(const QByteArray &start);

    struct WriteOptions {
        quint32 supercompression = Zstandard;
        int zstdLevel = 19;
        QByteArray writer = "TSRE5";
    };
    // Every level from 0 (firstLevel 0), each of its size.
    bool serialize(QByteArray &bytes, QString &error, const WriteOptions &options) const;
    // Written whole or not at all (a temporary file, then a rename).
    bool write(const QString &path, QString &error, const WriteOptions &options) const;

    static quint32 vkFormatOf(Format format, bool srgb);
    static Format formatOf(quint32 vkFormat, bool *srgb = nullptr);
    static bool blockFormat(Format format);
    static bool alphaFormat(Format format);
    bool blocks() const { return blockFormat(format); }
    bool hasAlpha() const { return alphaFormat(format); }
    // Bytes of one level of the format.
    static qint64 levelBytes(Format format, int width, int height);
    // "BC3 / DXT5", "RGBA8" and the like (sRGB said).
    QString encoding() const;
    static QString supercompressionName(quint32 scheme);
    // A level as RGBA8 (components 4) or RGB8 (3), from any format.
    bool decode(int index, int components, QByteArray &pixels, QString &error) const;
    // A DDS's levels as they are (docs/tasks/textures/06-ktx2.md): DXT1 as
    // BC1 without alpha when no texel of the levels is transparent, else
    // with it; DXT3 as BC2, DXT5 as BC3; pixels as RGB8, or RGBA8 with an
    // alpha channel. False, with why, for what is kept as DDS: DXT2 and DXT4
    // (premultiplied), a file read with warnings, levels missing.
    static bool fromDds(const DdsDocument &dds, KtxDocument &ktx, QString &reason);
};

#endif
