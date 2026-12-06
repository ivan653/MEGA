#include "game/GameWorld.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace mega {

void GameWorld::syncInventoryCounts() {
    int nFlash = backpack.countType(ItemType::Flashlight);
    int nBatt  = backpack.countType(ItemType::Battery);
    int nFood  = backpack.countType(ItemType::Food);
    int nWater = backpack.countType(ItemType::Water);
    int nPick  = backpack.countType(ItemType::Lockpick);

    auto countExtra = [&](ItemType t) {
        switch (t) {
            case ItemType::Flashlight: nFlash++; break;
            case ItemType::Battery:    nBatt++; break;
            case ItemType::Food:       nFood++; break;
            case ItemType::Water:      nWater++; break;
            case ItemType::Lockpick:   nPick++; break;
            default: break;
        }
    };
    if (hasHeldItem) countExtra(heldItemType);
    if (draggingItem) countExtra(dragItemType);

    inventory.hasFlashlight = (nFlash > 0);
    inventory.batteries = nBatt;
    inventory.food = nFood;
    inventory.water = nWater;
    inventory.lockpicks = nPick;
    if (!inventory.hasFlashlight) flashlightOn = false;
}

Mat4 GameWorld::backpackWorldMatrix() const {
    constexpr float W = Backpack3D::DIM_X * Backpack3D::CELL_SIZE;
    constexpr float H = Backpack3D::DIM_Y * Backpack3D::CELL_SIZE;
    constexpr float D = Backpack3D::DIM_Z * Backpack3D::CELL_SIZE;

    if (backpackMode == BackpackMode::OnBack) {
        std::array<Mat4, PLAYER_BONE_COUNT> pBones;
        computePlayerBones(pBones, false);
        return pBones[1] * Mat4::translate({-W * 0.5f, 1.02f, -0.118f - D});
    }

    Vec3 bX, bY, bZ, origin;

    if (backpackMode == BackpackMode::OnGround) {
        float c = std::cos(backpackGroundYaw);
        float s = std::sin(backpackGroundYaw);
        bX = {c, 0.0f, s};
        bY = {0.0f, 1.0f, 0.0f};
        bZ = cross(bX, bY);
        origin = backpackGroundPos - bX * (W * 0.5f) - bZ * (D * 0.5f);
    } else {
        // Held in front of player's hands and tilted ~46 degrees so player looks into cavity (and can RMB-spin 360 to rear slot!)
        Vec3 eye = player.eyePosition();
        Vec3 fwd = player.forwardDir();
        Vec3 right = player.rightDir();
        Vec3 up = normalize(cross(right, fwd));

        float tilt = radians(46.0f);
        float ct = std::cos(tilt), st = std::sin(tilt);
        bX = right;
        bY = normalize(up * ct - fwd * st);
        bZ = cross(bX, bY); // Exact right-handed orthonormal frame

        Vec3 center = eye + fwd * 0.68f - up * 0.10f;
        origin = center - bX * (W * 0.5f) - bY * (H * 0.5f) - bZ * (D * 0.5f);
    }

    Mat4 M = Mat4::fromColumns(bX, bY, bZ, origin);

    if (backpackMode == BackpackMode::InHands &&
        (std::abs(backpackViewYaw) > 1e-4f || std::abs(backpackViewPitch) > 1e-4f)) {
        Vec3 lc{W * 0.5f, H * 0.5f, D * 0.5f};
        M = M * Mat4::translate(lc)
              * Mat4::rotateY(backpackViewYaw)
              * Mat4::rotateX(backpackViewPitch)
              * Mat4::translate({-lc.x, -lc.y, -lc.z});
    }
    return M;
}

void GameWorld::rotateBackpackView(float dx, float dy) {
    backpackViewYaw = wrapAnglePi(backpackViewYaw + dx * 0.0085f);
    backpackViewPitch = clampf(backpackViewPitch + dy * 0.0075f, -1.25f, 1.25f);
}

