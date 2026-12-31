# Domain Editors (Tiles, Biomes, Procedural Animations) & File/Asset Manager

This reference specifies the data contracts, workflows, and UI/logic architecture for MEGA's core authoring tools and asset management subsystem.

---

## 1. Full-Featured Tile Editor

Builds on MEGA's existing `TileSetConfig`, `TileTypeDef`, `TileWallBoxDef`, `TilePropSpawnDef`, `TilePort`, and `TileEditorView`:

### Authoring Capabilities
- **Hybrid Grid Precision**: Enforce MEGA's `1.0 m` voxel grid (`Cell`) + `0.05 m` (`5 cm`) `PropBox` snap (`Snap5cm`, `Snap25cm`, `Snap1m`, `Free`).
- **3D Interactive Gizmos (`GizmoMath` + `DebugDraw3D`)**:
  - **Translate (`W`)**: X/Y/Z axis arrows + XY/XZ/YZ planar handles with live delta readout (`+0.35 m`).
  - **Rotate (`E`)**: Yaw/Pitch/Roll rings with `15°`/`45°`/`90°` angle snapping (respecting `HingeDoor` and `TilePropSpawnDef` yaw conventions).
  - **Scale / Resize (`R`)**: Face-pull handles on `TileWallBoxDef` AABBs so walls/windows/slabs resize cleanly along one face without shifting the opposite anchor.
- **Multi-Object Operations**: Box-marquee selection, `Ctrl+Click` multi-select, align/distribute tools, mirror/flip (`X`/`Z`), and atomic group Undo/Redo.
- **Live Architectural Validation**: Embed real-time checks matching `game-architecture-blueprint` (L0–L4):
  - `0.05 m` snap verification, `>= 0.80 m` clear corridor width, `>= 2.0 m` doorway headroom, stair rise `<= 0.50 m` (`STEP_HEIGHT = 0.52 m`) & slope `<= 45°`, unblocked `TilePort`s, and room lighting coverage.
  - Render failing boxes/ports in pulsing red/amber in 3D and list clickable diagnostics in the bottom panel.
- **Import / Export Pipeline**:
  - Lossless JSON save/load (`TileSetConfig`).
  - Import from `blueprint.json` (`game-architecture-blueprint` schema).
  - Deterministic C++ generator export (`exported_tileset.cpp`).

---

## 2. Full-Featured Biome Editor

Elevates `Biome.hpp` (`BiomePalette`, `BiomeFogConfig`), `TileSetConfig`, and `LootTable` from hardcoded C++ structs into a live data-driven authoring tool:

### Authoring Capabilities
- **Palette & Atmosphere Inspector**:
  - Visual block-swatch pickers (rendered directly from `TextureAtlas` layers!) for `wallBlock`, `floorBlock`, `ceilingBlock`, `trimBlock`, `bridgeBlock`.
  - Color pickers for `ambientR/G/B` and `lampR/G/B` with real-time `LightBaker` re-bake in the 3D viewport.
  - `BiomeFogConfig` curve/slider editor (`fogStart`, `fogEnd`, `fogDensity`) with live distance preview.
- **Topology & Generation Rules**:
  - Tile pool weights, min/max room counts, `TilePort` adjacency/compatibility matrix, vertical connector frequency (ladders, hatches, stairs), and region streaming parameters (`128×128 m` regions).
  - Biome transition / border rules (portal tags, corridor connectors between biomes such as `UtilityComplex` ↔ `CorrosionSewers` ↔ `Downtown`).
- **Loot & Ecology Distribution**:
  - Per-biome `LootTable` weight editor (rarity bars, expected items per room) and creature spawn density (Hornet Rat burrows, Robots, Saber Stags).
- **Live Multi-Region Preview (2D + 3D Split)**:
  - Instant seed scrubbing (`<` / `>` / Randomize / Bookmark Seed), generation time breakdown (`Carve`, `Props`, `LightBake`, `Mesh`), 2D minimap with port-connectivity heatmap, and click-to-teleport in 3D preview.
- **Serialization**: Save/load biome definitions as JSON (`assets/biomes/<biome_id>.json`) with optional C++ preset export.

---

## 3. Full-Featured Procedural Animation Editor

Designed specifically for MEGA's procedural-first animation philosophy (`AGENTS.md`, `procedural-animation` skill) — **no static keyframe timeline bloat**; instead, a **live physics/IK/LBS rig workbench**:

