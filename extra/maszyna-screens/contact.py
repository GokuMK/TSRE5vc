#!/usr/bin/env python3
"""A contact sheet of one screen across the shots of a harness run (screens.py), for reviewing its states.

    contact.py <run folder> <screen name> <sheet.png> [--crop x y w h] [--scale 0.5] [--columns 3]
               [--frames]   (the frames/ pictures instead of the shots)

<screen name> is as screens.py names it: <target part>-<script>, e.g. ekran_prawy-en63_renderer.
Needs Pillow (MaSzyna's build environment, as screens.py).
"""
import argparse
import os

from PIL import Image, ImageDraw


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    p.add_argument('run')
    p.add_argument('screen')
    p.add_argument('sheet')
    p.add_argument('--crop', type=int, nargs=4, metavar=('X', 'Y', 'W', 'H'))
    p.add_argument('--scale', type=float, default=0.5)
    p.add_argument('--columns', type=int, default=3)
    p.add_argument('--frames', action='store_true')
    a = p.parse_args()

    if a.frames:
        folder = os.path.join(a.run, 'frames', a.screen)
        items = [(name[:-4] + ' s', os.path.join(folder, name)) for name in sorted(os.listdir(folder))]
    else:
        items = []
        for label in sorted(os.listdir(a.run)):
            path = os.path.join(a.run, label, a.screen + '.png')
            if os.path.isfile(path):
                items.append((label, path))
    if not items:
        raise SystemExit('nothing for %s in %s' % (a.screen, a.run))

    tiles = []
    for label, path in items:
        img = Image.open(path).convert('RGB')
        if a.crop:
            x, y, w, h = a.crop
            img = img.crop((x, y, x + w, y + h))
        img = img.resize((max(1, int(img.width * a.scale)), max(1, int(img.height * a.scale))), Image.LANCZOS)
        tiles.append((label, img))
    tw = max(t.width for _, t in tiles)
    th = max(t.height for _, t in tiles)
    caption = 16
    cols = min(a.columns, len(tiles))
    rows = (len(tiles) + cols - 1) // cols
    sheet = Image.new('RGB', (cols * (tw + 4) + 4, rows * (th + caption + 4) + 4), (40, 40, 40))
    draw = ImageDraw.Draw(sheet)
    for i, (label, img) in enumerate(tiles):
        x = 4 + (i % cols) * (tw + 4)
        y = 4 + (i // cols) * (th + caption + 4)
        draw.text((x + 2, y + 2), label, fill=(255, 255, 160))
        sheet.paste(img, (x, y + caption))
    sheet.save(a.sheet)
    print('%d pictures: %s' % (len(tiles), a.sheet))


if __name__ == '__main__':
    main()