void GameWorld::toggleBackpackInHands() {
    if (lockpick.active) lockpick.close();
    endInteract();

    if (backpackMode == BackpackMode::OnGround) {
        if (length(backpackGroundPos - player.position) <= 3.4f) {
            backpackMode = BackpackMode::InHands;
            backpackViewYaw = 0.0f;
            backpackViewPitch = 0.0f;
            inventoryOpen = true;
            draggingItem = false;
        } else {
            hudNoticeText = "TOO FAR FROM BACKPACK";
            hudNoticeTimer = 1.6f;
        }
        return;
    }

    if (backpackMode == BackpackMode::OnBack) {
        backpackMode = BackpackMode::InHands;
        heldPlaceMode = false;
        backpackViewYaw = 0.0f;
        backpackViewPitch = 0.0f;
        inventoryOpen = true;
    } else {
        // Returning backpack to back: if currently dragging an item, put it back in backpack or hand
        if (draggingItem) {
            if (backpack.tryAutoAdd(dragItemType, dragItemDurability) < 0 && !hasHeldItem) {
                hasHeldItem = true;
                heldItemType = dragItemType;
                heldItemOrient = dragItemOrient;
                heldItemDurability = dragItemDurability;
            }
            draggingItem = false;
            dragItemDurability = 0;
            syncInventoryCounts();
        }
        backpackMode = BackpackMode::OnBack;
        backpackViewYaw = 0.0f;
        backpackViewPitch = 0.0f;
        inventoryOpen = false;
        hoveredBackpackItemId = -1;
        placementPreview = GhostPreviewState{};
    }
}

bool GameWorld::togglePlaceBackpackOnGround(AudioEngine& audio) {
    if (lockpick.active) return false;
    endInteract();

    if (backpackMode == BackpackMode::OnGround) {
        if (length(backpackGroundPos - player.position) <= 3.4f) {
            backpackMode = BackpackMode::OnBack;
            backpackViewYaw = 0.0f;
            backpackViewPitch = 0.0f;
            inventoryOpen = false;
            draggingItem = false;
            hoveredBackpackItemId = -1;
            audio.play(SoundId::Pickup, 0.85f);
            hudNoticeText = "BACKPACK EQUIPPED";
            hudNoticeTimer = 1.4f;
            return true;
        }
        hudNoticeText = "WALK CLOSER TO BACKPACK";
        hudNoticeTimer = 1.6f;
        return false;
    }

    // Place backpack on the floor / table in front of the player (snapped to 3D grid)
    Vec3 eye = player.eyePosition();
    Vec3 dir = player.forwardDir();
    Vec3 hitN{0.0f, 1.0f, 0.0f};
    float hitT = raycastWorld(eye, dir, 2.6f, &hitN);
    Vec3 placePos;
    if (hitT < 2.55f && hitN.y > 0.5f) {
        placePos = eye + dir * hitT;
    } else {
        // Fallback: directly on the floor 0.85m in front of player
        Vec3 fwdXZ = normalize({std::sin(player.yaw), 0.0f, -std::cos(player.yaw)});
        Vec3 probe = {player.position.x + fwdXZ.x * 0.85f, player.position.y + 0.6f, player.position.z + fwdXZ.z * 0.85f};
        float downT = raycastWorld(probe, {0.0f, -1.0f, 0.0f}, 2.0f);
        placePos = {probe.x, probe.y - std::min(downT, 0.6f), probe.z};
    }

    constexpr float G = Backpack3D::CELL_SIZE;
    placePos.x = std::round(placePos.x / G) * G;
    placePos.z = std::round(placePos.z / G) * G;

    if (draggingItem) {
        backpack.tryAutoAdd(dragItemType, dragItemDurability);
        draggingItem = false;
        dragItemDurability = 0;
        syncInventoryCounts();
    }

    backpackGroundPos = placePos;
    backpackGroundYaw = player.yaw;
    backpackViewYaw = 0.0f;
    backpackViewPitch = 0.0f;
    backpackMode = BackpackMode::OnGround;
    inventoryOpen = false;
    audio.play3D(SoundId::DoorImpact, placePos, 0.32f, 0.0f, 0.35f);
    hudNoticeText = "BACKPACK PLACED  [B PICK UP]";
    hudNoticeTimer = 1.8f;
    return true;
}

