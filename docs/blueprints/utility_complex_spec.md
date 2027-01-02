# UtilityComplex Blueprint Specification

Single source of truth for `UtilityComplex` procedural generation (`src/world/gen/UtilityMacroPlan.cpp`, `UtilityComplexGen.cpp`, `UtilityRooms.cpp`).

## 1. World Grid & Unified Cell Grammar
- **Cell span:** `128 × 128 m` (`1×1` streaming region). **Every** cell in the infinite world uses the **exact same** `generateMacroCell()` generator — no separate "core" vs "outer" logic.
- **Main arteries:** `4 m` wide, `4 m` high, running continuously along all 4 directions (`N`/`S`/`W`/`E`) with 90° Z-jogs.
- **Shared border seams:** `seamX = ox + 63`, `seamZ = oz + 63` on every cell border so outgoing tunnels never terminate in dead ends.
- **Starter Room:** `6 × 6 m` interior placed adjacent to a vertical artery near one of the initial 4 crossroads (never at the geometric center between them).

## 2. Room Archetypes

| Archetype | Code | Interior Size | Ceiling | Shape & Features | Openings |
|---|---|---|---|---|---|
| `BoilerHall` | `BH` | `11×11`–`13×13 m` | `6 m` | 3×3 central concrete pillar, perimeter steam manifolds, 2 Master Valves (`steam`, `gas`) | `2` wide archways (`2×3 m`) |
| `RackWarehouse` | `RW` | `4×4`–`13×13 m` | `4–5 m` | Parallel shelving rack rows (3×3 pillar when used as main hall) | `1–2` wide archways (`2×3 m`) |
| `TransformerRoom` | `TR` | `6×8`–`13×13 m` | `4–5 m` | High-voltage cabinets, hazard aisle strips (3×3 pillar when hall) | `1–2` wide archways (`2×3 m`) |
| `MaintenanceWorkshop` | `WS` | `4×4`–`8×10 m` | `4 m` | Workbenches, tool racks, grounded pipe cradles | `1` archway / door |
| `ControlRoom` | `CR` | `6×7` × `5×7 m` | `3 m` | Shelter candidate, console desk facing viewing window | `1` hinged door (`1×2 m`) + `1` glass window |
| `BreakRoom` | `BR` | `3×3`–`6×6 m` | `3 m` | Hideable lockers, break table, wall medkit | `1` hinged door (`1×2 m`) |

## 3. Crossroad Hub Archetypes (cycled uniformly across all cells)
Every cell builds 1 of 4 balanced hub styles (`hubStyle = ((mx & 1) + 2*(mz & 1)) & 3`):
- **Style 0:** NW `L-Wing` + West `Twin-Row` + NE `Pillared Hall` (+ enfilade & alcoves)
- **Style 1:** NE `L-Wing` + SW `Pillared Hall` + NW `Control Suite`
- **Style 2:** SW `L-Wing` + West `Twin-Row` + SE `Pillared Hall` (+ enfilade & alcoves)
- **Style 3:** SE `L-Wing` + NE `Pillared Hall` + NW `Control Suite` (with South flank)

## 4. Systemic Hazards, Pipes & Balance Targets
- **Checkpoint gates (all 4 arms `E/W/S/N`, ~50/50 `H` vs `V`):**
  - `GasBlocked`: `30%` default (`utility_gas_gate_chance`)
  - `StalkerPatrol`: `25%` default (`utility_stalker_gate_chance`)
  - `Clear`: `45%` remainder
- **Gas-blocked passage geometry (`~20 m` organic zone):**
  - 4 staggered longitudinal pipes (`y = 4.15, 3.15, 2.15, 1.42 m`, radius `0.14–0.16 m`).
  - Chaotic angled breaches (overhead ~40–55° down, upper ~24–44° down, mid ~8–28° across, low ~28–42° up).
  - Direct burn gas hazard (`12 HP/s`, oxygen drain + coughing).
  - Low/mid pipes (`y < 3.60 m`) run **only** against solid walls and enter concrete via recessed sleeves.
- **Guiding pipe highway to `BoilerHall`:**
  - Linked `BoilerHall` is `1–2` cells away in the opposite direction of the blocked arm (**target `100–300 m`**, avg `~180–195 m`).
  - Continuous guiding pipe sits tight under ceiling (`y = 4.56 m`, alternate lane `4.10 m`, `ceilingDrop = 0.08 m`) with short hangers (`<= 0.65 m`) across open intersections.
  - Emitted with `collidable = true` *before* `populateCorridor()` so furniture never clips pipes; 3D deduplication guarantees `0` pipe–pipe overlaps.
