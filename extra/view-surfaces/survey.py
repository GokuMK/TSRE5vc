#!/usr/bin/env python3
"""Mirrors and mirror monitors in a game's vehicles (TSRE task scripting 11,
step 1: docs/tasks/scripting/11-view-surfaces.md), for view surfaces: where
a mirror's glass is, and which vehicles show mirror or camera pictures on a
screen.

  survey.py <TRAINSET folder> ... --out <dir> [--tsre <TSRE5vc>] [--jobs N]
  survey.py write <TRAINSET folder> ... --root <game root> --stage <dir> --archive <prefix>
      the MaSzyna models' ESD_TSREMirror blocks (their glass found) and the Impuls monitors' ESD_TSRECamera blocks,
      staged and packed as a set to apply (see write()).

Each vehicle's model is read as car_seats.py reads it (an MSTS .s through
TSRE's converter, a MaSzyna .e3d by its records; extra/car-seats), the parts
as TSRE animates them (src/tsre/trains/CarAnimation.cpp):
- MaSzyna: the .mmd's `animmirrorprefix` and the arms `<prefix><n>`, n from
  1 (a folding mirror; the arms MaSzyna turns at speed or by `mirrors_sw`);
  else parts with a mirror's name (`lustr...`, `lusterk...`, `mirror...`):
  fixed mirrors (the SA132's `lustra`);
- MSTS and Open Rails: matrices named MIRROR... (Open Rails' mirrors). A
  compressed .s is converted only when its text names a MIRROR matrix (a
  quick look through zlib first).

A mirror's parts (the arm's, those under it) are split into pieces (their
triangles joined by shared corners); a flat piece (its corners within 3 mm
of its plane, at least 4 x 4 cm, its triangles facing one way) is a glass
candidate: its centre, normal and size in the model's space (as written: an
S file's, an .e3d's). The glass is the one candidate where there is one
(`one`); else the candidates facing back along the car (|normal z| the
largest), when one is left per side (`by facing`); else `several` or `none`.
A mirror is told by its material only for the report (no rule needs it).

Monitors: the .mmd's pyscreen lines whose script draws mirror or camera
pictures (MaSzyna's `newag_lusterka`: still photographs, task maszyna 08)
and the screens' texture parts.

Writes report.md and found.json into --out.
"""
import argparse, collections, json, math, multiprocessing, os, re, sys, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "car-seats"))
import car_seats as cs  # noqa: E402

TSRE = os.path.normpath(os.path.join(HERE, "..", "..", "build", "TSRE5vc"))
MIRROR_NAME = re.compile(r"^(lustr|lusterk|mirror)", re.I)
MONITOR_SCRIPTS = ("newag_lusterka",)
GLASS_NAME = re.compile(r"szyb|zwierciad|glass", re.I)
FLAT = 0.006           # m deep at most, or DEEPEST of its smaller side
DEEPEST = 0.12
NAMED_DEEPEST = 0.3
SMALLEST = 0.04        # m a side
LEAN = 25.0            # degrees a face may lean from the piece's normal
SHARE = 0.85           # of its area facing so
NAMED_SHARE = 0.6


# --- Geometry -----------------------------------------------------------------
def sub(a, b): return (a[0] - b[0], a[1] - b[1], a[2] - b[2])
def dot(a, b): return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
def cross(a, b): return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def unit(a):
    n = math.sqrt(dot(a, a))
    return (a[0] / n, a[1] / n, a[2] / n) if n > 1e-12 else (0.0, 0.0, 0.0)


def pieces(tris):
    """Triangles joined by shared corners (to 0.1 mm), as lists."""
    key = lambda p: (round(p[0] * 1e4), round(p[1] * 1e4), round(p[2] * 1e4))  # noqa: E731
    parent = list(range(len(tris)))

    def find(i):
        while parent[i] != i:
            parent[i] = parent[parent[i]]
            i = parent[i]
        return i
    seen = {}
    for i, t in enumerate(tris):
        for p in t:
            k = key(p)
            if k in seen:
                a, b = find(i), find(seen[k])
                if a != b:
                    parent[a] = b
            else:
                seen[k] = i
    groups = collections.defaultdict(list)
    for i, t in enumerate(tris):
        groups[find(i)].append(t)
    return list(groups.values())


