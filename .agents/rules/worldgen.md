---
trigger: glob
globs: "src/world/**"
---
# World Generation & Multi-Biome Contracts

- **Spatial grid:** `128×128 m` regions (`cfg::REGION_SIZE`), `16×16×16` chunks (`cfg::CHUNK_SIZE`, `y ∈ [-16, 15]`).
- **Biome isolation (~12 target):** Each biome registers `BiomeType` + palette in `Biome.hpp`, owns non-overlapping elevation bands separated by solid opaque slabs, and aligns light/audio elevation thresholds (e.g. `y > 0.25f`) to prevent cross-floor bleeding.
- **Inter-biome connectors:** Re-carve vertical/horizontal connector shafts (hatches/ladders/airlocks) when neighbor regions regenerate so new tunnels never seal existing transitions.
- **Deterministic streaming:** Derive region seeds from `(baseSeed, regX, regZ)` and border portals. Purge distant entities/timers/props when unloading beyond `streamRadius`.
