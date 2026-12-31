"""L5: SVG drafting linter & JSON-to-SVG cross-consistency checks."""

from __future__ import annotations

import math
import re
from typing import Any
import xml.etree.ElementTree as ET

from .models import EPS, Issue, get_level_bounds, parse_prop_boxes

SVG_NS = {"svg": "http://www.w3.org/2000/svg"}


def validate_l5_svg(svg_path: str, level: dict[str, Any]) -> list[Issue]:
    issues: list[Issue] = []
    lv_id = str(level.get("id", "level"))
    try:
        tree = ET.parse(svg_path)
    except Exception as exc:
        issues.append(Issue("ERROR", "L5_SVG_PARSE_ERROR", f"Failed to parse SVG '{svg_path}': {exc}", level=lv_id))
        return issues

    root = tree.getroot()
    boxes = parse_prop_boxes(level)
    min_x, min_z, max_x, max_z = get_level_bounds(level, boxes)
    ox, oy, scale = _detect_svg_transform(root)

    def to_m(px: float, py: float, pw: float, ph: float) -> tuple[float, float, float, float]:
        return ((px - ox) / scale, (py - oy) / scale, (px + pw - ox) / scale, (py + ph - oy) / scale)

    # Collect plan rects (excluding legend outside max_x)
    wall_rects: list[tuple[str, float, float, float, float]] = []
    seen_rects: dict[tuple[str, int, int, int, int], int] = {}
    dup_count = 0

    for r in root.findall(".//svg:rect", SVG_NS):
        cls = r.get("class", "")
        if cls not in ("wall-load", "prop-wall", "prop-tile", "prop-glass", "prop-furn"):
            continue
        x, y, w, h = float(r.get("x", 0)), float(r.get("y", 0)), float(r.get("width", 0)), float(r.get("height", 0))
        x0, z0, x1, z1 = to_m(x, y, w, h)
        if x0 > max_x + 0.5 or z0 > max_z + 0.5:
            continue
        key = (cls, round(x * 10), round(y * 10), round(w * 10), round(h * 10))
        seen_rects[key] = seen_rects.get(key, 0) + 1
        if seen_rects[key] == 2:
            dup_count += 1
        if cls in ("wall-load", "prop-wall", "prop-tile"):
            wall_rects.append((cls, x0, z0, x1, z1))

    if dup_count > 0:
        issues.append(
            Issue(
                "WARNING",
                "L5_SVG_DUPLICATE_RECTS",
                f"SVG contains {dup_count} duplicate stacked <rect> elements (likely 3D sill+lintel projected twice).",
                level=lv_id,
                fix_hint="Filter SVG wall rendering by a horizontal cut plane (y = base_floor_y + 1.0 m) instead of projecting all 3D boxes.",
            )
        )

    # Check if 3D lintels (y0 >= 1.8 m) from JSON were drawn as solid walls in SVG
    floor_y = float(level.get("base_floor_y", 0))
    lintel_drawn = 0
    for b in boxes:
        if b.kind == "Wall" and b.y0 >= floor_y + 1.8:
            # Ignore window lintels (they have a Window underneath)
            if any(w.kind == "Window" and w.overlaps_xz(b, eps=0.05) for w in boxes):
                continue
            for _, rx0, rz0, rx1, rz1 in wall_rects:
                if abs(rx0 - b.x0) < 0.05 and abs(rz0 - b.z0) < 0.05 and abs(rx1 - b.x1) < 0.05 and abs(rz1 - b.z1) < 0.05:
                    lintel_drawn += 1
                    break
    if lintel_drawn > 0:
        issues.append(
            Issue(
                "WARNING",
                "L5_SVG_LINTELS_DRAWN_AS_WALLS",
                f"{lintel_drawn} 3D door/archway lintels (y >= 1.8 m) are drawn as solid opaque walls in the 2D SVG floorplan.",
                level=lv_id,
                fix_hint="Exclude boxes with y0 >= base_floor_y + 1.8 m when drawing 2D cut-plane walls so doorways/archways appear open.",
            )
        )

    # Check text collisions with spawn badges & door arcs
    texts: list[tuple[str, float, float, float, float]] = []
    for t in root.findall(".//svg:text", SVG_NS):
        content = "".join(t.itertext()).strip()
        if not content:
            continue
        tx = float(t.get("x", 0))
        ty = float(t.get("y", 0))
        if (tx - ox) / scale > max_x + 0.5 or (ty - oy) / scale > max_z + 0.5 or ty < oy:
            continue
        cls = t.get("class", "")
        fsize = 11.0 if cls == "label" else 10.0
        w_est = len(content) * fsize * 0.58
        anchor = t.get("text-anchor", "")
        if cls in ("label", "sublabel") or anchor == "middle":
            x0, x1 = tx - w_est * 0.5, tx + w_est * 0.5
        elif anchor == "end":
            x0, x1 = tx - w_est, tx
        else:
            x0, x1 = tx, tx + w_est
        y0, y1 = ty - fsize, ty + 2.0
        texts.append((content, x0, y0, x1, y1))

        # Check "X.XX m clear" hallway labels against actual wall-to-wall clear width
        m_clear = re.search(r"(\d+(?:\.\d+)?)\s*m\s*clear", content, re.IGNORECASE)
        if m_clear:
            claimed = float(m_clear.group(1))
            mx, mz = (tx - ox) / scale, (ty - oy) / scale
            actual = _measure_z_clear_width(mx, mz, boxes, floor_y + 1.0)
            if actual is not None and abs(actual - claimed) > 0.06:
                issues.append(
                    Issue(
                        "WARNING",
                        "L5_SVG_CLEAR_LABEL_MISMATCH",
                        f"SVG label '{content}' at ({mx:.2f}, {mz:.2f}) claims {claimed:.2f} m clear, but actual wall-to-wall clear width is {actual:.2f} m.",
                        level=lv_id,
                        coords=[mx, mz],
                        fix_hint=f"Update label to '{actual:.2f} m clear' (account for inner wall faces, not centerlines).",
                    )
                )

    # Spawn badges (<rect rx="4">) overlapping text labels
    badges: list[tuple[float, float, float, float]] = []
    for r in root.findall(".//svg:rect", SVG_NS):
        if r.get("rx") == "4":
            x, y, w, h = float(r.get("x", 0)), float(r.get("y", 0)), float(r.get("width", 0)), float(r.get("height", 0))
            badges.append((x, y, x + w, y + h))

    for content, tx0, ty0, tx1, ty1 in texts:
        if len(content) <= 2:
            continue  # Skip badge letters themselves ("P", "R", "L", "RC")
        for bx0, by0, bx1, by1 in badges:
            if min(tx1, bx1) - max(tx0, bx0) > 2.0 and min(ty1, by1) - max(ty0, by0) > 2.0:
                issues.append(
                    Issue(
                        "WARNING",
                        "L5_SVG_LABEL_BADGE_OVERLAP",
                        f"SVG label '{content}' overlaps a spawn marker badge.",
                        level=lv_id,
                        coords=[((tx0 + tx1) * 0.5 - ox) / scale, ((ty0 + ty1) * 0.5 - oy) / scale],
                        fix_hint="Shift room label or spawn marker so they do not collide.",
                    )
                )
                break

    # Check SVG door-leaf & door-arc alignment with cut-plane walls, lights, and text labels
    _check_svg_doors(root, wall_rects, texts, ox, oy, scale, max_x, max_z, lv_id, issues)

    return issues


