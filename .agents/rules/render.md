---
trigger: glob
globs: "src/render/**"
---
# Rendering & GPU Pipeline Contracts

- **Pixelated 3D look:** `32×32` `GL_NEAREST` `TextureAtlas` layers, quantized lighting bands with 2×2 Bayer dithering, per-texel bump relief, and `uLightTexelSnap`.
- **HDR & post-processing:** `Framebuffer` uses `GL_RGBA16F` HDR FBO, quarter-res (`320×180`) 2-pass bloom, and ACES tonemapping.
- **Biome-agnostic pipeline:** Plug new biomes/entities into unified `TextureAtlas` layers, `WorldMesher` chunk/`propMeshes_` bucketing, and vertical slab light partitioning (no per-biome shader hacks).
- **Culling & Early-Z:** Use 6-plane `Frustum` culling on chunks, `propMeshes_`, lights, entities, and particles. Sort opaque geometry `Front-to-Back`; avoid `discard` in the opaque world shader. Skip occluded/cross-slab entities via `canSeeAcrossBiomeSlab` and `hasVoxelSight`.
- **Procedural models & skinning:** Cache uniforms (`Shader::loc`), update `HudRenderer` via dirty-row double buffers, and render external `.obj`+`.mtl` via `glDrawElementsInstanced` (`renderInstances` / `renderSkinnedInstances`). For creature rest-pose symmetry, 2-bone IK, tails, and rig rules, follow `.agents/skills/procedural-animation/SKILL.md` and `.agents/skills/create-creature/SKILL.md`.
