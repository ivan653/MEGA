"""L2: Fine-grid navigability, flood-fill connectivity, and clearance checks."""

from __future__ import annotations

from collections import deque
from dataclasses import dataclass, field
import math
from typing import Any

from .models import (
    AABB3D,
    EPS,
    MIN_CLEAR_WIDTH,
    PLAYER_HEIGHT,
    PLAYER_RADIUS,
    Issue,
    get_level_bounds,
    parse_prop_boxes,
)

GRID_RES = 0.10  # 10 cm grid cell (fast pure-Python flood-fill)


@dataclass
class RegionInfo:
    region_id: int
    cell_count: int
    area_m2: float
    min_x: float
    min_z: float
    max_x: float
    max_z: float
    cx: float
    cz: float
    reachable: bool = False


@dataclass
class NavAnalysis:
    min_x: float
    min_z: float
    nx: int
    nz: int
    res: float
    region_grid: list[int]  # -1 for solid wall, >=0 for region_id
    regions: dict[int, RegionInfo] = field(default_factory=dict)


def validate_l2(level: dict[str, Any]) -> tuple[list[Issue], NavAnalysis]:
    issues: list[Issue] = []
    lv_id = str(level.get("id", "level"))
    floor_y = float(level.get("base_floor_y", 0))
    walk_y0 = floor_y + 0.05
    walk_y1 = floor_y + PLAYER_HEIGHT

    boxes = parse_prop_boxes(level)
    min_x, min_z, max_x, max_z = get_level_bounds(level, boxes)
    nx = max(1, int(round((max_x - min_x) / GRID_RES)))
    nz = max(1, int(round((max_z - min_z) / GRID_RES)))

    # 1. Rasterize structural walls (Wall, Pillar, Window) overlapping walking height
    wall_grid = [False] * (nx * nz)
    furn_grid = [False] * (nx * nz)

    def mark_box(grid: list[bool], b: AABB3D) -> None:
        ix0 = max(0, int(math.floor((b.x0 - min_x) / GRID_RES + EPS)))
        ix1 = min(nx, int(math.ceil((b.x1 - min_x) / GRID_RES - EPS)))
        iz0 = max(0, int(math.floor((b.z0 - min_z) / GRID_RES + EPS)))
        iz1 = min(nz, int(math.ceil((b.z1 - min_z) / GRID_RES - EPS)))
        for iz in range(iz0, iz1):
            row = iz * nx
            for ix in range(ix0, ix1):
                grid[row + ix] = True

    walk_walls: list[AABB3D] = []
    walk_furn: list[AABB3D] = []
    for b in boxes:
        if not b.collidable or b.kind in ("Cutout", "Decal", "FloorSlab"):
            continue
        if not b.overlaps_y(walk_y0, walk_y1):
            continue
        if b.kind in ("Wall", "Pillar", "Window"):
            mark_box(wall_grid, b)
            walk_walls.append(b)
        elif b.kind == "Furniture":
            mark_box(furn_grid, b)
            walk_furn.append(b)

    # Also mark full-height solid voxel_overrides
    for vo in level.get("voxel_overrides", []):
        if vo.get("full_height", True) and vo.get("block", "Air") != "Air" and not vo.get("half_slab", False):
            vx, vz = float(vo["x"]), float(vo["z"])
            mark_box(wall_grid, AABB3D("vo", "Wall", str(vo["block"]), vx, floor_y, vz, vx + 1.0, floor_y + 3.0, vz + 1.0))

    # 2. Connected components of structural free space (4-connected -> catches diagonal leaks)
    region_grid = [-1] * (nx * nz)
    regions: dict[int, RegionInfo] = {}
    reg_id = 0
    for iz in range(nz):
        for ix in range(nx):
            idx = iz * nx + ix
            if wall_grid[idx] or region_grid[idx] != -1:
                continue
            q: deque[tuple[int, int]] = deque([(ix, iz)])
            region_grid[idx] = reg_id
            cells = 0
            sum_x = 0.0
            sum_z = 0.0
            rx0, rz0, rx1, rz1 = ix, iz, ix, iz
            while q:
                cx, cz = q.popleft()
                cells += 1
                sum_x += cx
                sum_z += cz
                if cx < rx0: rx0 = cx
                if cx > rx1: rx1 = cx
                if cz < rz0: rz0 = cz
                if cz > rz1: rz1 = cz
                for dx, dz in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                    nx_i, nz_i = cx + dx, cz + dz
                    if 0 <= nx_i < nx and 0 <= nz_i < nz:
                        nidx = nz_i * nx + nx_i
                        if not wall_grid[nidx] and region_grid[nidx] == -1:
                            region_grid[nidx] = reg_id
                            q.append((nx_i, nz_i))
            area = cells * GRID_RES * GRID_RES
            regions[reg_id] = RegionInfo(
                region_id=reg_id,
                cell_count=cells,
                area_m2=area,
                min_x=min_x + rx0 * GRID_RES,
                min_z=min_z + rz0 * GRID_RES,
                max_x=min_x + (rx1 + 1) * GRID_RES,
                max_z=min_z + (rz1 + 1) * GRID_RES,
                cx=min_x + (sum_x / cells + 0.5) * GRID_RES,
                cz=min_z + (sum_z / cells + 0.5) * GRID_RES,
            )
            reg_id += 1

    # 3. Determine seed regions from player spawns and horizontal TilePorts
    seed_regions: set[int] = set()
    seed_cells: list[tuple[int, int]] = []

    def add_seed_world(wx: float, wz: float) -> None:
        ix = min(nx - 1, max(0, int((wx - min_x) / GRID_RES)))
        iz = min(nz - 1, max(0, int((wz - min_z) / GRID_RES)))
        rid = region_grid[iz * nx + ix]
        if rid >= 0:
            seed_regions.add(rid)
            seed_cells.append((ix, iz))

    for sp in level.get("spawns", []):
        if sp.get("kind") == "player":
            pos = sp.get("position", [0, 0, 0])
            add_seed_world(float(pos[0]), float(pos[2]))

    for p in level.get("ports", []):
        side = p.get("side")
        off = float(p.get("offset_along", 0))
        w = float(p.get("width", 1))
        if side == "South":
            add_seed_world(min_x + off + w * 0.5, max_z - 0.6)
        elif side == "North":
            add_seed_world(min_x + off + w * 0.5, min_z + 0.6)
        elif side == "West":
            add_seed_world(min_x + 0.6, min_z + off + w * 0.5)
        elif side == "East":
            add_seed_world(max_x - 0.6, min_z + off + w * 0.5)

    # Fallback: largest region is the seed if no player/port exists
    if not seed_regions and regions:
        largest = max(regions.values(), key=lambda r: r.cell_count)
        seed_regions.add(largest.region_id)

    for rid, info in regions.items():
        info.reachable = rid in seed_regions
        if not info.reachable and info.area_m2 >= 0.40:
            issues.append(
                Issue(
                    "ERROR",
                    "L2_UNREACHABLE_REGION",
                    (
                        f"Sealed/unreachable space of {info.area_m2:.2f} m² at "
                        f"x=[{info.min_x:.2f},{info.max_x:.2f}], z=[{info.min_z:.2f},{info.max_z:.2f}] "
                        f"cannot be reached from entry ports or player spawn."
                    ),
                    level=lv_id,
                    coords=[info.cx, info.cz],
                    fix_hint="Add a doorway (>= 0.85 m wide) into this space or remove the enclosing partitions.",
                    extra={"area_m2": round(info.area_m2, 2)},
                )
            )

    # 4. Player-radius eroded navigability (with furniture) to detect blocked doors/spawns
    erode_r = int(math.floor(PLAYER_RADIUS / GRID_RES))  # 3 cells = 0.30 m
    blocked = [wall_grid[i] or furn_grid[i] for i in range(nx * nz)]
    eroded = list(blocked)
    if erode_r > 0:
        offsets = [
            (dx, dz)
            for dz in range(-erode_r, erode_r + 1)
            for dx in range(-erode_r, erode_r + 1)
            if dx * dx + dz * dz <= erode_r * erode_r
        ]
        for iz in range(nz):
            row = iz * nx
            for ix in range(nx):
                if blocked[row + ix]:
                    for dx, dz in offsets:
                        nx_i, nz_i = ix + dx, iz + dz
                        if 0 <= nx_i < nx and 0 <= nz_i < nz:
                            eroded[nz_i * nx + nx_i] = True

    eroded_vis = [False] * (nx * nz)
    eq: deque[tuple[int, int]] = deque()
    for sx, sz in seed_cells:
        if not eroded[sz * nx + sx]:
            eroded_vis[sz * nx + sx] = True
            eq.append((sx, sz))
    while eq:
        cx, cz = eq.popleft()
        for dx, dz in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            nx_i, nz_i = cx + dx, cz + dz
            if 0 <= nx_i < nx and 0 <= nz_i < nz:
                nidx = nz_i * nx + nx_i
                if not eroded[nidx] and not eroded_vis[nidx]:
                    eroded_vis[nidx] = True
                    eq.append((nx_i, nz_i))

    if seed_cells:
        for sp in level.get("spawns", []):
            kind = sp.get("kind")
            if kind not in ("door", "robot", "crate", "cabinet", "rare_cabinet", "locker"):
                continue
            pos = sp.get("position", [0, 0, 0])
            ix = min(nx - 1, max(0, int((float(pos[0]) - min_x) / GRID_RES)))
            iz = min(nz - 1, max(0, int((float(pos[2]) - min_z) / GRID_RES)))
            # Check within 0.6 m radius of spawn for any reachable eroded cell
            found = False
            for dz in range(-6, 7):
                for dx in range(-6, 7):
                    nx_i, nz_i = ix + dx, iz + dz
                    if 0 <= nx_i < nx and 0 <= nz_i < nz and eroded_vis[nz_i * nx + nx_i]:
                        found = True
                        break
                if found:
                    break
            if not found:
                issues.append(
                    Issue(
                        "ERROR",
                        "L2_SPAWN_UNREACHABLE",
                        f"Spawn '{sp.get('id')}' ({kind}) at ({pos[0]:.2f}, {pos[2]:.2f}) is unreachable by a player (radius {PLAYER_RADIUS:.2f} m).",
                        level=lv_id,
                        coords=[float(pos[0]), float(pos[2])],
                        fix_hint="Ensure clear path >= 0.80 m from entry port / player spawn to this entity.",
                    )
                )

    # 5. Ergonomic clearance checks (0.15 m < gap < 0.80 m) within the same room
    def wall_between(ax: float, az: float, bx: float, bz: float, ignore_ids: set[str]) -> bool:
        sx0, sx1 = min(ax, bx) + 0.01, max(ax, bx) - 0.01
        sz0, sz1 = min(az, bz) + 0.01, max(az, bz) - 0.01
        for w in walk_walls:
            if w.id in ignore_ids:
                continue
            if sx1 >= sx0 and sz1 >= sz0:
                if min(w.x1, sx1) > max(w.x0, sx0) and min(w.z1, sz1) > max(w.z0, sz0):
                    return True
            elif sx1 >= sx0:
                if min(w.x1, sx1) > max(w.x0, sx0) and w.z0 <= az <= w.z1:
                    return True
            elif sz1 >= sz0:
                if min(w.z1, sz1) > max(w.z0, sz0) and w.x0 <= ax <= w.x1:
                    return True
        return False

    # Furniture-to-Wall gaps (0.15 m < gap < 0.80 m)
    for f in walk_furn:
        for w in walk_walls:
            if min(f.z1, w.z1) - max(f.z0, w.z0) > 0.15:
                dx = max(f.x0, w.x0) - min(f.x1, w.x1)
                if 0.15 < dx < MIN_CLEAR_WIDTH - EPS:
                    mz = (max(f.z0, w.z0) + min(f.z1, w.z1)) * 0.5
                    ax = f.x0 if w.x1 <= f.x0 else f.x1
                    bx = w.x1 if w.x1 <= f.x0 else w.x0
                    if not wall_between(ax, mz, bx, mz, {w.id}):
                        issues.append(
                            Issue(
                                "WARNING",
                                "L2_TIGHT_FURN_WALL_CLEARANCE",
                                f"Tight X-clearance of {dx:.2f} m (< {MIN_CLEAR_WIDTH:.2f} m) between Furniture '{f.id}' and {w.kind} '{w.id}'.",
                                level=lv_id,
                                coords=[(ax + bx) * 0.5, mz],
                                fix_hint=f"Either place '{f.id}' flush against '{w.id}' (<= 0.15 m) or leave >= {MIN_CLEAR_WIDTH:.2f} m walkway.",
                            )
                        )
            if min(f.x1, w.x1) - max(f.x0, w.x0) > 0.15:
                dz = max(f.z0, w.z0) - min(f.z1, w.z1)
                if 0.15 < dz < MIN_CLEAR_WIDTH - EPS:
                    mx = (max(f.x0, w.x0) + min(f.x1, w.x1)) * 0.5
                    az = f.z0 if w.z1 <= f.z0 else f.z1
                    bz = w.z1 if w.z1 <= f.z0 else w.z0
                    if not wall_between(mx, az, mx, bz, {w.id}):
                        issues.append(
                            Issue(
                                "WARNING",
                                "L2_TIGHT_FURN_WALL_CLEARANCE",
                                f"Tight Z-clearance of {dz:.2f} m (< {MIN_CLEAR_WIDTH:.2f} m) between Furniture '{f.id}' and {w.kind} '{w.id}'.",
                                level=lv_id,
                                coords=[mx, (az + bz) * 0.5],
                                fix_hint=f"Either place '{f.id}' flush against '{w.id}' (<= 0.15 m) or leave >= {MIN_CLEAR_WIDTH:.2f} m walkway.",
                            )
                        )

    # Furniture-to-Furniture gaps (0.05 m < gap < 0.80 m) in same room
    for i in range(len(walk_furn)):
        for j in range(i + 1, len(walk_furn)):
            a, b = walk_furn[i], walk_furn[j]
            dist, dx, dz = a.dist_xz(b)
            if 0.05 < dist < MIN_CLEAR_WIDTH - EPS and (dx == 0.0 or dz == 0.0):
                if not wall_between(a.center_xz[0], a.center_xz[1], b.center_xz[0], b.center_xz[1], set()):
                    issues.append(
                        Issue(
                            "WARNING",
                            "L2_TIGHT_FURN_CLEARANCE",
                            f"Tight clearance of {dist:.2f} m (< {MIN_CLEAR_WIDTH:.2f} m) between Furniture '{a.id}' and '{b.id}'.",
                            level=lv_id,
                            coords=[(a.center_xz[0] + b.center_xz[0]) * 0.5, (a.center_xz[1] + b.center_xz[1]) * 0.5],
                            fix_hint=f"Increase spacing to >= {MIN_CLEAR_WIDTH:.2f} m if intended as a walkable gap.",
                        )
                    )

    nav = NavAnalysis(min_x=min_x, min_z=min_z, nx=nx, nz=nz, res=GRID_RES, region_grid=region_grid, regions=regions)
    return issues, nav