### Supported Rigs
- `PlayerAnimation` (13-bone 2-bone IK + held items / articulated consumables)
- `RatKinematics` (11-bone LBS + 4-paw IK + whisker/spine flex + 5-node ragdoll)
- `SaberStagKinematics` (quadruped 4-limb soft-knee IK + slope adaptation)
- `RobotAI` / `RobotRenderer` (bipedal 2-foot procedural stepping + hand IK)
- Extensible via `IProceduralRigAdapter` for any future creature `.obj` + `.mtl`.

### Workbench Features
1. **Interactive 3D Testbed Viewport**:
   - Virtual locomotion treadmill / free-roam arena with toggleable **test props**: adjustable ramp (`0°–45°` slope to test `quadBlend`), step blocks (`0.10–0.60 m`), vertical grab pillars (`closestSurfacePointOnProp`), and obstacle AABBs.
   - Direct locomotion driver: speed slider, turn-rate / strafe vector pad, crouch/alert/hurt/ragdoll impulse triggers, and playback speed (`0.05×` slow-mo to inspect foot-strike and knee bending).
   - **Draggable 3D IK Targets**: Click and drag any foot/hand/head IK target or pole vector in 3D to test extreme poses and soft-knee `tanh` compression.
2. **Procedural Parameter Inspector**:
   - Grouped live sliders bound to rig config structs: stride length, step height, velocity lookahead (`speed * 0.40`), `tetherBrake`, soft-knee threshold (`0.87`), pelvis `reachDrop`, pole-vector splay, spine stiffness, and aperiodic micro-state frequencies.
   - Real-time **Gait Phase & Foot-Lock Graph** (ImGui plot showing Left/Right/Front/Rear stance vs. swing duty cycles, foot slip velocity — target `0.00 m/s` during stance — and pelvis height).
3. **Diagnostic Overlays & `MeshValidator` Integration**:
   - Toggleable 3D overlays: Bone hierarchy & local XYZ axes, IK target spheres & pole-vector lines, CoM projection onto support polygon, collider clearance envelopes, and vertex skin-weight heatmap.
   - Live **`MeshValidator`** readout (`src/core/MeshValidator.hpp`): watertightness, inter-island gaps, max bone stretch ratio, and joint dislocation warnings updated as you pose or walk the rig.
4. **Preset I/O**: Save/load animation parameter profiles as JSON (`assets/anim_presets/<creature>_<profile>.json`) and hot-apply them to PIE.

---

## 4. Full-Featured File & Asset Manager

### Headless `AssetDatabase` (`src/editor/core/AssetDatabase.hpp`)
- Recursively indexes project root (`assets/`, `docs/blueprints/`, `configs/`) into an in-memory tree of `AssetEntry`:
  - `AssetId` (stable hash of relative path), `path`, `type` (`TilesetJson`, `BiomeJson`, `BlueprintJson`, `AnimPresetJson`, `ModelObj`, `MaterialMtl`, `TexturePng`, `ShaderGlsl`, `AudioWav`, `ConfigCfg`, `Folder`), `fileSize`, `lastWriteTime`, `dependencies`, `validationStatus`.
- **Incremental File Watcher**: Polls `std::filesystem::last_write_time` on a throttled interval (e.g., every `0.5 s` or on window focus regain) and emits `AssetModifiedEvent` for zero-friction hot-reload (shaders, JSON tilesets, `.obj` meshes, `.cfg` loot tables).
- **Safe File Operations** (routed through `AssetDatabase` with Undo/Confirmation where appropriate):
  - Create Folder, Create Asset from Template (New Tileset, New Biome, New Blueprint, New Anim Preset).
  - Rename, Move (drag-and-drop), Duplicate, Delete (with reference check showing which tilesets/biomes reference the asset).
  - Copy Relative Path, Reveal in System File Manager (`xdg-open`), Open in External Editor.

### Content Browser UI (`AssetBrowserPanel`)
- **Two-Pane Layout**: Left collapsible folder tree + Favorites/Bookmarks (`Tilesets`, `Biomes`, `Models`, `Blueprints`); Right breadcrumbed content view.
- **View Modes & Filtering**: Grid view (adjustable thumbnail size `48–128 px`) and Details list view (Name, Type, Size, Modified); instant fuzzy search bar + type-filter chips (`All`, `JSON`, `OBJ`, `PNG`, `CFG`).
- **Thumbnails (`ThumbnailCache`)**: Lazy-rendered offscreen FBO previews for `.obj` models and `TileTypeDef` assets, plus direct texture previews for `.png` and clean vector badges for `.json`/`.cfg`.
- **Drag-and-Drop Integration**:
  - Drag `.obj` / prop / tile asset from Content Browser → drop onto **3D Viewport** to spawn at raycasted grid-snapped position.
  - Drag texture / biome / loot table → drop onto **Inspector** property slot.
  - Drag file → drop onto folder in left tree to move.
