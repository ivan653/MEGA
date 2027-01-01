---
name: game-editor-architecture
description: >-
  Architecture, UI/UX standards, and business-logic patterns for developing MEGA's
  game development environment (mega_editor) into a full-featured game engine editor.
  Covers modern engine UI/ergonomics, modular Tile/Biome/Procedural Animation editors,
  full-featured File & Asset Manager, Play-In-Editor (PIE) runtime execution &
  graphics/physics/mechanics debugging tools, and engine scalability. Use when
  designing, extending, or refactoring mega_editor UI panels, editor core logic,
  gizmos, asset browser, animation sandbox, or runtime debuggers.
metadata:
  version: "1.0"
  domain: mega-game-editor
  target-engine: mega-cpp20-sdl3-opengl-imgui
---

# MEGA Game Editor & Engine Tooling Architecture

Use this skill when building or refactoring UI, business logic, domain editors, asset management, or Play-In-Editor (PIE) debugging tools for **`mega_editor`** (C++20 / SDL3 / OpenGL 3.3 Core / Dear ImGui).

Read the focused reference guides on demand:
- **UI/UX, Ergonomics & Core Business Logic**: [ui-ux-and-architecture.md](references/ui-ux-and-architecture.md)
- **Tile, Biome, Procedural Animation & Asset Manager**: [domain-editors-and-assets.md](references/domain-editors-and-assets.md)
- **PIE Runtime, Graphics/Physics/Mechanics Debuggers & Engine Roadmap**: [runtime-debug-and-engine-roadmap.md](references/runtime-debug-and-engine-roadmap.md)

---

## 1. Non-Negotiable Architectural Invariants

1. **Strict Headless Business Logic vs. UI Separation (`AGENTS.md` Compliance)**
   - Keep `imgui_editor` and `<epoxy/gl.h>` strictly inside `src/editor/ui/*` and `src/render/*`.
   - Place all **editor business logic** (Undo/Redo `CommandStack`, `SelectionModel`, `AssetDatabase`, `EditorEventBus`, `ViewportCamera` math, `GizmoMath`, `ProjectConfig`, `BiomePresetIO`, `AnimSandboxState`, `DebugMetricsBuffer`) in **`src/editor/core/`** with **zero ImGui and zero OpenGL includes**.
   - Link `src/editor/core/*.cpp` into `mega_sim` (or a headless `mega_editor_core` object library) so every editor business rule is deterministically unit-tested in **`mega_tests`** (`tests/WorldGenEditorTests.cpp` / `tests/EditorCoreTests.cpp`).
2. **Command-Driven Mutation (No Silent Direct Edits)**
   - Every user edit (transform, property change, box/prop creation, biome tweak, file rename/move) must execute through an `IEditorCommand` (`execute()` / `undo()` / `tryMerge()`).
   - Continuous drags and ImGui sliders capture a `before` snapshot on activation (`ImGui::IsItemActivated()`) and commit a single merged command on deactivation (`ImGui::IsItemDeactivatedAfterEdit()`).
3. **Modular File Sizing & Extensibility**
   - Target ~300–700 lines per `.cpp` file (`AGENTS.md`). Split large views (e.g., `TileEditorView.cpp`) into cohesive units: viewport rendering, gizmo interaction, palette, and inspector.
   - Register every tool, panel, asset importer, and debug overlay through lightweight registries (`EditorModuleRegistry`, `PanelRegistry`, `DebugOverlayRegistry`) rather than hardcoded `if/else` chains in `EditorApp`.
4. **Non-Destructive Authoring & Dirty Tracking**
   - Track per-document dirty flags (`*` in tab/title bar), prompt before closing unsaved documents, and never mutate authored editor state during Play-In-Editor (PIE) runs unless explicitly committed.

---

## 2. Modern Engine UI/UX & Ergonomics Standards

Follow Unreal / Blender / Godot desktop ergonomics (full spec in [ui-ux-and-architecture.md](references/ui-ux-and-architecture.md)):
- **Workspace Layout**: Top Menu Bar + Global Transport Toolbar (Mode Switcher, PIE Play/Pause/Step/Stop, Snap/Gizmo toggles) + Left Outliner/Hierarchy + Central 3D/2D Viewport(s) + Right Context-Sensitive Inspector + Bottom Tabbed Drawer (Content Browser, Console, Profiler, Validation). Support saved workspace presets (e.g., *Level/Tile*, *Biome*, *Animation*, *Debug*).
- **Standardized Shortcuts**: `Ctrl+Z` / `Ctrl+Shift+Z` (Undo/Redo), `Ctrl+S` (Save), `Ctrl+P` (Quick Open / Command Palette), `Q/W/E/R` (Select / Translate / Rotate / Scale), `G` (Grid Snap cycle `5cm / 25cm / 1m / Free`), `F` (Frame Selection), `Ctrl+D` (Duplicate), `Del` (Delete), `F5 / F6 / F10 / F8 / Shift+F5` (Play / Pause / Step / Eject / Stop), `RMB + WASD` (Flycam), `Alt + LMB` (Orbit), `MMB` (Pan).
- **Immediate Visual Feedback**: Hover highlights, 3D RGB axis gizmos with active-axis lock, status bar with cursor world coords / snap step / FPS / memory, non-blocking toast notifications for save/export/hot-reload events, and inline validation badges (errors/warnings clickable to focus the offending object).
- **Inspector UX**: Group properties into collapsible sections, provide right-click *Reset to Default*, drag-value scrubbers with `Shift` (fine) / `Ctrl` (snap) modifiers, unit suffixes (`m`, `deg`, `s`), and consistent multi-object editing (`—` mixed state).

---

## 3. Core Subsystems to Implement & Maintain

