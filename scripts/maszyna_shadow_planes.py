#!/usr/bin/env python3
"""MaSzyna models' fake shadow planes (task maszyna 01): every mesh part of
every .e3d under the given folders, with what could tell a fake shadow from
the rest, to find a rule without false positives.

    python maszyna_shadow_planes.py ROOT [ROOT ...] [--csv parts.csv] [--all]

Per part: the file, its name, flags (0x10 opaque, 0x20 translucent, 0x0F
skin slots), its material (a texture name, `slot n`, or `colour`), vertex
count, its box in the model's space (metres, through its parents' matrices,
as E3dFile reads it), its mean normal, and the signs:

    name     the name starts with "cien", "cień" or "shadow" (lower case;
             the rule wanted is the exact name `cien`: `pierscien_lamp01`,
             a lamp's ring, must not match)
    texture  its own texture's name has "cien" or "shadow"
    plane    a flat (<= 5 cm thick), upward (mean normal y >= 0.9) mesh of
             at least 2 m^2, its top below 0.6 m

Also its parent part's name and whether it has children (hiding a part
hides its children; a parent that moves, a bogie's, moves it).

Printed: each part with a sign (all parts with --all), then counts of the
combinations, so parts named like a shadow that are no plane (a rule by name
would hit them) and planes not named so (it would miss them) stand out.
Reads the format as TSRE's src/tsre/maszyna/E3dFile.cpp: chunks SUBn (256 +
64 n bytes a record), VNTn, IDXn, TRA0/TRA1, TEX0, NAM0.
"""
import argparse
import csv
import math
import os
import re
import struct
import sys

NAME = re.compile(r'^(cien|cień|shadow)', re.IGNORECASE)
TEXTURE = re.compile(r'(cien|shadow)', re.IGNORECASE)


def chunks(data):
    out = {}
    if data[:4] != b'E3D0':
        return out
    end = min(len(data), struct.unpack_from('<I', data, 4)[0])
    at = 8
    while at + 8 <= end:
        kind = data[at:at + 4]
        size = struct.unpack_from('<I', data, at + 4)[0]
        if size < 8 or at + size > end:
            break
        out[kind] = (at + 8, size - 8)
        at += size
    return out


def find(found, prefix):
    for kind, place in found.items():
        if kind[:3] == prefix:
            return kind[3] - 48, place
    return None, None


def strings(data, place):
    # Every string, empty ones too (indices count them: TEX0's first is
    # material 0's), as E3dFile's stringTable; none after the last zero.
    start, size = place
    table = data[start:start + size].split(b'\0')
    if table and table[-1] == b'':
        table.pop()
    return [s.decode('cp1250', 'replace') for s in table]


def multiply(a, b):
    # Column major, as the file's matrices.
    return [sum(a[k * 4 + r] * b[c * 4 + k] for k in range(4)) for c in range(4) for r in range(4)]


def transform(m, p):
    return [m[r] * p[0] + m[4 + r] * p[1] + m[8 + r] * p[2] + m[12 + r] for r in range(3)]


def rotate(m, v):
    return [m[r] * v[0] + m[4 + r] * v[1] + m[8 + r] * v[2] for r in range(3)]


IDENTITY = [1.0, 0, 0, 0, 0, 1.0, 0, 0, 0, 0, 1.0, 0, 0, 0, 0, 1.0]


