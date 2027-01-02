# Mesh-to-Preview Rig Parity & Verbatim Locomotion Porting

Load this reference when porting a creature rig from an approved HTML preview (`docs/previews/*_anim_scene.html` / `*_anims.json`) or debugging limb/paw bone mismatches in `assets/models/<name>.obj`.

## 1. Strict Mesh-to-Preview Rig Parity (No Blind IK Constant Tweaking)
- **Measure the `.obj` BEFORE writing IK code:** Print exact vertex bands, segment counts, and connected island bounds (`x/y/z`, `midX`, `midZ`, vertex count) from `assets/models/<name>.obj` first. Never assume rest pivots from memory.
- **Never force an incompatible skeleton onto a static mesh:** Do NOT tweak `pole`, `pawZ`, or `stepTrigger` to force a 2-segment HTML preview animation onto a shorter, pre-bent 3-segment Z-leg `.obj` island. If limb segment count or length differs by `> 15%`, either:
  1. Rebuild the limbs via a reproducible Python script (e.g. `tools/rebuild_rat_stalker_legs.py`) with straight tapered capsules and overlapping spherical shoulder/hip caps buried inside torso fur, preserving head/skull/torso/textures/UVs; OR
  2. Build an honest multi-bone rig matching the mesh's true segments.
- **Watch out for `union-find` island welding:** Two touching capsules at a joint (`MID`) weld into **one** connected island during `MeshValidator` position welding. Always print the post-rebuild island table and classify leg shafts explicitly (e.g. `isLegShaft`), splitting weights cleanly across `kneeY ± 0.04 m`.
- **Dedicated flat-to-ground paw+claw bones:** Never weld horizontal claws rigidly to a tilted shin bone (it acts like a lever arm, tilting or stabbing claws into the floor). Assign each paw+claw assembly to its own dedicated bone (e.g. `12..15` inside `MODEL_SKIN_BONES = 16`, keeping `MAX_SKIN_BATCH = 12` so std140 UBO stays `12 480 <= 16 384` bytes OpenGL 3.3 Core minimum), anchored to `actualAnkle = kneeWorld + shinDir * L2` with pure yaw on stance (gentle pitch only when lifted in swing).

## 2. Verbatim Porting of Preview Locomotion (No Twitching Baby Steps)
- When porting from an approved HTML preview (`docs/previews/*_anim_scene.html` / `*_anims.json`), port **every** locomotion constant verbatim, scaled only by `meshLimbLen / previewLimbLen`:
  - `stepTriggerDist` (e.g. `0.54 m * 0.80 = 0.43 m` for walk — never shrink to `~0.22 m`, which produces twitching steps in place!)
  - `swingDur` (`0.38 s` walk), `liftH` (`0.12 m`), `predictTime = swingDur * 1.08`
  - Asymmetric `leadExtra` (front reaches farther ahead than hind, e.g. `+0.20 m` / `+0.06 m`)
  - Exact lateral beat ordering (`HL -> FL -> HR -> FR` for walk)
  - Hard world-space stance pin (`paw.worldPos = paw.lockedPos`, `0.000 m` slip)
- Always measure `distFromIdeal` from pure `REST_LOCAL` to `lockedPos` — **never** double-count `strideLead` inside the trigger distance.
- Clamp `pawTarget` against `(L1 + L2) * 0.99f` and anchor the paw bone strictly at `actualAnkle` so ankle gaps are mathematically impossible even at peak gallop extension.
