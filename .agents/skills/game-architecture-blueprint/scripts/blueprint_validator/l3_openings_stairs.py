"""L3: Doors, archways, staircase geometry, landings, hatches, and ladders."""

from __future__ import annotations

import math
from typing import Any

from .models import (
    AABB3D,
    EPS,
    MAX_STAIR_SLOPE_DEG,
    MAX_STEP_RISE,
    MIN_DOOR_HEIGHT,
    OPTIMAL_STAIR_MAX_DEG,
    OPTIMAL_STAIR_MIN_DEG,
    Issue,
    parse_prop_boxes,
)


def validate_l3(level: dict[str, Any]) -> list[Issue]:
    issues: list[Issue] = []
    lv_id = str(level.get("id", "level"))
    floor_y = float(level.get("base_floor_y", 0))
    ceil_y = float(level.get("ceiling_y", 3))
    boxes = parse_prop_boxes(level)

    walls = [b for b in boxes if b.kind in ("Wall", "Pillar") and b.collidable]
    furn = [b for b in boxes if b.kind == "Furniture" and b.collidable]
    slabs = [b for b in boxes if b.kind == "FloorSlab" and b.collidable]
    spawns = level.get("spawns", [])
    ports = level.get("ports", [])

    # 1. Door spawns: check unobstructed opening height >= 2.0 m
    doors = [s for s in spawns if s.get("kind") == "door"]
    for d in doors:
        pos = d.get("position", [0, 0, 0])
        dx, dy, dz = float(pos[0]), float(pos[1]), float(pos[2])
        did = str(d.get("id", "door"))
        # Check if any wall blocks the door position in [dy + 0.05, dy + MIN_DOOR_HEIGHT - 0.05]
        probe = AABB3D("probe", "Cutout", "Air", dx - 0.05, dy + 0.05, dz - 0.05, dx + 0.05, dy + MIN_DOOR_HEIGHT - 0.05, dz + 0.05)
        for w in walls:
            if w.overlaps_3d(probe, eps=0.01):
                # Allow touching only at hinge edge; flag if wall penetrates well past hinge
                ox = min(w.x1, probe.x1) - max(w.x0, probe.x0)
                oz = min(w.z1, probe.z1) - max(w.z0, probe.z0)
                if ox > 0.06 and oz > 0.06:
                    issues.append(
                        Issue(
                            "ERROR",
                            "L3_DOOR_BLOCKED",
                            f"Door '{did}' at ({dx:.2f}, {dz:.2f}) is blocked by {w.kind} '{w.id}' (y=[{w.y0:.2f},{w.y1:.2f}]).",
                            level=lv_id,
                            coords=[dx, dz],
                            fix_hint=f"Split '{w.id}' around the doorway and keep only a lintel at y >= {dy + MIN_DOOR_HEIGHT:.2f} m.",
                        )
                    )
                    break

        # Approximate door swing clearance against furniture (radius 0.85 m)
        for f in furn:
            cx = max(f.x0, min(dx, f.x1))
            cz = max(f.z0, min(dz, f.z1))
            dist = math.hypot(cx - dx, cz - dz)
            if dist < 0.70:
                issues.append(
                    Issue(
                        "WARNING",
                        "L3_DOOR_SWING_NEAR_FURN",
                        f"Door '{did}' hinge ({dx:.2f}, {dz:.2f}) is only {dist:.2f} m from Furniture '{f.id}' (may block swing).",
                        level=lv_id,
                        coords=[dx, dz],
                        fix_hint=f"Move '{f.id}' at least 0.85 m clear of door '{did}' swing arc.",
                    )
                )

    # 2. Detect lintels (y0 >= 1.9 m) that have NO door spawn nearby or are wider than a single door (> 1.15 m)
    lintels = [w for w in walls if w.y0 >= floor_y + 1.85 and w.y1 <= ceil_y + EPS and max(w.sx, w.sz) <= 2.2]
    for lnt in lintels:
        # Skip window lintels (if there is a Window box directly underneath)
        has_window = any(
            b.kind == "Window" and b.overlaps_xz(lnt, eps=0.05) and b.y1 <= lnt.y0 + 0.15
            for b in boxes
        )
        if has_window:
            continue
        has_door = any(
            math.hypot(float(d["position"][0]) - lnt.center_xz[0], float(d["position"][2]) - lnt.center_xz[1]) <= max(lnt.sx, lnt.sz) * 0.75 + 0.35
            for d in doors
        )
        if not has_door:
            issues.append(
                Issue(
                    "WARNING",
                    "L3_UNDOORED_OPENING",
                    f"Lintel '{lnt.id}' at [{lnt.x0:.2f},{lnt.z0:.2f}]-[{lnt.x1:.2f},{lnt.z1:.2f}] (y={lnt.y0:.2f}..{lnt.y1:.2f}) has no 'door' spawn underneath (open archway).",
                    level=lv_id,
                    coords=list(lnt.center_xz),
                    fix_hint="If this is an apartment or room entrance, add a 'door' spawn (and frame); if intentionally open, label as archway.",
                )
            )
        elif max(lnt.sx, lnt.sz) > 1.15:
            issues.append(
                Issue(
                    "ERROR",
                    "L3_DOOR_OPENING_GAP",
                    f"Door opening under '{lnt.id}' is {max(lnt.sx, lnt.sz):.2f} m wide, leaving an unclosed gap beside a standard single door (0.85-1.00 m).",
                    level=lv_id,
                    coords=list(lnt.center_xz),
                    fix_hint="Narrow the opening to 0.90-1.00 m by extending the adjacent wall jamb.",
                )
            )

    # 3. Staircase geometry validation
    for vc in level.get("vertical_connectors", []):
        vtype = vc.get("type")
        vid = str(vc.get("id", "vc"))
        vpos = vc.get("pos", [0, 0, 0])
        vsize = vc.get("size", [0, 0, 0])
        vc_box = AABB3D(
            vid, "Cutout", "Air",
            float(vpos[0]), float(vpos[1]), float(vpos[2]),
            float(vpos[0]) + float(vsize[0]), float(vpos[1]) + float(vsize[1]), float(vpos[2]) + float(vsize[2]),
        )

        if vtype in ("stairs_halfslab", "ramp"):
            stair_slabs = [s for s in slabs if s.overlaps_xz(vc_box, eps=0.05)]
            if stair_slabs:
                _validate_stair_slabs(stair_slabs, vc_box, ceil_y - floor_y, ports, lv_id, issues)
        elif vtype == "ladder":
            # Ladder must be mounted against a solid wall/pillar within 0.25 m
            supported = any(w.dist_xz(vc_box)[0] <= 0.25 and w.overlaps_y(vc_box.y0, vc_box.y1) for w in walls)
            if not supported:
                issues.append(
                    Issue(
                        "ERROR",
                        "L3_LADDER_UNSUPPORTED",
                        f"Ladder '{vid}' at ({vc_box.x0:.2f}, {vc_box.z0:.2f}) is not mounted against any solid wall/pillar.",
                        level=lv_id,
                        coords=list(vc_box.center_xz),
                        fix_hint="Place ladder within 0.25 m of a solid Wall or Pillar.",
                    )
                )
        elif vtype == "hatch":
            # If hatch is at floor level (opening down), warn if directly in front of a horizontal port
            if vc_box.y0 <= floor_y + 0.30:
                for p in ports:
                    if p.get("side") in ("South", "North"):
                        px0 = float(p.get("offset_along", 0))
                        px1 = px0 + float(p.get("width", 1))
                        if min(vc_box.x1, px1) - max(vc_box.x0, px0) > 0.20:
                            issues.append(
                                Issue(
                                    "WARNING",
                                    "L3_HATCH_IN_PORT_PATH",
                                    f"Floor hatch '{vid}' overlaps the direct entry axis of {p.get('side')} port '{p.get('port_tag')}'.",
                                    level=lv_id,
                                    coords=list(vc_box.center_xz),
                                    fix_hint="Offset floor hatch out of the main entry corridor.",
                                )
                            )

    # 4. 3D Floor/Ceiling shaft cutout vs 0.05m FloorSlab infill check
    # Any 1.0m Air voxel override at ceiling_y that extends > 0.25m outside vertical_connectors without a FloorSlab infill leaves a floor/ceiling hole.
    vc_boxes = []
    for vc in level.get("vertical_connectors", []):
        vpos = vc.get("pos", [0, 0, 0])
        vsize = vc.get("size", [0, 0, 0])
        vc_boxes.append(AABB3D(str(vc.get("id", "vc")), "Cutout", "Air",
                               float(vpos[0]), float(vpos[1]), float(vpos[2]),
                               float(vpos[0]) + float(vsize[0]), float(vpos[1]) + float(vsize[1]), float(vpos[2]) + float(vsize[2])))

    floor_infill_slabs = [b for b in slabs if b.kind == "FloorSlab" and b.y1 >= ceil_y - 0.10]
    for vo in level.get("voxel_overrides", []):
        if vo.get("block") == "Air" and int(vo.get("y", floor_y)) >= ceil_y:
            vx, vz = float(vo["x"]), float(vo["z"])
            vcell = AABB3D("vo_air", "Cutout", "Air", vx, ceil_y - 1.0, vz, vx + 1.0, ceil_y, vz + 1.0)
            covered_by_vc = any(vcell.overlaps_xz(vb, eps=-0.25) for vb in vc_boxes)
            covered_by_infill = any(vcell.overlaps_xz(sb, eps=-0.10) for sb in floor_infill_slabs)
            if not covered_by_vc and not covered_by_infill:
                issues.append(
                    Issue(
                        "WARNING",
                        "L3_SHAFT_FLOOR_GAP",
                        f"1.0m Air cutout at ({vx:.0f}, {ceil_y}, {vz:.0f}) is not fully covered by a vertical connector or FloorSlab infill (risk of floor/ceiling hole).",
                        level=lv_id,
                        coords=[vx + 0.5, vz + 0.5],
                        fix_hint="Add FloorSlab PropBox infills around non-voxel-aligned stair/elevator shafts.",
                    )
                )

    return issues


