/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef RMLQTFONTS_H
#define RMLQTFONTS_H

// TSRE's own parts of RmlUi's font engine on Qt (RmlQtFontInterface.cpp,
// task scripting 16): for TSRE's UI runtime and its tests.

#include <QByteArray>
#include <QImage>
#include <QPoint>
#include <QRawFont>
#include <vector>

namespace Rml::QtFonts {

// A family's italic made from its upright faces (Ui::Runtime): while one
// lives, the faces RmlUi loads are drawn slanted. On the UI thread only.
class Slanted {
public:
    Slanted();
    ~Slanted();
    Slanted(const Slanted &) = delete;
    Slanted &operator=(const Slanted &) = delete;
};
// How far a slanted glyph leans: x moved by this share of its height above
// the baseline (12 degrees, FreeType's own oblique).
constexpr qreal Slant = 0.2126;

// A glyph as TSRE draws it, antialiased, slanted or not: its outline filled
// by the nonzero rule, as fonts are meant to be (Qt gives outlines even-odd,
// and overlapping contours, which Noto's hyphen has, would cut holes).
// `topLeft`: the image's top left in pixels from the glyph's origin, y down.
// A null image for a glyph without an outline (a space).
QImage glyphImage(const QRawFont &font, quint32 index, bool slanted, QPoint &topLeft);

// Pair kerning from a font's GPOS table: its 'kern' feature's pair
// adjustments (formats 1 and 2, extensions too), where fonts keep their
// kerning today (Noto's only there). Qt reads only the legacy 'kern' table.
class GposKerning {
public:
    // False without a 'kern' feature of pair adjustments.
    bool load(const QByteArray &gpos);
    bool empty() const { return lookups.empty(); }
    // The first glyph's advance adjusted, in font units (0: none).
    int value(quint16 left, quint16 right) const;

private:
    QByteArray table;
    // Each lookup's pair adjustment subtables (where in the table), in the
    // lookups' order.
    std::vector<std::vector<int>> lookups;
};

}

#endif // RMLQTFONTS_H
