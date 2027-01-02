---
name: creature-texturing
description: Select and generate creature UV textures across 8 horror/PS1 styles (T1-T8) with seamless back/occiput UV blending and PS1 rendering standards.
---

# Creature Texturing & Style Selection (`T1`–`T8`)

Ask the user (or apply their chosen style ID `T1`–`T8`) before generating face, torso, and limb UV textures. For copy-paste generation prompts, read **only the selected style** from [references/style-prompts.md](references/style-prompts.md).

## 1. Style Matrix (`T1`–`T8`)

| ID | Style Name | Reference Spirit | Tone |
| :--- | :--- | :--- | :--- |
| **T1** | Photobash / Retouched Photo | *Silent Hill 1 / Cry of Fear / Max Payne* | Cold, "too real" uncanny dread. |
| **T2** | Gouache & Dry-Brush | *Mouthwashing / Disco Elysium / Darkwood* | Tragic, oppressive painterly indie-horror. |
| **T3** | Charcoal, Graphite & Ink | *Fear & Hunger / Dark Sketchbook* | Psychological nightmare sketch in 3D. |
| **T4** | Sculpted Clay / Puppet | *Tool / Coraline / Animatronic Doll* | Dusty, cracked, lifeless puppet. |
| **T5** | Hand-Crafted Pixel Art | *Signalis / Retro Indie PS1* | Sterile 8-shade retro danger. |
| **T6** | Clinical Body-Horror *(default)* | *Scorn / Silent Hill 3 / Beksinski* | Pale waxy skin, veins, dark ichor. |
| **T7** | Visceral Bio-Horror | *The Thing / Resident Evil* | Exposed crimson muscle, tendons, mucus. |
| **T8** | Primitive Biopunk | *MEGA / SOMA / Tetsuo* | Rusted riveted steel plates, staples, wires. |

## 2. Core UV, Fur & PS1 Rules
1. **1:1 edge-to-edge unwrapped UV maps:** Flat front-facing skin wrapping to all borders (no background, no 3D perspective). Eye hollows pitch-black (`#020204`) unless eyes are required.
2. **Back/occiput blending (`aBackUV` + `backMask`):** Never stretch a front texture across the occiput/spine. Map `aUV` across front ~160°, blend (`smoothstep(0.42π, 0.62π, |ang|)`) into seamless tileable `aBackUV` on the back.
3. **OpenGL origin & alpha-cutout fur:** In Python (`PIL`/`numpy`, `y=0` top), call `np.flipud` on directional alpha-cutout assets (e.g. fur cards) so roots sit at `V=0` and tips at `V=1` (flip identically in software rasterizer previews). Prefer **Hybrid 4-layer Fur Shells + ~20° tangential Fur Cards** (`map_d` RGBA cutout) over rigid solid spikes.
4. **PS1 pixelation parity:** Use `GL_NEAREST` (`64×64`–`256×256` effective) with 4×4 Bayer dithering (`~24–30` levels). To match MEGA and Blender identically, downsample to `96×96`, apply 4×4 Bayer dither + quantize, then upscale to `512×512` via `NEAREST`.
5. **Harmonization & mange:** Match `mean RGB`/`std RGB` across `face`, `torso`, and `limbs` to avoid bright seam mismatches. Smooth fur streaks along `V`. For patchy mange, modulate base coat + shell alpha masks with multi-octave tileable noise.
6. **Batching & verification:** Run `image-generator` **1–2 requests at a time** (avoid `HTTP 503`). Compare fur/UV variants via a Python Z-buffer software rasterizer rendering real triangles/UVs/alpha layers.
