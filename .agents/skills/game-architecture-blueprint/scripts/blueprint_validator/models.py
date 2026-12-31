"""Shared data models, constants, and 3D AABB helpers for MEGA blueprint validation."""

from __future__ import annotations

from dataclasses import dataclass, field
import math
from typing import Any

# Locked MEGA Engine Metrics (src/core/Config.hpp)
EXPECTED_VOXEL_GRID = 1.0
EXPECTED_PROP_SNAP = 0.05
PLAYER_RADIUS = 0.30
PLAYER_HEIGHT = 1.75
PLAYER_CROUCH_HEIGHT = 1.05
STEP_HEIGHT = 0.52
MAX_STEP_RISE = 0.50
MIN_CLEAR_WIDTH = 0.80  # 2 * PLAYER_RADIUS + 0.20 m
MIN_VOXEL_CORRIDOR = 1.00
MIN_DOOR_HEIGHT = 2.00
MIN_CROUCH_HEIGHT = 1.20
MIN_WINDOW_WIDTH = 1.50
MAX_STAIR_SLOPE_DEG = 45.0
OPTIMAL_STAIR_MIN_DEG = 28.0
OPTIMAL_STAIR_MAX_DEG = 41.0

VALID_TARGET_MODES = {"world_generator", "modular_tile", "hybrid"}
VALID_BIOMES = {"UtilityComplex", "CorrosionSewers", "Downtown", "Custom"}
VALID_PROP_KINDS = {"Wall", "Window", "Pillar", "FloorSlab", "Cutout", "Furniture", "Decal"}
VALID_PROP_SHAPES = {"Box", "Arch", "LShape", "Sloped"}
VALID_PORT_SIDES = {"North", "East", "South", "West", "Up", "Down"}
VALID_VC_TYPES = {"stairs_halfslab", "ladder", "hatch", "ramp"}
VALID_LIGHT_KINDS = {"emissive_voxel", "emissive_prop", "street_lamp", "courtyard_lamp"}
VALID_LIGHT_BLOCKS = {"ReactorGlow", "SewerLamp", "WarmBulb"}
VALID_SPAWN_KINDS = {
    "player", "robot", "rat_burrow", "moss_patch", "door", "hatch", "ladder",
    "crate", "cabinet", "rare_cabinet", "shelving_rack", "locker", "lamp",
}
VALID_FACINGS = {"North", "East", "South", "West"}

EPS = 1e-4


@dataclass
class Issue:
    severity: str  # "ERROR", "WARNING", "INFO"
    rule: str
    message: str
    level: str = ""
    coords: list[float] | None = None
    fix_hint: str = ""
    extra: dict[str, Any] = field(default_factory=dict)

    def to_dict(self) -> dict[str, Any]:
        d: dict[str, Any] = {
            "severity": self.severity,
            "rule": self.rule,
            "level": self.level,
            "message": self.message,
        }
        if self.coords is not None:
            d["coords"] = [round(c, 3) for c in self.coords]
        if self.fix_hint:
            d["fix_hint"] = self.fix_hint
        if self.extra:
            d["extra"] = self.extra
        return d


@dataclass
class AABB3D:
    id: str
    kind: str
    block: str
    x0: float
    y0: float
    z0: float
    x1: float
    y1: float
    z1: float
    collidable: bool = True
    emissive: bool = False
    stretch_uv: bool = False
    shape: str = "Box"

    @property
    def sx(self) -> float:
        return self.x1 - self.x0

    @property
    def sy(self) -> float:
        return self.y1 - self.y0

    @property
    def sz(self) -> float:
        return self.z1 - self.z0

    @property
    def center_xz(self) -> tuple[float, float]:
        return ((self.x0 + self.x1) * 0.5, (self.z0 + self.z1) * 0.5)

    def overlaps_3d(self, other: AABB3D, eps: float = EPS) -> bool:
        return (
            min(self.x1, other.x1) - max(self.x0, other.x0) > eps
            and min(self.y1, other.y1) - max(self.y0, other.y0) > eps
            and min(self.z1, other.z1) - max(self.z0, other.z0) > eps
        )

    def overlaps_y(self, y_min: float, y_max: float, eps: float = EPS) -> bool:
        return min(self.y1, y_max) - max(self.y0, y_min) > eps

    def overlaps_xz(self, other: AABB3D, eps: float = EPS) -> bool:
        return (
            min(self.x1, other.x1) - max(self.x0, other.x0) > eps
            and min(self.z1, other.z1) - max(self.z0, other.z0) > eps
        )

    def dist_xz(self, other: AABB3D) -> tuple[float, float, float]:
        dx = max(0.0, max(self.x0, other.x0) - min(self.x1, other.x1))
        dz = max(0.0, max(self.z0, other.z0) - min(self.z1, other.z1))
        return math.hypot(dx, dz), dx, dz


def parse_prop_boxes(level: dict[str, Any]) -> list[AABB3D]:
    boxes: list[AABB3D] = []
    for raw in level.get("prop_boxes", []):
        pos = raw.get("pos", [0.0, 0.0, 0.0])
        size = raw.get("size", [0.0, 0.0, 0.0])
        if len(pos) != 3 or len(size) != 3:
            continue
        x0, y0, z0 = float(pos[0]), float(pos[1]), float(pos[2])
        sx, sy, sz = float(size[0]), float(size[1]), float(size[2])
        boxes.append(
            AABB3D(
                id=str(raw.get("id", "<unnamed>")),
                kind=str(raw.get("kind", "")),
                block=str(raw.get("block", "")),
                x0=x0,
                y0=y0,
                z0=z0,
                x1=x0 + sx,
                y1=y0 + sy,
                z1=z0 + sz,
                collidable=bool(raw.get("collidable", True)),
                emissive=bool(raw.get("emissive", False)),
                stretch_uv=bool(raw.get("stretch_uv", False)),
                shape=str(raw.get("shape", "Box")),
            )
        )
    return boxes


def is_snapped(value: float, step: float = EXPECTED_PROP_SNAP, tol: float = 1e-3) -> bool:
    rem = abs(value / step - round(value / step)) * step
    return rem <= tol


def get_level_bounds(level: dict[str, Any], boxes: list[AABB3D]) -> tuple[float, float, float, float]:
    """Compute (min_x, min_z, max_x, max_z) for the level from tile_def, voxel_rooms, or boxes."""
    td = level.get("tile_def")
    if isinstance(td, dict) and "width" in td and "depth" in td:
        return (0.0, 0.0, float(td["width"]), float(td["depth"]))
    xs: list[float] = []
    zs: list[float] = []
    for vr in level.get("voxel_rooms", []):
        b = vr.get("bounds", {})
        if all(k in b for k in ("x", "z", "width", "depth")):
            xs.extend([float(b["x"]), float(b["x"] + b["width"])])
            zs.extend([float(b["z"]), float(b["z"] + b["depth"])])
    for box in boxes:
        xs.extend([box.x0, box.x1])
        zs.extend([box.z0, box.z1])
    if not xs or not zs:
        return (0.0, 0.0, 0.0, 0.0)
    return (min(xs), min(zs), max(xs), max(zs))