def _check_svg_doors(
    root: ET.Element,
    wall_rects: list[tuple[str, float, float, float, float]],
    texts: list[tuple[str, float, float, float, float]],
    ox: float,
    oy: float,
    scale: float,
    max_x: float,
    max_z: float,
    lv_id: str,
    issues: list[Issue],
) -> None:
    leaves = root.findall(".//svg:line[@class='door-leaf']", SVG_NS)
    arcs = root.findall(".//svg:path[@class='door-arc']", SVG_NS)
    door_boxes: list[tuple[int, float, float, float, float, float, float]] = []

    lights_m: list[tuple[float, float]] = []
    for c in root.findall(".//svg:circle", SVG_NS):
        if float(c.get("r", 0)) == 2.0:
            lx = (float(c.get("cx", 0)) - ox) / scale
            lz = (float(c.get("cy", 0)) - oy) / scale
            if 0.0 <= lx <= max_x and 0.0 <= lz <= max_z:
                lights_m.append((lx, lz))

    for idx, leaf in enumerate(leaves):
        x1, y1 = float(leaf.get("x1", 0)), float(leaf.get("y1", 0))
        x2, y2 = float(leaf.get("x2", 0)), float(leaf.get("y2", 0))
        hx, hz = (x1 - ox) / scale, (y1 - oy) / scale
        tx, tz = (x2 - ox) / scale, (y2 - oy) / scale
        leaf_len = math.hypot(tx - hx, tz - hz)

        # Parse arc start point (closed-door strike jamb) if paired arc exists
        arc_sx = arc_sz = None
        if idx < len(arcs):
            d_str = arcs[idx].get("d", "")
            m_arc = re.match(r"\s*M\s*([-\d.]+)\s+([-\d.]+)", d_str)
            if m_arc:
                arc_sx = (float(m_arc.group(1)) - ox) / scale
                arc_sz = (float(m_arc.group(2)) - oy) / scale

        # 1. Check if hinge or closed-door opening midpoint is embedded inside a solid wall rect
        misaligned = False
        for _, wx0, wz0, wx1, wz1 in wall_rects:
            # Check hinge buried > 0.08 m inside a wall along its long axis
            in_x = wx0 + 0.08 < hx < wx1 - 0.08
            in_z = wz0 + 0.08 < hz < wz1 - 0.08
            wall_horiz = (wx1 - wx0) >= (wz1 - wz0)
            if (wall_horiz and in_x and wz0 - 0.05 <= hz <= wz1 + 0.05) or (
                not wall_horiz and in_z and wx0 - 0.05 <= hx <= wx1 + 0.05
            ):
                misaligned = True
                break
            # Check midpoint of closed doorway (between hinge and arc start) inside wall
            if arc_sx is not None and arc_sz is not None:
                mx, mz = (hx + arc_sx) * 0.5, (hz + arc_sz) * 0.5
                if wx0 + 0.05 < mx < wx1 - 0.05 and wz0 + 0.05 < mz < wz1 - 0.05:
                    misaligned = True
                    break

        if misaligned:
            issues.append(
                Issue(
                    "ERROR",
                    "L5_SVG_DOOR_MISALIGNED",
                    f"SVG door #{idx + 1} hinge ({hx:.2f}, {hz:.2f}) / opening is embedded inside a solid wall instead of aligned with a doorway gap.",
                    level=lv_id,
                    coords=[hx, hz],
                    fix_hint="Anchor door-leaf hinge directly at the doorway jamb (do not subtract half door width if spawn position is already the jamb).",
                )
            )

        # 2. Check door leaf colliding with room text labels (in SVG pixel space)
        lx0, lx1 = min(x1, x2), max(x1, x2)
        ly0, ly1 = min(y1, y2), max(y1, y2)
        for content, tx0, ty0, tx1, ty1 in texts:
            if len(content) <= 2:
                continue
            if min(lx1, tx1) - max(lx0, tx0) > 1.0 and min(ly1, ty1) - max(ly0, ty0) > 1.0:
                issues.append(
                    Issue(
                        "WARNING",
                        "L5_SVG_TEXT_DOOR_OVERLAP",
                        f"SVG door #{idx + 1} leaf overlaps text label '{content}'.",
                        level=lv_id,
                        coords=[hx, hz],
                        fix_hint="Flip door swing direction or offset room label away from door leaf.",
                    )
                )
                break

        # Store swing bounding box for door-to-door and door-to-light overlap checks
        sx0 = min(hx, tx, arc_sx if arc_sx is not None else hx)
        sx1 = max(hx, tx, arc_sx if arc_sx is not None else hx)
        sz0 = min(hz, tz, arc_sz if arc_sz is not None else hz)
        sz1 = max(hz, tz, arc_sz if arc_sz is not None else hz)
        door_boxes.append((idx + 1, sx0, sz0, sx1, sz1, hx, hz))

        # 2b. Check that strike jamb (arc_sx, arc_sz) meets a wall within 0.15 m
        if arc_sx is not None and arc_sz is not None and not misaligned:
            near_jamb = any(
                max(0.0, max(wx0 - arc_sx, arc_sx - wx1)) <= 0.15
                and max(0.0, max(wz0 - arc_sz, arc_sz - wz1)) <= 0.15
                for _, wx0, wz0, wx1, wz1 in wall_rects
            )
            if not near_jamb:
                issues.append(
                    Issue(
                        "ERROR",
                        "L5_SVG_DOOR_JAMB_GAP",
                        f"SVG door #{idx + 1} strike edge ({arc_sx:.2f}, {arc_sz:.2f}) does not meet a wall jamb (gap > 0.15 m).",
                        level=lv_id,
                        coords=[arc_sx, arc_sz],
                        fix_hint="Extend the opposite wall jamb to meet the door strike edge or widen the door leaf.",
                    )
                )

        # 2c. Check if door swing arc passes over a light icon
        for lx, lz in lights_m:
            if sx0 - 0.05 <= lx <= sx1 + 0.05 and sz0 - 0.05 <= lz <= sz1 + 0.05:
                if math.hypot(lx - hx, lz - hz) <= leaf_len + 0.10:
                    issues.append(
                        Issue(
                            "WARNING",
                            "L5_SVG_DOOR_LIGHT_OVERLAP",
                            f"SVG door #{idx + 1} swing arc passes over light icon at ({lx:.2f}, {lz:.2f}).",
                            level=lv_id,
                            coords=[lx, lz],
                            fix_hint="Move light marker slightly out of the door swing arc.",
                        )
                    )
                    break

    # 3. Check overlapping door swing zones
    for i in range(len(door_boxes)):
        id_a, ax0, az0, ax1, az1, ahx, ahz = door_boxes[i]
        for j in range(i + 1, len(door_boxes)):
            id_b, bx0, bz0, bx1, bz1, bhx, bhz = door_boxes[j]
            ox_m = min(ax1, bx1) - max(ax0, bx0)
            oz_m = min(az1, bz1) - max(az0, bz0)
            if ox_m > 0.20 and oz_m > 0.20:
                issues.append(
                    Issue(
                        "WARNING",
                        "L5_SVG_DOOR_SWING_OVERLAP",
                        f"SVG door #{id_a} and door #{id_b} swing arcs overlap by {ox_m:.2f}x{oz_m:.2f} m.",
                        level=lv_id,
                        coords=[(ahx + bhx) * 0.5, (ahz + bhz) * 0.5],
                        fix_hint="Verify door hinge coordinates and swing directions so adjacent doors do not collide.",
                    )
                )


