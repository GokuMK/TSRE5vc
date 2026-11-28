#!/usr/bin/env python3
"""Where a MaSzyna cab's touch zones lie on a screen, in the screen's texture pixels (task maszyna 08).

    zones.py <cab model .e3d> <screen part> <texture size: 1024 or 2048x1024> <zone part prefix...>
    e.g. zones.py .../impuls_v1/kabina_a_szczecin_ed78.e3d ekran_prawy 1024 pixy ekran_prawy_reflektory

MaSzyna's touch buttons on a screen are cab controls: flat parts lying on the screen part, bound to labels in the
.mmd (universal<n>, speedbutton<n>, inverterenable<n>_bt ...). Each zone part's points are projected on the screen
part's triangle they lie over and given that triangle's interpolated UV, in the texture's pixels, top row first (a
screen part may hold several screens at different angles). A zone outside the screen's rectangle lies over another region of the texture or off it. Whole-number
offsets in the screen's UVs (the texture repeating) are taken away first.
Plain Python 3; reads the .e3d (SUB0/SUB1, VNT0/1/2, IDX1/2/4, TRA0) as extra/car-seats does.
"""
import struct, sys
path, screen, size = sys.argv[1], sys.argv[2], sys.argv[3]
texw, texh = (int(v) for v in size.split('x')) if 'x' in size else (int(size), int(size))
prefixes = sys.argv[4:]
b = open(path, 'rb').read()
def chunks(off, end):
    while off + 8 <= end:
        cid, size = b[off:off+4].decode('latin-1'), struct.unpack('<I', b[off+4:off+8])[0]
        if size < 8: break
        yield cid, off, size
        off += size
ch = {}
for cid, off, size in chunks(0, len(b)):
    if cid == 'E3D0':
        for c2, o2, s2 in chunks(off+8, off+size):
            ch[c2] = b[o2+8:o2+s2]
sub, rs = (ch['SUB0'], 256) if 'SUB0' in ch else (ch['SUB1'], 320)
recs = []
for i in range(len(sub)//rs):
    r = sub[i*rs:(i+1)*rs]; g = lambda at, f='<i': struct.unpack(f, r[at:at+4])[0]
    recs.append(dict(next=g(0), child=g(4), type=g(8), name=g(12), flags=g(20,'<I'), matrix=g(24), vc=g(28), vo=g(32), ic=g(156), io=g(160)))
names = [x.decode('cp1250','replace') for x in ch.get('NAM0', b'').split(b'\0')]
if 'VNT2' in ch: vb, stride = ch['VNT2'], 48
else: vb, stride = ch.get('VNT0', ch.get('VNT1', b'')), 32
n = len(vb)//stride
pos = [struct.unpack_from('<3f', vb, k*stride) for k in range(n)]
uv = [struct.unpack_from('<2f', vb, k*stride + 24) for k in range(n)]
idx = struct.unpack('<%dH' % (len(ch['IDX2'])//2), ch['IDX2']) if 'IDX2' in ch else (struct.unpack('<%dI' % (len(ch['IDX4'])//4), ch['IDX4']) if 'IDX4' in ch else None)
tra = ch.get('TRA0', b''); mats = [struct.unpack_from('<16f', tra, k*64) for k in range(len(tra)//64)]
def apply(m, p): return (m[0]*p[0]+m[4]*p[1]+m[8]*p[2]+m[12], m[1]*p[0]+m[5]*p[1]+m[9]*p[2]+m[13], m[2]*p[0]+m[6]*p[1]+m[10]*p[2]+m[14])
parts = {}
def walk(i, chain, depth):
    while 0 <= i < len(recs) and depth < 64:
        r = recs[i]
        here = chain + ([mats[r['matrix']]] if (r['flags'] & 0x8000) and 0 <= r['matrix'] < len(mats) else [])
        name = names[r['name']] if 0 <= r['name'] < len(names) else ''
        if r['type'] == 4 and r['vc'] > 0:
            order = idx[r['io']:r['io']+r['ic']] if idx is not None and r['ic'] > 0 else range(r['vc'])
            pts = []
            for v in order:
                p = pos[r['vo']+v]
                for m in reversed(here): p = apply(m, p)
                pts.append((p, uv[r['vo']+v]))
            parts.setdefault(name, []).extend(pts)
        if r['child'] > 0: walk(r['child'], here, depth+1)
        i = r['next'] if r['next'] > 0 else -1
walk(0, [], 0)
S = parts[screen]
# UVs may carry a whole-number offset (the texture repeats: v 1023.004-1023.999 is v 0.004-0.999)
import math
du = math.floor(min(t[0] for _, t in S))
dv = math.floor(min(t[1] for _, t in S))
S = [(p, (t[0] - du, t[1] - dv)) for p, t in S]
tris = [S[k:k + 3] for k in range(0, len(S) - 2, 3)]


def sub(a, b): return (a[0] - b[0], a[1] - b[1], a[2] - b[2])
def dot(a, b): return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
def cross(a, b): return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def uv_at(p):
    """The screen's UV under point p: p projected on the screen triangle it lies over (the nearest by distance
    to the plane among those whose projection holds it, with a small tolerance)."""
    best = None
    for (a, ta), (b, tb), (c, tc) in tris:
        n = cross(sub(b, a), sub(c, a))
        nn = dot(n, n)
        if nn == 0:
            continue
        d = dot(sub(p, a), n) / math.sqrt(nn)
        q = sub(p, tuple(n[i] * dot(sub(p, a), n) / nn for i in range(3)))
        v0, v1, v2 = sub(b, a), sub(c, a), sub(q, a)
        d00, d01, d11, d20, d21 = dot(v0, v0), dot(v0, v1), dot(v1, v1), dot(v2, v0), dot(v2, v1)
        den = d00 * d11 - d01 * d01
        if den == 0:
            continue
        w1 = (d11 * d20 - d01 * d21) / den
        w2 = (d00 * d21 - d01 * d20) / den
        w0 = 1 - w1 - w2
        inside = min(w0, w1, w2) >= -0.02
        uv = (w0 * ta[0] + w1 * tb[0] + w2 * tc[0], w0 * ta[1] + w1 * tb[1] + w2 * tc[1])
        # over a triangle first; else the triangle nearest in its plane's distance and how far outside it
        rank = (0 if inside else 1, abs(d) if inside else abs(d) + max(0.0, -min(w0, w1, w2)))
        if best is None or rank < best[0]:
            best = (rank, uv, inside, d)
    return best


us = [t[0] for _, t in S]; vs = [t[1] for _, t in S]
print('screen %s (%d triangles) UV u %.3f-%.3f v %.3f-%.3f, texture %dx%d' % (screen, len(tris), min(us), max(us), min(vs), max(vs), texw, texh))
for name in sorted(parts):
    if any(name.startswith(pf) for pf in prefixes):
        px, over, gap = [], True, 0.0
        for p, _ in parts[name]:
            found = uv_at(p)
            if found is None:
                continue
            _, t, inside, d = found
            over = over and inside
            gap = max(gap, abs(d))
            px.append((t[0] * texw, (1.0 - t[1]) * texh))  # V up in .e3d: the texture's top row first
        if not px:
            print('%-28s no screen triangle' % name)
            continue
        xs = [q[0] for q in px]; ys = [q[1] for q in px]
        where = 'over the screen' if over else 'BESIDE the screen (extrapolated)'
        print('%-28s x %5.0f-%5.0f  y %5.0f-%5.0f  %s, %.1f mm off its plane' % (
            name, min(xs), max(xs), min(ys), max(ys), where, gap * 1000))
