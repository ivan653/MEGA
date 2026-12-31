# Play-In-Editor (PIE) Runtime, Debugging Suite & Engine Evolution Roadmap

This reference specifies how **`mega_editor`** runs the live game simulation (`GameWorld`), exposes deep graphical/physical/mechanical analysis tools, and scales cleanly into a full game engine.

---

## 1. Play-In-Editor (PIE) Runtime Architecture

### State Isolation & Lifecycle
Never run PIE directly on the editor's authored documents:
1. **Launch (`F5`)**:
   - Serialize/clone the active `TileSetConfig`, `BiomePalette`, `GameSettings`, and animation presets into a fresh `PieSession` owning an isolated `GameWorld` + `WorldGrid` + `AudioEngine`.
   - Preserve authored editor state untouched.
2. **Fixed-Timestep Simulation (`FIXED_DT = 1/60`)**:
   - Drive `GameWorld::update(FIXED_DT)` inside `PieSession` using the exact same accumulator loop as `src/main.cpp`.
   - Support **Time-Scale** (`0.1×`, `0.25×`, `0.5×`, `1.0×`, `2.0×`, `4.0×`), **Pause (`F6`)**, and **Single-Tick Step (`F10`)** (advances exactly 1 `FIXED_DT` tick and refreshes all debug overlays/inspectors).
3. **Input & Camera Handoff**:
   - Clicking inside the active PIE viewport captures the mouse (`SDL_SetWindowRelativeMouseMode(window, true)`) for full FPS gameplay.
   - Pressing `Shift+F1` or `Esc` releases the cursor back to ImGui so the user can inspect entities, toggle debug overlays, or scrub sliders live.
   - **Eject / Possess (`F8`)**: Detaches the editor flycam from `Player` while `GameWorld` keeps running (or paused), allowing free inspection of AI, frustum culling, lighting, and physics from any angle.
4. **Stop (`Shift+F5`)**:
   - Tears down `PieSession`, releases mouse capture, and restores Edit mode cleanly. (Optional: *Commit Tweaks* button to copy runtime-tuned `GameSettings` / `BiomeFogConfig` / anim sliders back into editor documents via `CommandStack`.)

---

## 2. Multi-Domain Runtime Debugging & Analysis Suite

### A. Graphics Analysis Tools
- **Viewport Render Modes** (instant dropdown in PIE & 3D viewports):
  - `Lit (HDR + Bloom)` — full `Framebuffer` (`GL_RGBA16F`) + ACES pipeline.
  - `Unlit / Albedo` — raw `TextureAtlas` / material colors without lighting.
  - `Wireframe` / `Wireframe Overlay` — inspect voxel meshing & `.obj` topology.
  - `World Normals` — diagnose inverted faces or normal relief bugs.
  - `Baked Lightmap & Corner AO` — isolate `LightBaker` + vertex AO without textures.
  - `Chunk & Prop Heatmap` — color-code `16×16×16` chunks by triangle count / draw cost.
  - `Frustum Freeze` — lock `Frustum` culling to the player camera while flying freely with Eject camera to visually verify culled chunks/props/entities.
- **Render Profiler Panel (`ProfilerPanel`)**:
  - Rolling `300`-frame graph of total frame time (`ms`), FPS, and `1% low`.
  - Per-pass CPU & GL timer-query breakdown (`Simulation`, `WorldMesher`, `ChunkDraw`, `PropDraw`, `Models`, `Robots`, `HDR/Bloom`, `ImGui`).
  - Live counters: draw calls, instanced batches, triangles, active chunks, visible vs. frustum-culled chunks/props, FBO VRAM estimate.
- **Live Shader Hot-Reload**: Recompile shaders on file change or button click; route GLSL compile/link errors directly to `ConsolePanel` without crashing the editor.

### B. Physics & Spatial Analysis Tools
All spatial overlays render through a single batched **`DebugDraw3D`** utility (`src/editor/render/DebugDraw3D.hpp`) using depth-tested and optional X-ray (no-depth) line passes:
- **Collision Geometry**:
  - Voxel solid cells (chunk-local wireframes near camera), `PropBox` collidable vs. non-collidable AABBs (color-coded), and `halfSlab` step surfaces.
  - Player cylinder/AABB (`PLAYER_RADIUS = 0.30 m`, `PLAYER_HEIGHT = 1.75 m`, crouch `1.05 m`), `STEP_HEIGHT = 0.52 m` probe rays, and velocity/acceleration vectors.