### A. Domain Editors ([domain-editors-and-assets.md](references/domain-editors-and-assets.md))
1. **Tile Editor (`1. Rooms / F1`)**: 3D textured `WorldMesher` viewport with cell-centered `1.0 m` snap (`floor(v) + 0.5f`) and `0.05 m / 0.25 m / Free` modes, 3D Translate/Rotate/Scale gizmos, multi-select with double halo & `SELECTED` badge, `RoomBrushTool` (`N` — Escapists 2 / RimWorld drag-built rooms with height, materials & doorway), `ZoneClipboard` (`Ctrl+C/V` with live 3D ghost silhouette & `R` rotate), `TileWallBoxDef` (`Box/Arch/LShape/Sloped`), **real carved `TilePort` openings** in single-room preview (with `carvePorts = false` in connected world generators so unconnected ports never open into void), Blueprint JSON import/export, and deterministic C++ codegen.
2. **Flow Graph & Biome Editor (`2. Flow Graph / F2`, `3. 2D Map / F3`, `4. 3D World / F4`)**:
   - Unified hierarchical `BiomeFlowGraph` (`Main Tunnel Spine` → `SpineBranchRule` → `ClusterDef` supporting `StrictSequence` with pre-validated straight chains & explicit `minCount`/`maxCount`, `SemiStructured`, `OrganicChaotic`, and `PrefabCluster`), plus optional `rootTileId = "__none__"` to start directly in the spine tunnel.
   - Real in-game C++ room carvers (`UtilityTileSet.cpp`, `DowntownTileSet.cpp`) registered in `TileCarverRegistry` so tiles show authentic furniture, pipes, and fixtures instead of empty `box_room` stubs.
   - `Preview2DView` with `Room Brush (B)`, `Stamp Tile (T)`, `Select/Zone (Q)` marquee copy/paste ghosts, and `PinnedTilePlacement` persistence.
   - `Preview3DView` with real-time GLSL **`Cutaway Roofs` (`Cut Y`)** diorama slicing so interiors are immediately visible from above.
   - Never silently overwrite existing user tileset JSON files during `EditorApp::init()`.
3. **Procedural Animation Editor**: Dedicated 3D testbed for MEGA's procedural rigs (`PlayerAnimation`, `RatKinematics`, `SaberStagKinematics`, `RobotAI`) with live IK/gait/LBS parameter sliders, virtual slope & obstacle props, draggable IK targets, skeleton/pole-vector/CoM overlays, and real-time `MeshValidator` diagnostics.

### B. Full-Featured File & Asset Manager ([domain-editors-and-assets.md](references/domain-editors-and-assets.md))
- Backed by a headless `AssetDatabase` (`src/editor/core/AssetDatabase.hpp`) indexing `assets/` (`.json`, `.obj`, `.mtl`, `.png`, `.cfg`, `.wav`, `.glsl`).
- **Real 3D FBO thumbnails (`ThumbnailRenderer`)**: Render all Place Palette primitives, props, and `.obj` models via offscreen FBO with actual `TextureAtlas` materials (never hand-drawn 2D icons).
- Split folder tree + breadcrumbed grid/list view, live search & type filters, drag-and-drop into viewports/inspectors, safe rename/move/duplicate/delete with reference checks, and filesystem hot-reload polling.
- **UI/Generator Parity Checklist**: Keep `CommandStack` undo + dirty flags wired on **every** panel control (always pass a non-zero `mergeKey` when `allowMerge = true`), keep hotkey labels in menus/Command Palette synced with `EditorApp`, spawn both `def.props` and `var.extraProps`, and always honor `suppressedCarverCenters`.

### C. PIE Runtime & Debug Toolset ([runtime-debug-and-engine-roadmap.md](references/runtime-debug-and-engine-roadmap.md))
- **PIE Sandbox**: Run a real `GameWorld` (`FIXED_DT = 1/60`) inside the editor viewport from a cloned state snapshot, supporting Play, Pause, Single-Frame Step, Time-Scale, and Camera Eject.
- **Graphics Analysis**: Frame-time/FPS graphs, pass timings, draw-call/triangle/chunk counters, viewport visualization modes (Lit, Albedo, Wireframe, Normals, Lightmap/AO, Chunk Heatmap, Frustum-Freeze), and shader hot-reload.
- **Physics & Spatial Analysis**: Batched `DebugDraw3D` overlays for voxel colliders, `PropBox` AABBs, player capsule/step probes, raycasts, ragdoll nodes, and acoustic occlusion rays.
- **Mechanics, AI & Ecology Analysis**: Live entity picker & inspector, A* path/waypoint & LOS/hearing overlays, `Backpack3D` inspector, survival/minigame state controls, and an interactive Debug Console.

---

## 4. Implementation & Verification Workflow

When adding or modifying any editor feature:
1. **Design headless first**: Define state, commands, and validation in `src/editor/core/` (no ImGui/GL).
2. **Wire UI cleanly**: Implement the panel/viewport in `src/editor/ui/` using `EditorEventBus` and `CommandStack`.
3. **Keep `mega` & `mega_tests` clean**: Never leak ImGui or OpenGL headers into `src/core/`, `src/world/`, `src/game/`, `src/audio/`, or `src/editor/core/`.
4. **Write deterministic CPU tests**: Add unit tests in `tests/WorldGenEditorTests.cpp` (or `tests/EditorCoreTests.cpp`) covering commands (execute/undo/redo/merge), asset indexing/validation, PIE snapshot isolation, and serializer round-trips.
5. **Verify build & test suite**:
   ```bash
   cmake --build build -j2 && ctest --test-dir build --output-on-failure
   ```
   Verify both `mega_editor` and `mega_tests` compile cleanly with `-Wall -Wextra -Wpedantic` and 100% `ctest` pass.
