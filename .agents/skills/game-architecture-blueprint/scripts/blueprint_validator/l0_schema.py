"""L0: Schema contract, MEGA engine metrics, 0.05 m snap, and Z-fighting checks."""

from __future__ import annotations

from typing import Any

from .models import (
    AABB3D,
    EPS,
    EXPECTED_PROP_SNAP,
    EXPECTED_VOXEL_GRID,
    PLAYER_CROUCH_HEIGHT,
    PLAYER_HEIGHT,
    PLAYER_RADIUS,
    STEP_HEIGHT,
    VALID_BIOMES,
    VALID_FACINGS,
    VALID_LIGHT_BLOCKS,
    VALID_LIGHT_KINDS,
    VALID_PORT_SIDES,
    VALID_PROP_KINDS,
    VALID_PROP_SHAPES,
    VALID_SPAWN_KINDS,
    VALID_TARGET_MODES,
    VALID_VC_TYPES,
    Issue,
    is_snapped,
    parse_prop_boxes,
)


def validate_l0(data: dict[str, Any]) -> list[Issue]:
    issues: list[Issue] = []

    if not isinstance(data, dict):
        issues.append(Issue("ERROR", "L0_ROOT_TYPE", "Blueprint root must be a JSON object."))
        return issues

    meta = data.get("metadata")
    if not isinstance(meta, dict):
        issues.append(Issue("ERROR", "L0_MISSING_METADATA", "Missing required 'metadata' object."))
    else:
        _check_metadata(meta, issues)

    levels = data.get("levels")
    if not isinstance(levels, list) or len(levels) == 0:
        issues.append(Issue("ERROR", "L0_MISSING_LEVELS", "Missing or empty 'levels' array."))
        return issues

    seen_level_ids: set[str] = set()
    for idx, lv in enumerate(levels):
        if not isinstance(lv, dict):
            issues.append(Issue("ERROR", "L0_LEVEL_TYPE", f"levels[{idx}] must be an object."))
            continue
        lv_id = str(lv.get("id", f"level_{idx}"))
        if lv_id in seen_level_ids:
            issues.append(Issue("ERROR", "L0_DUPLICATE_LEVEL_ID", f"Duplicate level id '{lv_id}'.", level=lv_id))
        seen_level_ids.add(lv_id)
        _check_level_schema(lv, lv_id, issues)

    return issues


def _check_metadata(meta: dict[str, Any], issues: list[Issue]) -> None:
    for req in ("name", "target_mode", "units", "voxel_grid", "prop_snap", "coordinate_system", "player_metrics"):
        if req not in meta:
            issues.append(Issue("ERROR", "L0_MISSING_META_FIELD", f"metadata.{req} is required."))

    if meta.get("target_mode") not in VALID_TARGET_MODES:
        issues.append(
            Issue("ERROR", "L0_INVALID_TARGET_MODE", f"Invalid target_mode '{meta.get('target_mode')}'.")
        )
    if "biome" in meta and meta["biome"] not in VALID_BIOMES:
        issues.append(Issue("WARNING", "L0_UNKNOWN_BIOME", f"Unrecognized biome '{meta['biome']}'."))
    if meta.get("units") != "meters":
        issues.append(Issue("ERROR", "L0_INVALID_UNITS", f"units must be 'meters', got '{meta.get('units')}'."))
    if meta.get("coordinate_system") != "opengl-yup-rh":
        issues.append(
            Issue(
                "ERROR",
                "L0_INVALID_COORD_SYS",
                f"coordinate_system must be 'opengl-yup-rh', got '{meta.get('coordinate_system')}'.",
            )
        )
    if abs(float(meta.get("voxel_grid", 0)) - EXPECTED_VOXEL_GRID) > EPS:
        issues.append(Issue("ERROR", "L0_INVALID_VOXEL_GRID", f"voxel_grid must be {EXPECTED_VOXEL_GRID}."))
    if abs(float(meta.get("prop_snap", 0)) - EXPECTED_PROP_SNAP) > EPS:
        issues.append(Issue("ERROR", "L0_INVALID_PROP_SNAP", f"prop_snap must be {EXPECTED_PROP_SNAP}."))

    pm = meta.get("player_metrics")
    if isinstance(pm, dict):
        expected = {
            "radius": PLAYER_RADIUS,
            "height": PLAYER_HEIGHT,
            "crouch_height": PLAYER_CROUCH_HEIGHT,
            "step_height": STEP_HEIGHT,
        }
        for k, exp_v in expected.items():
            if k not in pm:
                issues.append(Issue("ERROR", "L0_MISSING_PLAYER_METRIC", f"player_metrics.{k} is required."))
            elif abs(float(pm[k]) - exp_v) > 0.01:
                issues.append(
                    Issue(
                        "ERROR",
                        "L0_METRIC_MISMATCH",
                        f"player_metrics.{k}={pm[k]} does not match MEGA Config.hpp ({exp_v}).",
                        fix_hint=f"Set player_metrics.{k} to {exp_v}.",
                    )
                )


