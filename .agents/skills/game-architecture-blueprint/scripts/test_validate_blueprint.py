"""Unit tests for MEGA Architectural Blueprint Validator (L0-L5)."""

from __future__ import annotations

import copy
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPT_DIR = Path(__file__).resolve().parent
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))

from validate_blueprint import validate_blueprint


def make_valid_blueprint() -> dict:
    """Minimal 6x6 m room with South port, door, north window, light, and player spawn."""
    return {
        "metadata": {
            "name": "Test Room",
            "target_mode": "hybrid",
            "biome": "UtilityComplex",
            "units": "meters",
            "voxel_grid": 1.0,
            "prop_snap": 0.05,
            "coordinate_system": "opengl-yup-rh",
            "player_metrics": {
                "radius": 0.30,
                "height": 1.75,
                "crouch_height": 1.05,
                "step_height": 0.52,
            },
        },
        "levels": [
            {
                "id": "floor_0",
                "base_floor_y": 0,
                "ceiling_y": 3,
                "tile_def": {"id": "test_6x6", "width": 6, "depth": 6},
                "prop_boxes": [
                    # North wall with 2.0 m window (x=2..4)
                    {"id": "w_n1", "kind": "Wall", "pos": [0.0, 0.0, 0.0], "size": [2.0, 3.0, 0.5], "block": "Concrete"},
                    {"id": "w_n_sill", "kind": "Wall", "pos": [2.0, 0.0, 0.0], "size": [2.0, 0.9, 0.5], "block": "Concrete"},
                    {"id": "w_n_lint", "kind": "Wall", "pos": [2.0, 2.2, 0.0], "size": [2.0, 0.8, 0.5], "block": "Concrete"},
                    {"id": "win_n", "kind": "Window", "pos": [2.0, 0.9, 0.2], "size": [2.0, 1.3, 0.1], "block": "Glass"},
                    {"id": "w_n2", "kind": "Wall", "pos": [4.0, 0.0, 0.0], "size": [2.0, 3.0, 0.5], "block": "Concrete"},
                    # South wall with 2.0 m port opening (x=2..4)
                    {"id": "w_s1", "kind": "Wall", "pos": [0.0, 0.0, 5.5], "size": [2.0, 3.0, 0.5], "block": "Concrete"},
                    {"id": "w_s2", "kind": "Wall", "pos": [4.0, 0.0, 5.5], "size": [2.0, 3.0, 0.5], "block": "Concrete"},
                    # West & East walls
                    {"id": "w_w", "kind": "Wall", "pos": [0.0, 0.0, 0.5], "size": [0.5, 3.0, 5.0], "block": "Concrete"},
                    {"id": "w_e", "kind": "Wall", "pos": [5.5, 0.0, 0.5], "size": [0.5, 3.0, 5.0], "block": "Concrete"},
                ],
                "ports": [
                    {"side": "South", "offset_along": 2, "offset_depth": 1, "local_y": 0, "width": 2, "height": 3, "port_tag": "entry"}
                ],
                "vertical_connectors": [],
                "lights": [{"id": "l1", "kind": "emissive_voxel", "position": [3.0, 2.9, 3.0], "block": "WarmBulb"}],
                "spawns": [{"id": "p1", "kind": "player", "position": [3.0, 0.0, 4.5], "yaw_deg": 180}],
            }
        ],
    }


