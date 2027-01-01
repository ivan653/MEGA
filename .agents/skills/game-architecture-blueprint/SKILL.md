---
name: game-architecture-blueprint
description: Design scaled architectural blueprints (visual SVG floorplans and machine-readable JSON specs) for MEGA's 1m-voxel + 5cm-PropBox world architecture, then transfer them into C++ world generators (WorldGrid + PropBox) or modular tiles (TileSetConfig / TileCarverRegistry). Use when designing rooms, buildings, interiors, sewer/utility layouts, or modular tiles for MEGA.
metadata:
  version: "2.0"
  domain: mega-voxel-level-design
  target-engine: mega-cpp20-sdl3-opengl
---

# MEGA Architectural Blueprint & World Builder

Follow this two-phase workflow to design accurate, playable 3D spaces for **MEGA** and transfer them deterministically into C++ world generators (`WorldGrid` + `PropBox`) or modular tiles (`TileSetConfig` / `TileCarverRegistry`).

For C++ implementation patterns (`WorldGrid`, `PropBox`, `TileTypeDef`, `TileCarverRegistry`, `LightBaker`, `WorldMesher` constraints), read [mega-world-guide.md](references/mega-world-guide.md). For the spatial spec contract, use [blueprint-schema.json](assets/blueprint-schema.json).

---

## Phase 1: Architectural Blueprint Creation

### 1. Locked MEGA Engine Metrics (`src/core/Config.hpp`)
Do not invent generic metrics — use MEGA's exact simulation constants:
- **Coordinate System**: OpenGL right-handed Y-up (`+X` East, `+Y` Up, `+Z` South, `-Z` North). `1 unit = 1 meter`.
- **Hybrid Grid**:
  - **Voxel Grid (`Cell`)**: `1.0 m` (`CHUNK_SIZE = 16`, `REGION_SIZE = 128`, `WORLD_MIN_Y = -16`, `WORLD_MAX_Y = 160`).
  - **Fine / Prop Grid (`PropBox`, `TileWallBoxDef`, `TilePropSpawnDef`)**: `0.05 m` (`5 cm`, matching spatial inventory & 3D Tile Editor snap).
- **Player Metrics**:
  - `PLAYER_RADIUS = 0.30 m` (diameter `0.60 m`)
  - `PLAYER_HEIGHT = 1.75 m`, `PLAYER_EYE_Y = 1.56 m`
  - `PLAYER_CROUCH_HEIGHT = 1.05 m`, `PLAYER_CROUCH_EYE_Y = 0.88 m`
  - `STEP_HEIGHT = 0.52 m` (`halfSlab = 0.50 m` is walkable without jumping)
- **Architectural Standards**:
  - Structural walls: `1.0 m` voxel walls (`BlockType`) for coarse megastructure/underground boundaries, **or `0.50 m` `PropBox` (`TileWallBoxDef`) load-bearing walls** (snapped to `0.05 m`) for realistic buildings; ceiling slabs `1.0 m` or `0.5 m` (`halfSlab`).
  - Interior partitions / furniture / counters / frames: `PropBox` snapped to `0.05 m` (typical thin partition `0.10 m – 0.30 m`).
  - Minimum corridor/doorway clearance: `>= 1.0 m` (1 voxel) for structural passages; `>= 0.80 m` clear width between `PropBox` obstacles (`2 × PLAYER_RADIUS + 0.20 m`).
  - Minimum doorway height: `>= 2.0 m` (`>= 2` voxels) for standing, `>= 1.2 m` for crouch/crawl ducts.
  - **Staircase slope**: Target **`30°–40°`** (`<= 45°` max). Use `PropBox` steps (e.g. `0.25 m` rise × `0.35 m` tread = `35.5°`, flight width `>= 1.0 m`) or `0.50 m` `halfSlab` (`>= 1.0 m` run per `0.50 m` rise). Never exceed `0.50 m` rise per step (`STEP_HEIGHT = 0.52 m`); use 2-flight switchback stairs with a mid-landing for `3.0 m+` floor-to-floor heights.
