# Task 16 - TSRE's fonts: kerning, fallback, italic, a wider set

Status: the user's go 2026-12-03 ("I would do those code fixes, including
this modern kerning format. Suggested fonts sound well ... Suggestion for
thick led board font is good, one condensed font seems too condensed for me
but if thats an option, may stay"); built on `feature/fonts` (worktree
`../TSRE5vc-fonts`); merged into main d5645e8a (2026-12-03).

## Why

The font research of 2026-12-03 (the work folder `~/fonts-research`: the
research, and previews TSRE drew with display-render) found, in TSRE's own
drawing:
- **No text is kerned.** TSRE kerned from a font's legacy `kern` table only
  (Qt reads no other), and fonts keep their kerning in GPOS today: Noto Sans,
  TSRE's UI font, has none in `kern`.
- **Italic text is not drawn.** RmlUi picks a face of the style asked only;
  TSRE ships no italic face, so `font-style: italic` text draws nothing ("No
  font face defined").
- **Glyphs with overlapping contours have holes.** `QRawFont::pathForGlyph`
  gives its outline even-odd; fonts mean the nonzero rule. Few glyphs of the
  set: Å in Noto Sans and Liberation (2 to 4 % of their ink lost), DINish
  Bold's Ŧ (10 %), 98 of Noto Emoji's pictograms (1 to 5 %); a font built
  of overlapping parts loses much more (Handjet 74 %). (The research's first
  count, Noto Sans' hyphen 13 %, was a measuring error: 8-bit images' row
  padding read as ink.)
- **No fallback faces.** Characters a document's font lacks (Noto Sans has
  no arrows, no pictograms) draw as boxes unless the document names a font
  that has them.