def _validate_stair_slabs(
    stair_slabs: list[AABB3D],
    vc_box: AABB3D,
    level_height: float,
    ports: list[dict[str, Any]],
    lv_id: str,
    issues: list[Issue],
) -> None:
    # Sort by top surface y1
    ordered = sorted(stair_slabs, key=lambda s: s.y1)
    max_y = max(s.y1 for s in ordered)

    # Check consecutive rises & redundant flush treads
    for i in range(len(ordered) - 1):
        a, b = ordered[i], ordered[i + 1]
        rise = b.y1 - a.y1
        if rise > MAX_STEP_RISE + EPS:
            issues.append(
                Issue(
                    "ERROR",
                    "L3_STAIR_RISE_TOO_HIGH",
                    f"Stair rise {rise:.2f} m between '{a.id}' (y={a.y1:.2f}) and '{b.id}' (y={b.y1:.2f}) exceeds max {MAX_STEP_RISE:.2f} m.",
                    level=lv_id,
                    coords=list(b.center_xz),
                    fix_hint="Keep each step rise <= 0.50 m (prefer 0.25 m).",
                )
            )
        elif abs(rise) < EPS and a.dist_xz(b)[0] < 0.05:
            # Two touching slabs at identical top height (e.g. top tread flush with mid-landing)
            issues.append(
                Issue(
                    "WARNING",
                    "L3_STAIR_FLUSH_TREAD",
                    f"Stair slabs '{a.id}' and '{b.id}' are adjacent at identical top height y={a.y1:.2f} m (redundant flush tread).",
                    level=lv_id,
                    coords=list(a.center_xz),
                    fix_hint="Adjust step count or landing elevation so each tread rises smoothly into the landing.",
                )
            )
        elif rise > 0.15 and a.dist_xz(b)[0] < 0.05 and b.y0 >= a.y1 - 0.02:
            # Consecutive treads do not overlap vertically -> triangular air gaps when viewed from underneath
            issues.append(
                Issue(
                    "WARNING",
                    "L3_STAIR_SOFFIT_GAP",
                    f"Stair slabs '{a.id}' (y={a.y0:.2f}..{a.y1:.2f}) and '{b.id}' (y={b.y0:.2f}..{b.y1:.2f}) have no vertical overlap (soffit gap underneath).",
                    level=lv_id,
                    coords=list(b.center_xz),
                    fix_hint="Give stair treads overlapping thickness (yBot = max(floor_y, yTop - (rise + 0.15))) to seal underside gaps.",
                )
            )

    # Check if stackable stairwell has solid-to-floor slabs above y=1.25m that crush headroom on lower floor
    has_up_port = any(p.get("side") == "Up" for p in ports)
    if has_up_port:
        base_y = min(s.y0 for s in ordered)
        for s in ordered:
            if s.y1 >= base_y + 1.25 and s.y0 <= base_y + 0.05:
                issues.append(
                    Issue(
                        "WARNING",
                        "L3_STAIR_SOLID_TO_FLOOR_HEADROOM",
                        f"Stair slab '{s.id}' (y={s.y0:.2f}..{s.y1:.2f}) is solid down to floor on a stackable tile, which can crush step-up headroom on the flight below.",
                        level=lv_id,
                        coords=list(s.center_xz),
                        fix_hint="Use slab thickness 0.25-0.55 m (yBot = max(floor_y, yTop - 0.55)) instead of extruding down to y=0.",
                    )
                )

    # Estimate slope from narrowest tread dimension and median positive rise
    rises = [ordered[i + 1].y1 - ordered[i].y1 for i in range(len(ordered) - 1) if ordered[i + 1].y1 - ordered[i].y1 > EPS]
    treads = [min(s.sx, s.sz) for s in ordered if min(s.sx, s.sz) < 0.80]
    if rises and treads:
        avg_rise = sum(rises) / len(rises)
        avg_tread = sum(treads) / len(treads)
        slope_deg = math.degrees(math.atan2(avg_rise, avg_tread))
        if slope_deg > MAX_STAIR_SLOPE_DEG:
            issues.append(
                Issue(
                    "ERROR",
                    "L3_STAIR_TOO_STEEP",
                    f"Staircase '{vc_box.id}' slope is {slope_deg:.1f}° (rise {avg_rise:.2f} m / tread {avg_tread:.2f} m), exceeding {MAX_STAIR_SLOPE_DEG:.0f}° max.",
                    level=lv_id,
                    coords=list(vc_box.center_xz),
                    fix_hint="Increase tread depth or lower step rise to achieve 30°-40° slope.",
                )
            )
        elif not (OPTIMAL_STAIR_MIN_DEG <= slope_deg <= OPTIMAL_STAIR_MAX_DEG):
            issues.append(
                Issue(
                    "WARNING",
                    "L3_STAIR_SLOPE_SUBOPTIMAL",
                    f"Staircase '{vc_box.id}' slope is {slope_deg:.1f}° (recommended 30°-40°).",
                    level=lv_id,
                    coords=list(vc_box.center_xz),
                )
            )

    # Check if stairs reach ceiling_y without an 'Up' port over the stairwell
    if max_y >= level_height - 0.30:
        has_up_over_stairs = False
        for p in ports:
            if p.get("side") == "Up":
                px0 = float(p.get("offset_along", 0))
                pz0 = float(p.get("offset_depth", 0))
                pw = float(p.get("width", 1))
                pbox = AABB3D("up", "Cutout", "Air", px0, 0, pz0, px0 + pw, 1, pz0 + pw)
                if pbox.overlaps_xz(vc_box, eps=0.0):
                    has_up_over_stairs = True
        if not has_up_over_stairs:
            issues.append(
                Issue(
                    "WARNING",
                    "L3_STAIR_MISSING_UP_PORT",
                    f"Staircase '{vc_box.id}' rises to y={max_y:.2f} m (near ceiling {level_height:.2f} m) but has no 'Up' TilePort above the stairwell.",
                    level=lv_id,
                    coords=list(vc_box.center_xz),
                    fix_hint="Add an 'Up' TilePort over the stairwell exit or verify upper-floor cutout.",
                )
            )
