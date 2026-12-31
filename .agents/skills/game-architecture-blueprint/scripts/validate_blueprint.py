#!/usr/bin/env python3
"""MEGA Architectural Blueprint Validator CLI (L0-L5).

Usage:
  python3 validate_blueprint.py <blueprint.json> [--svg <floorplan.svg>] [--json] [--strict]
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from typing import Any

# Allow running directly as a script
SCRIPT_DIR = Path(__file__).resolve().parent
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))

from blueprint_validator.l0_schema import validate_l0
from blueprint_validator.l1_geometry import validate_l1
from blueprint_validator.l2_navgrid import validate_l2
from blueprint_validator.l3_openings_stairs import validate_l3
from blueprint_validator.l4_gameplay_lighting import validate_l4
from blueprint_validator.l5_svg_linter import validate_l5_svg
from blueprint_validator.models import Issue


def validate_blueprint(data: dict[str, Any], svg_path: str | None = None) -> list[Issue]:
    issues: list[Issue] = []
    issues.extend(validate_l0(data))

    levels = data.get("levels")
    if not isinstance(levels, list):
        return issues

    for idx, lv in enumerate(levels):
        if not isinstance(lv, dict):
            continue
        issues.extend(validate_l1(lv))
        l2_issues, nav = validate_l2(lv)
        issues.extend(l2_issues)
        issues.extend(validate_l3(lv))
        issues.extend(validate_l4(lv, nav))
        if svg_path and idx == 0:
            issues.extend(validate_l5_svg(svg_path, lv))

    return issues


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Validate MEGA architectural blueprint JSON (+ optional SVG).")
    parser.add_argument("blueprint_json", help="Path to blueprint.json")
    parser.add_argument("--svg", help="Optional path to floorplan.svg for L5 cross-checks")
    parser.add_argument("--json", action="store_true", dest="as_json", help="Output machine-readable JSON report")
    parser.add_argument("--strict", action="store_true", help="Treat WARNINGs as failure (exit code 1)")
    args = parser.parse_args(argv)

    bp_path = Path(args.blueprint_json)
    if not bp_path.is_file():
        print(f"ERROR: File not found: {bp_path}", file=sys.stderr)
        return 2

    try:
        data = json.loads(bp_path.read_text(encoding="utf-8"))
    except Exception as exc:
        print(f"ERROR: Failed to parse JSON '{bp_path}': {exc}", file=sys.stderr)
        return 2

    issues = validate_blueprint(data, svg_path=args.svg)
    errors = [i for i in issues if i.severity == "ERROR"]
    warnings = [i for i in issues if i.severity == "WARNING"]
    infos = [i for i in issues if i.severity == "INFO"]

    failed = len(errors) > 0 or (args.strict and len(warnings) > 0)
    status = "FAIL" if failed else "PASS"

    if args.as_json:
        report = {
            "status": status,
            "summary": {"errors": len(errors), "warnings": len(warnings), "info": len(infos)},
            "errors": [i.to_dict() for i in errors],
            "warnings": [i.to_dict() for i in warnings],
            "info": [i.to_dict() for i in infos],
        }
        print(json.dumps(report, indent=2, ensure_ascii=False))
    else:
        print(f"=== MEGA Blueprint Validation: {status} ===")
        print(f"File: {bp_path}" + (f" | SVG: {args.svg}" if args.svg else ""))
        print(f"Summary: {len(errors)} ERROR(s), {len(warnings)} WARNING(s), {len(infos)} INFO\n")
        for sev_name, group in (("ERRORS", errors), ("WARNINGS", warnings), ("INFO", infos)):
            if not group:
                continue
            print(f"--- {sev_name} ({len(group)}) ---")
            for item in group:
                loc = f" @ ({item.coords[0]:.2f}, {item.coords[1]:.2f})" if item.coords else ""
                lv_tag = f"[{item.level}] " if item.level else ""
                print(f"  [{item.rule}] {lv_tag}{item.message}{loc}")
                if item.fix_hint:
                    print(f"      -> Fix: {item.fix_hint}")
            print()

    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
