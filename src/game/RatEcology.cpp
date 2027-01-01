#include "game/GameWorld.hpp"
#include "core/Rng.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <queue>
#include <vector>

namespace mega {

void GameWorld::updateRatEcology(float dt, AudioEngine& audio) {
    // Process burrow respawn timers for killed rats
    for (size_t ri = 0; ri < burrowRespawns.size();) {
        burrowRespawns[ri].timer -= dt;
        if (burrowRespawns[ri].timer <= 0.0f) {
            int bIdx = burrowRespawns[ri].burrowIdx;
            if (burrowRespawns[ri].hasPos) {
                bIdx = -1;
                for (size_t bi = 0; bi < map.ratBurrows.size(); ++bi) {
                    if (lengthSq(map.ratBurrows[bi].pos - burrowRespawns[ri].burrowPos) < 0.04f) {
                        bIdx = static_cast<int>(bi);
                        break;
                    }
                }
            }
            if (bIdx >= 0 && bIdx < static_cast<int>(map.ratBurrows.size())) {
                const auto& br = map.ratBurrows[bIdx];
                WorldCreature rat;
                rat.pos = {br.pos.x + br.normalX * 0.50f, br.floorY, br.pos.z + br.normalZ * 0.50f};
                rat.yaw = std::atan2(static_cast<float>(br.normalX), static_cast<float>(br.normalZ));
                rat.hp = 20.0f;
                rat.state = RatState::Roaming;
                rat.burrowIdx = bIdx;
                rat.homeBurrowPos = br.pos;
                rat.hasHomePos = true;
                rat.floorY = br.floorY;
                rat.wanderDirX = static_cast<float>(br.normalX);
                rat.wanderDirZ = static_cast<float>(br.normalZ);
                rat.wanderTimer = 1.5f;
                rat.regX = br.regX;
                rat.regZ = br.regZ;
                creatures.push_back(rat);
            }
            burrowRespawns.erase(burrowRespawns.begin() + static_cast<ptrdiff_t>(ri));
        } else {
            ++ri;
        }
    }

    // =========================================================================
    // HORNED RAT ECOLOGY: RAIN WORLD MARKER KINEMATICS, 4-PAW IK STEPPING,
    // FURNITURE & FLOOR-ITEM OBSTACLE SENSING, UNIFIED RAGDOLL & VOCALIZATIONS
    // =========================================================================
    constexpr float RAT_AI_SLEEP_DIST_SQ = 100.0f * 100.0f;
    constexpr float RAT_SIGHT_DIST = 12.0f;
    constexpr float RAT_SIGHT_DIST_SQ = RAT_SIGHT_DIST * RAT_SIGHT_DIST;
    constexpr float RAT_AUDIO_DIST_SQ = 38.0f * 38.0f;
    const Vec3 target = player.detectionEyePosition();

    auto gatherLocalRatObstacles = [&](const Vec3& center, float floorY, float range,
                                       std::vector<AABB>& outObs) {
        outObs.clear();
        AABB query{{center.x - range, floorY + 0.02f, center.z - range},
                   {center.x + range, floorY + 0.42f, center.z + range}};
        map.world.queryPropCollidersNear(query, outObs);
        for (const auto& d : doors) {
            if (d.isHatch) continue;
            if (std::abs(d.hingePos.x - center.x) > range + 1.5f ||
                std::abs(d.hingePos.z - center.z) > range + 1.5f) continue;
            AABB db = d.worldBounds();
            if (query.intersects(db)) outObs.push_back(db);
        }
        for (const auto& wi : worldItems) {
            if (wi.pickedUp) continue;
            if (std::abs(wi.pos.x - center.x) > range + 1.0f ||
                std::abs(wi.pos.z - center.z) > range + 1.0f) continue;
            AABB ib = wi.worldBounds();
            if (query.intersects(ib)) outObs.push_back(ib);
        }
        if (backpackMode == BackpackMode::OnGround) {
            AABB bpb{{backpackGroundPos.x - 0.22f, backpackGroundPos.y, backpackGroundPos.z - 0.16f},
                     {backpackGroundPos.x + 0.22f, backpackGroundPos.y + 0.55f, backpackGroundPos.z + 0.16f}};
            if (query.intersects(bpb)) outObs.push_back(bpb);
        }
    };

    auto isRatVoxelWalkable = [&](float x, float z, float floorY) -> bool {
        int ix = static_cast<int>(std::floor(x));
        int iz = static_cast<int>(std::floor(z));
        int iy = static_cast<int>(std::floor(floorY + 0.1f));
        return map.world.getBlock(ix, iy, iz) == BlockType::Air &&
               map.world.getCell(ix, iy - 1, iz).isSolid();
    };

    auto isRatSpotClear = [&](float x, float z, float floorY, float rad,
                              const std::vector<AABB>& obs, const Vec3* ignoreNearBurrow = nullptr) -> bool {
        if (!isRatVoxelWalkable(x, z, floorY) ||
            !isRatVoxelWalkable(x - rad, z - rad, floorY) ||
            !isRatVoxelWalkable(x + rad, z - rad, floorY) ||
            !isRatVoxelWalkable(x - rad, z + rad, floorY) ||
            !isRatVoxelWalkable(x + rad, z + rad, floorY)) {
            if (!ignoreNearBurrow || lengthSq({x - ignoreNearBurrow->x, 0.0f, z - ignoreNearBurrow->z}) > 0.42f * 0.42f) {
                return false;
            }
        }
        AABB body{{x - rad, floorY + 0.03f, z - rad}, {x + rad, floorY + 0.38f, z + rad}};
        for (const auto& ob : obs) {
            if (body.intersects(ob)) return false;
        }
        return true;
    };

    auto steerRatWhiskers = [&](WorldCreature& cr, const Vec3& wantDir, float lookAhead,
                                const std::vector<AABB>& obs, const Vec3* goalBurrow) -> Vec3 {
        float baseAng = std::atan2(wantDir.x, wantDir.z);
        auto rayClearDist = [&](float ang) -> float {
            float dx = std::sin(ang), dz = std::cos(ang);
            const float probes[3] = {0.26f, 0.54f, lookAhead};
            float reached = 0.0f;
            for (float pd : probes) {
                if (!isRatSpotClear(cr.pos.x + dx * pd, cr.pos.z + dz * pd, cr.floorY, 0.17f, obs, goalBurrow)) {
                    return reached;
                }
                reached = pd;
            }
            return lookAhead;
        };

        if (rayClearDist(baseAng) >= lookAhead - 0.01f) {
            return wantDir;
        }

        const float s = (cr.avoidSideSign >= 0.0f) ? 1.0f : -1.0f;
        const float offsets[10] = {
             0.38f * s, -0.38f * s,
             0.78f * s, -0.78f * s,
             1.22f * s, -1.22f * s,
             1.68f * s, -1.68f * s,
             2.35f * s, -2.35f * s
        };

        float bestScore = -1e9f;
        float bestAng = baseAng + PI;
        float bestSide = s;
        for (float off : offsets) {
            float candAng = baseAng + off;
            float clr = rayClearDist(candAng);
            if (clr <= 0.01f) continue;
            float align = std::cos(off);
            float sideBonus = (off * s > 0.0f) ? 0.12f : 0.0f;
            float score = (clr / lookAhead) * 2.2f + align * 0.65f + sideBonus;
            if (score > bestScore) {
                bestScore = score;
                bestAng = candAng;
                bestSide = (off >= 0.0f) ? 1.0f : -1.0f;
            }
        }
        cr.avoidSideSign = bestSide;
        return {std::sin(bestAng), 0.0f, std::cos(bestAng)};
    };

    auto findRatSubcellStep = [&](const Vec3& fromPos, const Vec3& toPos, float floorY,
                                  const std::vector<AABB>& obs) -> Vec3 {
        constexpr float CELL = 0.5f;
        constexpr int R = 16;
        constexpr int W = R * 2 + 1; // 33
        constexpr int N = W * W;     // 1089

        int sx = static_cast<int>(std::floor(fromPos.x / CELL));
        int sz = static_cast<int>(std::floor(fromPos.z / CELL));
        int gx = std::clamp(static_cast<int>(std::floor(toPos.x / CELL)), sx - R, sx + R);
        int gz = std::clamp(static_cast<int>(std::floor(toPos.z / CELL)), sz - R, sz + R);
        if (sx == gx && sz == gz) return toPos;

        std::array<int8_t, N> clearCache{};
        clearCache.fill(-1);
        auto subClear = [&](int cx, int cz) -> bool {
            int lx = cx - sx + R;
            int lz = cz - sz + R;
            if (lx < 0 || lx >= W || lz < 0 || lz >= W) return false;
            int idx = lz * W + lx;
            if (clearCache[idx] >= 0) return clearCache[idx] == 1;
            float wx = (cx + 0.5f) * CELL;
            float wz = (cz + 0.5f) * CELL;
            bool ok = isRatSpotClear(wx, wz, floorY, 0.16f, obs, &toPos);
            clearCache[idx] = ok ? 1 : 0;
            return ok;
        };

        std::array<float, N> gScore{};
        gScore.fill(1e30f);
        std::array<int16_t, N> parent{};
        parent.fill(-1);
        struct ANode {
            float f;
            int16_t idx;
            bool operator>(const ANode& o) const { return f > o.f; }
        };
        std::priority_queue<ANode, std::vector<ANode>, std::greater<ANode>> pq;

        int startIdx = R * W + R;
        int goalIdx = (gz - sz + R) * W + (gx - sx + R);
        gScore[startIdx] = 0.0f;
        parent[startIdx] = static_cast<int16_t>(startIdx);
        pq.push({static_cast<float>(std::hypot(gx - sx, gz - sz)), static_cast<int16_t>(startIdx)});

        static constexpr int DX[8] = {1, -1, 0, 0,  1,  1, -1, -1};
        static constexpr int DZ[8] = {0, 0, 1, -1,  1, -1,  1, -1};
        static constexpr float COST[8] = {1.0f, 1.0f, 1.0f, 1.0f, 1.4142f, 1.4142f, 1.4142f, 1.4142f};

        bool found = false;
        int explored = 0;
        while (!pq.empty() && explored < 650) {
            auto [curF, curIdx] = pq.top();
            pq.pop();
            (void)curF;
            if (curIdx == goalIdx) { found = true; break; }
            int cx = (curIdx % W) - R + sx;
            int cz = (curIdx / W) - R + sz;
            explored++;

            for (int d = 0; d < 8; ++d) {
                int nx = cx + DX[d];
                int nz = cz + DZ[d];
                int nlx = nx - sx + R;
                int nlz = nz - sz + R;
                if (nlx < 0 || nlx >= W || nlz < 0 || nlz >= W) continue;
                int nIdx = nlz * W + nlx;
                bool isGoal = (nIdx == goalIdx);
                if (!isGoal && !subClear(nx, nz)) continue;
                if (d >= 4 && (!subClear(cx + DX[d], cz) || !subClear(cx, cz + DZ[d]))) continue;

                float ng = gScore[curIdx] + COST[d];
                if (ng < gScore[nIdx]) {
                    gScore[nIdx] = ng;
                    parent[nIdx] = curIdx;
                    pq.push({ng + static_cast<float>(std::hypot(gx - nx, gz - nz)), static_cast<int16_t>(nIdx)});
                }
            }
        }
        if (!found) return toPos;
        int cur = goalIdx;
        int prev = goalIdx;
        while (parent[cur] >= 0 && parent[cur] != startIdx) {
            prev = cur;
            cur = parent[cur];
        }
        int pick = (parent[prev] == cur && prev != goalIdx) ? prev : cur;
        float wx = ((pick % W) - R + sx + 0.5f) * CELL;
        float wz = ((pick / W) - R + sz + 0.5f) * CELL;
        return {wx, floorY, wz};
    };

    auto resolveLiveRatCollisions = [&](WorldCreature& cr, float prevY, float& outDoorHit) {
        constexpr float R = 0.17f;
        Vec3 p{cr.pos.x, cr.pos.y + R, cr.pos.z};
        Vec3 dummyV{};
        bool onGround = false;
        resolveNodeWorldCollisions(p, dummyV, R, 0.0f, 1.0f, onGround, outDoorHit, true);
        cr.pos.x = p.x;
        cr.pos.z = p.z;
        int ix = static_cast<int>(std::floor(cr.pos.x));
        int iz = static_cast<int>(std::floor(cr.pos.z));
        int iy = static_cast<int>(std::floor(cr.floorY + 0.1f));
        Cell below = map.world.getCell(ix, iy - 1, iz);
        if (below.isSolid()) {
            float targetY = static_cast<float>(iy - 1) + below.topHeight();
            cr.pos.y = prevY + (targetY - prevY) * std::min(1.0f, dt * 14.0f);
        }
    };

    constexpr float MAX_BURROW_TURN_RATE = 10.0f; // rad/s
    auto turnRatToward = [](float& yaw, float wantYaw, float stepDt, float gain, float maxRate) -> float {
        float diff = wrapAnglePi(wantYaw - yaw);
        float maxStep = maxRate * stepDt;
        float delta = std::clamp(diff * std::min(1.0f, stepDt * gain), -maxStep, maxStep);
        yaw = wrapAnglePi(yaw + delta);
        return diff;
    };

    std::vector<AABB> localRatObs;
    localRatObs.reserve(32);

    for (size_t ci = 0; ci < creatures.size(); ++ci) {
        auto& cr = creatures[ci];
        if (cr.harvested) continue;

        float dxPlayer = cr.pos.x - player.position.x;
        float dyPlayer = cr.pos.y - player.position.y;
        float dzPlayer = cr.pos.z - player.position.z;
        float distPlayerSq = dxPlayer * dxPlayer + dyPlayer * dyPlayer + dzPlayer * dzPlayer;

        if (cr.state == RatState::Dead) {
            if (!cr.ragdoll.active) {
                initRatRagdoll(cr, {0.0f, 0.0f, 0.0f}, 0.0f);
            }
            if (distPlayerSq > RAT_AI_SLEEP_DIST_SQ) continue;
            updateDeadRatRagdoll(cr, dt, dxPlayer, dzPlayer, distPlayerSq);
            continue;
        }

        if (cr.state == RatState::InsideBurrow) {
            cr.hideTimer -= dt;
            if (cr.hideTimer <= 0.0f) {
                int bIdx = (cr.targetBurrowIdx >= 0) ? cr.targetBurrowIdx : cr.burrowIdx;
                if (bIdx >= 0 && bIdx < static_cast<int>(map.ratBurrows.size())) {
                    const auto& br = map.ratBurrows[bIdx];
                    cr.pos = {br.pos.x - br.normalX * 0.30f, br.floorY, br.pos.z - br.normalZ * 0.30f};
                    cr.yaw = std::atan2(static_cast<float>(br.normalX), static_cast<float>(br.normalZ));
                    cr.wanderDirX = static_cast<float>(br.normalX);
                    cr.wanderDirZ = static_cast<float>(br.normalZ);
                    cr.lastWalkCellX = -999999;
                    cr.burrowIdx = bIdx;
                }
                cr.state = RatState::Emerging;
                cr.stateTimer = 0.0f;
                cr.targetBurrowIdx = -1;
                cr.initMarkersFromPose();
                if (distPlayerSq < RAT_AUDIO_DIST_SQ) {
                    audio.play3D(SoundId::RatChirp, cr.pos, 0.55f, 0.45f + 0.1f * static_cast<float>(ci & 3), 0.5f);
                }
            }
            continue;
        }

        if (cr.state == RatState::Emerging) {
            Vec3 prevPos = cr.pos;
            cr.stateTimer += dt;
            float t = std::clamp(cr.stateTimer / 0.24f, 0.0f, 1.0f);
            int bIdx = cr.burrowIdx;
            if (bIdx >= 0 && bIdx < static_cast<int>(map.ratBurrows.size())) {
                const auto& br = map.ratBurrows[bIdx];
                float dOut = -0.30f + 0.82f * (t * t * (3.0f - 2.0f * t));
                cr.pos = {br.pos.x + br.normalX * dOut, br.floorY, br.pos.z + br.normalZ * dOut};
                cr.yaw = std::atan2(static_cast<float>(br.normalX), static_cast<float>(br.normalZ));
            }
            cr.speed = 1.6f;
            cr.gaitPhase += dt * 16.0f;
            localRatObs.clear();
            updateRatMarkersAndPaws(cr, dt, prevPos, localRatObs);
            if (cr.stateTimer >= 0.24f) {
                cr.state = RatState::Roaming;
                cr.stateTimer = 0.0f;
                cr.speed = 0.65f;
                cr.initMarkersFromPose();
            }
            continue;
        }

        if (cr.state == RatState::EnteringBurrow) {
            Vec3 prevPos = cr.pos;
            cr.stateTimer += dt;
            float t = std::clamp(cr.stateTimer / 0.24f, 0.0f, 1.0f);
            int bIdx = (cr.targetBurrowIdx >= 0) ? cr.targetBurrowIdx : cr.burrowIdx;
            if (bIdx >= 0 && bIdx < static_cast<int>(map.ratBurrows.size())) {
                const auto& br = map.ratBurrows[bIdx];
                float dOut = 0.46f - 0.88f * t;
                cr.pos = {br.pos.x + br.normalX * dOut, br.floorY, br.pos.z + br.normalZ * dOut};
                float wantYaw = std::atan2(-static_cast<float>(br.normalX), -static_cast<float>(br.normalZ));
                turnRatToward(cr.yaw, wantYaw, dt, 22.0f, MAX_BURROW_TURN_RATE);
            }
            cr.speed = 3.2f;
            cr.gaitPhase += dt * 26.0f;
            localRatObs.clear();
            updateRatMarkersAndPaws(cr, dt, prevPos, localRatObs);
            if (cr.stateTimer >= 0.24f) {
                cr.state = RatState::InsideBurrow;
                cr.stateTimer = 0.0f;
                cr.hideTimer = settings.ratHideDuration;
            }
            continue;
        }

        if (distPlayerSq > RAT_AI_SLEEP_DIST_SQ) {
            continue;
        }

        cr.animTime += dt;
        Vec3 prevPos = cr.pos;

        bool alertedByPlayer = false;
        if (!godInvisible && cr.state != RatState::Fleeing) {
            cr.aiCheckTimer -= dt;
            if (cr.aiCheckTimer <= 0.0f) {
                cr.aiCheckTimer = 0.08f + static_cast<float>(ci & 7) * 0.005f;
                if (std::abs(player.position.y - cr.floorY) < 2.2f) {
                    Vec3 ratEye{cr.pos.x, cr.pos.y + 0.28f, cr.pos.z};
                    Vec3 toP = target - ratEye;
                    float distSq = lengthSq(toP);
                    if (distSq < RAT_SIGHT_DIST_SQ && distSq > 0.0025f) {
                        float dist = std::sqrt(distSq);
                        float wallT = raycastWorld(ratEye, toP / dist, dist, nullptr, true);
                        if (wallT >= dist - 0.18f) {
                            alertedByPlayer = true;
                        }
                    }
                }
            }
            if (!alertedByPlayer && playerNoiseTimer > 0.0f && playerNoiseRadius > 0.0f &&
                std::abs(playerNoisePos.y - cr.floorY) < 2.5f) {
                float sx = playerNoisePos.x - cr.pos.x;
                float sz = playerNoisePos.z - cr.pos.z;
                if (sx * sx + sz * sz <= playerNoiseRadius * playerNoiseRadius) {
                    alertedByPlayer = true;
                }
            }
            // Also react to systemic acoustic stimuli (coughing in gas, valve/door creaks), masked by active steam!
            if (!alertedByPlayer && !acousticStimuli.empty()) {
                for (const auto& ev : acousticStimuli) {
                    if (ev.age > 0.35f) continue;
                    if (std::abs(ev.pos.y - cr.floorY) > 3.0f) continue;
                    float effR = effectiveAcousticRadius(ev, cr.pos);
                    if (effR <= 0.5f) continue;
                    float sx = ev.pos.x - cr.pos.x;
                    float sz = ev.pos.z - cr.pos.z;
                    if (sx * sx + sz * sz <= effR * effR) {
                        alertedByPlayer = true;
                        break;
                    }
                }
            }
        }

        auto triggerFlee = [&](bool playWheek) {
            cr.state = RatState::Fleeing;
            cr.stateTimer = 0.0f;
            cr.pathTimer = 0.0f;
            cr.hasWaypoint = false;
            int bestB = -1;
            float bestD2 = 22.0f * 22.0f;
            for (size_t bi = 0; bi < map.ratBurrows.size(); ++bi) {
                const auto& br = map.ratBurrows[bi];
                if (std::abs(br.floorY - cr.floorY) > 1.2f) continue;
                float d2 = lengthSq({br.pos.x - cr.pos.x, 0.0f, br.pos.z - cr.pos.z});
                if (d2 < bestD2) {
                    bestD2 = d2;
                    bestB = static_cast<int>(bi);
                }
            }
            cr.targetBurrowIdx = bestB;
            if (playWheek && distPlayerSq < RAT_AUDIO_DIST_SQ) {
                audio.play3D(SoundId::RatWheek, cr.pos, 0.72f, 0.35f + 0.15f * static_cast<float>(ci & 3), 0.5f);
                cr.soundTimer = 1.2f;
            }
        };

        if (alertedByPlayer && cr.state != RatState::Fleeing) {
            triggerFlee(true);
        }

        gatherLocalRatObstacles(cr.pos, cr.floorY, (cr.state == RatState::Fleeing) ? 8.5f : 2.5f, localRatObs);

        if (!godInvisible && std::abs(player.position.y - cr.pos.y) < 1.1f) {
            float pDistSq = dxPlayer * dxPlayer + dzPlayer * dzPlayer;
            if (pDistSq < 0.52f * 0.52f && pDistSq > 1e-6f) {
                float pDist = std::sqrt(pDistSq);
                float push = (0.52f - pDist);
                cr.pos.x += (dxPlayer / pDist) * push;
                cr.pos.z += (dzPlayer / pDist) * push;
                if (cr.state != RatState::Fleeing) triggerFlee(true);
            }
        }
        for (const auto& e : enemies) {
            if (!e.alive || std::abs(e.pos.y - cr.pos.y) > 1.2f) continue;
            float ex = cr.pos.x - e.pos.x;
            float ez = cr.pos.z - e.pos.z;
            float minR = e.radius + 0.24f;
            float eD2 = ex * ex + ez * ez;
            if (eD2 < minR * minR && eD2 > 1e-6f) {
                float eD = std::sqrt(eD2);
                cr.pos.x += (ex / eD) * (minR - eD);
                cr.pos.z += (ez / eD) * (minR - eD);
                if (cr.state != RatState::Fleeing) triggerFlee(true);
            } else if (eD2 < 2.2f * 2.2f && cr.state != RatState::Fleeing) {
                triggerFlee(true);
            }
        }
        for (size_t oj = 0; oj < creatures.size(); ++oj) {
            if (oj == ci) continue;
            const auto& other = creatures[oj];
            if (other.harvested || other.state == RatState::Dead || other.state == RatState::InsideBurrow) continue;
            if (std::abs(other.pos.y - cr.pos.y) > 0.6f) continue;
            float rx = cr.pos.x - other.pos.x;
            float rz = cr.pos.z - other.pos.z;
            float rD2 = rx * rx + rz * rz;
            if (rD2 < 0.32f * 0.32f && rD2 > 1e-6f) {
                float rD = std::sqrt(rD2);
                float sep = (0.32f - rD) * 0.5f;
                cr.pos.x += (rx / rD) * sep;
                cr.pos.z += (rz / rD) * sep;
            }
        }

        float prevY = cr.pos.y;
        float prevYaw = cr.yaw;
        float doorHitSpeed = 0.0f;
        float intendedStep = 0.0f;

        if (cr.state == RatState::Fleeing) {
            Vec3 moveDir{};
            const Vec3* goalBurrowPtr = nullptr;
            Vec3 goalBurrowVec{};
            bool hasBurrowGoal = (cr.targetBurrowIdx >= 0 && cr.targetBurrowIdx < static_cast<int>(map.ratBurrows.size()));
            if (hasBurrowGoal) {
                const auto& br = map.ratBurrows[cr.targetBurrowIdx];
                goalBurrowVec = {br.pos.x + br.normalX * 0.38f, cr.floorY, br.pos.z + br.normalZ * 0.38f};
                goalBurrowPtr = &goalBurrowVec;
                Vec3 toB{goalBurrowVec.x - cr.pos.x, 0.0f, goalBurrowVec.z - cr.pos.z};
                float distBSq = lengthSq(toB);
                if (distBSq < 0.52f * 0.52f) {
                    cr.state = RatState::EnteringBurrow;
                    cr.stateTimer = 0.0f;
                    cr.burrowIdx = cr.targetBurrowIdx;
                    if (distPlayerSq < RAT_AUDIO_DIST_SQ) {
                        audio.play3D(SoundId::RatChirp, cr.pos, 0.50f, 0.7f, 0.5f);
                    }
                    continue;
                }

                cr.pathTimer -= dt;
                if (cr.pathTimer <= 0.0f || !cr.hasWaypoint ||
                    lengthSq({cr.nextWaypoint.x - cr.pos.x, 0.0f, cr.nextWaypoint.z - cr.pos.z}) < 0.25f * 0.25f) {
                    cr.nextWaypoint = findRatSubcellStep(cr.pos, goalBurrowVec, cr.floorY, localRatObs);
                    cr.hasWaypoint = true;
                    cr.pathTimer = 0.20f;
                }
                Vec3 toWp{cr.nextWaypoint.x - cr.pos.x, 0.0f, cr.nextWaypoint.z - cr.pos.z};
                float wpD2 = lengthSq(toWp);
                moveDir = (wpD2 > 1e-5f) ? (toWp / std::sqrt(wpD2)) : (toB / std::max(std::sqrt(distBSq), 0.001f));
            } else {
                Vec3 away{cr.pos.x - player.position.x, 0.0f, cr.pos.z - player.position.z};
                float dSq = lengthSq(away);
                moveDir = (dSq > 0.0001f) ? (away / std::sqrt(dSq)) : Vec3{cr.wanderDirX, 0.0f, cr.wanderDirZ};
            }

            moveDir = steerRatWhiskers(cr, moveDir, 0.85f, localRatObs, goalBurrowPtr);

            float wantYaw = std::atan2(moveDir.x, moveDir.z);
            float yawDiff = turnRatToward(cr.yaw, wantYaw, dt, 14.0f, 8.5f);

            float turnArcScale = std::clamp(std::cos(yawDiff) * 0.65f + 0.35f, 0.28f, 1.0f);
            float fleeSpeed = 3.65f * turnArcScale;
            intendedStep = fleeSpeed * dt;
            float nx = cr.pos.x + moveDir.x * intendedStep;
            float nz = cr.pos.z + moveDir.z * intendedStep;
            if (isRatSpotClear(nx, nz, cr.floorY, 0.16f, localRatObs, goalBurrowPtr)) {
                cr.pos.x = nx;
                cr.pos.z = nz;
            } else if (isRatSpotClear(nx, cr.pos.z, cr.floorY, 0.16f, localRatObs, goalBurrowPtr)) {
                cr.pos.x = nx;
            } else if (isRatSpotClear(cr.pos.x, nz, cr.floorY, 0.16f, localRatObs, goalBurrowPtr)) {
                cr.pos.z = nz;
            }
            resolveLiveRatCollisions(cr, prevY, doorHitSpeed);
            cr.speed = fleeSpeed;
            cr.gaitPhase += dt * 24.0f * turnArcScale;

            cr.soundTimer -= dt;
            if (cr.soundTimer <= 0.0f) {
                cr.soundTimer = 0.9f + static_cast<float>(ci & 3) * 0.25f;
                if (distPlayerSq < RAT_AUDIO_DIST_SQ) {
                    audio.play3D(SoundId::RatWheek, cr.pos, 0.62f, 0.4f + 0.15f * static_cast<float>(ci & 3), 0.5f);
                }
            }
        } else {
            if (cr.wanderPauseTimer > 0.0f) {
                cr.wanderPauseTimer -= dt;
                cr.speed = 0.0f;
            } else {
                cr.wanderTimer -= dt;
                if (cr.wanderTimer <= 0.0f) {
                    Rng wRng(static_cast<uint64_t>(ci * 7919ULL + static_cast<int>(cr.animTime * 100.0f)));
                    if (wRng.chance(0.26f)) {
                        cr.wanderPauseTimer = 0.50f + wRng.nextFloat() * 0.70f;
                    }
                    float ang = wRng.nextFloat() * 6.28318f;
                    cr.wanderDirX = std::sin(ang);
                    cr.wanderDirZ = std::cos(ang);
                    cr.wanderTimer = 1.6f + wRng.nextFloat() * 2.4f;
                }

                Vec3 steered = steerRatWhiskers(cr, {cr.wanderDirX, 0.0f, cr.wanderDirZ}, 0.75f, localRatObs, nullptr);
                cr.wanderDirX = steered.x;
                cr.wanderDirZ = steered.z;

                float wantYaw = std::atan2(cr.wanderDirX, cr.wanderDirZ);
                float diff = turnRatToward(cr.yaw, wantYaw, dt, 6.5f, 4.2f);

                float turnArcScale = std::clamp(std::cos(diff) * 0.65f + 0.35f, 0.28f, 1.0f);
                float roamSpeed = 0.65f * turnArcScale;
                intendedStep = roamSpeed * dt;
                float nx = cr.pos.x + cr.wanderDirX * intendedStep;
                float nz = cr.pos.z + cr.wanderDirZ * intendedStep;
                if (isRatSpotClear(nx, nz, cr.floorY, 0.16f, localRatObs)) {
                    cr.pos.x = nx;
                    cr.pos.z = nz;
                } else if (isRatSpotClear(nx, cr.pos.z, cr.floorY, 0.16f, localRatObs)) {
                    cr.pos.x = nx;
                } else if (isRatSpotClear(cr.pos.x, nz, cr.floorY, 0.16f, localRatObs)) {
                    cr.pos.z = nz;
                } else {
                    cr.wanderDirX = -cr.wanderDirX;
                    cr.wanderDirZ = -cr.wanderDirZ;
                    cr.wanderTimer = 1.1f;
                }
                cr.speed = roamSpeed;
                cr.gaitPhase += dt * 9.5f * turnArcScale;
            }
            resolveLiveRatCollisions(cr, prevY, doorHitSpeed);

            cr.soundTimer -= dt;
            if (cr.soundTimer <= 0.0f) {
                Rng sRng(static_cast<uint64_t>(ci * 3571ULL + static_cast<int>(cr.animTime * 60.0f)));
                cr.soundTimer = 1.8f + sRng.nextFloat() * 2.8f;
                if (distPlayerSq < RAT_AUDIO_DIST_SQ) {
                    SoundId sid = sRng.chance(0.60f) ? SoundId::RatChirp : SoundId::RatPurr;
                    audio.play3D(sid, cr.pos, 0.45f, sRng.nextFloat(), 0.5f);
                }
            }
        }

        if (intendedStep > 1e-4f) {
            float actualMove = std::hypot(cr.pos.x - prevPos.x, cr.pos.z - prevPos.z);
            if (actualMove < intendedStep * 0.28f) {
                cr.stuckTimer += dt;
                if (cr.stuckTimer >= 0.14f) {
                    cr.stuckTimer = 0.0f;
                    cr.avoidSideSign = -cr.avoidSideSign;
                    cr.hasWaypoint = false;
                    float bestClear = -1.0f;
                    float bestEscapeAng = cr.yaw + PI;
                    for (int k = 0; k < 12; ++k) {
                        float a = cr.yaw + static_cast<float>(k) * (2.0f * PI / 12.0f);
                        float dx = std::sin(a), dz = std::cos(a);
                        float reach = 0.0f;
                        for (float d = 0.25f; d <= 1.0f; d += 0.25f) {
                            if (!isRatSpotClear(cr.pos.x + dx * d, cr.pos.z + dz * d, cr.floorY, 0.16f, localRatObs)) break;
                            reach = d;
                        }
                        if (reach > bestClear) {
                            bestClear = reach;
                            bestEscapeAng = a;
                        }
                    }
                    cr.wanderDirX = std::sin(bestEscapeAng);
                    cr.wanderDirZ = std::cos(bestEscapeAng);
                    cr.wanderTimer = 1.2f;
                    if (cr.state == RatState::Fleeing && bestClear < 0.25f) {
                        cr.targetBurrowIdx = -1;
                    }
                }
            } else {
                cr.stuckTimer = 0.0f;
            }
        }

        if (doorHitSpeed > 0.35f) {
            if (cr.state != RatState::Fleeing) triggerFlee(true);
            if (doorHitSpeed > 3.5f) {
                initRatRagdoll(cr, {cr.pos.x - player.position.x, 0.2f, cr.pos.z - player.position.z}, 2.8f);
                if (distPlayerSq < RAT_AUDIO_DIST_SQ) {
                    audio.play3D(SoundId::RatSqueal, cr.pos, 0.85f, 0.5f, 0.5f);
                }
                continue;
            }
        }

        float dYaw = wrapAnglePi(cr.yaw - prevYaw);
        cr.turnRate = std::clamp(dYaw / std::max(dt, 1e-4f), -8.5f, 8.5f);

        updateRatMarkersAndPaws(cr, dt, prevPos, localRatObs);
    }
}

} // namespace mega