bool GameWorld::computeWorldGridSnap(const Vec3& rayOrig, const Vec3& rayDir,
                                     ItemType type, const ItemOrientation& orient,
                                     Vec3& outSnappedPos) const {
    constexpr float MAX_PLACE_DIST = 3.2f;
    Vec3 hitN{0.0f, 1.0f, 0.0f};
    float bestT = raycastWorld(rayOrig, rayDir, MAX_PLACE_DIST, &hitN);
    bool hitAny = (bestT < MAX_PLACE_DIST - 0.01f);

    // Also allow stacking on top of existing world items on the 3D grid!
    for (const auto& wi : worldItems) {
        if (wi.pickedUp) continue;
        float itT = 0.0f;
        Vec3 itN{};
        if (rayIntersectAABB(rayOrig, rayDir, wi.worldBounds(), bestT, itT, &itN)) {
            if (itT < bestT) {
                bestT = itT;
                hitN = itN;
                hitAny = true;
            }
        }
    }
    if (!hitAny || hitN.y < -0.3f) return false; // Cannot hang from ceiling

    Vec3 hitPt = rayOrig + rayDir * bestT;
    Int3 sz = orient.applyToSize(itemBaseGridSize(type));
    constexpr float G = Backpack3D::CELL_SIZE;
    float halfX = sz.x * G * 0.5f;
    float halfZ = sz.z * G * 0.5f;

    Vec3 pos = hitPt;
    if (hitN.y <= 0.5f) {
        // Side face hit: offset outward along wall normal so it doesn't clip into wall
        pos.x += hitN.x * (halfX + 0.01f);
        pos.z += hitN.z * (halfZ + 0.01f);
        // Drop down to floor/surface below
        float dropT = raycastWorld({pos.x, pos.y + 0.05f, pos.z}, {0.0f, -1.0f, 0.0f}, 2.2f);
        if (dropT >= 2.15f) return false;
        pos.y = pos.y + 0.05f - dropT;
    }

    // Snap X/Z cleanly to the 3D world grid (0.05m cell size)
    pos.x = std::round(pos.x / G) * G;
    pos.z = std::round(pos.z / G) * G;

    // Validate no overlap with solid WorldGrid voxels or existing items
    WorldItem probe{pos, type, false, 0, 0, orient};
    AABB box = probe.worldBounds();
    int minX = static_cast<int>(std::floor(box.min.x + 0.005f));
    int maxX = static_cast<int>(std::floor(box.max.x - 0.005f));
    int minY = static_cast<int>(std::floor(box.min.y + 0.005f));
    int maxY = static_cast<int>(std::floor(box.max.y - 0.005f));
    int minZ = static_cast<int>(std::floor(box.min.z + 0.005f));
    int maxZ = static_cast<int>(std::floor(box.max.z - 0.005f));
    for (int y = minY; y <= maxY; ++y)
        for (int z = minZ; z <= maxZ; ++z)
            for (int x = minX; x <= maxX; ++x)
                if (map.world.getCell(x, y, z).isSolid()) return false;

    for (const auto& wi : worldItems) {
        if (wi.pickedUp) continue;
        AABB wb = wi.worldBounds();
        // Allow resting directly on top (min.y == wb.max.y) without false overlap
        AABB shrunk{{box.min.x + 0.005f, box.min.y + 0.005f, box.min.z + 0.005f},
                    {box.max.x - 0.005f, box.max.y - 0.005f, box.max.z - 0.005f}};
        if (shrunk.intersects(wb)) return false;
    }

    outSnappedPos = pos;
    return true;
}

