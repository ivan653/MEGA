#!/usr/bin/env python3
"""
Automated Topology, Watertightness, Inter-Island Gap & Symmetry Analyzer for MEGA .obj assets.

Usage:
  python3 tools/validate_obj.py assets/models/saber_stag.obj [--max-gap-mm 4.0] [--allow-joint-gaps]
"""

import argparse
import math
import os
import sys


def v_sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def v_add(a, b):
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def v_mul(a, s):
    return (a[0] * s, a[1] * s, a[2] * s)


def v_dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def v_cross(a, b):
    return (
        a[1] * b[2] - a[2] * b[1],
        a[2] * b[0] - a[0] * b[2],
        a[0] * b[1] - a[1] * b[0],
    )


def v_len_sq(a):
    return v_dot(a, a)


def v_len(a):
    return math.sqrt(v_len_sq(a))


def point_tri_dist_sq(p, a, b, c):
    ab = v_sub(b, a)
    ac = v_sub(c, a)
    ap = v_sub(p, a)
    d1, d2 = v_dot(ab, ap), v_dot(ac, ap)
    if d1 <= 0.0 and d2 <= 0.0:
        return v_len_sq(ap)
    bp = v_sub(p, b)
    d3, d4 = v_dot(ab, bp), v_dot(ac, bp)
    if d3 >= 0.0 and d4 <= d3:
        return v_len_sq(bp)
    vc = d1 * d4 - d3 * d2
    if vc <= 0.0 and d1 >= 0.0 and d3 <= 0.0:
        v = d1 / (d1 - d3)
        return v_len_sq(v_sub(p, v_add(a, v_mul(ab, v))))
    cp = v_sub(p, c)
    d5, d6 = v_dot(ab, cp), v_dot(ac, cp)
    if d6 >= 0.0 and d5 <= d6:
        return v_len_sq(cp)
    vb = d5 * d2 - d1 * d6
    if vb <= 0.0 and d2 >= 0.0 and d6 <= 0.0:
        w = d2 / (d2 - d6)
        return v_len_sq(v_sub(p, v_add(a, v_mul(ac, w))))
    va = d3 * d6 - d5 * d4
    if va <= 0.0 and (d4 - d3) >= 0.0 and (d5 - d6) >= 0.0:
        w = (d4 - d3) / ((d4 - d3) + (d5 - d6))
        return v_len_sq(v_sub(p, v_add(b, v_mul(v_sub(c, b), w))))
    denom = 1.0 / (va + vb + vc)
    v = vb * denom
    w = vc * denom
    return v_len_sq(v_sub(p, v_add(a, v_add(v_mul(ab, v), v_mul(ac, w)))))


def seg_intersects_tri(p0, p1, a, b, c):
    d = v_sub(p1, p0)
    e1 = v_sub(b, a)
    e2 = v_sub(c, a)
    h = v_cross(d, e2)
    det = v_dot(e1, h)
    if abs(det) < 1e-10:
        return False
    inv = 1.0 / det
    s = v_sub(p0, a)
    u = inv * v_dot(s, h)
    if u < 0.0 or u > 1.0:
        return False
    q = v_cross(s, e1)
    v = inv * v_dot(d, q)
    if v < 0.0 or u + v > 1.0:
        return False
    t = inv * v_dot(e2, q)
    return 0.0 <= t <= 1.0


def point_inside_closed(p, tris, mn, mx):
    if p[0] < mn[0] or p[0] > mx[0] or p[1] < mn[1] or p[1] > mx[1] or p[2] < mn[2] or p[2] > mx[2]:
        return False
    rd = (0.9137, 0.3419, 0.2193)
    rl = v_len(rd)
    rd = (rd[0] / rl, rd[1] / rl, rd[2] / rl)
    hits = 0
    for a, b, c in tris:
        e1 = v_sub(b, a)
        e2 = v_sub(c, a)
        h = v_cross(rd, e2)
        det = v_dot(e1, h)
        if abs(det) < 1e-10:
            continue
        inv = 1.0 / det
        s = v_sub(p, a)
        u = inv * v_dot(s, h)
        if u < 0.0 or u > 1.0:
            continue
        q = v_cross(s, e1)
        v = inv * v_dot(rd, q)
        if v < 0.0 or u + v > 1.0:
            continue
        if inv * v_dot(e2, q) > 1e-6:
            hits += 1
    return (hits & 1) != 0


def aabb_dist_sq(mn_a, mx_a, mn_b, mx_b):
    dx = max(0.0, mn_a[0] - mx_b[0], mn_b[0] - mx_a[0])
    dy = max(0.0, mn_a[1] - mx_b[1], mn_b[1] - mx_a[1])
    dz = max(0.0, mn_a[2] - mx_b[2], mn_b[2] - mx_a[2])
    return dx * dx + dy * dy + dz * dz


