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
  - Replace periodic `sin(t)` swaying with real CoM-to-stance-foot lateral offset, asymmetric left/right step weight, multi-octave value noise (`fbm1D`), underdamped 2nd-order `Spring1D` dynamics, and aperiodic behavioral micro-states (e.g., `STALK_HEAVY`, `PUPPET_SLUMP`, `SCAN_TWITCH`, `HITCH_STRIDE`) with quantized servo head-twitches.

## 4. Diegetic In-Game Audio
- Avoid flat "cinematic" synth swells during normal gameplay. Ground creature audio in 3D space:
  - Physical footsteps with concrete canyon slapback echo (`~85 ms` delay), attenuated by `1 / dist`.
  - Subtle diegetic tension cues (e.g., `S3` EM/radio sensor interference + dry static clicks, or physical tracheal/tendon sounds with stereo pan and Doppler shift).
