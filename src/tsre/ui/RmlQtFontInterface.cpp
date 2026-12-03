/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

// RmlUi's font engine on Qt's fonts (task scripting 01): the functions of
// RmlUi's FreeType interface (thirdparty/rmlui, FreeTypeInterface.h) written
// with QRawFont, so TSRE needs no FreeType library. Built into tsre_rmlui in
// place of RmlUi's own file. Glyphs are filled from their outlines by Qt's
// rasteriser: the same pixels on every system, without hinting. One face a
// file (the first of a collection), no variable font instances. Kerning
// (task scripting 16): the GPOS table's pairs, else the legacy 'kern'
// table's (through Qt), never both.

#include "RmlQtFonts.h"

#include <FontEngineDefault/FreeTypeInterface.h>
#include <RmlUi/Core/Log.h>

#include <QPainter>
#include <QPainterPath>
#include <QTransform>
#include <QtGlobal>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace Rml {

namespace QtFonts {

namespace {

int slantedLoads = 0;

// Big-endian reads, 0 outside the table (a damaged font kerns nothing).
quint16 u16(const QByteArray &t, qsizetype at) {
    if (at < 0 || at + 2 > t.size())
        return 0;
    const auto *p = reinterpret_cast<const uchar *>(t.constData()) + at;
    return quint16((p[0] << 8) | p[1]);
}

quint32 u32(const QByteArray &t, qsizetype at) {
    return (quint32(u16(t, at)) << 16) | u16(t, at + 2);
}

// A glyph's index in a coverage table; -1: not covered.
int coverageIndex(const QByteArray &t, qsizetype coverage, quint16 glyph) {
    const quint16 format = u16(t, coverage);
    int low = 0, high = int(u16(t, coverage + 2)) - 1;
    while (low <= high) {
        const int middle = (low + high) / 2;
        if (format == 1) {
            const quint16 at = u16(t, coverage + 4 + middle * 2);
            if (at == glyph)
                return middle;
            if (at < glyph)
                low = middle + 1;
            else
                high = middle - 1;
        } else if (format == 2) {
            const qsizetype range = coverage + 4 + middle * 6;
            const quint16 start = u16(t, range), end = u16(t, range + 2);
            if (glyph < start)
                high = middle - 1;
            else if (glyph > end)
                low = middle + 1;
            else
                return u16(t, range + 4) + (glyph - start);
        } else {
            return -1;
        }
    }
    return -1;
}

// A glyph's class in a class definition table (0 when it lists none).
int glyphClass(const QByteArray &t, qsizetype classes, quint16 glyph) {
    const quint16 format = u16(t, classes);
    if (format == 1) {
        const quint16 start = u16(t, classes + 2), count = u16(t, classes + 4);
        return glyph >= start && glyph - start < count ? u16(t, classes + 6 + (glyph - start) * 2) : 0;
    }
    if (format != 2)
        return 0;
    int low = 0, high = int(u16(t, classes + 2)) - 1;
    while (low <= high) {
        const int middle = (low + high) / 2;
        const qsizetype range = classes + 4 + middle * 6;
        const quint16 start = u16(t, range), end = u16(t, range + 2);
        if (glyph < start)
            high = middle - 1;
        else if (glyph > end)
            low = middle + 1;
        else
            return u16(t, range + 4);
    }
    return 0;
}

int valueSize(quint16 format) {
    return 2 * qPopulationCount(quint16(format & 0xff));
}

// A value record's x advance (after its x and y placements, if any).
int xAdvance(const QByteArray &t, qsizetype record, quint16 format) {
    return (format & 0x0004) != 0 ? qint16(u16(t, record + 2 * qPopulationCount(quint16(format & 0x0003)))) : 0;
}

// The pair's adjustment by one pair adjustment subtable; false where the
// subtable does not apply (the next one is tried).
bool pairValue(const QByteArray &t, qsizetype subtable, quint16 left, quint16 right, int &value) {
    const int covered = coverageIndex(t, subtable + u16(t, subtable + 2), left);
    if (covered < 0)
        return false;
    const quint16 format1 = u16(t, subtable + 4), format2 = u16(t, subtable + 6);
    const int size1 = valueSize(format1), size2 = valueSize(format2);
    switch (u16(t, subtable)) {
    case 1: {
        if (covered >= u16(t, subtable + 8))
            return false;
        const qsizetype set = subtable + u16(t, subtable + 10 + covered * 2);
        const int record = 2 + size1 + size2;
        int low = 0, high = int(u16(t, set)) - 1;
        while (low <= high) {
            const int middle = (low + high) / 2;
            const qsizetype at = set + 2 + qsizetype(middle) * record;
            const quint16 second = u16(t, at);
            if (second == right) {
                value = xAdvance(t, at + 2, format1);
                return true;
            }
            if (second < right)
                low = middle + 1;
            else
                high = middle - 1;
        }
        return false;
    }
    case 2: {
        const int class1 = glyphClass(t, subtable + u16(t, subtable + 8), left);
        const int class2 = glyphClass(t, subtable + u16(t, subtable + 10), right);
        const int count1 = u16(t, subtable + 12), count2 = u16(t, subtable + 14);
        if (class1 >= count1 || class2 >= count2)
            return false;
        value = xAdvance(t, subtable + 16 + (qsizetype(class1) * count2 + class2) * (size1 + size2), format1);
        return true;
    }
    default:
        return false;
    }
}

}

Slanted::Slanted() {
    ++slantedLoads;
}

Slanted::~Slanted() {
    --slantedLoads;
}

QImage glyphImage(const QRawFont &font, quint32 index, bool slanted, QPoint &topLeft) {
    QPainterPath path = font.pathForGlyph(index);
    if (slanted)
        path = QTransform(1.0, 0.0, -Slant, 1.0, 0.0, 0.0).map(path);
    path.setFillRule(Qt::WindingFill);
    const QRectF bounds = path.boundingRect();
    if (path.isEmpty() || bounds.width() <= 0 || bounds.height() <= 0)
        return {};
    // Whole pixels around the outline; y grows down from the baseline.
    const int left = int(std::floor(bounds.left()));
    const int top = int(std::floor(bounds.top()));
    QImage image(int(std::ceil(bounds.right())) - left, int(std::ceil(bounds.bottom())) - top,
                 QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(-left, -top);
    painter.fillPath(path, Qt::white);
    painter.end();
    topLeft = QPoint(left, top);
    return image;
}

bool GposKerning::load(const QByteArray &gpos) {
    table = gpos;
    lookups.clear();
    if (u16(table, 0) != 1)
        return false;
    const qsizetype features = u16(table, 6), lookupList = u16(table, 8);
    if (features == 0 || lookupList == 0)
        return false;
    // Every 'kern' feature's lookups (each script's and language's), each
    // once, in the lookup list's order: as a shaper applies them.
    std::vector<int> indexes;
    const int featureCount = u16(table, features);
    for (int i = 0; i < featureCount; ++i) {
        const qsizetype record = features + 2 + qsizetype(i) * 6;
        if (record + 6 > table.size() || std::memcmp(table.constData() + record, "kern", 4) != 0)
            continue;
        const qsizetype feature = features + u16(table, record + 4);
        const int count = u16(table, feature + 2);
        for (int j = 0; j < count; ++j)
            indexes.push_back(u16(table, feature + 4 + j * 2));
    }
    std::sort(indexes.begin(), indexes.end());
    indexes.erase(std::unique(indexes.begin(), indexes.end()), indexes.end());
    const int lookupCount = u16(table, lookupList);
    for (int index : indexes) {
        if (index >= lookupCount)
            continue;
        const qsizetype lookup = lookupList + u16(table, lookupList + 2 + index * 2);
        const quint16 type = u16(table, lookup);
        const int subtableCount = u16(table, lookup + 4);
        std::vector<int> subtables;
        for (int k = 0; k < subtableCount; ++k) {
            qsizetype subtable = lookup + u16(table, lookup + 6 + k * 2);
            // An extension: its pair adjustment further on (32-bit offset).
            if (type == 9) {
                if (u16(table, subtable) != 1 || u16(table, subtable + 2) != 2)
                    continue;
                subtable += qsizetype(u32(table, subtable + 4));
            } else if (type != 2) {
                break;
            }
            if (subtable > 0 && subtable < table.size())
                subtables.push_back(int(subtable));
        }
        if (!subtables.empty())
            lookups.push_back(std::move(subtables));
    }
    return !lookups.empty();
}

int GposKerning::value(quint16 left, quint16 right) const {
    // Each lookup's first subtable that applies; the lookups add up.
    int total = 0;
    for (const std::vector<int> &subtables : lookups)
        for (int subtable : subtables) {
            int value = 0;
            if (pairValue(table, subtable, left, right, value)) {
                total += value;
                break;
            }
        }
    return total;
}

}

namespace {

constexpr char32_t AsciiFirst = 32, AsciiLast = 126;

struct Face {
    QByteArray data;
    // At the size last set.
    QRawFont font;
    int size = 0;
    // A family's italic made from this upright face (QtFonts::Slanted).
    bool slanted = false;
    QtFonts::GposKerning gpos;
    bool legacyKerning = false;
    // Printable ASCII's glyphs: RmlUi asks every pair's kerning of them.
    std::array<quint32, AsciiLast - AsciiFirst + 1> ascii{};
};

Face *faceOf(FontFaceHandleFreetype handle) {
    return reinterpret_cast<Face *>(handle);
}

bool setSize(Face *face, int size) {
    if (size > 0 && face->size != size) {
        face->font.setPixelSize(size);
        face->size = size;
    }
    return face->font.isValid();
}

quint32 glyphIndex(const QRawFont &font, Character character) {
    const char32_t code = char32_t(character);
    if (!font.supportsCharacter(uint(code)))
        return 0;
    const QList<quint32> indexes = font.glyphIndexesForString(QString::fromUcs4(&code, 1));
    return indexes.isEmpty() ? 0 : indexes.first();
}

quint32 glyphOf(const Face *face, Character character) {
    const char32_t code = char32_t(character);
    return code >= AsciiFirst && code <= AsciiLast ? face->ascii[code - AsciiFirst] : glyphIndex(face->font, character);
}

bool buildGlyph(const Face *face, Character character, FontGlyphMap &glyphs) {
    const quint32 index = glyphOf(face, character);
    if (index == 0)
        return false;
    auto result = glyphs.emplace(character, FontGlyph{});
    if (!result.second)
        return false;
    FontGlyph &glyph = result.first->second;
    const QList<QPointF> advances = face->font.advancesForGlyphIndexes(QList<quint32>{index});
    glyph.advance = advances.isEmpty() ? 0 : qRound(advances.first().x());

    QPoint topLeft;
    const QImage image = QtFonts::glyphImage(face->font, index, face->slanted, topLeft);
    if (image.isNull())
        return true;
    const int width = image.width(), height = image.height();
    glyph.bearing = Vector2i(topLeft.x(), -topLeft.y());
    glyph.bitmap_dimensions = Vector2i(width, height);
    glyph.color_format = ColorFormat::A8;
    glyph.bitmap_owned_data.reset(new byte[size_t(width) * size_t(height)]);
    for (int y = 0; y < height; ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        byte *alpha = glyph.bitmap_owned_data.get() + size_t(y) * size_t(width);
        for (int x = 0; x < width; ++x)
            alpha[x] = byte(qAlpha(line[x]));
    }
    glyph.bitmap_data = glyph.bitmap_owned_data.get();
    return true;
}

// A box outline for characters the face does not have (as RmlUi's own).
void addReplacement(int size, FontGlyphMap &glyphs) {
    if (glyphs.find(Character::Replacement) != glyphs.end())
        return;
    FontGlyph glyph;
    glyph.bitmap_dimensions = {size / 3, (size * 2) / 3};
    glyph.advance = glyph.bitmap_dimensions.x + 2;
    glyph.bearing = {1, glyph.bitmap_dimensions.y};
    glyph.bitmap_owned_data.reset(new byte[size_t(glyph.bitmap_dimensions.x) * size_t(glyph.bitmap_dimensions.y)]);
    glyph.bitmap_data = glyph.bitmap_owned_data.get();
    for (int y = 0; y < glyph.bitmap_dimensions.y; ++y) {
        for (int x = 0; x < glyph.bitmap_dimensions.x; ++x) {
            const bool edge = x < 1 || x >= glyph.bitmap_dimensions.x - 1 || y < 1 || y >= glyph.bitmap_dimensions.y - 1;
            glyph.bitmap_owned_data[size_t(y * glyph.bitmap_dimensions.x + x)] = edge ? 0xdd : 0;
        }
    }
    glyphs[Character::Replacement] = std::move(glyph);
}

}

bool FreeType::Initialise() {
    return true;
}

void FreeType::Shutdown() {
}

// No variations read (one face a file). Not opened here: LoadFace opens the
// font and tells when Qt cannot read it (an open costs about a millisecond,
// task scripting 16's 42 faces).
bool FreeType::GetFaceVariations(Span<const byte> data, Vector<FaceVariation> &, int) {
    return data.size() > 0;
}

FontFaceHandleFreetype FreeType::LoadFace(Span<const byte> data, const String &source, int faceIndex, int) {
    if (faceIndex != 0)
        Log::Message(Log::LT_WARNING, "Only the first face of %s is read (Qt's fonts).", source.c_str());
    Face *face = new Face;
    face->data = QByteArray(reinterpret_cast<const char *>(data.data()), qsizetype(data.size()));
    face->font.loadFromData(face->data, 16, QFont::PreferNoHinting);
    face->size = 16;
    if (!face->font.isValid()) {
        Log::Message(Log::LT_ERROR, "Qt cannot read the font face in %s.", source.c_str());
        delete face;
        return 0;
    }
    face->slanted = QtFonts::slantedLoads > 0;
    face->gpos.load(face->font.fontTable("GPOS"));
    face->legacyKerning = !face->font.fontTable("kern").isEmpty();
    for (char32_t code = AsciiFirst; code <= AsciiLast; ++code)
        face->ascii[code - AsciiFirst] = glyphIndex(face->font, Character(code));
    return reinterpret_cast<FontFaceHandleFreetype>(face);
}

bool FreeType::ReleaseFace(FontFaceHandleFreetype handle) {
    delete faceOf(handle);
    return true;
}

void FreeType::GetFaceStyle(FontFaceHandleFreetype handle, String *family, Style::FontStyle *style,
                            Style::FontWeight *weight) {
    const Face *face = faceOf(handle);
    const QRawFont &font = face->font;
    if (family)
        *family = font.familyName().toStdString();
    if (style)
        *style = font.style() == QFont::StyleNormal && !face->slanted ? Style::FontStyle::Normal
                                                                       : Style::FontStyle::Italic;
    if (weight)
        *weight = font.weight() > 0 ? Style::FontWeight(font.weight()) : Style::FontWeight::Normal;
}

bool FreeType::InitialiseFaceHandle(FontFaceHandleFreetype handle, int size, FontGlyphMap &glyphs, FontMetrics &metrics,
                                    bool loadDefaultGlyphs) {
    Face *face = faceOf(handle);
    metrics.size = size;
    if (!setSize(face, size))
        return false;
    const QRawFont &font = face->font;
    if (loadDefaultGlyphs) {
        glyphs.reserve(128);
        for (char32_t code = AsciiFirst; code <= AsciiLast; ++code)
            buildGlyph(face, Character(code), glyphs);
    }
    addReplacement(size, glyphs);

    metrics.ascent = float(font.ascent());
    metrics.descent = float(font.descent());
    metrics.line_spacing = float(font.ascent() + font.descent() + font.leading());
    metrics.underline_position = float(font.underlinePosition());
    metrics.underline_thickness = std::max(float(font.lineThickness()), 1.0f);
    metrics.x_height = font.xHeight() > 0 ? float(font.xHeight()) : 0.5f * metrics.line_spacing;
    metrics.has_ellipsis = font.supportsCharacter(uint(0x2026));
    return true;
}

bool FreeType::AppendGlyph(FontFaceHandleFreetype handle, int size, Character character, FontGlyphMap &glyphs) {
    Face *face = faceOf(handle);
    return setSize(face, size) && buildGlyph(face, character, glyphs);
}

int FreeType::GetKerning(FontFaceHandleFreetype handle, int size, Character lhs, Character rhs) {
    Face *face = faceOf(handle);
    // Size 0: the size last set.
    if (!setSize(face, size))
        return 0;
    const quint32 left = glyphOf(face, lhs), right = glyphOf(face, rhs);
    if (left == 0 || right == 0)
        return 0;
    if (!face->gpos.empty()) {
        const int units = face->gpos.value(quint16(left), quint16(right));
        return units == 0 ? 0 : qRound(units * face->font.pixelSize() / face->font.unitsPerEm());
    }
    if (!face->legacyKerning)
        return 0;
    const QList<quint32> pair{left, right};
    const QList<QPointF> plain = face->font.advancesForGlyphIndexes(pair, QRawFont::SeparateAdvances);
    const QList<QPointF> kerned = face->font.advancesForGlyphIndexes(pair, QRawFont::KernedAdvances);
    if (plain.size() != 2 || kerned.size() != 2)
        return 0;
    return qRound(kerned[0].x() - plain[0].x());
}

bool FreeType::HasKerning(FontFaceHandleFreetype handle) {
    const Face *face = faceOf(handle);
    return !face->gpos.empty() || face->legacyKerning;
}

}