def analyze_obj(path, max_gap_mm=4.0, allow_joint_gaps=False):
    raw_verts, raw_norms, faces = [], [], []
    mtl_lib = None
    used_mtls = set()

    with open(path, "r", encoding="utf-8") as f:
        for line in f:
            line = line.split("#", 1)[0].strip()
            if not line:
                continue
            p = line.split()
            if p[0] == "mtllib" and len(p) > 1:
                mtl_lib = p[1]
            elif p[0] == "usemtl" and len(p) > 1:
                used_mtls.add(p[1])
            elif p[0] == "v":
                raw_verts.append(tuple(map(float, p[1:4])))
            elif p[0] == "vn":
                raw_norms.append(tuple(map(float, p[1:4])))
            elif p[0] == "f":
                corners = []
                for tok in p[1:]:
                    sp = tok.split("/")
                    vi = int(sp[0]) - 1
                    vni = int(sp[2]) - 1 if len(sp) > 2 and sp[2] else -1
                    corners.append((vi, vni))
                for k in range(2, len(corners)):
                    faces.append((corners[0], corners[k - 1], corners[k]))

    errors, warnings = [], []
    if not raw_verts or not faces:
        errors.append("Mesh is empty.")
        return errors, warnings

    if mtl_lib:
        mtl_path = os.path.join(os.path.dirname(path), mtl_lib)
        if not os.path.exists(mtl_path):
            errors.append(f"Referenced mtllib '{mtl_lib}' does not exist.")

    # Weld vertices at 0.1 mm
    pos_map = {}
    welded_pos = []
    welded_of = []
    for v in raw_verts:
        k = (round(v[0] * 10000), round(v[1] * 10000), round(v[2] * 10000))
        if k not in pos_map:
            pos_map[k] = len(welded_pos)
            welded_pos.append(v)
        welded_of.append(pos_map[k])

    uf = list(range(len(welded_pos)))

    def find(x):
        while uf[x] != x:
            uf[x] = uf[uf[x]]
            x = uf[x]
        return x

    degen = 0
    flipped_vn = 0
    for c0, c1, c2 in faces:
        w0, w1, w2 = welded_of[c0[0]], welded_of[c1[0]], welded_of[c2[0]]
        uf[find(w0)] = find(w1)
        uf[find(w0)] = find(w2)
        p0, p1, p2 = welded_pos[w0], welded_pos[w1], welded_pos[w2]
        cn = v_cross(v_sub(p1, p0), v_sub(p2, p0))
        da = v_len(cn)
        if w0 == w1 or w1 == w2 or w2 == w0 or da < 1e-9:
            degen += 1
            continue
        gn = (cn[0] / da, cn[1] / da, cn[2] / da)
        for _, vni in (c0, c1, c2):
            if 0 <= vni < len(raw_norms):
                vn = raw_norms[vni]
                if v_dot(gn, vn) <= 0.0:
                    flipped_vn += 1
                    break

    if degen:
        errors.append(f"{degen} degenerate zero-area triangles.")
    if flipped_vn:
        errors.append(f"{flipped_vn} triangles have CCW winding opposing vn (backface-culling holes).")

    # Group connected islands
    isl_map = {}
    isl_verts = []
    isl_tris = []
    isl_he = []
    isl_vol = []
    isl_bounds = []

    for w, p in enumerate(welded_pos):
        r = find(w)
        if r not in isl_map:
            isl_map[r] = len(isl_verts)
            isl_verts.append([])
            isl_tris.append([])
            isl_he.append({})
            isl_vol.append(0.0)
            isl_bounds.append([list(p), list(p)])
        idx = isl_map[r]
        isl_verts[idx].append(p)
        for d in range(3):
            isl_bounds[idx][0][d] = min(isl_bounds[idx][0][d], p[d])
            isl_bounds[idx][1][d] = max(isl_bounds[idx][1][d], p[d])

    for c0, c1, c2 in faces:
        w0, w1, w2 = welded_of[c0[0]], welded_of[c1[0]], welded_of[c2[0]]
        if w0 == w1 or w1 == w2 or w2 == w0:
            continue
        idx = isl_map[find(w0)]
        p0, p1, p2 = welded_pos[w0], welded_pos[w1], welded_pos[w2]
        isl_tris[idx].append((p0, p1, p2))
        isl_vol[idx] += v_dot(p0, v_cross(p1, p2)) / 6.0
        he = isl_he[idx]
        for u, v in ((w0, w1), (w1, w2), (w2, w0)):
            he[(u, v)] = he.get((u, v), 0) + 1

    open_edges = 0
    non_manifold = 0
    isl_open = []
    for idx, he in enumerate(isl_he):
        oe = 0
        for (u, v), cnt in he.items():
            rc = he.get((v, u), 0)
            if cnt == 1 and rc == 0:
                oe += 1
            elif cnt > 1 or (cnt + rc) != 2:
                non_manifold += 1
        isl_open.append(oe)
        open_edges += oe
        if oe == 0 and isl_vol[idx] < -1e-9:
            errors.append(f"Island #{idx} has negative signed volume ({isl_vol[idx]*1e6:.2f} cm^3 -> inside-out!).")

    if open_edges:
        warnings.append(f"{open_edges} open boundary half-edges (unclosed cap or hole).")
    if non_manifold:
        warnings.append(f"{non_manifold} non-manifold or opposing-winding shared edges.")

    # Inter-island air gap check via Prim's MST from largest-volume trunk
    n_isl = len(isl_verts)
    max_gap_m = 0.0
    if n_isl > 1 and not allow_joint_gaps:
        root = max(range(n_isl), key=lambda k: abs(isl_vol[k]))

        def pair_gap_sq(a, b, ub_sq):
            b_sq = aabb_dist_sq(isl_bounds[a][0], isl_bounds[a][1], isl_bounds[b][0], isl_bounds[b][1])
            if b_sq >= ub_sq:
                return b_sq
            sm, lg = (a, b) if len(isl_verts[a]) <= len(isl_verts[b]) else (b, a)
            if isl_open[lg] == 0:
                for p in isl_verts[sm]:
                    if point_inside_closed(p, isl_tris[lg], isl_bounds[lg][0], isl_bounds[lg][1]):
                        return 0.0
            if b_sq == 0.0:
                for t1 in isl_tris[sm]:
                    for t2 in isl_tris[lg]:
                        if (seg_intersects_tri(t1[0], t1[1], *t2) or
                                seg_intersects_tri(t1[1], t1[2], *t2) or
                                seg_intersects_tri(t1[2], t1[0], *t2)):
                            return 0.0
            best = ub_sq
            for src, dst in ((sm, lg), (lg, sm)):
                for p in isl_verts[src]:
                    if aabb_dist_sq(p, p, isl_bounds[dst][0], isl_bounds[dst][1]) >= best:
                        continue
                    for tri in isl_tris[dst]:
                        ds = point_tri_dist_sq(p, *tri)
                        if ds < best:
                            best = ds
            return best

        in_tree = [False] * n_isl
        in_tree[root] = True
        dist_sq = [float("inf")] * n_isl
        parent = [-1] * n_isl
        for k in range(n_isl):
            if k != root:
                dist_sq[k] = pair_gap_sq(root, k, dist_sq[k])
                parent[k] = root
        for _ in range(1, n_isl):
            nxt = min((k for k in range(n_isl) if not in_tree[k]), key=lambda k: dist_sq[k])
            in_tree[nxt] = True
            gap_m = math.sqrt(max(0.0, dist_sq[nxt]))
            max_gap_m = max(max_gap_m, gap_m)
            if gap_m * 1000.0 > max_gap_mm:
                c = [(isl_bounds[nxt][0][d] + isl_bounds[nxt][1][d]) * 0.5 for d in range(3)]
                warnings.append(
                    f"Island #{nxt} at ({c[0]:.3f}, {c[1]:.3f}, {c[2]:.3f}) floats with "
                    f"{gap_m*1000.0:.2f} mm gap from island #{parent[nxt]}!"
                )
            for k in range(n_isl):
                if not in_tree[k]:
                    cand = pair_gap_sq(nxt, k, dist_sq[k])
                    if cand < dist_sq[k]:
                        dist_sq[k] = cand
                        parent[k] = nxt

    # Ground contact & Bilateral symmetry
    xs = [p[0] for p in welded_pos]
    ys = [p[1] for p in welded_pos]
    zs = [p[2] for p in welded_pos]
    if abs(min(ys)) > 0.002:
        warnings.append(f"Ungrounded rest pose: min.y = {min(ys):.4f} m (expected 0.0000 m).")

    asym = 0
    lat = 0
    for p in welded_pos:
        if abs(p[0]) <= 0.003:
            continue
        lat += 1
        mp = (-p[0], p[1], p[2])
        if not any(v_len_sq(v_sub(q, mp)) <= 0.003 * 0.003 for q in welded_pos):
            asym += 1
    if lat > 0 and (asym / lat) > 0.02:
        warnings.append(f"Bilateral asymmetry: {asym}/{lat} lateral vertices lack a (-x, y, z) mirror.")

    status = "FAIL" if errors else ("WARN" if warnings else "PASS")
    print(
        f"[{status}] {path} | tris={len(faces)} welded={len(welded_pos)} islands={n_isl} "
        f"bounds=({max(xs)-min(xs):.3f}x{max(ys)-min(ys):.3f}x{max(zs)-min(zs):.3f}m) "
        f"maxGap={max_gap_m*1000.0:.2f}mm errors={len(errors)} warnings={len(warnings)}"
    )
    for e in errors:
        print(f"  - [ERROR] {e}")
    for w in warnings:
        print(f"  - [WARN]  {w}")
    return errors, warnings


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("obj_files", nargs="+")
    ap.add_argument("--max-gap-mm", type=float, default=4.0)
    ap.add_argument("--allow-joint-gaps", action="store_true")
    args = ap.parse_args()

    exit_code = 0
    for path in args.obj_files:
        errs, warns = analyze_obj(path, args.max_gap_mm, args.allow_joint_gaps)
        if errs or warns:
            exit_code = 1
    sys.exit(exit_code)


if __name__ == "__main__":
    main()
