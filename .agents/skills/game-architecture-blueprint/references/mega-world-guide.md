# MEGA C++ World & Tile Implementation Reference

Use this reference when transferring `blueprint.json` into MEGA's C++ world-generation subsystems (`src/world/WorldGrid.hpp`, `src/world/gen/TileSetConfig.hpp`, `src/world/gen/ModularTileGenerator.hpp`).

> **Strict Rule (`AGENTS.md`):** Never `#include <epoxy/gl.h>` or write raw OpenGL VAO/VBO code in `src/world/*` or `src/game/*`. `WorldMesher` (`src/render/WorldMesher.hpp`) automatically meshes `WorldGrid` cells and `PropBox` instances with corner AO, flat normals, and world-space UVs.

---

## 1. Coordinate Mapping (2D Blueprint -> MEGA World Space)

- MEGA uses OpenGL right-handed Y-up: `+X` East, `+Y` Up, `+Z` South (`-Z` North).
- `1 unit = 1.0 m`.
- Map 2D blueprint `(bx, bz)` at elevation `by`:
  - `world_pos = (bx, by, bz)`
  - Keep `+X` right and `+Z` down in SVG top-down plans (so `-Z` is North/up on screen, matching `PortSide::North = -Z`, `East = +X`, `South = +Z`, `West = -X`).

---

## 2. Two-Layer Geometry: Voxels (`Cell`) + `PropBox`

### Layer 1: `1.0 m` Voxel Grid (`WorldGrid` / `Chunk`)
- Use `BlockType` (`Concrete`, `TechPanel`, `DarkSteel`, `SewerBrick`, `SewerFloor`, `SewerWater`, `GreyTile`, `WhiteTile`, `GreenPaint`, `WhitePaint`, `Glass`, etc.) for:
  - Structural walls, floors, and ceilings (`1.0 m` thick).
  - Stairs and raised platforms using `Cell::halfSlab = true` (`0.50 m` high, walkable via `STEP_HEIGHT = 0.52f`).
  - Emissive light sources (`ReactorGlow`, `SewerLamp`, `WarmBulb`) — `LightBaker` propagates voxel light from cells where `Cell::isEmissive()` is true.

### Layer 2: `0.05 m` (`5 cm`) Fine Geometry (`PropBox`)
Use `PropBox` (`AABB box`, `BlockType material`, `bool emissive`, `bool stretchUV`, `bool collidable`) for:
- `0.50 m` load-bearing building walls (for realistic multi-room interiors without `1.0 m` voxel bulk), thin interior partitions (`0.10 m – 0.30 m`), pillars, window frames, counters, shelves, and furniture.
- Wall decals / signs (`WallClock`, `PortraitLenin`, `CafeMenuBoard`) with `stretchUV = true` so the texture fits the quad instead of tiling.
- Translucent glass panes (`BlockType::Glass`).
- Snap all `PropBox` coordinates and dimensions to `0.05 m` increments (`round(v * 20.0f) / 20.0f`).
- **Z-fighting prevention:** Offset coplanar decals/trim by `0.01 m – 0.02 m` from voxel faces, or inset thin partitions cleanly between floor and ceiling without overlapping solid voxel faces.

---

## 3. Doors, Openings & Vertical Connectors

- **Structural Voxel Openings:** Carve `BlockType::Air` in the `1.0 m` voxel wall (`width >= 1`, `height >= 2` voxels for standing, `>= 1` or `1.2 m` clear for crouch ducts).
- **Thin `PropBox` / `TileWallBoxDef` Openings:** Split wall segments into left/right pillars + lintel above the opening (`y` from `opening_height` to `ceiling_y`), plus sill below windows (`y` from `0` to `sill_height`). Never place a `collidable = true` `PropBox` across a doorway.
- **Vertical Connectors:**
  - **Stairs:** Target `30°–40°` (`<= 45°` max) with `PropBox` steps (e.g. `0.25 m` rise × `0.35 m` tread = `35.5°`, `>= 1.0 m` width, 2-flight switchback with mid-landing for `3.0 m` rise) or `0.50 m` `halfSlab` steps (`>= 1.0 m` run per `0.50 m` rise, `step_rise <= 0.50 m <= STEP_HEIGHT 0.52 m`).
  - **Ladders / Hatches:** Vertical shafts (`>= 1×1 m` or `2×2 m`) with `Ladder` / `Hatch` entity placement (`TilePropKind::Ladder`, `TilePropKind::Hatch`).

---

## 4. Mapping to `TileSetConfig` (`src/world/gen/TileSetConfig.hpp`)

When the blueprint targets a modular tile (`target_mode = "modular_tile"`):
1. **`TileTypeDef`**:
   - `width`, `depth` (integers in meters), `baseFloorY`, `baseCeilingY`, `carverId`.
