# AGENTS.md — MEGA (C++20 / SDL3 / OpenGL 3.3 Core)

## 1. Core Design & Systemic Pillars
- **Setting, Genre & Tone:** Immersive survival-horror (*Dead Space* × *The Long Dark* × *Rain World* philosophy) inside an infinite, procedurally generated megastructure/patchwork reality. Rich, complex main biomes (utility complexes, sewers, cities, suburbs, forests, snowy wastes, endless fields) contrasted with rare liminal *Backrooms*-style anomaly pockets.
- **Core Loop & Progression:** Knowledge-driven mastery (*Rain World*: start as prey and remain permanently vulnerable; survival comes from learning world rules and ecosystems) paired with a gradual combat/ammo arc — from melee & severe ammo scarcity to automatic weapons & substantial ammo logistics against denser, deadlier threats in deeper biomes.
- **Diegetic & Physicalized Gameplay:** Minimize abstract UI/mechanics; favor physical interactions, spatial inventory (`1 cell = 5 cm`), and tactile world feedback, using abstractions only where strict realism causes player frustration.
- **Imperfect Shelters & Deep Survival:** Seamless *The Long Dark*-style shelters protect from hazards and restore health/nutrition/sanity, but are never 100% absolute (breachable doors, acoustic/blood attraction, active barricading/alarms). Planned deep survival layers: localized injuries/bleeding/infection (*Project Zomboid*-style), macronutrient/hydration/immunity diet (*Green Hell*+), diegetic sanity (audio pareidolia, aim tremor), and biome temperature (deferred to later biomes; not active yet).
- **Systemic Emergence & Hybrid Bestiary:** Couple physics, acoustics, lighting, AI ecology, and biome hazards. Bestiary spans 3 tiers: mutated ecological fauna (food chains), mythological/folkloric cryptids in open biomes, and industrial bio-horror / psychological stalkers (*Dead Space* / *Amnesia* / *Monstrum*).
- **Multi-Biome Architecture & Starting Biome (`UtilityComplex`):** Scale cleanly to ~12 distinct biomes with strict floor, light, and audio isolation. `UtilityComplex` is the starting biome (starter room, **no robots**, **no temperature yet**): non-monotonous industrial layout (boiler/pump halls, rack warehouses, control rooms with viewing windows, break rooms, pipe junctions, varied corridor widths/heights), **steam/gas pipe hazards** (burns/fog/sound-masking steam; coughing/suffocation gas with shutoff valves), and fauna (**horned rats** + a **blind sound/scent-hunting predator**), leading outward into `Downtown` and `CorrosionSewers`.

## 2. Build, Testing & Environment Rules
- **Target platform:** Linux (`build/`). Do not compile Windows targets (`build-win`) unless explicitly requested.
- **Build & test command:**
  ```bash
  cmake --build build -j2 && ctest --test-dir build --output-on-failure
  ```
- **CPU / OpenGL separation:** `mega_tests` (`tests/*Tests.cpp`) links **only** with `GTest::gtest_main` and `SDL3::SDL3` (no `OpenGL::GL` or `epoxy`).
- **Header isolation:** Never `#include <epoxy/gl.h>` in `src/core/*`, `src/world/*`, `src/game/*`, or `src/audio/*`. All OpenGL code must remain isolated in `src/render/*`.
- **User config protection (`build/mega.cfg`):** Tests for `saveUserPreferences` or `loadOrCreate` must use **temporary paths in `/tmp/` only** and never overwrite `build/mega.cfg`.
- **Test coverage:** Every new mechanic, physics rule, generator feature, or optimization must have a deterministic test in the corresponding `tests/*Tests.cpp` suite, with 100% `ctest` pass after the final edit.

## 3. Project Structure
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
- `src/game/LockpickMinigame.hpp/.cpp`, `src/game/MossMinigame.hpp/.cpp`: Diegetic lockpicking, wall scraping, and butchering minigames.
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

## 4. Engineering Principles
1. **Preserve visual & lighting integrity:** Keep exact geometry, corner AO, per-pixel normal relief, and full 16-bit `GL_RGBA16F` HDR precision during meshing or shader optimizations.
2. **Prefer procedural animation:** Drive character limbs, creatures, doors, and held items procedurally from physics/IK/simulation state (e.g., 2-bone IK, hinge inertia, articulated consumables) rather than static keyframe clips.
3. **Avoid raw vector indices across streaming:** Bind entities (e.g. `homeBurrowPos`) by world coordinates rather than raw vector indices that shift during region unloading.
4. **Configurability:** Expose new balance and generation parameters in `GameSettings` (`Config.hpp`) and wire them to `saveUserPreferences` / `ESC` menu without breaking existing configs.
5. **Modular file sizing (token & compile efficiency):** Keep source and test files focused and compact (target ~300–700 lines per file; split into cohesive subsystem modules before exceeding ~900–1,000 lines) to minimize context-window token usage when reading files, speed up incremental builds, and simplify navigation.

## 5. Agent Workflow & Communication Rules
1. **Strict scope adherence:** Do not perform unrequested actions or self-initiative outside what was explicitly asked in the user's prompt (e.g., do not re-run model validation on existing models unless requested or directly modifying those models/animations).
2. **Clarify ambiguities first:** Whenever there are inaccuracies, ambiguities, or missing details in the user's prompt, ask the user for clarification before making assumptions or proceeding.
3. **3D model & animation validation (`MeshValidator` / `tools/validate_obj.py` / real-sim GL check):** When creating or modifying `.obj` creature/character assets or procedural IK animations, use `tools/validate_obj.py` and `MeshValidator` (`src/core/MeshValidator.hpp`, `--validate-models`) AND follow the mandatory real-simulation verification gate in `.agents/skills/procedural-animation/SKILL.md` (Section 8: live `GameWorld::update*` telemetry with `spd > 0`, OpenGL 3.3 offscreen video + 12-frame contact sheet on a visible floor grid, and frame-by-frame inspection via `read_file` before claiming completion).
4. **Propose skill updates on approved complex results:** Whenever a complex, iterative workflow in any domain (texturing, 3D modeling, procedural animation, world generation, loot, items, audio, etc.) reaches a result that satisfies the user, proactively propose updating the relevant skill (e.g. `.agents/skills/create-creature/SKILL.md` or a dedicated domain skill) so the agreed artistic direction, technical constraints, and pipeline are preserved for future sessions.
5. **Sync command (`-s` / `-sync`):** Whenever the user's message includes the `-s` or `-sync` flag, synchronize relevant skills (`.agents/skills/*/SKILL.md`) and instructions (`AGENTS.md`), incorporating all experience, decisions, conventions, and guidelines gained in the current chat.
6. **Objectivity & honesty:** Never distort, tailor, or soften facts to favor the user. Evaluate prompt content objectively, without unwarranted optimism or flattery.
