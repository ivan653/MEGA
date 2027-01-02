# Architectural Planning & Dual-Format Blueprint Standards

Load this reference when designing residential/DBN buildings, `UtilityComplex` industrial layouts, or authoring `floorplan.svg` and `blueprint.json`.

## 1. Interior Planning & Residential Standards (DBN / Accepted Practice)
- **Natural Daylight & Insolation:** Every habitable room (living room, bedroom) **and kitchen** must sit on an exterior facade with a `BlockType::Glass` window (`>= 1.5 m` wide, sill `~0.85–0.90 m`). Keep daylight room depth `<= 2.5×` window-head height (`<= 6.0 m` for a `2.3 m` lintel); reserve windowless cores for hallways, bathrooms/WC, pantries, and shafts.
- **Functional Zoning & Wet-Zone Stacking:** Separate public/day zones (entry hallway, living room, kitchen) from private/night zones (bedrooms). Group kitchens and bathrooms/WC back-to-back along shared wet/utility risers; never open a bathroom/WC directly into a kitchen or living room (route via hallway/vestibule).
- **Room Minimums & Proportions:** Keep habitable aspect ratio roughly `1:1` to `1:2`. Baselines: living room `>= 14–16 m²` (width `>= 3.0 m`), bedroom `>= 9–12 m²` (width `>= 2.6 m`), kitchen `>= 7–8 m²` (width `>= 2.2 m`), combined bathroom/WC `>= 3.5–4.5 m²` (`>= 1.5 m` wide), entry hallway `>= 1.2–1.4 m`, shared corridor `>= 1.5–2.0 m` (`3.0–4.0 m` in deep buildings).
- **Door Swings & Evacuation:** Entry/escape and bathroom/WC doors swing outward without blocking corridors or adjacent door swings; stagger adjacent doorways in hallways so swing arcs never collide.
- **Clean Architectural Shells:** Do **not** add meaningless placeholder furniture boxes; include only real structural elements, `FloorSlab` infills, functional containers (`crate`, `locker`, `rare_cabinet`, `shelving_rack`), lights, and doors unless furniture is explicitly requested.

## 2. Industrial & Utility Complex Standards (`UtilityComplex`)
- **Break Corridor Monotony with Landmarks:** Combine varied corridor widths (`1–2 m` service bypasses, `3 m` transit corridors, `5–6 m` technical halls) and ceiling heights (`2.6–3.0 m` tight passages vs `5.0–6.0 m` tall halls) with distinct POI rooms: Boiler/Pump Hall (`8×10 m`, `5–6 m` ceiling, boilers/tanks/catwalks/pipe valves), Rack Warehouse (`7×9 m`, parallel `shelving_rack` aisles with `>= 1.0–1.5 m` stealth sightlines), Control/Security Room (`5×6 m`, grate/glass viewing window, console, barricadable shelter), Staff Break/Locker Room (`5×7 m`), and Pipe Junction (`5×5 m` central pillar hub).
- **Sightlines & Diegetic Engineering:** Use semi-transparent partitions (grates, viewing windows, doorway windows). Route steam/gas pipes logically from boiler/junction rooms along ceilings/walls with reachable shutoff valves; pair steam bursts (mask footsteps) and gas leaks (coughing alerts hunters) with loop bypasses.
- **Ecology-First Layout:** `UtilityComplex` has **no robots** and **no temperature hazard**. Design around **horned rats** (wall burrows) and the **blind acoustic/scent predator** (rack stealth, viewing windows, steam-masked passages, lockable/barricadable shelters), plus micro-zone lighting/clutter variety.

## 3. Dual-Format Blueprint Requirements
1. **Visual SVG Floorplan (`floorplan.svg` / `floorplan_<level>.svg`):**
   - Top-down 2D architectural drawing (`1 m = 40px` or `50px`).
   - Two grid layers: major `1.0 m` voxel grid + subtle `0.25 m` / `0.05 m` snap ticks for fine `PropBox` elements.
   - Include: compass (`+X` East, `-Z` North, `+Z` South), scale bar, room labels & dimensions, `1.0 m` voxel walls (distinct fill by `BlockType`), `PropBox` partitions/fixtures (`0.05 m`), `TilePort` openings (`N/E/S/W/Up/Down`, `width × height`, `portTag`), door swing arcs, `UP`/`DN` ladder/hatch/stair markers, emissive light blocks (`ReactorGlow`, `SewerLamp`, `WarmBulb`), and spawns (`door`, `hatch`, `ladder`, `crate`, `locker`, etc.; `player`/`robot`/`rat_burrow` optional).
2. **Machine-Readable Spatial Spec (`blueprint.json`):**
   - Conform to `assets/blueprint-schema.json`.
   - Define `metadata` (`target_mode`: `"world_generator"` | `"modular_tile"` | `"hybrid"`), `levels` (`base_floor_y`, `ceiling_y`), `voxel_rooms`, `voxel_overrides` (`1 m` cells, `half_slab`, `Air` cutouts at `y = ceiling_y`), `prop_boxes` (`0.05 m` snapped, `BlockType`, `collidable`, `emissive`, `stretch_uv`, `FloorSlab` infills), `ports`, `vertical_connectors`, `lights`, and `spawns`.
