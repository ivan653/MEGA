#include "game/GameWorld.hpp"
#include "core/Rng.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <queue>
#include <vector>

namespace mega {

int GameWorld::playerHiddenLockerIdx() const {
    AABB pBox = player.boundingBox();
    for (size_t i = 0; i < doors.size(); ++i) {
        if (!doors[i].isLocker) continue;
        if (doors[i].angle < 0.55f && doors[i].lockerInterior.intersects(pBox)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void GameWorld::spawnRobotsInLoadedRegions() {
    // Remove robots from unloaded regions
    int keepRadius = settings.streamRadius + 1;
    enemies.erase(
        std::remove_if(enemies.begin(), enemies.end(),
                       [&](const Enemy& e) {
                           return std::abs(e.regX - map.currentRegX) > keepRadius ||
                                  std::abs(e.regZ - map.currentRegZ) > keepRadius;
                       }),
        enemies.end());

    // UtilityComplex is the starting biome: no robots spawn here (fauna-only ecology).
    // Robot AI/IK remains intact for future biomes and unit tests.
    if (map.activeBiome == BiomeType::UtilityComplex) {
        return;
    }

    // Spawn 2-3 robots in each newly loaded region
    for (const auto& reg : map.loadedRegions) {
        int rx = reg.first, rz = reg.second;
        int existing = 0;
        for (const auto& e : enemies) {
            if (e.regX == rx && e.regZ == rz) existing++;
        }
        if (existing > 0) continue;

        std::vector<const CorridorSegment*> regSegs;
        for (const auto& seg : map.corridors) {
            if (seg.regX == rx && seg.regZ == rz) regSegs.push_back(&seg);
        }
        if (regSegs.empty()) continue;

        uint64_t rSeed = map.seed ^ (static_cast<uint64_t>(static_cast<uint32_t>(rx)) * 0x9E3779B9ULL) ^
                         (static_cast<uint64_t>(static_cast<uint32_t>(rz)) * 0xBF58476DULL);
        Rng rng(rSeed);
        int want = rng.rangeInt(2, 3);

        for (int i = 0; i < want * 4 && existing < want; ++i) {
            const auto* seg = regSegs[rng.rangeInt(0, static_cast<int>(regSegs.size()) - 1)];
            float px, pz;
            int dx = 0, dz = 0;
            if (seg->alongX) {
                int minX = std::min(seg->x0, seg->x1) + 4;
                int maxX = std::max(seg->x0, seg->x1) - 4;
                if (maxX <= minX) continue;
                px = static_cast<float>(rng.rangeInt(minX, maxX)) + 0.5f;
                pz = static_cast<float>(seg->z0) + seg->width * 0.5f;
                dx = rng.chance(0.5f) ? 1 : -1;
            } else {
                int minZ = std::min(seg->z0, seg->z1) + 4;
                int maxZ = std::max(seg->z0, seg->z1) - 4;
                if (maxZ <= minZ) continue;
                px = static_cast<float>(seg->x0) + seg->width * 0.5f;
                pz = static_cast<float>(rng.rangeInt(minZ, maxZ)) + 0.5f;
                dz = rng.chance(0.5f) ? 1 : -1;
            }

            Vec3 cand{px, 1.0f, pz};
            // Robots ONLY spawn within 500m of the 2km^2 biome edge (max(|x-64|, |z-64|) >= 204m)
            if (!MegaGenerator::isRobotSpawnAllowed(px, pz)) continue;
            if (lengthSq(cand - map.spawnPos) < 14.0f * 14.0f) continue;

            int ix = static_cast<int>(std::floor(px));
            int iz = static_cast<int>(std::floor(pz));
            if (map.world.getBlock(ix, 1, iz) != BlockType::Air ||
                map.world.getBlock(ix, 2, iz) != BlockType::Air) {
                continue;
            }

            Enemy e;
            e.pos = cand;
            e.dirX = dx;
            e.dirZ = dz;
            e.pendingDirX = dx;
            e.pendingDirZ = dz;
            e.yaw = std::atan2(static_cast<float>(dx), static_cast<float>(dz));
            e.movePulseTimer = rng.nextFloat() * 1.5f;
            e.regX = rx;
            e.regZ = rz;
            enemies.push_back(e);
            existing++;
        }
    }
}

void GameWorld::updateRobots(float dt, AudioEngine& audio) {
    // Robot Enemies AI (uses UN-LEANED detectionEyePosition() so Q/E corner peeking NEVER triggers enemies!)
    Vec3 target = player.detectionEyePosition();
    auto isWalkable = [&](float x, float z) -> bool {
        int ix = static_cast<int>(std::floor(x));
        int iz = static_cast<int>(std::floor(z));
        return map.world.getCell(ix, 0, iz).isSolid() &&
               map.world.getBlock(ix, 1, iz) == BlockType::Air &&
               map.world.getBlock(ix, 2, iz) == BlockType::Air;
    };

    // Checks robot body footprint against both WorldGrid walls and nearby prop colliders
    auto isFootprintClear = [&](float x, float z, float rad, const std::vector<AABB>& props) -> bool {
        if (!isWalkable(x - rad, z - rad) || !isWalkable(x + rad, z - rad) ||
            !isWalkable(x - rad, z + rad) || !isWalkable(x + rad, z + rad)) {
            return false;
        }
        AABB body{{x - rad, 1.05f, z - rad}, {x + rad, 2.35f, z + rad}};
        for (const auto& pc : props) {
            if (body.intersects(pc)) return false;
        }
        return true;
    };

    // Measure exact corridor centerline & half-width along perpendicular axis (exact integer voxel walls, zero jitter)
    auto measureCorridorCenter = [&](float x, float z, int /*axisX*/, int axisZ,
                                     float& outCenter, float& outHalfWidth) -> bool {
        bool scanX = (axisZ != 0); // Moving along Z -> corridor width is along X
        int ix = static_cast<int>(std::floor(x));
        int iz = static_cast<int>(std::floor(z));
        int base = scanX ? ix : iz;
        int minC = base;
        int maxC = base;
        while (minC > base - 4) {
            int cx = scanX ? (minC - 1) : ix;
            int cz = scanX ? iz : (minC - 1);
            if (!isWalkable(cx + 0.5f, cz + 0.5f)) break;
            minC--;
        }
        while (maxC < base + 4) {
            int cx = scanX ? (maxC + 1) : ix;
            int cz = scanX ? iz : (maxC + 1);
            if (!isWalkable(cx + 0.5f, cz + 0.5f)) break;
            maxC++;
        }
        int span = maxC - minC + 1;
        if (span > 5) return false; // Wide open intersection/hall, not a bounded corridor
        outCenter = 0.5f * static_cast<float>(minC + maxC + 1);
        outHalfWidth = 0.5f * static_cast<float>(span);
        return true;
    };

    // Center-seeking 8-neighbor weighted A* (flat local 81x81 grid, zero heap hash maps, no corner cutting)
    auto findNextStepAStar = [&](const Vec3& fromPos, const Vec3& toPos) -> Vec3 {
        int sx = static_cast<int>(std::floor(fromPos.x));
        int sz = static_cast<int>(std::floor(fromPos.z));
        int gx = static_cast<int>(std::floor(toPos.x));
        int gz = static_cast<int>(std::floor(toPos.z));
        if (sx == gx && sz == gz) return toPos;

        constexpr int R = 40;
        constexpr int W = R * 2 + 1; // 81
        constexpr int N = W * W;     // 6561

        if (std::abs(gx - sx) > R || std::abs(gz - sz) > R) {
            gx = std::clamp(gx, sx - R, sx + R);
            gz = std::clamp(gz, sz - R, sz + R);
        }

        AABB searchBounds{{fromPos.x - 42.0f, 0.5f, fromPos.z - 42.0f},
                          {fromPos.x + 42.0f, 3.0f, fromPos.z + 42.0f}};
        std::vector<AABB> localProps;
        localProps.reserve(64);
        for (const auto& pc : map.world.propColliders()) {
            if (searchBounds.intersects(pc)) localProps.push_back(pc);
        }

        // Lazy walkability cache: -1 = unknown, 0 = blocked, 1 = open
        std::array<int8_t, N> walkCache{};
        walkCache.fill(-1);

        auto isCellClear = [&](int ix, int iz) -> bool {
            int lx = ix - sx + R;
            int lz = iz - sz + R;
            if (lx < 0 || lx >= W || lz < 0 || lz >= W) return false;
            int idx = lz * W + lx;
            if (walkCache[idx] >= 0) return walkCache[idx] == 1;
            bool ok = (map.world.getBlock(ix, 1, iz) == BlockType::Air &&
                       map.world.getBlock(ix, 2, iz) == BlockType::Air);
            if (ok) {
                AABB cellBox{{ix + 0.22f, 1.0f, iz + 0.22f}, {ix + 0.78f, 2.5f, iz + 0.78f}};
                for (const auto& pc : localProps) {
                    if (cellBox.intersects(pc)) { ok = false; break; }
                }
            }
            walkCache[idx] = ok ? 1 : 0;
            return ok;
        };

        // Corridor-center preference: cells adjacent to walls/props get a higher cost so A* stays on centerline!
        auto cellCenterPenalty = [&](int ix, int iz) -> float {
            int blockedAdj = 0;
            if (!isCellClear(ix + 1, iz)) blockedAdj++;
            if (!isCellClear(ix - 1, iz)) blockedAdj++;
            if (!isCellClear(ix, iz + 1)) blockedAdj++;
            if (!isCellClear(ix, iz - 1)) blockedAdj++;
            return (blockedAdj > 0) ? (0.75f * static_cast<float>(blockedAdj)) : 0.0f;
        };

        std::array<float, N> gScore{};
        gScore.fill(1e30f);
        std::array<int16_t, N> parent{};
        parent.fill(-1);

        struct Node {
            float f;
            int16_t idx;
            bool operator>(const Node& o) const { return f > o.f; }
        };
        std::priority_queue<Node, std::vector<Node>, std::greater<Node>> pq;

        int startIdx = R * W + R;
        int goalIdx = (gz - sz + R) * W + (gx - sx + R);
        gScore[startIdx] = 0.0f;
        parent[startIdx] = static_cast<int16_t>(startIdx);
        pq.push({static_cast<float>(std::hypot(gx - sx, gz - sz)), static_cast<int16_t>(startIdx)});

        static constexpr int DX[8] = {1, -1, 0, 0,  1,  1, -1, -1};
        static constexpr int DZ[8] = {0, 0, 1, -1,  1, -1,  1, -1};
        static constexpr float STEP_COST[8] = {1.0f, 1.0f, 1.0f, 1.0f, 1.4142f, 1.4142f, 1.4142f, 1.4142f};

        bool found = false;
        int explored = 0;
        while (!pq.empty() && explored < 2200) {
            auto [curF, curIdx] = pq.top();
            pq.pop();
            (void)curF;
            if (curIdx == goalIdx) {
                found = true;
                break;
            }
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
                if (!isGoal && !isCellClear(nx, nz)) continue;
                // Strict no-corner-cutting for diagonal steps: BOTH adjacent cardinal cells must be open!
                if (d >= 4) {
                    if (!isCellClear(cx + DX[d], cz) || !isCellClear(cx, cz + DZ[d])) continue;
                }

                float ng = gScore[curIdx] + STEP_COST[d] + (isGoal ? 0.0f : cellCenterPenalty(nx, nz));
                if (ng < gScore[nIdx]) {
                    gScore[nIdx] = ng;
                    parent[nIdx] = curIdx;
                    float h = static_cast<float>(std::hypot(gx - nx, gz - nz));
                    pq.push({ng + h, static_cast<int16_t>(nIdx)});
                }
            }
        }

        if (!found) return toPos;

        int cur = goalIdx;
        while (parent[cur] >= 0 && parent[cur] != startIdx) {
            cur = parent[cur];
        }
        int nextX = (cur % W) - R + sx;
        int nextZ = (cur / W) - R + sz;

        // Snap waypoint cleanly to the exact corridor centerline when walking straight along a corridor
        float wx = nextX + 0.5f;
        float wz = nextZ + 0.5f;
        int stepDx = nextX - sx;
        int stepDz = nextZ - sz;
        if (stepDx == 0 || stepDz == 0) {
            float cLat = 0.0f, hW = 0.0f;
            if (measureCorridorCenter(wx, wz, stepDx, stepDz, cLat, hW)) {
                if (stepDx == 0 && isCellClear(static_cast<int>(std::floor(cLat)), nextZ)) wx = cLat;
                else if (stepDz == 0 && isCellClear(nextX, static_cast<int>(std::floor(cLat)))) wz = cLat;
            }
        }
        return {wx, 1.0f, wz};
    };

    // =========================================================================
    // COOPERATIVE ROBOT-VS-ROBOT PASSING NEGOTIATION ("Домовленість про розходження")
    // When two robots approach within 5.5m, they mutually commit to opposite sides
    // of the corridor so they smoothly pass diagonally without deadlocking or rubbing!
    // =========================================================================
    for (auto& e : enemies) {
        if (e.yieldTimer > 0.0f) {
            e.yieldTimer = std::max(0.0f, e.yieldTimer - dt);
            if (e.yieldTimer <= 0.0f) {
                e.yieldPartnerIdx = -1;
                e.yieldLateralDirX = 0.0f;
                e.yieldLateralDirZ = 0.0f;
            }
        }
    }
    for (size_t i = 0; i < enemies.size(); ++i) {
        if (!enemies[i].alive) continue;
        for (size_t j = i + 1; j < enemies.size(); ++j) {
            if (!enemies[j].alive) continue;
            float dx = enemies[j].pos.x - enemies[i].pos.x;
            float dz = enemies[j].pos.z - enemies[i].pos.z;
            float distSq = dx * dx + dz * dz;
            if (distSq > 5.5f * 5.5f || distSq < 1e-4f) continue;

            float dist = std::sqrt(distSq);
            Vec3 axis{dx / dist, 0.0f, dz / dist};
            Vec3 fwdI{std::sin(enemies[i].yaw), 0.0f, std::cos(enemies[i].yaw)};
            Vec3 fwdJ{std::sin(enemies[j].yaw), 0.0f, std::cos(enemies[j].yaw)};

            // Check if they are heading toward each other or overlapping in the same corridor
            bool approaching = (dot(fwdI, axis) > 0.15f || dot(fwdJ, Vec3{-axis.x, 0.0f, -axis.z}) > 0.15f || dist < 1.8f);
            if (!approaching) continue;

            // Keep existing negotiated sides while still passing the same partner
            if (enemies[i].yieldPartnerIdx == static_cast<int>(j) &&
                enemies[j].yieldPartnerIdx == static_cast<int>(i) &&
                enemies[i].yieldTimer > 0.0f && enemies[j].yieldTimer > 0.0f) {
                enemies[i].yieldTimer = 0.85f;
                enemies[j].yieldTimer = 0.85f;
                continue;
            }

            // Compute mutually opposite passing directions (right-hand rule, flipped if wall blocks)
            Vec3 rightOfAxis{-axis.z, 0.0f, axis.x};
            Vec3 mid = (enemies[i].pos + enemies[j].pos) * 0.5f;
            float posClear = 0.0f, negClear = 0.0f;
            for (float s = 0.3f; s <= 1.2f; s += 0.3f) {
                if (isWalkable(mid.x + rightOfAxis.x * s, mid.z + rightOfAxis.z * s)) posClear = s;
                if (isWalkable(mid.x - rightOfAxis.x * s, mid.z - rightOfAxis.z * s)) negClear = s;
            }
            float signI = (posClear >= negClear) ? 1.0f : -1.0f;

            enemies[i].yieldPartnerIdx = static_cast<int>(j);
            enemies[i].yieldLateralDirX = rightOfAxis.x * signI;
            enemies[i].yieldLateralDirZ = rightOfAxis.z * signI;
            enemies[i].yieldTimer = 1.2f;

            enemies[j].yieldPartnerIdx = static_cast<int>(i);
            enemies[j].yieldLateralDirX = -rightOfAxis.x * signI;
            enemies[j].yieldLateralDirZ = -rightOfAxis.z * signI;
            enemies[j].yieldTimer = 1.2f;
        }
    }

    // Helper lambdas for exact locker door geometry (handle, outward corridor normal, walkable stand point)
    auto doorHandlePos = [](const HingeDoor& d) -> Vec3 {
        float y = d.currentYaw();
        Vec3 leafDir{std::cos(y), 0.0f, -std::sin(y)};
        float handleX = std::max(0.07f, d.width - 0.08f);
        return d.hingePos + leafDir * handleX + Vec3{0.0f, d.height * 0.48f, 0.0f};
    };
    auto lockerDoorClosedMid = [](const HingeDoor& d) -> Vec3 {
        Vec3 closedDir{std::cos(d.closedYaw), 0.0f, -std::sin(d.closedYaw)};
        return d.hingePos + closedDir * (d.width * 0.5f);
    };
    auto lockerOutwardNormal = [&](const HingeDoor& d) -> Vec3 {
        Vec3 lc{
            0.5f * (d.lockerInterior.min.x + d.lockerInterior.max.x),
            1.0f,
            0.5f * (d.lockerInterior.min.z + d.lockerInterior.max.z)
        };
        Vec3 dMid = lockerDoorClosedMid(d);
        Vec3 n{dMid.x - lc.x, 0.0f, dMid.z - lc.z};
        float len = length(n);
        return (len > 1e-4f) ? (n / len) : Vec3{0.0f, 0.0f, 1.0f};
    };
    auto lockerStandPos = [&](const HingeDoor& d) -> Vec3 {
        Vec3 dMid = lockerDoorClosedMid(d);
        Vec3 outN = lockerOutwardNormal(d);
        for (float distOut : {0.92f, 0.78f, 1.10f, 0.65f}) {
            Vec3 cand{dMid.x + outN.x * distOut, 1.0f, dMid.z + outN.z * distOut};
            if (isWalkable(cand.x, cand.z)) return cand;
        }
        return Vec3{dMid.x + outN.x * 0.90f, 1.0f, dMid.z + outN.z * 0.90f};
    };

    // Detect if player is physically inside ANY locker interior (even while door is still closing!)
    int playerInAnyLockerIdx = -1;
    {
        AABB pBox = player.boundingBox();
        for (size_t di = 0; di < doors.size(); ++di) {
            if (doors[di].isLocker && doors[di].lockerInterior.intersects(pBox)) {
                playerInAnyLockerIdx = static_cast<int>(di);
                break;
            }
        }
    }

    Rng aiRng(static_cast<uint64_t>(player.position.x * 100.0f + player.position.z * 37.0f + enemies.size()));

    for (size_t eIdx = 0; eIdx < enemies.size(); ++eIdx) {
        auto& e = enemies[eIdx];
        if (!e.alive) continue;
        e.handIkActive[0] = false;
        e.handIkActive[1] = false;
        if (e.attackCooldown > 0.0f) e.attackCooldown -= dt;
        if (e.hurtFlash > 0.0f) e.hurtFlash -= dt;
        if (e.decisionCooldown > 0.0f) e.decisionCooldown -= dt;

        // Pre-filter nearby props for this robot's local obstacle avoidance
        AABB robotPropBounds{{e.pos.x - 4.5f, 0.5f, e.pos.z - 4.5f},
                             {e.pos.x + 4.5f, 3.0f, e.pos.z + 4.5f}};
        std::vector<AABB> nearProps;
        nearProps.reserve(16);
        for (const auto& pc : map.world.propColliders()) {
            if (robotPropBounds.intersects(pc)) nearProps.push_back(pc);
        }

        Vec3 eEye = {e.pos.x, e.pos.y + 2.12f, e.pos.z};
        Vec3 toPlayer = target - eEye;
        float dist = length(toPlayer);

        // Check line-of-sight to player (disabled when God Mode Invisibility is ON!)
        bool canSeePlayer = false;
        if (!godInvisible && dist <= 30.0f && dist > 0.1f) {
            Vec3 forward{std::sin(e.yaw), 0.0f, std::cos(e.yaw)};
            Vec3 toPlayerHoriz = normalize({toPlayer.x, 0.0f, toPlayer.z});
            bool inCone = (e.aiState == EnemyAIState::Chase || e.aiState == EnemyAIState::InvestigateLastSeen)
                              ? (dot(forward, toPlayerHoriz) > -0.2f)
                              : (dot(forward, toPlayerHoriz) > 0.35f);
            if (inCone) {
                Vec3 dir = toPlayer / dist;
                float wall = raycastWorld(eEye, dir, dist);
                bool blockedByDoor = false;
                for (const auto& d : doors) {
                    if (d.angle < 0.65f) {
                        float dtHit = 0.0f;
                        if (rayIntersectAABB(eEye, dir, d.worldBounds(), dist, dtHit)) {
                            blockedByDoor = true;
                            break;
                        }
                    }
                }
                if (wall >= dist - 0.08f && !blockedByDoor) {
                    canSeePlayer = true;
                }
            }
        }

        // If God Mode invisibility was toggled on during a chase, drop aggro immediately
        if (godInvisible && (e.aiState == EnemyAIState::Chase || e.aiState == EnemyAIState::InvestigateLastSeen)) {
            e.aiState = EnemyAIState::ReturnToAggro;
            e.alerted = false;
            e.sawPlayerEnterLockerIdx = -1;
            e.openingDoorIdx = -1;
            e.doorInteractTimer = 0.0f;
            e.pathTimer = 0.0f;
        }

        // If robot was actively chasing/seeing the player and the player enters or closes a locker in front of it,
        // check unobstructed LOS to the FRONT OUTSIDE of the locker door (so locker's own walls don't occlude it!)
        if (!godInvisible && playerInAnyLockerIdx >= 0 &&
            (e.aiState == EnemyAIState::Chase || e.aiState == EnemyAIState::InvestigateLastSeen)) {
            const auto& ld = doors[playerInAnyLockerIdx];
            Vec3 dMid = lockerDoorClosedMid(ld);
            Vec3 outN = lockerOutwardNormal(ld);
            Vec3 doorFrontEye = dMid + outN * 0.55f + Vec3{0.0f, 0.85f, 0.0f};
            float dFront = length(doorFrontEye - eEye);
            bool nearLastSeen = length({e.lastSeenPos.x - dMid.x, 0.0f, e.lastSeenPos.z - dMid.z}) < 3.5f;
            if ((e.aiState == EnemyAIState::Chase || nearLastSeen || e.sawPlayerEnterLockerIdx == playerInAnyLockerIdx) &&
                dFront <= 28.0f &&
                (dFront < 0.8f || raycastWorld(eEye, normalize(doorFrontEye - eEye), dFront) >= dFront - 0.35f)) {
                e.sawPlayerEnterLockerIdx = playerInAnyLockerIdx;
                e.lastSeenPos = lockerStandPos(ld);
            }
        }
        if (playerInAnyLockerIdx < 0 && e.openingDoorIdx < 0 && e.sawPlayerEnterLockerIdx >= 0 && canSeePlayer) {
            e.sawPlayerEnterLockerIdx = -1;
        }

        if (canSeePlayer && e.openingDoorIdx < 0) {
            if (e.aiState == EnemyAIState::Patrol || e.aiState == EnemyAIState::ReturnToAggro) {
                e.aggroOrigin = e.pos;
                e.alertPulseTimer = 0.0f;
            }
            e.aiState = EnemyAIState::Chase;
            e.alerted = true;
            e.lastSeenPos = (e.sawPlayerEnterLockerIdx >= 0 && e.sawPlayerEnterLockerIdx < static_cast<int>(doors.size()))
                                ? lockerStandPos(doors[e.sawPlayerEnterLockerIdx])
                                : player.position;
        } else if (e.aiState == EnemyAIState::Chase && !canSeePlayer) {
            e.aiState = EnemyAIState::InvestigateLastSeen;
            e.pathTimer = 0.0f;
            if (e.sawPlayerEnterLockerIdx >= 0 && e.sawPlayerEnterLockerIdx < static_cast<int>(doors.size())) {
                e.lastSeenPos = lockerStandPos(doors[e.sawPlayerEnterLockerIdx]);
            }
        }

        Vec3 prevPos = e.pos;

        if (e.aiState == EnemyAIState::Patrol) {
            e.alerted = false;
            if (e.turnPauseTimer > 0.0f) {
                e.turnPauseTimer -= dt;
                e.movePulseTimer = 0.0f;
                float targetYaw = std::atan2(static_cast<float>(e.pendingDirX),
                                             static_cast<float>(e.pendingDirZ));
                float diff = wrapAnglePi(targetYaw - e.yaw);
                e.yaw += diff * std::min(1.0f, dt * 6.0f);
                if (e.turnPauseTimer <= 0.0f) {
                    e.dirX = e.pendingDirX;
                    e.dirZ = e.pendingDirZ;
                    e.yaw = targetYaw;
                }
            } else {
                // Steady patrol velocity from GameSettings (default 0.44 m/s -> 1 step per 1.50s)
                const float PATROL_SPEED = settings.enemyPatrolSpeed;
                int perpX = -e.dirZ, perpZ = e.dirX;

                // Measure corridor centerline & half-width
                float centerLat = (perpX != 0) ? e.pos.x : e.pos.z;
                float halfW = 1.2f;
                bool inBoundedCorridor = measureCorridorCenter(e.pos.x, e.pos.z, e.dirX, e.dirZ, centerLat, halfW);
                float maxSafeOffset = std::max(0.0f, halfW - 0.48f);

                // Compute desired lateral offset:
                // 1) Default = 0.0 (walk strictly down corridor centerline)
                // 2) If cooperative robot-vs-robot yield is active -> shift to agreed passing lane
                // 3) If an obstacle (prop/crate/locker) blocks centerline ahead -> sidestep diagonally around it!
                float desiredOffset = 0.0f;
                if (e.yieldTimer > 0.0f) {
                    float worldYieldDir = (perpX != 0) ? e.yieldLateralDirX : e.yieldLateralDirZ;
                    float ySign = (worldYieldDir >= 0.0f) ? 1.0f : -1.0f;
                    desiredOffset = clampf(ySign * 0.62f, -maxSafeOffset, maxSafeOffset);
                } else if (inBoundedCorridor) {
                    float fwdCenterX = (perpX != 0) ? centerLat : (e.pos.x + e.dirX * 1.15f);
                    float fwdCenterZ = (perpZ != 0) ? centerLat : (e.pos.z + e.dirZ * 1.15f);
                    float farCenterX = (perpX != 0) ? centerLat : (e.pos.x + e.dirX * 2.15f);
                    float farCenterZ = (perpZ != 0) ? centerLat : (e.pos.z + e.dirZ * 2.15f);

                    bool centerBlocked = !isFootprintClear(fwdCenterX, fwdCenterZ, 0.36f, nearProps) ||
                                         !isFootprintClear(farCenterX, farCenterZ, 0.36f, nearProps);
                    if (centerBlocked && maxSafeOffset > 0.25f) {
                        const float cands[] = {0.55f, -0.55f, 0.85f, -0.85f, 1.15f, -1.15f};
                        for (float c : cands) {
                            float off = clampf(c, -maxSafeOffset, maxSafeOffset);
                            float tx1 = fwdCenterX + ((perpX != 0) ? off : 0.0f);
                            float tz1 = fwdCenterZ + ((perpZ != 0) ? off : 0.0f);
                            float tx2 = farCenterX + ((perpX != 0) ? off : 0.0f);
                            float tz2 = farCenterZ + ((perpZ != 0) ? off : 0.0f);
                            if (isFootprintClear(tx1, tz1, 0.34f, nearProps) &&
                                isFootprintClear(tx2, tz2, 0.34f, nearProps)) {
                                desiredOffset = off;
                                break;
                            }
                        }
                    }
                }

                // Smoothly move diagonally toward target lateral lane (centerline or bypass lane)
                float curLat = (perpX != 0) ? e.pos.x : e.pos.z;
                float targetLat = centerLat + desiredOffset;
                float latErr = targetLat - curLat;
                float maxLatStep = PATROL_SPEED * 0.78f * dt; // ~38-degree smooth diagonal shift!
                float latDelta = inBoundedCorridor ? clampf(latErr, -maxLatStep, maxLatStep) : 0.0f;

                float stepX = e.dirX * PATROL_SPEED * dt + ((perpX != 0) ? latDelta : 0.0f);
                float stepZ = e.dirZ * PATROL_SPEED * dt + ((perpZ != 0) ? latDelta : 0.0f);
                float stepLen = std::hypot(stepX, stepZ);
                float maxStep = PATROL_SPEED * dt;
                if (stepLen > maxStep && stepLen > 1e-6f) {
                    stepX *= (maxStep / stepLen);
                    stepZ *= (maxStep / stepLen);
                }
                float nx = e.pos.x + stepX;
                float nz = e.pos.z + stepZ;

                if (isFootprintClear(nx, nz, 0.34f, nearProps)) {
                    e.pos.x = nx;
                    e.pos.z = nz;
                } else if (isFootprintClear(nx, e.pos.z, 0.32f, nearProps)) {
                    e.pos.x = nx;
                } else if (isFootprintClear(e.pos.x, nz, 0.32f, nearProps)) {
                    e.pos.z = nz;
                }

                // Smoothly face diagonal travel direction when sidestepping or returning to center
                float moveLen = std::hypot(e.pos.x - prevPos.x, e.pos.z - prevPos.z);
                if (moveLen > 1e-4f) {
                    float desiredYaw = std::atan2(e.pos.x - prevPos.x, e.pos.z - prevPos.z);
                    e.yaw += wrapAnglePi(desiredYaw - e.yaw) * std::min(1.0f, dt * 6.0f);
                }

                // Exact centerline intersection turn check:
                // NEVER turn into a perpendicular tunnel until aligned with its centerline!
                bool blockedAhead = !isWalkable(e.pos.x + e.dirX * 1.05f, e.pos.z + e.dirZ * 1.05f) ||
                                    !isFootprintClear(e.pos.x + e.dirX * 0.85f, e.pos.z + e.dirZ * 0.85f, 0.32f, nearProps);

                if (e.decisionCooldown <= 0.0f || blockedAhead) {
                    int leftX = -e.dirZ, leftZ = e.dirX;
                    int rightX = e.dirZ, rightZ = -e.dirX;

                    auto canTurnIntoBranch = [&](int bx, int bz) -> bool {
                        float probeX = e.pos.x + bx * 2.4f;
                        float probeZ = e.pos.z + bz * 2.4f;
                        if (!isWalkable(e.pos.x + bx * 1.3f, e.pos.z + bz * 1.3f) ||
                            !isWalkable(probeX, probeZ)) {
                            return false;
                        }
                        if (blockedAhead) return true; // Must turn if dead-end ahead
                        float branchCenter = 0.0f, branchHalfW = 0.0f;
                        if (measureCorridorCenter(probeX, probeZ, bx, bz, branchCenter, branchHalfW)) {
                            float myFwdCoord = (e.dirX != 0) ? e.pos.x : e.pos.z;
                            return std::abs(myFwdCoord - branchCenter) <= 0.36f;
                        }
                        return true;
                    };

                    bool openFwd = !blockedAhead && isWalkable(e.pos.x + e.dirX * 2.0f, e.pos.z + e.dirZ * 2.0f);
                    bool openLeft = canTurnIntoBranch(leftX, leftZ);
                    bool openRight = canTurnIntoBranch(rightX, rightZ);

                    if (openLeft || openRight || blockedAhead) {
                        struct DirOpt { int dx, dz; };
                        std::vector<DirOpt> opts;
                        if (openFwd) opts.push_back({e.dirX, e.dirZ});
                        if (openLeft) opts.push_back({leftX, leftZ});
                        if (openRight) opts.push_back({rightX, rightZ});

                        DirOpt chosen{e.dirX, e.dirZ};
                        if (!opts.empty()) chosen = opts[aiRng.rangeInt(0, static_cast<int>(opts.size()) - 1)];
                        else if (blockedAhead) chosen = {-e.dirX, -e.dirZ};

                        if (chosen.dx != e.dirX || chosen.dz != e.dirZ) {
                            e.pendingDirX = chosen.dx;
                            e.pendingDirZ = chosen.dz;
                            e.turnPauseTimer = 0.9f;
                        }
                        e.decisionCooldown = 4.5f;
                    }
                }
            }
        } else if (e.aiState == EnemyAIState::Chase || e.aiState == EnemyAIState::InvestigateLastSeen) {
            float chaseSpeed = settings.enemyChaseSpeed;
            e.alerted = true;
            e.alertPulseTimer -= dt;
            if (e.alertPulseTimer <= 0.0f) {
                e.alertPulseTimer = 0.62f;
                audio.play3D(SoundId::RobotAlertPulse, eEye, 0.95f);
            }

            Vec3 goalPos = (e.aiState == EnemyAIState::Chase) ? player.position : e.lastSeenPos;

            // If robot saw player enter a locker, walk up to the walkable spot in front of it,
            // reach out with its right hand via 2-bone IK to grab the handle, and physically pull the door open!
            bool handlingLockerDoor = false;
            if (e.sawPlayerEnterLockerIdx >= 0 && e.sawPlayerEnterLockerIdx < static_cast<int>(doors.size())) {
                auto& ld = doors[e.sawPlayerEnterLockerIdx];
                Vec3 dMid = lockerDoorClosedMid(ld);
                Vec3 outN = lockerOutwardNormal(ld);
                Vec3 standPos = lockerStandPos(ld);
                if (e.aiState == EnemyAIState::InvestigateLastSeen) {
                    goalPos = standPos;
                }

                float dToDoor = length({dMid.x - e.pos.x, 0.0f, dMid.z - e.pos.z});
                float dToStand = length({standPos.x - e.pos.x, 0.0f, standPos.z - e.pos.z});
                bool closeEnoughToGrab = (e.openingDoorIdx == e.sawPlayerEnterLockerIdx) ||
                                         (e.aiState == EnemyAIState::InvestigateLastSeen &&
                                          (dToDoor < 1.50f || dToStand < 0.72f));

                if (closeEnoughToGrab) {
                    handlingLockerDoor = true;
                    e.openingDoorIdx = e.sawPlayerEnterLockerIdx;
                    e.doorInteractTimer += dt;

                    Vec3 toDoor{dMid.x - e.pos.x, 0.0f, dMid.z - e.pos.z};
                    if (lengthSq(toDoor) > 1e-4f) {
                        float desiredYaw = std::atan2(toDoor.x, toDoor.z);
                        e.yaw += wrapAnglePi(desiredYaw - e.yaw) * std::min(1.0f, dt * 11.0f);
                    }

                    constexpr float REACH_TIME = 0.28f;
                    if (e.doorInteractTimer < REACH_TIME && dToDoor > 1.05f) {
                        Vec3 stepDir = normalize({standPos.x - e.pos.x, 0.0f, standPos.z - e.pos.z});
                        float nx = e.pos.x + stepDir.x * std::min(chaseSpeed, 1.8f) * dt;
                        float nz = e.pos.z + stepDir.z * std::min(chaseSpeed, 1.8f) * dt;
                        if (isFootprintClear(nx, nz, 0.32f, nearProps)) {
                            e.pos.x = nx;
                            e.pos.z = nz;
                        }
                    } else if (e.doorInteractTimer >= REACH_TIME && dToDoor < 1.28f) {
                        float nx = e.pos.x + outN.x * 0.55f * dt;
                        float nz = e.pos.z + outN.z * 0.55f * dt;
                        if (isFootprintClear(nx, nz, 0.32f, nearProps)) {
                            e.pos.x = nx;
                            e.pos.z = nz;
                        }
                    }

                    // Procedural right-hand 2-bone IK target: reach smoothly to handle, then track swinging handle!
                    Vec3 handlePos = doorHandlePos(ld);
                    Vec3 fwd{std::sin(e.yaw), 0.0f, std::cos(e.yaw)};
                    Vec3 left{std::cos(e.yaw), 0.0f, -std::sin(e.yaw)};
                    Vec3 rightHandRest = Vec3{e.pos.x, e.pos.y + 1.95f, e.pos.z} + fwd * 0.26f - left * 0.38f;
                    float reachT = clampf(e.doorInteractTimer / REACH_TIME, 0.0f, 1.0f);
                    float smoothT = reachT * reachT * (3.0f - 2.0f * reachT);
                    e.handIkActive[1] = true;
                    e.handWorldPos[1] = rightHandRest + (handlePos - rightHandRest) * smoothT;

                    if (e.doorInteractTimer >= REACH_TIME) {
                        e.handWorldPos[1] = handlePos;
                        ld.angularVel = clampf(ld.angularVel + 16.0f * dt, -5.0f, 4.4f);
                    }

                    if (ld.angle >= 1.25f || e.doorInteractTimer >= 1.85f) {
                        e.handIkActive[1] = false;
                        e.openingDoorIdx = -1;
                        e.sawPlayerEnterLockerIdx = -1;
                        e.doorInteractTimer = 0.0f;
                        e.aiState = EnemyAIState::Chase;
                        e.lastSeenPos = player.position;
                    }
                }
            }

            if (handlingLockerDoor) {
                // Robot is actively grabbing and pulling the locker door open
            } else if (e.aiState == EnemyAIState::InvestigateLastSeen &&
                       e.sawPlayerEnterLockerIdx < 0 &&
                       lengthSq({goalPos.x - e.pos.x, 0.0f, goalPos.z - e.pos.z}) < 1.25f * 1.25f) {
                e.aiState = EnemyAIState::ReturnToAggro;
                e.alerted = false;
                e.pathTimer = 0.0f;
                e.movePulseTimer = 0.0f;
            } else {
                e.pathTimer -= dt;
                float wpDistSq = lengthSq({e.nextWaypoint.x - e.pos.x, 0.0f, e.nextWaypoint.z - e.pos.z});
                if (e.pathTimer <= 0.0f || !e.hasWaypoint || wpDistSq < 0.25f) {
                    e.pathTimer = 0.25f;
                    e.nextWaypoint = findNextStepAStar(e.pos, goalPos);
                    e.hasWaypoint = true;
                }

                Vec3 moveTarget = (e.aiState == EnemyAIState::Chase && canSeePlayer && dist < 3.5f)
                                      ? player.position
                                      : e.nextWaypoint;
                if (e.yieldTimer > 0.0f) {
                    moveTarget.x += e.yieldLateralDirX * 0.55f;
                    moveTarget.z += e.yieldLateralDirZ * 0.55f;
                }
                Vec3 horiz = {moveTarget.x - e.pos.x, 0.0f, moveTarget.z - e.pos.z};
                float hDist = length(horiz);
                if (hDist > 0.05f) {
                    Vec3 moveDir = horiz / hDist;
                    float desiredYaw = std::atan2(moveDir.x, moveDir.z);
                    e.yaw += wrapAnglePi(desiredYaw - e.yaw) * std::min(1.0f, dt * 10.0f);

                    if (e.aiState != EnemyAIState::Chase || dist > 1.15f) {
                        float nx = e.pos.x + moveDir.x * chaseSpeed * dt;
                        float nz = e.pos.z + moveDir.z * chaseSpeed * dt;
                        if (isFootprintClear(nx, nz, 0.34f, nearProps)) {
                            e.pos.x = nx;
                            e.pos.z = nz;
                        } else {
                            if (isFootprintClear(nx, e.pos.z, 0.32f, nearProps)) e.pos.x = nx;
                            if (isFootprintClear(e.pos.x, nz, 0.32f, nearProps)) e.pos.z = nz;
                        }
                    }
                }

                if (!godMode && !godInvisible && e.aiState == EnemyAIState::Chase && dist < 1.45f && e.attackCooldown <= 0.0f) {
                    health -= 15.0f;
                    damageFlash = 0.6f;
                    e.attackCooldown = 1.0f;
                    audio.play(SoundId::PlayerHurt);
                }
            }
        } else {
            // RETURN TO AGGRO POINT (via center-seeking weighted A*)
            e.alerted = false;
            float distAggroSq = lengthSq({e.aggroOrigin.x - e.pos.x, 0.0f, e.aggroOrigin.z - e.pos.z});
            if (distAggroSq < 1.3f * 1.3f) {
                e.aiState = EnemyAIState::Patrol;
                e.decisionCooldown = 0.5f;
            } else {
                e.pathTimer -= dt;
                float wpDistSq = lengthSq({e.nextWaypoint.x - e.pos.x, 0.0f, e.nextWaypoint.z - e.pos.z});
                if (e.pathTimer <= 0.0f || !e.hasWaypoint || wpDistSq < 0.25f) {
                    e.pathTimer = 0.35f;
                    e.nextWaypoint = findNextStepAStar(e.pos, e.aggroOrigin);
                    e.hasWaypoint = true;
                }
                const float RETURN_SPEED = settings.enemyPatrolSpeed;
                Vec3 moveTarget = e.nextWaypoint;
                if (e.yieldTimer > 0.0f) {
                    moveTarget.x += e.yieldLateralDirX * 0.55f;
                    moveTarget.z += e.yieldLateralDirZ * 0.55f;
                }
                Vec3 horiz = {moveTarget.x - e.pos.x, 0.0f, moveTarget.z - e.pos.z};
                float hDist = length(horiz);
                if (hDist > 0.05f) {
                    Vec3 moveDir = horiz / hDist;
                    float desiredYaw = std::atan2(moveDir.x, moveDir.z);
                    e.yaw += wrapAnglePi(desiredYaw - e.yaw) * std::min(1.0f, dt * 6.0f);

                    float nx = e.pos.x + moveDir.x * RETURN_SPEED * dt;
                    float nz = e.pos.z + moveDir.z * RETURN_SPEED * dt;
                    if (isFootprintClear(nx, nz, 0.34f, nearProps)) {
                        e.pos.x = nx;
                        e.pos.z = nz;
                    } else {
                        if (isFootprintClear(nx, e.pos.z, 0.32f, nearProps)) e.pos.x = nx;
                        if (isFootprintClear(e.pos.x, nz, 0.32f, nearProps)) e.pos.z = nz;
                    }
                }
            }
        }

        // Gentle cooperative physical separation so two passing robots never clip through each other
        for (size_t j = 0; j < enemies.size(); ++j) {
            if (j == eIdx || !enemies[j].alive) continue;
            float sdx = e.pos.x - enemies[j].pos.x;
            float sdz = e.pos.z - enemies[j].pos.z;
            float sdSq = sdx * sdx + sdz * sdz;
            constexpr float MIN_SEP = 0.82f;
            if (sdSq < MIN_SEP * MIN_SEP && sdSq > 1e-5f) {
                float sd = std::sqrt(sdSq);
                float push = (MIN_SEP - sd) * 0.5f;
                float px = e.pos.x + (sdx / sd) * push;
                float pz = e.pos.z + (sdz / sd) * push;
                if (isFootprintClear(px, pz, 0.32f, nearProps)) {
                    e.pos.x = px;
                    e.pos.z = pz;
                }
            }
        }

        // =========================================================================
        // RAIN WORLD-STYLE PROCEDURAL FOOT STEPPING & SPRING-DAMPER BODY DYNAMICS
        // idx 0 = Left (+X local), idx 1 = Right (-X local)
        // =========================================================================
        e.vel = (e.pos - prevPos) / std::max(dt, 1e-4f);
        float speedXZ = std::hypot(e.vel.x, e.vel.z);
        Vec3 fwdVec{std::sin(e.yaw), 0.0f, std::cos(e.yaw)};
        Vec3 leftVec{std::cos(e.yaw), 0.0f, -std::sin(e.yaw)}; // +X in robot local space

        // Initialize feet in an exact half-cycle staggered stance so Right foot (idx 1) steps forward first
        // and Left/Right alternate with symmetric ~1.50s intervals!
        if (!e.feet[0].initialized || !e.feet[1].initialized) {
            e.feet[0].worldPos = e.pos + leftVec * (0.182f) + fwdVec * (0.11f);
            e.feet[0].worldPos.y = 1.0f;
            e.feet[0].targetPos = e.feet[0].worldPos;
            e.feet[0].initialized = true;

            e.feet[1].worldPos = e.pos + leftVec * (-0.182f) - fwdVec * (0.52f); // Right trailing -> steps FIRST!
            e.feet[1].worldPos.y = 1.0f;
            e.feet[1].targetPos = e.feet[1].worldPos;
            e.feet[1].initialized = true;
        }

        for (int pass = 0; pass < 2; ++pass) {
            int i = (pass == 0) ? 1 : 0; // Right foot (1) checked first
            int localSide = (i == 0) ? 1 : -1;
            Vec3 ideal = e.pos + leftVec * (localSide * 0.182f);
            ideal.y = 1.0f;

            if (e.feet[i].stepping) {
                e.feet[i].stepT += dt / e.feet[i].stepDuration;
                if (e.feet[i].stepT >= 1.0f) {
                    e.feet[i].worldPos = e.feet[i].targetPos;
                    e.feet[i].worldPos.y = 1.0f;
                    e.feet[i].stepping = false;
                    e.feet[i].stepT = 0.0f;

                    e.pelvisVelY -= e.alerted ? 1.85f : 1.15f;
                    audio.play3D(SoundId::RobotStep, e.feet[i].worldPos, e.alerted ? 0.72f : 1.0f);
                } else {
                    float t = e.feet[i].stepT;
                    float horizT = std::pow(t, 0.65f);
                    float liftH = e.alerted ? 0.40f : 0.34f;
                    e.feet[i].worldPos.x = e.feet[i].startPos.x + (e.feet[i].targetPos.x - e.feet[i].startPos.x) * horizT;
                    e.feet[i].worldPos.z = e.feet[i].startPos.z + (e.feet[i].targetPos.z - e.feet[i].startPos.z) * horizT;
                    e.feet[i].worldPos.y = 1.0f + std::sin(t * PI) * liftH;
                }
            } else {
                bool otherBusy = e.alerted
                                     ? (e.feet[1 - i].stepping && e.feet[1 - i].stepT < 0.65f)
                                     : e.feet[1 - i].stepping;
                if (!otherBusy) {
                    Vec3 offset = e.feet[i].worldPos - ideal;
                    Vec3 moveDir = (speedXZ > 0.15f)
                                       ? Vec3{e.vel.x / speedXZ, 0.0f, e.vel.z / speedXZ}
                                       : fwdVec;
                    float behindDist = -dot(offset, moveDir);
                    float lateralDist = std::abs(dot(offset, Vec3{-moveDir.z, 0.0f, moveDir.x}));

                    float triggerBehind = e.alerted ? 0.34f : 0.54f;
                    bool shouldStep = (behindDist > triggerBehind) || (lateralDist > 0.52f);
                    if (shouldStep) {
                        e.feet[i].stepping = true;
                        e.feet[i].stepT = 0.0f;
                        e.feet[i].stepDuration = e.alerted ? 0.14f : 0.44f;
                        e.feet[i].startPos = e.feet[i].worldPos;

                        if (speedXZ > 0.15f) {
                            float leadAmt = e.alerted
                                                ? clampf(speedXZ * e.feet[i].stepDuration * 1.05f, 0.40f, 0.64f)
                                                : (0.56f + speedXZ * e.feet[i].stepDuration);
                            e.feet[i].targetPos = ideal + moveDir * leadAmt;
                        } else {
                            e.feet[i].targetPos = ideal;
                        }
                        e.feet[i].targetPos.y = 1.0f;
                    }
                }
            }

            // Reachability clamp (max horizontal reach = 0.68m for 1.288m leg at 1.092m hip height)
            float hdx = e.feet[i].worldPos.x - ideal.x;
            float hdz = e.feet[i].worldPos.z - ideal.z;
            float hDist = std::hypot(hdx, hdz);
            constexpr float MAX_HORIZ_REACH = 0.68f;
            if (hDist > MAX_HORIZ_REACH) {
                float scale = MAX_HORIZ_REACH / hDist;
                e.feet[i].worldPos.x = ideal.x + hdx * scale;
                e.feet[i].worldPos.z = ideal.z + hdz * scale;
            }
        }

        // Spring-damper pelvis bounce & torso lean from real velocity (or forward hunch when pulling a locker door!)
        float pelvisTarget = (e.openingDoorIdx >= 0) ? -0.11f : 0.0f;
        e.pelvisVelY += (-150.0f * (e.pelvisOffsetY - pelvisTarget) - 14.0f * e.pelvisVelY) * dt;
        e.pelvisOffsetY = clampf(e.pelvisOffsetY + e.pelvisVelY * dt, -0.15f, 0.10f);
        float targetLean = (e.openingDoorIdx >= 0)
                               ? 0.46f
                               : clampf(dot(e.vel, fwdVec) * 0.055f, -0.08f, 0.28f);
        e.torsoLeanX += (targetLean - e.torsoLeanX) * std::min(1.0f, dt * 10.0f);

        // Spring-damper arms counter-balancing actual foot positions
        for (int i = 0; i < 2; ++i) {
            int otherSide = ((1 - i) == 0) ? 1 : -1;
            Vec3 otherIdeal = e.pos + leftVec * (otherSide * 0.182f);
            float legFwd = dot(e.feet[1 - i].worldPos - otherIdeal, fwdVec);
            float targetArm = clampf(-legFwd * 1.35f, -0.85f, 0.85f);
            e.armVel[i] += (110.0f * (targetArm - e.armAngle[i]) - 11.0f * e.armVel[i]) * dt;
            e.armAngle[i] += e.armVel[i] * dt;
        }
    }
}

} // namespace mega