def _detect_svg_transform(root: ET.Element) -> tuple[float, float, float]:
    """Detect (ox, oy, px_per_m) from grid-1m lines, defaulting to (140, 150, 50)."""
    xs: list[float] = []
    ys: list[float] = []
    for ln in root.findall(".//svg:line[@class='grid-1m']", SVG_NS):
        x1, y1 = float(ln.get("x1", 0)), float(ln.get("y1", 0))
        x2, y2 = float(ln.get("x2", 0)), float(ln.get("y2", 0))
        if abs(x1 - x2) < 0.1:
            xs.append(x1)
        elif abs(y1 - y2) < 0.1:
            ys.append(y1)
    xs = sorted(set(round(v, 2) for v in xs))
    ys = sorted(set(round(v, 2) for v in ys))
    if len(xs) >= 2 and len(ys) >= 2:
        scale = xs[1] - xs[0]
        if scale > 5.0:
            return (xs[0], ys[0], scale)
    return (140.0, 150.0, 50.0)


def _measure_z_clear_width(mx: float, mz: float, boxes: list[Any], slice_y: float) -> float | None:
    """Measure clear Z distance between nearest walls north and south of (mx, mz) at slice_y."""
    north_z = None
    south_z = None
    for b in boxes:
        if b.kind not in ("Wall", "Pillar") or not b.collidable:
            continue
        if not (b.y0 <= slice_y <= b.y1):
            continue
        if b.x0 - EPS <= mx <= b.x1 + EPS:
            if b.z1 <= mz + EPS:
                if north_z is None or b.z1 > north_z:
                    north_z = b.z1
            if b.z0 >= mz - EPS:
                if south_z is None or b.z0 < south_z:
                    south_z = b.z0
    if north_z is not None and south_z is not None and south_z > north_z:
        return south_z - north_z
    return None
