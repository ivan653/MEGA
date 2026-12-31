"""L1: 3D geometry integrity, overlaps, micro-gaps (slivers), and wall-junction checks."""

from __future__ import annotations

from typing import Any

from .models import AABB3D, EPS, Issue, get_level_bounds, parse_prop_boxes


def validate_l1(level: dict[str, Any]) -> list[Issue]:
    issues: list[Issue] = []
    lv_id = str(level.get("id", "level"))
    boxes = parse_prop_boxes(level)
    min_x, min_z, max_x, max_z = get_level_bounds(level, boxes)

    # 1. Bounds check
    for b in boxes:
        if b.x0 < min_x - EPS or b.x1 > max_x + EPS or b.z0 < min_z - EPS or b.z1 > max_z + EPS:
            issues.append(
                Issue(
                    "ERROR",
                    "L1_OUT_OF_BOUNDS",
                    f"prop_box '{b.id}' [{b.x0:.2f},{b.z0:.2f}]-[{b.x1:.2f},{b.z1:.2f}] exceeds level bounds [{min_x:.2f},{min_z:.2f}]-[{max_x:.2f},{max_z:.2f}].",
                    level=lv_id,
                    coords=list(b.center_xz),
                )
            )

    # 2. 3D overlap & duplicate detection
    n = len(boxes)
    for i in range(n):
        a = boxes[i]
        if a.kind == "Cutout":
            continue
        for j in range(i + 1, n):
            b = boxes[j]
            if b.kind == "Cutout":
                continue
            if not a.overlaps_3d(b, eps=0.005):
                continue

            ox = min(a.x1, b.x1) - max(a.x0, b.x0)
            oy = min(a.y1, b.y1) - max(a.y0, b.y0)
            oz = min(a.z1, b.z1) - max(a.z0, b.z0)

            # Exact or near-exact duplicate
            if (
                abs(a.x0 - b.x0) < 0.01
                and abs(a.y0 - b.y0) < 0.01
                and abs(a.z0 - b.z0) < 0.01
                and abs(a.x1 - b.x1) < 0.01
                and abs(a.y1 - b.y1) < 0.01
                and abs(a.z1 - b.z1) < 0.01
            ):
                issues.append(
                    Issue(
                        "ERROR",
                        "L1_DUPLICATE_PROP",
                        f"prop_box '{a.id}' and '{b.id}' occupy identical 3D coordinates.",
                        level=lv_id,
                        coords=list(a.center_xz),
                        fix_hint=f"Remove duplicate prop_box '{b.id}'.",
                    )
                )
                continue

            # Furniture overlapping Wall / Furniture
            if "Furniture" in (a.kind, b.kind):
                issues.append(
                    Issue(
                        "ERROR",
                        "L1_FURNITURE_COLLISION",
                        f"{a.kind} '{a.id}' intersects {b.kind} '{b.id}' by {ox:.2f}x{oy:.2f}x{oz:.2f} m.",
                        level=lv_id,
                        coords=[(max(a.x0, b.x0) + min(a.x1, b.x1)) * 0.5, (max(a.z0, b.z0) + min(a.z1, b.z1)) * 0.5],
                        fix_hint="Move or resize furniture so it does not penetrate walls or other furniture.",
                    )
                )
            elif a.kind in ("Wall", "Pillar") and b.kind in ("Wall", "Pillar"):
                # Small corner overlaps cause Z-fighting in WorldMesher
                issues.append(
                    Issue(
                        "WARNING",
                        "L1_WALL_OVERLAP",
                        f"{a.kind} '{a.id}' overlaps {b.kind} '{b.id}' by {ox:.2f}x{oy:.2f}x{oz:.2f} m (risk of Z-fighting).",
                        level=lv_id,
                        coords=[(max(a.x0, b.x0) + min(a.x1, b.x1)) * 0.5, (max(a.z0, b.z0) + min(a.z1, b.z1)) * 0.5],
                        fix_hint="Butt wall segments cleanly face-to-face instead of overlapping.",
                    )
                )

    # 3. Micro-gap / sliver check between stairs/FloorSlabs and adjacent walls
    slabs = [b for b in boxes if b.kind == "FloorSlab" and b.collidable]
    walls = [b for b in boxes if b.kind in ("Wall", "Pillar") and b.collidable]
    reported_sliver_walls: set[tuple[str, str]] = set()
    for s in slabs:
        for w in walls:
            if not s.overlaps_y(w.y0, w.y1):
                continue
            # Check X-sliver when Z overlaps
            if min(s.z1, w.z1) - max(s.z0, w.z0) > 0.10:
                dx = max(s.x0, w.x0) - min(s.x1, w.x1)
                if 0.01 < dx < 0.25:
                    key = (w.id, f"x_{round(dx,2)}")
                    if key not in reported_sliver_walls:
                        reported_sliver_walls.add(key)
                        issues.append(
                            Issue(
                                "ERROR",
                                "L1_STAIR_WALL_GAP",
                                f"Sliver gap of {dx:.2f} m between {s.kind} '{s.id}' and {w.kind} '{w.id}' along X.",
                                level=lv_id,
                                coords=[min(s.x1, w.x1) + dx * 0.5, (max(s.z0, w.z0) + min(s.z1, w.z1)) * 0.5],
                                fix_hint=f"Flush '{s.id}' (and its stair flight) against '{w.id}' to eliminate the {dx:.2f} m crevice.",
                            )
                        )
            # Check Z-sliver when X overlaps
            if min(s.x1, w.x1) - max(s.x0, w.x0) > 0.10:
                dz = max(s.z0, w.z0) - min(s.z1, w.z1)
                if 0.01 < dz < 0.25:
                    key = (w.id, f"z_{round(dz,2)}")
                    if key not in reported_sliver_walls:
                        reported_sliver_walls.add(key)
                        issues.append(
                            Issue(
                                "ERROR",
                                "L1_STAIR_WALL_GAP",
                                f"Sliver gap of {dz:.2f} m between {s.kind} '{s.id}' and {w.kind} '{w.id}' along Z.",
                                level=lv_id,
                                coords=[(max(s.x0, w.x0) + min(s.x1, w.x1)) * 0.5, min(s.z1, w.z1) + dz * 0.5],
                                fix_hint=f"Flush '{s.id}' against '{w.id}' to eliminate the {dz:.2f} m crevice.",
                            )
                        )

    # 4. Floating / disconnected short wall stubs (<= 0.80 m touching 0 other walls/pillars)
    floor_y = float(level.get("base_floor_y", 0))
    full_walls = [w for w in walls if w.y0 <= floor_y + 0.10 and w.y1 >= floor_y + 1.80]
    for w in full_walls:
        if max(w.sx, w.sz) > 0.80:
            continue
        touches = sum(
            1
            for other in full_walls
            if other.id != w.id and w.dist_xz(other)[0] <= 0.05
        )
        if touches == 0:
            issues.append(
                Issue(
                    "ERROR",
                    "L1_FLOATING_WALL_STUB",
                    f"Short {w.kind} '{w.id}' ({w.sx:.2f}x{w.sz:.2f} m) at ({w.center_xz[0]:.2f}, {w.center_xz[1]:.2f}) is disconnected from all other walls.",
                    level=lv_id,
                    coords=list(w.center_xz),
                    fix_hint=f"Connect '{w.id}' to an adjacent wall/partition or remove the floating stub.",
                )
            )

    return issues
