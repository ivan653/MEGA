# UI/UX Standards, Ergonomics & Headless Editor Business Logic

This reference defines the architectural separation, UX ergonomics, and core C++20 patterns required for **`mega_editor`** to match modern game engine standards (Unreal Engine, Godot, Blender) while respecting MEGA's strict CPU/OpenGL isolation.

---

## 1. Directory & Module Architecture

Split `src/editor/` cleanly into **headless business logic** (`core/`) and **rendering/UI** (`ui/`, `viewports/`, `panels/`):

```text
src/editor/
├── core/                        # NO ImGui, NO OpenGL (<epoxy/gl.h>) — unit-tested in mega_tests!
│   ├── EditorCommand.hpp/.cpp   # IEditorCommand, CommandStack (undo/redo/merge/dirty tracking)
│   ├── SelectionModel.hpp/.cpp  # Multi-select, typed ObjectRef, primary/secondary selection
│   ├── EditorEventBus.hpp       # Lightweight typed pub/sub between modules & panels
│   ├── EditorModule.hpp         # IEditorModule, IEditorPanel, EditorContext
│   ├── PropertySchema.hpp       # Lightweight reflection for auto-inspector & JSON serialization
│   ├── AssetDatabase.hpp/.cpp   # Project file scanner, AssetMeta, dependency graph, hot-reload
│   ├── ViewportCamera.hpp/.cpp  # Flycam, Orbit, Pan, Frame-AABB, Raycast screen-to-world
│   ├── GizmoMath.hpp/.cpp       # Translate/Rotate/Scale plane/axis projection & snapping math
│   ├── ProjectManifest.hpp/.cpp # .megaproj workspace config, recent projects, layout state
│   └── DebugMetrics.hpp         # Ring-buffered frame/pass timings, draw/entity/physics counters
├── render/                      # OpenGL 3.3 Core editor-only helpers
│   ├── DebugDraw3D.hpp/.cpp     # Batched 3D lines, AABBs, spheres, frustums, cones, grid, gizmos
│   ├── ViewportFbo.hpp/.cpp     # Reusable MSAA/color+depth offscreen FBO + resize lifecycle
│   └── ThumbnailCache.hpp/.cpp  # Offscreen FBO thumbnail baker for .obj / tiles / textures
├── panels/                      # Dear ImGui panels (thin views over core/ state)
│   ├── OutlinerPanel.hpp/.cpp   # Hierarchical scene/tile/entity tree with search & visibility
│   ├── InspectorPanel.hpp/.cpp  # Context-sensitive property editor driven by SelectionModel
│   ├── AssetBrowserPanel.hpp/.cpp
│   ├── BiomeEditorPanel.hpp/.cpp
│   ├── AnimEditorPanel.hpp/.cpp
│   ├── ProfilerPanel.hpp/.cpp
│   ├── ConsolePanel.hpp/.cpp
│   └── CommandPalette.hpp/.cpp  # Ctrl+P fuzzy command & asset launcher
├── viewports/
│   ├── TileViewport.hpp/.cpp    # Modularized 3D Tile authoring viewport
│   ├── WorldViewport.hpp/.cpp   # 2D/3D Biome & Multi-region preview
│   ├── AnimViewport.hpp/.cpp    # Procedural creature/player IK sandbox viewport
│   └── PieViewport.hpp/.cpp     # Play-In-Editor live GameWorld viewport + debug overlays
├── EditorTheme.hpp/.cpp         # Modern dark theme, DPI scaling, icon font / procedural icons
├── EditorApp.hpp/.cpp           # Thin shell: SDL3/GL/ImGui init, layout host, module lifecycle
└── editor_main.cpp
```

> **Note on Dear ImGui Docking**: MEGA currently bundles Dear ImGui `1.91.9b` (standard branch). Design panel layout through a `WorkspaceLayout` abstraction so it works cleanly with resizable split panes today and can switch seamlessly to `ImGuiConfigFlags_DockingEnable` + `ImGui::DockSpaceOverViewport()` if `third_party/imgui` is upgraded to the `docking` branch.

---

## 2. Modern Engine UI/UX & Ergonomics Checklist

### Visual Hierarchy & Theme
- **Dark Neutral Surface Palette**: Low-fatigue charcoal hierarchy (Canvas `#141619`, Panel `#1C1F24`, Header/Toolbar `#242830`, Input `#111317`, Border `#2E3440`, Primary Accent `#3B82F6` / `#F59E0B` for PIE active state).
- **Color-Coded Axes & Semantics**: `X = Red (#E05252)`, `Y = Green (#52C46B)`, `Z = Blue (#4A90E2)`; Errors `#EF4444`, Warnings `#F59E0B`, Valid/Pass `#22C55E`, PIE-Running border tint (`2px` amber/green frame around active PIE viewport so the user never confuses PIE with Edit mode).
- **Typography & Density**: Consistent `4px`/`8px` padding, aligned two-column Inspector tables (`Label 38% | Control 62%`), tabular numbers for live telemetry/coordinates, and crisp vector/icon-font glyphs instead of text-only buttons.
- **DPI Awareness**: Query `SDL_GetWindowDisplayScale()` and scale fonts + `ImGuiStyle::ScaleAllSizes()` cleanly.

