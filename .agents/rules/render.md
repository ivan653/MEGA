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
- **Models & API efficiency:** External `.obj` + `.mtl` models use flat-shaded low-poly geometry scaled to `1 cell = 5 cm` and render via `glDrawElementsInstanced` (`ModelRenderer`). Cache uniform locations (`Shader::loc`) and update `HudRenderer` via dirty-row double-buffered textures.
