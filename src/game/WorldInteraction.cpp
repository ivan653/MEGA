#include "game/GameWorld.hpp"
#include "core/Rng.hpp"
#include <algorithm>
#include <cmath>

namespace mega {

float GameWorld::raycastWorld(const Vec3& origin, const Vec3& dir, float maxDist,
                              Vec3* outNormal, bool sightOnly) const {
    // 3D Amanatides-Woo DDA voxel traversal
    int x = static_cast<int>(std::floor(origin.x));
    int y = static_cast<int>(std::floor(origin.y));
    int z = static_cast<int>(std::floor(origin.z));

    int stepX = (dir.x > 0.0f) ? 1 : (dir.x < 0.0f ? -1 : 0);
    int stepY = (dir.y > 0.0f) ? 1 : (dir.y < 0.0f ? -1 : 0);
    int stepZ = (dir.z > 0.0f) ? 1 : (dir.z < 0.0f ? -1 : 0);

    float tDeltaX = (stepX != 0) ? std::abs(1.0f / dir.x) : 1e30f;
    float tDeltaY = (stepY != 0) ? std::abs(1.0f / dir.y) : 1e30f;
    float tDeltaZ = (stepZ != 0) ? std::abs(1.0f / dir.z) : 1e30f;

    float tMaxX = (stepX > 0) ? (std::floor(origin.x) + 1.0f - origin.x) * tDeltaX
                              : (origin.x - std::floor(origin.x)) * tDeltaX;
    float tMaxY = (stepY > 0) ? (std::floor(origin.y) + 1.0f - origin.y) * tDeltaY
                              : (origin.y - std::floor(origin.y)) * tDeltaY;
    float tMaxZ = (stepZ > 0) ? (std::floor(origin.z) + 1.0f - origin.z) * tDeltaZ
                              : (origin.z - std::floor(origin.z)) * tDeltaZ;
    if (stepX == 0) tMaxX = 1e30f;
    if (stepY == 0) tMaxY = 1e30f;
    if (stepZ == 0) tMaxZ = 1e30f;

    float bestT = maxDist;
    Vec3 bestN{0.0f, 1.0f, 0.0f};
    float t = 0.0f;
    int lastAxis = 1;
    for (int i = 0; i < 256 && t < maxDist; ++i) {
        Cell cell = map.world.getCell(x, y, z);
        if (sightOnly ? cell.isOpaque() : cell.isSolid()) {
            bestT = t;
            if (lastAxis == 0) bestN = {static_cast<float>(-stepX), 0.0f, 0.0f};
            else if (lastAxis == 1) bestN = {0.0f, static_cast<float>(-stepY), 0.0f};
            else bestN = {0.0f, 0.0f, static_cast<float>(-stepZ)};
            break;
        }
        if (tMaxX < tMaxY && tMaxX < tMaxZ) {
            t = tMaxX;
            tMaxX += tDeltaX;
            x += stepX;
            lastAxis = 0;
        } else if (tMaxY < tMaxZ) {
            t = tMaxY;
            tMaxY += tDeltaY;
            y += stepY;
            lastAxis = 1;
        } else {
            t = tMaxZ;
            tMaxZ += tDeltaZ;
            z += stepZ;
            lastAxis = 2;
        }
    }

    // Also test against 3D solid props (locker walls, cabinets, crates, tables, shelves)
    Vec3 endPt = origin + dir * bestT;
    AABB rayBounds{
        {std::min(origin.x, endPt.x) - 0.05f, std::min(origin.y, endPt.y) - 0.05f, std::min(origin.z, endPt.z) - 0.05f},
        {std::max(origin.x, endPt.x) + 0.05f, std::max(origin.y, endPt.y) + 0.05f, std::max(origin.z, endPt.z) + 0.05f}
    };
    if (sightOnly) {
        for (const auto& p : map.world.props()) {
            if (!p.collidable || p.material == BlockType::Glass) continue;
            if (!rayBounds.intersects(p.box)) continue;
            float pt = 0.0f;
            Vec3 pn{};
            if (rayIntersectAABB(origin, dir, p.box, bestT, pt, &pn)) {
                if (pt < bestT) {
                    bestT = pt;
                    bestN = pn;
                }
            }
        }
    } else {
        for (const auto& pc : map.world.propColliders()) {
            if (!rayBounds.intersects(pc)) continue;
            float pt = 0.0f;
            Vec3 pn{};
            if (rayIntersectAABB(origin, dir, pc, bestT, pt, &pn)) {
                if (pt < bestT) {
                    bestT = pt;
                    bestN = pn;
                }
            }
        }
    }
    if (outNormal) *outNormal = bestN;
    return bestT;
}

void GameWorld::updateDoorsAndMinigames(float dt, AudioEngine& audio) {
    // Update hinged door physics (Amnesia-style inertia, friction creaking & realistic collision sounds!)
    for (auto& d : doors) {
        if (std::abs(d.angularVel) < 1e-4f) continue;
        float prevAngle = d.angle;
        float prevVel = d.angularVel;
        float nextAngle = clampf(d.angle + d.angularVel * dt, 0.0f, d.maxAngle);
        d.angle = nextAngle;

        // Check if swinging vertical door leaf collides with any solid WorldGrid wall block (skip for floor hatches)
        bool hitWall = false;
        Vec3 impactPos = d.hingePos + Vec3{0.0f, 0.25f, 0.0f};
        if (!d.isHatch) {
            float y = d.currentYaw();
            Vec3 dir{std::cos(y), 0.0f, -std::sin(y)};
            impactPos = d.hingePos + dir * (d.width * 0.85f) + Vec3{0.0f, d.height * 0.5f, 0.0f};
            for (float frac : {0.42f, 0.70f, 0.94f}) {
                Vec3 p = d.hingePos + dir * (d.width * frac);
                int ix = static_cast<int>(std::floor(p.x));
                int iz = static_cast<int>(std::floor(p.z));
                int iyLow = static_cast<int>(std::floor(d.hingePos.y + 0.35f));
                int iyHigh = static_cast<int>(std::floor(d.hingePos.y + d.height - 0.25f));
                if (map.world.getCell(ix, iyLow, iz).isSolid() ||
                    map.world.getCell(ix, iyHigh, iz).isSolid()) {
                    hitWall = true;
                    impactPos = p + Vec3{0.0f, d.height * 0.5f, 0.0f};
                    break;
                }
            }
        }

        // Physical hinge friction creaking proportional to angular movement
        float speedAbs = std::abs(prevVel);
        if (!hitWall && speedAbs > 0.14f) {
            d.creakAccum += speedAbs * dt;
            float creakThresh = d.isCabinet ? 0.34f : 0.25f;
            if (d.creakAccum >= creakThresh) {
                d.creakAccum -= creakThresh;
                Vec3 hingeMid = d.hingePos + Vec3{0.0f, d.height * 0.5f, 0.0f};
                float cVol = clampf(speedAbs * 0.26f, 0.16f, 0.92f);
                float speedParam = clampf(speedAbs / 4.2f, 0.1f, 1.0f);
                float doorMassParam = d.isCabinet ? 0.0f : 1.0f;
                audio.play3D(SoundId::DoorCreak, hingeMid, cVol, speedParam, doorMassParam);
                emitAcousticStimulus(hingeMid, d.isCabinet ? 8.0f : 13.0f, cVol, AcousticStimulusKind::DoorCreak);
            }
        }

        if (hitWall) {
            d.angle = prevAngle;
            d.angularVel = 0.0f;
            if (speedAbs > 0.30f) {
                float impVol = clampf(speedAbs / 3.8f, 0.22f, 1.0f);
                audio.play3D(SoundId::DoorImpact, impactPos, impVol, d.isCabinet ? 0.0f : 1.0f, 1.0f);
            }
        } else {
            bool slammedClosed = (prevAngle > 0.02f && d.angle <= 0.0f);
            bool hitHingeStop  = (prevAngle < d.maxAngle - 0.02f && d.angle >= d.maxAngle);
            if (slammedClosed || hitHingeStop) {
                if (speedAbs > 0.35f) {
                    float impVol = clampf(speedAbs / 4.0f, 0.20f, 0.95f);
                    audio.play3D(SoundId::DoorImpact, impactPos, impVol, d.isCabinet ? 0.0f : 1.0f,
                                 slammedClosed ? 0.75f : 0.45f);
                }
                d.angularVel = 0.0f;
            }
            d.angularVel *= std::exp(-6.5f * dt);
        }
    }

    // Update lockpick minigame physics in real time
    if (lockpick.active) {
        lockpick.update(dt, audio);
        if (lockpick.targetDoorIdx >= 0 && lockpick.targetDoorIdx < static_cast<int>(doors.size())) {
            auto& d = doors[lockpick.targetDoorIdx];
            if (d.locked && d.lockBreakSeed != lockpick.breakRngState) {
                d.lockBreakSeed = lockpick.breakRngState;
                if (d.linkedDoorIdx >= 0 && d.linkedDoorIdx < static_cast<int>(doors.size())) {
                    doors[d.linkedDoorIdx].lockBreakSeed = d.lockBreakSeed;
                }
            }
        }
        if (lockpick.pickSnappedJustNow) {
            lockpick.pickSnappedJustNow = false;
            if (lockpick.targetDoorIdx >= 0 && lockpick.targetDoorIdx < static_cast<int>(doors.size())) {
                auto& d = doors[lockpick.targetDoorIdx];
                d.lockBreakSeed = lockpick.breakRngState;
                if (d.linkedDoorIdx >= 0 && d.linkedDoorIdx < static_cast<int>(doors.size())) {
                    doors[d.linkedDoorIdx].lockBreakSeed = d.lockBreakSeed;
                }
            }
            if (hasHeldItem && heldItemType == ItemType::Lockpick) {
                hasHeldItem = false;
            } else {
                int lpId = backpack.findFirstAccessible(ItemType::Lockpick);
                if (lpId < 0) {
                    for (const auto& it : backpack.items) {
                        if (it.type == ItemType::Lockpick) { lpId = it.id; break; }
                    }
                }
                if (lpId >= 0) backpack.removeById(lpId);
                else inventory.lockpicks = std::max(0, inventory.lockpicks - 1);
            }
            syncInventoryCounts();
            if (inventory.lockpicks <= 0) {
                hudNoticeText = "OUT OF LOCKPICKS";
                hudNoticeTimer = 2.2f;
                lockpick.close();
            } else {
                hudNoticeText = "LOCKPICK SNAPPED - REPLACING";
                hudNoticeTimer = 1.5f;
            }
        } else if (lockpick.unlockedJustNow) {
            if (lockpick.targetDoorIdx >= 0 && lockpick.targetDoorIdx < static_cast<int>(doors.size())) {
                auto& d = doors[lockpick.targetDoorIdx];
                d.locked = false; // Stays unlocked permanently
                d.angularVel = 2.4f;
                // Double-door cabinets share 1 lock: unlocking one leaf unlocks both!
                if (d.linkedDoorIdx >= 0 && d.linkedDoorIdx < static_cast<int>(doors.size())) {
                    doors[d.linkedDoorIdx].locked = false;
                    doors[d.linkedDoorIdx].angularVel = 2.1f;
                }
            }
            lockpick.unlockedJustNow = false;
            lockpick.close();
        }
    }

    // Update sewer wall moss-scraping minigame in real time + emit 3D falling moss particles!
    if (mossMinigame.active) {
        mossMinigame.update(dt, audio);
        if (mossMinigame.cellsScrapedThisTick > 0 && mossMinigame.hasWorldPos) {
            Rng pRng(baseSeed ^ static_cast<uint64_t>(mossMinigame.remainingMossCells * 2654435761ULL + particles.size() * 97ULL));
            int count = std::min(5, (mossMinigame.cellsScrapedThisTick + 1) / 2);
            for (int k = 0; k < count; ++k) {
                Vec3 n = mossMinigame.patchNormal;
                Vec3 tang{-n.z, 0.0f, n.x};
                Vec3 spawnP = mossMinigame.patchWorldPos
                            + n * 0.06f
                            + tang * ((pRng.nextFloat() - 0.5f) * 0.42f)
                            + Vec3{0.0f, (pRng.nextFloat() - 0.5f) * 0.35f, 0.0f};
                Particle pt;
                pt.pos = spawnP;
                pt.vel = n * (0.25f + pRng.nextFloat() * 0.45f)
                       + tang * ((pRng.nextFloat() - 0.5f) * 0.6f)
                       + Vec3{0.0f, -0.35f, 0.0f};
                pt.life = 0.75f + pRng.nextFloat() * 0.45f;
                pt.color = {0.28f + pRng.nextFloat() * 0.14f, 0.62f + pRng.nextFloat() * 0.22f, 0.22f};
                pt.size = 0.045f + pRng.nextFloat() * 0.035f;
                pt.gravity = 6.8f;
                pt.sprite = SpriteType::WaterDrop; // Crisp solid square pixel particle!
                particles.push_back(pt);
            }
        }
        if (mossMinigame.completedJustNow) {
            if (mossMinigame.mode == ScrapeMode::ButcherRat) {
                if (mossMinigame.targetCreatureIdx >= 0 &&
                    mossMinigame.targetCreatureIdx < static_cast<int>(creatures.size())) {
                    creatures[mossMinigame.targetCreatureIdx].harvested = true;
                }
                if (mossMinigame.targetWorldItemIdx >= 0 &&
                    mossMinigame.targetWorldItemIdx < static_cast<int>(worldItems.size())) {
                    worldItems[mossMinigame.targetWorldItemIdx].pickedUp = true;
                }
                // Yield 3 pieces of 3x2x2 RatMeat!
                int packedMeat = 0;
                for (int m = 0; m < 3; ++m) {
                    if (backpack.tryAutoAdd(ItemType::RatMeat, 100) >= 0) {
                        packedMeat++;
                    } else {
                        worldItems.push_back({player.position, ItemType::RatMeat, false,
                                              map.currentRegX, map.currentRegZ, {}, 100});
                    }
                }
                hudNoticeText = (packedMeat == 3) ? "BUTCHERED: 3X RAT MEAT (3X2X2)"
                                                  : "BUTCHERED: 3X MEAT (PACK FULL -> DROPPED)";
                hudNoticeTimer = 2.4f;
            } else if (mossMinigame.mode == ScrapeMode::ButcherStag) {
                if (mossMinigame.targetStagIdx >= 0 &&
                    mossMinigame.targetStagIdx < static_cast<int>(saberStags.size())) {
                    saberStags[mossMinigame.targetStagIdx].harvested = true;
                }
                int meatCount = std::max(1, settings.saberStagButcherMeatCount);
                int packedMeat = 0;
                for (int m = 0; m < meatCount; ++m) {
                    if (backpack.tryAutoAdd(ItemType::RatMeat, 100) >= 0) {
                        packedMeat++;
                    } else {
                        worldItems.push_back({player.position, ItemType::RatMeat, false,
                                              map.currentRegX, map.currentRegZ, {}, 100});
                    }
                }
                hudNoticeText = (packedMeat == meatCount)
                                    ? "BUTCHERED STAG: 6X MEAT"
                                    : "BUTCHERED STAG: 6X MEAT (PACK FULL -> DROPPED)";
                hudNoticeTimer = 2.4f;
            } else {
                if (mossMinigame.targetMossIdx >= 0 && mossMinigame.targetMossIdx < static_cast<int>(mossPatches.size())) {
                    mossPatches[mossMinigame.targetMossIdx].scraped = true;
                }
                // Add harvested 2x1x2 Moss into 3D backpack (or hand / floor if full)
                if (backpack.tryAutoAdd(ItemType::Moss, 0) >= 0) {
                    hudNoticeText = "HARVESTED MOSS (2X1X2)";
                    hudNoticeTimer = 2.0f;
                } else if (!hasHeldItem) {
                    hasHeldItem = true;
                    heldPlaceMode = false;
                    heldItemType = ItemType::Moss;
                    heldItemOrient = {};
                    heldItemDurability = 0;
                    resetHeldConsumableState(false);
                    hudNoticeText = "BACKPACK FULL - MOSS IN HAND";
                    hudNoticeTimer = 2.0f;
                } else {
                    worldItems.push_back({player.position, ItemType::Moss, false,
                                          map.currentRegX, map.currentRegZ, {}, 0});
                    hudNoticeText = "BACKPACK FULL - MOSS DROPPED";
                    hudNoticeTimer = 2.0f;
                }
            }
            syncInventoryCounts();
            audio.play(SoundId::Pickup, 0.9f);
            mossMinigame.completedJustNow = false;
            mossMinigame.close();
        }
    }
}

bool GameWorld::playerHasKnifeForMoss() const {
    if (hasHeldItem && heldItemType == ItemType::Knife) return true;
    return backpack.findFirstAccessible(ItemType::Knife) >= 0;
}

void GameWorld::updateHover() {
    hoveredDoorIdx = -1;
    hoveredItemIdx = -1;
    hoveredMossIdx = -1;
    hoveredValveIdx = -1;
    hoveredCreatureIdx = -1;
    hoveredStagIdx = -1;
    Vec3 orig = player.eyePosition();
    Vec3 dir = player.forwardDir();
    float wallT = raycastWorld(orig, dir, 2.7f);
    float bestT = wallT;

    // Check doors first so closed cabinet door blocks grabbing items behind it
    for (size_t i = 0; i < doors.size(); ++i) {
        float t = 0.0f;
        if (rayIntersectAABB(orig, dir, doors[i].worldBounds(), bestT, t)) {
            bestT = t;
            hoveredDoorIdx = static_cast<int>(i);
            hoveredItemIdx = -1;
            hoveredMossIdx = -1;
            hoveredCreatureIdx = -1;
        }
    }

    for (size_t i = 0; i < worldItems.size(); ++i) {
        if (worldItems[i].pickedUp) continue;
        AABB itemBox = worldItems[i].worldBounds();
        // Slight generous pad so tiny lockpicks/batteries are comfortable to target
        itemBox.min -= Vec3{0.04f, 0.02f, 0.04f};
        itemBox.max += Vec3{0.04f, 0.04f, 0.04f};
        float t = 0.0f;
        if (rayIntersectAABB(orig, dir, itemBox, bestT, t)) {
            bestT = t;
            hoveredItemIdx = static_cast<int>(i);
            hoveredDoorIdx = -1;
            hoveredMossIdx = -1;
            hoveredCreatureIdx = -1;
        }
    }

    for (size_t i = 0; i < creatures.size(); ++i) {
        if (creatures[i].harvested || creatures[i].state == RatState::InsideBurrow) continue;
        float t = 0.0f;
        if (rayIntersectAABB(orig, dir, creatures[i].worldBounds(), bestT, t)) {
            bestT = t;
            hoveredCreatureIdx = static_cast<int>(i);
            hoveredStagIdx = -1;
            hoveredItemIdx = -1;
            hoveredDoorIdx = -1;
            hoveredMossIdx = -1;
        }
    }

    for (size_t i = 0; i < saberStags.size(); ++i) {
        if (saberStags[i].harvested) continue;
        float t = 0.0f;
        if (rayIntersectAABB(orig, dir, saberStags[i].worldBounds(), bestT, t)) {
            bestT = t;
            hoveredStagIdx = static_cast<int>(i);
            hoveredCreatureIdx = -1;
            hoveredItemIdx = -1;
            hoveredDoorIdx = -1;
            hoveredMossIdx = -1;
        }
    }

    float mossLimitT = std::min(2.7f, bestT + 0.08f);
    for (size_t i = 0; i < mossPatches.size(); ++i) {
        if (mossPatches[i].scraped) continue;
        float t = 0.0f;
        if (rayIntersectAABB(orig, dir, mossPatches[i].worldBounds(), mossLimitT, t)) {
            if (hoveredDoorIdx < 0 && hoveredItemIdx < 0 && hoveredCreatureIdx < 0 && hoveredStagIdx < 0) {
                mossLimitT = t;
                hoveredMossIdx = static_cast<int>(i);
            }
        }
    }

    for (size_t i = 0; i < pipeHazards.size(); ++i) {
        if (!pipeHazards[i].hasValve) continue;
        float t = 0.0f;
        if (rayIntersectAABB(orig, dir, pipeHazards[i].valveBounds(), bestT, t)) {
            bestT = t;
            hoveredValveIdx = static_cast<int>(i);
            hoveredDoorIdx = -1;
            hoveredItemIdx = -1;
            hoveredMossIdx = -1;
            hoveredCreatureIdx = -1;
            hoveredStagIdx = -1;
        }
    }

    updateSurfaceCrafting();
}

bool GameWorld::beginInteract(AudioEngine& audio, bool quickToggle) {
    updateHover();
    if (hoveredValveIdx >= 0 && hoveredValveIdx < static_cast<int>(pipeHazards.size())) {
        return togglePipeValve(hoveredValveIdx, audio);
    }
    if (hoveredItemIdx >= 0 && hoveredItemIdx < static_cast<int>(worldItems.size())) {
        auto& it = worldItems[hoveredItemIdx];
        // If holding Knife and LMB-clicking a RatCarcass on the ground -> open Butcher Rat minigame!
        if (!quickToggle && it.type == ItemType::RatCarcass && hasHeldItem && heldItemType == ItemType::Knife) {
            Vec3 norm{0.0f, 1.0f, 0.0f};
            uint64_t seed = baseSeed ^ static_cast<uint64_t>(hoveredItemIdx * 997 + 17);
            mossMinigame.open(-1, seed, &it.pos, &norm, ScrapeMode::ButcherRat);
            mossMinigame.targetWorldItemIdx = hoveredItemIdx;
            return true;
        }
        // Auto-place picked up item into the 6x8x4 3D backpack or rear 2x30x6 strap slot!
        int placedId = backpack.tryAutoAdd(it.type, it.durability);
        if (placedId >= 0) {
            it.pickedUp = true;
            if (it.type == ItemType::Flashlight && !inventory.hasFlashlight) {
                inventory.flashlightBattery = settings.maxBattery;
            }
            syncInventoryCounts();
            audio.play3D(SoundId::Pickup, it.pos, 0.9f);
            hoveredItemIdx = -1;
            return true;
        }
        // Backpack is full: take into hand if hands are free!
        if (!hasHeldItem) {
            it.pickedUp = true;
            hasHeldItem = true;
            heldPlaceMode = false;
            heldItemType = it.type;
            heldItemOrient = it.orient;
            heldItemDurability = it.durability;
            resetHeldConsumableState(true);
            if (it.type == ItemType::Flashlight && !inventory.hasFlashlight) {
                inventory.flashlightBattery = settings.maxBattery;
            }
            syncInventoryCounts();
            audio.play3D(SoundId::Pickup, it.pos, 0.9f);
            hudNoticeText = "BACKPACK FULL - IN HAND";
            hudNoticeTimer = 1.8f;
            hoveredItemIdx = -1;
            return true;
        }
        hudNoticeText = "BACKPACK AND HANDS FULL";
        hudNoticeTimer = 1.8f;
        return true;
    }
    if (hoveredDoorIdx >= 0 && hoveredDoorIdx < static_cast<int>(doors.size())) {
        auto& d = doors[hoveredDoorIdx];
        Vec3 lockPos = d.hingePos + Vec3{0.0f, d.isHatch ? 0.05f : d.height * 0.5f, 0.0f};
        if (d.locked) {
            if (inventory.lockpicks <= 0) {
                audio.play3D(SoundId::DoorImpact, lockPos, 0.35f, d.isCabinet ? 0.0f : 1.0f, 0.35f);
                hudNoticeText = "NEED LOCKPICK";
                hudNoticeTimer = 1.8f;
                return true;
            }
            float bChance = d.isExitDoor ? 0.0f : settings.lockpickBreakChance;
            if (d.lockBreakSeed == 0ULL) {
                d.lockBreakSeed = d.lockSeed ^ 0xB7E151628AED2A6BULL;
            }
            lockpick.open(hoveredDoorIdx, d.lockSeed, bChance, &lockPos, d.lockBreakSeed);
            return true;
        }
        if (d.isHatch && quickToggle) {
            // Press E on a floor hatch -> smoothly swing all the way open or closed!
            d.angularVel = (d.angle < 0.75f) ? 6.5f : -6.5f;
            return true;
        }
        grabbedDoorIdx = hoveredDoorIdx;
        return true;
    }
    if (hoveredCreatureIdx >= 0 && hoveredCreatureIdx < static_cast<int>(creatures.size())) {
        auto& cr = creatures[hoveredCreatureIdx];
        if (cr.state == RatState::Dead && !cr.harvested) {
            // Holding Knife + LMB -> open Butcher Rat minigame (yields 3x 3x2x2 RatMeat)!
            if (!quickToggle && hasHeldItem && heldItemType == ItemType::Knife) {
                Vec3 norm{0.0f, 1.0f, 0.0f};
                uint64_t seed = baseSeed ^ static_cast<uint64_t>(hoveredCreatureIdx * 1337 + 42);
                mossMinigame.open(-1, seed, &cr.pos, &norm, ScrapeMode::ButcherRat);
                mossMinigame.targetCreatureIdx = hoveredCreatureIdx;
                return true;
            }
            // Otherwise attach RatCarcass (4x20x2) to the rear 2x30x6 backpack strap slot!
            if (backpack.tryAutoAdd(ItemType::RatCarcass, 0) >= 0) {
                cr.harvested = true;
                syncInventoryCounts();
                audio.play3D(SoundId::Pickup, cr.pos, 0.9f);
                hudNoticeText = "STRAPPED RAT TO BACKPACK REAR";
                hudNoticeTimer = 2.0f;
                hoveredCreatureIdx = -1;
                return true;
            }
            if (!hasHeldItem) {
                cr.harvested = true;
                hasHeldItem = true;
                heldPlaceMode = false;
                heldItemType = ItemType::RatCarcass;
                heldItemOrient = {};
                heldItemDurability = 0;
                resetHeldConsumableState(false);
                syncInventoryCounts();
                audio.play3D(SoundId::Pickup, cr.pos, 0.9f);
                hoveredCreatureIdx = -1;
                return true;
            }
            hudNoticeText = "BACKPACK REAR SLOT FULL";
            hudNoticeTimer = 1.8f;
            return true;
        }
        return false;
    }
    if (hoveredStagIdx >= 0 && hoveredStagIdx < static_cast<int>(saberStags.size())) {
        auto& st = saberStags[hoveredStagIdx];
        if (st.state == StagState::Dead && !st.harvested) {
            if (hasHeldItem && heldItemType == ItemType::Knife) {
                Vec3 norm{0.0f, 1.0f, 0.0f};
                uint64_t seed = baseSeed ^ static_cast<uint64_t>(st.entityId * 4099 + 91);
                mossMinigame.open(-1, seed, &st.pos, &norm, ScrapeMode::ButcherStag);
                mossMinigame.targetStagIdx = hoveredStagIdx;
                return true;
            }
            hudNoticeText = "NEED KNIFE IN HAND TO BUTCHER STAG";
            hudNoticeTimer = 1.8f;
            audio.play(SoundId::DoorImpact, 0.25f, 0.0f, 0.3f);
            return true;
        }
        return false;
    }
    if (hoveredMossIdx >= 0 && hoveredMossIdx < static_cast<int>(mossPatches.size()) &&
        !mossPatches[hoveredMossIdx].scraped) {
        if (!playerHasKnifeForMoss()) {
            hudNoticeText = "NEED KNIFE TO SCRAPE MOSS";
            hudNoticeTimer = 1.8f;
            audio.play(SoundId::DoorImpact, 0.25f, 0.0f, 0.3f);
            return true;
        }
        const auto& mp = mossPatches[hoveredMossIdx];
        Vec3 norm{static_cast<float>(mp.normalX), 0.0f, static_cast<float>(mp.normalZ)};
        mossMinigame.open(hoveredMossIdx, mp.seed, &mp.pos, &norm);
        return true;
    }
    return false;
}

void GameWorld::dragGrabbedDoor(float mouseDx, float mouseDy) {
    if (grabbedDoorIdx < 0 || grabbedDoorIdx >= static_cast<int>(doors.size())) return;
    auto& d = doors[grabbedDoorIdx];
    if (d.isHatch) {
        float pull = (-mouseDy) * 0.025f;
        d.angularVel = clampf(d.angularVel + pull * 8.5f, -5.8f, 5.8f);
        return;
    }
    float y = d.currentYaw();
    Vec3 swingDir = Vec3{-std::sin(y), 0.0f, -std::cos(y)} * d.openSign;
    Vec3 mouseWorldMove = player.rightDir() * mouseDx + player.forwardDir() * (-mouseDy);
    float pull = dot(mouseWorldMove, swingDir) * 0.018f;
    d.angularVel = clampf(d.angularVel + pull * 8.5f, -5.5f, 5.5f);
}

void GameWorld::endInteract() {
    grabbedDoorIdx = -1;
}

bool GameWorld::useInventoryItem(ItemType type, AudioEngine& audio) {
    // Allow consuming from hand first, else from an UNBLOCKED slot in the 3D backpack!
    auto consumeOne = [&]() -> bool {
        if (hasHeldItem && heldItemType == type) {
            hasHeldItem = false;
            syncInventoryCounts();
            return true;
        }
        int id = backpack.findFirstAccessible(type);
        if (id >= 0) {
            backpack.removeById(id);
            syncInventoryCounts();
            return true;
        }
        if (backpack.countType(type) > 0) {
            hudNoticeText = "BLOCKED ABOVE - MOVE TOP ITEMS";
            hudNoticeTimer = 1.8f;
            return false;
        }
        // Fallback for tests that manipulate legacy inventory counts directly without backpack
        if (type == ItemType::Battery && inventory.batteries > 0) { inventory.batteries--; return true; }
        if (type == ItemType::Food && inventory.food > 0) { inventory.food--; return true; }
        if (type == ItemType::Water && inventory.water > 0) { inventory.water--; return true; }
        return false;
    };

    switch (type) {
        case ItemType::Battery:
            if (inventory.hasFlashlight && inventory.flashlightBattery < settings.maxBattery - 0.5f && consumeOne()) {
                inventory.flashlightBattery = std::min(settings.maxBattery,
                                                       inventory.flashlightBattery + settings.batteryRestore);
                audio.play(SoundId::Pickup, 0.7f);
                return true;
            }
            return false;
        case ItemType::Food:
            if (hunger < settings.maxHunger - 0.5f && consumeOne()) {
                hunger = std::min(settings.maxHunger, hunger + settings.foodRestore);
                audio.play(SoundId::Pickup, 0.7f);
                return true;
            }
            return false;
        case ItemType::Water:
            if (thirst < settings.maxThirst - 0.5f && consumeOne()) {
                thirst = std::min(settings.maxThirst, thirst + settings.waterRestore);
                audio.play(SoundId::Pickup, 0.7f);
                return true;
            }
            return false;
        default:
            return false;
    }
}

} // namespace mega
