// CPU-only DDS import for image consumers; the renderer retains its staging API.
#include "DdsLib.h"
#include <QImage>
#include <cstring>

namespace {
int maskBits(quint32 mask) {
    int count = 0;
    for (; mask; mask &= mask - 1) ++count;
    return count;
}
}

bool DdsLib::loadImage(const QString &path, QImage &image, DdsImageInfo &info,
                       QString &error) {
    DdsDocument doc;
    DdsReadOptions options;
    options.levelCount = 1;
    if (!DdsDocument::read(path, doc, error, options))
        return false;
    QByteArray pixels;
    if (!doc.decode(0, 4, pixels, error))
        return false;
    QImage result(doc.width, doc.height, QImage::Format_RGBA8888);
    if (result.isNull()) {
        error = "DDS: Cannot allocate image.";
        return false;
    }
    const qsizetype row = qsizetype(doc.width) * 4;
    for (int y = 0; y < doc.height; ++y)
        memcpy(result.scanLine(y), pixels.constData() + y * row, size_t(row));
    DdsImageInfo resultInfo;
    resultInfo.encoding = doc.encoding();
    resultInfo.mipCount = doc.declaredLevels;
    resultInfo.fourCC = doc.fourCC;
    resultInfo.bitCount = doc.bitCount;
    resultInfo.alphaBits = doc.alphaBits();
    resultInfo.redBits = maskBits(doc.redMask);
    resultInfo.greenBits = maskBits(doc.greenMask);
    resultInfo.blueBits = maskBits(doc.blueMask);
    image = std::move(result);
    info = resultInfo;
    error.clear();
    return true;
}