def boundary(tris, tol=0.003, most=48):
    """The outer edge of triangles (those of one side of a glass): the edges used once (corners joined to 0.1 mm)
    chained into loops, the loop of the widest extent (a frame's hole left out), its corners dropped while one lies
    within `tol` metres of the line between its neighbours, then the least telling ones down to `most`; model-space
    points in order, none for no closed loop."""
    key = lambda p: (round(p[0] * 1e4), round(p[1] * 1e4), round(p[2] * 1e4))  # noqa: E731
    count, pos = collections.Counter(), {}
    for tri in tris:
        ks = [key(q) for q in tri]
        for q, k in zip(tri, ks):
            pos[k] = q
        for i in range(3):
            a, b = ks[i], ks[(i + 1) % 3]
            if a != b:
                count[(a, b) if a < b else (b, a)] += 1
    edges = [e for e, c in count.items() if c == 1]
    near = collections.defaultdict(list)
    for a, b in edges:
        near[a].append(b)
        near[b].append(a)
    used, loops = set(), []
    for a, b in edges:
        if (a, b) in used:
            continue
        used.add((a, b))
        loop, cur = [a], b
        while cur != a and len(loop) < 100000:
            loop.append(cur)
            nxt = [n for n in near[cur] if ((cur, n) if cur < n else (n, cur)) not in used]
            if not nxt:
                break
            used.add((cur, nxt[0]) if cur < nxt[0] else (nxt[0], cur))
            cur = nxt[0]
        if cur == a and len(loop) >= 3:
            loops.append([pos[k] for k in loop])
    if not loops:
        return []

    def extent(points):
        return max(math.dist(p, q) for p in points[:: max(1, len(points) // 32)] for q in points)
    points = max(loops, key=extent)

    def off(i):
        p, a, b = points[i], points[i - 1], points[(i + 1) % len(points)]
        ab = sub(b, a)
        length = math.sqrt(dot(ab, ab))
        if length < 1e-9:
            return math.dist(p, a)
        c = cross(ab, sub(p, a))
        return math.sqrt(dot(c, c)) / length
    while len(points) > 3:
        worst = min(range(len(points)), key=off)
        if len(points) <= most and off(worst) > tol:
            break
        del points[worst]
    return points


def flat_piece(tris, named=False):
    """A glass-like piece: its centre, normal, size (along its two widest
    in-plane axes), area, depth (along its normal: a convex or bent glass),
    whether it is two-sided (triangles facing both ways, as MaSzyna's glass
    often is; its normal then the larger side's). Measured on its faces
    within LEAN of its normal (a glass's rim or frame left out), which must
    be SHARE of its area (NAMED_SHARE for a part named as glass, GLASS_NAME:
    the Elf's zwierciadlo is a slab with a deep rim); its depth at most
    DEEPEST of its smaller size (NAMED_DEEPEST named) or FLAT; each side at
    least SMALLEST. Else None."""
    faces = []
    for t in tris:
        n = cross(sub(t[1], t[0]), sub(t[2], t[0]))
        a = 0.5 * math.sqrt(dot(n, n))
        if a >= 1e-9:
            faces.append((unit(n), a, t))
    total = sum(a for _, a, _ in faces)
    if total <= 0.0:
        return None
    first = max(faces, key=lambda f: f[1])[0]
    s = [0.0, 0.0, 0.0]
    for f, a, _ in faces:
        k = a if dot(f, first) >= 0.0 else -a
        s = [s[i] + f[i] * k for i in range(3)]
    n = unit(s)
    aligned = [(f, a, t) for f, a, t in faces if abs(dot(f, n)) >= math.cos(math.radians(LEAN))]
    area = sum(a for _, a, _ in aligned)
    if area < (NAMED_SHARE if named else SHARE) * total:
        return None
    front = sum(a for f, a, _ in aligned if dot(f, n) > 0.0)
    back = area - front
    if back > front:
        n = (-n[0], -n[1], -n[2])
    two_sided = min(front, back) > 0.05 * area
    centre = [0.0, 0.0, 0.0]
    for _, a, t in aligned:
        for k in range(3):
            centre[k] += a * (t[0][k] + t[1][k] + t[2][k]) / 3.0
    centre = tuple(c / area for c in centre)
    points = [p for _, _, t in aligned for p in t]
    heights = [dot(sub(p, centre), n) for p in points]
    depth = max(heights) - min(heights)
    # The in-plane axes: "up" (y) projected, else x.
    up = sub((0.0, 1.0, 0.0), tuple(n[k] * n[1] for k in range(3)))
    if dot(up, up) < 0.01:
        up = sub((1.0, 0.0, 0.0), tuple(n[k] * n[0] for k in range(3)))
    up = unit(up)
    side = cross(up, n)
    us = [dot(sub(p, centre), side) for p in points]
    vs = [dot(sub(p, centre), up) for p in points]
    w, h = max(us) - min(us), max(vs) - min(vs)
    if w < SMALLEST or h < SMALLEST or depth > max(FLAT, (NAMED_DEEPEST if named else DEEPEST) * min(w, h)):
        return None
    r = lambda v: [round(x, 3) for x in v]  # noqa: E731
    # Its centre: the middle of its extent in the plane (a glass's frame).
    mid_u, mid_v = (max(us) + min(us)) / 2.0, (max(vs) + min(vs)) / 2.0
    centre = tuple(centre[k] + side[k] * mid_u + up[k] * mid_v for k in range(3))
    edge = boundary([t for f, _, t in aligned if dot(f, n) > 0.0])
    return {"centre": r(centre), "normal": r(n), "up": r(up), "size": [round(w, 3), round(h, 3)],
            "depth": round(depth, 3), "area": round(max(front, back), 4), "twoSided": two_sided,
            "edge": [[round(x, 4) for x in q] for q in edge]}


def planar_faces(tagged, min_area=0.01, lean=8.0, off=0.01):
    """The flat faces among triangles tagged by their part ((triangle, part) each): triangles joined by shared
    corners, within `lean` degrees of the first's (the largest's) normal either way and `off` metres of its plane;
    each face's centre (its extent's middle), normal (its larger side's), up, size, area, part (the most of its
    area's) and whether triangles face both ways. A mirror's face may share corners with its housing (the Impuls's
    slab with its shell), so a piece is not a face."""
    key = lambda p: (round(p[0] * 1e4), round(p[1] * 1e4), round(p[2] * 1e4))  # noqa: E731
    tris = [tri for tri, _ in tagged]
    normals, areas, centres = [], [], []
    for tri in tris:
        n = cross(sub(tri[1], tri[0]), sub(tri[2], tri[0]))
        a = 0.5 * math.sqrt(dot(n, n))
        normals.append(unit(n))
        areas.append(a)
        centres.append(tuple((tri[0][k] + tri[1][k] + tri[2][k]) / 3.0 for k in range(3)))
    at = collections.defaultdict(list)
    for i, tri in enumerate(tris):
        for q in tri:
            at[key(q)].append(i)
    done = [False] * len(tris)
    cos_lean = math.cos(math.radians(lean))
    out = []
    for i in sorted(range(len(tris)), key=lambda j: -areas[j]):
        if done[i] or areas[i] < 1e-7:
            continue
        n0, p0 = normals[i], centres[i]
        done[i] = True
        members, stack = [], [i]
        while stack:
            j = stack.pop()
            members.append(j)
            for q in tris[j]:
                for k in at[key(q)]:
                    if not done[k] and areas[k] > 1e-7 and abs(dot(normals[k], n0)) >= cos_lean \
                            and abs(dot(sub(centres[k], p0), n0)) <= off:
                        done[k] = True
                        stack.append(k)
        total = sum(areas[j] for j in members)
        if total < min_area:
            continue
        front = sum(areas[j] for j in members if dot(normals[j], n0) > 0)
        n = n0 if front >= total - front else tuple(-v for v in n0)
        up = sub((0.0, 1.0, 0.0), tuple(n[k] * n[1] for k in range(3)))
        if dot(up, up) < 0.01:
            up = sub((1.0, 0.0, 0.0), tuple(n[k] * n[0] for k in range(3)))
        up = unit(up)
        side = cross(up, n)
        points = [q for j in members for q in tris[j]]
        us = [dot(sub(q, p0), side) for q in points]
        vs = [dot(sub(q, p0), up) for q in points]
        mid_u, mid_v = (max(us) + min(us)) / 2.0, (max(vs) + min(vs)) / 2.0
        centre = tuple(p0[k] + side[k] * mid_u + up[k] * mid_v for k in range(3))
        parts = collections.Counter()
        for j in members:
            parts[tagged[j][1]] += areas[j]
        r = lambda v: [round(x, 4) for x in v]  # noqa: E731
        edge = boundary([tris[j] for j in members if dot(normals[j], n) > 0.0])
        out.append({"centre": r(centre), "normal": r(n), "up": r(up), "size": [round(max(us) - min(us), 3),
                    round(max(vs) - min(vs), 3)], "area": round(total, 4), "part": parts.most_common(1)[0][0],
                    "twoSided": min(front, total - front) > 0.05 * total, "depth": 0.0,
                    "edge": [r(q) for q in edge]})
    return out


def glass_of(candidates):
    """The glass of a mirror's candidates: (verdict, chosen). Parts named as
    glass first (`named`: szyb..., zwierciad..., glass), one per side of
    the car (x's sign); else the one candidate (`one`); else one per side
    facing back along the car the most (`by facing`); else `several`, or
    `none`."""
    def per_side(cs_):
        sides = collections.defaultdict(list)
        for c in cs_:
            sides[c["centre"][0] >= 0].append(c)
        return sides
    named = [c for c in candidates if GLASS_NAME.search(c["part"])]
    if named and all(len(v) == 1 for v in per_side(named).values()):
        return "named", named
    if len(candidates) == 1:
        return "one", candidates
    if not candidates:
        return "none", []
    sides = per_side(named or candidates)
    chosen = []
    for side in sides.values():
        best = max(side, key=lambda c: abs(c["normal"][2]))
        if sum(1 for c in side if abs(c["normal"][2]) >= abs(best["normal"][2]) - 0.05) == 1:
            chosen.append(best)
    if chosen and len(chosen) == len(sides):
        return "by facing", chosen
    return "several", candidates


# --- Reading ------------------------------------------------------------------
def names_mirror(shape):
    """Whether an .s's text names a MIRROR matrix (a compressed one through
    zlib), without converting it."""
    try:
        raw = open(shape, "rb").read()
    except OSError:
        return False
    if raw[:8] == b"SIMISA@F":
        try:
            raw = zlib.decompress(raw[16:])
        except zlib.error:
            return True  # let the converter try
    return re.search(rb"(?i)m\x00i\x00r\x00r\x00o\x00r\x00", raw) is not None


def mirrors_of(model, tsre, prefix):
    """A model's mirrors: [{arm, parts, material, candidates, verdict}]."""
    info = {}
    tris = cs.e3d_triangles(model, info) if model.lower().endswith(".e3d") else cs.msts_triangles(model, tsre, info)
    by_part = collections.defaultdict(list)
    for t, name in tris:
        by_part[name.split("/")[-1]].append(t)
    arms = []
    names = list(info)
    animated = False
    if prefix:
        for n in range(1, 9):
            arm = next((k for k in names if k.lower() == (prefix + str(n)).lower()), None)
            if arm:
                arms.append(arm)
        animated = bool(arms)
    if not arms:
        upper = model.lower().endswith(".s")
        arms = [k for k in names if (k.upper().startswith("MIRROR") if upper else MIRROR_NAME.match(k))
                and not any((p.upper().startswith("MIRROR") if upper else MIRROR_NAME.match(p))
                            for p in info[k]["chain"])]
    out = []
    for arm in arms:
        parts = [k for k in names if k == arm or arm in info[k]["chain"]]
        candidates = []
        for part in parts:
            for piece in pieces(by_part.get(part, [])):
                f = flat_piece(piece, bool(GLASS_NAME.search(part)))
                if f:
                    f["part"], f["material"] = part, info[part]["material"]
                    candidates.append(f)
        verdict, chosen = glass_of(candidates)
        faces = planar_faces([(tri, part) for part in parts for tri in by_part.get(part, [])])
        # The housing: the centre of the mirror's other parts (its glass's
        # reflecting face points away from it: glass_frame).
        for c in candidates:
            points = [q for part in parts if part != c["part"] for tri in by_part.get(part, []) for q in tri]
            c["housing"] = [round(sum(q[k] for q in points) / len(points), 3) for k in range(3)] if points else None
        out.append({"arm": arm, "parts": parts, "materials": sorted({info[p]["material"] for p in parts}),
                    "candidates": candidates, "verdict": verdict, "glass": chosen, "animated": animated, "faces": faces,
                    "matrices": {p: info[p].get("matrix") for p in parts}})
    return out


def job(task):
    kind, model, tsre, prefix = task
    try:
        if kind == "msts" and not names_mirror(model):
            return task, {"skipped": "no MIRROR matrix"}
        return task, {"mirrors": mirrors_of(model, tsre, prefix)}
    except Exception as e:  # a model the readers cannot take
        return task, {"problem": repr(e)[:160]}


def vehicles(folders):
    """(.mmd, .eng and .wag files) under the folders, links followed."""
    for folder in folders:
        for d, _, files in os.walk(folder, followlinks=True):
            for f in sorted(files):
                if f.lower().endswith((".mmd", ".eng", ".wag")):
                    yield os.path.join(d, f)


# --- Writing the .sd blocks (task scripting 11, step 4: content) ---------------
def mat_mul_vec(m, v, w):
    """A column-major 4x4 matrix times (v, w): a point (w 1) or a direction (w 0)."""
    return tuple(m[0 * 4 + r] * v[0] + m[1 * 4 + r] * v[1] + m[2 * 4 + r] * v[2] + m[3 * 4 + r] * w for r in range(3))


def mat_inverse(m):
    """A column-major 4x4 matrix's inverse (Gauss-Jordan)."""
    a = [[m[c * 4 + r] for c in range(4)] + [1.0 if r == c else 0.0 for c in range(4)] for r in range(4)]
    for col in range(4):
        pivot = max(range(col, 4), key=lambda r: abs(a[r][col]))
        a[col], a[pivot] = a[pivot], a[col]
        d = a[col][col]
        if abs(d) < 1e-12:
            raise ValueError("a singular matrix")
        a[col] = [x / d for x in a[col]]
        for r in range(4):
            if r != col and a[r][col] != 0.0:
                f = a[r][col]
                a[r] = [x - f * y for x, y in zip(a[r], a[col])]
    return [a[r][4 + c] for c in range(4) for r in range(4)]


def euler_xyz(x, y, z):
    """A display square's Rotation (degrees about x, then y, then z: R = Rz Ry Rx, TSRE's squareMatrix) for a frame
    of unit axes x, y, z (the columns of R)."""
    r20, r21, r22, r10, r00 = x[2], y[2], z[2], x[1], x[0]
    b = math.asin(max(-1.0, min(1.0, -r20)))
    a = math.atan2(r21, r22)
    c = math.atan2(r10, r00)
    return [round(math.degrees(v), 3) for v in (a, b, c)]


def side_of(part, centre):
    """A glass's side by its part's name (_l lewy, _p prawy), else by its place: on a model of glTF axes +x is the left
    of a car facing +z, its cab at the +z end; one at the -z end faces -z."""
    if re.search(r"(?i)(_l|lew[a-z]*)$", part):
        return "left"
    if re.search(r"(?i)(_p|_r|praw[a-z]*)$", part):
        return "right"
    return "left" if (centre[0] > 0) == (centre[2] >= 0) else "right"


def opened(direction, arm_matrix, degrees):
    """A direction (the model's space, at rest) once the arm is out: TSRE's mirror rig turns the arm about its own y
    by `degrees` (CarAnimation: local = rest x rotate(degrees, 0, 1, 0)), its children with it."""
    inv = mat_inverse(arm_matrix)
    d = mat_mul_vec(inv, direction, 0.0)
    a = math.radians(degrees)
    d = (d[0] * math.cos(a) + d[2] * math.sin(a), d[1], -d[0] * math.sin(a) + d[2] * math.cos(a))
    return mat_mul_vec(arm_matrix, d, 0.0)


def glass_frame(c, arm_matrix=None, degrees=0.0):
    """A glass's frame in the model's space: its centre, axes x, y, z (z out of its reflecting face) and size. A
    two-sided glass on a folding arm (`arm_matrix`, out by `degrees`) reflects on the face looking back along the car
    once out; else on the face away from its housing (the mirror's other parts); without one, back along the car
    from its end (its cab's)."""
    n, centre = list(c["normal"]), c["centre"]
    back = -math.copysign(1.0, centre[2] or 1.0)
    # A folding arm's two-sided glass: the face that looks back along the car
    # once the arm is out (TSRE's rig; the user, 2026-11-30: the Impuls's faced
    # front when out, outward folded, by the housing's rule).
    swung = opened(tuple(n), arm_matrix, degrees) if c.get("twoSided") and arm_matrix and degrees else None
    if swung is not None and abs(swung[2]) > 0.2:
        if swung[2] * back < 0:
            n = [-v for v in n]
    elif c.get("twoSided"):
        housing = c.get("housing")
        if housing is not None and abs(dot(sub(centre, housing), n)) > 1e-4:
            if dot(sub(centre, housing), n) < 0:
                n = [-v for v in n]
        elif n[2] * back < 0:
            n = [-v for v in n]
    z = unit(tuple(n))
    up = c["up"]
    y = unit(sub(up, tuple(z[k] * dot(up, z) for k in range(3))))
    x = cross(y, z)
    return {"centre": centre, "x": x, "y": y, "z": z, "size": c["size"]}


def local_square(frame, matrix, offset):
    """A square on a part: the frame (the model's space) in the part's own (its rest matrix), `offset` metres out of
    its face; its Position, Rotation and Size."""
    inv = mat_inverse(matrix) if matrix else [1.0, 0, 0, 0, 0, 1.0, 0, 0, 0, 0, 1.0, 0, 0, 0, 0, 1.0]
    at = tuple(frame["centre"][k] + frame["z"][k] * offset for k in range(3))
    p = mat_mul_vec(inv, at, 1.0)
    lx, ly, lz = (mat_mul_vec(inv, frame[a], 0.0) for a in ("x", "y", "z"))
    sx, sy = math.sqrt(dot(lx, lx)), math.sqrt(dot(ly, ly))
    z = unit(lz)
    y = unit(sub(ly, tuple(z[k] * dot(ly, z) for k in range(3))))
    x = cross(y, z)
    return ([round(v, 4) for v in p], euler_xyz(x, y, z),
            [round(frame["size"][0] * sx, 4), round(frame["size"][1] * sy, 4)])


def fit_glass(frame, edge):
    """A glass's frame turned in its plane to the smallest rectangle round its edge (a glass set at a slant on its
    head: the Impuls's, 12 degrees), its y the rectangle's side nearest the frame's; the frame as it was where that
    saves less than 3 % of its area (an upright glass stays upright) or there is no edge."""
    if len(edge) < 3:
        return frame
    c, x, y, z = frame["centre"], frame["x"], frame["y"], frame["z"]
    pts = [(dot(sub(q, c), x), dot(sub(q, c), y)) for q in edge]
    hull = []
    for q in sorted(set(pts)) + sorted(set(pts), reverse=True):
        while len(hull) >= 2 and (hull[-1][0] - hull[-2][0]) * (q[1] - hull[-2][1]) \
                - (hull[-1][1] - hull[-2][1]) * (q[0] - hull[-2][0]) <= 0:
            hull.pop()
        hull.append(q)
    best = None
    for i in range(len(hull) - 1):
        dx, dy = hull[i + 1][0] - hull[i][0], hull[i + 1][1] - hull[i][1]
        length = math.hypot(dx, dy)
        if length < 1e-6:
            continue
        ux, uy = dx / length, dy / length
        us = [p[0] * ux + p[1] * uy for p in hull]
        vs = [-p[0] * uy + p[1] * ux for p in hull]
        area = (max(us) - min(us)) * (max(vs) - min(vs))
        if best is None or area < best[0]:
            best = (area, ux, uy, us, vs)
    if best is None:
        return frame
    area, ux, uy, us, vs = best
    if area > 0.97 * frame["size"][0] * frame["size"][1]:
        return frame
    # The rectangle's sides: (ux, uy) and (-uy, ux); y the one nearest the frame's y, pointing its way.
    sides = [((ux, uy), us), ((-uy, ux), vs)]
    ny, nx = sorted(sides, key=lambda s: -abs(s[0][1]))
    (ay, by), ys = ny
    flip = -1.0 if by < 0 else 1.0
    new_y = unit(tuple(flip * (ay * x[k] + by * y[k]) for k in range(3)))
    new_x = cross(new_y, z)
    mid = tuple(c[k] + (x[k] * ux + y[k] * uy) * (max(us) + min(us)) / 2.0
                + (-x[k] * uy + y[k] * ux) * (max(vs) + min(vs)) / 2.0 for k in range(3))
    xs = nx[1]
    return {"centre": mid, "x": new_x, "y": new_y, "z": z,
            "size": [round(max(xs) - min(xs), 3), round(max(ys) - min(ys), 3)]}


def local_outline(edge, frame, matrix, gltf):
    """A glass's edge (model-space points) on its square (local_square's, on the part), in the square's own units
    (-0.5 to 0.5; TSRE draws a square with its x reversed on a model of glTF axes, squareMatrix); None where it is
    near enough the whole square (98 % of it) or has fewer than 3 points."""
    if len(edge) < 3:
        return None
    inv = mat_inverse(matrix) if matrix else [1.0, 0, 0, 0, 0, 1.0, 0, 0, 0, 0, 1.0, 0, 0, 0, 0, 1.0]
    centre = mat_mul_vec(inv, tuple(frame["centre"]), 1.0)
    lx, ly, lz = (mat_mul_vec(inv, frame[a], 0.0) for a in ("x", "y", "z"))
    w, h = frame["size"][0] * math.sqrt(dot(lx, lx)), frame["size"][1] * math.sqrt(dot(ly, ly))
    if w <= 0.0 or h <= 0.0:
        return None
    z = unit(lz)
    y = unit(sub(ly, tuple(z[k] * dot(ly, z) for k in range(3))))
    x = cross(y, z)
    out = []
    for q in edge:
        d = sub(mat_mul_vec(inv, tuple(q), 1.0), centre)
        a, b = dot(d, x) / w, dot(d, y) / h
        out.append((max(-0.5, min(0.5, -a if gltf else a)), max(-0.5, min(0.5, b))))
    twice = sum(out[i][0] * out[(i + 1) % len(out)][1] - out[(i + 1) % len(out)][0] * out[i][1]
                for i in range(len(out)))
    return None if abs(twice) / 2.0 >= 0.98 else out


MIRROR_FACE_NAME = re.compile(r"zwierciad|mirror_?glass", re.I)
PANE_NAME = re.compile(r"szyb", re.I)


def mirror_face(m, shift):
    """A mirror's reflecting face among its arm's flat faces: one of a part named as a mirror's glass (zwierciad...)
    first, else the largest that looks back along the car (at rest, or once a folding arm is out as TSRE turns it),
    at least 8 cm a side and at most 45 cm (a mirror head's whole side is larger: the Impuls's 0.54 x 0.50 m), filling
    60 % of its rectangle at least (not a frame's ring); None for none (the survey's glass then)."""
    arm_matrix = m["matrices"].get(m["arm"]) if m.get("animated") else None
    best = None
    for f in sorted(m.get("faces", []), key=lambda f: -f["area"]):
        if min(f["size"]) < 0.08 or max(f["size"]) > 0.45:
            continue
        sides = 2.0 if f["twoSided"] else 1.0
        if f["area"] / sides < 0.6 * f["size"][0] * f["size"][1]:
            continue
        frame = glass_frame(f, arm_matrix, shift)
        z = opened(frame["z"], arm_matrix, shift) if arm_matrix else frame["z"]
        back = -math.copysign(1.0, f["centre"][2] or 1.0)
        if z[2] * back < 0.5:
            continue
        if MIRROR_FACE_NAME.search(f["part"]):
            return f
        if best is None:
            best = f
    return best


def views_blocks(model, mirrors, letter, shift=90.0):
    """The model's mirror blocks (and, `letter` given, its cameras: <letter>-left/right) as (kind, name, part,
    position, rotation, size, outline) in the model's axes; a mirror's outline its glass's edge on its square
    (local_outline: None for the square), a camera's None."""
    out, names = [], set()
    for m in mirrors:
        arm_matrix = m["matrices"].get(m["arm"]) if m.get("animated") else None
        face = mirror_face(m, shift)
        if face is None and m["verdict"] not in ("named", "one", "by facing"):
            continue
        glasses = [face] if face is not None else m["glass"]
        panes = [c for c in m["candidates"] if PANE_NAME.search(c["part"])]
        for c in glasses:
            frame = glass_frame(c, arm_matrix, shift)
            side = side_of(c["part"], frame["centre"])
            if not re.search(r"(?i)(_l|_p|_r|lew|praw)[a-z]*$", c["part"]) and panes:
                side = side_of(panes[0]["part"], frame["centre"])
            name = side
            while name in names:
                name += "2"
            names.add(name)
            matrix = m["matrices"].get(c["part"])
            glass = fit_glass(frame, c.get("edge", []))
            pos, rot, size = local_square(glass, matrix, 0.002)
            outline = local_outline(c.get("edge", []), glass, matrix, cs.own_axes(model) == "gltf")
            out.append(("mirror", name, c["part"], pos, rot, size, outline))
            if letter:
                # The camera behind its window (a pane on the arm: the
                # Impuls's szybka_lusterko), else on the mirror.
                pane = panes[0] if panes else c
                pane_frame = glass_frame(pane, arm_matrix, shift) if pane is not c else frame
                pos, rot, size = local_square(pane_frame, m["matrices"].get(pane["part"]), 0.05)
                out.append(("camera", "%s-%s" % (letter, name), pane["part"], pos, rot, size, None))
    return out


def block_lines(blocks, mirror_x):
    """The blocks as .sd lines, in the model's axes or (mirror_x) mirrored in x (an .sd of MSTS axes beside a
    model of glTF's): x negated, the turns about y and z negated (ShapeAxes::mirrorRotation)."""
    lines = []
    f = lambda v: ("%.4f" % v).rstrip("0").rstrip(".") if v != 0 else "0"  # noqa: E731
    for kind, name, part, pos, rot, size, outline in blocks:
        if mirror_x:
            pos, rot = [-pos[0], pos[1], pos[2]], [rot[0], -rot[1], -rot[2]]
        place = "ShapeHierarchy ( \"%s\" ) Position ( %s ) Rotation ( %s )" % (
            part, " ".join(f(v) for v in pos), " ".join(f(v) for v in rot))
        if kind == "mirror":
            shape = (" Outline ( %s )" % " ".join("%s %s" % (f(x), f(y)) for x, y in outline)) if outline else ""
            lines.append("\tESD_TSREMirror ( Name ( \"%s\" ) %s Size ( %s %s 0 ) Far ( 300 )%s )"
                         % (name, place, f(size[0]), f(size[1]), shape))
        else:
            lines.append("\tESD_TSRECamera ( Name ( \"%s\" ) %s Fov ( 40 ) Resolution ( 280 186 ) RefreshRate ( 0.1 )"
                         " Far ( 300 ) )" % (name, place))
    return lines


def views_sd_text(model, blocks):
    """The model's .sd with these blocks (its earlier cameras and mirrors replaced), in the .sd's axes: a new one,
    or one with nothing placed yet, gets ESD_TSREAxes ( glTF ) beside an .e3d (the survey's values are the model's
    own)."""
    sd = cs.sd_path(model)
    if os.path.exists(cs.sd_read(model)):
        text = cs.read_sd(cs.sd_read(model)).replace("\r\n", "\n")
        for name in ("ESD_TSREMirror", "ESD_TSRECamera"):
            while cs.block_span(text, name) is not None:
                text = cs.remove_block(text, name)
        marked = []
        if not cs.AXES_LINE.search(text) and not cs.PLACED.search(text):
            marked = [cs.GLTF_LINE]
            axes = "gltf"
        else:
            axes = cs.text_axes(text)
        new = marked + block_lines(blocks, axes != "gltf")
        close = text.rstrip().rfind(")")
        text = text[:close].rstrip("\n") + "\n" + "\n".join(new) + "\n" + text[close:]
    else:
        text = "\n".join([cs.HEADER, "", "Shape ( %s" % os.path.basename(model), cs.GLTF_LINE]
                         + block_lines(blocks, False) + [")", ""])
    return sd, text


def write(folders, root, stage, archive, jobs):
    """Every MaSzyna model's mirrors (its glass found) and the Impuls monitors' cameras, staged as .sd files and
    packed as a set (<archive>.zip and -backup.zip) to apply over the game root."""
    cs.STAGE.update({"root": os.path.abspath(root), "dir": os.path.abspath(stage)})
    users = collections.defaultdict(set)
    letters, shifts = {}, {}
    for v in vehicles(folders):
        if not v.lower().endswith(".mmd"):
            continue
        text = cs.maszyna_text(v)
        m = re.search(r"(?i)\banimmirrorprefix:\s*(\S+)", text)
        prefix = m.group(1) if m else ""
        monitor = re.search(r"(?im)^\s*pyscreen:.*\b(%s)\b" % "|".join(MONITOR_SCRIPTS), text) is not None
        letter = re.match(r"^[^-]+-([a-z])", os.path.splitext(os.path.basename(v))[0])
        fiz = os.path.splitext(v)[0] + ".fiz"
        shift = None
        if os.path.exists(fiz):
            m = re.search(rb"(?i)MirrorMaxShift\s*=\s*([0-9.]+)", open(fiz, "rb").read())
            shift = float(m.group(1)) if m else None
        for model, kind, name in cs.maszyna_models(v):
            if kind == "shape" and model and model.lower().endswith(".e3d"):
                users[(model, prefix)].add(v)
                if shift and shift > 0:
                    shifts[model] = shift
                if monitor and letter:
                    letters[model] = letter.group(1)
    tasks = [("maszyna", model, None, prefix) for model, prefix in users]
    written, report = 0, []
    with multiprocessing.Pool(jobs) as pool:
        for task, r in pool.imap_unordered(job, tasks, chunksize=4):
            model = task[1]
            blocks = views_blocks(model, r.get("mirrors", []), letters.get(model), shifts.get(model, 90.0))
            if not blocks:
                continue
            sd, text = views_sd_text(model, blocks)
            cs.write_sd(sd, text)
            written += 1
            report.append("%s: %s" % (os.path.relpath(model, root),
                                      ", ".join("%s %s" % (b[0], b[1]) for b in blocks)))
    print("%d .sd staged" % written)
    readme = os.path.join(stage, "..", os.path.basename(archive) + "-README.md")
    with open(readme, "w") as f:
        f.write("# Mirrors and cameras (survey.py write)\n\nESD_TSREMirror blocks on MaSzyna models' glass (the "
                "survey's named, only or facing glass), ESD_TSRECamera blocks (<cab letter>-left/right) on the "
                "Impuls monitors' vehicles (newag_lusterka), in each model's .sd (new ones with ESD_TSREAxes ( glTF "
                ")). Apply: unzip over the game root; undo: the -backup.zip over it, then delete the files listed "
                "in NEW-SD.txt.\n\n" + "\n".join("- " + r for r in sorted(report)) + "\n")
    cs.archive_stage(root, archive, readme)


def main():
    if len(sys.argv) > 1 and sys.argv[1] == "write":
        wp = argparse.ArgumentParser(description="survey.py write: the mirrors' and cameras' .sd blocks as a set")
        wp.add_argument("folders", nargs="+")
        wp.add_argument("--root", required=True)
        wp.add_argument("--stage", required=True)
        wp.add_argument("--archive", required=True)
        wp.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) - 1))
        w = wp.parse_args(sys.argv[2:])
        write(w.folders, w.root, w.stage, w.archive, w.jobs)
        return
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("folders", nargs="+")
    ap.add_argument("--out", required=True)
    ap.add_argument("--tsre", default=TSRE)
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) - 1))
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)

    users = collections.defaultdict(list)   # (kind, model, prefix) -> vehicle files
    monitors = []
    missing = 0
    for v in vehicles(a.folders):
        if v.lower().endswith(".mmd"):
            text = cs.maszyna_text(v)
            m = re.search(r"(?i)\banimmirrorprefix:\s*(\S+)", text)
            prefix = m.group(1) if m else ""
            for line in re.findall(r"(?im)^\s*pyscreen:\s*(.+)$", text):
                # `target script params`, or MaSzyna's block form
                # `{ script target: t parameters: p }`.
                words = line.replace("{", " ").replace("}", " ").split()
                if line.lstrip().startswith("{"):
                    block = dict(re.findall(r"(?i)\b(target|parameters):\s*(\S+)", line))
                    plain = [w for w in words if not w.endswith(":") and w not in block.values()]
                    target, script, params = block.get("target", ""), plain[0] if plain else "", block.get(
                        "parameters", "")
                else:
                    target, script, params = words[0], words[1] if len(words) > 1 else "", " ".join(words[2:])
                if os.path.basename(script).lower() in MONITOR_SCRIPTS:
                    monitors.append({"vehicle": v, "target": target, "script": script, "params": params})
            for model, kind, name in cs.maszyna_models(v):
                if kind != "shape":
                    continue
                if model and model.lower().endswith(".e3d"):
                    users[("maszyna", model, prefix)].append(v)
                else:
                    missing += 1
        else:
            try:
                models = cs.msts_models(v)
            except Exception:
                continue
            for model, kind, name in models:
                if kind == "shape" and model:
                    users[("msts", model, "")].append(v)
    tasks = [(k[0], k[1], a.tsre, k[2]) for k in users]
    results = {}
    with multiprocessing.Pool(a.jobs) as pool:
        for i, (task, r) in enumerate(pool.imap_unordered(job, tasks, chunksize=4), 1):
            results[(task[0], task[1], task[3])] = r
            if i % 200 == 0:
                print(f"{i}/{len(tasks)}", file=sys.stderr)

    found = []
    for key, vs in sorted(users.items()):
        r = results.get(key, {})
        found.append({"kind": key[0], "model": key[1], "prefix": key[2], "vehicles": sorted(vs), **r})
    with open(os.path.join(a.out, "found.json"), "w") as f:
        json.dump({"models": found, "monitors": monitors, "maszynaModelsNotE3d": missing}, f, indent=1)
    write_report(a, found, monitors, missing)


