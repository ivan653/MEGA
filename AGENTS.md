# AGENTS.md — MEGA (C++20 / SDL3 / OpenGL 3.3 Core)

## 1. Core Design & Systemic Pillars
- **Setting & Genre:** Immersive survival inside a vast, procedurally generated megastructure.
- **Diegetic & Physicalized Gameplay:** Minimize abstract UI/mechanics; favor physical interactions, spatial inventory (`1 cell = 5 cm`), and tactile world feedback, using abstractions only where strict realism causes player frustration.
- **Systemic Emergence:** Couple physics, acoustics, lighting, AI ecology, and biome hazards so systems interact predictably to create emergent gameplay.
- **Multi-Biome Architecture:** Scale cleanly to ~12 distinct, atmospheric biomes with unique structural topologies while preserving strict floor, light, and audio isolation contracts.

## 2. Build, Testing & Environment Rules
- **Target platform:** Linux (`build/`). Do not compile Windows targets (`build-win`) unless explicitly requested.
- **Build & test command:**
  ```bash
  cmake --build build -j2 && ctest --test-dir build --output-on-failure
  ```
- **CPU / OpenGL separation:** `mega_tests` (`tests/CoreTests.cpp`) links **only** with `GTest::gtest_main` and `SDL3::SDL3` (no `OpenGL::GL` or `epoxy`).
- **Header isolation:** Never `#include <epoxy/gl.h>` in `src/core/*`, `src/world/*`, `src/game/*`, or `src/audio/*`. All OpenGL code must remain isolated in `src/render/*`.
- **User config protection (`build/mega.cfg`):** Tests for `saveUserPreferences` or `loadOrCreate` must use **temporary paths in `/tmp/` only** and never overwrite `build/mega.cfg`.
- **Test coverage:** Every new mechanic, physics rule, generator feature, or optimization must have a deterministic test in `tests/CoreTests.cpp`, with 100% `ctest` pass after the final edit.

## 3. Project Structure
- `src/core/Config.hpp`: Physics/camera constants, `GameSettings`, `loadOrCreate`, and `saveUserPreferences` (preserves comments and custom keys).
- `src/core/Math3D.hpp`: `Vec2`, `Vec3`, column-major `Mat4`, `AABB`, and 6-plane Gribb–Hartmann `Frustum` (`intersectsSphere`, `intersectsAABB`).
- `src/core/ObjLoader.hpp/.cpp`: CPU Wavefront `.obj` + `.mtl` loader (`resolveAssetPath`, flat faces, material colors/specularity).
- `src/core/LootTable.hpp`, `src/core/Rng.hpp`: Configurable loot tables (`loot_tables.cfg`) and deterministic PRNG.
- `src/world/WorldGrid.hpp/.cpp`: `16×16×16` chunks (`y ∈ [-16, 15]`), static `PropBox` props, and colliders.
- `src/world/Biome.hpp`: Biome types and palettes (`UtilityComplex`, `CorrosionSewers`).
- `src/world/gen/MegaGenerator.hpp/.cpp`: Infinite `128×128 m` region streaming, tunnels, rooms, ring loops, hatch rooms, sewers, rat burrows, and moss patches.
- `src/game/Player.hpp/.cpp`: Movement, gravity, crouch, lean, ladders, and `detectionEyePosition()`.
- `src/game/GameWorld.hpp/.cpp`: Main simulation (`FIXED_DT = 1/60`), robot/rat AI, door/cabinet/hatch physics, crafting, inventory, minigames, and render culling.
- `src/game/Inventory3D.hpp/.cpp`: `Backpack3D`, 90° rotations, top-blocking, and columnar packing.
- `src/game/LockpickMinigame.hpp/.cpp`, `src/game/MossMinigame.hpp/.cpp`: Diegetic lockpicking, wall scraping, and butchering minigames.
- `src/render/WorldMesher.hpp/.cpp`: Chunk meshing, per-chunk `propMeshes_` bucketing, `Front-to-Back` Early-Z sorting, and `Frustum` culling.
- `src/render/Framebuffer.hpp/.cpp`: `GL_RGBA16F` HDR FBO, quarter-res (`320×180`) 2-pass bloom, and ACES tonemapping.
- `src/render/ModelRenderer.hpp/.cpp`: Hardware-instanced `.obj` rendering (`glDrawElementsInstanced`).
- `src/render/RobotRenderer.hpp/.cpp`: Procedural skeletal robots (2-bone IK), doors, 3D items, and moss patches.
- `src/render/BillboardRenderer.hpp/.cpp`, `HudRenderer.hpp/.cpp`, `TextureAtlas.hpp/.cpp`, `Shader.hpp/.cpp`: Particles, dirty-row double-buffered HUD, 17-layer `32×32` atlas, and cached uniform locations (`Shader::loc`).
- `src/audio/AudioEngine.hpp/.cpp`: 3D spatial audio with wall/door occlusion and conditional echo.
- `assets/models/`: External `.obj` + `.mtl` models (e.g. `horned_rat.obj`).

## 4. Engineering Principles
1. **Preserve visual & lighting integrity:** Keep exact geometry, corner AO, per-pixel normal relief, and full 16-bit `GL_RGBA16F` HDR precision during meshing or shader optimizations.
2. **Prefer procedural animation:** Drive character limbs, creatures, doors, and held items procedurally from physics/IK/simulation state (e.g., 2-bone IK, hinge inertia, articulated consumables) rather than static keyframe clips.
3. **Avoid raw vector indices across streaming:** Bind entities (e.g. `homeBurrowPos`) by world coordinates rather than raw vector indices that shift during region unloading.
4. **Configurability:** Expose new balance and generation parameters in `GameSettings` (`Config.hpp`) and wire them to `saveUserPreferences` / `ESC` menu without breaking existing configs.
