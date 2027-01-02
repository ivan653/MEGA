---
name: worldgen-level-design
description: Design, modify, audit, and visually verify MEGA procedural biomes, room/cluster grammars, infinite streaming seams, and systemic hazards (pipes, valves, gates) using tools/audit_worldgen.cpp and tools/render_worldgen_maps.py.
---

# Worldgen & Level-Design Workflow

Use this skill whenever creating or modifying biome generation, corridor/room layouts, POI placement, infinite streaming, or spatial hazards (`UtilityComplex`, `CorrosionSewers`, `Downtown`).

## 1. Unified Grammar Rules (Never Split Core vs Outer)
- **Single generator path:** Every cell/region across the infinite world must use the **same** procedural generator (`generateMacroCell` or equivalent). Never build a rich "core" and a stripped-down "outer" fallback.
- **No directional/coordinate hardcodes:** Every hazard, gate, room archetype, and opening must work identically across all 4 orientations (`N`/`S`/`W`/`E`), negative and positive world coordinates (`x < 0`, `z < 0`), and arbitrarily far regions (`> 2 km`).
- **4-level specification:** Define edits in `docs/blueprints/<biome>_spec.md` before coding:
  1. **Room archetype:** interior size range, ceiling height, shape (`rect`, `L`, `pillared 3×3`, `enfilade`, `alcove`), opening types (`door 1×2`, `arch 2×3`, `glass`).
  2. **Adjacency:** what it connects to, opening count, forbidden neighbors.
  3. **Cluster grammar:** how crossroads combine archetypes and scale symmetrically across all quadrants.
  4. **Systemic invariants:** paired mechanic distance (e.g. `hazard ↔ counter-play`), orientation balance (`H` vs `V`), reachability, and density parity.

## 2. Hard Invariants (Must Be `0` Across Multi-Seed Audit)
- `room-room overlaps == 0` (`margin >= 1`) and `room-corridor overlaps == 0`
- `starter violations == 0` (spawn room & doorway clear of all rooms/props)
- `blocked corridor voxels == 0` (no 1m Concrete end-caps sealing portals across region seams; use safe shell fills that never overwrite carved `Air`/`Glass`)
- `border dead ends == 0` (all outgoing main arteries align with neighbor cell seams)
- `floating low/mid pipes == 0` (wall-backed runs terminate into sleeves at openings instead of dangling across doorways)
- `pipe-pipe overlaps == 0` and `pipe-furniture overlaps == 0` (emit structural pipes with `collidable=true` *before* populating corridor props)
- `disconnected guides == 0` and `unreachable valves == 0`
- Never use raw negative sentinel coordinates (e.g. `runStart >= 0`) — track active runs with an explicit `bool`.

## 3. Mandatory Verification Gate Before Reporting Completion
1. **Run the permanent multi-seed CLI auditor (`tools/audit_worldgen.cpp`):**
   ```bash
   g++ -std=c++20 -O2 -Isrc tools/audit_worldgen.cpp \
     build/CMakeFiles/mega_sim.dir/src/world/gen/*.o \
     build/CMakeFiles/mega_sim.dir/src/world/*.o \
     build/CMakeFiles/mega_sim.dir/src/core/*.o -lSDL3 -o build/audit_worldgen
   ./build/audit_worldgen --seeds 21
   ```
   Confirm `0` hard errors, balanced `H / V` distribution, target `gate ↔ BoilerHall` distance range, and `far (~4km) pipe props > 0`.
2. **Run focused unit tests:**
   ```bash
   cmake --build build -j2 && ./build/mega_tests --gtest_filter="UtilityGameplayTests.*:UtilityMacroBiomeTest.*"
   ```
3. **Visual map verification (`tools/render_worldgen_maps.py`):**
   - `--mode cad`: pure `1-bit` unaliased black-on-white wall outline PNG (`seed*_cad_pixel.png`) — ideal for reviewing shapes, openings, Z-jogs, and user redlines.
   - `--mode rooms`: `512×512 m` colored architectural floor-plan (`seed*_rooms_map.png`) verifying room type balance, `3×3` pillars, and core/outer parity.
   - `--mode macro`: `2×2 km` macro map (`seed*_macro_map.png`) verifying seamless infinite grid, `H`/`V` gate balance, guiding pipe paths, and BoilerHall distances.
   - Inspect generated PNGs via `read_file` before claiming completion.

## 4. Anti-Patterns (Never Do)
- **Core vs. outer split:** Never build a handcrafted center with a stripped-down outer fallback; all cells must run the same generator.
- **Axis/quadrant/sentinel hardcodes:** Never hardcode `+X`/`+Z` assumptions or raw `>= 0` coordinate sentinels (breaks negative regions); track active runs with explicit `bool`.
- **Overwriting carved openings:** Never emit solid 1 m Concrete end-caps across region seams that seal `Air`/`Glass` portals.
- **Manual prop-coordinate micro-tuning in C++:** Never burn iterations nudging individual prop `(x, y, z)` coordinates in C++ when the composition belongs in a modular tile (`mega_editor`), a reusable `StoryVignette`, or a constraint rule.
- **Unverified claims:** Never report worldgen changes complete without running `audit_worldgen` (`0` hard errors) and inspecting rendered PNG maps via `read_file`.

## 5. Reference Specs
- `docs/blueprints/utility_complex_spec.md` — authoritative room, cluster, pipe, and hazard contract for `UtilityComplex`.