void GameWorld::updateCursorHover(const Vec3& rayOrig, const Vec3& rayDir) {
    hoveredBackpackItemId = -1;
    hoveredBackpackBlocked = false;
    hoveredGroundedBackpack = false;
    placementPreview = GhostPreviewState{};

    bool backpackVisible = (backpackMode == BackpackMode::InHands) ||
                           (backpackMode == BackpackMode::OnGround &&
                            length(backpackGroundPos - player.position) <= 3.5f);

    bool placingActive = draggingItem || hasHeldItem;
    ItemType activeType = draggingItem ? dragItemType : heldItemType;
    ItemOrientation activeOri = draggingItem ? dragItemOrient : heldItemOrient;

    // 1) Raycast into the 3D backpack (if held in hands OR placed on the ground nearby)
    if (backpackVisible) {
        Mat4 invBp = backpackWorldMatrix().inverseRigid();
        Vec3 localOrig = invBp.transformPoint(rayOrig);
        Vec3 localDir = normalize(invBp.transformDir(rayDir));

        constexpr float W = Backpack3D::DIM_X * Backpack3D::CELL_SIZE;
        constexpr float H = Backpack3D::DIM_Y * Backpack3D::CELL_SIZE;
        constexpr float D = Backpack3D::DIM_Z * Backpack3D::CELL_SIZE;
        AABB backOuter = Backpack3D::backSlotOuterBounds();
        AABB outerLocal{
            {std::min(-0.03f, backOuter.min.x - 0.03f),
             std::min(-0.03f, backOuter.min.y - 0.03f),
             std::min(-0.03f, backOuter.min.z - 0.03f)},
            {std::max(W + 0.03f, backOuter.max.x + 0.03f),
             std::max(H + 0.03f, backOuter.max.y + 0.03f),
             std::max(D + 0.03f, backOuter.max.z + 0.03f)}
        };
        float outerT = 0.0f;
        if (rayIntersectAABB(localOrig, localDir, outerLocal, 3.5f, outerT)) {
            if (backpackMode == BackpackMode::OnGround) hoveredGroundedBackpack = true;

            if (placingActive) {
                int gx = 0, gy = 0, gz = 0;
                bool inBack = false;
                if (backpack.raycastPlacementLocal(localOrig, localDir, 3.5f, activeType, activeOri, gx, gy, gz, inBack)) {
                    placementPreview.active = true;
                    placementPreview.valid = true;
                    placementPreview.inBackpack = true;
                    placementPreview.inBackSlot = inBack;
                    placementPreview.type = activeType;
                    placementPreview.orient = activeOri;
                    placementPreview.gx = gx;
                    placementPreview.gy = gy;
                    placementPreview.gz = gz;
                    return;
                }
            } else {
                int hitId = backpack.raycastItemsLocal(localOrig, localDir, 3.5f);
                if (hitId >= 0) {
                    hoveredBackpackItemId = hitId;
                    hoveredBackpackBlocked = backpack.isBlockedFromAbove(hitId);
                    return;
                }
            }
        }
    }

    // 2) Show 3D world-grid placement preview when RMB-dragging from backpack OR when RMB placement mode is active for held item!
    if (draggingItem || (hasHeldItem && heldPlaceMode && backpackMode != BackpackMode::InHands && hoveredDoorIdx < 0 && hoveredItemIdx < 0)) {
        Vec3 snapped{};
        bool ok = computeWorldGridSnap(rayOrig, rayDir, activeType, activeOri, snapped);
        placementPreview.active = ok;
        placementPreview.valid = ok;
        placementPreview.inBackpack = false;
        placementPreview.inBackSlot = false;
        placementPreview.type = activeType;
        placementPreview.orient = activeOri;
        placementPreview.worldPos = snapped;
    }
}

void GameWorld::rotateActiveItem(int axis) {
    ItemOrientation* targetOri = nullptr;
    if (draggingItem) targetOri = &dragItemOrient;
    else if (hasHeldItem && heldPlaceMode) targetOri = &heldItemOrient; // Only rotate placement ghost, NEVER casual held item!
    if (!targetOri) return;
    if (axis == 0) targetOri->rotateX();
    else if (axis == 1) targetOri->rotateY();
    else targetOri->rotateZ();
}