def write_report(a, found, monitors, missing):
    lines = ["# Mirrors and mirror monitors (survey.py)", "",
             "Folders: " + ", ".join("`%s`" % f for f in a.folders), "",
             "Glass: `named` a part named as glass (szyb..., zwierciad..., glass) per side; `one` the only flat "
             "piece of the mirror's parts; `by facing` one per side facing back along the car the most. A "
             "candidate, not a proof: an MSTS mirror's glass is mostly a texture's region on its housing, so its "
             "`one` may be the arm's plate (the ED78's 0.57 x 0.51 m); sizes and normals in the model's space, "
             "its rest pose (a folding arm may rest folded).", ""]
    for kind, title in (("maszyna", "MaSzyna (.mmd, .e3d)"), ("msts", "MSTS and Open Rails (.eng/.wag, .s)")):
        rows = [r for r in found if r["kind"] == kind]
        with_mirrors = [r for r in rows if r.get("mirrors")]
        mirrors = [m for r in with_mirrors for m in r["mirrors"]]
        verdicts = collections.Counter(m["verdict"] for m in mirrors)
        lines += ["## " + title, "",
                  "| | Count |", "|---|---|",
                  "| Models | %d |" % len(rows),
                  "| Models with mirrors | %d (%d vehicle files) |" % (len(with_mirrors),
                                                                   sum(len(r["vehicles"]) for r in with_mirrors)),
                  "| Mirrors (arms or mirror parts) | %d |" % len(mirrors)]
        for v in ("named", "one", "by facing", "several", "none"):
            lines.append("| Glass: %s | %d |" % (v, verdicts.get(v, 0)))
        skipped = sum(1 for r in rows if r.get("skipped"))
        problems = [r for r in rows if r.get("problem")]
        if skipped:
            lines.append("| Shapes without a MIRROR matrix (not converted) | %d |" % skipped)
        lines.append("| Models not read | %d |" % len(problems))
        if kind == "maszyna":
            lines.append("| Models not .e3d (.t3d, not found) | %d |" % missing)
        lines.append("")
        mats = collections.Counter(c["material"] for m in mirrors for c in m["glass"])
        if mats:
            lines += ["Glass materials (chosen): " + ", ".join("`%s` %d" % kv for kv in mats.most_common(15)), ""]
        lines += ["| Model | Vehicles | Mirror | Glass | Pieces (part: size m, normal) |", "|---|---|---|---|---|"]
        for r in with_mirrors:
            model = os.path.relpath(r["model"], os.path.commonpath([r["model"]] + a.folders))
            for m in r["mirrors"]:
                shown = m["glass"] or m["candidates"]
                desc = "; ".join("%s: %gx%g, (%g %g %g)" % (c["part"], c["size"][0], c["size"][1], *c["normal"])
                                 for c in shown[:4]) + (" ..." if len(shown) > 4 else "")
                lines.append("| `%s` | %d | `%s` | %s | %s |" % (model, len(r["vehicles"]), m["arm"], m["verdict"],
                                                              desc or "-"))
        lines.append("")
        if problems:
            lines += ["Not read:", ""] + ["- `%s`: %s" % (r["model"], r["problem"]) for r in problems[:30]] + [""]
    lines += ["## Monitors (pyscreen scripts drawing mirror or camera pictures)", "",
              "| Vehicle | Screen part | Script | Parameters |", "|---|---|---|---|"]
    for m in monitors:
        lines.append("| `%s` | `%s` | `%s` | %s |" % (os.path.relpath(m["vehicle"], os.path.commonpath(
            [m["vehicle"]] + a.folders)), m["target"], m["script"], m["params"]))
    with open(os.path.join(a.out, "report.md"), "w") as f:
        f.write("\n".join(lines) + "\n")
    print(os.path.join(a.out, "report.md"))


if __name__ == "__main__":
    main()
