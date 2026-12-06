#include "game/GameWorld.hpp"
#include <algorithm>
#include <cmath>

namespace mega {

bool GameWorld::canSeeAcrossBiomeSlab() const {
    if (player.position.y >= -2.2f && player.position.y <= 0.65f) {
        return true; // Inside vertical shaft between biomes
    }
    for (const auto& d : doors) {
        if (d.isHatch && d.angle > 0.04f) {
            float dx = d.hingePos.x - player.position.x;
            float dz = d.hingePos.z - player.position.z;
            if (dx * dx + dz * dz < 32.0f * 32.0f) {
                return true;
            }
        }
    }
    return false;
}

bool GameWorld::hasVoxelSight(const Vec3& from, const Vec3& to) const {
    Vec3 delta = to - from;
    float distSq = lengthSq(delta);
    if (distSq < 4.5f * 4.5f) return true; // Keep everything immediately next to player
    float dist = std::sqrt(distSq);
    Vec3 dir = delta / dist;

    int x = static_cast<int>(std::floor(from.x));
    int y = static_cast<int>(std::floor(from.y));
    int z = static_cast<int>(std::floor(from.z));

    int stepX = (dir.x > 0.0f) ? 1 : (dir.x < 0.0f ? -1 : 0);
    int stepY = (dir.y > 0.0f) ? 1 : (dir.y < 0.0f ? -1 : 0);
    int stepZ = (dir.z > 0.0f) ? 1 : (dir.z < 0.0f ? -1 : 0);

    float tDeltaX = (stepX != 0) ? std::abs(1.0f / dir.x) : 1e30f;
    float tDeltaY = (stepY != 0) ? std::abs(1.0f / dir.y) : 1e30f;
    float tDeltaZ = (stepZ != 0) ? std::abs(1.0f / dir.z) : 1e30f;

    float tMaxX = (stepX > 0) ? (std::floor(from.x) + 1.0f - from.x) * tDeltaX
                              : (from.x - std::floor(from.x)) * tDeltaX;
    float tMaxY = (stepY > 0) ? (std::floor(from.y) + 1.0f - from.y) * tDeltaY
                              : (from.y - std::floor(from.y)) * tDeltaY;
    float tMaxZ = (stepZ > 0) ? (std::floor(from.z) + 1.0f - from.z) * tDeltaZ
                              : (from.z - std::floor(from.z)) * tDeltaZ;
    if (stepX == 0) tMaxX = 1e30f;
    if (stepY == 0) tMaxY = 1e30f;
    if (stepZ == 0) tMaxZ = 1e30f;

    float stopDist = std::max(0.0f, dist - 0.85f);
    float t = 0.0f;
    for (int i = 0; i < 128 && t < stopDist; ++i) {
        if (map.world.getCell(x, y, z).isOpaque()) {
            return false;
        }
        if (tMaxX < tMaxY && tMaxX < tMaxZ) {
            t = tMaxX;
            tMaxX += tDeltaX;
            x += stepX;
        } else if (tMaxY < tMaxZ) {
            t = tMaxY;
            tMaxY += tDeltaY;
            y += stepY;
        } else {
            t = tMaxZ;
            tMaxZ += tDeltaZ;
            z += stepZ;
        }
    }
    return true;
}

bool GameWorld::isEntityVisibleToPlayer(const Vec3& center, float halfWidth, float halfHeight) const {
    Vec3 eye = player.eyePosition();
    if (hasVoxelSight(eye, center)) return true;
    Vec3 r = player.rightDir() * halfWidth;
    Vec3 u{0.0f, halfHeight, 0.0f};
    if (hasVoxelSight(eye, center + r + u)) return true;
    if (hasVoxelSight(eye, center - r + u)) return true;
    return false;
}

void GameWorld::gatherBillboards(std::vector<BillboardInstance>& out, float /*timeSec*/,
                                 const Frustum* frustum, bool occludeWalls) const {
    out.clear();
    Vec3 eye = player.eyePosition();
    for (const auto& pt : particles) {
        if (frustum && !frustum->intersectsSphere(pt.pos, pt.size + 0.12f)) continue;
        if (occludeWalls && !hasVoxelSight(eye, pt.pos)) continue;
        out.push_back({pt.pos, pt.size, pt.size, pt.sprite, pt.color});
    }
}

void GameWorld::gatherRobots(std::vector<RobotRenderState>& out,
                             const Frustum* frustum,
                             bool occludeWalls) const {
    out.clear();
    bool crossSlab = !occludeWalls || canSeeAcrossBiomeSlab();
    bool camUpper = (player.eyePosition().y > 0.25f);
    for (const auto& e : enemies) {
        if (!e.alive) continue;
        if (!crossSlab && ((e.pos.y > 0.25f) != camUpper)) continue;
        if (frustum) {
            AABB eb{
                {e.pos.x - 0.85f, e.pos.y - 0.15f, e.pos.z - 0.85f},
                {e.pos.x + 0.85f, e.pos.y + 2.65f, e.pos.z + 0.85f}
            };
            if (!frustum->intersectsAABB(eb)) continue;
        }
        if (occludeWalls && !isEntityVisibleToPlayer({e.pos.x, e.pos.y + 1.35f, e.pos.z}, 0.65f, 0.90f)) {
            continue;
        }
        RobotRenderState rs;
        rs.pos = e.pos;
        rs.yaw = e.yaw;
        rs.footWorldPos[0] = e.feet[0].initialized ? e.feet[0].worldPos : e.pos;
        rs.footWorldPos[1] = e.feet[1].initialized ? e.feet[1].worldPos : e.pos;
        rs.pelvisOffsetY = e.pelvisOffsetY;
        rs.armAngle[0] = e.armAngle[0];
        rs.armAngle[1] = e.armAngle[1];
        rs.handIkActive[0] = e.handIkActive[0];
        rs.handIkActive[1] = e.handIkActive[1];
        rs.handWorldPos[0] = e.handWorldPos[0];
        rs.handWorldPos[1] = e.handWorldPos[1];
        rs.torsoLeanX = e.torsoLeanX;
        rs.alerted = e.alerted;
        rs.hurt = e.hurtFlash > 0.0f;
        out.push_back(rs);
    }
}

void GameWorld::gatherRobotLights(std::vector<PointLight3D>& out) const {
    for (const auto& e : enemies) {
        if (!e.alive) continue;
        PointLight3D pl;
        pl.pos = {
            e.pos.x + std::sin(e.yaw) * 0.30f,
            e.pos.y + 2.28f,
            e.pos.z + std::cos(e.yaw) * 0.30f
        };
        pl.color = e.alerted
                       ? Vec3{settings.robotAlertLedColorR, settings.robotAlertLedColorG, settings.robotAlertLedColorB}
                       : Vec3{settings.robotLedColorR, settings.robotLedColorG, settings.robotLedColorB};
        pl.radius = e.alerted ? settings.robotAlertLedRadius : settings.robotLedRadius;
        pl.intensity = e.alerted ? settings.robotAlertLedIntensity : settings.robotLedIntensity;
        out.push_back(pl);
    }
}

void GameWorld::gatherInteractables(std::vector<DoorRenderState>& outDoors,
                                    std::vector<ItemRenderState>& outItems,
                                    std::vector<MossRenderState>* outMoss,
                                    const Frustum* frustum,
                                    bool occludeWalls) const {
    bool crossSlab = !occludeWalls || canSeeAcrossBiomeSlab();
    bool camUpper = (player.eyePosition().y > 0.25f);

    outDoors.clear();
    for (size_t i = 0; i < doors.size(); ++i) {
        const auto& d = doors[i];
        bool hl = (static_cast<int>(i) == hoveredDoorIdx || static_cast<int>(i) == grabbedDoorIdx);
        if (!hl) {
            if (!crossSlab && !d.isHatch && ((d.hingePos.y > 0.25f) != camUpper)) continue;
            AABB db = d.worldBounds();
            if (frustum && !frustum->intersectsAABB(db)) continue;
            if (occludeWalls) {
                Vec3 dc = (db.min + db.max) * 0.5f;
                float span = std::max(d.width, d.height) * 0.55f;
                if (!isEntityVisibleToPlayer(dc, span, d.isHatch ? 0.25f : d.height * 0.40f)) continue;
            }
        }
        outDoors.push_back({d.hingePos, d.width, d.height, d.thickness,
                            d.isHatch ? d.closedYaw : d.currentYaw(),
                            d.isCabinet, d.isRareCabinet, hl, d.isHatch, d.angle});
    }

    outItems.clear();
    for (size_t i = 0; i < worldItems.size(); ++i) {
        if (worldItems[i].pickedUp) continue;
        bool hl = (static_cast<int>(i) == hoveredItemIdx);
        if (!hl) {
            if (!crossSlab && ((worldItems[i].pos.y > 0.25f) != camUpper)) continue;
            Vec3 itemCenter{worldItems[i].pos.x, worldItems[i].pos.y + 0.35f, worldItems[i].pos.z};
            if (frustum && !frustum->intersectsSphere(itemCenter, 0.95f)) continue;
            if (occludeWalls && !isEntityVisibleToPlayer(itemCenter, 0.30f, 0.35f)) continue;
        }
        float fill = 1.0f;
        if ((worldItems[i].type == ItemType::Water || worldItems[i].type == ItemType::Food) &&
            worldItems[i].durability > 0) {
            fill = clampf(static_cast<float>(worldItems[i].durability) / 100.0f, 0.02f, 1.0f);
        }
        outItems.push_back({worldItems[i].pos, static_cast<int>(worldItems[i].type), worldItems[i].orient, hl, fill});
    }

    if (outMoss) {
        outMoss->clear();
        for (size_t i = 0; i < mossPatches.size(); ++i) {
            if (mossPatches[i].scraped) continue;
            bool hl = (static_cast<int>(i) == hoveredMossIdx);
            if (!hl) {
                if (!crossSlab && ((mossPatches[i].pos.y > 0.25f) != camUpper)) continue;
                float rad = std::max(mossPatches[i].width, mossPatches[i].height) * 0.75f + 0.15f;
                if (frustum && !frustum->intersectsSphere(mossPatches[i].pos, rad)) continue;
                Vec3 mossSample = mossPatches[i].pos + Vec3{mossPatches[i].normalX * 0.12f, 0.0f, mossPatches[i].normalZ * 0.12f};
                if (occludeWalls && !isEntityVisibleToPlayer(mossSample, 0.35f, 0.30f)) continue;
            }
            outMoss->push_back({mossPatches[i].pos, mossPatches[i].normalX, mossPatches[i].normalZ,
                                mossPatches[i].width, mossPatches[i].height, mossPatches[i].seed, hl});
        }
    }
}

void GameWorld::gatherCreatureTransforms(std::vector<Mat4>& outTransforms,
                                         const Frustum* frustum,
                                         bool occludeWalls) const {
    outTransforms.clear();
    outTransforms.reserve(creatures.size());
    bool crossSlab = !occludeWalls || canSeeAcrossBiomeSlab();
    bool camUpper = (player.eyePosition().y > 0.25f);

    for (const auto& cr : creatures) {
        if (cr.harvested || cr.state == RatState::InsideBurrow) continue;
        if (!crossSlab && ((cr.pos.y > 0.25f) != camUpper)) continue;
        Vec3 sphereCenter{cr.pos.x, cr.pos.y + 0.24f, cr.pos.z};
        if (frustum && !frustum->intersectsSphere(sphereCenter, 0.80f)) continue;
        if (occludeWalls && !isEntityVisibleToPlayer(sphereCenter, 0.45f, 0.22f)) continue;
        outTransforms.push_back(cr.rootTransform());
    }
}

void GameWorld::gatherCreatureSkinnedTransforms(std::vector<CreatureRenderInstance>& outInstances,
                                                const Frustum* frustum,
                                                bool occludeWalls) const {
    outInstances.clear();
    outInstances.reserve(creatures.size());
    bool crossSlab = !occludeWalls || canSeeAcrossBiomeSlab();
    bool camUpper = (player.eyePosition().y > 0.25f);

    for (const auto& cr : creatures) {
        if (cr.harvested || cr.state == RatState::InsideBurrow) continue;
        if (!crossSlab && ((cr.pos.y > 0.25f) != camUpper)) continue;
        Vec3 sphereCenter{cr.pos.x, cr.pos.y + 0.24f, cr.pos.z};
        if (frustum && !frustum->intersectsSphere(sphereCenter, 0.80f)) continue;
        if (occludeWalls && !isEntityVisibleToPlayer(sphereCenter, 0.45f, 0.22f)) continue;
        CreatureRenderInstance inst;
        cr.computeBoneMatrices(inst.bones, &map.ratBurrows);
        inst.tint = {1.0f, 1.0f, 1.0f};
        outInstances.push_back(inst);
    }
}

BackpackRenderState GameWorld::gatherBackpackState() const {
    BackpackRenderState bs;
    bs.visible = (backpackMode == BackpackMode::InHands ||
                  backpackMode == BackpackMode::OnGround ||
                  (backpackMode == BackpackMode::OnBack && isThirdPersonViewActive()));
    if (bs.visible) {
        bs.worldMatrix = backpackWorldMatrix();
        bs.hoveredItemId = hoveredBackpackItemId;
        bs.hoveredBlocked = hoveredBackpackBlocked;
        bs.backpack = &backpack;
    }
    return bs;
}

bool GameWorld::isThirdPersonViewActive() const {
    return settings.thirdPersonCamera &&
           backpackMode != BackpackMode::InHands &&
           !draggingItem &&
           !lockpick.active &&
           !mossMinigame.active;
}

Vec3 GameWorld::renderCameraPos() const {
    Vec3 eye = player.eyePosition();
    if (!isThirdPersonViewActive()) return eye;

    Vec3 fwd = player.forwardDir();
    Vec3 right = player.rightDir();
    Vec3 anchor = eye + Vec3{0.0f, 0.14f, 0.0f} + right * 0.24f;

    // Clamp anchor against walls first so shoulder offset never pokes into side walls
    float anchorRay = raycastWorld(eye, normalize(anchor - eye), length(anchor - eye) + 0.16f);
    float anchorLen = length(anchor - eye);
    if (anchorRay < anchorLen + 0.14f) {
        float safeA = std::max(0.0f, anchorRay - 0.15f);
        anchor = eye + normalize(anchor - eye) * safeA;
    }

    Vec3 backDir = -fwd;
    float desiredDist = clampf(settings.thirdPersonDistance, 0.8f, 6.0f);
    float hitT = raycastWorld(anchor, backDir, desiredDist + 0.24f);

    // Also clamp against closed non-hatch doors so camera never slips behind a closed steel door
    for (const auto& d : doors) {
        if (d.isHatch || d.isCabinet || d.angle > 0.35f) continue;
        float dtHit = 0.0f;
        if (rayIntersectAABB(anchor, backDir, d.worldBounds(), desiredDist + 0.24f, dtHit)) {
            hitT = std::min(hitT, dtHit);
        }
    }

    float safeDist = std::clamp(hitT - 0.22f, 0.28f, desiredDist);
    return anchor + backDir * safeDist;
}

Mat4 GameWorld::renderViewMatrix() const {
    if (!isThirdPersonViewActive()) {
        return player.viewMatrix();
    }
    Vec3 camPos = renderCameraPos();
    Vec3 eye = player.eyePosition();
    Vec3 fwd = player.forwardDir();
    float aimHit = raycastWorld(eye, fwd, 18.0f);
    float focusDist = std::max(2.2f, aimHit);
    Vec3 target = eye + fwd * focusDist;
    return Mat4::lookAt(camPos, target, {0.0f, 1.0f, 0.0f});
}

Vec3 GameWorld::flashlightWorldOrigin() const {
    if (hasHeldItem && heldItemType == ItemType::Flashlight) {
        return heldItemWorldMatrix().transformPoint({0.0f, 0.0f, 0.08f});
    }
    return player.eyePosition();
}

} // namespace mega
