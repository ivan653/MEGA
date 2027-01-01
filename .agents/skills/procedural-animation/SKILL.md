---
name: procedural-animation
description: Standards for realistic, gap-free GPU-skinned procedural locomotion, 4-limb soft-knee IK, terrain slope adaptation, prop grabbing, and diegetic audio for MEGA creatures.
---

# Procedural Creature Animation & Rigging Standards

Use this skill when building or prototyping procedural creature locomotion, IK solvers, skeletal rigging, or interactive 3D creature previews in MEGA.

## 1. Continuous Mesh & GPU Skinning (No Floating Segments)
- **Single-mesh Linear Blend Skinning (LBS):** Weld trunk, neck, head, limbs, hands, and feet into a continuous mesh driven by rigid bone transforms (`worldBone * inverseRigid(bindBone)`), avoiding rigid disconnected capsules that leave air gaps during extreme bends.
- **Socket Embedding & 3-Ring Joints:** Embed shoulder and hip rings deep inside the torso/pelvis with smooth weight falloff (`0.85 → 0.45 → 0.95`), and use 3-ring knee/elbow joints (`0.78 / 0.50 / 0.22`) so limbs bend like continuous skin without pinching.
- **Complete Extremities:** Include sculpted palms with articulated fingers and sculpted feet (heel, arch, ball, toes) with ankle pitch for heel-off / heel-strike gait phases.

## 2. Eliminating "Procedural Tells" in Locomotion
1. **Foot-Driven Center of Mass (`tetherBrake`):**
   - Never let the root/CoM outrun grounded stance feet. Compute `maxLegRatio` from grounded feet and throttle forward velocity on turns/slopes so legs push the body rather than dragging behind it.
2. **Predictive Lead-Foot Stepping:**
   - Trigger steps early with velocity lookahead (`lookAhead = speed * 0.40`) so swinging feet land *ahead* of the CoM, while trailing stance feet remain strictly locked in world space (`0` foot sliding) and perform natural heel-lift before toe-off.
3. **Soft-Knee 2-Bone IK + Dynamic Pelvis Drop:**
   - Apply smooth hyperbolic compression (`tanh`) past ~87% limb reach instead of hard-clamping distance (prevents knee/elbow popping).
   - Compute `reachDrop` from horizontal foot spread and lower the pelvis automatically on wide stances or slopes so knees stay naturally bent.
   - Use splayed anatomical pole vectors (`fwd ± right * 0.22`) so knees never flip inward.
4. **3D AABB Obstacle & Mid-Joint Collision Avoidance:**
   - Steer navigation around solid prop AABBs, push step/grab targets outside collider margins, and test intermediate joints (knees/elbows) against colliders—nudging the IK pole vector away if an elbow or knee would clip.

## 3. Terrain Adaptation, Prop Grabbing & Animatronic Personality
- **Automatic Slope Transition:** Sample terrain height ahead and behind the creature; smoothly blend `quadBlend` (`0 → 1`) onto all-fours 4-limb IK crawling when traversing slopes (`> 8.5°`), aligning spine pitch to the ramp normal.
- **Opportunistic Prop Grabbing:** When bipedal and passing vertical props (pillars, poles, parapets), blend the nearest arm to a world-locked surface contact point (`closestSurfacePointOnProp`) with subtle torso roll toward the support, releasing smoothly once passed.
- **Aperiodic Micro-States (No Repetitive Sine Sway):**
  - Replace periodic `sin(t)` swaying with real CoM-to-stance-foot lateral offset, subtle asymmetric step weight, multi-octave value noise (`fbm1D`), critically/lightly damped 2nd-order `Spring1D` dynamics, and gentle behavioral micro-states (`~0.88×–1.12×` speed envelope — avoid wild `0.16×–1.48×` pauses/sprints or cartoon stomping).

## 4. Hybrid Keyframes + Procedural IK (High-Speed Quadruped Gallop)
- **Use authored keyframe curves under procedural IK for running:** Pure threshold-triggered walks struggle to produce believable 80–90 kg gallops. Sample real biological gait footage (e.g. rotary big-cat/bear/dog gallop, `12–24` frames via `Catmull-Rom` splines) for spine flexion/extension, scapula glide, stabilized head height, and `(z, y)` limb trajectories with true aerial suspension (`β ≈ 0.34–0.38` duty factor), then layer procedural world-space foot pinning, path-tangent 3-segment spine bending, inward turn banking, and Verlet tail follow-through on top.
- **Validate on real world curves, not treadmills:** Test locomotion moving freely along figure-8 / circular world paths with persistent footprints (`0.000 m` stance slip) and compare key phases side-by-side against reference GIF/video contact sheets before porting to C++.
- **Common procedural traps to avoid:**
  - Computing diagonal pair flags *outside* the limb loop causes simultaneous 4-paw hopping — always evaluate live limb state inside the loop.
  - Using `lookAhead < swingDur` causes trailing/dragging paws — predict touchdown using `swingDur * 1.15` along the future path tangent (`futYaw`).
  - Hard-coding `airborne < 2` prevents true running suspension phases.