def _check_level_schema(lv: dict[str, Any], lv_id: str, issues: list[Issue]) -> None:
    if "base_floor_y" not in lv or "ceiling_y" not in lv:
        issues.append(
            Issue("ERROR", "L0_MISSING_FLOOR_CEILING", "Level must define integer base_floor_y and ceiling_y.", level=lv_id)
        )
    else:
        floor_y = lv["base_floor_y"]
        ceil_y = lv["ceiling_y"]
        if not isinstance(floor_y, int) or not isinstance(ceil_y, int):
            issues.append(
                Issue("ERROR", "L0_NON_INT_LEVEL_Y", "base_floor_y and ceiling_y must be integers.", level=lv_id)
            )
        elif ceil_y - floor_y < 2:
            issues.append(
                Issue(
                    "ERROR",
                    "L0_LOW_CEILING",
                    f"Level height {ceil_y - floor_y} m is below minimum standing height (2.0 m).",
                    level=lv_id,
                )
            )

    seen_box_ids: set[str] = set()
    for i, raw in enumerate(lv.get("prop_boxes", [])):
        bid = str(raw.get("id", f"prop_{i}"))
        if bid in seen_box_ids:
            issues.append(Issue("ERROR", "L0_DUPLICATE_ID", f"Duplicate prop_box id '{bid}'.", level=lv_id))
        seen_box_ids.add(bid)

        kind = raw.get("kind")
        if kind not in VALID_PROP_KINDS:
            issues.append(Issue("ERROR", "L0_INVALID_PROP_KIND", f"prop_box '{bid}' has invalid kind '{kind}'.", level=lv_id))
        shape = raw.get("shape", "Box")
        if shape not in VALID_PROP_SHAPES:
            issues.append(Issue("ERROR", "L0_INVALID_PROP_SHAPE", f"prop_box '{bid}' has invalid shape '{shape}'.", level=lv_id))

        pos = raw.get("pos", [])
        size = raw.get("size", [])
        if len(pos) != 3 or len(size) != 3:
            issues.append(Issue("ERROR", "L0_INVALID_BOX_VEC", f"prop_box '{bid}' pos/size must be 3-element arrays.", level=lv_id))
            continue

        if any(float(s) <= 0 for s in size):
            issues.append(
                Issue(
                    "ERROR",
                    "L0_NON_POSITIVE_SIZE",
                    f"prop_box '{bid}' has non-positive size {size}.",
                    level=lv_id,
                    coords=[float(pos[0]), float(pos[2])],
                )
            )

        # 0.05 m snap check (allow 0.01-0.02 m decal offset)
        if kind != "Decal":
            unsnapped = [v for v in (*pos, *size) if not is_snapped(float(v))]
            if unsnapped:
                issues.append(
                    Issue(
                        "ERROR",
                        "L0_UNSNAPPED_PROP",
                        f"prop_box '{bid}' has coordinates/size not snapped to 0.05 m: pos={pos}, size={size}.",
                        level=lv_id,
                        coords=[float(pos[0]), float(pos[2])],
                        fix_hint="Round pos and size to nearest 0.05 m (round(v * 20) / 20).",
                    )
                )

    for i, p in enumerate(lv.get("ports", [])):
        if p.get("side") not in VALID_PORT_SIDES:
            issues.append(Issue("ERROR", "L0_INVALID_PORT_SIDE", f"ports[{i}] has invalid side '{p.get('side')}'.", level=lv_id))
        if int(p.get("width", 0)) < 1 or int(p.get("height", 0)) < 1:
            issues.append(Issue("ERROR", "L0_INVALID_PORT_SIZE", f"ports[{i}] width/height must be >= 1.", level=lv_id))

    for i, vc in enumerate(lv.get("vertical_connectors", [])):
        vc_id = str(vc.get("id", f"vc_{i}"))
        if vc.get("type") not in VALID_VC_TYPES:
            issues.append(Issue("ERROR", "L0_INVALID_VC_TYPE", f"vertical_connector '{vc_id}' invalid type '{vc.get('type')}'.", level=lv_id))
        if "facing" in vc and vc["facing"] not in VALID_FACINGS:
            issues.append(Issue("ERROR", "L0_INVALID_FACING", f"vertical_connector '{vc_id}' invalid facing '{vc['facing']}'.", level=lv_id))

    for i, lt in enumerate(lv.get("lights", [])):
        lt_id = str(lt.get("id", f"light_{i}"))
        if lt.get("kind") not in VALID_LIGHT_KINDS:
            issues.append(Issue("ERROR", "L0_INVALID_LIGHT_KIND", f"light '{lt_id}' invalid kind '{lt.get('kind')}'.", level=lv_id))
        if lt.get("block") not in VALID_LIGHT_BLOCKS:
            issues.append(Issue("ERROR", "L0_INVALID_LIGHT_BLOCK", f"light '{lt_id}' invalid block '{lt.get('block')}'.", level=lv_id))

    for i, sp in enumerate(lv.get("spawns", [])):
        sp_id = str(sp.get("id", f"spawn_{i}"))
        if sp.get("kind") not in VALID_SPAWN_KINDS:
            issues.append(Issue("ERROR", "L0_INVALID_SPAWN_KIND", f"spawn '{sp_id}' invalid kind '{sp.get('kind')}'.", level=lv_id))

    # Z-fighting check for Decals coplanar with Walls
    boxes = parse_prop_boxes(lv)
    decals = [b for b in boxes if b.kind == "Decal"]
    walls = [b for b in boxes if b.kind in ("Wall", "Pillar")]
    for d in decals:
        for w in walls:
            if d.overlaps_3d(w, eps=0.0):
                issues.append(
                    Issue(
                        "WARNING",
                        "L0_DECAL_ZFIGHT",
                        f"Decal '{d.id}' overlaps or is coplanar with {w.kind} '{w.id}'.",
                        level=lv_id,
                        coords=[d.x0, d.z0],
                        fix_hint="Offset decal by 0.01-0.02 m from wall face to prevent Z-fighting.",
                    )
                )
