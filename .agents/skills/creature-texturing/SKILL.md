---
name: creature-texturing
description: Select and generate creature UV textures across 8 established horror/PS1 artistic styles (T1-T8) with seamless back/occiput UV blending and PS1 rendering standards.
---

# Creature Texturing & Style Selection (`T1`–`T8`)

Use this skill whenever designing, generating, or choosing the artistic texturing style for a new mob/creature in MEGA. Ask the user (or apply their chosen style ID `T1`–`T8`) before generating face, torso, and limb UV textures.

## 1. Style Selection Matrix (`T1`–`T8`)

| ID | Style Name | Reference Spirit | Emotional Tone |
| :--- | :--- | :--- | :--- |
| **T1** | **Photobash / Retouched Photo** | *Silent Hill 1 / Cry of Fear / Max Payne* | Cold, "too real" uncanny dread; feels like a once-living human. |
| **T2** | **Gouache & Dry-Brush Painterly** | *Mouthwashing / Disco Elysium / Darkwood* | Tragic, oppressive indie-horror with visible coarse brushstrokes. |
| **T3** | **Charcoal, Graphite & Ink Wash** | *Fear & Hunger / Dark Sketchbook* | Psychological nightmare; feels like a sketch come to life in 3D. |
| **T4** | **Sculpted Clay / Stop-Motion Puppet** | *Tool / Coraline / Animatronic Doll* | Lifeless, dusty, uncanny handmade puppet with thumbprints & cracks. |
| **T5** | **Hand-Crafted Pixel Art** | *Signalis / Retro Indie PS1* | Sterile, alienated, hypnotic retro danger; crisp 8-shade palette. |
| **T6** | **Clinical Body-Horror** *(MEGA default)* | *Scorn / Silent Hill 3 / Beksinski* | Biological alienation without cartoon gore: pale waxy skin, veins, dark ichor. |
| **T7** | **Visceral Bio-Horror** | *The Thing / Resident Evil* | Raw physical revulsion: exposed crimson muscle, wet tendons, mucus, gums. |
| **T8** | **Primitive Biopunk** | *MEGA / SOMA / Tetsuo* | Brutal industrial surgery: rusted riveted steel plates, staples, copper wires. |

---

## 2. Core UV & Generation Rules

1. **Unwrapped 1:1 Edge-to-Edge UV Maps:**
   - Always generate square `1:1` flat front-facing unwrapped UV maps with skin/material wrapping all the way to the canvas edges (no background, no 3D perspective head silhouette).
   - Keep eye hollows/sockets pitch-black (`#020204`) unless the creature's design explicitly requires eyes.
2. **Prevent Back/Occiput Stretching (`aBackUV` + `backMask`):**
   - Never stretch a front-facing face or torso texture across the back of the head or spine.
   - Map `aUV` across the front ~160° (`frontWrap`), and smoothly blend (`backMask = smoothstep(0.42π, 0.62π, |ang|)`) into a seamless tileable `aBackUV` channel using the creature's limb/skin texture on the occiput and back.
3. **PS1 / Retro Rendering Alignment:**
   - Use `GL_NEAREST` texture filtering (at `64×64`–`256×256` effective texel density) paired with 4×4 Bayer ordered dithering (`~24–30` color levels) and height-based volumetric fog.
   - To make PS1 pixelation read identically in **both** MEGA (`GL_NEAREST`) and Blender/external viewers, downsample to `96×96`, apply 4×4 Bayer dithering + quantization, then upscale back to `512×512` using `Image.Resampling.NEAREST`.
4. **Cross-Part Color Harmonization & Mange Variation:**
   - Check per-texture `mean RGB` / `std RGB` across `face`, `torso`, and `limbs` — mathematically match limb/skin luminance and saturation to the muted torso/face palette to avoid bright "raw sausage" seams.
   - Smooth fur streaks along the `V` flow axis (never horizontal bark-like bands). For diseased/patchy fur (mange/ringworm), modulate both the base coat and shell alpha masks with multi-octave tileable value noise exposing raw pale skin + darkened scab borders.
