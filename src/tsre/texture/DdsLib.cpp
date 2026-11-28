/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/texture/DdsLib.h>
#include <tsre/Game.h>
#include <tsre/fileFunctions/RouteFiles.h>
#include <cstring>

bool DdsLib::IsThread = true;

DdsLib::DdsLib() {
}

bool DdsLib::load(const QString &path, Texture &target, const DdsReadOptions &options,
                  QString &error) {
    DdsDocument doc;
    if (!DdsDocument::read(path, doc, error, options))
        return false;
    // GL formats of the blocks kept as they are; DXT2 and DXT4
    // (premultiplied) are decoded.
    int glFormat = 0;
    if (doc.blocks()) {
        switch (doc.blockFormat) {
        case DxtCodec::Format::Dxt1: glFormat = doc.dxt1Transparent() ? 0x83f1 : 0x83f0; break;
        case DxtCodec::Format::Dxt3: glFormat = 0x83f2; break;
        case DxtCodec::Format::Dxt5: glFormat = 0x83f3; break;
        default: break;
        }
    }
    const bool alpha = glFormat ? glFormat != 0x83f0 : (doc.blocks() || doc.alphaMask != 0);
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
        if (glFormat)
            content = doc.levels[i].data;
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

void DdsLib::run() {
    if (texture == nullptr)
        return;
    DdsReadOptions options;
    options.quality = Game::textureQuality;
    QString error;
    if (!load(texture->pathid, *texture, options, error)) {
        // TexLib loads the .ace of a DDS that fails, if there is one.
        texture->error = true;
        texture->missing = !RouteFiles::exists(texture->pathid);
        texture->errorMessage = error;
        texture->loaded = false;
    }
}
