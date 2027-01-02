---
trigger: glob
globs: "src/game/**"
---
# Systemic Gameplay, Inventory & AI Contracts

- **Fixed loop & config:** Single-threaded `FIXED_DT = 1/60` in `GameWorld::update`. Tune balance/spawn/timing via `GameSettings` (`Config.hpp`), never magic numbers.
- **Sensory AI perception:**
  - Raycast LOS to un-leaned `Player::detectionEyePosition()`, while rendering from wall-clamped `Player::eyePosition()`. Leaning must never alert enemies.
  - Propagate movement noise through `AudioEngine`/occlusion on compatible elevation bands.
  - Gate distant AI behind a sleep radius, throttle `raycastWorld` after `distanceSq` pre-filters, and cache walkability.
- **Physicalized inventory (`Backpack3D`, `CELL_SIZE = 0.05f`):** Discrete `(X, Y, Z)` 5 cm grid with 90° rotations, gravity, and top-blocking (`isBlockedFromAbove`). Tall items (`>= BACK_MIN_HEIGHT`) use `inBackSlot`; `tryAutoAdd` packs same-type columns. Crafting/world placement operate on physical 3D items.
- **Diegetic interactions:** Doors/cabinets/hatches use hinge inertia; `LockpickMinigame` and `MossMinigame` (`ScrapeMode`) couple to world coords, particles, and items.
- **Procedural creatures & kinematics:** When touching creature locomotion, IK, burrows, steering, or ragdolls, follow `.agents/skills/procedural-animation/SKILL.md`.
