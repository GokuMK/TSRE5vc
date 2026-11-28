#!/usr/bin/env python3
"""Display squares over regions of a MaSzyna cab screen's texture, for the cab model's .sd (task scripting 07).

    squares.py <cab model .e3d> <screen part> <texture size: 1024 or 2048x1024> <name=x,y,w,h ...> [--offset mm]
    e.g. squares.py .../elf_v1/kabina_a_ks.e3d ekrany 2048x1024 tft=0,0,640,480 pesa=664,0,800,600

A screen part may hold several devices in one texture (the Elf's `ekrany`: the TFT, the PESA panel, the camera box,
each on a quad of its own at its own angle). Each region (texture pixels, top row first) is found on the screen
part's triangles by its corners' UVs, and given as a square TSRE lays over it: an ESD_TSREDisplay block's Position,
Rotation and Size in the model's space, glTF axes (the .sd needs ESD_TSREAxes ( glTF ), as MaSzyna's .sd sets have),
no ShapeHierarchy (the square on the model's root), `--offset` millimetres in front of the screen (default 1), facing
the side the texture reads from. Each square's corners are printed with how far the region's fourth corner lies off
the plane of the other three (a region over a bend in the screen).

TSRE's square (Ui::ShapeDisplays::squareMatrix): translate, then turn about z, y, x (Rotation's third, second, first
value), then scale by Size; on a model of glTF axes the document's left edge is at -x, its top at +y, read from +z.
Plain Python 3; reads the .e3d as zones.py does.
"""
import math, struct, sys

args = [a for a in sys.argv[1:]]
offset = 0.001
if '--offset' in args:
    k = args.index('--offset')
    offset = float(args[k + 1]) / 1000.0
    del args[k:k + 2]
if len(args) < 4:
    print(__doc__)
    sys.exit(1)
path, screen, size = args[0], args[1], args[2]
texw, texh = (int(v) for v in size.split('x')) if 'x' in size else (int(size), int(size))
regions = []
for spec in args[3:]:
    name, rect = spec.split('=', 1)
    x, y, w, h = (float(v) for v in rect.split(','))
    regions.append((name, x, y, w, h))

b = open(path, 'rb').read()


def chunks(off, end):
    while off + 8 <= end:
        cid, n = b[off:off + 4].decode('latin-1'), struct.unpack('<I', b[off + 4:off + 8])[0]
        if n < 8:
            break
        yield cid, off, n
        off += n


ch = {}
for cid, off, n in chunks(0, len(b)):
    if cid == 'E3D0':
        for c2, o2, s2 in chunks(off + 8, off + n):
            ch[c2] = b[o2 + 8:o2 + s2]