2. **`TilePort`**:
   - `side` (`PortSide::North/East/South/West/Up/Down`), `offsetAlong`, `offsetDepth` (for `Up`/`Down`), `localY`, `width`, `height`, `portTag`, `required`.
3. **`TileWallBoxDef` (`customBoxes`)**:
   - `kind` (`Wall`, `Window`, `Pillar`, `FloorSlab`, `Cutout`), `shape` (`Box`, `Arch`, `LShape`, `Sloped`), `pos`, `size` (tile-local meters, `0.05 m` snap), `block`, `collidable`, `emissive`.
4. **`TileCellOverride` (`customCells`)**:
   - Local `(x, z)` voxel overrides (`BlockType::Air` to carve, solid `BlockType` to fill, `fullHeight` true/false).
5. **`TilePropSpawnDef` (`props`)**:
   - `kind` (`Crate`, `Cabinet`, `RareCabinet`, `ShelvingRack`, `Locker`, `RoomDoor`, `Hatch`, `Ladder`, `RatBurrow`, `MossPatch`, `Lamp`), `useExactPos = true`, `exactPos`, `yawDeg`, `scale`, `lootTableId`.
6. **Validation**: Always run `validateTileSetConfig(cfg)` in tests.

---

## 5. Orientation, Container & Multi-Floor Stair Rules (Mandatory C++ Checks)

- **Exact 1:1 JSON-to-C++ Transfer:** Never transcribe `prop_boxes` manually from truncated output or infer missing partitions from furniture positions. Generate or cross-verify every wall/partition coordinate directly from the full `blueprint.json`.
- **Orientation-Exact Doors (`RoomDoorPlacement` / `HingeDoor`):** `HingeDoor` extends from `hingePos` along `(+cos(closedYaw), -sin(closedYaw))` by `width`. **Never** hardcode `yawSide`/`yawFwd` from `yaw_deg` or place `hingePos` at a doorway center. Transform both blueprint jamb endpoints (`pA` hinge, `pB` latch) into world space and compute `closedYaw = std::atan2(-(pB.z - pA.z), pB.x - pA.x)` and `width = distance(pA, pB)`, with `height` matching the lintel (`2.15 m`).
- **Hollow, Oriented Lockers & Double Cabinets (`LockerPlacement` / `DoubleCabinetPlacement`):** Never emit a solid `PropBox` over `interiorBox` or put `hingePos` at the container center. Build a hollow 5-panel shell (`back`, `left`, `right`, `top`, `bottom`, thickness `0.05 m`) flush against the backing wall in local blueprint coordinates, and compute `hingePos` + `closedYaw` (`atan2(-dz, dx)`) along the open front face (mirroring `UtilityProps.cpp`).
- **Multi-Floor Stairs, Headroom & Underside Lighting:**
  - Never extrude upper stair steps or mid-landings solid down to `y = 0.00` on stackable floors: `Player::update` probes `y + STEP_HEIGHT + PLAYER_HEIGHT` (`2.27 m`). Use overlapping step thickness `>= rise + 0.15 m` (e.g. `yBot = max(0, yTop - 0.55)` for `0.35 m` rise) and `0.25–0.35 m` mid-landing slabs (`yBot = yTop - 0.35`).
  - Carve `floorY - 1` (and omit intermediate `floorY + 3` ceiling voxels) across the full stair + mid-landing shaft.
  - **3D Floor/Ceiling Slab Continuity (`FloorSlab` Infills):** Whenever a `1.0 m` voxel shaft cutout (`inStairShaft`, `inElevShaft`, `inHatchShaft`) exceeds `0.05 m`-snapped `PropBox` walls, emit `1.0 m`-thick (`y0 = -1.00, y1 = 0.00` relative to `floorY`) `FloorSlab` `PropBox`es on every upper floor (`f > startFloor`).
  - **Full `FLOOR_HEIGHT` Exterior Walls:** When `FLOOR_HEIGHT` (`4.0 m`) exceeds `ceiling_y` (`3.0 m`), extend exterior walls and window lintels to `y1 = FLOOR_HEIGHT` (`4.00 m`) so cutout shafts never leave a `1.0 m` slit to sky.
  - **Region-Boundary AABB Overlap (`128×128 m` Streaming):** Never early-out a section generator with a single point check (`inReg(centerX, centerZ)`). Test the section's full world AABB against `[rx0, rx1) × [rz0, rz1)`, and guard single-point entities (`ladders`) by `inReg(anchor)`.
  - **Parametric Arbitrary-Depth Buildings:** Decompose variable-depth corridor sections into `Tail` (courtyard end cap absorbing remainder depth `>= 6 m`) + `Bay × N` (repeating `12 m` dual-apartment module with `6.0 m` daylight wings) + `Head` (fixed `10 m` street stairwell/elevator core).
  - Emit `PointLight3D` on **every** active stairwell floor (plus mid-landing) so `PropBox` stair undersides (`ny = -1`) receive diffuse light from the floor below instead of rendering pitch-black.
