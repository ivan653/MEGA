#!/usr/bin/env python3
"""Rebuild the 4 limbs + 4 paw pads of assets/models/rat_stalker.obj into
muscular, organic, anatomically tapered quadruped limbs with domed rounded paws
matching docs/previews/rat_stalker_anim_scene.html proportions.

Preserves 100% of head, skull, ears, eyes, teeth, whiskers, tail, FurBase,
Shell1..4, FurCard, and the 16 claws (with their UVs/normals/materials).
"""
import math
from pathlib import Path

OBJ_PATH = Path("assets/models/rat_stalker.obj")

# Humanized quadruped proportions: broad shoulders (like a human on all fours) + pronounced pelvis!
OLD_CLAW_X = {"F": 0.275, "H": 0.200}
SHOULDER = {
    "FL": ( 0.355, 0.720,  0.240),
    "FR": (-0.355, 0.720,  0.240),
    "HL": ( 0.255, 0.680, -0.360),
    "HR": (-0.255, 0.680, -0.360),
}
MID = {
    "FL": ( 0.350, 0.370,  0.160),  # elbow bends BACK (-Z)
    "FR": (-0.350, 0.370,  0.160),
    "HL": ( 0.250, 0.360, -0.220),  # knee bends FORWARD (+Z)
    "HR": (-0.250, 0.360, -0.220),
}
PAW = {
    "FL": ( 0.340, 0.025,  0.360),
    "FR": (-0.340, 0.025,  0.360),
    "HL": ( 0.245, 0.025, -0.360),
    "HR": (-0.245, 0.025, -0.360),
}

# Anatomical oval radii (lat_x, sag_z) — strong deltoid shoulders, pronounced hips, crisp forearm/shin!
UPPER_PROFILE = {
    "F": [(0.00, 0.088, 0.112), (0.28, 0.076, 0.098), (0.68, 0.056, 0.070), (1.00, 0.048, 0.058)],
    "H": [(0.00, 0.094, 0.126), (0.28, 0.082, 0.112), (0.68, 0.060, 0.078), (1.00, 0.050, 0.062)],
}
LOWER_PROFILE = {
    "F": [(0.00, 0.048, 0.058), (0.26, 0.052, 0.064), (0.68, 0.038, 0.045), (1.00, 0.036, 0.042)],
    "H": [(0.00, 0.050, 0.062), (0.26, 0.055, 0.068), (0.68, 0.040, 0.046), (1.00, 0.037, 0.043)],
}


def vsub(a, b): return (a[0]-b[0], a[1]-b[1], a[2]-b[2])
def vadd(a, b): return (a[0]+b[0], a[1]+b[1], a[2]+b[2])
def vmul(a, s): return (a[0]*s, a[1]*s, a[2]*s)
def vdot(a, b): return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]
def vcross(a, b): return (a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0])
def vlen(a): return math.sqrt(vdot(a, a))
def vnorm(a):
    l = vlen(a)
    return (a[0]/l, a[1]/l, a[2]/l) if l > 1e-8 else (0.0, 1.0, 0.0)


