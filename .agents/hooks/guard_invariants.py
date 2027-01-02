#!/usr/bin/env python3
"""Antigravity PreToolUse hook enforcing deterministic MEGA invariants.

Reads camelCase protojson from stdin and writes strict camelCase protojson to stdout:
- {} on allow
- {"decision": "deny" | "ask", "reason": "..."} on violation
"""

import json
import re
import sys

CPU_ONLY_DIRS = (
    "src/core/",
    "src/world/",
    "src/game/",
    "src/audio/",
    "src/editor/core/",
)

EPOXY_RE = re.compile(r'^\s*#\s*include\s*[<"]epoxy/gl\.h[>"]', re.MULTILINE)
IMGUI_RE = re.compile(r'^\s*#\s*include\s*[<"]imgui\.h[>"]', re.MULTILINE)
BUILD_WIN_RE = re.compile(r'\bbuild-win\b')


def normalize_path(path: str) -> str:
    return path.replace("\\", "/")


def extract_written_text(args: dict) -> str:
    chunks = []
    for key in ("Content", "Replacement"):
        val = args.get(key)
        if isinstance(val, str):
            chunks.append(val)
    edits = args.get("Edits")
    if isinstance(edits, list):
        for item in edits:
            if isinstance(item, dict) and isinstance(item.get("Replacement"), str):
                chunks.append(item["Replacement"])
    return "\n".join(chunks)


def check_file_tool(args: dict) -> dict:
    raw_path = args.get("Path", "")
    if not isinstance(raw_path, str) or not raw_path:
        return {}
    path = normalize_path(raw_path)

    # 1. Protect live user config from accidental overwrites
    if path.endswith("/build/mega.cfg") or path == "build/mega.cfg":
        return {
            "decision": "deny",
            "reason": (
                "MEGA invariant: never overwrite build/mega.cfg. "
                "Use temporary paths in /tmp/ for config tests."
            ),
        }

    new_text = extract_written_text(args)
    if not new_text:
        return {}

    # 2. CPU / OpenGL header isolation
    if any(f"/{d}" in path or path.startswith(d) for d in CPU_ONLY_DIRS):
        if EPOXY_RE.search(new_text):
            return {
                "decision": "deny",
                "reason": (
                    "MEGA invariant: #include <epoxy/gl.h> is forbidden in "
                    "src/core/, src/world/, src/game/, src/audio/, and src/editor/core/. "
                    "Keep OpenGL strictly inside src/render/ and src/editor/render/."
                ),
            }

    # 3. Headless editor core isolation (no ImGui in src/editor/core/)
    if "/src/editor/core/" in path or path.startswith("src/editor/core/"):
        if IMGUI_RE.search(new_text):
            return {
                "decision": "deny",
                "reason": (
                    "MEGA invariant: #include <imgui.h> is forbidden in src/editor/core/. "
                    "Keep editor business logic headless and ImGui-free."
                ),
            }

    return {}


def check_command_tool(args: dict, last_user_input: str) -> dict:
    cmd = args.get("CommandLine", "")
    if not isinstance(cmd, str) or not cmd:
        return {}

    if BUILD_WIN_RE.search(cmd):
        user_lower = (last_user_input or "").lower()
        if "build-win" not in user_lower and "windows" not in user_lower and "mingw" not in user_lower:
            return {
                "decision": "ask",
                "reason": (
                    "MEGA invariant: target platform is Linux (build/). "
                    "Confirm before running a build-win command."
                ),
            }

    return {}


def main() -> int:
    try:
        payload = json.load(sys.stdin)
    except Exception:
        print("{}")
        return 0

    tool_call = payload.get("toolCall") or {}
    tool_name = tool_call.get("name", "")
    args = tool_call.get("args") or {}
    last_user_input = payload.get("lastUserInput", "")

    result = {}
    if tool_name in ("write_file", "edit_file"):
        result = check_file_tool(args)
    elif tool_name == "run_command":
        result = check_command_tool(args, last_user_input)

    print(json.dumps(result))
    return 0


if __name__ == "__main__":
    sys.exit(main())
