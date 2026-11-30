#!/usr/bin/env python3
"""A TSRE game root for trying displays: a base root's folders linked, overlay folders laid over it (task scripting 07).

    test-root.py <new root> --base <game root> <overlay folder...>
    e.g. test-root.py /tmp/elf-root --base ~/ORTS/OR_PSK_NEW ~/maszyna-displays/elf-22we/pack ~/maszyna-displays/elf-22we/root

Each overlay folder holds files at their paths in a game root (TRAINS/TRAINSET/pkp/elf_v1/kabina_a_ks.sd,
TRAINS/TRAINSET/pkp/elf_v1/DISPLAYS/tft.rml, TRAINS/CONSISTS/x.con, ROUTES/PRUDNIK/ACTIVITIES/OPENRAILS/...). The new
root links every entry of the base root; a folder an overlay file lies in becomes a folder of its own holding links
to the base's entries (resolved: MaSzyna's dynamic/ linked into TRAINSET is followed) and the overlay's files.
Overlay files are copied, not linked: TSRE's documents may read only inside the game root, the file's real place
(a link to a pack outside it is refused); run it again after editing a pack. Nothing is written into the base root
or the content it links to. The new root must not exist yet, or be one this script made (it is made again).
"""
import os, shutil, sys

args = sys.argv[1:]
if len(args) < 3 or '--base' not in args:
    print(__doc__)
    sys.exit(1)
k = args.index('--base')
base = os.path.abspath(os.path.expanduser(args[k + 1]))
rest = args[:k] + args[k + 2:]
out = os.path.abspath(os.path.expanduser(rest[0]))
overlays = [os.path.abspath(os.path.expanduser(a)) for a in rest[1:]]
marker = os.path.join(out, '.test-root')
if os.path.lexists(out):
    if not os.path.exists(marker):
        sys.exit('%s exists and was not made by test-root.py' % out)
    shutil.rmtree(out)
os.makedirs(out)
open(marker, 'w').write('made by extra/maszyna-screens/test-root.py from %s\n' % base)
for entry in sorted(os.listdir(base)):
    os.symlink(os.path.join(base, entry), os.path.join(out, entry))


def materialize(folder, source):
    """`folder` (a link to `source`, or missing) made a real folder of links to `source`'s entries."""
    if os.path.islink(folder):
        os.unlink(folder)
    if not os.path.isdir(folder):
        os.makedirs(folder)
        if os.path.isdir(source):
            for entry in sorted(os.listdir(source)):
                os.symlink(os.path.realpath(os.path.join(source, entry)), os.path.join(folder, entry))


count = 0
for overlay in overlays:
    for top, dirs, files in os.walk(overlay):
        dirs.sort()
        rel = os.path.relpath(top, overlay)
        parts = [] if rel == '.' else rel.split(os.sep)
        here, source = out, base
        for p in parts:
            here, source = os.path.join(here, p), os.path.join(source, p)
            materialize(here, source)
        for f in sorted(files):
            target = os.path.join(here, f)
            if os.path.lexists(target):
                os.unlink(target)
            shutil.copy2(os.path.join(top, f), target)
            count += 1
print('%s: %s linked, %d overlay files' % (out, base, count))
