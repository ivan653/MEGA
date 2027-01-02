---
name: game-architecture-blueprint
description: Design scaled SVG/JSON architectural blueprints for MEGA's 1m-voxel + 5cm-PropBox world and transfer them into C++ generators or modular tiles.
metadata:
  version: "2.1"
  domain: mega-voxel-level-design
  target-engine: mega-cpp20-sdl3-opengl
---

# MEGA Architectural Blueprint & World Builder

Read focused references on demand:
- **DBN residential, `UtilityComplex` & SVG/JSON specs:** [references/architectural-standards.md](references/architectural-standards.md)
- **C++ transfer (`WorldGrid`, `PropBox`, `TileSetConfig`, doors/lockers/stairs):** [references/mega-world-guide.md](references/mega-world-guide.md)
- **JSON schema contract:** [assets/blueprint-schema.json](assets/blueprint-schema.json)

## Phase 1: Locked Engine Metrics (`src/core/Config.hpp`)
- **Axes & scale:** Right-handed Y-up (`+X` East, `+Y` Up, `+Z` South, `-Z` North), `1 unit = 1 m`.
- **Hybrid grid:** `1.0 m` voxel `Cell` (`CHUNK_SIZE = 16`, `REGION_SIZE = 128`, `WORLD_MIN_Y = -16`, `WORLD_MAX_Y = 160`) + `0.05 m` (`5 cm`) `PropBox` / `TileWallBoxDef`.
- **Player metrics:** `RADIUS = 0.30 m`, `HEIGHT = 1.75 m` (`EYE_Y = 1.56 m`), `CROUCH_HEIGHT = 1.05 m` (`CROUCH_EYE_Y = 0.88 m`), `STEP_HEIGHT = 0.52 m` (`0.50 m` `halfSlab` walkable).
- **Minimum clearances:** Structural walls `1.0 m` voxel or `0.50 m` `PropBox`; thin partitions `0.10–0.30 m`; passages `>= 1.0 m` voxel / `>= 0.80 m` between `PropBox`es; doorway height `>= 2.0 m` standing / `>= 1.2 m` crawl.
- **Stairs:** Target `30°–40°` (`<= 45°` max), `rise <= 0.50 m`, width `>= 1.0 m`, 2-flight switchback with mid-landing for `3.0 m+` floor-to-floor rise.

## Phase 2: Author, Validate & Transfer
1. **Author dual blueprints:** `floorplan.svg` (`1 m = 40px/50px`) + `blueprint.json` matching `blueprint-schema.json` (follow [architectural-standards.md](references/architectural-standards.md) for residential DBN or `UtilityComplex` rules).
2. **Mandatory automated validation gate:**
   ```bash
   python3 .agents/skills/game-architecture-blueprint/scripts/validate_blueprint.py <blueprint.json> --svg <floorplan.svg>
   ```
   Fix all `ERROR`s (and review `WARNING`s) across L0 (schema/snap), L1 (3D collisions/slivers), L2 (NavGrid reachability/widths), L3 (headroom/door swings/stairs), L4 (lights/windows/spawns), and L5 (SVG consistency) until **`PASS`**.
3. **Transfer to C++** (never `#include <epoxy/gl.h>` outside `src/render/`):
   - Follow [mega-world-guide.md](references/mega-world-guide.md) for Path A (`src/world/gen/*.cpp`) or Path B (`TileSetConfig` / `TileCarverRegistry`), **including Section 5** (exact 1:1 JSON transfer, orientation-exact doors & hollow lockers, stair headroom, `FloorSlab` infills, `FLOOR_HEIGHT` exterior walls, region-AABB overlap, per-floor stairwell lighting).
4. **Verify:** Add deterministic tests in `tests/PhysicsAndWorldGenTests.cpp` or `tests/DowntownTests.cpp` (orientations, connectivity, real `Player::update` stair climb), then run:
   ```bash
   cmake --build build -j2 && ctest --test-dir build --output-on-failure
   ```

## Phase 3: Anti-Patterns (Never Do)
- **Skipping `validate_blueprint.py`:** Never transfer a blueprint to C++ with unresolved `ERROR`s or unverified SVG parity.
- **Approximate JSON→C++ rewrites:** Never eyeball or simplify blueprint coordinates during transfer; keep exact 1:1 metrics and orientation-exact doors/lockers/stairs.
- **Missing clearances or floating props:** Never leave `< 2.0 m` standing headroom, `< 0.80 m` walkways, or ungrounded `PropBox`es.
- **Header boundary violations:** Never `#include <epoxy/gl.h>` outside `src/render/` (enforced by `.agents/hooks.json`).