- **Four faces only** (Noto Sans and Noto Sans Mono): MaSzyna's screens use
  Arial (162 times in the pack's screen scripts), Verdana (107), Times (99),
  Pixellari (33); displays want segment, dot matrix, VGA and DIN lettering.

## Design

### Kerning: GPOS first, the legacy table otherwise
- A face's GPOS table read once as it loads (`Rml::QtFonts::GposKerning`):
  the lookups of every `kern` feature, each once, in the lookup list's
  order; their pair adjustments (format 1, glyph pairs; format 2, class
  pairs; in extension lookups too). A pair's kerning: each lookup's first
  subtable that applies, the lookups added up; the first glyph's x advance
  adjustment, scaled from font units to the face's pixel size.
- A face with a GPOS `kern` feature is kerned from it only; one without, from
  its legacy `kern` table as before (through Qt); never both (fonts carrying
  both, Liberation and DejaVu, have the same pairs in each).
- Why the legacy table stays (the user asked 2026-12-03 whether it is still
  needed): every font of TSRE's set that has a `kern` table has GPOS too,
  but older fonts content may bring (Arial, Arial Narrow, Franklin Gothic,
  LcdD in MaSzyna's pack) have only `kern`. Keeping it is the old code path.
- Not read: contextual kerning (chained lookups, Noto Sans has one), marks
  positioned by GPOS (accents built from marks, as some fonts' Polish
  letters are), the second glyph's placement. RmlUi asks pairs only.

### Glyph outlines filled by the nonzero rule
`QtFonts::glyphImage`: the outline's fill rule set to winding before it is
filled.

### Fallback faces
`appdata/<version>/ui/fonts/fallback`: loaded as RmlUi's fallback faces
(after the folder's own fonts), in their files' name order: DejaVu Sans
(arrows, symbols, Greek and Cyrillic for fonts without), then Noto Emoji's
subset (pictograms). A fallback face is also its family's face for documents
naming it.

### Italic: real or slanted
- Noto Sans' italic and bold italic shipped.
- A family loaded without an italic face gets its upright faces again as its
  italic, slanted 12 degrees (FreeType's oblique; browsers make an italic
  that way too): `Runtime::slantItalics`, after the folder's fonts; the
  slanted copies are loaded from memory while a `QtFonts::Slanted` lives,
  which marks the faces made. The same advances as the upright faces.

### The set (the research's, the user's 2026-12-03)
Liberation Sans and Serif (regular, bold), DejaVu Sans (subset; regular as
a fallback face, bold), Noto Sans italic and bold italic, DINish and DINish
Condensed (regular, bold; the user: the condensed one "seems too condensed
for me but if thats an option, may stay"; DINish has no semi-condensed
width), DSEG7 Classic (regular, bold), DSEG14 Classic, Doto black (the user:
"thick led board font is good"), PxPlus IBM VGA 8x16 (CC BY-SA 4.0: credited
in the About window), Pixellari, Noto Emoji (subset, a fallback face). Their
sources, versions, checksums and licences: the folder's `README.md`.

## Built (2026-12-03)

- `src/tsre/ui/RmlQtFonts.h` (new): `QtFonts::Slanted`, `Slant`,
  `glyphImage`, `GposKerning`; `RmlQtFontInterface.cpp`: their code, each
  face's GPOS kerning, legacy table flag, slant and printable ASCII glyphs
  (RmlUi asks every pair of those as a face is made at a size).
- `Ui::Runtime`: the `fallback` folder; `loadFont` keeps each font's family,
  style and weight; `slantItalics`.
- The fonts (5.3 MB with Noto's four of before), their licences and
  `README.md`; the About window's fonts line (both catalogues).
- `GetFaceVariations` no longer opens the font only to check it (an open
  costs Qt about a millisecond; `LoadFace` opens it and tells when Qt
  cannot read it): loading the UI's fonts takes 60 ms (Release, this box;
  42 faces, the 19 slanted copies 17 ms of it) instead of 95.

## Checked (2026-12-03)

- rmlui 50 (+5): Noto Sans kerned from GPOS (AVAVAVAV at 40 px 186 px,
  unkerned 200); Liberation Sans kerned once (195 px, the same as its copy
  with the GPOS table hidden, kerned by its legacy table; unkerned 216);
  italic text drawn (Noto Sans' own, slanted Noto Sans Mono and Liberation
  Sans with their upright advances); arrows and a bicycle in Noto Sans text
  from the fallback faces; DINish Bold's Ŧ filled whole (87,266 against
  even-odd's 78,776), a slanted l leaning; a GPOS table cut short and a
  file that is no font handled. The missing-glyph check now uses U+4E00
  (DejaVu Sans has the snowman it used).
- displays 107 on QRhi's OpenGL and Vulkan; built all; ctest 11/11; the app
  suites as main's (131 of 163, the other 32 need content, arguments or an
  environment).
- Our documents (the 74 display-render case files and the 9 examples, GL
  and QRhi): 719 of 2,518 pictures changed, all with Noto Sans text (the
  kerning; Noto Sans Mono has no pairs: unchanged). Looked at: the same
  layouts, text slightly tighter, nothing overflowing (the Impuls boot
  log, the Aksel timetable, the EN71AKS screens). Three EN57AKL alarm
  pictures changed in QRhi only, by one pixel.
- A sheet drawn by display-render with the branch's fonts (the work
  folder's `preview/docs/branch.rml`): kerning, arrows and pictograms in
  Noto Sans text, Noto Sans' italic and the slanted ones; GL and QRhi the
  same, byte for byte.

## Notes

- `♿` and `⚠` come from DejaVu Sans (the first fallback face, text style);
  a document wanting Noto Emoji's pictogram names `font-family: "Noto
  Emoji"`.
- A slanted copy holds its own copy of the font's bytes (as every face
  does): about 3.9 MB more memory for the 19.
- A content font folder (`DISPLAYS/FONTS`, later) would load its fonts the
  same way and call `slantItalics` again; a real italic loaded after a
  family's slanted one would be refused as a duplicate.