void GameWorld::updateSurfaceCrafting() {
    availableCrafts.clear();
    if (lockpick.active || mossMinigame.active || backpackMode == BackpackMode::InHands || draggingItem) return;
    if (hoveredItemIdx < 0 || hoveredItemIdx >= static_cast<int>(worldItems.size())) return;

    const auto& anchor = worldItems[hoveredItemIdx];
    if (anchor.pickedUp) return;

    // Scan items placed nearby on the same 3D grid surface (within 0.65m XZ and 0.18m height)
    int stickIdx = -1, tapeIdx = -1, knifeIdx = -1;
    float bestStickD = 1e9f, bestTapeD = 1e9f, bestKnifeD = 1e9f;
    for (size_t i = 0; i < worldItems.size(); ++i) {
        const auto& wi = worldItems[i];
        if (wi.pickedUp) continue;
        if (std::abs(wi.pos.y - anchor.pos.y) > 0.18f) continue;
        float dx = wi.pos.x - anchor.pos.x;
        float dz = wi.pos.z - anchor.pos.z;
        float dSq = dx * dx + dz * dz;
        if (dSq > 0.65f * 0.65f) continue;

        if (wi.type == ItemType::Stick && dSq < bestStickD) {
            bestStickD = dSq;
            stickIdx = static_cast<int>(i);
        } else if (wi.type == ItemType::Tape && dSq < bestTapeD) {
            bestTapeD = dSq;
            tapeIdx = static_cast<int>(i);
        } else if (wi.type == ItemType::Knife && dSq < bestKnifeD) {
            bestKnifeD = dSq;
            knifeIdx = static_cast<int>(i);
        }
    }

    if (stickIdx >= 0 && tapeIdx >= 0 && knifeIdx >= 0) {
        constexpr float G = Backpack3D::CELL_SIZE;
        Vec3 outPos = worldItems[stickIdx].pos;
        outPos.x = std::round(outPos.x / G) * G;
        outPos.z = std::round(outPos.z / G) * G;
        CraftOption opt;
        opt.recipeId = 1;
        opt.result = ItemType::Spear;
        opt.label = "[1] SPEAR (STICK + TAPE + KNIFE)";
        opt.ingredientWorldIdx = {stickIdx, tapeIdx, knifeIdx};
        opt.outputPos = outPos;
        availableCrafts.push_back(opt);
    }
}

bool GameWorld::performCraft(int optionIdx, AudioEngine& audio) {
    if (optionIdx < 0 || optionIdx >= static_cast<int>(availableCrafts.size())) return false;
    CraftOption opt = availableCrafts[optionIdx];

    for (int idx : opt.ingredientWorldIdx) {
        if (idx < 0 || idx >= static_cast<int>(worldItems.size()) || worldItems[idx].pickedUp) {
            availableCrafts.clear();
            return false;
        }
    }

    // Preserve stick orientation if lying flat, else place crafted Spear neatly lying flat on the surface
    ItemOrientation outOri{};
    outOri.rotX = 1; // Lie horizontally on the table/floor surface (1x1x30)
    for (int idx : opt.ingredientWorldIdx) {
        if (worldItems[idx].type == ItemType::Stick) {
            outOri = worldItems[idx].orient;
        }
        worldItems[idx].pickedUp = true;
    }

    int rx = WorldGrid::floorDiv(static_cast<int>(std::floor(opt.outputPos.x)), cfg::REGION_SIZE);
    int rz = WorldGrid::floorDiv(static_cast<int>(std::floor(opt.outputPos.z)), cfg::REGION_SIZE);
    worldItems.push_back({opt.outputPos, opt.result, false, rx, rz, outOri, 0});

    audio.play3D(SoundId::Pickup, opt.outputPos, 1.0f);
    hudNoticeText = "CRAFTED IMPROVISED SPEAR";
    hudNoticeTimer = 2.2f;
    availableCrafts.clear();
    hoveredItemIdx = static_cast<int>(worldItems.size()) - 1;
    return true;
}