- **Raycast & Interaction Diagnostics**:
  - Live Amanatides–Woo voxel + `PropBox` raycast trace showing traversed cells, hit point, hit normal, and hovered interactable (`HingeDoor`, `Locker`, `Moss`, `Item`).
- **Ragdoll & Hinge Physics**:
  - 5-node rat ragdoll spheres + distance constraints; door hinge axis, swing arc (`closedYaw` → `maxAngle`), and angular velocity gauge.
- **Acoustics & Light Probes**:
  - Visualized 3D audio occlusion rays from active sound emitters to listener (green = clear, red = wall/door occluded, showing attenuation dB).
  - `PointLight3D` positions, radii, and light-bleed boundary checks.

### C. Mechanics, AI & Ecology Analysis Tools
- **Live Entity Outliner & Inspector**:
  - Pick any entity in the PIE viewport (with Eject camera or paused cursor) or from the live Entity Outliner (Player, Robots, Horned Rats, Saber Stags, Doors, Containers, World Items).
  - Inspect & live-edit position, health/stamina/oxygen/hunger/thirst, AI state (`Patrol`, `Investigate`, `Chase`, `Flee`, `Burrow`), and inventory.
- **AI & Navigation Overlays**:
  - Centerline-weighted A* paths (Robots) and sub-cell A* paths + whisker probes (Rats).
  - Vision/LOS cones (`detectionEyePosition()`), hearing radii, and burrow home-coordinate tethers.
- **Diegetic Mechanics Inspector**:
  - Live `Backpack3D` cell-occupancy visualizer (occupied cells, top-blocked flags, rear strap slot) and `LockpickMinigame` / `MossMinigame` state telemetry.
- **Interactive Debug Console (`ConsolePanel`)**:
  - Severity-filtered log stream (`Trace/Info/Warn/Error`), regex/substring search, collapse duplicates, and command input:
    - `tp <x> <y> <z>`, `noclip`, `god`, `timescale <f>`, `spawn <rat|robot|stag|item>`, `seed <u64>`, `biome <name>`, `reload_shaders`, `validate_models`, `dump_perf <path>`.

---

## 3. Evolution Roadmap: From Game Editor to Full Game Engine

Design every new editor subsystem so `mega_editor` naturally matures into **MEGA Engine** without rewrites:

```text
Layer 4: mega_editor        (Dear ImGui UI, Viewports, Gizmos, Asset Browser, PIE Host)
Layer 3: mega_editor_core   (Commands, Selection, AssetDB, EventBus, Reflection — NO GL/ImGui)
Layer 2: mega_render        (RHI-ready OpenGL 3.3 Core, WorldMesher, HDR, Models, DebugDraw3D)
Layer 1: mega_sim           (WorldGrid, Generators, Physics, AI, Ecology, Inventory, Audio — NO GL)
Layer 0: mega_core          (Math3D, Config, ObjLoader, MeshValidator, Serialization, VFS, Jobs)
```

### Key Scalability Extension Points
1. **Project Manifest (`.megaproj`)**: Decouple engine binaries from hardcoded `assets/` paths so the editor can open multiple game projects or mod workspaces.
2. **Component & Inspector Registry**: Register entity/component inspectors by type ID (`ComponentRegistry::registerType<T>`) to smoothly transition from fixed structs (`Robot`, `Rat`, `SaberStag`) to a modular Entity-Component architecture.
3. **Asset Importer Pipeline**: Abstract `IAssetImporter` (`.obj`, `.gltf`, `.png`, `.wav`, `.json`) with cached binary/meta sidecars (`.meta`) so new asset formats plug in without touching `AssetBrowserPanel`.
4. **Render Backend Abstraction (Future RHI)**: Keep `WorldMesher` and `DebugDraw3D` emitting backend-agnostic vertex/index buffers so `mega_render` can later support OpenGL 4.6 / Vulkan / WebGPU without changing `mega_sim` or `mega_editor_core`.
5. **Scripting / Data-Driven Rules Hook**: Keep generator rules, biome tables, loot tables, and animation profiles JSON-serializable via `PropertySchema` so visual node graphs or scripting (Lua/AngelScript/C++ hot-reload plugins) can plug directly into the same property layer.
