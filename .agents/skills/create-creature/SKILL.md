---
name: create-creature
description: Generate low-poly faceted .obj + .mtl creature and prop assets matching horned_rat.obj and wire Rain World-style procedural animation and CoreTests validation.
---

# Create Creature & Faceted `.obj` Asset Pipeline

## 1. Procedural Python Generation Only
- **Never hand-write raw `.obj` vertex/face coordinates.** Write a temporary generator script in `/tmp/<name>_gen.py` that builds geometry mathematically, computes exact outward CCW per-triangle flat normals (`vn` unshared across sharp edges), and writes `.obj` + `.mtl` to `assets/models/`.
- Keep `ObjLoader` compatibility: triangulate all faces (`f v/vt/vn`), emit `mtllib <name>.mtl` and `usemtl <Material>`, and avoid unsupported directives.

## 2. Coordinate, Symmetry & Scale Standard (`horned_rat.obj`)
- **Right-handed coordinates:** `+Y` up, `+Z` forward (snout/front toward `+Z`, tail/rear toward `-Z`), `+X` left. Ground/paw contact sits at `y = 0.0`.
- **Symmetric grounded rest pose:** Paired left/right limbs and paws must be exact `-x, y, z` mirrors (with reversed triangle winding and recomputed outward CCW normals) both resting flat on `y = 0.0` — never pre-bend or lift one paw in rest pose.
- **Strict grid alignment:** `1 cell = 0.05 m` (`Backpack3D::CELL_SIZE`). Define creature proportions in integer or half-cell multiples of `0.05 m`.

## 3. Faceted Low-Poly Aesthetic & `.mtl` Conventions
- **Lofted organic volumes:** Build torsos, necks, tails, and horns by lofting 4–6 sided cross-sectional rings along spine curves with dorsal (`FurMain`/`ChitinTop`) and ventral (`FurBelly`) material splits.
- **Sharp details:** Build whiskers, fur tufts, spines, horns, and claws from 4-sided pyramids or tetrahedra.
- **Faceted eyes:** Build eyes from faceted bipyramids with an embedded `EyeCatchlight` crystal using subtle emission (`Ke 0.55 0.58 0.62`, parsed by `ObjLoader` when `max(Ke) > 0.05`).
- **Proportional UVs & OpenGL/Blender origin:** Never use `sin(ang)` cylinder UVs (they pinch/stretch at `±90°`). Use arc-length proportional UVs for torsos/limbs/tails and linear angular wrap centered on top/front (`phase = 0.0`) for face maps. In Python (`PIL`/`numpy` where `y = 0` is top), call `np.flipud` on directional alpha-cutout assets (e.g. fur cards) so roots sit at `V = 0` (bottom of PNG) and tips point to `V = 1` (top). Always flip textures identically in Python software rasterizer previews.
- **Alpha-cutout fur (Hybrid Shells + Cards):** For hairy/matted horror creatures, avoid rigid solid "stegosaurus plate" spikes. Prefer **Hybrid 4-layer Fur Shells + low-angle tangential Fur Cards** (`~20°` lift along body flow, double-sided `map_d` RGBA cutout) layered over a mottled skin/fur base. Note that `validate_obj.py` warnings for open boundaries, opposing-winding double-sided cards, and intentional mange asymmetry are expected on alpha layers while solid underlying body islands remain closed.
- **Standard `.mtl` parameters:**
  - `Ns 24.0` across materials.
  - Matte fur/chitin/skin/bone: `Ks 0.08–0.28` (e.g. `FurBelly 0.08`, `FurMain 0.10`, `PawSkin 0.14`, `NosePink 0.25`, `AntlerBone 0.28`).
  - Glossy eyes/wet surfaces: `Ks 0.85–0.95` (e.g. `EyeDark 0.85`, `EyeCatchlight 0.95`).

## 4. Articulated Modularity for Procedural Animation
- **Static props / carcasses:** Export a single combined `.obj` with origin at bottom-center `(0, 0, 0)`.
- **Animated creatures (two supported patterns):**
  - *Modular segments:* Export separate `.obj` files (`<name>_head.obj`, `<name>_torso.obj`, `<name>_limb_upper.obj`, `<name>_limb_lower.obj`, `<name>_tail_seg.obj`) with each part's local origin `(0, 0, 0)` at its parent joint/hinge pivot so `ModelRenderer::renderInstances` can transform segments hierarchically.
  - *Single-mesh island skinning:* Export disconnected vertex islands per anatomical part (trunk, head features, upper limbs, horizontal hind feet, tail) so `ModelRenderer::renderSkinnedInstances` binds exact bone weights via island clustering and BFS hop-distance along curled tails without cross-bleeding.

## 5. Automated Topology & Procedural Animation Validation (Mandatory Gate!)
Every newly generated or edited `.obj` model and procedural animation **must** pass automated analysis before finishing:

1. **Immediate Python Mesh & Inter-Island Gap Check (`tools/validate_obj.py`):**
   - Run `python3 tools/validate_obj.py assets/models/<name>.obj` right after generating the `.obj`!
   - Automatically checks watertight half-edge manifoldness (0 open boundary holes), positive signed island volume (no inside-out islands), outward CCW normals (`dot(geoN, vn) > 0`), grounded `min.y == 0.0`, bilateral `-x, y, z` symmetry, and **Prim's MST inter-island air gaps** (warns if any ear, antler tine, fang, hoof, or limb floats with `> 4 mm` gap instead of embedding cleanly into its parent socket; pass `--allow-joint-gaps` only for intentionally separated rigid IK limb segments).
2. **C++ Topology & Live LBS Animation Deformation Analyzer (`src/core/MeshValidator.hpp`):**
   - Add a deterministic test in `tests/CoreTests.cpp` calling:
     - `MeshValidator::analyzeTopology(model, name, topoCfg)` — verifies zero errors/warnings on static topology, bounds, symmetry, and island gaps.
     - `MeshValidator::analyzeAnimation(model, weights, poseSequence, name, animCfg)` — simulates multi-frame procedural animation clips (gaits, crouch/jump, IK reaches, ragdoll) through the exact GPU Linear Blend Skinning equation and verifies:
       - Normalized bone weights (`w0 + w1 == 1`) and positive bone determinants (`det > 0`, no mirror flips or shear).
       - Bounded edge stretch/compression ratios (catches rubber-hose stretching & candy-wrapper pinching).
       - Zero folded / inside-out inverted triangles (`dot(deformedGeoN, skinN) > -0.10`).
       - Exact joint socket continuity (`JointSocketConstraint` dislocation `< maxDislocation`).
       - Smooth frame-to-frame local limb velocity (catches single-frame 2-bone IK elbow/knee pole flips).
   - You can also run `./build/mega --validate-models` headlessly to inspect the full diagnostic summary.
