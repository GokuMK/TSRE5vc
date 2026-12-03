# Fonts of TSRE's own documents

Noto Sans regular, bold, italic and bold italic, version 2.015 (unhinted TrueType: TSRE draws
glyphs from their outlines), from the Noto project's release
https://github.com/notofonts/latin-greek-cyrillic/releases/tag/NotoSans-v2.015
(`NotoSans-v2.015.zip`, SHA-256
`0c34df072a3fa7efbb7cbf34950e1f971a4447cffe365d3a359e2d4089b958f5`; the
italics added 2026-12-03, task scripting 16: `NotoSans-Italic.ttf`
`678288f868807d4d64a6f3b51466871d117d915780381ce9d0ed4b3bcbd06d37`,
`NotoSans-BoldItalic.ttf`
`3d367743f371f28671d2764e911a53d7c20ec9b6aa8791d059e7090389fc52a5`). Latin
(Polish included), Greek and Cyrillic. SIL Open Font License 1.1, see
`OFL.txt`.

Noto Sans Mono regular and bold, version 2.014 (unhinted TrueType), from
https://github.com/notofonts/latin-greek-cyrillic/releases/tag/NotoSansMono-v2.014
(`NotoSansMono-v2.014.zip`, SHA-256
`090cf6c5e03f337a755630ca888b1fef463e64ae7b33ee134e9309c05f978732`;
`NotoSansMono-Regular.ttf`
`87f8ce0522a6c99b743ee5fc75b4073cfdd575639119672828b7b9944b65b4f4`,
`NotoSansMono-Bold.ttf`
`1100772b2f79c102402a1011df5e2226517d0f40ac553a25fb12fdbad8c11b85`). Every
glyph 0.6 em wide: displays lay text out on a character grid (an LCD's
modules). The same copyright and licence as Noto Sans' (`OFL.txt`, the
same text in both releases).

Every font file in this folder is loaded when the UI starts; those in
`fallback` are fallback faces as well: a character a document's font lacks
(an arrow, a pictogram) is drawn from them, in their files' name order. A
family without an italic face gets its upright faces slanted as its italic.

## Added 2026-12-03 (task scripting 16)

Unchanged files unless said; each licence beside them.

- **Liberation Sans and Liberation Serif**, regular and bold, version 2.1.5:
  Arial's and Times New Roman's metrics (MaSzyna's screens use those), from
  https://github.com/liberationfonts/liberation-fonts/releases/tag/2.1.5
  (`liberation-fonts-ttf-2.1.5.tar.gz`, SHA-256
  `7191c669bf38899f73a2094ed00f7b800553364f90e2637010a69c0e268f25d0`). SIL
  Open Font License 1.1, Reserved Font Name "Liberation":
  `LICENSE-Liberation.txt`.
- **DejaVu Sans** regular (`fallback/DejaVuSans.ttf`) and bold, version
  2.37: Verdana's stand-in, arrows and symbols, from
  https://github.com/dejavu-fonts/dejavu-fonts/releases/tag/version_2_37
  (`dejavu-fonts-ttf-2.37.zip`, SHA-256
  `7576310b219e04159d35ff61dd4a4ec4cdba4f35c00e002a136f00e96a908b0a`),
  subset with fontTools' `pyftsubset` to
  `U+0000-024F,U+0300-036F,U+0370-03FF,U+0400-04FF,U+1E00-1EFF,U+2000-206F,U+20A0-20CF,U+2100-214F,U+2150-218F,U+2190-21FF,U+2200-22FF,U+2300-23FF,U+2460-24FF,U+2500-25FF,U+2600-26FF,U+2700-27BF,U+27F0-27FF,U+2900-297F,U+2B00-2BFF`
  (Latin, Greek, Cyrillic, punctuation, arrows, symbols; its kerning in
  GPOS). Bitstream Vera and Arev licences, DejaVu's changes public domain:
  `LICENSE-DejaVu.txt`.
- **DINish and DINish Condensed**, regular and bold, version 4.007: DIN 1451
  (Mittelschrift and Engschrift), from
  https://github.com/playbeing/dinish/releases/tag/v4.007
  (`dinish-ttf.zip`, SHA-256
  `a75d47e600aa9e522da59f760c269aad617b097f9eb11c9be41c1b357f9d2b3d`). SIL
  Open Font License 1.1: `OFL-DINish.txt` (the repository's).
- **DSEG7 Classic** regular and bold, **DSEG14 Classic** regular, version
  0.46: 7- and 14-segment readouts (`8` and `~` light every segment, `!` is
  a blank digit), from https://github.com/keshikan/DSEG/releases/tag/v0.46
  (`fonts-DSEG_v046.zip`, SHA-256
  `a6c2f43520971ca8067262e78d49025e605f749bf716ec5394bad9a0ee1c238c`). SIL
  Open Font License 1.1, Reserved Font Name "DSEG": `OFL-DSEG.txt`.
- **Doto** black, version 1.000: a 5 x 7 dot matrix (LED boards), Google
  Fonts' static file
  https://fonts.gstatic.com/s/doto/v3/t5tJIRMbNJ6TQG7Il_EKPqP9zTnvqqGNcuvLMt1JIphFkeWez0WSvrlpgw.ttf
  (SHA-256 `e642658af4b822c3b8d4acc521b90ad3541ec1ee81d240a03117a17ebb4b0cd7`).
  SIL Open Font License 1.1: `OFL-Doto.txt`.
- **PxPlus IBM VGA 8x16**, The Ultimate Oldschool PC Font Pack v2.2 by
  VileR (https://int10h.org/oldschool-pc-fonts/): VGA and DOS screens,
  from `oldschool_pc_font_pack_v2.2_linux.zip` (SHA-256
  `b30dc3ecc9931ad2dd8be7517dd01813c8834a1911b582ab7643191b41a3d759`),
  folder `ttf - Px (pixel outline)`. Creative Commons Attribution-ShareAlike
  4.0: `LICENSE-PxPlus.txt`; credited in TSRE's About window.
- **Pixellari**, version 1.000, by Zacchary Dempsey-Plante: the pixel font
  MaSzyna's screens use, from https://github.com/zedseven/Pixellari (commit
  d87397e16539b7031a0a13ecd5735a0ad0585cf3, SHA-256
  `fd608a2691efddc987dc8040b45d08f6ea2e9e7637d28a9bbc9703ce89d9a9d3`). SIL
  Open Font License 1.1: `OFL-Pixellari.txt`.
- **Noto Emoji** (`fallback/NotoEmoji-Regular.ttf`), version 3.006: black
  and white pictograms, Google Fonts' static file
  https://fonts.gstatic.com/s/notoemoji/v65/bMrnmSyK7YY-MEu6aWjPDs-ar6uWaGWuob-r0jwvS-FGJCMY.ttf,
  subset with `pyftsubset --layout-features='*'` to
  `U+0020,U+00A0,U+2100-214F,U+2190-21FF,U+2300-23FF,U+2460-24FF,U+25A0-25FF,U+2600-26FF,U+2700-27BF,U+2B00-2BFF,U+1F170-1F1FF,U+1F680-1F6FF,U+1F321,U+1F374,U+1F3AB,U+1F415,U+1F4F6,U+1F50A,U+1F50B,U+1F50C,U+1F9EF,U+1F9F3`
  (transport, signs, symbols). SIL Open Font License 1.1:
  `OFL-NotoEmoji.txt`.
