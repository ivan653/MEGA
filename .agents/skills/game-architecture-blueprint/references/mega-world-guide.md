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
