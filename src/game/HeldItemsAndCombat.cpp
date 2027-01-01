#include "game/GameWorld.hpp"
#include "core/Rng.hpp"
#include <algorithm>
#include <cmath>

namespace mega {

Mat4 GameWorld::heldItemWorldMatrix() const {
    Vec3 eye = player.eyePosition();
    Vec3 fwd = player.forwardDir();
    Vec3 right = player.rightDir();
    Vec3 up = normalize(cross(right, fwd));

    // Exact right-handed camera-aligned basis: +X = right, +Y = up, +Z = -fwd (toward player)
    Mat4 camRot = Mat4::fromColumns(right, up, -fwd);

    // Organic fixed first-person pose per ItemType (NEVER affected by placement orientation!)
    Vec3 localOff{0.20f, -0.15f, -0.37f}; // (-Z = forward away from camera)
    Mat4 poseRot = Mat4::identity();
    float swingS = (meleeSwingTimer > 0.0f) ? std::sin((meleeSwingTimer / 0.28f) * PI) : 0.0f;

    switch (heldItemType) {
        case ItemType::Flashlight:
            localOff = {0.21f, -0.15f, -0.38f};
            poseRot = Mat4::rotateY(PI - 0.10f) * Mat4::rotateX(0.06f);
            break;
        case ItemType::Battery:
            localOff = {0.19f, -0.14f, -0.35f};
            poseRot = Mat4::rotateY(-0.35f) * Mat4::rotateZ(0.14f) * Mat4::rotateX(-0.15f);
            break;
        case ItemType::Food: {
            // Ration bar angled sideways so player clearly sees the wrapper peeling back & bites shortening the bar!
            float lift = clampf(consumeTilt, 0.0f, 1.0f);
            float openL = clampf(consumeOpenProgress, 0.0f, 1.0f);
            float biteDip = std::sin(consumeBiteImpulse * PI);
            float chewBob = (lift > 0.6f) ? std::sin(consumeBiteTimer * 18.0f) * 0.006f : 0.0f;
            float bring = std::max(openL * 0.35f, lift);
            localOff = {
                0.18f * (1.0f - bring) + 0.065f * bring,
                -0.14f * (1.0f - bring) + (-0.070f + biteDip * 0.018f + chewBob) * bring,
                -0.35f * (1.0f - bring) + (-0.25f + biteDip * 0.032f) * bring
            };
            float rx = -0.18f * (1.0f - bring) + (0.22f + biteDip * 0.18f) * bring;
            float ry = -0.96f * (1.0f - bring) + (-0.78f) * bring;
            float rz = 0.24f * (1.0f - bring) + (0.18f) * bring;
            poseRot = Mat4::rotateY(ry) * Mat4::rotateX(rx) * Mat4::rotateZ(rz);
            break;
        }
        case ItemType::Water: {
            // Bottle sits upright in right hand; lifts when unscrewing, then tilts toward mouth to pour!
            float openL = clampf(consumeOpenProgress, 0.0f, 1.0f);
            float tiltT = clampf(consumeTilt / 1.35f, 0.0f, 1.0f);
            float glugBob = consumePouring ? std::sin(consumeSoundTimer * 15.0f) * 0.008f : 0.0f;
            float lift = std::max(openL * 0.40f, tiltT);
            localOff = {
                0.20f * (1.0f - lift) + 0.035f * lift,
                -0.15f * (1.0f - lift) + (-0.065f + tiltT * 0.025f + glugBob) * lift,
                -0.37f * (1.0f - lift) + (-0.26f + tiltT * 0.03f) * lift
            };
            float rx = -0.06f * (1.0f - tiltT) + consumeTilt;
            float ry = -0.22f * (1.0f - lift) - 0.06f * lift;
            float rz = 0.08f * (1.0f - lift) + 0.05f * tiltT;
            poseRot = Mat4::rotateY(ry) * Mat4::rotateX(rx) * Mat4::rotateZ(rz);
            break;
        }
        case ItemType::Lockpick:
            localOff = {0.17f, -0.13f, -0.35f};
            poseRot = Mat4::rotateY(PI - 0.22f) * Mat4::rotateX(-0.12f) * Mat4::rotateZ(-0.18f);
            break;
        case ItemType::Broom:
        case ItemType::Mop:
        case ItemType::Stick:
        case ItemType::Spear:
            localOff = {
                0.24f - swingS * 0.14f,
                -0.28f - swingS * 0.08f,
                -(0.56f + swingS * 0.28f)
            };
            poseRot = Mat4::rotateX(-0.24f - swingS * 0.95f) * Mat4::rotateZ(0.10f + swingS * 0.35f);
            break;
        case ItemType::Tape:
            localOff = {0.19f, -0.14f, -0.36f};
            poseRot = Mat4::rotateX(0.45f) * Mat4::rotateY(-0.25f) * Mat4::rotateZ(0.15f);
            break;
        case ItemType::Knife:
            localOff = {
                0.21f - swingS * 0.12f,
                -0.14f + swingS * 0.04f,
                -(0.38f + swingS * 0.24f)
            };
            poseRot = Mat4::rotateY(-0.35f) * Mat4::rotateX(-0.30f - swingS * 1.05f) * Mat4::rotateZ(0.12f + swingS * 0.42f);
            break;
        case ItemType::Moss:
            localOff = {0.19f, -0.14f, -0.36f};
            poseRot = Mat4::rotateX(0.32f) * Mat4::rotateY(-0.28f) * Mat4::rotateZ(0.10f);
            break;
        case ItemType::RatCarcass:
            localOff = {0.22f, -0.18f, -0.44f};
            poseRot = Mat4::rotateY(-0.35f) * Mat4::rotateZ(0.25f);
            break;
        case ItemType::RatMeat:
            localOff = {0.19f, -0.14f, -0.36f};
            poseRot = Mat4::rotateX(0.25f) * Mat4::rotateY(-0.30f);
            break;
        case ItemType::Bandage:
            localOff = {0.19f, -0.14f, -0.36f};
            poseRot = Mat4::rotateX(0.30f) * Mat4::rotateY(-0.22f);
            break;
    }

    Vec3 worldPos = eye + right * localOff.x + up * localOff.y - fwd * localOff.z;
    return Mat4::translate(worldPos) * camRot * poseRot;
}

void GameWorld::resetHeldConsumableState(bool initializeFromDurability) {
    consumeCapSpin = 0.0f;
    consumeTilt = 0.0f;
    consumeBiteTimer = 0.0f;
    consumeBiteImpulse = 0.0f;
    consumeDropletTimer = 0.0f;
    consumeSoundTimer = 0.0f;
    consumePouring = false;
    consumePlayedOpenSfx = false;
    if (initializeFromDurability && hasHeldItem &&
        (heldItemType == ItemType::Water || heldItemType == ItemType::Food)) {
        if (heldItemDurability <= 0) heldItemDurability = 100;
        consumeRemaining = clampf(static_cast<float>(heldItemDurability) / 100.0f, 0.02f, 1.0f);
        consumeOpenProgress = (heldItemType == ItemType::Food && consumeRemaining < 0.99f) ? 0.75f : 0.0f;
    } else {
        consumeRemaining = 1.0f;
        consumeOpenProgress = 0.0f;
    }
}

ConsumableVisualState GameWorld::gatherHeldConsumableState() const {
    ConsumableVisualState st;
    if (hasHeldItem && (heldItemType == ItemType::Water || heldItemType == ItemType::Food)) {
        st.fill = consumeRemaining;
        st.openProgress = consumeOpenProgress;
        st.capSpin = consumeCapSpin;
        st.tiltRad = consumeTilt;
        st.biteImpulse = consumeBiteImpulse;
        st.pouring = consumePouring;
    }
    return st;
}

void GameWorld::updateHeldConsumption(float dt, AudioEngine& audio) {
    // Always flush gradual pending hunger recovery smoothly even after swallowing the final bite
    if (consumePendingRestore > 0.0f) {
        float rate = std::max(8.0f, settings.foodRestore * 0.38f);
        float delta = std::min(consumePendingRestore, rate * dt);
        hunger = std::min(settings.maxHunger, hunger + delta);
        consumePendingRestore -= delta;
    }

    if (!hasHeldItem || (heldItemType != ItemType::Water && heldItemType != ItemType::Food)) {
        consumePouring = false;
        return;
    }

    bool canConsume = !heldPlaceMode && backpackMode != BackpackMode::InHands &&
                      !draggingItem && !lockpick.active && grabbedDoorIdx < 0 &&
                      hoveredDoorIdx < 0 && hoveredItemIdx < 0;
    bool active = canConsume && consumeLmbHeld;

    if (heldItemType == ItemType::Water) {
        if (active) {
            if (consumeOpenProgress < 1.0f) {
                if (!consumePlayedOpenSfx) {
                    audio.play(SoundId::BottleCapTwist, 0.85f);
                    consumePlayedOpenSfx = true;
                }
                consumeOpenProgress = std::min(1.0f, consumeOpenProgress + dt * 1.85f);
                consumeCapSpin += dt * 24.0f;
            }
            if (consumeOpenProgress >= 0.90f) {
                // Fuller bottle pours at moderate tilt (~68 deg); emptier bottle tilts steeper (~115 deg)!
                float targetTilt = 1.18f + (1.0f - consumeRemaining) * 0.82f;
                consumeTilt += (targetTilt - consumeTilt) * std::min(1.0f, dt * 6.5f);
                float pourThresh = 0.72f + (1.0f - consumeRemaining) * 0.36f;
                consumePouring = (consumeTilt >= pourThresh && consumeRemaining > 0.001f);

                if (consumePouring) {
                    float drain = std::min(consumeRemaining, dt * 0.30f);
                    consumeRemaining -= drain;
                    heldItemDurability = std::max(1, static_cast<int>(std::round(consumeRemaining * 100.0f)));
                    thirst = std::min(settings.maxThirst, thirst + settings.waterRestore * drain);
                    energy = std::min(settings.maxEnergy, energy + 6.0f * drain);

                    // Emit blue square water droplets streaming downward from the bottle mouth!
                    consumeDropletTimer -= dt;
                    if (consumeDropletTimer <= 0.0f) {
                        consumeDropletTimer = 0.022f;
                        Mat4 hm = heldItemWorldMatrix();
                        Vec3 mouthPos = hm.transformPoint({0.0f, 0.072f, 0.010f});
                        Vec3 fwdHoriz = normalize({player.forwardDir().x, 0.0f, player.forwardDir().z});
                        Rng pRng(baseSeed ^ static_cast<uint64_t>(particles.size() * 7919 + static_cast<int>(consumeRemaining * 10000.0f)));
                        for (int k = 0; k < 2; ++k) {
                            Vec3 vel{
                                -fwdHoriz.x * (0.08f + pRng.nextFloat() * 0.08f) + (pRng.nextFloat() - 0.5f) * 0.10f,
                                -(0.55f + pRng.nextFloat() * 0.35f),
                                -fwdHoriz.z * (0.08f + pRng.nextFloat() * 0.08f) + (pRng.nextFloat() - 0.5f) * 0.10f
                            };
                            particles.push_back({
                                mouthPos,
                                vel,
                                0.24f + pRng.nextFloat() * 0.12f,
                                {0.20f, 0.66f, 1.0f},
                                0.022f,
                                9.8f,
                                SpriteType::WaterDrop
                            });
                        }
                    }

                    // Rhythmic bubbling water sip sound
                    consumeSoundTimer -= dt;
                    if (consumeSoundTimer <= 0.0f) {
                        consumeSoundTimer = 0.40f;
                        audio.play(SoundId::WaterSip, 0.85f);
                    }

                    if (consumeRemaining <= 0.001f) {
                        hasHeldItem = false;
                        heldPlaceMode = false;
                        heldItemDurability = 0;
                        consumeLmbHeld = false;
                        resetHeldConsumableState(false);
                        hudNoticeText = "BOTTLE EMPTY";
                        hudNoticeTimer = 1.6f;
                        syncInventoryCounts();
                    }
                }
            }
        } else {
            consumePouring = false;
            consumeTilt = std::max(0.0f, consumeTilt - dt * 5.2f);
            if (consumeTilt < 0.18f && consumeOpenProgress > 0.0f) {
                consumeOpenProgress = std::max(0.0f, consumeOpenProgress - dt * 2.2f);
                consumeCapSpin -= dt * 24.0f;
                if (consumeOpenProgress <= 0.0f && consumePlayedOpenSfx) {
                    audio.play(SoundId::BottleCapTwist, 0.55f);
                    consumePlayedOpenSfx = false;
                }
            }
        }
    } else if (heldItemType == ItemType::Food) {
        consumeBiteImpulse = std::max(0.0f, consumeBiteImpulse - dt * 3.4f);
        if (active) {
            if (consumeOpenProgress < 1.0f) {
                if (!consumePlayedOpenSfx) {
                    audio.play(SoundId::WrapperOpen, 0.85f);
                    consumePlayedOpenSfx = true;
                }
                consumeOpenProgress = std::min(1.0f, consumeOpenProgress + dt * 2.1f);
                consumeTilt = std::min(1.0f, consumeTilt + dt * 2.8f);
            } else {
                consumeTilt = std::min(1.0f, consumeTilt + dt * 4.5f);
                consumeBiteTimer -= dt;
                if (consumeBiteTimer <= 0.0f && consumeRemaining > 0.001f) {
                    float biteAmt = std::min(consumeRemaining, 0.20f);
                    consumeRemaining -= biteAmt;
                    heldItemDurability = std::max(1, static_cast<int>(std::round(consumeRemaining * 100.0f)));
                    consumePendingRestore += settings.foodRestore * biteAmt;
                    consumeBiteImpulse = 1.0f;
                    consumeBiteTimer = 0.62f;
                    audio.play(SoundId::FoodBite, 0.90f);

                    // Burst fine ration bar crumbs from the bitten front tip!
                    Mat4 hm = heldItemWorldMatrix();
                    float barL = itemBaseGridSize(ItemType::Food).z * Backpack3D::CELL_SIZE * 0.88f;
                    float tipZ = -barL * 0.48f + barL * (0.18f + 0.80f * consumeRemaining);
                    Vec3 bitePos = hm.transformPoint({0.0f, 0.0f, tipZ});
                    Rng pRng(baseSeed ^ static_cast<uint64_t>(particles.size() * 6151 + static_cast<int>(consumeRemaining * 10000.0f)));
                    for (int k = 0; k < 6; ++k) {
                        Vec3 vel{(pRng.nextFloat() - 0.5f) * 0.55f,
                                 0.15f + pRng.nextFloat() * 0.35f,
                                 (pRng.nextFloat() - 0.5f) * 0.55f};
                        particles.push_back({
                            bitePos,
                            vel,
                            0.32f + pRng.nextFloat() * 0.20f,
                            {0.88f, 0.65f, 0.34f},
                            0.020f,
                            7.5f
                        });
                    }

                    if (consumeRemaining <= 0.001f) {
                        hasHeldItem = false;
                        heldPlaceMode = false;
                        heldItemDurability = 0;
                        consumeLmbHeld = false;
                        resetHeldConsumableState(false);
                        hudNoticeText = "RATION FINISHED";
                        hudNoticeTimer = 1.6f;
                        syncInventoryCounts();
                    }
                }
            }
        } else {
            consumeTilt = std::max(0.0f, consumeTilt - dt * 4.5f);
            consumeBiteTimer = std::min(consumeBiteTimer, 0.14f);
            if (consumeRemaining >= 0.999f && consumeOpenProgress > 0.0f) {
                consumeOpenProgress = std::max(0.0f, consumeOpenProgress - dt * 2.0f);
                if (consumeOpenProgress <= 0.0f) consumePlayedOpenSfx = false;
            }
        }
    }
}

bool GameWorld::performMeleeAttack(AudioEngine& audio) {
    if (gameOver || !hasHeldItem || !isMeleeWeapon(heldItemType) || meleeCooldown > 0.0f) return false;

    meleeSwingTimer = 0.28f;
    meleeCooldown = 0.42f;

    float reach = 2.5f;
    float damage = 14.0f;
    switch (heldItemType) {
        case ItemType::Spear: reach = 3.0f; damage = 42.0f; break;
        case ItemType::Knife: reach = 2.0f; damage = 22.0f; break;
        case ItemType::Broom:
        case ItemType::Mop:   reach = 2.6f; damage = 16.0f; break;
        case ItemType::Stick: reach = 2.5f; damage = 14.0f; break;
        default: break;
    }

    Vec3 origin = player.eyePosition();
    Vec3 fwd = player.forwardDir();
    float wallT = raycastWorld(origin, fwd, reach);

    Enemy* hitEnemy = nullptr;
    float bestDist = std::min(wallT, reach);
    for (auto& e : enemies) {
        if (!e.alive) continue;
        Vec3 eCenter{e.pos.x, e.pos.y + e.height * 0.55f, e.pos.z};
        Vec3 toE = eCenter - origin;
        float dist = length(toE);
        if (dist > reach + e.radius || dist < 0.05f) continue;
        Vec3 dirE = toE / dist;
        if (dot(fwd, dirE) < 0.55f) continue;
        float losT = raycastWorld(origin, dirE, dist);
        if (losT >= dist - e.radius - 0.15f && dist < bestDist + e.radius) {
            bestDist = dist;
            hitEnemy = &e;
        }
    }

    bool landedHit = false;
    Rng rng(baseSeed ^ static_cast<uint64_t>(kills * 997 + worldItems.size() * 131 + static_cast<int>(origin.x * 100.0f)));
    if (hitEnemy) {
        landedHit = true;
        hitEnemy->hp -= damage;
        hitEnemy->hurtFlash = 0.18f;
        hitEnemy->alerted = true;
        hitEnemy->aiState = EnemyAIState::Chase;
        hitEnemy->lastSeenPos = player.position;
        audio.play(SoundId::HitEnemy, 1.0f);

        Vec3 hitPos = origin + fwd * std::min(bestDist, reach);
        for (int s = 0; s < 6; ++s) {
            particles.push_back({
                hitPos,
                {(rng.nextFloat() - 0.5f) * 4.5f, rng.nextFloat() * 3.2f, (rng.nextFloat() - 0.5f) * 4.5f},
                0.24f,
                {1.0f, 0.35f, 0.25f}
            });
        }
        if (hitEnemy->hp <= 0.0f) {
            hitEnemy->alive = false;
            kills++;
        }
    } else {
        // Check if melee strike hits a live Horned Rat!
        WorldCreature* hitRat = nullptr;
        float ratBest = std::min(wallT, reach);
        for (auto& cr : creatures) {
            if (cr.harvested || cr.state == RatState::Dead || cr.state == RatState::InsideBurrow) continue;
            Vec3 rCenter{cr.pos.x, cr.pos.y + 0.24f, cr.pos.z};
            Vec3 toR = rCenter - origin;
            float dist = length(toR);
            if (dist > reach + 0.35f || dist < 0.05f) continue;
            Vec3 dirR = toR / dist;
            if (dot(fwd, dirR) < 0.50f) continue;
            if (dist < ratBest + 0.35f) {
                ratBest = dist;
                hitRat = &cr;
            }
        }
        if (hitRat) {
            landedHit = true;
            hitRat->hp -= damage;
            audio.play(SoundId::HitEnemy, 0.85f);
            audio.play3D(SoundId::RatSqueal, hitRat->pos, 0.85f, 0.5f, 0.5f);
            Vec3 hitPos = origin + fwd * std::min(ratBest, reach);
            for (int s = 0; s < 5; ++s) {
                particles.push_back({
                    hitPos,
                    {(rng.nextFloat() - 0.5f) * 3.5f, rng.nextFloat() * 2.5f, (rng.nextFloat() - 0.5f) * 3.5f},
                    0.22f,
                    {0.85f, 0.20f, 0.18f}
                });
            }
            if (hitRat->hp <= 0.0f) {
                killRatWithRagdoll(*hitRat, fwd, 4.0f, 2.1f, 7.0f);
            } else {
                hitRat->state = RatState::Fleeing;
                hitRat->stateTimer = 0.0f;
            }
        } else {
            // Check if melee strike hits a live Saber Stag!
            SaberStag* hitStag = nullptr;
            float stagBest = std::min(wallT, reach);
            for (auto& st : saberStags) {
                if (st.harvested || st.state == StagState::Dead) continue;
                Vec3 sCenter{st.pos.x, st.pos.y + 0.52f, st.pos.z};
                Vec3 toS = sCenter - origin;
                float dist = length(toS);
                if (dist > reach + 0.55f || dist < 0.05f) continue;
                Vec3 dirS = toS / dist;
                if (dot(fwd, dirS) < 0.50f) continue;
                if (dist < stagBest + 0.55f) {
                    stagBest = dist;
                    hitStag = &st;
                }
            }
            if (hitStag) {
                landedHit = true;
                audio.play(SoundId::HitEnemy, 0.95f);
                Vec3 hitPos = origin + fwd * std::min(stagBest, reach);
                for (int s = 0; s < 6; ++s) {
                    particles.push_back({
                        hitPos,
                        {(rng.nextFloat() - 0.5f) * 3.8f, rng.nextFloat() * 2.8f, (rng.nextFloat() - 0.5f) * 3.8f},
                        0.24f,
                        {0.88f, 0.18f, 0.16f}
                    });
                }
                damageSaberStag(*hitStag, damage, fwd, player.position, audio);
            } else {
                // Check if melee strike hits a live UtilityComplex RatStalker!
                RatStalker* hitStalker = nullptr;
                float stalkerBest = std::min(wallT, reach);
                for (auto& rs : ratStalkers) {
                    if (rs.state == RatStalkerState::Dead) continue;
                    Vec3 sCenter{rs.pos.x, rs.pos.y + 0.65f, rs.pos.z};
                    Vec3 toS = sCenter - origin;
                    float dist = length(toS);
                    if (dist > reach + 0.65f || dist < 0.05f) continue;
                    Vec3 dirS = toS / dist;
                    if (dot(fwd, dirS) < 0.50f) continue;
                    if (dist < stalkerBest + 0.65f) {
                        stalkerBest = dist;
                        hitStalker = &rs;
                    }
                }
                if (hitStalker) {
                    landedHit = true;
                    audio.play(SoundId::HitEnemy, 0.95f);
                    Vec3 hitPos = origin + fwd * std::min(stalkerBest, reach);
                    for (int s = 0; s < 6; ++s) {
                        particles.push_back({
                            hitPos,
                            {(rng.nextFloat() - 0.5f) * 3.8f, rng.nextFloat() * 2.8f, (rng.nextFloat() - 0.5f) * 3.8f},
                            0.24f,
                            {0.88f, 0.18f, 0.16f}
                        });
                    }
                    damageRatStalker(*hitStalker, damage, fwd, player.position, audio);
                } else if (wallT < reach * 0.88f) {
                    landedHit = true;
                    Vec3 hitPos = origin + fwd * wallT;
                    audio.play3D(SoundId::DoorImpact, hitPos, 0.45f, 0.0f, 0.55f);
                    for (int s = 0; s < 4; ++s) {
                        particles.push_back({
                            hitPos,
                            {(rng.nextFloat() - 0.5f) * 3.0f, rng.nextFloat() * 2.2f, (rng.nextFloat() - 0.5f) * 3.0f},
                            0.18f,
                            {0.95f, 0.85f, 0.45f}
                        });
                    }
                }
            }
        }
        if (!landedHit) {
            // Air swing swoosh
            audio.play(SoundId::PlayerStep, 0.28f, 0.8f, 0.6f);
        }
    }

    // Broom / Mop head breaks after 1..3 hits and transforms into a Stick!
    if (landedHit && (heldItemType == ItemType::Broom || heldItemType == ItemType::Mop)) {
        if (heldItemDurability <= 0) {
            heldItemDurability = defaultItemDurability(heldItemType, baseSeed ^ static_cast<uint64_t>(kills * 31 + 7));
        }
        heldItemDurability--;
        if (heldItemDurability <= 0) {
            heldItemType = ItemType::Stick;
            heldItemDurability = 0;
            audio.play(SoundId::LockBreak, 0.95f);
            hudNoticeText = "HEAD BROKE -> STICK";
            hudNoticeTimer = 2.0f;
            syncInventoryCounts();
        }
    }
    return true;
}

bool GameWorld::useHeldItem(AudioEngine& audio) {
    if (!hasHeldItem) return false;
    switch (heldItemType) {
        case ItemType::Battery:
            if (inventory.hasFlashlight && inventory.flashlightBattery < settings.maxBattery - 0.5f) {
                inventory.flashlightBattery = std::min(settings.maxBattery,
                                                       inventory.flashlightBattery + settings.batteryRestore);
                hasHeldItem = false;
                heldPlaceMode = false;
                syncInventoryCounts();
                audio.play(SoundId::Pickup, 0.75f);
                return true;
            }
            return false;
        case ItemType::Food:
            if (hunger < settings.maxHunger - 0.5f) {
                hunger = std::min(settings.maxHunger, hunger + settings.foodRestore);
                hasHeldItem = false;
                heldPlaceMode = false;
                syncInventoryCounts();
                audio.play(SoundId::Pickup, 0.75f);
                return true;
            }
            return false;
        case ItemType::Water:
            if (thirst < settings.maxThirst - 0.5f) {
                thirst = std::min(settings.maxThirst, thirst + settings.waterRestore);
                hasHeldItem = false;
                heldPlaceMode = false;
                syncInventoryCounts();
                audio.play(SoundId::Pickup, 0.75f);
                return true;
            }
            return false;
        case ItemType::Flashlight:
            if (inventory.flashlightBattery > 0.0f) {
                flashlightOn = !flashlightOn;
                audio.play(SoundId::FlashlightClick, 0.95f);
                return true;
            }
            return false;
        case ItemType::Bandage:
            if (playerBleeding || health < settings.maxHealth) {
                bool wasBleeding = playerBleeding;
                playerBleeding = false;
                health = std::min(settings.maxHealth, health + settings.bandageHealAmount);
                hasHeldItem = false;
                heldPlaceMode = false;
                heldItemDurability = 0;
                audio.play(SoundId::Pickup, 0.85f);
                hudNoticeText = wasBleeding ? "BLEEDING STOPPED" : "BANDAGED";
                hudNoticeTimer = 2.0f;
                syncInventoryCounts();
                return true;
            }
            return false;
        default:
            return false;
    }
}

std::vector<ItemType> GameWorld::getAccessibleWeaponSlots() const {
    static constexpr ItemType WEAPON_ORDER[5] = {
        ItemType::Spear, ItemType::Knife, ItemType::Broom, ItemType::Mop, ItemType::Stick
    };
    std::vector<ItemType> slots;
    for (ItemType wt : WEAPON_ORDER) {
        bool held = (hasHeldItem && heldItemType == wt);
        bool inPackAccessible = (backpack.findFirstAccessible(wt) >= 0);
        if (held || inPackAccessible) {
            slots.push_back(wt);
        }
    }
    return slots;
}

bool GameWorld::equipWeaponHotkey(int slotIdx, AudioEngine& audio) {
    if (gameOver || lockpick.active || mossMinigame.active || draggingItem || settingsMenuOpen) return false;
    auto slots = getAccessibleWeaponSlots();
    if (slotIdx < 0 || slotIdx >= static_cast<int>(slots.size())) return false;
    ItemType want = slots[slotIdx];

    // Pressing the hotkey of the weapon already in hand stows it back into the backpack
    if (hasHeldItem && heldItemType == want) {
        if (backpack.tryAutoAdd(heldItemType, heldItemDurability) >= 0) {
            hasHeldItem = false;
            heldPlaceMode = false;
            heldItemDurability = 0;
            consumeLmbHeld = false;
            resetHeldConsumableState(false);
            placementPreview = GhostPreviewState{};
            syncInventoryCounts();
            audio.play(SoundId::Pickup, 0.7f);
            return true;
        }
        hudNoticeText = "BACKPACK FULL";
        hudNoticeTimer = 1.4f;
        return false;
    }

    int packId = backpack.findFirstAccessible(want);
    if (packId < 0) {
        hudNoticeText = "WEAPON BLOCKED IN BACKPACK";
        hudNoticeTimer = 1.6f;
        return false;
    }

    PackedItem removed;
    if (!backpack.removeById(packId, &removed)) return false;

    if (hasHeldItem) {
        if (backpack.tryAutoAdd(heldItemType, heldItemDurability) < 0) {
            worldItems.push_back({player.position, heldItemType, false,
                                  map.currentRegX, map.currentRegZ, heldItemOrient, heldItemDurability});
        }
    }
    hasHeldItem = true;
    heldPlaceMode = false;
    heldItemType = removed.type;
    heldItemOrient = removed.orient;
    heldItemDurability = removed.durability;
    consumeLmbHeld = false;
    resetHeldConsumableState(true);
    placementPreview = GhostPreviewState{};
    if (backpackMode == BackpackMode::InHands) {
        backpackMode = BackpackMode::OnBack;
        backpackViewYaw = 0.0f;
        backpackViewPitch = 0.0f;
        inventoryOpen = false;
    }
    syncInventoryCounts();
    audio.play(SoundId::Pickup, 0.85f);
    return true;
}

} // namespace mega