def make_organic_limb_segment(p0, p1, profile, sides=10, is_upper=True):
    """Closed watertight oval-profiled muscular limb segment with spherical overlapping end caps."""
    axis = vnorm(vsub(p1, p0))
    L = vlen(vsub(p1, p0))
    # Lateral axis aligned close to world +X, sagittal axis forward/back
    lat = vnorm(vsub((1.0, 0.0, 0.0), vmul(axis, axis[0])))
    sag = vnorm(vcross(axis, lat))

    r0_lat, r0_sag = profile[0][1], profile[0][2]
    r1_lat, r1_sag = profile[-1][1], profile[-1][2]
    stations = [(-r0_sag * 0.55, r0_lat * 0.48, r0_sag * 0.48, 0.0)]
    for t, rl, rs in profile:
        stations.append((L * t, rl, rs, 0.12 + 0.76 * t))
    stations.append((L + r1_sag * 0.50, r1_lat * 0.46, r1_sag * 0.46, 1.0))

    verts, uvs, norms, faces = [], [], [], []
    for s_idx, (dist, rl, rs, vt_v) in enumerate(stations):
        center = vadd(p0, vmul(axis, dist))
        for k in range(sides):
            ang = 2.0 * math.pi * k / sides
            ca, sa = math.cos(ang), math.sin(ang)
            off = vadd(vmul(lat, ca * rl), vmul(sag, sa * rs))
            pos = vadd(center, off)
            n = vnorm(vadd(vmul(lat, ca / max(1e-4, rl)), vmul(sag, sa / max(1e-4, rs))))
            if s_idx == 0:
                n = vnorm(vadd(vmul(axis, -0.65), vmul(n, 0.75)))
            elif s_idx == len(stations) - 1:
                n = vnorm(vadd(vmul(axis, 0.65), vmul(n, 0.75)))
            verts.append(pos)
            norms.append(n)
            uvs.append((0.12 + 0.76 * (k / sides), 0.12 + 0.76 * vt_v))

    bot_idx = len(verts)
    verts.append(vadd(p0, vmul(axis, -r0_sag * 0.72)))
    norms.append(vmul(axis, -1.0))
    uvs.append((0.5, 0.10))

    top_idx = len(verts)
    verts.append(vadd(p1, vmul(axis, r1_sag * 0.68)))
    norms.append(axis)
    uvs.append((0.5, 0.90))

    for r in range(len(stations) - 1):
        b0 = r * sides
        b1 = (r + 1) * sides
        for k in range(sides):
            kn = (k + 1) % sides
            faces.append((b0 + k, b0 + kn, b1 + kn))
            faces.append((b0 + k, b1 + kn, b1 + k))
    for k in range(sides):
        kn = (k + 1) % sides
        faces.append((bot_idx, kn, k))
    top_ring = (len(stations) - 1) * sides
    for k in range(sides):
        kn = (k + 1) % sides
        faces.append((top_idx, top_ring + k, top_ring + kn))

    return verts, uvs, norms, faces


def make_organic_paw(anchor, is_front=True):
    """Sculpted domed organic quadruped paw (rounded heel, soft arch, tapered toe pad)."""
    ax, ay, az = anchor
    # Cross-sections along paw length (dz from ankle center, half_width, top_height, bot_height)
    if is_front:
        sections = [
            (-0.068, 0.022, 0.026, 0.004),  # rounded heel back
            (-0.032, 0.042, 0.056, 0.000),  # ankle dome rising into wrist
            ( 0.028, 0.054, 0.048, 0.000),  # arched metatarsal
            ( 0.088, 0.064, 0.032, 0.000),  # splayed knuckles bridging to claws
            ( 0.128, 0.052, 0.018, 0.002),  # tapered rounded toe front
        ]
    else:
        sections = [
            (-0.074, 0.024, 0.028, 0.004),  # rounded heel back
            (-0.034, 0.044, 0.060, 0.000),  # ankle dome rising into ankle
            ( 0.035, 0.056, 0.046, 0.000),  # arched hind foot
            ( 0.105, 0.066, 0.030, 0.000),  # wide toe knuckles
            ( 0.148, 0.054, 0.017, 0.002),  # tapered rounded toe front
        ]

    sides = 10
    verts, uvs, norms, faces = [], [], [], []
    for s_idx, (dz, hw, top_h, bot_h) in enumerate(sections):
        mid_h = 0.5 * (top_h + bot_h)
        rh = 0.5 * (top_h - bot_h)
        vt_v = s_idx / (len(sections) - 1)
        for k in range(sides):
            ang = 2.0 * math.pi * k / sides
            ca, sa = math.cos(ang), math.sin(ang)
            x = ax + ca * hw
            # Flatten underside gently on ground (y >= 0.000)
            y = max(0.0, mid_h + sa * rh)
            if sa < -0.25:
                y = bot_h
            z = az + dz
            verts.append((x, y, z))
            norms.append(vnorm((ca * 0.75, max(-0.85, sa) if sa < -0.25 else sa, 0.18 if s_idx == len(sections)-1 else (-0.18 if s_idx == 0 else 0.0))))
            uvs.append((0.18 + 0.64 * (k / sides), 0.18 + 0.64 * vt_v))

    heel_idx = len(verts)
    verts.append((ax, 0.016, az + sections[0][0] - 0.016))
    norms.append((0.0, 0.2, -1.0))
    uvs.append((0.5, 0.12))

    toe_idx = len(verts)
    verts.append((ax, 0.010, az + sections[-1][0] + 0.018))
    norms.append((0.0, -0.1, 1.0))
    uvs.append((0.5, 0.88))

    for r in range(len(sections) - 1):
        b0 = r * sides
        b1 = (r + 1) * sides
        for k in range(sides):
            kn = (k + 1) % sides
            faces.append((b0 + k, b0 + kn, b1 + kn))
            faces.append((b0 + k, b1 + kn, b1 + k))
    for k in range(sides):
        kn = (k + 1) % sides
        faces.append((heel_idx, kn, k))
    top_ring = (len(sections) - 1) * sides
    for k in range(sides):
        kn = (k + 1) % sides
        faces.append((toe_idx, top_ring + k, top_ring + kn))

    return verts, uvs, norms, faces


