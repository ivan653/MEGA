"""L4: Lighting coverage, exterior windows, spawn clearances, and TilePort checks."""

from __future__ import annotations

from typing import Any

from .l2_navgrid import NavAnalysis
from .models import (
    AABB3D,
    EPS,
    MIN_WINDOW_WIDTH,
    PLAYER_RADIUS,
    Issue,
    get_level_bounds,
    parse_prop_boxes,
)


def validate_l4(level: dict[str, Any], nav: NavAnalysis) -> list[Issue]:
    issues: list[Issue] = []
    lv_id = str(level.get("id", "level"))
    floor_y = float(level.get("base_floor_y", 0))
    boxes = parse_prop_boxes(level)
    min_x, min_z, max_x, max_z = get_level_bounds(level, boxes)

    # 1. Lighting coverage: every reachable region >= 2.0 m² must have at least one light
    lit_regions: set[int] = set()

    def mark_light_pos(wx: float, wz: float) -> None:
        ix = min(nav.nx - 1, max(0, int((wx - nav.min_x) / nav.res)))
        iz = min(nav.nz - 1, max(0, int((wz - nav.min_z) / nav.res)))
        rid = nav.region_grid[iz * nav.nx + ix]
        if rid >= 0:
            lit_regions.add(rid)

    for lt in level.get("lights", []):
        pos = lt.get("position", [0, 0, 0])
        if len(pos) == 3:
            mark_light_pos(float(pos[0]), float(pos[2]))
    for b in boxes:
        if b.emissive:
            mark_light_pos(*b.center_xz)

    for rid, info in nav.regions.items():
        if info.reachable and info.area_m2 >= 2.0 and rid not in lit_regions:
            issues.append(
                Issue(
                    "ERROR",
                    "L4_UNLIT_REGION",
                    f"Reachable space ({info.area_m2:.1f} m²) at ({info.cx:.2f}, {info.cz:.2f}) has no emissive light source for LightBaker.",
                    level=lv_id,
                    coords=[info.cx, info.cz],
                    fix_hint="Add at least one WarmBulb, ReactorGlow, or SewerLamp light inside this space.",
                )
            )

    # 2. Window width checks (>= 1.50 m recommended)
    for b in boxes:
        if b.kind == "Window":
            w_span = max(b.sx, b.sz)
            if w_span < MIN_WINDOW_WIDTH - EPS:
                issues.append(
                    Issue(
                        "WARNING",
                        "L4_NARROW_WINDOW",
                        f"Window '{b.id}' is only {w_span:.2f} m wide (recommended >= {MIN_WINDOW_WIDTH:.2f} m).",
                        level=lv_id,
                        coords=list(b.center_xz),
                    )
                )

    # 3. Spawn collision checks against collidable walls & furniture
    colliders = [b for b in boxes if b.collidable and b.kind in ("Wall", "Pillar", "Furniture", "Window")]
    for sp in level.get("spawns", []):
        kind = sp.get("kind")
        if kind in ("door", "hatch", "ladder", "lamp", "moss_patch", "rat_burrow"):
            continue
        pos = sp.get("position", [0, 0, 0])
        if len(pos) != 3:
            continue
        sx, sy, sz = float(pos[0]), float(pos[1]), float(pos[2])
        r = PLAYER_RADIUS if kind in ("player", "robot") else 0.15
        probe = AABB3D("sp", "Cutout", "Air", sx - r, sy + 0.05, sz - r, sx + r, sy + 1.50, sz + r)
        for c in colliders:
            if c.overlaps_3d(probe, eps=0.01):
                issues.append(
                    Issue(
                        "ERROR",
                        "L4_SPAWN_COLLISION",
                        f"Spawn '{sp.get('id')}' ({kind}) at ({sx:.2f}, {sz:.2f}) intersects {c.kind} '{c.id}'.",
                        level=lv_id,
                        coords=[sx, sz],
                        fix_hint=f"Move spawn '{sp.get('id')}' clear of '{c.id}' by at least {r:.2f} m.",
                    )
                )
                break

    # 4. Horizontal TilePort obstruction checks
    for p in level.get("ports", []):
        side = p.get("side")
        off = float(p.get("offset_along", 0))
        pw = float(p.get("width", 1))
        ph = float(p.get("height", 2))
        py0 = floor_y + float(p.get("local_y", 0))
        if side == "South":
            pbox = AABB3D("port", "Cutout", "Air", min_x + off + 0.05, py0 + 0.05, max_z - 0.60, min_x + off + pw - 0.05, py0 + ph - 0.05, max_z)
        elif side == "North":
            pbox = AABB3D("port", "Cutout", "Air", min_x + off + 0.05, py0 + 0.05, min_z, min_x + off + pw - 0.05, py0 + ph - 0.05, min_z + 0.60)
        elif side == "West":
            pbox = AABB3D("port", "Cutout", "Air", min_x, py0 + 0.05, min_z + off + 0.05, min_x + 0.60, py0 + ph - 0.05, min_z + off + pw - 0.05)
        elif side == "East":
            pbox = AABB3D("port", "Cutout", "Air", max_x - 0.60, py0 + 0.05, min_z + off + 0.05, max_x, py0 + ph - 0.05, min_z + off + pw - 0.05)
        else:
            continue

        for c in colliders:
            if c.overlaps_3d(pbox, eps=0.02):
                issues.append(
                    Issue(
                        "ERROR",
                        "L4_PORT_BLOCKED",
                        f"TilePort '{p.get('port_tag')}' ({side}) is obstructed by {c.kind} '{c.id}'.",
                        level=lv_id,
                        coords=list(pbox.center_xz),
                        fix_hint=f"Clear '{c.id}' from the {side} TilePort opening.",
                    )
                )
                break

    return issues
