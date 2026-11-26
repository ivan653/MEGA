---
trigger: glob
globs: "src/world/**"
---
# World Generation & Multi-Biome Contracts

- **Spatial partitioning:** Infinite world divided into `128×128 m` streaming regions (`cfg::REGION_SIZE`) and `16×16×16` chunks (`cfg::CHUNK_SIZE`, vertical bounds `y ∈ [-16, 15]`).
- **Scalable biome contract (targeting ~12 biomes):** Each biome registers a `BiomeType` and palette in `Biome.hpp`, defines non-overlapping vertical elevation bands separated by solid structural slabs (e.g., `UtilityComplex` above vs `CorrosionSewers` below), and implements an independent topology generator (corridors, ring loops, rooms, hazards, and wall ecology spawns).
- **Inter-biome connectors:** Vertical/horizontal transitions (hatch rooms with ladders, shafts, airlocks) connect adjacent biome bands cleanly. Generators must re-carve connector shafts when neighboring regions regenerate so new tunnels never seal existing transitions.
- **Light & audio slab isolation:** Separate biomes with solid opaque slabs and align light/occlusion elevation thresholds (e.g., `y > 0.25f`) so lights, acoustics, and entity spawns never bleed across floors.
- **Deterministic streaming (`MegaGenerator::updateInfiniteStream`):** Derive region seeds deterministically from `(baseSeed, regX, regZ)` and border portal seeds. When regions unload beyond `streamRadius`, purge distant entities, respawn timers, and props to keep memory bounded.
