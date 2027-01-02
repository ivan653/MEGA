#include "game/GameWorld.hpp"
#include "core/Rng.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <random>

namespace mega {

void GameWorld::startNewRun(uint64_t seed) {
    baseSeed = seed;
    depth = 1;
    health = settings.maxHealth;
    hunger = settings.maxHunger;
    thirst = settings.maxThirst;
    energy = settings.maxEnergy;
    oxygen = 100.0f;
    ammo = 48;
    kills = 0;
    inventory = Inventory{};
    backpack.clear();
    backpackMode = BackpackMode::OnBack;
    backpackViewYaw = 0.0f;
    backpackViewPitch = 0.0f;
    hasHeldItem = false;
    heldPlaceMode = false;
    heldItemDurability = 0;
    meleeSwingTimer = 0.0f;
    meleeCooldown = 0.0f;
    consumeLmbHeld = false;
    consumePendingRestore = 0.0f;
    resetHeldConsumableState(false);
    draggingItem = false;
    dragItemDurability = 0;
    dragOriginBackpackId = -1;
    dragFromWorld = false;
    hoveredBackpackItemId = -1;
    hoveredBackpackBlocked = false;
    hoveredGroundedBackpack = false;
    placementPreview = GhostPreviewState{};
    availableCrafts.clear();
    lockpick.close();
    mossMinigame.close();
    flashlightOn = false;
    inventoryOpen = false;
    hoveredDoorIdx = -1;
    hoveredItemIdx = -1;
    hoveredMossIdx = -1;
    hoveredCreatureIdx = -1;
    hoveredStagIdx = -1;
    grabbedDoorIdx = -1;
    playerAnim = PlayerAnimState{};
    playerStepDist = 0.0f;
    playerWasGrounded = true;
    prevPlayerVelY = 0.0f;
    playerNoiseTimer = 0.0f;
    playerNoiseRadius = 0.0f;
    burrowRespawns.clear();
    hudNoticeTimer = 0.0f;
    hudNoticeText.clear();
    weapon = WeaponType::Bolter;
    gameOver = false;
    damageFlash = 0.0f;
    generateLevel(seed);
}

void GameWorld::generateLevel(uint64_t seed) {
    map = MegaGenerator::generate(seed, settings);
    player.position = map.spawnPos;
    player.velocity = {0.0f, 0.0f, 0.0f};
    player.yaw = -PI * 0.5f; // Face West toward the table with Flashlight, Batteries & Lockpicks
    player.pitch = 0.0f;
    player.grounded = true;
    player.crouched = false;
    player.currentHeight = cfg::PLAYER_HEIGHT;
    player.currentEyeY = cfg::PLAYER_EYE_Y;
    player.leanAmount = 0.0f;
    player.currentLeanOffset = 0.0f;
    worldStreamChanged = true;

    enemies.clear();
    doors.clear();
    worldItems.clear();
    mossPatches.clear();
    pipeHazards.clear();
    acousticStimuli.clear();
    creatures.clear();
    hoveredValveIdx = -1;
    playerInGasCloud = false;
    playerInSteamMaskZone = false;
    playerBleeding = false;
    playerBleedFlashTimer = 0.0f;
    playerCoughTimer = 0.0f;
    playerSteamBurnTimer = 0.0f;
    oxygen = 100.0f;
    saberStags.clear();
    ratStalkers.clear();
    spawnedStagRegions.clear();
    nextStagEntityId = 1;
    burrowRespawns.clear();
    pickups.clear();

    // Starter Room specimen/doors apply only to built-in UtilityComplex biome
    if (!map.isCustomTileSet && map.activeBiome != BiomeType::Downtown) {
        const float dx = map.spawnPos.x - 58.0f;
        const float dz = map.spawnPos.z - 58.2f;
        // Starter Room specimen of the 3D Horned Rat (1 grid square = 5cm scale!) in SW corner for immediate inspection!
        {
            WorldCreature starterRat;
            starterRat.pos = {56.45f + dx, 1.0f, 59.55f + dz};
            starterRat.yaw = 2.35f;
            starterRat.floorY = 1.0f;
            starterRat.state = RatState::Roaming;
            starterRat.initMarkersFromPose();
            creatures.push_back(starterRat);
        }
    projectiles.clear();
    particles.clear();

    // 1) 2-meter Metal Exit Door leading East out of starter room into adjacent vertical artery
    // Locked with a 0%-break-chance lockpick cylinder
    HingeDoor exitDoor;
    exitDoor.hingePos = {61.05f + dx, 1.0f, 58.0f + dz};
    exitDoor.width = 1.0f;
    exitDoor.height = 2.0f;
    exitDoor.thickness = 0.09f;
    exitDoor.closedYaw = -PI * 0.5f; // +X rotated by -PI/2 lies along +Z
    exitDoor.openSign = 1.0f;        // Swings outward into corridor (+X)
    exitDoor.maxAngle = 1.85f;
    exitDoor.isCabinet = false;
    exitDoor.isExitDoor = true;
    exitDoor.locked = true;
    exitDoor.lockSeed = seed ^ 0xE17D00BULL;
    doors.push_back(exitDoor);

    // 2) Double Hinged Cabinet Doors on the Food/Water cabinet against the North wall
    HingeDoor cabLeft;
    cabLeft.hingePos = {57.36f + dx, 1.04f, 56.05f + dz};
    cabLeft.width = 0.635f;
    cabLeft.height = 1.76f;
    cabLeft.thickness = 0.05f;
    cabLeft.closedYaw = 0.0f;        // Extends along +X
    cabLeft.openSign = -1.0f;        // Swings open into room (+Z)
    cabLeft.maxAngle = 1.85f;
    cabLeft.isCabinet = true;
    int cabLeftIdx = static_cast<int>(doors.size());
    doors.push_back(cabLeft);

    HingeDoor cabRight;
    cabRight.hingePos = {58.64f + dx, 1.04f, 56.05f + dz};
    cabRight.width = 0.635f;
    cabRight.height = 1.76f;
    cabRight.thickness = 0.05f;
    cabRight.closedYaw = PI;         // Extends along -X
    cabRight.openSign = 1.0f;        // Swings open into room (+Z)
    cabRight.maxAngle = 1.85f;
    cabRight.isCabinet = true;
    cabRight.linkedDoorIdx = cabLeftIdx;
    int cabRightIdx = static_cast<int>(doors.size());
    doors[cabLeftIdx].linkedDoorIdx = cabRightIdx;
    doors.push_back(cabRight);

    // 3) Starter Room Items on West Table
    worldItems.push_back({{55.65f + dx, 1.84f, 58.38f + dz}, ItemType::Flashlight, false, 0, 0, {}});
    worldItems.push_back({{55.55f + dx, 1.84f, 57.35f + dz}, ItemType::Battery, false, 0, 0, {}});
    worldItems.push_back({{55.78f + dx, 1.84f, 57.50f + dz}, ItemType::Battery, false, 0, 0, {}});
    worldItems.push_back({{55.56f + dx, 1.84f, 57.82f + dz}, ItemType::Lockpick, false, 0, 0, {}});
    worldItems.push_back({{55.76f + dx, 1.84f, 57.94f + dz}, ItemType::Lockpick, false, 0, 0, {}});
    worldItems.push_back({{55.58f + dx, 1.84f, 58.08f + dz}, ItemType::Lockpick, false, 0, 0, {}});

    // 4) Starter Room Items inside North Cabinet (Food on y=2.16, Water on y=1.64, full 100% remaining!)
    worldItems.push_back({{57.78f + dx, 2.16f, 55.55f + dz}, ItemType::Food, false, 0, 0, {}, 100});
    worldItems.push_back({{58.22f + dx, 2.16f, 55.55f + dz}, ItemType::Food, false, 0, 0, {}, 100});
    worldItems.push_back({{57.78f + dx, 1.64f, 55.55f + dz}, ItemType::Water, false, 0, 0, {}, 100});
    worldItems.push_back({{58.22f + dx, 1.64f, 55.55f + dz}, ItemType::Water, false, 0, 0, {}, 100});
    } // end if (!map.isCustomTileSet && map.activeBiome != BiomeType::Downtown)

    syncLockersFromMap();
    spawnRobotsInLoadedRegions();
    spawnSaberStagsInLoadedRegions();
    spawnRatStalkersInLoadedRegions();
    playerAnim = PlayerAnimState{};
    updatePlayerAnimation(0.0f, player.position, false);
}

void GameWorld::fireWeapon(AudioEngine& audio) {
    if (gameOver || fireCooldown > 0.0f) return;

    int cost = (weapon == WeaponType::Bolter) ? 1 : 2;
    if (ammo < cost) return;
    ammo -= cost;

    fireCooldown = (weapon == WeaponType::Bolter) ? 0.18f : 0.62f;
    audio.play(weapon == WeaponType::Bolter ? SoundId::ShootBolter : SoundId::ShootShotgun);

    int pellets = (weapon == WeaponType::Bolter) ? 1 : 6;
    float spread = (weapon == WeaponType::Bolter) ? 0.012f : 0.075f;
    float damage = (weapon == WeaponType::Bolter) ? 22.0f : 14.0f;

    Vec3 origin = player.eyePosition();
    Vec3 fwd = player.forwardDir();
    Vec3 right = player.rightDir();
    Vec3 up = cross(right, fwd);

    Rng rng(static_cast<uint64_t>(ammo * 7919 + kills * 101 + origin.x * 100));

    for (int p = 0; p < pellets; ++p) {
        float sx = (rng.nextFloat() - 0.5f) * 2.0f * spread;
        float sy = (rng.nextFloat() - 0.5f) * 2.0f * spread;
        Vec3 dir = normalize(fwd + right * sx + up * sy);
        float wallDist = raycastWorld(origin, dir, 80.0f);

        Enemy* hitEnemy = nullptr;
        WorldCreature* hitRat = nullptr;
        SaberStag* hitStag = nullptr;
        RatStalker* hitStalker = nullptr;
        float bestT = wallDist;

        for (auto& e : enemies) {
            if (!e.alive) continue;
            Vec3 center = {e.pos.x, e.pos.y + e.height * 0.5f, e.pos.z};
            Vec3 oc = center - origin;
            float proj = dot(oc, dir);
            if (proj <= 0.0f || proj >= bestT) continue;
            Vec3 closest = origin + dir * proj;
            float dx = closest.x - center.x;
            float dz = closest.z - center.z;
            float dy = closest.y - center.y;
            if (dx * dx + dz * dz <= e.radius * e.radius * 1.6f &&
                std::abs(dy) <= e.height * 0.58f) {
                bestT = proj;
                hitEnemy = &e;
            }
        }

        for (auto& cr : creatures) {
            if (cr.harvested || cr.state == RatState::InsideBurrow) continue;
            float tHit = 0.0f;
            if (rayIntersectAABB(origin, dir, cr.worldBounds(), bestT, tHit)) {
                bestT = tHit;
                hitEnemy = nullptr;
                hitRat = &cr;
                hitStag = nullptr;
            }
        }

        for (auto& st : saberStags) {
            if (st.harvested) continue;
            float tHit = 0.0f;
            if (rayIntersectAABB(origin, dir, st.worldBounds(), bestT, tHit)) {
                bestT = tHit;
                hitEnemy = nullptr;
                hitRat = nullptr;
                hitStag = &st;
                hitStalker = nullptr;
            }
        }

        for (auto& rs : ratStalkers) {
            if (rs.state == RatStalkerState::Dead) continue;
            float tHit = 0.0f;
            if (rayIntersectAABB(origin, dir, rs.worldBounds(), bestT, tHit)) {
                bestT = tHit;
                hitEnemy = nullptr;
                hitRat = nullptr;
                hitStag = nullptr;
                hitStalker = &rs;
            }
        }

        Vec3 hitPos = origin + dir * bestT;
        for (int s = 0; s < 3; ++s) {
            particles.push_back({
                hitPos,
                {(rng.nextFloat() - 0.5f) * 4.0f, rng.nextFloat() * 3.0f, (rng.nextFloat() - 0.5f) * 4.0f},
                0.22f,
                (hitEnemy || hitRat || hitStag || hitStalker) ? Vec3{1.0f, 0.25f, 0.2f} : Vec3{1.0f, 0.85f, 0.3f}
            });
        }

        if (hitEnemy) {
            hitEnemy->hp -= damage;
            hitEnemy->hurtFlash = 0.12f;
            hitEnemy->alerted = true;
            audio.play(SoundId::HitEnemy);
            if (hitEnemy->hp <= 0.0f) {
                hitEnemy->alive = false;
                kills++;
            }
        } else if (hitRat) {
            if (hitRat->state == RatState::Dead && hitRat->ragdoll.active) {
                hitRat->ragdoll.settled = false;
                hitRat->ragdoll.settleTimer = 0.0f;
                for (auto& n : hitRat->ragdoll.nodes) {
                    n.vel += dir * 3.2f + Vec3{0.0f, 1.4f, 0.0f};
                }
                hitRat->ragdoll.rollVel += 4.5f;
            } else if (hitRat->state != RatState::Dead) {
                hitRat->hp -= damage;
                audio.play3D(SoundId::RatSqueal, hitRat->pos, 0.85f, 0.6f, 0.5f);
                if (hitRat->hp <= 0.0f) {
                    killRatWithRagdoll(*hitRat, dir, 4.6f, 2.2f, 7.5f);
                } else {
                    hitRat->state = RatState::Fleeing;
                    hitRat->stateTimer = 0.0f;
                }
            }
        } else if (hitStag) {
            if (hitStag->state == StagState::Dead && hitStag->ragdoll.active) {
                hitStag->ragdoll.settled = false;
                hitStag->ragdoll.settleTimer = 0.0f;
                for (auto& n : hitStag->ragdoll.nodes) {
                    n.vel += dir * 2.2f + Vec3{0.0f, 0.9f, 0.0f};
                }
            } else if (hitStag->state != StagState::Dead) {
                audio.play(SoundId::HitEnemy);
                damageSaberStag(*hitStag, damage, dir, player.position, audio);
            }
        } else if (hitStalker) {
            audio.play(SoundId::HitEnemy);
            damageRatStalker(*hitStalker, damage, dir, player.position, audio);
        }
    }
}

uint64_t GameWorld::nextRunSeed() const {
    if (!settings.useRandomSeed) {
        return settings.fixedSeed;
    }
    std::random_device rd;
    uint64_t now = static_cast<uint64_t>(std::chrono::high_resolution_clock::now().time_since_epoch().count());
    uint64_t s = (static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd()) ^ now ^ (baseSeed * 6364136223846793005ULL + 1442695040888963407ULL);
    return (s == 0) ? 0x4D4547410001ULL : s;
}

BiomeType GameWorld::currentBiome() const {
    return (player.position.y < -1.5f) ? BiomeType::CorrosionSewers : BiomeType::UtilityComplex;
}

const char* GameWorld::currentBiomeName() const {
    return getBiomePalette(currentBiome()).name;
}

void GameWorld::update(const PlayerInput& input, bool firePressed, float dt, AudioEngine& audio) {
    if (gameOver) return;

    if (fireCooldown > 0.0f) fireCooldown -= dt;
    if (meleeSwingTimer > 0.0f) meleeSwingTimer = std::max(0.0f, meleeSwingTimer - dt);
    if (meleeCooldown > 0.0f) meleeCooldown = std::max(0.0f, meleeCooldown - dt);
    if (damageFlash > 0.0f) damageFlash = std::max(0.0f, damageFlash - dt * 2.5f);
    if (hudNoticeTimer > 0.0f) hudNoticeTimer = std::max(0.0f, hudNoticeTimer - dt);

    // Collect closed/partially closed door colliders near player (for player physics) and within sound range
    std::vector<AABB> playerDoorColliders;
    std::vector<AABB> audioDoorColliders;
    float maxAudioDistSq = settings.soundMaxDist * settings.soundMaxDist;
    for (const auto& d : doors) {
        if (d.angle < 0.85f) {
            float distSq = lengthSq(d.hingePos - player.position);
            if (distSq <= 16.0f) {
                playerDoorColliders.push_back(d.worldBounds());
            }
            if (distSq <= maxAudioDistSq) {
                audioDoorColliders.push_back(d.worldBounds());
            }
        }
    }

    // Update 3D acoustic listener & obstacle snapshot for spatial audio + echo
    audio.setListener(player.eyePosition(), player.forwardDir(), player.rightDir(),
                      &map.world, audioDoorColliders);

    // Stamina/Energy & Thirst gating for sprint & jump (bypassed in God Mode / Noclip)
    PlayerInput modInput = input;
    if (godNoclip) modInput.noclip = true;
    if (modInput.crouch || player.crouched) modInput.sprint = false;
    bool tryingSprint = modInput.sprint && (std::abs(modInput.moveForward) > 0.1f || std::abs(modInput.moveRight) > 0.1f);
    if (!godMode && !modInput.noclip) {
        if (thirst <= 1.0f || energy <= 2.0f) {
            modInput.sprint = false;
            tryingSprint = false;
        }
        if (modInput.jump && energy < settings.energyJumpCost * 0.8f) {
            modInput.jump = false;
        }
    }
    bool didJump = modInput.jump && player.grounded && !modInput.noclip;

    // Build active ladder volumes (only active if floor hatch is open OR player is already inside shaft below!)
    std::vector<AABB> activeLadderVolumes;
    activeLadderVolumes.reserve(map.ladders.size());
    for (const auto& lad : map.ladders) {
        bool blockedByClosedHatch = false;
        if (player.position.y >= lad.topY - 0.18f) {
            for (const auto& d : doors) {
                if (d.isHatch && d.angle < 0.85f) {
                    if (d.worldBounds().intersects(lad.climbBox)) {
                        blockedByClosedHatch = true;
                        break;
                    }
                }
            }
        }
        if (!blockedByClosedHatch) {
            activeLadderVolumes.push_back(lad.climbBox);
        }
    }

    Vec3 prevPlayerPos = player.position;
    prevPlayerVelY = player.velocity.y;
    player.update(modInput, map.world, dt, playerDoorColliders,
                  settings.moveSpeed * godSpeedMult, settings.sprintMult, settings.jumpSpeed,
                  activeLadderVolumes);

    // Realistic player footsteps on floor, landing & metallic ladder rungs (muted while flying in Noclip)
    if (playerNoiseTimer > 0.0f) {
        playerNoiseTimer = std::max(0.0f, playerNoiseTimer - dt);
        if (playerNoiseTimer <= 0.0f) playerNoiseRadius = 0.0f;
    }
    if (player.onLadder && !modInput.noclip) {
        float climbDelta = std::abs(player.position.y - prevPlayerPos.y);
        playerStepDist += climbDelta;
        if (playerStepDist >= 0.42f) {
            playerStepDist -= 0.42f;
            float jitter = std::fmod(std::abs(player.position.y * 11.3f), 1.0f);
            audio.play(SoundId::PlayerStep, 0.55f, jitter, 0.65f);
        }
    } else if (player.grounded && !modInput.noclip) {
        if (!playerWasGrounded && prevPlayerVelY < -2.4f) {
            float landVol = clampf((-prevPlayerVelY - 2.0f) / 7.5f, 0.35f, 1.0f);
            audio.play(SoundId::PlayerStep, landVol, 0.25f, 0.9f);
            playerStepDist = 0.0f;
            if (!player.crouched) {
                float mask = querySteamAcousticMasking(player.position);
                playerNoisePos = player.position;
                playerNoiseRadius = 15.0f * (1.0f - mask);
                playerNoiseTimer = 0.45f;
                emitAcousticStimulus(player.position, 15.0f, 0.80f, AcousticStimulusKind::Footstep);
            }
        } else {
            float stepDelta = std::hypot(player.position.x - prevPlayerPos.x,
                                         player.position.z - prevPlayerPos.z);
            // Uncrouched walking/sprinting produces audible sound for fauna; crouching is silent,
            // and nearby active steam leaks mask footsteps!
            if (stepDelta > 0.004f && !player.crouched) {
                float mask = querySteamAcousticMasking(player.position);
                float baseR = tryingSprint ? 20.0f : 13.0f;
                playerNoisePos = player.position;
                playerNoiseRadius = std::max(playerNoiseRadius, baseR * (1.0f - mask));
                playerNoiseTimer = 0.35f;
            }
            playerStepDist += stepDelta;
            float strideLen = tryingSprint ? 2.15f : (player.crouched ? 1.35f : 1.72f);
            if (playerStepDist >= strideLen) {
                playerStepDist -= strideLen;
                float jitter = std::fmod(std::abs(player.position.x * 13.7f + player.position.z * 7.3f), 1.0f);
                float stepVol = tryingSprint ? 0.95f : (player.crouched ? 0.30f : 0.65f);
                audio.play(SoundId::PlayerStep, stepVol, jitter, tryingSprint ? 1.0f : 0.25f);
                if (!player.crouched) {
                    emitAcousticStimulus(player.position, tryingSprint ? 20.0f : 13.0f,
                                         tryingSprint ? 0.95f : 0.60f, AcousticStimulusKind::Footstep);
                }
            }
        }
    }
    bool playerLandedHard = (!playerWasGrounded && player.grounded && prevPlayerVelY < -1.8f && !modInput.noclip);
    playerWasGrounded = player.grounded;

    // Update Hunger, Thirst, Energy (Stamina) & Flashlight Battery from GameSettings
    if (godMode) {
        health = settings.maxHealth;
        hunger = settings.maxHunger;
        thirst = settings.maxThirst;
        energy = settings.maxEnergy;
        playerBleeding = false;
        inventory.hasFlashlight = true;
        inventory.flashlightBattery = settings.maxBattery;
    } else {
        hunger = std::max(0.0f, hunger - settings.hungerDrainRate * dt);
        thirst = std::max(0.0f, thirst - (tryingSprint ? settings.thirstSprintDrainRate : settings.thirstDrainRate) * dt);

        if (tryingSprint) {
            energy = std::max(0.0f, energy - settings.energySprintDrainRate * dt);
        } else {
            float regenScale = (hunger > settings.maxHunger * 0.15f ? 1.0f : 0.45f) *
                               (thirst > settings.maxThirst * 0.15f ? 1.0f : 0.45f);
            energy = std::min(settings.maxEnergy, energy + settings.energyRegenRate * regenScale * dt);
        }
        if (didJump) {
            energy = std::max(0.0f, energy - settings.energyJumpCost);
        }

        if (hunger <= 0.0f) health -= settings.starvationDamageRate * dt;
        if (thirst <= 0.0f) health -= settings.dehydrationDamageRate * dt;
        if (playerBleeding) {
            health -= settings.playerBleedDamageRate * dt;
            playerBleedFlashTimer -= dt;
            if (playerBleedFlashTimer <= 0.0f) {
                playerBleedFlashTimer = 1.6f;
                damageFlash = std::max(damageFlash, 0.25f);
            }
        }

        if (flashlightOn) {
            if (!inventory.hasFlashlight || inventory.flashlightBattery <= 0.0f) {
                flashlightOn = false;
            } else {
                inventory.flashlightBattery = std::max(0.0f, inventory.flashlightBattery - settings.batteryDrainRate * dt);
                if (inventory.flashlightBattery <= 0.0f) flashlightOn = false;
            }
        }
    }

    // Hinged doors, lockpicking, sewer moss scraping & rat butchering minigames
    updateDoorsAndMinigames(dt, audio);

    // Steam & gas pipe hazards, valve shutoffs & systemic acoustic stimulus bus
    updatePipeHazards(dt, audio);

    // Update hovered interactable object & realistic held food/water consumption
    updateHover();
    updateHeldConsumption(dt, audio);
    if (grabbedDoorIdx >= 0 && grabbedDoorIdx < static_cast<int>(doors.size())) {
        if (length(doors[grabbedDoorIdx].hingePos - player.eyePosition()) > 3.2f) {
            grabbedDoorIdx = -1;
        }
    }

    // Infinite map streaming check as player moves across regions
    int rx = WorldGrid::floorDiv(static_cast<int>(std::floor(player.position.x)), cfg::REGION_SIZE);
    int rz = WorldGrid::floorDiv(static_cast<int>(std::floor(player.position.z)), cfg::REGION_SIZE);
    if (rx != map.currentRegX || rz != map.currentRegZ) {
        if (MegaGenerator::updateInfiniteStream(map, player.position, settings)) {
            worldStreamChanged = true;
            syncLockersFromMap();
            spawnRobotsInLoadedRegions();
            spawnSaberStagsInLoadedRegions();
            spawnRatStalkersInLoadedRegions();
        }
    }

    if (firePressed) {
        fireWeapon(audio);
    }

    // Pickups
    for (auto& p : pickups) {
        if (p.collected) continue;
        if (lengthSq(p.pos - player.position) < 1.35f * 1.35f) {
            p.collected = true;
            audio.play(SoundId::Pickup);
            switch (p.kind) {
                case SpriteType::PickupMedkit: health = std::min(100.0f, health + 28.0f); break;
                case SpriteType::PickupOxygen: oxygen = std::min(100.0f, oxygen + 38.0f); break;
                case SpriteType::PickupAmmo:   ammo += 16; break;
                case SpriteType::PickupEnergy: energy = std::min(100.0f, energy + 45.0f); break;
                default: break;
            }
        }
    }

    // Exit beacon check -> descend deeper into megastructure
    if (lengthSq(map.exitPos - player.position) < 1.8f * 1.8f) {
        depth++;
        audio.play(SoundId::LevelDescend);
        generateLevel(baseSeed + static_cast<uint64_t>(depth) * 7919ULL);
        return;
    }

    // Robot Enemies AI & procedural 2-foot kinematics
    updateRobots(dt, audio);

    // Projectiles
    for (auto& pr : projectiles) {
        pr.life -= dt;
        pr.pos += pr.vel * dt;
        int ix = static_cast<int>(std::floor(pr.pos.x));
        int iy = static_cast<int>(std::floor(pr.pos.y));
        int iz = static_cast<int>(std::floor(pr.pos.z));
        if (map.world.getCell(ix, iy, iz).isOpaque()) {
            pr.life = 0.0f;
            continue;
        }
        if (!pr.fromPlayer && lengthSq(pr.pos - player.detectionEyePosition()) < 0.55f * 0.55f) {
            health -= pr.damage;
            damageFlash = 0.6f;
            pr.life = 0.0f;
            audio.play(SoundId::PlayerHurt);
        }
    }
    projectiles.erase(
        std::remove_if(projectiles.begin(), projectiles.end(),
                       [](const Projectile& p) { return p.life <= 0.0f; }),
        projectiles.end());

    // Particles
    for (auto& pt : particles) {
        pt.life -= dt;
        pt.vel.y -= pt.gravity * dt;
        pt.pos += pt.vel * dt;
    }
    particles.erase(
        std::remove_if(particles.begin(), particles.end(),
                       [](const Particle& p) { return p.life <= 0.0f; }),
        particles.end());

    // Horned Rat ecology, burrow respawns, ragdolls & 4-paw IK stepping
    updateRatEcology(dt, audio);

    // Saber Stag sewer predator ecology, dominance, hunting, sleep/stealth & 4-leg IK
    updateSaberStags(dt, audio);

    // UtilityComplex solitary blind RatStalker predator ecology & 4-paw IK
    updateRatStalkers(dt, audio);

    // Procedural 13-bone player locomotion & hand IK
    updatePlayerAnimation(dt, prevPlayerPos, playerLandedHard);

    if (health <= 0.0f) {
        health = 0.0f;
        gameOver = true;
    }
}

} // namespace mega