- **Interior Planning & Residential Standards (DBN / Accepted Architectural Practice)**:
  - **Natural Daylight & Insolation:** Every habitable room (living room, bedroom) **and kitchen** must sit on an exterior facade with a `BlockType::Glass` window (`>= 1.5 m` wide, sill `~0.85–0.90 m`). Keep daylight room depth `<= 2.5×` window-head height (approx. `<= 6.0 m` for a `2.3 m` lintel); reserve windowless interior cores strictly for hallways, bathrooms/WC, pantries, and shafts.
  - **Functional Zoning & Wet-Zone Stacking:** Separate public/day zones (entry hallway, living room, kitchen) from private/night zones (bedrooms). Group kitchens and bathrooms/WC back-to-back along shared wet/utility risers; never open a bathroom/WC directly into a kitchen or living room (route via hallway/vestibule).
  - **Room Minimums & Proportions:** Avoid long, narrow tunnels (keep habitable room aspect ratio roughly `1:1` to `1:2`). Practical residential baselines (before any intentional gameplay scaling): living room `>= 14–16 m²` (width `>= 3.0 m`), bedroom `>= 9–12 m²` (width `>= 2.6 m`), kitchen `>= 7–8 m²` (width `>= 2.2 m`), combined bathroom/WC `>= 3.5–4.5 m²` (`>= 1.5 m` wide), entry hallway `>= 1.2–1.4 m` clear width, shared corridor `>= 1.5–2.0 m` (`3.0–4.0 m` in high-traffic deep buildings).
  - **Door Swings & Evacuation:** Entry/escape doors should swing outward along the egress path without blocking corridors or adjacent door swings; interior bathroom/WC doors swing outward into the hallway for rescue access. Stagger adjacent doorways in hallways so swing arcs never collide.
  - **Clean Architectural Shells:** Do **not** add meaningless placeholder furniture boxes just to fill rooms; include only real structural elements, `FloorSlab` infills, functional containers (`crate`, `locker`, `rare_cabinet`, `shelving_rack`), lights, and doors unless furniture is explicitly requested.
- **Industrial & Utility Complex Standards (`UtilityComplex` Starting Biome):**
  - **Break Corridor Monotony with Landmarks:** Combine varied corridor widths (`1–2 m` service bypasses, `3 m` transit corridors, `5–6 m` technical halls) and ceiling heights (`2.6–3.0 m` tight passages vs `5.0–6.0 m` tall halls) with distinct functional POI rooms: Boiler/Pump Hall (`8×10 m`, `5–6 m` ceiling, boilers/tanks/catwalks/pipe valves), Rack Warehouse (`7×9 m`, parallel `shelving_rack` aisles with `>= 1.0–1.5 m` stealth sightlines), Control/Security Room (`5×6 m`, grate/glass viewing window into corridor, console, barricadable shelter candidate), Staff Break/Locker Room (`5×7 m`), and Pipe Junction (`5×5 m` central pillar hub).
  - **Sightlines & Diegetic Engineering:** Use semi-transparent partitions (grates, viewing windows, doorway windows) so players spot threats or loot before committing. Route steam/gas pipes logically from boiler/junction rooms along ceilings/walls with reachable shutoff valves; pair steam bursts (loud hiss masks footsteps) and gas leaks (coughing alerts sound-hunters) with loop bypasses.
  - **Ecology-First Layout:** `UtilityComplex` has **no robots** and **no temperature hazard**. Design rooms and bypasses around **horned rats** (wall burrows) and the **blind acoustic/scent predator** (rack stealth, viewing windows, steam-masked passages, lockable/barricadable shelter rooms), plus micro-zone lighting/clutter variety (active/amber emergency, dark/blackout, cluttered/abandoned).

### 2. Produce Dual-Format Blueprints
Generate **both** a visual SVG floorplan for human review and a structured JSON spec for C++ translation:

1. **Visual SVG Floorplan (`floorplan.svg` or `floorplan_<level>.svg`)**
   - Top-down 2D architectural drawing (`1 m = 40px` or `50px`).
   - Show **two grid layers**: major `1.0 m` voxel grid + subtle `0.25 m` / `0.05 m` snap ticks where fine `PropBox` furniture/partitions exist.
   - Include: compass (`+X` East, `-Z` North, `+Z` South), scale bar, room labels & dimensions, `1.0 m` voxel walls (distinct fill by `BlockType`), `PropBox` furniture/partitions (`0.05 m` precision), `TilePort` openings (`N/E/S/W/Up/Down` with `width × height` and `portTag`), door swing arcs, ladder/hatch/half-slab stair markers (`UP`/`DN`), emissive light blocks (`ReactorGlow`, `SewerLamp`, `WarmBulb`), and architectural/loot spawns (`door`, `hatch`, `ladder`, `crate`, `locker`, etc.; `player`/`robot`/`rat_burrow` are optional).

