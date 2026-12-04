---
trigger: glob
globs: "src/game/**"
---
# Systemic Gameplay, Inventory & AI Contracts

- **Fixed simulation loop:** Single-threaded `FIXED_DT = 1/60` simulation in `GameWorld::update`. Tune all balance, spawn, and timing values via `GameSettings` (`Config.hpp`), never hardcoded magic numbers.
- **Sensory AI perception:**
  - **Line-of-sight:** AI vision must raycast to un-leaned `Player::detectionEyePosition()`, while the camera renders from wall-clamped `Player::eyePosition()`. Leaning/peeking around corners must never alert enemies.
  - **Acoustic coupling:** Movement noise (non-crouched footsteps, jumps, impacts) propagates through `AudioEngine` / world occlusion and alerts nearby AI on compatible elevation bands.
  - **Scalable AI performance:** Gate distant AI behind a sleep radius, throttle expensive `raycastWorld` perception checks after fast `distanceSq` pre-filters, and cache per-entity grid cell walkability. Bind entities to world coordinates (e.g. `homeBurrowPos`), never raw vector indices.
- **Physicalized inventory & crafting (`Backpack3D`, `CELL_SIZE = 0.05f`):**
  - Items occupy discrete `(X, Y, Z)` 5 cm grid cells with 90° rotations, gravity support, and physical top-blocking (`isBlockedFromAbove`).
  - Tall items (`>= BACK_MIN_HEIGHT`) strap into the rear spine slot (`inBackSlot`); `tryAutoAdd` packs same-type items in vertical columns to preserve top access.
  - Surface crafting and world-grid placement operate directly on physical 3D items in the world/backpack rather than abstract 2D menus.
- **Diegetic interactions & minigames:** Doors, cabinets, and hatches use physical hinge/angular dynamics; lockpicking (`LockpickMinigame`) and knife scraping/butchering (`MossMinigame` with `ScrapeMode`) couple directly to world coordinates, 3D particle feedback, and inventory items.
- **Rain World-style procedural creature kinematics:**
  - **Physics-driven spine & tail chains:** Represent multi-segmented creatures as coupled world-space node chains (head, chest/torso, pelvis/hips, tail links) constrained by distance/angular springs (Verlet or critically damped spring-damper) so bodies bend organically through tunnels, corners, and ledges without baked animations.
  - **Dynamic foot placement & velocity-driven gaits:** Trigger paw/foot steps from center-of-mass velocity, trailing distance behind hip/shoulder, and lateral turn tension rather than fixed sine timers; raycast (`raycastWorld`) or query world geometry along movement/wall normals to plant feet on real surfaces, and feed touchdown impulses back into torso/pelvis spring-dampers.
  - **State-distinct gait & burrow patterns + ragdoll:** Provide distinct marker patterns for walking (diagonal trot + sniffing pauses), running (bounding gallop), emerging from burrows (head scan -> limb pull -> pelvis/tail), entering burrows (dive -> scramble -> tail tuck), and multi-node ragdoll physics on death colliding with voxels, props, doors, and floor items.
  - **Clamped angular turn rate:** Strictly cap maximum `yaw` turn rate (`rad/s`, e.g., `~4.2 rad/s` roaming, `~8.5 rad/s` fleeing) and scale forward speed (`turnArcScale`) during sharp turns so models arc naturally without snapping, moonwalking, or distorting `bodyRoll` and limb markers.
  - **Furniture & object obstacle avoidance:** Gather local `PropBox`es, `HingeDoor`s, `WorldItem`s, and ground backpacks; combine multi-whisker ray-fan steering (with side hysteresis), local sub-cell A* when fleeing, and an anti-stuck watchdog so creatures never ignore furniture or get stuck.
