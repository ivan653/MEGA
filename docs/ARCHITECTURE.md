# MEGA Architecture & Module Map

Detailed module layout moved out of `AGENTS.md` to keep the always-on system prompt compact. Read this file when navigating unfamiliar subsystems.

- `src/core/Config.hpp`: Physics/camera constants, `GameSettings`, `loadOrCreate`, and `saveUserPreferences` (preserves comments and custom keys).
- `src/core/Math3D.hpp`: `Vec2`, `Vec3`, column-major `Mat4` (`fromColumns`, `inverseRigid`), `AABB`, `rayIntersectAABB`, `wrapAnglePi`, and 6-plane Gribb–Hartmann `Frustum` (`intersectsSphere`, `intersectsAABB`).
- `src/core/ObjLoader.hpp/.cpp`, `src/core/MeshValidator.hpp/.cpp`: CPU Wavefront `.obj` + `.mtl` loader and 3D topology/LBS/IK validator.
- `src/core/LootTable.hpp`, `src/core/Rng.hpp`: Configurable loot tables (`loot_tables.cfg`) and deterministic PRNG.
- `src/world/WorldGrid.hpp/.cpp`, `src/world/LightBaker.hpp/.cpp`: `16×16×16` chunks (`y ∈ [-16, 15]`), static `PropBox` props, colliders, and voxel light baking.
- `src/world/Biome.hpp`: Biome types and palettes (`UtilityComplex`, `CorrosionSewers`).
- `src/world/gen/MegaGenerator.hpp/.cpp`, `GeneratorInternal.hpp`: Infinite `128×128 m` region streaming coordinator (`generate`, `updateInfiniteStream`).
- `src/world/gen/UtilityComplexGen.cpp`, `UtilityMacroPlan.hpp/.cpp`, `UtilityRooms.cpp`, `UtilityProps.cpp`, `UtilityTileSet.cpp`: Utility Complex Variant B macro-plan (asymmetric industrial ring collector, off-center spokes, 8 checkpoints/КПП, 9 non-overlapping organic districts with strict room/corridor wall separation & 100% BFS reachability), cold-only `ReactorGlow` lighting, wall-sleeved continuous `PipeCircuit` steam/gas runs with Master Valves, and 12 real C++ `TileCarverRegistry` presets.
- `src/world/gen/BiomeFlowGraph.hpp/.cpp`, `ModularTileGenerator.hpp/.cpp`, `TileSetConfig.hpp/.cpp`: Hierarchical flow-graph generator (`Main Tunnel Spine` → `SpineBranchRule` → `ClusterDef` with `StrictSequence`, `SemiStructured`, `OrganicChaotic`, `PrefabCluster`), `PinnedTilePlacement`, `rootTileId = "__none__"`, and `applyTileOverrides(..., bool carvePorts)`.
- `src/world/gen/SewerBiomeGen.cpp`, `SewerProps.cpp`: Corrosion Sewers staggered portals, `6 m` ladder shafts, T-junctions, parallel door-separated tunnels, drainage channels, bridges, wastewater, and moss patches.
- `src/world/gen/DowntownGen.cpp`, `DowntownInternal.hpp`, `DowntownResidential.cpp`, `DowntownInteriors.cpp`, `DowntownProps.cpp`, `DowntownTileSet.cpp`: Downtown blocks/streets, `38×18 m` standard panel sections (`docs/blueprints/building_blueprint.json`), parametric `24×[16+12N] m` DBN deep corridor sections (`docs/blueprints/deep_building_blueprint.json`, spawned on `minSide >= 160 m` blocks with `~25%` chance), shops/cafes, and code-first tile presets.
- `src/game/Player.hpp/.cpp`: Movement, gravity, crouch, lean, ladders, and `detectionEyePosition()`.
- `src/game/RenderStates.hpp`: OpenGL-free CPU render state structs (`SpriteType`, `BillboardInstance`, `RobotRenderState`, `DoorRenderState`, `ItemRenderState`, `MossRenderState`, `ConsumableVisualState`, `GhostPreviewState`, `BackpackRenderState`).
- `src/game/GameWorld.hpp/.cpp`: Main simulation coordinator (`FIXED_DT = 1/60`), run/level lifecycle, survival drain, footsteps, weapons, projectiles, and particles.
- `src/game/PipeHazards.cpp`: Steam/gas pipe leaks, Master/Branch valve shutoff by `circuitId`, steam sound-masking & jet collision, gas coughing/suffocation, and acoustic stimulus events.
- `src/game/WorldStreaming.cpp`: Region entity synchronization/unloading, doors/cabinets/hatches/moss/rat spawning, and 3D volume-checked loot placement.
- `src/game/RobotAI.cpp`: Robot region spawning, centerline-weighted A*, cooperative passing negotiation, locker-door IK opening, and 2-foot procedural stepping.
- `src/game/RatEcology.cpp`, `RatKinematics.cpp`: Horned rat burrow respawns, stealth LOS/sound sensing, whisker/sub-cell A* navigation, 4-paw IK stepping, 11-bone LBS matrices, and 5-node ragdoll physics.
- `src/game/WorldInteraction.cpp`: Amanatides–Woo voxel/prop raycasting, Amnesia-style door physics/creaks, hover detection, lockpicking, moss scraping, and rat butchering.
- `src/game/BackpackAndCrafting.cpp`, `HeldItemsAndCombat.cpp`: Diegetic 3D backpack manipulation, world-grid snapping/dragging, surface crafting, realistic food/water consumption, melee combat, and weapon hotkeys.
- `src/game/PlayerAnimation.cpp`, `WorldRenderGather.cpp`: 13-bone procedural player 2-bone IK animation, 1st/3rd-person camera, voxel sight/slab visibility, and `Frustum`-culled render state gathering.
- `src/game/Inventory3D.hpp/.cpp`: `Backpack3D`, 90° rotations, top-blocking, rear strap slot, and columnar packing.
- `src/game/LockpickMinigame.hpp/.cpp`, `MossMinigame.hpp/.cpp`: Diegetic lockpicking, wall scraping, and butchering minigames.
- `src/render/WorldMesher.hpp/.cpp`: Chunk meshing, per-chunk `propMeshes_` bucketing, `Front-to-Back` Early-Z sorting, and `Frustum` culling.
- `src/render/Framebuffer.hpp/.cpp`: `GL_RGBA16F` HDR FBO, quarter-res (`320×180`) 2-pass bloom, and ACES tonemapping.
- `src/render/ModelRenderer.hpp/.cpp`: Hardware-instanced `.obj` rendering (`glDrawElementsInstanced`).
- `src/render/RobotRenderer.hpp/.cpp`: Procedural skeletal robots (2-bone IK), doors, 3D items, and moss patches.
- `src/render/BillboardRenderer.hpp/.cpp`, `HudRenderer.hpp/.cpp`, `TextureAtlas.hpp/.cpp`, `Shader.hpp/.cpp`: Particles, dirty-row double-buffered HUD, 17-layer `32×32` atlas, and cached uniform locations (`Shader::loc`).
- `src/audio/AudioEngine.hpp/.cpp`: 3D spatial audio with wall/door occlusion and conditional echo.
- `src/editor/core/`: Headless ImGui/GL-free editor business logic (`EditorCommand`, `SelectionModel`, `ViewportCamera`, `GizmoMath`, `AssetDatabase`, `TileValidator`, `RoomBrushTool`, `ZoneClipboard`).
- `src/editor/render/`: Editor offscreen GL helpers (`ViewportFbo`, `DebugDraw3D`, `ThumbnailRenderer` real 3D FBO thumbnails).
- `src/editor/panels/` & `src/editor/viewports/`: `OutlinerPanel`, `PlacePalettePanel` (40+ primitives with real 3D thumbnails), `InspectorPanel`, `FlowGraphPanel`, `AssetBrowserPanel`, `DiagnosticsPanel`, `ConsolePanel`, `CommandPalette`, `TileViewport` (Room Brush, Paste Ghost, cutaway & selection halo), `Preview2DView` (Room Brush, Stamp Tile, Marquee Zone copy/paste), and `Preview3DView` (`Cutaway Roofs` Y-slice shader).
- `tests/`: Modular CPU-only GoogleTest suites (`PhysicsAndWorldGenTests.cpp`, `InteractionAndMinigameTests.cpp`, `InventoryAndCraftingTests.cpp`, `RobotTests.cpp`, `RatEcologyTests.cpp`, `ModelAndAnimTests.cpp`, `DowntownTests.cpp`, `WorldGenEditorTests.cpp`, `EditorCoreTests.cpp`).
- `assets/models/`: External `.obj` + `.mtl` models (e.g. `horned_rat.obj`, `player_explorer.obj`, `saber_stag.obj`, `rat_stalker.obj` — quadrupedal T6 PS1-pixelated `UtilityComplex` stalker with Hybrid 4-layer `Shell*` + `FurCard` alpha-cutout layers, 16-bone flat-paw rig `MODEL_SKIN_BONES = 16` / `MAX_SKIN_BATCH = 12`, and 2-segment preview-parity limbs rebuilt via `tools/rebuild_rat_stalker_legs.py`).