2. **Machine-Readable Spatial Spec (`blueprint.json`)**
   - Conform to [blueprint-schema.json](assets/blueprint-schema.json).
   - Define `metadata` (`target_mode`: `"world_generator"` | `"modular_tile"` | `"hybrid"`), `levels` (`base_floor_y`, `ceiling_y`, explicit 3D vertical envelope), `voxel_rooms` (carved volumes + `BlockType` palette including `floor_block` and `ceiling_block`), `voxel_overrides` (`1 m` cells, `half_slab`, and `Air` cutouts at `y = ceiling_y` for stairs/elevators/hatches), `prop_boxes` (`min`/`max` or `pos`/`size` snapped to `0.05 m`, `BlockType`, `collidable`, `emissive`, `stretch_uv`, including `FloorSlab` infills around non-voxel-aligned shafts), `ports` (`PortSide`, `offset_along`, `width`, `height`, `port_tag`), `vertical_connectors` (`stairs_halfslab`, `ladder`, `hatch`, `ramp`), `lights` (emissive blocks / `PropBox` / street/courtyard lamps), and `spawns` (`door`, `hatch`, `ladder`, `crate`, `locker`, etc.; entity spawns like `player`, `robot`, `rat_burrow` are optional).

### 3. Validate Playability, Realism & Isolation (Automated Gate)
Run the bundled blueprint validator before finalizing the SVG or writing C++:
```bash
python3 .agents/skills/game-architecture-blueprint/scripts/validate_blueprint.py <blueprint.json> --svg <floorplan.svg>
```
Fix all `ERROR`s (and review `WARNING`s) until the validator reports **`PASS`**:
- **L0 (Schema & Metrics):** `0.05 m` snap, MEGA `Config.hpp` player metrics, valid `BlockType`/`PortSide`/`TilePropKind`, decal Z-fighting.
- **L1 (3D Geometry):** No duplicate boxes, no furniture/wall collisions, no wall corner overlaps, no `0.01–0.25 m` sliver crevices between stairs and walls.
- **L2 (NavGrid & Connectivity):** Flood-fill reachability from `TilePort`/`player` spawn (catches isolated rooms & sealed voids), `>= 0.80 m` clear width between `PropBox` obstacles (`>= 1.0 m` in voxel corridors).
- **L3 (Openings & Vertical Safety):** Unobstructed `>= 2.0 m` doorway headroom, door swing clearance, undoor'd lintels/archways, stair rise `<= 0.50 m` & slope `<= 45°` (prefer `30°–40°`), flush-tread detection, `Up` port check, and supported ladders/hatches.
- **L4 (Lighting, Windows & Spawns):** Every reachable room (`>= 2.0 m²`) has `>= 1` emissive light source for `LightBaker`; `BlockType::Glass` windows `>= 1.5 m` wide; no spawn or `TilePort` blocked by `collidable` geometry.
- **L5 (SVG Drafting & Consistency):** No duplicate stacked `<rect>`s, no 3D lintels drawn as opaque 2D walls, no label/badge overlaps, and accurate clear-width annotations.

---

## Phase 2: Transferring Blueprints to MEGA C++

### 1. Respect CPU / OpenGL Separation (`AGENTS.md`)
- **NEVER** `#include <epoxy/gl.h>` or emit VAO/VBO/shader code in `src/world/*`, `src/game/*`, `src/core/*`, or `src/audio/*`.
- All geometry is authored as **`WorldGrid` voxels (`Cell`)** and **`PropBox` AABBs**; `WorldMesher` in `src/render/` handles meshing, corner AO, face normals, and UV tiling automatically.

### 2. Choose the Target Path
1. **Path A — Procedural Room / Biome Generator (`src/world/gen/*.cpp`)**:
   - Carve air/floor/wall/ceiling `Cell`s in `WorldGrid` (`1.0 m` grid, `setBlock` / `setCell` with `halfSlab` where needed).
   - Emit `PropBox` entries for thin partitions, counters, shelves, frames, window panes (`BlockType::Glass`), and wall decals (`stretchUV = true`).
   - Emit `Door`, `Ladder`, `Hatch`, `Light`, and spawn/loot markers into the generator's output structs (`MegaResult`).
2. **Path B — Modular Tile (`TileSetConfig` / `TileCarverRegistry`)**:
   - Map `blueprint.json` into a `TileTypeDef` (`width`, `depth`, `baseFloorY`, `baseCeilingY`, `carverId`, `ports`, `variants`).
   - Map `prop_boxes` to `TileWallBoxDef` (`TileBoxKind`: `Wall`, `Window`, `Pillar`, `FloorSlab`, `Cutout`; `TileBoxShape`: `Box`, `Arch`, `LShape`, `Sloped`) or custom `TileCarverFn` registered in `TileCarverRegistry`.
   - Map `voxel_overrides` to `TileCellOverride` (`x`, `z`, `block`, `fullHeight`).
   - Map `spawns` to `TilePropSpawnDef` (`TilePropKind`, `useExactPos = true`, `exactPos`, `yawDeg`, `scale`, `lootTableId`).