class BlueprintValidatorTests(unittest.TestCase):
    def test_valid_blueprint_passes_cleanly(self) -> None:
        bp = make_valid_blueprint()
        issues = validate_blueprint(bp)
        self.assertEqual([i for i in issues if i.severity == "ERROR"], [])
        self.assertEqual([i for i in issues if i.severity == "WARNING"], [])

    def test_l0_unsnapped_prop_and_metric_mismatch(self) -> None:
        bp = make_valid_blueprint()
        bp["metadata"]["player_metrics"]["radius"] = 0.45
        bp["levels"][0]["prop_boxes"].append(
            {"id": "bad_snap", "kind": "Furniture", "pos": [1.03, 0.0, 1.0], "size": [0.5, 0.8, 0.5], "block": "Wood"}
        )
        rules = {i.rule for i in validate_blueprint(bp) if i.severity == "ERROR"}
        self.assertIn("L0_METRIC_MISMATCH", rules)
        self.assertIn("L0_UNSNAPPED_PROP", rules)

    def test_l1_stair_sliver_gap_and_furniture_collision(self) -> None:
        bp = make_valid_blueprint()
        bp["levels"][0]["prop_boxes"].extend([
            {"id": "step_1", "kind": "FloorSlab", "pos": [0.60, 0.0, 1.0], "size": [1.0, 0.25, 0.35], "block": "Concrete"},
            {"id": "f_hit", "kind": "Furniture", "pos": [0.30, 0.0, 3.0], "size": [0.5, 0.8, 0.5], "block": "Wood"},
        ])
        rules = {i.rule for i in validate_blueprint(bp) if i.severity == "ERROR"}
        self.assertIn("L1_STAIR_WALL_GAP", rules)
        self.assertIn("L1_FURNITURE_COLLISION", rules)

    def test_l2_unreachable_sealed_void_and_tight_clearance(self) -> None:
        bp = make_valid_blueprint()
        # Seal off a 1.5x2.0 m closet in NW corner with no door
        bp["levels"][0]["prop_boxes"].extend([
            {"id": "cl_e", "kind": "Wall", "pos": [2.0, 0.0, 0.5], "size": [0.15, 3.0, 2.0], "block": "WhitePaint"},
            {"id": "cl_s", "kind": "Wall", "pos": [0.5, 0.0, 2.5], "size": [1.65, 3.0, 0.15], "block": "WhitePaint"},
            # Furniture 0.35 m from East wall (x=5.5) -> tight clearance warning
            {"id": "tbl", "kind": "Furniture", "pos": [4.35, 0.0, 2.0], "size": [0.80, 0.8, 0.8], "block": "Wood"},
        ])
        issues = validate_blueprint(bp)
        self.assertIn("L2_UNREACHABLE_REGION", {i.rule for i in issues if i.severity == "ERROR"})
        self.assertIn("L2_TIGHT_FURN_WALL_CLEARANCE", {i.rule for i in issues if i.severity == "WARNING"})

    def test_l3_steep_stairs_and_unsupported_ladder(self) -> None:
        bp = make_valid_blueprint()
        bp["levels"][0]["prop_boxes"].extend([
            {"id": "st1", "kind": "FloorSlab", "pos": [0.5, 0.0, 1.0], "size": [1.0, 0.60, 0.30], "block": "Concrete"},
            {"id": "st2", "kind": "FloorSlab", "pos": [0.5, 0.0, 1.3], "size": [1.0, 1.20, 0.30], "block": "Concrete"},
        ])
        bp["levels"][0]["vertical_connectors"].extend([
            {"id": "vc_st", "type": "stairs_halfslab", "pos": [0.5, 0.0, 1.0], "size": [1.0, 1.2, 0.6], "facing": "South"},
            {"id": "vc_lad", "type": "ladder", "pos": [3.0, 0.0, 3.0], "size": [0.15, 3.0, 0.6], "facing": "West"},
        ])
        rules = {i.rule for i in validate_blueprint(bp) if i.severity == "ERROR"}
        self.assertIn("L3_STAIR_RISE_TOO_HIGH", rules)
        self.assertIn("L3_STAIR_TOO_STEEP", rules)
        self.assertIn("L3_LADDER_UNSUPPORTED", rules)

    def test_l4_unlit_room_and_blocked_port(self) -> None:
        bp = make_valid_blueprint()
        bp["levels"][0]["lights"] = []
        bp["levels"][0]["prop_boxes"].append(
            {"id": "port_blocker", "kind": "Furniture", "pos": [2.2, 0.0, 5.2], "size": [1.0, 1.0, 0.6], "block": "Wood"}
        )
        rules = {i.rule for i in validate_blueprint(bp) if i.severity == "ERROR"}
        self.assertIn("L4_UNLIT_REGION", rules)
        self.assertIn("L4_PORT_BLOCKED", rules)

    def test_l5_svg_duplicate_rect_and_badge_overlap(self) -> None:
        bp = make_valid_blueprint()
        svg = """<svg xmlns="http://www.w3.org/2000/svg" width="500" height="500">
          <line class="grid-1m" x1="100" y1="100" x2="100" y2="400"/>
          <line class="grid-1m" x1="150" y1="100" x2="150" y2="400"/>
          <line class="grid-1m" x1="100" y1="100" x2="400" y2="100"/>
          <line class="grid-1m" x1="100" y1="150" x2="400" y2="150"/>
          <rect class="wall-load" x="200" y="100" width="100" height="25"/>
          <rect class="wall-load" x="200" y="100" width="100" height="25"/>
          <text class="label" x="250" y="250">LIVING ROOM</text>
          <rect x="240" y="238" width="20" height="20" rx="4"/>
        </svg>"""
        with tempfile.NamedTemporaryFile("w", suffix=".svg", delete=False) as tmp:
            tmp.write(svg)
            tmp_path = tmp.name
        try:
            rules = {i.rule for i in validate_blueprint(bp, svg_path=tmp_path)}
            self.assertIn("L5_SVG_DUPLICATE_RECTS", rules)
            self.assertIn("L5_SVG_LABEL_BADGE_OVERLAP", rules)
        finally:
            Path(tmp_path).unlink(missing_ok=True)

    def test_l5_svg_misaligned_door_and_swing_overlap(self) -> None:
        bp = make_valid_blueprint()
        # Grid origin (100,100), scale 50px/m. Wall spans x=[0, 4 m] (px 100..300), z=[2.0, 2.15 m] (px 200..207.5).
        # Door 1 hinge at x=2.0 m (px 200) is buried inside the solid wall!
        # Door 2 overlaps Door 1 swing zone.
        svg = """<svg xmlns="http://www.w3.org/2000/svg" width="500" height="500">
          <line class="grid-1m" x1="100" y1="100" x2="100" y2="400"/>
          <line class="grid-1m" x1="150" y1="100" x2="150" y2="400"/>
          <line class="grid-1m" x1="100" y1="100" x2="400" y2="100"/>
          <line class="grid-1m" x1="100" y1="150" x2="400" y2="150"/>
          <rect class="prop-wall" x="100" y="200" width="200" height="7.5"/>
          <line class="door-leaf" x1="200" y1="204" x2="200" y2="246.5"/>
          <path class="door-arc" d="M 242.5 204 A 42.5 42.5 0 0 1 200 246.5"/>
          <line class="door-leaf" x1="210" y1="204" x2="210" y2="246.5"/>
          <path class="door-arc" d="M 252.5 204 A 42.5 42.5 0 0 1 210 246.5"/>
        </svg>"""
        with tempfile.NamedTemporaryFile("w", suffix=".svg", delete=False) as tmp:
            tmp.write(svg)
            tmp_path = tmp.name
        try:
            issues = validate_blueprint(bp, svg_path=tmp_path)
            self.assertIn("L5_SVG_DOOR_MISALIGNED", {i.rule for i in issues if i.severity == "ERROR"})
            self.assertIn("L5_SVG_DOOR_SWING_OVERLAP", {i.rule for i in issues if i.severity == "WARNING"})
        finally:
            Path(tmp_path).unlink(missing_ok=True)

    def test_l1_floating_stub_l3_wide_door_and_l5_jamb_light_overlap(self) -> None:
        bp = make_valid_blueprint()
        # Add a floating 0.50 m wall stub + a 1.40 m wide door lintel
        bp["levels"][0]["prop_boxes"].extend([
            {"id": "stub", "kind": "Wall", "pos": [2.5, 0.0, 2.5], "size": [0.50, 3.0, 0.15], "block": "WhitePaint"},
            {"id": "wide_lint", "kind": "Wall", "pos": [0.0, 2.15, 2.0], "size": [0.50, 0.85, 1.40], "block": "Concrete"},
        ])
        bp["levels"][0]["spawns"].append({"id": "d_wide", "kind": "door", "position": [0.25, 0.0, 2.7], "yaw_deg": 90})
        svg = """<svg xmlns="http://www.w3.org/2000/svg" width="500" height="500">
          <line class="grid-1m" x1="100" y1="100" x2="100" y2="400"/>
          <line class="grid-1m" x1="150" y1="100" x2="150" y2="400"/>
          <line class="grid-1m" x1="100" y1="100" x2="400" y2="100"/>
          <line class="grid-1m" x1="100" y1="150" x2="400" y2="150"/>
          <rect class="wall-load" x="100" y="100" width="25" height="100"/>
          <line class="door-leaf" x1="125" y1="200" x2="167.5" y2="200"/>
          <path class="door-arc" d="M 125 242.5 A 42.5 42.5 0 0 0 167.5 200"/>
          <circle cx="145" cy="220" r="2"/>
        </svg>"""
        with tempfile.NamedTemporaryFile("w", suffix=".svg", delete=False) as tmp:
            tmp.write(svg)
            tmp_path = tmp.name
        try:
            issues = validate_blueprint(bp, svg_path=tmp_path)
            err_rules = {i.rule for i in issues if i.severity == "ERROR"}
            warn_rules = {i.rule for i in issues if i.severity == "WARNING"}
            self.assertIn("L1_FLOATING_WALL_STUB", err_rules)
            self.assertIn("L3_DOOR_OPENING_GAP", err_rules)
            self.assertIn("L5_SVG_DOOR_JAMB_GAP", err_rules)
            self.assertIn("L5_SVG_DOOR_LIGHT_OVERLAP", warn_rules)
        finally:
            Path(tmp_path).unlink(missing_ok=True)


if __name__ == "__main__":
    unittest.main()
