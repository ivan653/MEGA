---
name: procedural-animation
description: Standards for gap-free GPU-skinned procedural locomotion, 4-limb soft-knee IK, terrain slope adaptation, prop grabbing, rig parity, and mandatory live-sim GL verification.
---

# Procedural Creature Animation & Rigging Standards

For mesh-to-preview rig parity, `rat_stalker`-style limb rebuilding, flat-paw UBO limits, and verbatim locomotion porting constants, read [references/rig-parity-and-porting.md](references/rig-parity-and-porting.md).

## 1. Continuous Mesh & GPU Skinning
- **Single-mesh LBS:** Weld trunk, neck, head, limbs, hands, and feet into a continuous mesh driven by `worldBone * inverseRigid(bindBone)`.
- **Socket embedding & 3-ring joints:** Embed shoulder/hip rings deep inside torso/pelvis (`0.85 → 0.45 → 0.95`), use 3-ring knee/elbow joints (`0.78 / 0.50 / 0.22`). Include sculpted hands/feet with dedicated flat-to-ground paw bones so planted claws never stab the floor.
- **Clamped turn rate:** Cap `yaw` turn rate (`rad/s`) and scale forward speed during sharp turns so models arc naturally without moonwalking or snapping.

## 2. Eliminating Procedural Tells
1. **Foot-driven CoM (`tetherBrake`):** Throttle forward velocity using `maxLegRatio` from grounded stance feet so legs push the body instead of dragging behind.
2. **Predictive lead-foot stepping:** Trigger steps from CoM velocity + lookahead (`speed * 0.40`, or `swingDur * 1.15` along future tangent for fast gaits) so swinging paws land ahead while stance feet stay strictly world-locked (`0.000 m` slip) with heel-lift before toe-off.
3. **Soft-knee 2-bone IK + pelvis drop:** Apply smooth `tanh` compression past ~87% reach; lower pelvis dynamically from horizontal foot spread (`reachDrop`); use consistent splayed `poleVector` (`fwd ± right * 0.22`).
4. **3D AABB obstacle & mid-joint avoidance:** Steer with multi-whisker rays/local A*, push step targets outside collider margins, and nudge IK pole vectors away when knees/elbows would clip.

## 3. Terrain, Prop Grabbing & Secondary Motion
- **Slope transition:** Smoothly blend `quadBlend` (`0 → 1`) onto all-fours 4-limb IK when slope `> 8.5°`, aligning spine pitch to ramp normal.
- **Prop grabbing:** Near vertical props while bipedal, blend nearest arm to `closestSurfacePointOnProp` with subtle torso roll.
- **Aperiodic micro-states:** Replace `sin(t)` sway with CoM-to-stance offset, `fbm1D` noise, damped `Spring1D` dynamics, and gentle speed variation (`~0.88×–1.12×`).
- **Curled tails & ears/horns:** Drive via damped harmonic/Verlet chains; compute curled tail rotations in pelvis-local frame anchored at `restTailRoot` with BFS arc-length weights.

## 4. High-Speed Quadruped Gallop (Hybrid Keyframes + IK)
- Layer procedural world-space foot pinning, path-tangent spine bend, inward turn banking, and Verlet tail follow-through over biological gallop keyframes (`12–24` `Catmull-Rom` frames, true aerial suspension `β ≈ 0.34–0.38`). Validate on figure-8/curved world paths with persistent footprints.
- Avoid traps: never evaluate diagonal pair flags outside the limb loop; never use `lookAhead < swingDur`; never hard-code `airborne < 2`.

## 5. Diegetic Audio
- Ground footsteps in 3D space with concrete slapback echo (`~85 ms`, `1/dist` attenuation) and subtle physical/EM tension cues (Doppler/stereo pan) rather than flat synth swells.

## 6. Mandatory Real-Simulation Verification Gate (Before Claiming "Done")
Every animation change MUST pass all 4 checks in order:
1. **Live simulation telemetry:** Run real `GameWorld::update*(1/60s)` ticks over 120 frames on a cleared floor (`y = 0` solid, `y = 1..4` `Air`). Print `spd`, `pos.z`, and all 4 paw `(z, y)` offsets; verify `spd > 0`, real paw lift (`y > 0.08 m`), and full stride span.
2. **Real OpenGL 3.3 offscreen render:** Render via `ModelRenderer` with a visible `1 m` floor grid; encode `.mp4` + 12-frame PNG contact sheet (`select=not(mod(n\,10)),tile=4x3`).
3. **Frame-by-frame inspection (`read_file`):** Inspect every contact-sheet frame (and extracted frames from any user-uploaded video) for zero joint/ankle gaps, flat grounded stance paws/claws, natural bend directions, and sweeping stride with no sliding or twitching.
4. **Build & tests:** `cmake --build build -j2 && ctest --test-dir build --output-on-failure` (100% pass).

## 7. Anti-Patterns (Never Do)
- **Approving from code/telemetry alone:** Never claim animation work done without inspecting rendered OpenGL 3.3 contact-sheet frames via `read_file`.
- **Disconnected rigid parts / floor-stabbing claws:** Never leave ankle/joint gaps or omit flat-to-ground paw bones.
- **Periodic `sin(t)` sway or foot sliding:** Never drive idle/gait motion with pure `sin(t)` or allow stance feet to drift (`> 0.000 m` slip).