def parts_of(path):
    data = open(path, 'rb').read()
    found = chunks(data)
    variant, records = find(found, b'SUB')
    if records is None:
        return []
    record = 256 + 64 * variant
    count = records[1] // record
    names = strings(data, found[b'NAM0']) if b'NAM0' in found else []
    textures = strings(data, found[b'TEX0']) if b'TEX0' in found else []
    vvariant, vplace = find(found, b'VNT')
    floats = 8 + (4 if vvariant is not None and (vvariant & 3) == 2 else 0) + (4 if vvariant is not None and vvariant & 4 else 0)
    matrices = []
    for kind, size in ((b'TRA0', 4), (b'TRA1', 8)):
        if kind in found:
            start, length = found[kind]
            fmt = '<16f' if size == 4 else '<16d'
            matrices = [list(struct.unpack_from(fmt, data, start + i * 16 * size)) for i in range(length // (16 * size))]
    raw = []
    for i in range(count):
        at = records[0] + i * record
        nxt, child, kind, name, _, flags, matrix, vcount, vfirst, material = struct.unpack_from('<iiiiiIiiii', data, at)
        raw.append(dict(next=nxt, child=child, kind=kind, name=name, flags=flags, matrix=matrix,
                        vcount=vcount, vfirst=vfirst, material=material))
    # Parents first, from the first record (E3dFile's walkTree).
    world = [None] * count
    parents = [-1] * count
    stack = [(0, IDENTITY, -1)] if count else []
    seen = set()
    while stack:
        index, parent, owner = stack.pop()
        if index in seen or index >= count:
            break
        seen.add(index)
        r = raw[index]
        rest = matrices[r['matrix']] if (r['flags'] & 0xC000) and 0 <= r['matrix'] < len(matrices) else IDENTITY
        world[index] = multiply(parent, rest)
        parents[index] = owner
        if r['child'] > 0:
            stack.append((r['child'], world[index], index))
        if r['next'] > 0:
            stack.append((r['next'], parent, owner))
    out = []
    for i, r in enumerate(raw):
        if r['kind'] != 4 or r['vcount'] <= 0 or vplace is None or world[i] is None:
            continue
        name = names[r['name']] if 0 <= r['name'] < len(names) else ''
        m = r['material']
        material = (textures[m] if 0 < m < len(textures) else '?') if m > 0 else ('colour' if m == 0 else 'slot %d' % -m)
        lo, hi = [1e30] * 3, [-1e30] * 3
        normal = [0.0, 0.0, 0.0]
        for v in range(r['vfirst'], r['vfirst'] + r['vcount']):
            at = vplace[0] + v * floats * 4
            if at + 24 > vplace[0] + vplace[1]:
                break
            x, y, z, nx, ny, nz = struct.unpack_from('<6f', data, at)
            p = transform(world[i], (x, y, z))
            n = rotate(world[i], (nx, ny, nz))
            for k in range(3):
                lo[k] = min(lo[k], p[k])
                hi[k] = max(hi[k], p[k])
                normal[k] += n[k]
        length = math.sqrt(sum(c * c for c in normal)) or 1.0
        normal = [c / length for c in normal]
        size = [hi[k] - lo[k] for k in range(3)]
        area = size[0] * size[2]
        signs = []
        if NAME.match(name):
            signs.append('name')
        if m > 0 and TEXTURE.search(material):
            signs.append('texture')
        if size[1] <= 0.05 and normal[1] >= 0.9 and area >= 2.0 and hi[1] < 0.6:
            signs.append('plane')
        owner = parents[i]
        parent = (names[raw[owner]['name']] if 0 <= raw[owner]['name'] < len(names) else '#%d' % owner) if owner >= 0 else ''
        out.append(dict(file=path, part=name, parent=parent, children='yes' if r['child'] > 0 else '',
                        flags='0x%x' % r['flags'], material=material, vertices=r['vcount'],
                        min=' '.join('%.2f' % c for c in lo), max=' '.join('%.2f' % c for c in hi),
                        normal=' '.join('%.2f' % c for c in normal), area='%.1f' % area, signs='+'.join(signs)))
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('roots', nargs='+')
    parser.add_argument('--csv')
    parser.add_argument('--all', action='store_true', help='print every mesh part, not only those with a sign')
    args = parser.parse_args()
    rows, files, failed = [], 0, 0
    for root in args.roots:
        for folder, _, names in os.walk(root):
            for name in names:
                if not name.lower().endswith('.e3d'):
                    continue
                files += 1
                try:
                    rows.extend(parts_of(os.path.join(folder, name)))
                except Exception as error:  # a broken file: counted, not fatal
                    failed += 1
                    print('unread: %s (%s)' % (os.path.join(folder, name), error), file=sys.stderr)
    shown = rows if args.all else [r for r in rows if r['signs']]
    for r in shown:
        print('%-8s %-24s %-11s %-34s %4d v  min %s  max %s  n %s  %s m2  under %s%s  %s' % (
            r['signs'] or '-', r['part'][:24], r['flags'], r['material'][:34], r['vertices'], r['min'], r['max'],
            r['normal'], r['area'], r['parent'] or '-', ' (children)' if r['children'] else '',
            os.path.relpath(r['file'], args.roots[0])))
    counts = {}
    for r in rows:
        if r['signs']:
            counts[r['signs']] = counts.get(r['signs'], 0) + 1
    print('\n%d files (%d unread), %d mesh parts; with signs:' % (files, failed, len(rows)))
    for signs, n in sorted(counts.items(), key=lambda kv: -kv[1]):
        print('  %-20s %d' % (signs, n))
    if args.csv:
        with open(args.csv, 'w', newline='', encoding='utf-8') as f:
            writer = csv.DictWriter(f, fieldnames=list(rows[0].keys()) if rows else ['file'])
            writer.writeheader()
            writer.writerows(rows)


if __name__ == '__main__':
    main()