sub, rs = (ch['SUB0'], 256) if 'SUB0' in ch else (ch['SUB1'], 320)
recs = []
for i in range(len(sub) // rs):
    r = sub[i * rs:(i + 1) * rs]
    g = lambda at, f='<i': struct.unpack(f, r[at:at + 4])[0]
    recs.append(dict(next=g(0), child=g(4), type=g(8), name=g(12), flags=g(20, '<I'), matrix=g(24), vc=g(28), vo=g(32),
                     ic=g(156), io=g(160)))
names = [x.decode('cp1250', 'replace') for x in ch.get('NAM0', b'').split(b'\0')]
if 'VNT2' in ch:
    vb, stride = ch['VNT2'], 48
else:
    vb, stride = ch.get('VNT0', ch.get('VNT1', b'')), 32
pos = [struct.unpack_from('<3f', vb, k * stride) for k in range(len(vb) // stride)]
uvs = [struct.unpack_from('<2f', vb, k * stride + 24) for k in range(len(vb) // stride)]
idx = struct.unpack('<%dH' % (len(ch['IDX2']) // 2), ch['IDX2']) if 'IDX2' in ch else (
    struct.unpack('<%dI' % (len(ch['IDX4']) // 4), ch['IDX4']) if 'IDX4' in ch else None)
tra = ch.get('TRA0', b'')
mats = [struct.unpack_from('<16f', tra, k * 64) for k in range(len(tra) // 64)]


def apply(m, p):
    return (m[0] * p[0] + m[4] * p[1] + m[8] * p[2] + m[12], m[1] * p[0] + m[5] * p[1] + m[9] * p[2] + m[13],
            m[2] * p[0] + m[6] * p[1] + m[10] * p[2] + m[14])


points = []


def walk(i, chain, depth):
    while 0 <= i < len(recs) and depth < 64:
        r = recs[i]
        here = chain + ([mats[r['matrix']]] if (r['flags'] & 0x8000) and 0 <= r['matrix'] < len(mats) else [])
        name = names[r['name']] if 0 <= r['name'] < len(names) else ''
        if r['type'] == 4 and r['vc'] > 0 and name.lower() == screen.lower():
            order = idx[r['io']:r['io'] + r['ic']] if idx is not None and r['ic'] > 0 else range(r['vc'])
            for v in order:
                p = pos[r['vo'] + v]
                for m in reversed(here):
                    p = apply(m, p)
                points.append((p, uvs[r['vo'] + v]))
        if r['child'] > 0:
            walk(r['child'], here, depth + 1)
        i = r['next'] if r['next'] > 0 else -1


walk(0, [], 0)
if not points:
    sys.exit('no part %s in %s' % (screen, path))
# Whole-number offsets in the UVs (the texture repeating) taken away, as zones.py does.
du = math.floor(min(t[0] for _, t in points))
dv = math.floor(min(t[1] for _, t in points))
points = [(p, (t[0] - du, t[1] - dv)) for p, t in points]
tris = [points[k:k + 3] for k in range(0, len(points) - 2, 3)]


def sub3(a, c): return (a[0] - c[0], a[1] - c[1], a[2] - c[2])
def add3(a, c): return (a[0] + c[0], a[1] + c[1], a[2] + c[2])
def mul3(a, s): return (a[0] * s, a[1] * s, a[2] * s)
def dot3(a, c): return a[0] * c[0] + a[1] * c[1] + a[2] * c[2]
def cross3(a, c): return (a[1] * c[2] - a[2] * c[1], a[2] * c[0] - a[0] * c[2], a[0] * c[1] - a[1] * c[0])
def norm3(a):
    n = math.sqrt(dot3(a, a))
    return mul3(a, 1.0 / n) if n > 0 else a


def at_uv(u, v):
    """The point on the screen whose UV is (u, v): in the triangle whose UVs hold it (the least outside it else)."""
    best = None
    for (a, ta), (c, tc), (d, td) in tris:
        x0, y0 = tc[0] - ta[0], tc[1] - ta[1]
        x1, y1 = td[0] - ta[0], td[1] - ta[1]
        den = x0 * y1 - x1 * y0
        if den == 0:
            continue
        x2, y2 = u - ta[0], v - ta[1]
        w1 = (x2 * y1 - x1 * y2) / den
        w2 = (x0 * y2 - x2 * y0) / den
        w0 = 1 - w1 - w2
        # how far outside it, in texture pixels
        outside = max(0.0, -min(w0, w1, w2)) * math.sqrt(abs(den)) * math.sqrt(texw * texh)
        p = add3(add3(mul3(a, w0), mul3(c, w1)), mul3(d, w2))
        n = norm3(cross3(sub3(c, a), sub3(d, a)))
        # the triangle's front: the side its texture reads from (its UVs counter-clockwise there)
        if den < 0:
            n = mul3(n, -1.0)
        if best is None or outside < best[0]:
            best = (outside, p, n)
    return best


print('ESD_TSREAxes ( glTF )  // the .sd\'s axes these values take')
for name, x, y, w, h in regions:
    corners = {}
    worst = 0.0
    normal = (0.0, 0.0, 0.0)
    for key, px, py in (('tl', x, y), ('tr', x + w, y), ('bl', x, y + h), ('br', x + w, y + h)):
        found = at_uv(px / texw, 1.0 - py / texh)
        if found is None:
            sys.exit('%s: no screen triangle' % name)
        worst = max(worst, found[0])
        corners[key] = found[1]
        normal = add3(normal, found[2])
    right = sub3(corners['tr'], corners['tl'])
    up = sub3(corners['tl'], corners['bl'])
    width, height = math.sqrt(dot3(right, right)), math.sqrt(dot3(up, up))
    xa = norm3(right)
    # up made square to right, the facing side from the texture's
    za = norm3(cross3(xa, norm3(up)))
    if dot3(za, normal) < 0:
        print('// %s: the texture reads mirrored on this face' % name)
    ya = cross3(za, xa)
    centre = mul3(add3(add3(corners['tl'], corners['tr']), add3(corners['bl'], corners['br'])), 0.25)
    plane = dot3(sub3(corners['br'], corners['tl']), za)
    centre = add3(centre, mul3(za, offset))
    # R = Rz(c) Ry(b) Rx(a), its columns the square's axes
    r00, r10, r20 = xa
    r21, r22 = ya[2], za[2]
    beta = math.asin(max(-1.0, min(1.0, -r20)))
    alpha = math.atan2(r21, r22)
    gamma = math.atan2(r10, r00)
    deg = lambda r: math.degrees(r) + 0.0
    print('// %s: %g,%g %gx%g px; corners %s; fourth corner %.1f mm off the plane%s' % (
        name, x, y, w, h, ' '.join('%s (%.3f %.3f %.3f)' % (k, *corners[k]) for k in ('tl', 'tr', 'bl', 'br')),
        abs(plane) * 1000.0, '; corners up to %.1f px beyond the screen part' % worst if worst > 0.05 else ''))
    print('ESD_TSREDisplay (')
    print('    Document ( "%s.rml" )' % name)
    print('    Position ( %.4f %.4f %.4f )' % centre)
    print('    Rotation ( %.2f %.2f %.2f )' % (deg(alpha), deg(beta), deg(gamma)))
    print('    Size ( %.4f %.4f 0 )' % (width, height))
    print('    Resolution ( %d %d )' % (round(w), round(h)))
    print('    Surface ( Glass )')
    print(')')
