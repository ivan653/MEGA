---
name: game-editor-architecture
description: Architecture, UI/UX standards, and headless business-logic patterns for extending or refactoring MEGA's mega_editor (ImGui/SDL3/OpenGL 3.3).
metadata:
  version: "1.1"
  domain: mega-game-editor
  target-engine: mega-cpp20-sdl3-opengl-imgui
---

# MEGA Game Editor & Engine Tooling Architecture

Read focused reference guides on demand:
- **UI/UX, shortcuts, layout & `src/editor/core/` architecture:** [references/ui-ux-and-architecture.md](references/ui-ux-and-architecture.md)
- **Tile/FlowGraph/Animation editors & Asset Manager:** [references/domain-editors-and-assets.md](references/domain-editors-and-assets.md)
- **PIE runtime, Graphics/Physics/Mechanics debuggers & roadmap:** [references/runtime-debug-and-engine-roadmap.md](references/runtime-debug-and-engine-roadmap.md)

## 1. Non-Negotiable Architectural Invariants
1. **Headless core vs. UI:** Keep ImGui and `<epoxy/gl.h>` strictly in `src/editor/panels/`, `src/editor/viewports/`, `src/editor/render/`, and `src/render/`. All editor business logic (`CommandStack`, `SelectionModel`, `AssetDatabase`, `EditorEventBus`, `ViewportCamera`, `GizmoMath`, `TileValidator`, `RoomBrushTool`, `ZoneClipboard`) lives in `src/editor/core/` with **zero ImGui/GL includes** and is unit-tested in `mega_tests`.
2. **Command-driven mutations:** Every edit runs through `IEditorCommand` (`execute()` / `undo()` / `tryMerge()`). Always pass a non-zero `mergeKey` when `allowMerge = true`; capture `before` on `IsItemActivated()`, commit on `IsItemDeactivatedAfterEdit()`.
3. **Registry extensibility & modular files:** Register tools, panels, importers, and overlays via registries rather than `if/else` chains in `EditorApp`. Target ~300–700 lines per `.cpp`.
4. **Non-destructive authoring:** Track dirty flags (`*`), never silently overwrite user tileset JSONs during `EditorApp::init()`, and isolate PIE runs from authored state.

## 2. Key Editor Parity Rules
- `TileViewport` (`F1`): real carved `TilePort` openings in single-room preview (`carvePorts = false` in connected world generators).
- `Preview2DView` / `FlowGraph` (`F2–F3`): real C++ `TileCarverRegistry` presets, honor `suppressedCarverCenters`, spawn both `def.props` and `var.extraProps`, preserve `PinnedTilePlacement` & `rootTileId = "__none__"`.
- `PlacePalettePanel` / `AssetBrowser`: real 3D FBO thumbnails (`ThumbnailRenderer`), never hand-drawn 2D stand-ins.
- Keep menu/Command Palette hotkey labels synced with `EditorApp`.

## 3. Contract Before Coding (Non-Trivial UI / Tools)
Before implementing a new panel, tool, or editor subsystem, state a brief 4-line contract:
1. **Single source of truth:** Which engine/editor registry or renderer owns the data (e.g. `TileCarverRegistry`, `ThumbnailRenderer`, `AssetDatabase`).
2. **Reused modules:** Which existing `src/editor/core/` commands, validators, and events are reused.
3. **Forbidden stand-ins:** Explicitly reject fake 2D icons, hardcoded preset copies, or direct state mutations.
4. **Top 3 UX/engineering pitfalls** and the verification gate (`mega_tests` + visual inspection for rendering/UI changes).

## 4. Anti-Patterns (Never Do)
- **Fake 2D stand-in icons:** Never draw hand-coded ImGui rectangles/lines for 3D objects—always render real geometry via `ThumbnailRenderer` FBO.
- **Duplicate registries/presets:** Never copy-paste tile/prop/biome lists into UI panels; read from `TileCarverRegistry` / `AssetDatabase`.
- **Bypassing `CommandStack`:** Never mutate authored `TileSetConfig` / `BiomeFlowGraph` state directly from widgets without an undoable `IEditorCommand`.
- **Leaking ImGui/GL into core:** Never `#include <imgui.h>` or `<epoxy/gl.h>` in `src/editor/core/` (also enforced by `.agents/hooks.json`).
- **Silent data overwrite:** Never overwrite user tileset JSONs during init or PIE runs.

## 5. Verification Workflow
1. Implement state, commands, and validation in `src/editor/core/` first (headless).
2. Wire UI in `src/editor/panels/` / `src/editor/viewports/` via `EditorEventBus` and `CommandStack`.
3. Add deterministic CPU tests in `tests/WorldGenEditorTests.cpp` or `tests/EditorCoreTests.cpp` (undo/redo/merge, serialization, validation, PIE isolation).
4. Build & test: `cmake --build build -j2 && ctest --test-dir build --output-on-failure` (clean `-Wall -Wextra -Wpedantic`, 100% pass). For visual/viewport changes, capture and inspect a real rendered frame via `read_file` before claiming completion.
