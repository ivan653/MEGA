---
name: create-creature
description: Generate low-poly faceted .obj + .mtl creature and prop assets matching horned_rat.obj and pass MeshValidator / validate_obj.py checks.
---

# Create Creature & Faceted `.obj` Asset Pipeline

## 1. Procedural Python Generation Only
- **Never hand-write raw `.obj` coordinates.** Write a temporary script in `/tmp/<name>_gen.py` that computes outward CCW per-triangle flat normals (`vn` unshared across sharp edges) and writes `.obj` + `.mtl` to `assets/models/`.
- Keep `ObjLoader` compatibility: triangulate faces (`f v/vt/vn`), emit `mtllib <name>.mtl` and `usemtl <Material>`, avoid unsupported directives.

## 2. Coordinate, Symmetry & Scale Standard (`horned_rat.obj`)
- **Right-handed:** `+Y` up, `+Z` forward (snout `+Z`, tail `-Z`), `+X` left. Paw/ground contact at `y = 0.0`.
- **Symmetric grounded rest pose:** Paired left/right limbs and paws must be exact `-x, y, z` mirrors (reversed winding, recomputed outward CCW normals), both flat on `y = 0.0`.
- **Grid alignment:** `1 cell = 0.05 m` (`Backpack3D::CELL_SIZE`). Use integer or half-cell multiples.

## 3. Faceted Low-Poly & `.mtl` Conventions
- **Volumes & details:** Loft 4–6 sided rings along spine curves (`FurMain`/`ChitinTop` dorsal, `FurBelly` ventral). Use 4-sided pyramids/tetrahedra for whiskers, spines, horns, claws. Eyes: faceted bipyramids with `EyeCatchlight` (`Ke 0.55 0.58 0.62`, parsed when `max(Ke) > 0.05`).
- **UVs & alpha fur:** Use arc-length proportional UVs (never `sin(ang)` cylinder UVs). For textures, style selection, `np.flipud` origin handling, and Hybrid 4-layer Fur Shells + Cards, follow `.agents/skills/creature-texturing/SKILL.md`.
- **`.mtl` defaults:** `Ns 24.0`. Matte fur/skin/bone: `Ks 0.08–0.28` (`FurBelly 0.08`, `FurMain 0.10`, `PawSkin 0.14`, `NosePink 0.25`, `AntlerBone 0.28`). Glossy eyes/wet surfaces: `Ks 0.85–0.95`.

## 4. Articulated Modularity
- **Static props/carcasses:** Single `.obj`, origin at bottom-center `(0, 0, 0)`.
- **Animated creatures:** Either *modular segments* (`<name>_head.obj`, etc., origin at parent pivot for `renderInstances`) or *single-mesh island skinning* (disconnected islands per anatomical part for `renderSkinnedInstances` with BFS tail weights). For IK/skinning & locomotion, follow `.agents/skills/procedural-animation/SKILL.md`.

## 5. Mandatory Validation Gate
1. **Python topology & gap check:**
   `python3 tools/validate_obj.py assets/models/<name>.obj`
   Checks watertight manifoldness, positive island volume, outward CCW normals, `min.y == 0.0`, bilateral symmetry, and Prim's MST inter-island gaps (`> 4 mm` warning; pass `--allow-joint-gaps` only for intentionally separated rigid IK segments). Expected alpha-layer warnings (open boundaries, double-sided winding, mange asymmetry) apply only to fur shells/cards.
2. **C++ topology & LBS check (`src/core/MeshValidator.hpp`):**
   Add deterministic tests calling `MeshValidator::analyzeTopology(...)` and `MeshValidator::analyzeAnimation(...)` (normalized weights, `det > 0`, bounded stretch, zero inverted triangles, socket continuity, no IK pole flips), or run `./build/mega --validate-models`.

## 6. Anti-Patterns (Never Do)
- **Hand-authored `.obj` vertices:** Never write raw `.obj` vertex/face tables by hand; always generate via a deterministic Python script with outward CCW normals.
- **Asymmetric rest pose or floating paws:** Never leave left/right limbs unmirrored or `min.y != 0.0`.
- **Cylinder `sin(ang)` UVs or solid fur spikes:** Never use stretched `sin(ang)` UVs or rigid spikes where Hybrid Fur Shells + Cards apply.
