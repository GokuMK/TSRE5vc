/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef TSRE_DDS_DOCUMENT_H
#define TSRE_DDS_DOCUMENT_H

#include "DxtCodec.h"
#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVector>

// A DDS file with the legacy header (no DX10): its levels as the file stores
// them, read without a GPU or a Texture (docs/tasks/textures/06-ktx2.md).
// Used by the loader (DdsLib), the tools' import (DdsLib::loadImage) and the
// texture converter.

struct DdsReadOptions {
    // A lower texture quality: the first level read is the smallest one
    // still at least 1/quality of the full size (1: the full size).
    int quality = 1;
    // Levels read from the first (0: every level the file holds).
    int levelCount = 0;
    qint64 maxBytes = 512LL * 1024 * 1024;
};

struct DdsLevel {
    int width = 0, height = 0;
    // DXT blocks, or the level's rows of pixels as stored, without padding.
    QByteArray data;
};

class DdsDocument {
  public:
    enum class Storage { Blocks, Pixels };
    Storage storage = Storage::Blocks;
    DxtCodec::Format blockFormat = DxtCodec::Format::Dxt1;
    quint32 fourCC = 0;
    // The file says it has alpha (DDPF_ALPHAPIXELS).
    bool alphaFlag = false;
    // Pixels: bits a pixel (16, 24 or 32) and the channels' masks; alphaMask
    // is 0 when the file does not say it has alpha.
    int bitCount = 0;
    quint32 redMask = 0, greenMask = 0, blueMask = 0, alphaMask = 0;
    int width = 0, height = 0;
    // Levels the header declares, and those the file holds whole.
    int declaredLevels = 1;
    int fileLevels = 1;
    // Which of the file's levels levels[0] is.
    int firstLevel = 0;
    QVector<DdsLevel> levels;
    // Read, but not as the header says (fewer levels in the file, too many
    // declared): a converter keeps such a file as it is.
    QStringList warnings;

    static bool parse(const QByteArray &bytes, DdsDocument &out, QString &error,
                      const DdsReadOptions &options = {});
    // Reads only the levels wanted (a server client's file whole, through
    // RouteFiles).
    static bool read(const QString &path, DdsDocument &out, QString &error,
                     const DdsReadOptions &options = {});

    bool blocks() const { return storage == Storage::Blocks; }
    // "DXT5 / BC3", "24-bit RGB (uncompressed)" and the like.
    QString encoding() const;
    // Bits of alpha: DXT1 1 when the file says it has alpha (else 0), DXT2/3
    // 4, DXT4/5 8, pixels their alpha mask's.
    int alphaBits() const;
    // A level as RGBA8 (components 4) or RGB8 (3), from any storage; DXT2
    // and DXT4 come out with straight alpha.
    bool decode(int index, int components, QByteArray &pixels, QString &error) const;
    // DXT1: whether a texel of any level read is transparent (a three-colour
    // block's fourth index).
    bool dxt1Transparent() const;
};

#endif
