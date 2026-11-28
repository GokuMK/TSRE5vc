/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/texture/KtxLib.h>
#include <tsre/Game.h>
#include <tsre/fileFunctions/RouteFiles.h>
#include <tsre/texture/Texture.h>
#include <QDebug>
#include <QImage>
#include <cstring>

bool KtxLib::IsThread = true;

bool KtxLib::load(const QString &path, Texture &target, const KtxReadOptions &options,
                  QString &error) {
    KtxDocument doc;
    if (!KtxDocument::read(path, doc, error, options))
        return false;
    int glFormat = 0;
    switch (doc.format) {
    case KtxDocument::Format::Bc1Rgb: glFormat = 0x83f0; break;
    case KtxDocument::Format::Bc1Rgba: glFormat = 0x83f1; break;
    case KtxDocument::Format::Bc2: glFormat = 0x83f2; break;
    case KtxDocument::Format::Bc3: glFormat = 0x83f3; break;
    default: break;
    }
    const bool alpha = doc.hasAlpha();
    const int components = alpha ? 4 : 3;
    Texture incoming;
    // A data map's (PBR) levels are prepared as data, not colour.
    incoming.data = target.data.load();
    incoming.width = doc.levels.first().width;
    incoming.height = doc.levels.first().height;
    incoming.bytesPerPixel = components;
    incoming.bpp = components * 8;
    incoming.type = alpha ? 0x1908 : 0x1907; // GL_RGBA / GL_RGB; no GL calls.
    incoming.imageSize = incoming.width * incoming.height * components;
    incoming.typk = alpha ? 1 : 0;
    for (int i = 0; i < doc.levels.size(); ++i) {
        QByteArray content;
        // RGB and RGBA pixels as they are; BGRA in RGBA order.
        if (glFormat || doc.format == KtxDocument::Format::Rgb8 || doc.format == KtxDocument::Format::Rgba8)
            content = std::move(doc.levels[i].data);
        else if (!doc.decode(i, components, content, error))
            return false;
        if (i == 0) {
            if (glFormat) {
                incoming.compressedData = std::move(content);
                incoming.compressedGLFormat = glFormat;
            } else {
                incoming.imageData = new unsigned char[size_t(content.size())];
                memcpy(incoming.imageData, content.constData(), size_t(content.size()));
                incoming.editable = true;
            }
            continue;
        }
        TextureMip mip;
        mip.width = doc.levels[i].width;
        mip.height = doc.levels[i].height;
        mip.compressedFormat = glFormat;
        mip.data = std::move(content);
        incoming.sourceMipmaps.push_back(std::move(mip));
    }
    incoming.classifyAlpha();
    // Only displayed: made ready for the GPU here, off the render thread.
    if (target.displayOnly)
        incoming.prepareForRhi();
    incoming.loaded = true;
    target.takeContentFrom(incoming);
    error.clear();
    return true;
}

void KtxLib::run() {
    if (texture == nullptr)
        return;
    KtxReadOptions options;
    options.quality = Game::textureQuality;
    QString error;
    if (!load(texture->pathid, *texture, options, error)) {
        texture->error = true;
        texture->missing = !RouteFiles::exists(texture->pathid);
        texture->errorMessage = error;
        texture->loaded = false;
        qWarning().noquote() << error << texture->pathid;
    }
}

bool KtxLib::loadImage(const QString &path, QImage &image, KtxImageInfo &info, QString &error) {
    KtxDocument doc;
    KtxReadOptions options;
    options.levelCount = 1;
    if (!KtxDocument::read(path, doc, error, options))
        return false;
    QByteArray pixels;
    if (!doc.decode(0, 4, pixels, error))
        return false;
    QImage result(doc.width, doc.height, QImage::Format_RGBA8888);
    if (result.isNull()) {
        error = "KTX2: Cannot allocate image.";
        return false;
    }
    const qsizetype row = qsizetype(doc.width) * 4;
    for (int y = 0; y < doc.height; ++y)
        memcpy(result.scanLine(y), pixels.constData() + y * row, size_t(row));
    info.encoding = doc.encoding();
    info.supercompression = KtxDocument::supercompressionName(doc.supercompression);
    info.mipCount = doc.fileLevels;
    info.alpha = doc.hasAlpha();
    image = std::move(result);
    error.clear();
    return true;
}