5. **Sequential Generation & Real-3D Verification:**
   - When invoking `image-generator` for multiple textures (face, torso, limbs), run **1–2 requests at a time** to avoid `HTTP 503` capacity errors.
   - When comparing fur/UV variants before final export, prefer a real Python Z-buffer software rasterizer rendering actual triangles, UVs, and alpha-cutout layers (with OpenGL `V = 0` bottom origin) over AI concept images.

---

## 3. Reusable Style Prompt Snippets

### Base UV Composition Block (adapt anatomy per creature)
```text
Generate a square 1:1 flat front-facing unwrapped 3D game UV [face/torso/limb] texture map (edge-to-edge skin wrapping to canvas borders, no background) of [creature anatomy description]:
```

### T1 — Photobash
```text
ARTISTIC TECHNIQUE (T1 Photobash): Late-1990s / early-2000s PS1/GoldSrc photobashed texture (Silent Hill 1 / Cry of Fear / Max Payne style) — looks like a real photograph manually desaturated, contrast-crushed, airbrushed, and slightly compressed/grunged in Photoshop. Cold grey-beige corpse skin, realistic pores, dark bruised sockets, holistic unified photo-retouched game texture feel.
```

### T2 — Gouache & Dry-Brush
```text
ARTISTIC TECHNIQUE (T2 Painterly): Expressive hand-painted gouache and dry-brush oil painting texture (Mouthwashing / Disco Elysium / Darkwood indie horror style). Visible coarse bristle brushstrokes, impasto texture, moody desaturated teal-grey shadows, sickly pale bone-cream highlights, melancholic haunting artistic mood.
```

### T3 — Charcoal & Ink
```text
ARTISTIC TECHNIQUE (T3 Charcoal & Ink): Raw charcoal pencil, dry graphite cross-hatching, and diluted black ink wash on cold rough parchment-grey paper (Fear & Hunger / eerie horror sketchbook style). Stark pale highlights, smudged dark charcoal shading, frantic sketchy fine lines, deeply unsettling psychological nightmare mood.
```

### T4 — Sculpted Clay Puppet
```text
ARTISTIC TECHNIQUE (T4 Clay Puppet): Photographed hand-sculpted polymer clay / papier-mache stop-motion puppet texture (Tool / Coraline / animatronic doll style). Visible sculptor thumbprints, tiny drying cracks in pale grey-white clay, matte dusty plaster finish, rough carved edges, uncanny lifeless puppet dread.
```

### T5 — Hand-Crafted Pixel Art
```text
ARTISTIC TECHNIQUE (T5 Pixel Art): Authentic hand-crafted retro low-resolution pixel art texture (Signalis / classic PS1 indie horror pixel-art style). Deliberate chunky visible pixel clusters, clean manual checkerboard dithering transitions, strictly limited cold muted 8-shade palette, crisp unblurred pixel edges, sterile hypnotic dread.
```

### T6 — Clinical Body-Horror
```text
ARTISTIC TECHNIQUE (T6 Clinical Body-Horror): Surreal anatomical body-horror mixed-media texture (Scorn / Silent Hill 3 / Zdzislaw Beksinski inspired). Pale waxy translucent corpse-grey skin stretched tightly over gaunt bone structure, subtle dark blue-grey subcutaneous veins, fine concentric skin folds, small porous crevices with faint dried dark ichor stains, muted desaturated clinical palette.
```

### T7 — Visceral Bio-Horror
```text
ARTISTIC TECHNIQUE (T7 Visceral Bio-Horror): Saturated, repulsive, hyper-detailed grotesque body-horror (The Thing / Resident Evil style). Strong contrast between sickly pale bruised outer skin and rich wet crimson muscle striations, exposed raw wet gums, pale tendons, glistening mucus/saliva, and visceral internal tissue inside wounds.
```

### T8 — Primitive Biopunk
```text
ARTISTIC TECHNIQUE (T8 Primitive Biopunk): Gritty industrial biopunk / brutalist survival horror (MEGA / SOMA / Tetsuo style). Alternating pale dead human flesh and primitive rusted riveted steel plates bolted into bone with coarse surgical metal staples, torn implant openings exposing corroded metal, dirty copper wires and small tubes, dark oil and blood dripping from seams.
```
