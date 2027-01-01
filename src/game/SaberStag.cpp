#include "game/SaberStag.hpp"
#include "core/Rng.hpp"
#include "game/GameWorld.hpp"
#include <algorithm>
#include <cmath>
#include <queue>
#include <unordered_map>

namespace mega {

namespace {

constexpr int SEWER_Y = -5;

float nextStagRand(uint64_t& s) {
    if (s == 0) s = 0x5A8E57A61234ULL;
    s ^= s << 13;
    s ^= s >> 7;
    s ^= s << 17;
    return static_cast<float>((s >> 11) & 0xFFFFFFu) / static_cast<float>(0x1000000u);
}

struct CellKey {
    int x, z;
    bool operator==(const CellKey& o) const { return x == o.x && z == o.z; }
};

struct CellKeyHash {
    size_t operator()(const CellKey& k) const {
        return (static_cast<size_t>(k.x) * 73856093u) ^ (static_cast<size_t>(k.z) * 19349663u);
    }
};

// 0 = blocked (wall or closed steel door), 1 = dry walkway / grate bridge, 2 = water drainage channel
int classifySewerCell(const GameWorld& gw, int wx, int wz) {
    if (gw.map.world.getCell(wx, SEWER_Y, wz).isSolid()) return 0;
    if (gw.map.world.getCell(wx, SEWER_Y + 1, wz).isSolid()) return 0;

    // Never pass through closed steel doors (stags cannot open doors!)
    AABB cellBox{
        {static_cast<float>(wx) + 0.08f, static_cast<float>(SEWER_Y) + 0.05f, static_cast<float>(wz) + 0.08f},
        {static_cast<float>(wx) + 0.92f, static_cast<float>(SEWER_Y) + 1.45f, static_cast<float>(wz) + 0.92f}
    };
    for (const auto& d : gw.doors) {
        if (d.isHatch || d.isCabinet || d.angle >= 0.75f) continue;
        if (std::abs(d.hingePos.y - static_cast<float>(SEWER_Y)) > 1.5f) continue;
        if (std::abs(d.hingePos.x - static_cast<float>(wx)) > 2.5f ||
            std::abs(d.hingePos.z - static_cast<float>(wz)) > 2.5f) continue;
        if (d.worldBounds().intersects(cellBox)) return 0;
    }

    // Dry solid sewer floor at y = -6
    if (gw.map.world.getCell(wx, SEWER_Y - 1, wz).isSolid()) {
        return 1;
    }

    // Grate bridge prop spanning across drainage channel at y ~ -5.0 (fast O(1) spatial bucket query!)
    AABB bridgeProbe{
        {static_cast<float>(wx) + 0.25f, static_cast<float>(SEWER_Y) - 0.14f, static_cast<float>(wz) + 0.25f},
        {static_cast<float>(wx) + 0.75f, static_cast<float>(SEWER_Y) + 0.06f, static_cast<float>(wz) + 0.75f}
    };
    thread_local std::vector<AABB> localProps;
    localProps.clear();
    gw.map.world.queryPropCollidersNear(bridgeProbe, localProps);
    if (!localProps.empty()) return 1;

    // Drainage channel with solid bottom at y = -7
    if (gw.map.world.getCell(wx, SEWER_Y - 2, wz).isSolid()) {
        return 2;
    }
    return 0;
}

float sewerFloorHeightAt(const GameWorld& gw, float wx, float wz) {
    int ix = static_cast<int>(std::floor(wx));
    int iz = static_cast<int>(std::floor(wz));
    int c = classifySewerCell(gw, ix, iz);
    if (c == 2) return static_cast<float>(SEWER_Y) - 0.65f;
    return static_cast<float>(SEWER_Y);
}

// Bounded A* in sewer XZ grid that strongly prefers dry walkways & grate bridges (cost 1.0)
// over water drainage channels (cost 3.5), and strictly respects closed steel doors.
bool findSewerWaypointAStar(const GameWorld& gw, const Vec3& startPos, const Vec3& goalPos,
                            Vec3& outWaypoint) {
    int sx = static_cast<int>(std::floor(startPos.x));
    int sz = static_cast<int>(std::floor(startPos.z));
    int gx = static_cast<int>(std::floor(goalPos.x));
    int gz = static_cast<int>(std::floor(goalPos.z));
    if (sx == gx && sz == gz) {
        outWaypoint = goalPos;
        return true;
    }

    struct OpenNode {
        float f;
        int x, z;
        bool operator>(const OpenNode& o) const { return f > o.f; }
    };

    std::priority_queue<OpenNode, std::vector<OpenNode>, std::greater<OpenNode>> open;
    std::unordered_map<CellKey, float, CellKeyHash> gScore;
    std::unordered_map<CellKey, CellKey, CellKeyHash> cameFrom;

    CellKey startK{sx, sz};
    gScore[startK] = 0.0f;
    open.push({static_cast<float>(std::abs(gx - sx) + std::abs(gz - sz)), sx, sz});

    static constexpr int DX[4] = {1, -1, 0, 0};
    static constexpr int DZ[4] = {0, 0, 1, -1};
    constexpr int MAX_EXPAND = 260;

    CellKey bestKey = startK;
    float bestHeur = static_cast<float>(std::abs(gx - sx) + std::abs(gz - sz));
    int expanded = 0;

    while (!open.empty() && expanded < MAX_EXPAND) {
        OpenNode cur = open.top();
        open.pop();
        CellKey ck{cur.x, cur.z};

        float h = static_cast<float>(std::abs(gx - cur.x) + std::abs(gz - cur.z));
        if (h < bestHeur) {
            bestHeur = h;
            bestKey = ck;
        }
        if (cur.x == gx && cur.z == gz) {
            bestKey = ck;
            break;
        }
        expanded++;

        float curG = gScore[ck];
        for (int d = 0; d < 4; ++d) {
            int nx = cur.x + DX[d];
            int nz = cur.z + DZ[d];
            int cellType = classifySewerCell(gw, nx, nz);
            if (cellType == 0) continue;

            float stepCost = (cellType == 1) ? 1.0f : 3.5f;
            float tentG = curG + stepCost;
            CellKey nk{nx, nz};
            auto it = gScore.find(nk);
            if (it == gScore.end() || tentG < it->second) {
                gScore[nk] = tentG;
                cameFrom[nk] = ck;
                float nh = static_cast<float>(std::abs(gx - nx) + std::abs(gz - nz));
                open.push({tentG + nh, nx, nz});
            }
        }
    }

    if (bestKey == startK) return false;

    // Walk back to first step (or 2nd step if straight) from startK
    CellKey step = bestKey;
    while (true) {
        auto it = cameFrom.find(step);
        if (it == cameFrom.end() || it->second == startK) break;
        step = it->second;
    }
    outWaypoint = {static_cast<float>(step.x) + 0.5f, static_cast<float>(SEWER_Y), static_cast<float>(step.z) + 0.5f};
    return true;
}

bool pickTerritoryPatrolGoal(const GameWorld& gw, SaberStag& stag, Vec3& outGoal) {
    // Prefer picking a walkable dry cell from sewer tunnels within territoryRadius of homePos
    float rSq = stag.territoryRadius * stag.territoryRadius;
    std::vector<Vec3> candidates;
    candidates.reserve(24);
    for (const auto& seg : gw.map.sewerTunnels) {
        int minX = std::min(seg.x0, seg.x1);
        int maxX = std::max(seg.x0, seg.x1);
        int minZ = std::min(seg.z0, seg.z1);
        int maxZ = std::max(seg.z0, seg.z1);
        if (seg.alongX) maxZ = seg.z0 + seg.width - 1;
        else maxX = seg.x0 + seg.width - 1;

        int midX = (minX + maxX) / 2;
        int midZ = (minZ + maxZ) / 2;
        for (int tries = 0; tries < 3; ++tries) {
            int cx = (tries == 0) ? midX : (minX + static_cast<int>(nextStagRand(stag.rngState) * (maxX - minX + 1)));
            int cz = (tries == 0) ? midZ : (minZ + static_cast<int>(nextStagRand(stag.rngState) * (maxZ - minZ + 1)));
            Vec3 p{static_cast<float>(cx) + 0.5f, static_cast<float>(SEWER_Y), static_cast<float>(cz) + 0.5f};
            float dxH = p.x - stag.homePos.x;
            float dzH = p.z - stag.homePos.z;
            if (dxH * dxH + dzH * dzH > rSq) continue;
            float dxC = p.x - stag.pos.x;
            float dzC = p.z - stag.pos.z;
            if (dxC * dxC + dzC * dzC < 16.0f) continue;
            if (classifySewerCell(gw, cx, cz) == 1) {
                candidates.push_back(p);
                break;
            }
        }
    }
    if (!candidates.empty()) {
        size_t idx = static_cast<size_t>(nextStagRand(stag.rngState) * static_cast<float>(candidates.size()));
        if (idx >= candidates.size()) idx = candidates.size() - 1;
        outGoal = candidates[idx];
        return true;
    }

    // Fallback: sample nearby cells in a ring around current pos within territoryRadius
    for (int attempt = 0; attempt < 24; ++attempt) {
        float ang = nextStagRand(stag.rngState) * 2.0f * PI;
        float dist = 6.0f + nextStagRand(stag.rngState) * 28.0f;
        int cx = static_cast<int>(std::floor(stag.pos.x + std::sin(ang) * dist));
        int cz = static_cast<int>(std::floor(stag.pos.z + std::cos(ang) * dist));
        Vec3 p{static_cast<float>(cx) + 0.5f, static_cast<float>(SEWER_Y), static_cast<float>(cz) + 0.5f};
        float dxH = p.x - stag.homePos.x;
        float dzH = p.z - stag.homePos.z;
        if (dxH * dxH + dzH * dzH > rSq) continue;
        if (classifySewerCell(gw, cx, cz) == 1) {
            outGoal = p;
            return true;
        }
    }
    return false;
}

SaberStag* findStagById(std::vector<SaberStag>& stags, int entityId) {
    if (entityId <= 0) return nullptr;
    for (auto& s : stags) {
        if (s.entityId == entityId) return &s;
    }
    return nullptr;
}

} // namespace

void GameWorld::spawnSaberStagsInLoadedRegions() {
    if (settings.saberStagMaxPerRegion <= 0) return;

    int minPer = std::max(0, settings.saberStagMinPerRegion);
    int maxPer = std::max(minPer, settings.saberStagMaxPerRegion);

    for (const auto& regKey : map.loadedRegions) {
        if (spawnedStagRegions.count(regKey) > 0) continue;
        spawnedStagRegions.insert(regKey);

        int regX = regKey.first;
        int regZ = regKey.second;
        uint64_t rSeed = map.seed ^ 0x5A8E57A60001ULL ^
                         (static_cast<uint64_t>(regX) * 73856093ULL) ^
                         (static_cast<uint64_t>(regZ) * 83492791ULL);
        Rng rng(rSeed);
        int targetCount = rng.rangeInt(minPer, maxPer);
        if (targetCount <= 0) continue;

        // Gather candidate dry sewer floor cells in this region
        std::vector<Vec3> spots;
        for (const auto& seg : map.sewerTunnels) {
            if (seg.regX != regX || seg.regZ != regZ) continue;
            int minX = std::min(seg.x0, seg.x1);
            int maxX = std::max(seg.x0, seg.x1);
            int minZ = std::min(seg.z0, seg.z1);
            int maxZ = std::max(seg.z0, seg.z1);
            if (seg.alongX) maxZ = seg.z0 + seg.width - 1;
            else maxX = seg.x0 + seg.width - 1;

            for (int x = minX + 2; x <= maxX - 2; x += 4) {
                for (int z = minZ; z <= maxZ; ++z) {
                    if (classifySewerCell(*this, x, z) == 1) {
                        spots.push_back({static_cast<float>(x) + 0.5f, static_cast<float>(SEWER_Y),
                                         static_cast<float>(z) + 0.5f});
                        break;
                    }
                }
            }
        }

        if (spots.empty()) continue;

        int spawnedHere = 0;
        for (int attempt = 0; attempt < 32 && spawnedHere < targetCount; ++attempt) {
            int pick = rng.rangeInt(0, static_cast<int>(spots.size()) - 1);
            const Vec3& p = spots[static_cast<size_t>(pick)];

            bool tooClose = false;
            for (const auto& ex : saberStags) {
                if (lengthSq(ex.pos - p) < 18.0f * 18.0f) {
                    tooClose = true;
                    break;
                }
            }
            if (tooClose) continue;

            SaberStag stag;
            stag.entityId = nextStagEntityId++;
            stag.pos = p;
            stag.homePos = p;
            stag.groundY = static_cast<float>(SEWER_Y);
            stag.territoryRadius = settings.saberStagTerritoryRadius;
            stag.yaw = rng.nextFloat() * 2.0f * PI - PI;
            stag.hp = settings.saberStagMaxHp;
            stag.maxHp = settings.saberStagMaxHp;
            stag.dominance = rng.nextFloat();
            stag.rngState = rSeed ^ static_cast<uint64_t>(stag.entityId * 2654435761ULL);
            stag.regX = regX;
            stag.regZ = regZ;
            stag.sleepDuration = settings.saberStagSleepDurationSec * (0.85f + 0.30f * rng.nextFloat());
            stag.fatigueTimer = rng.nextFloat() * settings.saberStagSleepCycleSec * 0.65f;
            stag.state = rng.chance(settings.saberStagSleepStartChance) ? StagState::Sleeping : StagState::Patrol;
            stag.soundTimer = 1.5f + rng.nextFloat() * 3.5f;
            stag.initRigFromPose();
            saberStags.push_back(stag);
            spawnedHere++;
        }
    }
}

void GameWorld::damageSaberStag(SaberStag& stag, float damage, const Vec3& hitDir,
                                const Vec3& attackerPos, AudioEngine& audio) {
    if (stag.state == StagState::Dead || stag.harvested) return;
    stag.hp -= damage;
    stag.hurtFlash = 0.20f;
    stag.threatOrigin = attackerPos;
    stag.hasThreatOrigin = true;

    if (stag.hp <= 0.0f) {
        killSaberStagWithRagdoll(stag, hitDir, 3.8f, audio);
        kills++;
        return;
    }

    // Wake immediately if hit while sleeping
    if (stag.state == StagState::Sleeping) {
        stag.state = StagState::ChasingPlayer;
        stag.stateTimer = 0.0f;
        stag.fatigueTimer = 0.0f;
        audio.play3D(SoundId::StagGrowl, stag.pos + Vec3{0.0f, 0.6f, 0.0f}, 0.95f, stag.dominance, 0.9f);
    }

    // Low-HP flight roll (<= 30% HP -> ~40% chance to flee)
    if (!stag.fleeRollDone && stag.hp <= stag.maxHp * settings.saberStagFleeHpRatio) {
        stag.fleeRollDone = true;
        if (nextStagRand(stag.rngState) < settings.saberStagFleeChance) {
            stag.state = StagState::Fleeing;
            stag.stateTimer = 0.0f;
            stag.targetStagId = -1;
            stag.hasTargetRat = false;
            audio.play3D(SoundId::StagGrowl, stag.pos + Vec3{0.0f, 0.6f, 0.0f}, 0.75f, 0.2f, 0.4f);
            return;
        }
    }

    if (stag.state == StagState::Patrol || stag.state == StagState::HuntingRat ||
        stag.state == StagState::EatingRat) {
        stag.state = StagState::ChasingPlayer;
        stag.stateTimer = 0.0f;
        audio.play3D(SoundId::StagGrowl, stag.pos + Vec3{0.0f, 0.6f, 0.0f}, 0.90f, stag.dominance, 0.85f);
    }
}

void GameWorld::updateSaberStags(float dt, AudioEngine& audio) {
    if (saberStags.empty()) return;

    const bool playerHidden = godInvisible || (playerHiddenLockerIdx() >= 0);
    const Vec3 playerEye = player.detectionEyePosition();
    const Vec3 flashOrig = flashlightWorldOrigin();
    const Vec3 playerFwd = player.forwardDir();

    // Helper to steer & move a stag toward a world target with sewer A*, door blocking & drainage leaping
    auto moveStagToward = [&](SaberStag& stag, const Vec3& targetPos, float moveSpeed, bool useAStar) {
        Vec3 steerTarget = targetPos;
        if (useAStar) {
            stag.pathTimer -= dt;
            if (stag.pathTimer <= 0.0f || !stag.hasWaypoint ||
                lengthSq(Vec3{stag.nextWaypoint.x - stag.pos.x, 0.0f, stag.nextWaypoint.z - stag.pos.z}) < 0.35f * 0.35f) {
                Vec3 wp{};
                if (findSewerWaypointAStar(*this, stag.pos, targetPos, wp)) {
                    stag.nextWaypoint = wp;
                    stag.hasWaypoint = true;
                } else {
                    stag.hasWaypoint = false;
                }
                stag.pathTimer = 0.32f;
            }
            if (stag.hasWaypoint) steerTarget = stag.nextWaypoint;
        }

        float dx = steerTarget.x - stag.pos.x;
        float dz = steerTarget.z - stag.pos.z;
        float distXZ = std::hypot(dx, dz);
        if (distXZ < 0.05f) {
            stag.speed = 0.0f;
            stag.vel.x = 0.0f;
            stag.vel.z = 0.0f;
            return;
        }

        float desiredYaw = std::atan2(dx, dz);
        float yawDiff = wrapAnglePi(desiredYaw - stag.yaw);
        float maxTurn = (moveSpeed > 3.0f ? 6.8f : 4.2f) * dt;
        stag.yaw = wrapAnglePi(stag.yaw + clampf(yawDiff, -maxTurn, maxTurn));

        float dirX = dx / distXZ;
        float dirZ = dz / distXZ;
        float stepDist = std::min(distXZ, moveSpeed * dt);
        float candX = stag.pos.x + dirX * stepDist;
        float candZ = stag.pos.z + dirZ * stepDist;

        // Check cell walkability (respects walls & closed steel doors!)
        int curCell = classifySewerCell(*this, static_cast<int>(std::floor(stag.pos.x)),
                                        static_cast<int>(std::floor(stag.pos.z)));
        int nextCellX = classifySewerCell(*this, static_cast<int>(std::floor(candX + dirX * 0.28f)),
                                          static_cast<int>(std::floor(stag.pos.z)));
        int nextCellZ = classifySewerCell(*this, static_cast<int>(std::floor(stag.pos.x)),
                                          static_cast<int>(std::floor(candZ + dirZ * 0.28f)));
        int nextCellXZ = classifySewerCell(*this, static_cast<int>(std::floor(candX + dirX * 0.28f)),
                                           static_cast<int>(std::floor(candZ + dirZ * 0.28f)));

        Vec3 prev = stag.pos;
        if (nextCellXZ != 0) {
            stag.pos.x = candX;
            stag.pos.z = candZ;
        } else {
            if (nextCellX != 0) stag.pos.x = candX;
            if (nextCellZ != 0) stag.pos.z = candZ;
        }

        // Leap smoothly when entering a water drainage channel at speed!
        int newCell = classifySewerCell(*this, static_cast<int>(std::floor(stag.pos.x)),
                                        static_cast<int>(std::floor(stag.pos.z)));
        if (!stag.airborne && curCell == 1 && newCell == 2 && moveSpeed > 1.2f) {
            stag.airborne = true;
            stag.jumpVelY = (moveSpeed > 3.2f) ? 4.4f : 3.2f;
        }

        float moved = std::hypot(stag.pos.x - prev.x, stag.pos.z - prev.z);
        stag.speed = (dt > 1e-5f) ? (moved / dt) : 0.0f;
        stag.vel.x = (dt > 1e-5f) ? ((stag.pos.x - prev.x) / dt) : 0.0f;
        stag.vel.z = (dt > 1e-5f) ? ((stag.pos.z - prev.z) / dt) : 0.0f;
    };

    for (size_t i = 0; i < saberStags.size(); ++i) {
        auto& stag = saberStags[i];
        if (stag.harvested) continue;

        stag.animTime += dt;
        stag.stateTimer += dt;
        if (stag.attackCooldown > 0.0f) stag.attackCooldown = std::max(0.0f, stag.attackCooldown - dt);
        if (stag.hurtFlash > 0.0f) stag.hurtFlash = std::max(0.0f, stag.hurtFlash - dt);
        if (stag.soundTimer > 0.0f) stag.soundTimer -= dt;

        if (stag.state == StagState::Dead) {
            updateSaberStagRagdoll(stag, dt);
            continue;
        }

        if (!stag.rigInitialized) {
            stag.initRigFromPose();
        }

        // Performance sleep cull: skip expensive sewer A* & IK when stag is far from player (> 75m)
        float dxP = player.position.x - stag.pos.x;
        float dzP = player.position.z - stag.pos.z;
        float distXZSq = dxP * dxP + dzP * dzP;
        if (distXZSq > 75.0f * 75.0f) {
            continue;
        }

        // Vertical jump / drainage channel height tracking
        float floorH = sewerFloorHeightAt(*this, stag.pos.x, stag.pos.z);
        if (stag.airborne) {
            stag.jumpVelY -= 16.0f * dt;
            stag.pos.y += stag.jumpVelY * dt;
            if (stag.pos.y <= floorH) {
                stag.pos.y = floorH;
                stag.jumpVelY = 0.0f;
                stag.airborne = false;
            }
        } else {
            stag.pos.y += (floorH - stag.pos.y) * std::min(1.0f, dt * 14.0f);
        }

        Vec3 stagEye = stag.pos + Vec3{0.0f, 0.62f, 0.0f};
        Vec3 toPlayer = player.position - stag.pos;
        float distPlayerSq = lengthSq(toPlayer);
        float distPlayer = std::sqrt(distPlayerSq);

        // --- 1. SLEEPING STATE (blind to visual stealth; wakes on noise, close flashlight, or close stag) ---
        if (stag.state == StagState::Sleeping) {
            stag.speed = 0.0f;
            stag.vel = {};
            if (stag.soundTimer <= 0.0f) {
                audio.play3D(SoundId::StagSnore, stagEye, 0.36f, stag.dominance, 0.3f);
                stag.soundTimer = 4.2f + nextStagRand(stag.rngState) * 2.2f;
            }

            bool wokenByPlayer = false;
            if (!playerHidden) {
                // Loud footsteps / running / landing wake the stag immediately
                if (playerNoiseTimer > 0.0f && playerNoiseRadius > 0.5f) {
                    float nDistSq = lengthSq(playerNoisePos - stag.pos);
                    float wakeR = playerNoiseRadius * 1.15f;
                    if (nDistSq <= wakeR * wakeR && std::abs(playerNoisePos.y - stag.pos.y) < 3.5f) {
                        wokenByPlayer = true;
                    }
                }
                // Direct close-range flashlight beam into sleeping stag wakes it immediately
                if (!wokenByPlayer && flashlightOn && distPlayer <= 6.0f && distPlayer > 0.1f) {
                    Vec3 dirToStag = normalize(stagEye - flashOrig);
                    if (dot(playerFwd, dirToStag) > 0.88f && hasVoxelSight(flashOrig, stagEye)) {
                        wokenByPlayer = true;
                    }
                }
            }

            if (wokenByPlayer) {
                stag.state = StagState::ChasingPlayer;
                stag.stateTimer = 0.0f;
                stag.fatigueTimer = 0.0f;
                stag.threatOrigin = player.position;
                stag.hasThreatOrigin = true;
                audio.play3D(SoundId::StagGrowl, stagEye, 0.95f, stag.dominance, 0.95f);
            } else if (stag.stateTimer >= stag.sleepDuration) {
                stag.state = StagState::Patrol;
                stag.stateTimer = 0.0f;
                stag.fatigueTimer = 0.0f;
            } else {
                // Another stag walking right next to a sleeper wakes it up
                for (size_t j = 0; j < saberStags.size(); ++j) {
                    if (i == j) continue;
                    const auto& other = saberStags[j];
                    if (other.harvested || other.state == StagState::Dead || other.state == StagState::Sleeping) continue;
                    if (lengthSq(other.pos - stag.pos) < 4.0f * 4.0f) {
                        stag.state = StagState::Patrol;
                        stag.stateTimer = 0.0f;
                        stag.fatigueTimer = 0.0f;
                        break;
                    }
                }
            }
            updateSaberStagHooves(stag, dt, audio);
            continue;
        }

        // --- 2. FLEEING (low HP flight) ---
        if (stag.state == StagState::Fleeing) {
            Vec3 awayFrom = stag.hasThreatOrigin ? stag.threatOrigin : player.position;
            Vec3 awayDir = stag.pos - awayFrom;
            awayDir.y = 0.0f;
            if (lengthSq(awayDir) < 1e-4f) awayDir = {std::sin(stag.yaw), 0.0f, std::cos(stag.yaw)};
            awayDir = normalize(awayDir);
            Vec3 fleeGoal = stag.pos + awayDir * 14.0f;
            moveStagToward(stag, fleeGoal, settings.saberStagRunSpeed * 1.04f, true);

            if (stag.stateTimer > 9.0f && lengthSq(stag.pos - awayFrom) > 22.0f * 22.0f) {
                stag.state = StagState::Patrol;
                stag.stateTimer = 0.0f;
            }
            updateSaberStagHooves(stag, dt, audio);
            continue;
        }

        // --- 3. RETREATING FROM DOMINANT STAG ---
        if (stag.state == StagState::RetreatingFromStag) {
            SaberStag* rival = findStagById(saberStags, stag.targetStagId);
            Vec3 awayFrom = rival ? rival->pos : (stag.hasThreatOrigin ? stag.threatOrigin : stag.homePos);
            Vec3 awayDir = stag.pos - awayFrom;
            awayDir.y = 0.0f;
            if (lengthSq(awayDir) < 1e-4f) awayDir = {std::sin(stag.yaw), 0.0f, std::cos(stag.yaw)};
            awayDir = normalize(awayDir);
            Vec3 retreatGoal = stag.pos + awayDir * 12.0f;
            moveStagToward(stag, retreatGoal, settings.saberStagRunSpeed * 0.85f, true);

            if (stag.stateTimer > 6.5f || (rival && lengthSq(stag.pos - rival->pos) > 20.0f * 20.0f)) {
                stag.state = StagState::Patrol;
                stag.stateTimer = 0.0f;
                stag.targetStagId = -1;
            }
            updateSaberStagHooves(stag, dt, audio);
            continue;
        }

        // --- 4. THREAT DISPLAY (short stance/growl facing rival stag) ---
        if (stag.state == StagState::ThreatDisplay) {
            stag.speed = 0.0f;
            stag.vel = {};
            SaberStag* rival = findStagById(saberStags, stag.targetStagId);
            if (!rival || rival->harvested || rival->state == StagState::Dead) {
                stag.state = StagState::Patrol;
                stag.stateTimer = 0.0f;
                stag.targetStagId = -1;
            } else {
                float dx = rival->pos.x - stag.pos.x;
                float dz = rival->pos.z - stag.pos.z;
                float targetYaw = std::atan2(dx, dz);
                stag.yaw = wrapAnglePi(stag.yaw + clampf(wrapAnglePi(targetYaw - stag.yaw), -5.0f * dt, 5.0f * dt));
                stag.headPitch = 0.25f;

                if (stag.stateTimer >= 1.25f) {
                    float domDiff = rival->dominance - stag.dominance;
                    if (domDiff > 0.18f) {
                        // Weaker stag backs down and retreats!
                        stag.state = StagState::RetreatingFromStag;
                        stag.stateTimer = 0.0f;
                        stag.threatOrigin = rival->pos;
                        stag.hasThreatOrigin = true;
                    } else if (domDiff < -0.18f) {
                        // Dominant stag wins the standoff and resumes patrol
                        stag.state = StagState::Patrol;
                        stag.stateTimer = 0.0f;
                        stag.targetStagId = -1;
                    } else {
                        // Roughly equal dominance -> antler duel!
                        stag.state = StagState::FightingStag;
                        stag.stateTimer = 0.0f;
                        audio.play3D(SoundId::StagGrowl, stagEye, 0.92f, stag.dominance, 1.0f);
                    }
                }
            }
            updateSaberStagHooves(stag, dt, audio);
            continue;
        }

        // --- 5. FIGHTING RIVAL STAG (antler clash duel until low HP retreat or death) ---
        if (stag.state == StagState::FightingStag) {
            SaberStag* rival = findStagById(saberStags, stag.targetStagId);
            if (!rival || rival->harvested || rival->state == StagState::Dead ||
                rival->state == StagState::RetreatingFromStag || rival->state == StagState::Fleeing) {
                stag.state = StagState::Patrol;
                stag.stateTimer = 0.0f;
                stag.targetStagId = -1;
            } else if (stag.hp <= stag.maxHp * settings.saberStagFleeHpRatio) {
                stag.state = StagState::RetreatingFromStag;
                stag.stateTimer = 0.0f;
                stag.threatOrigin = rival->pos;
                stag.hasThreatOrigin = true;
            } else {
                Vec3 toRival = rival->pos - stag.pos;
                float rDist = std::hypot(toRival.x, toRival.z);
                if (rDist > 1.35f) {
                    moveStagToward(stag, rival->pos, settings.saberStagRunSpeed * 0.90f, true);
                } else {
                    stag.speed = 0.0f;
                    stag.vel = {};
                    float targetYaw = std::atan2(toRival.x, toRival.z);
                    stag.yaw = wrapAnglePi(stag.yaw + clampf(wrapAnglePi(targetYaw - stag.yaw), -7.0f * dt, 7.0f * dt));
                    if (stag.attackCooldown <= 0.0f) {
                        stag.attackCooldown = 1.05f;
                        Vec3 clashDir = (rDist > 1e-4f) ? normalize(toRival) : Vec3{std::sin(stag.yaw), 0.0f, std::cos(stag.yaw)};
                        Vec3 clashPos = (stag.pos + rival->pos) * 0.5f + Vec3{0.0f, 0.65f, 0.0f};
                        audio.play3D(SoundId::StagAttack, clashPos, 0.92f, stag.dominance, 0.95f);
                        for (int sp = 0; sp < 4; ++sp) {
                            particles.push_back({
                                clashPos,
                                {(nextStagRand(stag.rngState) - 0.5f) * 3.0f, 1.2f + nextStagRand(stag.rngState) * 1.8f,
                                 (nextStagRand(stag.rngState) - 0.5f) * 3.0f},
                                0.24f, {0.95f, 0.86f, 0.62f}, 0.08f, 8.0f
                            });
                        }
                        float dmg = 14.0f + 5.0f * stag.dominance;
                        rival->hp -= dmg;
                        rival->hurtFlash = 0.20f;
                        if (rival->hp <= 0.0f) {
                            killSaberStagWithRagdoll(*rival, clashDir, 3.2f, audio);
                        } else if (rival->hp <= rival->maxHp * settings.saberStagFleeHpRatio) {
                            rival->state = StagState::RetreatingFromStag;
                            rival->stateTimer = 0.0f;
                            rival->threatOrigin = stag.pos;
                            rival->hasThreatOrigin = true;
                        }
                    }
                }
            }
            updateSaberStagHooves(stag, dt, audio);
            continue;
        }

        // --- 6. LUNGING ATTACK ON PLAYER ---
        if (stag.state == StagState::Lunging) {
            Vec3 lungeDir{std::sin(stag.yaw), 0.0f, std::cos(stag.yaw)};
            float lungeSpeed = settings.saberStagRunSpeed * 1.42f;
            Vec3 lungeTarget = stag.pos + lungeDir * 2.0f;
            moveStagToward(stag, lungeTarget, lungeSpeed, false);
            stag.headPitch = 0.30f;

            if (!stag.lungeHitDealt && !playerHidden && distPlayer <= 1.45f &&
                std::abs(player.position.y - stag.pos.y) < 1.6f) {
                stag.lungeHitDealt = true;
                if (!godMode) {
                    health -= settings.saberStagAttackDamage;
                    damageFlash = 0.68f;
                    audio.play(SoundId::PlayerHurt, 0.95f);
                }
            }

            if (stag.stateTimer >= 0.42f) {
                stag.state = StagState::ChasingPlayer;
                stag.stateTimer = 0.0f;
                stag.attackCooldown = 1.15f;
                stag.lungeHitDealt = false;
            }
            updateSaberStagHooves(stag, dt, audio);
            continue;
        }

        // --- 7. PLAYER DETECTION (for Patrol / HuntingRat / EatingRat / ChasingPlayer) ---
        bool canDetectPlayer = false;
        if (!playerHidden && distPlayer <= 18.0f && std::abs(player.position.y - stag.pos.y) < 3.2f) {
            if (hasVoxelSight(stagEye, playerEye)) {
                Vec3 fwd{std::sin(stag.yaw), 0.0f, std::cos(stag.yaw)};
                Vec3 dirP = (distPlayer > 1e-4f) ? (toPlayer / distPlayer) : fwd;
                // Wide predator vision cone + close-range awareness
                if (dot(fwd, dirP) > -0.15f || distPlayer < 4.5f) {
                    canDetectPlayer = true;
                }
            }
            if (!canDetectPlayer && playerNoiseTimer > 0.0f && playerNoiseRadius > 0.5f &&
                lengthSq(playerNoisePos - stag.pos) <= playerNoiseRadius * playerNoiseRadius) {
                canDetectPlayer = true;
            }
        }

        if (canDetectPlayer && stag.state != StagState::ChasingPlayer) {
            stag.state = StagState::ChasingPlayer;
            stag.stateTimer = 0.0f;
            stag.threatOrigin = player.position;
            stag.hasThreatOrigin = true;
            stag.hasTargetRat = false;
            audio.play3D(SoundId::StagGrowl, stagEye, 0.95f, stag.dominance, 0.9f);
        }

        // --- 8. CHASING PLAYER ---
        if (stag.state == StagState::ChasingPlayer) {
            if (playerHidden || distPlayer > 32.0f || std::abs(player.position.y - stag.pos.y) > 4.5f) {
                stag.state = StagState::Patrol;
                stag.stateTimer = 0.0f;
            } else if (distPlayer <= 3.1f && stag.attackCooldown <= 0.0f && hasVoxelSight(stagEye, playerEye)) {
                float targetYaw = std::atan2(toPlayer.x, toPlayer.z);
                stag.yaw = targetYaw;
                stag.state = StagState::Lunging;
                stag.stateTimer = 0.0f;
                stag.lungeHitDealt = false;
                stag.airborne = true;
                stag.jumpVelY = 3.4f;
                audio.play3D(SoundId::StagAttack, stagEye, 0.95f, stag.dominance, 0.55f);
            } else {
                moveStagToward(stag, player.position, settings.saberStagRunSpeed, true);
                if (stag.soundTimer <= 0.0f) {
                    audio.play3D(SoundId::StagGrowl, stagEye, 0.72f, stag.dominance, 0.75f);
                    stag.soundTimer = 4.0f + nextStagRand(stag.rngState) * 3.0f;
                }
            }
            updateSaberStagHooves(stag, dt, audio);
            continue;
        }

        // --- 9. EATING KILLED RAT (restores HP) ---
        if (stag.state == StagState::EatingRat) {
            stag.speed = 0.0f;
            stag.vel = {};
            stag.headPitch = 0.36f + 0.06f * std::sin(stag.animTime * 8.0f);
            if (stag.stateTimer >= 3.0f) {
                stag.hp = std::min(stag.maxHp, stag.hp + 18.0f);
                // Mark nearby dead rat as consumed
                for (auto& rat : creatures) {
                    if (rat.state == RatState::Dead && !rat.harvested &&
                        lengthSq(rat.pos - stag.pos) < 2.2f * 2.2f) {
                        rat.harvested = true;
                        break;
                    }
                }
                stag.state = StagState::Patrol;
                stag.stateTimer = 0.0f;
                stag.headPitch = 0.0f;
            }
            updateSaberStagHooves(stag, dt, audio);
            continue;
        }

        // --- 10. HUNTING HORNED RATS ---
        if (stag.state == StagState::HuntingRat) {
            int bestRatIdx = -1;
            float bestRatDistSq = 18.0f * 18.0f;
            for (size_t r = 0; r < creatures.size(); ++r) {
                const auto& rat = creatures[r];
                if (rat.harvested || rat.state == RatState::Dead || rat.state == RatState::InsideBurrow) continue;
                if (std::abs(rat.pos.y - stag.pos.y) > 2.0f) continue;
                float d2 = lengthSq(rat.pos - stag.pos);
                if (d2 < bestRatDistSq) {
                    bestRatDistSq = d2;
                    bestRatIdx = static_cast<int>(r);
                }
            }
            if (bestRatIdx < 0) {
                stag.state = StagState::Patrol;
                stag.stateTimer = 0.0f;
                stag.hasTargetRat = false;
            } else {
                auto& rat = creatures[static_cast<size_t>(bestRatIdx)];
                // Frighten rat when predator closes in
                if (bestRatDistSq < 8.5f * 8.5f && rat.state == RatState::Roaming) {
                    rat.state = RatState::Fleeing;
                    rat.stateTimer = 0.0f;
                }
                if (bestRatDistSq <= 1.25f * 1.25f) {
                    Vec3 strikeDir = normalize(rat.pos - stag.pos + Vec3{0.001f, 0.0f, 0.0f});
                    killRatWithRagdoll(rat, strikeDir, 3.0f, 1.4f, 5.5f);
                    audio.play3D(SoundId::StagAttack, stagEye, 0.85f, stag.dominance, 0.35f);
                    audio.play3D(SoundId::RatSqueal, rat.pos, 0.85f, 0.5f, 0.5f);
                    stag.state = StagState::EatingRat;
                    stag.stateTimer = 0.0f;
                    stag.hasTargetRat = false;
                } else {
                    moveStagToward(stag, rat.pos, settings.saberStagRunSpeed * 0.92f, true);
                }
            }
            updateSaberStagHooves(stag, dt, audio);
            continue;
        }

        // --- 11. PATROL STATE ---
        stag.fatigueTimer += dt;
        stag.headPitch *= std::exp(-5.0f * dt);
        stag.headYaw = std::sin(stag.animTime * 0.85f) * 0.14f;

        // 11a. Check for rival SaberStag encounter -> ThreatDisplay / dominance standoff / duel!
        bool metRival = false;
        for (size_t j = 0; j < saberStags.size(); ++j) {
            if (i == j) continue;
            auto& other = saberStags[j];
            if (other.harvested || other.state == StagState::Dead ||
                other.state == StagState::RetreatingFromStag || other.state == StagState::Fleeing) continue;
            float d2 = lengthSq(other.pos - stag.pos);
            if (d2 < 14.0f * 14.0f && hasVoxelSight(stagEye, other.pos + Vec3{0.0f, 0.62f, 0.0f})) {
                stag.state = StagState::ThreatDisplay;
                stag.stateTimer = 0.0f;
                stag.targetStagId = other.entityId;
                audio.play3D(SoundId::StagGrowl, stagEye, 0.88f, stag.dominance, 0.70f);
                if (other.state == StagState::Patrol || other.state == StagState::Sleeping) {
                    other.state = StagState::ThreatDisplay;
                    other.stateTimer = 0.0f;
                    other.targetStagId = stag.entityId;
                    audio.play3D(SoundId::StagGrowl, other.pos + Vec3{0.0f, 0.62f, 0.0f},
                                 0.88f, other.dominance, 0.70f);
                }
                metRival = true;
                break;
            }
        }
        if (metRival) {
            updateSaberStagHooves(stag, dt, audio);
            continue;
        }

        // 11b. Check for nearby sewer Horned Rats to hunt
        for (const auto& rat : creatures) {
            if (rat.harvested || rat.state == RatState::Dead || rat.state == RatState::InsideBurrow) continue;
            if (std::abs(rat.pos.y - stag.pos.y) > 2.0f) continue;
            if (lengthSq(rat.pos - stag.pos) < 15.0f * 15.0f &&
                hasVoxelSight(stagEye, rat.pos + Vec3{0.0f, 0.25f, 0.0f})) {
                stag.state = StagState::HuntingRat;
                stag.stateTimer = 0.0f;
                stag.targetRatPos = rat.pos;
                stag.hasTargetRat = true;
                break;
            }
        }
        if (stag.state == StagState::HuntingRat) {
            updateSaberStagHooves(stag, dt, audio);
            continue;
        }

        // 11c. Periodic fatigue -> Sleeping cycle
        if (stag.fatigueTimer >= settings.saberStagSleepCycleSec && distPlayer > 14.0f) {
            stag.state = StagState::Sleeping;
            stag.stateTimer = 0.0f;
            stag.fatigueTimer = 0.0f;
            stag.speed = 0.0f;
            updateSaberStagHooves(stag, dt, audio);
            continue;
        }

        // 11d. Patrol within home territory (~150m radius)
        float distHomeSq = lengthSq(Vec3{stag.pos.x - stag.homePos.x, 0.0f, stag.pos.z - stag.homePos.z});
        if (distHomeSq > stag.territoryRadius * stag.territoryRadius) {
            stag.patrolGoal = stag.homePos;
            stag.hasPatrolGoal = true;
        } else if (!stag.hasPatrolGoal ||
                   lengthSq(Vec3{stag.patrolGoal.x - stag.pos.x, 0.0f, stag.patrolGoal.z - stag.pos.z}) < 2.2f * 2.2f) {
            Vec3 newGoal{};
            if (pickTerritoryPatrolGoal(*this, stag, newGoal)) {
                stag.patrolGoal = newGoal;
                stag.hasPatrolGoal = true;
            } else {
                stag.patrolGoal = stag.homePos;
                stag.hasPatrolGoal = true;
            }
        }

        moveStagToward(stag, stag.patrolGoal, settings.saberStagPatrolSpeed, true);

        // Anti-stuck patrol goal re-roll
        if (lengthSq(stag.pos - stag.lastProgressPos) > 0.45f * 0.45f) {
            stag.lastProgressPos = stag.pos;
            stag.stuckTimer = 0.0f;
        } else {
            stag.stuckTimer += dt;
            if (stag.stuckTimer > 2.5f) {
                stag.hasPatrolGoal = false;
                stag.hasWaypoint = false;
                stag.stuckTimer = 0.0f;
            }
        }

        updateSaberStagHooves(stag, dt, audio);
    }
}

void GameWorld::gatherSaberStagSkinnedTransforms(std::vector<StagRenderInstance>& outInstances,
                                                 const Frustum* frustum,
                                                 bool occludeWalls) const {
    outInstances.clear();
    outInstances.reserve(saberStags.size());
    bool crossSlab = !occludeWalls || canSeeAcrossBiomeSlab();
    bool camUpper = (player.eyePosition().y > 0.25f);

    for (const auto& stag : saberStags) {
        if (stag.harvested) continue;
        if (!crossSlab && ((stag.pos.y > 0.25f) != camUpper)) continue;
        Vec3 sphereCenter{stag.pos.x, stag.pos.y + 0.52f, stag.pos.z};
        if (frustum && !frustum->intersectsSphere(sphereCenter, 1.15f)) continue;
        if (occludeWalls && !isEntityVisibleToPlayer(sphereCenter, 0.55f, 0.50f)) continue;

        StagRenderInstance inst;
        stag.computeBoneMatrices(inst.bones);
        inst.tint = (stag.hurtFlash > 0.0f) ? Vec3{1.45f, 0.65f, 0.65f} : Vec3{1.0f, 1.0f, 1.0f};
        outInstances.push_back(inst);
    }
}

} // namespace mega