## 5. Diegetic In-Game Audio
- Avoid flat "cinematic" synth swells during normal gameplay. Ground creature audio in 3D space:
  - Physical footsteps with concrete canyon slapback echo (`~85 ms` delay), attenuated by `1 / dist`.
  - Subtle diegetic tension cues (e.g., `S3` EM/radio sensor interference + dry static clicks, or physical tracheal/tendon sounds with stereo pan and Doppler shift).

## 6. Strict Mesh-to-Preview Rig Parity (No Blind IK Constant Tweaking)
- **Measure the `.obj` BEFORE writing IK code:** Print exact vertex bands, segment counts, and connected island bounds (`x/y/z`, `midX`, `midZ`, vertex count) from `assets/models/<name>.obj` first. Never assume rest pivots from memory.
- **Never force an incompatible skeleton onto a static mesh:** Do NOT try to tweak `pole`, `pawZ`, or `stepTrigger` to force a 2-segment HTML preview animation onto a shorter, pre-bent 3-segment Z-leg `.obj` island. If limb segment count or length differs by `> 15%`, either:
  1. Rebuild the limbs via a reproducible Python script (e.g. `tools/rebuild_rat_stalker_legs.py`) with straight tapered capsules and overlapping spherical shoulder/hip caps buried inside torso fur, preserving head/skull/torso/textures/UVs; OR
  2. Build an honest multi-bone rig matching the mesh's true segments.
- **Watch out for `union-find` island welding:** Two touching capsules at a joint (`MID`) weld into **one** connected island during `MeshValidator` position welding. Always print the post-rebuild island table and classify leg shafts explicitly (e.g. `isLegShaft`), splitting weights cleanly across `kneeY ± 0.04 m`.
- **Dedicated flat-to-ground paw+claw bones:** Never weld horizontal claws rigidly to a tilted shin bone (it acts like a lever arm, tilting or stabbing claws into the floor). Assign each paw+claw assembly to its own dedicated bone (e.g. `12..15` inside `MODEL_SKIN_BONES = 16`, keeping `MAX_SKIN_BATCH = 12` so std140 UBO stays `12 480 <= 16 384` bytes OpenGL 3.3 Core minimum), anchored to `actualAnkle = kneeWorld + shinDir * L2` with pure yaw on stance (gentle pitch only when lifted in swing).

## 7. Verbatim Porting of Preview Locomotion (No Twitching Baby Steps)
- When porting from an approved HTML preview (`docs/previews/*_anim_scene.html` / `*_anims.json`), port **every** locomotion constant verbatim, scaled only by `meshLimbLen / previewLimbLen`:
  - `stepTriggerDist` (e.g. `0.54 m * 0.80 = 0.43 m` for walk — never shrink to `~0.22 m`, which produces twitching steps in place!)
  - `swingDur` (`0.38 s` walk), `liftH` (`0.12 m`), `predictTime = swingDur * 1.08`
  - Asymmetric `leadExtra` (front reaches farther ahead than hind, e.g. `+0.20 m` / `+0.06 m`)
  - Exact lateral beat ordering (`HL -> FL -> HR -> FR` for walk)
  - Hard world-space stance pin (`paw.worldPos = paw.lockedPos`, `0.000 m` slip)
- Always measure `distFromIdeal` from pure `REST_LOCAL` to `lockedPos` — **never** double-count `strideLead` inside the trigger distance.
- Clamp `pawTarget` against `(L1 + L2) * 0.99f` and anchor the paw bone strictly at `actualAnkle` so ankle gaps are mathematically impossible even at peak gallop extension.

## 8. Mandatory Real-Simulation Verification Gate (Before Claiming "Done")
Never claim a creature animation is fixed from code inspection, unit tests, or synthetic viewer curves alone. Every animation change MUST pass all 4 checks in order:
1. **Live simulation telemetry:** Drive the creature with real `GameWorld::update*(1/60s)` ticks over 120 frames on a **properly cleared floor** (explicitly set `y = 0` solid AND `y = 1..4` `BlockType::Air` in standalone harnesses so `isWalkable()` is true!). Print `spd`, `pos.z`, and all 4 paw `(z, y)` offsets and verify:
   - `spd > 0` (exact patrol/chase speed — NEVER accept a `spd = 0.00` capture!),
   - real paw lift (`y > 0.08 m`) and full open stride span (`FL - HL >= 1.0 m` on walk).
2. **Real OpenGL 3.3 Core offscreen render with floor grid:** Render via the game's actual `ModelRenderer` with a visible `1 m` `y = floor` grid shader and encode both a playable `.mp4` and a 12-frame PNG contact sheet (`select=not(mod(n\,10)),tile=4x3`).
3. **Frame-by-frame visual inspection (`read_file`):** Inspect EVERY frame of the rendered contact sheet (and extract frames via `ffmpeg` + `transpose` whenever the user uploads a video) checking:
   - Zero gaps at shoulder, hip, pelvis, tail base, elbow, knee, or ankle.
   - Zero floating, detached, or sideways-bent claws; flat floor contact on stance.
   - Natural joint bend directions matching rest pose (`-Z` elbows, `+Z` knees for 2-segment preview rig).
   - Clear sweeping stride across grid tiles (no sliding or twitching in place).
4. **Full build & test suite:** Run `cmake --build build -j2 && ctest --test-dir build --output-on-failure` and confirm 100% pass.
