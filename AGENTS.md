# AGENTS.md — MEGA (C++20 / SDL3 / OpenGL 3.3 Core)

## 1. Core Identity & On-Demand Docs
- **MEGA** is a diegetic, systemic survival-horror (*Dead Space* × *The Long Dark* × *Rain World*) inside an infinite megastructure (`1 cell = 5 cm` spatial inventory, `1 m` voxels, `0.05 m` `PropBox`es).
- Starting biome `UtilityComplex` has **no robots** and **no temperature hazard yet** (fauna: horned rats + blind sound/scent stalker; hazards: steam/gas pipes with valves).
- Read [docs/DESIGN.md](docs/DESIGN.md) for design pillars, bestiary & biome specs. Read [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the full module/file map.

## 2. Build, Testing & Environment Rules
- **Target platform:** Linux (`build/`). Do not compile `build-win` unless explicitly requested.
- **Build & test command:** `cmake --build build -j2 && ctest --test-dir build --output-on-failure`
- **CPU / OpenGL separation:** `mega_tests` (`tests/*Tests.cpp`) links **only** with `GTest::gtest_main` and `SDL3::SDL3` (no `OpenGL::GL` or `epoxy`).
- **Header isolation:** Never `#include <epoxy/gl.h>` in `src/core/*`, `src/world/*`, `src/game/*`, `src/audio/*`, or `src/editor/core/*`. All OpenGL lives in `src/render/*` and `src/editor/render/*`.
- **User config protection:** Tests for `saveUserPreferences` / `loadOrCreate` must use **temporary paths in `/tmp/` only** and never overwrite `build/mega.cfg`.
- **Test coverage:** Every new mechanic, physics rule, generator feature, or optimization must have a deterministic test in `tests/*Tests.cpp` with 100% `ctest` pass after the final edit.

## 3. Directory Map (compact)
- `src/core/` — Math3D, Config, ObjLoader, MeshValidator, LootTable, Rng.
- `src/world/` & `src/world/gen/` — WorldGrid, LightBaker, Biome, infinite streaming, UtilityComplex, CorrosionSewers, Downtown, TileSet/FlowGraph.
- `src/game/` — Player, GameWorld (`FIXED_DT = 1/60`), hazards, AI, ecology, interaction, 3D inventory/crafting, animations.
- `src/render/` & `src/audio/` — WorldMesher, HDR Framebuffer, Model/Robot/Billboard/Hud renderers, TextureAtlas, Shader, AudioEngine.
- `src/editor/` — `core/` (headless logic, undo/redo, validation), `render/` (FBO/thumbnails), `panels/` & `viewports/` (ImGui UI).
- `tests/` — CPU-only GoogleTest suites. `assets/models/` — External `.obj` + `.mtl`. `tools/` — Asset/validation scripts.

## 4. Engineering Principles
1. **Preserve visual & lighting integrity:** Keep exact geometry, corner AO, normal relief, and 16-bit `GL_RGBA16F` HDR precision.
2. **Procedural over baked:** Drive limbs, creatures, doors, and held items procedurally from physics/IK/simulation state.
3. **Coordinate binding:** Bind streamed entities (e.g. `homeBurrowPos`) by world coordinates, never raw vector indices.
4. **Configurability:** Expose new balance/gen parameters in `GameSettings` (`Config.hpp`) and `saveUserPreferences` / `ESC` menu without breaking existing configs.
5. **Modular sizing & targeted reads:** Keep files ~300–700 lines (split before ~900–1,000 lines). For large files, search first and read only needed line ranges (`StartLine`/`EndLine`) to save tokens.
6. **Systemic realism & zero shortcuts:** Ground mechanics/geometry in world architecture; avoid axis/quadrant hardcodes; verify generated output across multiple seeds and far outer regions.

## 5. Agent Workflow & Communication
1. **Strict scope:** Do not perform unrequested actions or re-run unrelated validations unless asked or directly modifying that area.
2. **Clarify ambiguities & contract first:** Ask before assuming when a prompt has missing or conflicting details. Before coding any non-trivial feature (editor UI/tool, generator pass, new mechanic), state a brief 4-line contract (source of truth, reused modules, forbidden shortcuts/stand-ins, verification gate) and flag the top 3 likely failure/UX pitfalls.
3. **Domain gates:** Follow `.agents/skills/create-creature/SKILL.md` + `procedural-animation/SKILL.md` (Section 6 live-sim GL check) for `.obj`/IK; `worldgen-level-design/SKILL.md` (`audit_worldgen` + `render_worldgen_maps.py`) for biomes/hazards; `game-editor-architecture/SKILL.md` for `mega_editor`.
4. **Skill updates (`/learn`, `-s`, `-sync`):** Abstract lessons before persisting—never record literal one-off tweaks or magic numbers. Always capture: **Anti-Pattern (error class)** → **Invariant (general rule)** → **Verification gate** (following `.agents/rules/skill-authoring.md`). Proactively propose skill updates after complex workflows.
5. **Objectivity & standards-first:** Be factual and honest without flattery. Apply sound engineering defaults; pause and flag conflicts only for data loss, regressions, broken invariants, or major trade-offs.
