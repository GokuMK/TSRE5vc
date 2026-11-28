#!/usr/bin/env python3
"""Where a MaSzyna cab's touch zones lie on a screen, in the screen's texture pixels (task maszyna 08).

    zones.py <cab model .e3d> <screen part> <texture size> <zone part prefix...>
    e.g. zones.py .../impuls_v1/kabina_a_szczecin_ed78.e3d ekran_prawy 1024 pixy ekran_prawy_reflektory

MaSzyna's touch buttons on a screen are cab controls: flat parts lying on the screen part, bound to labels in the
.mmd (universal<n>, speedbutton<n>, inverterenable<n>_bt ...). Each zone part's points are mapped through the
screen part's own position-to-UV plane (a least-squares fit over its vertices) into the texture's pixels, top row
first. A zone outside the screen's rectangle lies over another region of the texture or off it.
Plain Python 3; reads the .e3d (SUB0/SUB1, VNT0/1/2, IDX1/2/4, TRA0) as extra/car-seats does.
"""
import struct, sys
path, screen, texsize = sys.argv[1], sys.argv[2], int(sys.argv[3])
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
# least squares: u,v = a*x + b*y + c*z + d
def solve(A, y):
    # normal equations 4x4
    n = len(A[0]); M = [[sum(A[k][i]*A[k][j] for k in range(len(A))) for j in range(n)] for i in range(n)]
    v = [sum(A[k][i]*y[k] for k in range(len(A))) for i in range(n)]
    for c in range(n):
        p = max(range(c, n), key=lambda r: abs(M[r][c])); M[c], M[p] = M[p], M[c]; v[c], v[p] = v[p], v[c]
        for r in range(n):
            if r != c and M[c][c] != 0:
                f = M[r][c]/M[c][c]; M[r] = [M[r][j]-f*M[c][j] for j in range(n)]; v[r] -= f*v[c]
    return [v[i]/M[i][i] if M[i][i] else 0.0 for i in range(n)]
A = [[p[0], p[1], p[2], 1.0] for p, _ in S]
cu = solve(A, [t[0] for _, t in S]); cv = solve(A, [t[1] for _, t in S])
def to_px(p):
    u = cu[0]*p[0]+cu[1]*p[1]+cu[2]*p[2]+cu[3]; v = cv[0]*p[0]+cv[1]*p[1]+cv[2]*p[2]+cv[3]
    return u*texsize, (1.0 - v)*texsize  # V up in .e3d: the texture's top row first
us = [t[0] for _, t in S]; vs = [t[1] for _, t in S]
print('screen %s UV u %.3f-%.3f v %.3f-%.3f -> px x %.0f-%.0f' % (screen, min(us), max(us), min(vs), max(vs), min(us)*texsize, max(us)*texsize))
for name in sorted(parts):
    if any(name.startswith(pf) for pf in prefixes):
        px = [to_px(p) for p, _ in parts[name]]
        xs = [q[0] for q in px]; ys = [q[1] for q in px]
        print('%-28s x %5.0f-%5.0f  y %5.0f-%5.0f' % (name, min(xs), max(xs), min(ys), max(ys)))
