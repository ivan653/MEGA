#include "world/gen/GeneratorInternal.hpp"
#include <algorithm>
#include <cmath>

namespace mega::gen_detail {

std::vector<HatchRoom> generateUtilityComplexRegion(MegaResult& state, int regX, int regZ,
                                                    const GameSettings& settings) {
    Rng rng(regionSeed(state.seed, regX, regZ));
    const int baseX = regX * cfg::REGION_SIZE;
    const int baseZ = regZ * cfg::REGION_SIZE;

    std::vector<CorridorSegment> regCorridors;

    // 1. Primary North-South transit corridor at local X = 63
    CorridorSegment spineNS1;
    spineNS1.x0 = baseX + 63;
    spineNS1.z0 = baseZ + 0;
    spineNS1.x1 = baseX + 63;
    spineNS1.z1 = baseZ + 68;
    spineNS1.width = 3;
    spineNS1.alongX = false;
    spineNS1.connections = 2;
    spineNS1.targetConnections = rng.rangeInt(settings.minConnections, settings.maxConnections);
    spineNS1.regX = regX;
    spineNS1.regZ = regZ;
    regCorridors.push_back(spineNS1);

    CorridorSegment spineNS2;
    spineNS2.x0 = baseX + 63;
    spineNS2.z0 = baseZ + 65;
    spineNS2.x1 = baseX + 63;
    spineNS2.z1 = baseZ + cfg::REGION_SIZE;
    spineNS2.width = 3;
    spineNS2.alongX = false;
    spineNS2.connections = 2;
    spineNS2.targetConnections = rng.rangeInt(settings.minConnections, settings.maxConnections);
    spineNS2.regX = regX;
    spineNS2.regZ = regZ;
    regCorridors.push_back(spineNS2);

    // 2. Primary West-East transit corridors connecting West border (X=0) and East border (X=128)
    CorridorSegment spineWE1;
    spineWE1.x0 = baseX + 0;
    spineWE1.z0 = baseZ + 63;
    spineWE1.x1 = baseX + 66;
    spineWE1.z1 = baseZ + 63;
    spineWE1.width = 3;
    spineWE1.alongX = true;
    spineWE1.connections = 2;
    spineWE1.targetConnections = rng.rangeInt(settings.minConnections, settings.maxConnections);
    spineWE1.regX = regX;
    spineWE1.regZ = regZ;
    regCorridors.push_back(spineWE1);

    CorridorSegment spineWE2;
    spineWE2.x0 = baseX + 63;
    spineWE2.z0 = baseZ + 63;
    spineWE2.x1 = baseX + cfg::REGION_SIZE;
    spineWE2.z1 = baseZ + 63;
    spineWE2.width = 3;
    spineWE2.alongX = true;
    spineWE2.connections = 2;
    spineWE2.targetConnections = rng.rangeInt(settings.minConnections, settings.maxConnections);
    spineWE2.regX = regX;
    spineWE2.regZ = regZ;
    regCorridors.push_back(spineWE2);

    struct BranchInfo {
        int parentIdx = -1;
        int tipX = 0;
        int tipZ = 0;
        int dir = 1; // +1 or -1 along branch axis
    };
    std::vector<BranchInfo> branchMeta(regCorridors.size());

    // 3. Grow sparse branching corridors where each corridor connects to ONLY 2..3 others
    for (int attempt = 0; attempt < 48 && regCorridors.size() < 10; ++attempt) {
        int pIdx = rng.rangeInt(0, static_cast<int>(regCorridors.size()) - 1);
        auto& parent = regCorridors[pIdx];
        if (parent.connections >= parent.targetConnections) continue;

        bool childAlongX = !parent.alongX;
        int w = rng.rangeInt(settings.corridorMinWidth, settings.corridorMaxWidth);
        int len = rng.rangeInt(settings.corridorMinLen, settings.corridorMaxLen);
        int dir = rng.chance(0.5f) ? 1 : -1;

        CorridorSegment cand;
        cand.width = w;
        cand.alongX = childAlongX;
        cand.connections = 1;
        cand.targetConnections = rng.rangeInt(settings.minConnections, settings.maxConnections);
        cand.regX = regX;
        cand.regZ = regZ;

        BranchInfo meta;
        meta.parentIdx = pIdx;
        meta.dir = dir;

        if (childAlongX) {
            int pMinZ = std::min(parent.z0, parent.z1) + 6;
            int pMaxZ = std::max(parent.z0, parent.z1) - 6;
            if (pMaxZ <= pMinZ) continue;
            int branchZ = rng.rangeInt(pMinZ, pMaxZ);
            int startX = parent.x0;
            int endX = std::clamp(startX + dir * len, baseX + 10, baseX + cfg::REGION_SIZE - 10);
            if (std::abs(endX - startX) < settings.corridorMinLen) continue;
            cand.x0 = std::min(startX, endX);
            cand.x1 = std::max(startX, endX);
            cand.z0 = cand.z1 = branchZ;
            meta.tipX = endX;
            meta.tipZ = branchZ;
        } else {
            int pMinX = std::min(parent.x0, parent.x1) + 6;
            int pMaxX = std::max(parent.x0, parent.x1) - 6;
            if (pMaxX <= pMinX) continue;
            int branchX = rng.rangeInt(pMinX, pMaxX);
            int startZ = parent.z0;
            int endZ = std::clamp(startZ + dir * len, baseZ + 10, baseZ + cfg::REGION_SIZE - 10);
            if (std::abs(endZ - startZ) < settings.corridorMinLen) continue;
            cand.x0 = cand.x1 = branchX;
            cand.z0 = std::min(startZ, endZ);
            cand.z1 = std::max(startZ, endZ);
            meta.tipX = branchX;
            meta.tipZ = endZ;
        }

        if (regX == 0 && regZ == 0 &&
            intervalsOverlap(cand.x0, cand.x1, 53, 62, 2) &&
            intervalsOverlap(cand.z0, cand.z1, 53, 62, 2)) {
            continue;
        }
        bool valid = true;
        for (size_t j = 0; j < regCorridors.size(); ++j) {
            if (static_cast<int>(j) == pIdx) continue;
            const auto& other = regCorridors[j];
            if (other.alongX == cand.alongX) {
                if (cand.alongX) {
                    if (std::abs(cand.z0 - other.z0) < settings.minParallelSpacing &&
                        intervalsOverlap(cand.x0, cand.x1, other.x0, other.x1, 4)) {
                        valid = false;
                        break;
                    }
                } else {
                    if (std::abs(cand.x0 - other.x0) < settings.minParallelSpacing &&
                        intervalsOverlap(cand.z0, cand.z1, other.z0, other.z1, 4)) {
                        valid = false;
                        break;
                    }
                }
            } else {
                bool crossX = cand.alongX
                                  ? intervalsOverlap(cand.x0, cand.x1, other.x0, other.x0 + other.width, 2)
                                  : intervalsOverlap(other.x0, other.x1, cand.x0, cand.x0 + cand.width, 2);
                bool crossZ = cand.alongX
                                  ? intervalsOverlap(other.z0, other.z1, cand.z0, cand.z0 + cand.width, 2)
                                  : intervalsOverlap(cand.z0, cand.z1, other.z0, other.z0 + other.width, 2);
                if (crossX && crossZ) {
                    valid = false;
                    break;
                }
            }
        }

        if (!valid) continue;

        parent.connections++;
        regCorridors.push_back(cand);
        branchMeta.push_back(meta);
    }

    // 4. Dead-end reduction:
    //    - 1/3 -> flush L-shaped return corridor loop ("donut/ring") back to parent corridor
    //    - 1/3 -> walled 3x4 room with 1x2m doorway + hinged metal door + Rare Reinforced Cabinet
    //    - 1/3 -> walled 3x3 room with 1x2m doorway + openable floor hatch at far middle + 6m ladder into Sewer biome
    std::vector<DeadEndRoom> deadEndRooms;
    std::vector<HatchRoom> hatchRooms;
    std::vector<CorridorSegment> loopCorridors;

    int deadEndOrdinal = 0;
    size_t origCount = regCorridors.size();
    for (size_t i = 4; i < origCount; ++i) {
        if (regCorridors[i].connections != 1) continue;
        int pIdx = branchMeta[i].parentIdx;
        if (pIdx < 0 || pIdx >= static_cast<int>(origCount)) continue;

        const auto& seg = regCorridors[i];
        const auto& par = regCorridors[pIdx];
        int d = branchMeta[i].dir;
        int mode = deadEndOrdinal % 3;
        deadEndOrdinal++;

        auto hitsStarter = [&](int ax0, int ax1, int az0, int az1) {
            return (regX == 0 && regZ == 0 &&
                    intervalsOverlap(ax0, ax1, 52, 63, 2) &&
                    intervalsOverlap(az0, az1, 52, 63, 2));
        };

        auto segBox = [](const CorridorSegment& c, int& minX, int& maxX, int& minZ, int& maxZ) {
            if (c.alongX) {
                minX = std::min(c.x0, c.x1);
                maxX = std::max(c.x0, c.x1);
                minZ = c.z0;
                maxZ = c.z0 + c.width - 1;
            } else {
                minX = c.x0;
                maxX = c.x0 + c.width - 1;
                minZ = std::min(c.z0, c.z1);
                maxZ = std::max(c.z0, c.z1);
            }
        };
        auto roomAreaClear = [&](int rx0, int rx1, int rz0, int rz1, size_t skipCorridorIdx) -> bool {
            if (rx0 < baseX + 3 || rx1 > baseX + cfg::REGION_SIZE - 4 ||
                rz0 < baseZ + 3 || rz1 > baseZ + cfg::REGION_SIZE - 4) {
                return false;
            }
            if (hitsStarter(rx0, rx1, rz0, rz1)) return false;

            for (size_t j = 0; j < regCorridors.size(); ++j) {
                if (j == skipCorridorIdx) continue;
                int cMinX, cMaxX, cMinZ, cMaxZ;
                segBox(regCorridors[j], cMinX, cMaxX, cMinZ, cMaxZ);
                if (intervalsOverlap(rx0, rx1, cMinX, cMaxX, 1) &&
                    intervalsOverlap(rz0, rz1, cMinZ, cMaxZ, 1)) {
                    return false;
                }
            }
            for (const auto& lc : loopCorridors) {
                int cMinX, cMaxX, cMinZ, cMaxZ;
                segBox(lc, cMinX, cMaxX, cMinZ, cMaxZ);
                if (intervalsOverlap(rx0, rx1, cMinX, cMaxX, 1) &&
                    intervalsOverlap(rz0, rz1, cMinZ, cMaxZ, 1)) {
                    return false;
                }
            }
            for (const auto& existing : state.corridors) {
                if (std::abs(existing.regX - regX) > 1 || std::abs(existing.regZ - regZ) > 1) continue;
                int cMinX, cMaxX, cMinZ, cMaxZ;
                segBox(existing, cMinX, cMaxX, cMinZ, cMaxZ);
                if (intervalsOverlap(rx0, rx1, cMinX, cMaxX, 1) &&
                    intervalsOverlap(rz0, rz1, cMinZ, cMaxZ, 1)) {
                    return false;
                }
            }
            for (const auto& otherRm : deadEndRooms) {
                if (intervalsOverlap(rx0, rx1, otherRm.x0 - 1, otherRm.x1 + 1, 1) &&
                    intervalsOverlap(rz0, rz1, otherRm.z0 - 1, otherRm.z1 + 1, 1)) {
                    return false;
                }
            }
            for (const auto& otherHr : hatchRooms) {
                if (intervalsOverlap(rx0, rx1, otherHr.x0 - 1, otherHr.x1 + 1, 1) &&
                    intervalsOverlap(rz0, rz1, otherHr.z0 - 1, otherHr.z1 + 1, 1)) {
                    return false;
                }
            }
            return true;
        };

        auto hitsAnyRoom = [&](int ax0, int ax1, int az0, int az1) {
            for (const auto& rm : deadEndRooms) {
                if (intervalsOverlap(ax0, ax1, rm.x0 - 1, rm.x1 + 1, 1) &&
                    intervalsOverlap(az0, az1, rm.z0 - 1, rm.z1 + 1, 1)) return true;
            }
            for (const auto& hr : hatchRooms) {
                if (intervalsOverlap(ax0, ax1, hr.x0 - 1, hr.x1 + 1, 1) &&
                    intervalsOverlap(az0, az1, hr.z0 - 1, hr.z1 + 1, 1)) return true;
            }
            return false;
        };

        if (mode == 0) {
            int w = seg.width;
            int loopOffset = rng.rangeInt(14, 22);
            CorridorSegment leg1, leg2;
            leg1.width = w; leg1.regX = regX; leg1.regZ = regZ; leg1.connections = 2; leg1.isLoopReturn = true;
            leg2.width = w; leg2.regX = regX; leg2.regZ = regZ; leg2.connections = 2; leg2.isLoopReturn = true;

            bool built = false;
            if (seg.alongX) {
                int pMinZ = std::min(par.z0, par.z1) + 4;
                int pMaxZ = std::max(par.z0, par.z1) - w - 3;
                for (int sign : {1, -1}) {
                    int retZ = seg.z0 + sign * loopOffset;
                    if (retZ < pMinZ || retZ > pMaxZ) continue;
                    int leg1X = (d > 0) ? (seg.x1 - (w - 1)) : seg.x0;
                    int envMinX = std::min(leg1X, par.x0);
                    int envMaxX = std::max(leg1X + w - 1, par.x0 + par.width - 1);
                    int envMinZ = std::min(seg.z0, retZ);
                    int envMaxZ = std::max(seg.z0, retZ) + w - 1;
                    if (hitsStarter(envMinX, envMaxX, envMinZ, envMaxZ) ||
                        hitsAnyRoom(envMinX, envMaxX, envMinZ, envMaxZ)) continue;

                    leg1.alongX = false;
                    leg1.x0 = leg1.x1 = leg1X;
                    leg1.z0 = envMinZ;
                    leg1.z1 = envMaxZ;

                    leg2.alongX = true;
                    leg2.z0 = leg2.z1 = retZ;
                    leg2.x0 = envMinX;
                    leg2.x1 = envMaxX;
                    built = true;
                    break;
                }
            } else {
                int pMinX = std::min(par.x0, par.x1) + 4;
                int pMaxX = std::max(par.x0, par.x1) - w - 3;
                for (int sign : {1, -1}) {
                    int retX = seg.x0 + sign * loopOffset;
                    if (retX < pMinX || retX > pMaxX) continue;
                    int leg1Z = (d > 0) ? (seg.z1 - (w - 1)) : seg.z0;
                    int envMinX = std::min(seg.x0, retX);
                    int envMaxX = std::max(seg.x0, retX) + w - 1;
                    int envMinZ = std::min(leg1Z, par.z0);
                    int envMaxZ = std::max(leg1Z + w - 1, par.z0 + par.width - 1);
                    if (hitsStarter(envMinX, envMaxX, envMinZ, envMaxZ) ||
                        hitsAnyRoom(envMinX, envMaxX, envMinZ, envMaxZ)) continue;

                    leg1.alongX = true;
                    leg1.z0 = leg1.z1 = leg1Z;
                    leg1.x0 = envMinX;
                    leg1.x1 = envMaxX;

                    leg2.alongX = false;
                    leg2.x0 = leg2.x1 = retX;
                    leg2.z0 = envMinZ;
                    leg2.z1 = envMaxZ;
                    built = true;
                    break;
                }
            }

            if (built) {
                regCorridors[i].connections++;
                regCorridors[pIdx].connections++;
                loopCorridors.push_back(leg1);
                loopCorridors.push_back(leg2);
                state.ringLoopsCreated++;
            }
        } else if (mode == 1) {
            DeadEndRoom rm{};
            rm.door.width = 1.0f;
            rm.door.height = 2.0f;
            rm.door.regX = regX;
            rm.door.regZ = regZ;
            if (seg.alongX) {
                int midZ = seg.z0 + seg.width / 2;
                rm.z0 = midZ - 2;
                rm.z1 = rm.z0 + 3;
                rm.doorZ = midZ;
                if (d > 0) {
                    rm.doorX = seg.x1 + 1;
                    rm.x0 = seg.x1 + 2;
                    rm.x1 = rm.x0 + 2;
                    rm.door.hingePos = {static_cast<float>(rm.doorX) + 0.92f, static_cast<float>(FLOOR_Y), static_cast<float>(midZ)};
                    rm.door.closedYaw = -PI * 0.5f;
                    rm.door.openSign = 1.0f;
                    rm.cabWallX = static_cast<float>(rm.x1 + 1);
                    rm.cabWallZ = 0.5f * (rm.z0 + rm.z1 + 1);
                    rm.cabNormalX = -1;
                    rm.cabNormalZ = 0;
                } else {
                    rm.doorX = seg.x0 - 1;
                    rm.x1 = seg.x0 - 2;
                    rm.x0 = rm.x1 - 2;
                    rm.door.hingePos = {static_cast<float>(rm.doorX) + 0.08f, static_cast<float>(FLOOR_Y), static_cast<float>(midZ + 1)};
                    rm.door.closedYaw = PI * 0.5f;
                    rm.door.openSign = 1.0f;
                    rm.cabWallX = static_cast<float>(rm.x0);
                    rm.cabWallZ = 0.5f * (rm.z0 + rm.z1 + 1);
                    rm.cabNormalX = 1;
                    rm.cabNormalZ = 0;
                }
            } else {
                int midX = seg.x0 + seg.width / 2;
                rm.x0 = midX - 2;
                rm.x1 = rm.x0 + 3;
                rm.doorX = midX;
                if (d > 0) {
                    rm.doorZ = seg.z1 + 1;
                    rm.z0 = seg.z1 + 2;
                    rm.z1 = rm.z0 + 2;
                    rm.door.hingePos = {static_cast<float>(midX), static_cast<float>(FLOOR_Y), static_cast<float>(rm.doorZ) + 0.92f};
                    rm.door.closedYaw = 0.0f;
                    rm.door.openSign = -1.0f;
                    rm.cabWallX = 0.5f * (rm.x0 + rm.x1 + 1);
                    rm.cabWallZ = static_cast<float>(rm.z1 + 1);
                    rm.cabNormalX = 0;
                    rm.cabNormalZ = -1;
                } else {
                    rm.doorZ = seg.z0 - 1;
                    rm.z1 = seg.z0 - 2;
                    rm.z0 = rm.z1 - 2;
                    rm.door.hingePos = {static_cast<float>(midX + 1), static_cast<float>(FLOOR_Y), static_cast<float>(rm.doorZ) + 0.08f};
                    rm.door.closedYaw = PI;
                    rm.door.openSign = -1.0f;
                    rm.cabWallX = 0.5f * (rm.x0 + rm.x1 + 1);
                    rm.cabWallZ = static_cast<float>(rm.z0);
                    rm.cabNormalX = 0;
                    rm.cabNormalZ = 1;
                }
            }

            if (roomAreaClear(rm.x0 - 1, rm.x1 + 1, rm.z0 - 1, rm.z1 + 1, i)) {
                deadEndRooms.push_back(rm);
                state.deadEndRoomsCreated++;
            }
        } else {
            HatchRoom hr{};
            hr.door.width = 1.0f;
            hr.door.height = 2.0f;
            hr.door.regX = regX;
            hr.door.regZ = regZ;
            hr.hatch.width = 1.0f;
            hr.hatch.length = 0.96f;
            hr.hatch.regX = regX;
            hr.hatch.regZ = regZ;
            hr.ladder.bottomY = static_cast<float>(SEWER_FLOOR_Y);
            hr.ladder.topY = static_cast<float>(FLOOR_Y);
            hr.ladder.regX = regX;
            hr.ladder.regZ = regZ;

            if (seg.alongX) {
                int midZ = seg.z0 + seg.width / 2;
                hr.z0 = midZ - 1;
                hr.z1 = midZ + 1;
                hr.doorZ = midZ;
                hr.hatchZ = midZ;
                if (d > 0) {
                    hr.doorX = seg.x1 + 1;
                    hr.x0 = seg.x1 + 2;
                    hr.x1 = hr.x0 + 2;
                    hr.hatchX = hr.x1;
                    hr.backNormalX = -1;
                    hr.backNormalZ = 0;
                    hr.door.hingePos = {static_cast<float>(hr.doorX) + 0.92f, static_cast<float>(FLOOR_Y), static_cast<float>(midZ)};
                    hr.door.closedYaw = -PI * 0.5f;
                    hr.door.openSign = 1.0f;
                    hr.hatch.hingePos = {static_cast<float>(hr.hatchX) + 0.96f, static_cast<float>(FLOOR_Y), static_cast<float>(midZ)};
                    hr.hatch.closedYaw = -PI * 0.5f;
                } else {
                    hr.doorX = seg.x0 - 1;
                    hr.x1 = seg.x0 - 2;
                    hr.x0 = hr.x1 - 2;
                    hr.hatchX = hr.x0;
                    hr.backNormalX = 1;
                    hr.backNormalZ = 0;
                    hr.door.hingePos = {static_cast<float>(hr.doorX) + 0.08f, static_cast<float>(FLOOR_Y), static_cast<float>(midZ + 1)};
                    hr.door.closedYaw = PI * 0.5f;
                    hr.door.openSign = 1.0f;
                    hr.hatch.hingePos = {static_cast<float>(hr.hatchX) + 0.04f, static_cast<float>(FLOOR_Y), static_cast<float>(midZ + 1)};
                    hr.hatch.closedYaw = PI * 0.5f;
                }
            } else {
                int midX = seg.x0 + seg.width / 2;
                hr.x0 = midX - 1;
                hr.x1 = midX + 1;
                hr.doorX = midX;
                hr.hatchX = midX;
                if (d > 0) {
                    hr.doorZ = seg.z1 + 1;
                    hr.z0 = seg.z1 + 2;
                    hr.z1 = hr.z0 + 2;
                    hr.hatchZ = hr.z1;
                    hr.backNormalX = 0;
                    hr.backNormalZ = -1;
                    hr.door.hingePos = {static_cast<float>(midX), static_cast<float>(FLOOR_Y), static_cast<float>(hr.doorZ) + 0.92f};
                    hr.door.closedYaw = 0.0f;
                    hr.door.openSign = -1.0f;
                    hr.hatch.hingePos = {static_cast<float>(midX + 1), static_cast<float>(FLOOR_Y), static_cast<float>(hr.hatchZ) + 0.96f};
                    hr.hatch.closedYaw = PI;
                } else {
                    hr.doorZ = seg.z0 - 1;
                    hr.z1 = seg.z0 - 2;
                    hr.z0 = hr.z1 - 2;
                    hr.hatchZ = hr.z0;
                    hr.backNormalX = 0;
                    hr.backNormalZ = 1;
                    hr.door.hingePos = {static_cast<float>(midX + 1), static_cast<float>(FLOOR_Y), static_cast<float>(hr.doorZ) + 0.08f};
                    hr.door.closedYaw = PI;
                    hr.door.openSign = -1.0f;
                    hr.hatch.hingePos = {static_cast<float>(midX), static_cast<float>(FLOOR_Y), static_cast<float>(hr.hatchZ) + 0.04f};
                    hr.hatch.closedYaw = 0.0f;
                }
            }
            hr.hatch.cellX = hr.hatchX;
            hr.hatch.cellZ = hr.hatchZ;
            hr.ladder.wallNormal = {static_cast<float>(hr.backNormalX), 0.0f, static_cast<float>(hr.backNormalZ)};
            hr.ladder.climbBox = {
                {static_cast<float>(hr.hatchX) + 0.08f, static_cast<float>(SEWER_FLOOR_Y), static_cast<float>(hr.hatchZ) + 0.08f},
                {static_cast<float>(hr.hatchX) + 0.92f, static_cast<float>(FLOOR_Y) + 0.22f, static_cast<float>(hr.hatchZ) + 0.92f}
            };

            bool inRegBounds = (hr.hatchX >= baseX + 5 && hr.hatchX <= baseX + cfg::REGION_SIZE - 6 &&
                                hr.hatchZ >= baseZ + 5 && hr.hatchZ <= baseZ + cfg::REGION_SIZE - 6);
            if (inRegBounds && roomAreaClear(hr.x0 - 1, hr.x1 + 1, hr.z0 - 1, hr.z1 + 1, i)) {
                hatchRooms.push_back(hr);
                state.hatchRoomsCreated++;
            }
        }
    }

    for (const auto& lc : loopCorridors) {
        regCorridors.push_back(lc);
    }

    // Pass 1: Place outer concrete shells for all corridors, 3x4 dead-end rooms & 3x3 sewer-hatch rooms
    for (const auto& seg : regCorridors) {
        fillCorridorShell(state.world, seg);
    }
    for (const auto& rm : deadEndRooms) {
        state.world.fillBox(rm.x0 - 1, FLOOR_Y - 1, rm.z0 - 1, rm.x1 + 1, FLOOR_Y + CEIL_H, rm.z1 + 1, BlockType::Concrete);
    }
    for (const auto& hr : hatchRooms) {
        state.world.fillBox(hr.x0 - 1, FLOOR_Y - 1, hr.z0 - 1, hr.x1 + 1, FLOOR_Y + CEIL_H, hr.z1 + 1, BlockType::Concrete);
    }
    // Pass 2: Carve air/floor/ceiling for all corridors, 3x4 rooms, 3x3 hatch rooms & their 1x2m doorways
    for (const auto& seg : regCorridors) {
        carveCorridor(state.world, seg);
    }
    for (const auto& rm : deadEndRooms) {
        state.world.fillBox(rm.x0, FLOOR_Y, rm.z0, rm.x1, FLOOR_Y + CEIL_H - 1, rm.z1, BlockType::Air);
        state.world.fillBox(rm.x0, FLOOR_Y - 1, rm.z0, rm.x1, FLOOR_Y - 1, rm.z1, BlockType::TechPanel);
        state.world.fillBox(rm.x0, FLOOR_Y + CEIL_H, rm.z0, rm.x1, FLOOR_Y + CEIL_H, rm.z1, BlockType::DarkSteel);
        state.world.fillBox(rm.doorX, FLOOR_Y, rm.doorZ, rm.doorX, FLOOR_Y + 1, rm.doorZ, BlockType::Air);
        state.world.setBlock(rm.doorX, FLOOR_Y - 1, rm.doorZ, BlockType::TechPanel);
        state.roomDoors.push_back(rm.door);
    }
    for (const auto& hr : hatchRooms) {
        state.world.fillBox(hr.x0, FLOOR_Y, hr.z0, hr.x1, FLOOR_Y + CEIL_H - 1, hr.z1, BlockType::Air);
        state.world.fillBox(hr.x0, FLOOR_Y - 1, hr.z0, hr.x1, FLOOR_Y - 1, hr.z1, BlockType::TechPanel);
        state.world.fillBox(hr.x0, FLOOR_Y + CEIL_H, hr.z0, hr.x1, FLOOR_Y + CEIL_H, hr.z1, BlockType::DarkSteel);
        state.world.fillBox(hr.doorX, FLOOR_Y, hr.doorZ, hr.doorX, FLOOR_Y + 1, hr.doorZ, BlockType::Air);
        state.world.setBlock(hr.doorX, FLOOR_Y - 1, hr.doorZ, BlockType::TechPanel);
        state.hatchRoomDoors.push_back(hr.door);
        state.hatches.push_back(hr.hatch);
        state.ladders.push_back(hr.ladder);
    }
    for (const auto& existing : state.corridors) {
        if (std::abs(existing.regX - regX) <= 1 && std::abs(existing.regZ - regZ) <= 1) {
            carveCorridor(state.world, existing);
        }
    }

    // Populate lamps, lockers, double-door metal cabinets, wall burrows and 3D furniture
    for (const auto& seg : regCorridors) {
        populateCorridor(state.world, seg, state.pointLights, state.lockers,
                         state.cabinets, state.lootSurfaces, state.ratBurrows,
                         state.spawnPos, settings, rng);
        state.corridors.push_back(seg);
    }

    // Furnish each 3x4 dead-end room with a warm wall lamp & a Rare Reinforced Cabinet
    for (const auto& rm : deadEndRooms) {
        placeWallLamp(state.world, state.pointLights, rm.cabWallX, rm.cabWallZ,
                      rm.cabNormalX, rm.cabNormalZ, regX, regZ, settings);
        placeMetalCabinet(state.world, state.cabinets, state.lootSurfaces,
                          rm.cabWallX, rm.cabWallZ, rm.cabNormalX, rm.cabNormalZ,
                          regX, regZ, state.spawnPos, rng, true);
    }

    // Furnish each 3x3 sewer-hatch room with a wall lamp & hazard rim around the openable floor hatch
    for (const auto& hr : hatchRooms) {
        float lampWallX = (hr.backNormalX < 0) ? static_cast<float>(hr.x1 + 1)
                        : (hr.backNormalX > 0) ? static_cast<float>(hr.x0)
                                               : (static_cast<float>(hr.hatchX) + 0.5f);
        float lampWallZ = (hr.backNormalZ < 0) ? static_cast<float>(hr.z1 + 1)
                        : (hr.backNormalZ > 0) ? static_cast<float>(hr.z0)
                                               : (static_cast<float>(hr.hatchZ) + 0.5f);
        placeWallLamp(state.world, state.pointLights, lampWallX, lampWallZ,
                      hr.backNormalX, hr.backNormalZ, regX, regZ, settings);
        float fx = static_cast<float>(hr.hatchX);
        float fz = static_cast<float>(hr.hatchZ);
        float fy = static_cast<float>(FLOOR_Y);
        state.world.addProp({{fx - 0.08f, fy, fz - 0.08f}, {fx + 1.08f, fy + 0.025f, fz}}, BlockType::HazardStripe, false, false, true, regX, regZ);
        state.world.addProp({{fx - 0.08f, fy, fz + 1.0f}, {fx + 1.08f, fy + 0.025f, fz + 1.08f}}, BlockType::HazardStripe, false, false, true, regX, regZ);
        state.world.addProp({{fx - 0.08f, fy, fz}, {fx, fy + 0.025f, fz + 1.0f}}, BlockType::HazardStripe, false, false, true, regX, regZ);
        state.world.addProp({{fx + 1.0f, fy, fz}, {fx + 1.08f, fy + 0.025f, fz + 1.0f}}, BlockType::HazardStripe, false, false, true, regX, regZ);
    }

    return hatchRooms;
}

} // namespace mega::gen_detail