### 3. Orientation, Container & Multi-Floor Stair Rules (Mandatory C++ Checks)
- **Exact 1:1 JSON-to-C++ Transfer:** Never transcribe `prop_boxes` manually from truncated output or infer missing partitions from furniture positions. Generate or cross-verify every wall/partition coordinate directly from the full `blueprint.json`.
- **Orientation-Exact Doors (`RoomDoorPlacement` / `HingeDoor`):** `HingeDoor` extends from `hingePos` along `(+cos(closedYaw), -sin(closedYaw))` by `width`. **Never** hardcode `yawSide`/`yawFwd` from `yaw_deg` or place `hingePos` at a doorway center. Transform both blueprint jamb endpoints (`pA` hinge, `pB` latch) into world space and compute `closedYaw = std::atan2(-(pB.z - pA.z), pB.x - pA.x)` and `width = distance(pA, pB)`, with `height` matching the lintel (`2.15 m`).
- **Hollow, Oriented Lockers & Double Cabinets (`LockerPlacement` / `DoubleCabinetPlacement`):** Never emit a solid `PropBox` over `interiorBox` or put `hingePos` at the container center. Build a hollow 5-panel shell (`back`, `left`, `right`, `top`, `bottom`, thickness `0.05 m`) flush against the backing wall in local blueprint coordinates, and compute `hingePos` + `closedYaw` (`atan2(-dz, dx)`) along the open front face (mirroring `UtilityProps.cpp`).
- **Multi-Floor Stairs, Headroom & Underside Lighting:**
  - Never extrude upper stair steps or mid-landings solid down to `y = 0.00` on stackable floors: `Player::update` probes `y + STEP_HEIGHT + PLAYER_HEIGHT` (`2.27 m`), so a solid upper flight crushes headroom on the flight below. Use overlapping step thickness `>= rise + 0.15 m` (e.g. `yBot = max(0, yTop - 0.55)` for `0.35 m` rise) and `0.25–0.35 m` mid-landing slabs (`yBot = yTop - 0.35`) to both preserve `> 3.0 m` headroom and eliminate triangular soffit gaps underneath.
  - Carve `floorY - 1` (and omit intermediate `floorY + 3` ceiling voxels) across the full stair + mid-landing shaft so no 1 m voxel slab overhangs the stairs.
  - **3D Floor/Ceiling Slab Continuity (`FloorSlab` Infills):** Whenever a `1.0 m` voxel shaft cutout (`inStairShaft`, `inElevShaft`, `inHatchShaft`) is larger than the `0.05 m`-snapped `PropBox` stairwell/elevator walls, emit `1.0 m`-thick (`y0 = -1.00, y1 = 0.00` relative to `floorY`) `FloorSlab` `PropBox`es on every upper floor (`f > startFloor`) to seal the margins between the `1.0 m` voxel cutout and the shaft/wall edges (preventing holes in both the upper floor and the ceiling below).
  - **Full `FLOOR_HEIGHT` Exterior Walls:** When `FLOOR_HEIGHT` (`4.0 m`) exceeds `ceiling_y` (`3.0 m`) by a `1.0 m` inter-floor slab, extend exterior walls and window lintels to `y1 = FLOOR_HEIGHT` (`4.00 m`) so cutout stairwell/elevator shafts never leave a `1.0 m` horizontal slit to the outside sky.
  - **Region-Boundary AABB Overlap (`128×128 m` Streaming):** Never early-out a section generator with a single point check (`inReg(centerX, centerZ)`), which slices straddling buildings open at region borders. Test the section's full world AABB against `[rx0, rx1) × [rz0, rz1)`, and guard summary counters/single-point entities (`ladders`) by `inReg(anchor)`.
  - **Parametric Arbitrary-Depth Buildings:** Decompose variable-depth corridor sections into `Tail` (courtyard end cap absorbing remainder depth `>= 6 m`) + `Bay × N` (repeating `12 m` dual-apartment module with `6.0 m` daylight wings) + `Head` (fixed `10 m` street stairwell/elevator core).
  - Emit `PointLight3D` on **every** active stairwell floor (plus mid-landing) so `PropBox` stair undersides (`ny = -1`) receive diffuse light from the floor below instead of rendering pitch-black.

### 4. Verify Build, Tests & Playability
1. Cross-check `WorldGrid` bounds, `PropBox` `0.05 m` snapping, `TilePort` alignments, and `LightBaker` / `PointLight3D` coverage against `blueprint.json`.
2. Add or update deterministic CPU tests in `tests/PhysicsAndWorldGenTests.cpp` or `tests/DowntownTests.cpp` verifying door/locker orientation across rotations, room connectivity, and real `Player::update` (`FIXED_DT = 1/60`) stair climbing to the next floor.
3. Run the full build and test suite:
   ```bash
   cmake --build build -j2 && ctest --test-dir build --output-on-failure
   ```
   Report exact build and `ctest` results.
