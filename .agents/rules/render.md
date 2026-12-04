---
trigger: glob
globs: "src/render/**"
---
# Rendering & GPU Pipeline Contracts

- **Pixelated 3D aesthetic:** `32×32` `GL_NEAREST` `TextureAtlas` layers, quantized lighting bands with 2×2 Bayer dithering, per-texel bump relief, and world-space texel snapping (`uLightTexelSnap`).
- **HDR & post-processing:** `Framebuffer` renders to a `GL_RGBA16F` HDR FBO with quarter-res (`320×180`) 2-pass separable bloom and ACES tonemapping. Preserve 16-bit HDR precision to avoid dark-corridor banding.
- **Biome-agnostic rendering & culling:** New biomes and entities plug into the unified `TextureAtlas` layer system, `WorldMesher` chunk/prop bucketing (`propMeshes_`), and vertical slab light partitioning without per-biome shader hacks.
- **Culling & Early-Z:**
  - `Frustum` (6 Gribb–Hartmann planes from `proj * view`: `intersectsSphere`, `intersectsAABB`) culls chunks, `propMeshes_`, lights, robots, creatures, interactables, and particles.
  - `WorldMesher` sorts visible chunks/props `Front-to-Back` for hardware Early-Z; avoid `discard` in the opaque world shader.
  - Cross-biome and voxel occlusion (`canSeeAcrossBiomeSlab`, `hasVoxelSight`) skip sealed biome layers and wall-occluded entities before GPU submission.
- **Procedural animation & models:** Prefer physics- and state-driven procedural animation (e.g., 2-bone analytical IK in `RobotRenderer`, dynamic hinge doors/hatches, articulated consumables, Rain World-style marker-driven creature rigs) over baked keyframe animations.
  - **Symmetric grounded rest pose:** Export paired left/right limbs and paws in an exact symmetric, grounded rest pose (`-x, y, z` mirror with reversed triangle winding and recomputed outward CCW normals, paws flat at `y = 0.0`) — never pre-lift or curl one side in the `.obj`, so IK/skinning never stretches or tilts limbs asymmetrically.
  - **Analytical 2-bone IK & level feet:** Solve limb joint angles analytically from hip/shoulder-to-planted-foot world vectors with a consistent `poleVector` so knees/elbows never flip; keep hind/front foot bones separate from thigh/shin bones so planted feet remain flat on the floor.
  - **Secondary follow-through & local-frame curled tails:** Drive antennae, horns, ears, and tails via damped harmonic oscillators or Verlet chains reacting to parent segment acceleration and angular velocity. For curled tails, compute segment rotations in the parent's (pelvis) local frame anchored at the exact pelvis-tail junction (`restTailRoot`) using BFS arc-length skinning weights along the mesh graph so the tail never pinches, twists, or detaches.
  - **Instanced `.obj` rendering:** External `.obj` + `.mtl` models use flat-shaded low-poly geometry scaled to `1 cell = 5 cm` and render via `glDrawElementsInstanced` (`ModelRenderer::renderInstances` for modular pivot-aligned parts or `renderSkinnedInstances` for island-segmented meshes). Cache uniform locations (`Shader::loc`) and update `HudRenderer` via dirty-row double-buffered textures.