def main():
    lines = OBJ_PATH.read_text().splitlines()
    header = []
    verts, uvs, norms = [], [], []
    face_records = []
    cur_mat = "none"

    for line in lines:
        s = line.strip()
        if s.startswith("mtllib ") or s.startswith("o ") or s.startswith("g "):
            header.append(line)
        elif s.startswith("v "):
            verts.append(list(map(float, s.split()[1:4])))
        elif s.startswith("vt "):
            uvs.append(list(map(float, s.split()[1:3])))
        elif s.startswith("vn "):
            norms.append(list(map(float, s.split()[1:4])))
        elif s.startswith("usemtl "):
            cur_mat = s.split()[1]
        elif s.startswith("f "):
            toks = []
            for tok in s.split()[1:]:
                parts = tok.split("/")
                vi = int(parts[0]) - 1
                ti = int(parts[1]) - 1 if len(parts) > 1 and parts[1] else -1
                ni = int(parts[2]) - 1 if len(parts) > 2 and parts[2] else -1
                toks.append((vi, ti, ni))
            face_records.append((cur_mat, toks))

    n = len(verts)
    parent = list(range(n))
    def find(x):
        while parent[x] != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x
    def union(a, b):
        ra, rb = find(a), find(b)
        if ra != rb:
            parent[ra] = rb

    pos_map = {}
    for i, v in enumerate(verts):
        k = (round(v[0]*10000), round(v[1]*10000), round(v[2]*10000))
        if k in pos_map:
            union(i, pos_map[k])
        else:
            pos_map[k] = i
    for _, toks in face_records:
        for t in toks[1:]:
            union(toks[0][0], t[0])

    island_bounds = {}
    for i, v in enumerate(verts):
        r = find(i)
        if r not in island_bounds:
            island_bounds[r] = [list(v), list(v), 0]
        else:
            for c in range(3):
                island_bounds[r][0][c] = min(island_bounds[r][0][c], v[c])
                island_bounds[r][1][c] = max(island_bounds[r][1][c], v[c])
            island_bounds[r][2] += 1

    # Drop old leg shafts (cnt >= 40) AND old paw pads (mx.y < 0.080 and cnt >= 10),
    # shift existing 16 claws laterally to match widened PAW anchors,
    # and gently sculpt wider humanoid shoulders + waist taper + pronounced pelvis on torso!
    drop_roots = set()
    claw_shift = {}
    for r, (mn, mx, cnt) in island_bounds.items():
        midX = 0.5 * (mn[0] + mx[0])
        midZ = 0.5 * (mn[2] + mx[2])
        if abs(midX) > 0.12 and -0.58 < midZ < 0.65:
            if mn[1] < 0.34 and mx[1] > 0.30 and cnt >= 40:
                drop_roots.add(r)
            elif mx[1] < 0.080 and cnt >= 10:
                drop_roots.add(r)
            elif mx[1] < 0.040 and cnt == 6:
                side = 1.0 if midX > 0.0 else -1.0
                kind = "F" if midZ > 0.0 else "H"
                target_x = abs(PAW[kind + "L"][0])
                claw_shift[r] = side * (target_x - OLD_CLAW_X[kind])

    # Apply lateral shift to claws + humanized shoulder/waist/pelvis sculpting on torso
    for i, v in enumerate(verts):
        r = find(i)
        if r in claw_shift:
            v[0] += claw_shift[r]
        elif r not in drop_roots:
            # Exclude head (z > 0.56 & y > 0.72) and tail (z < -0.58)
            vx, vy, vz = v[0], v[1], v[2]
            if -0.56 <= vz <= 0.54 and 0.34 <= vy <= 1.24:
                w_sh = math.exp(-((vz - 0.24) / 0.22) ** 2)
                w_pel = math.exp(-((vz + 0.34) / 0.19) ** 2)
                w_waist = math.exp(-((vz + 0.06) / 0.14) ** 2)
                sx = 1.0 + 0.24 * w_sh + 0.18 * w_pel - 0.06 * w_waist
                v[0] = vx * sx

    print(f"Dropping {len(drop_roots)} leg shaft + paw islands (expected 8), shifting {len(claw_shift)} claws")
    assert len(drop_roots) == 8, f"Expected 8 islands (4 shafts + 4 paws), got {len(drop_roots)}"

    kept_faces = [(m, toks) for (m, toks) in face_records if find(toks[0][0]) not in drop_roots]

    used_v = sorted({t[0] for _, toks in kept_faces for t in toks})
    used_vt = sorted({t[1] for _, toks in kept_faces for t in toks if t[1] >= 0})
    used_vn = sorted({t[2] for _, toks in kept_faces for t in toks if t[2] >= 0})
    v_remap = {old: idx for idx, old in enumerate(used_v)}
    vt_remap = {old: idx for idx, old in enumerate(used_vt)}
    vn_remap = {old: idx for idx, old in enumerate(used_vn)}

    new_v = [tuple(verts[i]) for i in used_v]
    new_vt = [tuple(uvs[i]) for i in used_vt]
    new_vn = [tuple(norms[i]) for i in used_vn]
    new_faces = [
        (m, [(v_remap[vi], vt_remap[ti] if ti >= 0 else -1, vn_remap[ni] if ni >= 0 else -1) for vi, ti, ni in toks])
        for m, toks in kept_faces
    ]

    # Append 8 sculpted muscular limb segments + 4 organic domed paws
    for leg in ["FL", "FR", "HL", "HR"]:
        kind = leg[0]
        is_front = (kind == "F")
        for (p0, p1, prof, is_up) in [
            (SHOULDER[leg], MID[leg], UPPER_PROFILE[kind], True),
            (MID[leg], PAW[leg], LOWER_PROFILE[kind], False),
        ]:
            cv, cvt, cvn, cf = make_organic_limb_segment(p0, p1, prof, sides=10, is_upper=is_up)
            vo, to, no = len(new_v), len(new_vt), len(new_vn)
            new_v.extend(cv); new_vt.extend(cvt); new_vn.extend(cvn)
            for a, b, c in cf:
                new_faces.append(("SkinLimbs", [(vo+a, to+a, no+a), (vo+b, to+b, no+b), (vo+c, to+c, no+c)]))

        pv, pvt, pvn, pf = make_organic_paw(PAW[leg], is_front=is_front)
        vo, to, no = len(new_v), len(new_vt), len(new_vn)
        new_v.extend(pv); new_vt.extend(pvt); new_vn.extend(pvn)
        for a, b, c in pf:
            new_faces.append(("SkinLimbs", [(vo+a, to+a, no+a), (vo+b, to+b, no+b), (vo+c, to+c, no+c)]))

    mat_order, mat_buckets = [], {}
    for m, toks in new_faces:
        if m not in mat_buckets:
            mat_order.append(m)
            mat_buckets[m] = []
        mat_buckets[m].append(toks)

    out = ["# Organic muscular limbs & domed paws rebuilt via tools/rebuild_rat_stalker_legs.py"]
    out.extend(header)
    out.extend(f"v {vx:.6f} {vy:.6f} {vz:.6f}" for vx, vy, vz in new_v)
    out.extend(f"vt {u:.6f} {v:.6f}" for u, v in new_vt)
    out.extend(f"vn {nx:.6f} {ny:.6f} {nz:.6f}" for nx, ny, nz in new_vn)
    for m in mat_order:
        out.append(f"usemtl {m}")
        for toks in mat_buckets[m]:
            out.append("f " + " ".join(f"{vi+1}/{ti+1}/{ni+1}" if (ti>=0 and ni>=0) else f"{vi+1}" for vi, ti, ni in toks))

    OBJ_PATH.write_text("\n".join(out) + "\n")
    print(f"Wrote {OBJ_PATH}: {len(new_v)} verts, {len(new_faces)} faces")


if __name__ == "__main__":
    main()