bool GameWorld::handlePrimaryClick(const Vec3& rayOrig, const Vec3& rayDir, AudioEngine& audio) {
    updateCursorHover(rayOrig, rayDir);

    // 1) If RMB-dragging an item, LMB places it into backpack cell/rear strap slot or onto 3D world grid
    if (draggingItem) {
        if (placementPreview.active && placementPreview.valid) {
            if (placementPreview.inBackpack) {
                if (placementPreview.inBackSlot) {
                    backpack.placeInBackSlot(placementPreview.gx, placementPreview.gy, placementPreview.gz,
                                             dragItemType, dragItemOrient, dragItemDurability);
                } else {
                    backpack.placeAt(placementPreview.gx, placementPreview.gy, placementPreview.gz,
                                     dragItemType, dragItemOrient, dragItemDurability);
                }
                audio.play(SoundId::Pickup, 0.75f);
            } else {
                int rx = WorldGrid::floorDiv(static_cast<int>(std::floor(placementPreview.worldPos.x)), cfg::REGION_SIZE);
                int rz = WorldGrid::floorDiv(static_cast<int>(std::floor(placementPreview.worldPos.z)), cfg::REGION_SIZE);
                worldItems.push_back({placementPreview.worldPos, dragItemType, false, rx, rz, dragItemOrient, dragItemDurability});
                audio.play3D(SoundId::Pickup, placementPreview.worldPos, 0.8f);
            }
            draggingItem = false;
            dragItemDurability = 0;
            dragOriginBackpackId = -1;
            dragFromWorld = false;
            placementPreview = GhostPreviewState{};
            syncInventoryCounts();
            return true;
        }
        hudNoticeText = "INVALID PLACEMENT";
        hudNoticeTimer = 1.2f;
        return true;
    }

    // 2) Clicking LMB on an item inside the 3D backpack -> take into hand & return backpack to back!
    if (hoveredBackpackItemId >= 0) {
        if (hoveredBackpackBlocked) {
            hudNoticeText = "BLOCKED ABOVE - MOVE TOP ITEMS";
            hudNoticeTimer = 1.8f;
            audio.play(SoundId::DoorImpact, 0.25f, 0.0f, 0.3f);
            return true;
        }
        PackedItem removed;
        if (backpack.removeById(hoveredBackpackItemId, &removed)) {
            if (hasHeldItem) {
                if (backpack.tryAutoAdd(heldItemType, heldItemDurability) < 0) {
                    worldItems.push_back({player.position, heldItemType, false, map.currentRegX, map.currentRegZ, heldItemOrient, heldItemDurability});
                }
            }
            hasHeldItem = true;
            heldPlaceMode = false;
            heldItemType = removed.type;
            heldItemOrient = removed.orient;
            heldItemDurability = removed.durability;
            resetHeldConsumableState(true);
            hoveredBackpackItemId = -1;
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
    }

    // 3) If holding an item and clicking a valid slot inside the backpack or rear strap slot -> pack it!
    if (hasHeldItem && placementPreview.active && placementPreview.valid && placementPreview.inBackpack) {
        if (placementPreview.inBackSlot) {
            backpack.placeInBackSlot(placementPreview.gx, placementPreview.gy, placementPreview.gz,
                                     heldItemType, heldItemOrient, heldItemDurability);
        } else {
            backpack.placeAt(placementPreview.gx, placementPreview.gy, placementPreview.gz,
                             heldItemType, heldItemOrient, heldItemDurability);
        }
        hasHeldItem = false;
        heldPlaceMode = false;
        heldItemDurability = 0;
        consumeLmbHeld = false;
        resetHeldConsumableState(false);
        placementPreview = GhostPreviewState{};
        syncInventoryCounts();
        audio.play(SoundId::Pickup, 0.8f);
        return true;
    }

    // 4) Normal world interaction when backpack is NOT in hands
    if (backpackMode != BackpackMode::InHands) {
        if (hasHeldItem && heldPlaceMode) {
            if (placementPreview.active && placementPreview.valid && !placementPreview.inBackpack) {
                int rx = WorldGrid::floorDiv(static_cast<int>(std::floor(placementPreview.worldPos.x)), cfg::REGION_SIZE);
                int rz = WorldGrid::floorDiv(static_cast<int>(std::floor(placementPreview.worldPos.z)), cfg::REGION_SIZE);
                worldItems.push_back({placementPreview.worldPos, heldItemType, false, rx, rz, heldItemOrient, heldItemDurability});
                hasHeldItem = false;
                heldPlaceMode = false;
                heldItemDurability = 0;
                consumeLmbHeld = false;
                resetHeldConsumableState(false);
                placementPreview = GhostPreviewState{};
                syncInventoryCounts();
                audio.play3D(SoundId::Pickup, worldItems.back().pos, 0.8f);
                return true;
            }
            hudNoticeText = "INVALID PLACEMENT";
            hudNoticeTimer = 1.0f;
            return true;
        }
        if (beginInteract(audio)) return true;
        if (hasHeldItem && isMeleeWeapon(heldItemType)) {
            performMeleeAttack(audio);
            return true;
        }
        if (hasHeldItem && heldItemType == ItemType::Battery) {
            if (!useHeldItem(audio)) {
                hudNoticeText = inventory.hasFlashlight ? "FLASHLIGHT BATTERY FULL" : "NEED FLASHLIGHT";
                hudNoticeTimer = 1.4f;
            }
            return true;
        }
    }
    return false;
}

bool GameWorld::handleSecondaryClick(const Vec3& rayOrig, const Vec3& rayDir, AudioEngine& audio) {
    updateCursorHover(rayOrig, rayDir);

    // 1) If already RMB-dragging an item -> drop/place it (or cancel back to its origin if invalid)
    if (draggingItem) {
        if (placementPreview.active && placementPreview.valid) {
            return handlePrimaryClick(rayOrig, rayDir, audio);
        }
        if (dragFromWorld) {
            worldItems.push_back({dragOriginWorldPos, dragItemType, false,
                                  dragOriginRegX, dragOriginRegZ, dragOriginWorldOrient, dragItemDurability});
        } else if (backpack.tryAutoAdd(dragItemType, dragItemDurability) < 0 && !hasHeldItem) {
            hasHeldItem = true;
            heldPlaceMode = false;
            heldItemType = dragItemType;
            heldItemOrient = dragItemOrient;
            heldItemDurability = dragItemDurability;
            resetHeldConsumableState(true);
        }
        draggingItem = false;
        dragItemDurability = 0;
        dragOriginBackpackId = -1;
        dragFromWorld = false;
        placementPreview = GhostPreviewState{};
        syncInventoryCounts();
        return true;
    }

    // 2) Pressing RMB on an unblocked item in the backpack -> stop camera & drag to floor / surface / slot!
    if (hoveredBackpackItemId >= 0) {
        if (hoveredBackpackBlocked) {
            hudNoticeText = "BLOCKED ABOVE - MOVE TOP ITEMS";
            hudNoticeTimer = 1.8f;
            audio.play(SoundId::DoorImpact, 0.25f, 0.0f, 0.3f);
            return true;
        }
        PackedItem removed;
        if (backpack.removeById(hoveredBackpackItemId, &removed)) {
            draggingItem = true;
            dragFromWorld = false;
            dragItemType = removed.type;
            dragItemOrient = removed.orient;
            dragItemDurability = removed.durability;
            dragOriginBackpackId = removed.id;
            hoveredBackpackItemId = -1;
            syncInventoryCounts();
            audio.play(SoundId::Pickup, 0.7f);
            return true;
        }
    }

    // 3) Pressing RMB while looking at a grounded world item -> drag it directly across the 3D world grid!
    if (backpackMode != BackpackMode::InHands && !heldPlaceMode) {
        updateHover();
        if (hoveredItemIdx >= 0 && hoveredItemIdx < static_cast<int>(worldItems.size()) &&
            !worldItems[hoveredItemIdx].pickedUp) {
            auto& wi = worldItems[hoveredItemIdx];
            wi.pickedUp = true;
            draggingItem = true;
            dragFromWorld = true;
            dragItemType = wi.type;
            dragItemOrient = wi.orient;
            dragItemDurability = wi.durability;
            dragOriginBackpackId = -1;
            dragOriginWorldPos = wi.pos;
            dragOriginWorldOrient = wi.orient;
            dragOriginRegX = wi.regX;
            dragOriginRegZ = wi.regZ;
            hoveredItemIdx = -1;
            updateCursorHover(rayOrig, rayDir);
            audio.play3D(SoundId::Pickup, wi.pos, 0.65f);
            return true;
        }
    }

    // 4) If holding an item in hand -> RMB toggles 3D ground placement preview mode!
    if (hasHeldItem && backpackMode != BackpackMode::InHands) {
        heldPlaceMode = !heldPlaceMode;
        if (heldPlaceMode) {
            updateCursorHover(rayOrig, rayDir);
        } else {
            placementPreview = GhostPreviewState{};
        }
        return true;
    }
    return false;
}

} // namespace mega
