/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef KTXLIB_H
#define KTXLIB_H

#include <QThread>
#include <tsre/texture/KtxDocument.h>

class Texture;
class QImage;

struct KtxImageInfo {
    QString encoding;
    QString supercompression;
    int mipCount = 1;
    bool alpha = false;
};

// The loader of KTX2 textures over KtxDocument, as DdsLib over DdsDocument
// (docs/tasks/textures/06-ktx2.md): the file's levels kept, BC1 to BC3 as
// blocks, pixels as RGB or RGBA; a lower texture quality reads only the
// levels it keeps.
class KtxLib : public QThread {
    Q_OBJECT
  public:
    static bool IsThread;
    Texture *texture = nullptr;
    void run() override;
    static bool load(const QString &path, Texture &texture, const KtxReadOptions &options,
                     QString &error);
    // Level 0 as an image, for the tools; no Texture, no GPU.
    static bool loadImage(const QString &path, QImage &image, KtxImageInfo &info, QString &error);
};

#endif
