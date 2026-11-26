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