### Ergonomic Interaction Standards
| Action | Standard Binding | UX Detail |
| :--- | :--- | :--- |
| Undo / Redo | `Ctrl+Z` / `Ctrl+Shift+Z` (`Ctrl+Y`) | Show command label in tooltip & menu (`Undo Move PropBox`) |
| Save / Save All | `Ctrl+S` / `Ctrl+Shift+S` | Show `*` on dirty tabs; toast notification on save |
| Quick Open / Command Palette | `Ctrl+P` / `Ctrl+Shift+P` | Fuzzy search assets, tiles, biomes, panels, and actions |
| Gizmo Mode | `Q` Select, `W` Move, `E` Rotate, `R` Scale | Visual pill toggle in viewport overlay; `X` toggles World/Local |
| Grid Snap | `G` cycle (`5cm/25cm/1m/Free`), hold `Ctrl` invert | Show active snap step in viewport HUD |
| Focus / Frame Selected | `F` | Smoothly ease camera to selected AABB |
| Duplicate / Delete | `Ctrl+D` / `Del` | Duplicate offsets by 1 snap step or in-place with active move |
| Viewport Camera | `RMB+WASD/QE` Fly, `Alt+LMB` Orbit, `MMB` Pan, `Scroll` Zoom/Speed | Clamp pitch to `[-89°, +89°]`; ignore when typing in text inputs (`io.WantTextInput`) |
| PIE Transport | `F5` Play, `F6` Pause, `F10` Step, `F8` Eject, `Shift+F5` Stop | Toolbar center-aligned with clear state colors |

### User-Friendly Guardrails
- **Non-blocking Toasts**: Corner toast queue (`2.5s` fade) for saves, exports, shader reloads, and asset imports—never modal popups for routine success.
- **Destructive Action Confirmation**: Modal confirmation only for permanent file deletion or discarding unsaved changes.
- **Inline Validation & Jump-to-Issue**: Surface validator issues (e.g., overlapping boxes, blocked `TilePort`, unlit room, `MeshValidator` joint error) in a filterable Diagnostics tab; clicking an issue selects the object and frames the viewport camera on it.
- **Drag-Value Polish**: All numeric fields support dragging, double-click to type exact value, `Shift` for `0.1×` precision, `Ctrl` for snap increment, and right-click context menu (*Reset to Default*, *Copy Value*, *Paste Value*).

---

## 3. Core Business Logic Contracts (`src/editor/core/`)

### A. Command Pattern (`CommandStack`)
```cpp
struct IEditorCommand {
    virtual ~IEditorCommand() = default;
    virtual const char* label() const = 0;
    virtual void execute() = 0;
    virtual void undo() = 0;
    // Optional: coalesce consecutive drags/typing on the same target within a time window
    virtual bool tryMerge(const IEditorCommand& /*next*/) { return false; }
};
```
- Maintain `undoStack_`, `redoStack_`, `savedEpoch_` (for exact `isDirty()` even after undoing back to the saved state), and a configurable max depth (e.g., `256`).
- Provide `ScopedCommandGroup` (macro/compound command) so multi-object transforms, paste, or blueprint imports undo as a single atomic step.

### B. Typed Selection Model (`SelectionModel`)
- Represent any selectable item as a lightweight value type:
  ```cpp
  enum class ObjectKind : uint8_t { None, TileBox, TileProp, TilePort, TileInstance, Biome, AnimBone, AnimTarget, PieEntity, Asset };
  struct ObjectRef { ObjectKind kind = ObjectKind::None; uint64_t id = 0; int subIndex = -1; };
  ```
- Support primary selection (`active()`), multi-selection (`items()`), `Shift+Click` range select, `Ctrl+Click` toggle, and emit `SelectionChangedEvent` on `EditorEventBus`.

### C. Event Bus & Module Registry
- `EditorEventBus` decouples producers from consumers (`AssetModifiedEvent`, `SelectionChangedEvent`, `DocumentDirtyEvent`, `PieStateChangedEvent`, `FocusObjectEvent`, `LogMessageEvent`).
- `IEditorModule` lets each major capability (Tile, Biome, Animation, AssetBrowser, PIE/Debug) register its own panels, menu items, shortcuts, and debug overlays without bloating `EditorApp.cpp`.

### D. Lightweight Property Reflection (`PropertySchema`)
- Define declarative field descriptors (`name`, `type`, `min/max`, `step`, `unit`, `tooltip`, `defaultValue`, `getter/setter`) for `TileWallBoxDef`, `TilePropSpawnDef`, `BiomePalette`, `BiomeFogConfig`, and Procedural Animation params.
- One schema drives: **Inspector UI generation**, **Undo/Redo snapshot commands**, **Reset-to-Default**, and **JSON load/save**—eliminating duplicated boilerplate.
