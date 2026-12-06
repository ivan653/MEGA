#include "world/gen/GeneratorInternal.hpp"
#include <algorithm>
#include <cmath>
#include <set>
#include <utility>
#include <vector>

namespace mega::gen_detail {

namespace {

SewerBorderPortal computeSewerBorderPortal(uint64_t baseSeed, int bx, int bz, int axis) {
    Rng brng(borderPortalSeed(baseSeed, bx, bz, axis));
    SewerBorderPortal p;
    p.width = brng.rangeInt(2, 5);
    p.height = brng.rangeInt(2, 3);
    p.channelWidth = (p.width < 4) ? 1 : 2;
    p.channelOffset = (p.width < 4) ? (brng.chance(0.5f) ? 0 : (p.width - 1)) : ((p.width - 2) / 2);

    // Alternate portal band by parity so opposite borders of ANY region NEVER align straight through!
    bool oddParity = ((bx + bz) & 1) != 0;
    int bandMin = 22, bandMax = 52;
    if (axis == 0) { // Vertical border (West/East): Z band
        if (oddParity) { bandMin = 70; bandMax = 100; }
        p.coord = bz * cfg::REGION_SIZE + brng.rangeInt(bandMin, bandMax);
    } else { // Horizontal border (North/South): X band
        if (!oddParity) { bandMin = 70; bandMax = 100; }
        p.coord = bx * cfg::REGION_SIZE + brng.rangeInt(bandMin, bandMax);
    }
    return p;
}

} // namespace

void generateSewerBiomeRegion(MegaResult& state, int regX, int regZ,
                              const std::vector<HatchRoom>& hatchRooms,
                              const GameSettings& settings) {
    const int baseX = regX * cfg::REGION_SIZE;
    const int baseZ = regZ * cfg::REGION_SIZE;

    Rng srng(regionSeed(state.seed ^ 0x5E7E90001ULL, regX, regZ));
    std::vector<SewerSegment> regSewers;
    struct SewerDoorSpec {
        int doorX, doorZ;
        int segAIdx, segBIdx;
        RoomDoorPlacement door;
    };
    struct SewerBridgeSpec {
        int segIdx;
        int alongCoord;
    };
    std::vector<SewerDoorSpec> regSewerDoors;
    std::vector<SewerBridgeSpec> regSewerBridges;
    std::set<std::pair<int, int>> protectedFloorCells;

    auto makeChannel = [&](SewerSegment& s) {
        if (s.width < 4) {
            s.channelWidth = 1;
            s.channelOffset = srng.chance(0.5f) ? 0 : (s.width - 1);
        } else {
            s.channelWidth = 2;
            s.channelOffset = (s.width - 2) / 2;
        }
    };

    auto overlapsExistingSewer = [&](const SewerSegment& cand, int skipIdx, int margin = 2) -> bool {
        int cMinX, cMaxX, cMinZ, cMaxZ;
        sewerBounds(cand, cMinX, cMaxX, cMinZ, cMaxZ);
        for (size_t j = 0; j < regSewers.size(); ++j) {
            if (static_cast<int>(j) == skipIdx) continue;
            int oMinX, oMaxX, oMinZ, oMaxZ;
            sewerBounds(regSewers[j], oMinX, oMaxX, oMinZ, oMaxZ);
            if (intervalsOverlap(cMinX, cMaxX, oMinX, oMaxX, margin) &&
                intervalsOverlap(cMinZ, cMaxZ, oMinZ, oMaxZ, margin)) {
                return true;
            }
        }
        return false;
    };

    // 5a. Staggered border stubs (never aligned across opposite sides of a region!)
    auto westP  = computeSewerBorderPortal(state.seed, regX,     regZ,     0);
    auto eastP  = computeSewerBorderPortal(state.seed, regX + 1, regZ,     0);
    auto northP = computeSewerBorderPortal(state.seed, regX,     regZ,     1);
    auto southP = computeSewerBorderPortal(state.seed, regX,     regZ + 1, 1);

    {
        int wLen = srng.rangeInt(22, 36);
        SewerSegment ws;
        ws.alongX = true; ws.width = westP.width; ws.height = westP.height;
        ws.channelOffset = westP.channelOffset; ws.channelWidth = westP.channelWidth;
        ws.x0 = baseX; ws.x1 = baseX + wLen; ws.z0 = ws.z1 = westP.coord;
        ws.regX = regX; ws.regZ = regZ;
        regSewers.push_back(ws);

        int eLen = srng.rangeInt(22, 36);
        SewerSegment es;
        es.alongX = true; es.width = eastP.width; es.height = eastP.height;
        es.channelOffset = eastP.channelOffset; es.channelWidth = eastP.channelWidth;
        es.x0 = baseX + cfg::REGION_SIZE - eLen; es.x1 = baseX + cfg::REGION_SIZE; es.z0 = es.z1 = eastP.coord;
        es.regX = regX; es.regZ = regZ;
        regSewers.push_back(es);

        int nLen = srng.rangeInt(22, 36);
        SewerSegment ns;
        ns.alongX = false; ns.width = northP.width; ns.height = northP.height;
        ns.channelOffset = northP.channelOffset; ns.channelWidth = northP.channelWidth;
        ns.x0 = ns.x1 = northP.coord; ns.z0 = baseZ; ns.z1 = baseZ + nLen;
        ns.regX = regX; ns.regZ = regZ;
        regSewers.push_back(ns);

        int sLen = srng.rangeInt(22, 36);
        SewerSegment ss;
        ss.alongX = false; ss.width = southP.width; ss.height = southP.height;
        ss.channelOffset = southP.channelOffset; ss.channelWidth = southP.channelWidth;
        ss.x0 = ss.x1 = southP.coord; ss.z0 = baseZ + cfg::REGION_SIZE - sLen; ss.z1 = baseZ + cfg::REGION_SIZE;
        ss.regX = regX; ss.regZ = regZ;
        regSewers.push_back(ss);
    }

    // 5b. Connect every 3x3 Hatch-Room 6m ladder shaft straight into a Sewer tunnel!
    for (const auto& hr : hatchRooms) {
        protectedFloorCells.insert({hr.hatchX, hr.hatchZ});
        bool alreadyInTunnel = false;
        for (const auto& s : regSewers) {
            int sMinX, sMaxX, sMinZ, sMaxZ;
            sewerBounds(s, sMinX, sMaxX, sMinZ, sMaxZ);
            if (hr.hatchX >= sMinX && hr.hatchX <= sMaxX && hr.hatchZ >= sMinZ && hr.hatchZ <= sMaxZ) {
                alreadyInTunnel = true;
                break;
            }
        }
        if (alreadyInTunnel) continue;

        bool builtHatchTunnel = false;
        for (int attempt = 0; attempt < 16 && !builtHatchTunnel; ++attempt) {
            SewerSegment hs;
            hs.width = srng.rangeInt(2, 6);
            hs.height = srng.rangeInt(2, 3);
            hs.regX = regX;
            hs.regZ = regZ;
            makeChannel(hs);
            int len = srng.rangeInt(24, 52);

            bool tryAlongX = (attempt < 8) ? (hr.backNormalX != 0) : (hr.backNormalX == 0);
            int dirSign = tryAlongX
                              ? ((hr.backNormalX != 0) ? hr.backNormalX : (srng.chance(0.5f) ? 1 : -1))
                              : ((hr.backNormalZ != 0) ? hr.backNormalZ : (srng.chance(0.5f) ? 1 : -1));
            hs.alongX = tryAlongX;

            int dryOff = (hs.channelOffset > 0) ? 0 : (hs.width - 1);
            if (tryAlongX) {
                hs.z0 = hs.z1 = hr.hatchZ - dryOff;
                if (dirSign > 0) {
                    hs.x0 = hr.hatchX;
                    hs.x1 = std::min(baseX + cfg::REGION_SIZE - 4, hs.x0 + len);
                } else {
                    hs.x1 = hr.hatchX;
                    hs.x0 = std::max(baseX + 4, hs.x1 - len);
                }
                int actualLen = hs.x1 - hs.x0;
                if (actualLen < 20 || actualLen > 60) continue;
                if (hs.z0 < baseZ + 4 || hs.z0 + hs.width > baseZ + cfg::REGION_SIZE - 4) continue;
            } else {
                hs.x0 = hs.x1 = hr.hatchX - dryOff;
                if (dirSign > 0) {
                    hs.z0 = hr.hatchZ;
                    hs.z1 = std::min(baseZ + cfg::REGION_SIZE - 4, hs.z0 + len);
                } else {
                    hs.z1 = hr.hatchZ;
                    hs.z0 = std::max(baseZ + 4, hs.z1 - len);
                }
                int actualLen = hs.z1 - hs.z0;
                if (actualLen < 20 || actualLen > 60) continue;
                if (hs.x0 < baseX + 4 || hs.x0 + hs.width > baseX + cfg::REGION_SIZE - 4) continue;
            }

            if (!overlapsExistingSewer(hs, -1, 1)) {
                regSewers.push_back(hs);
                builtHatchTunnel = true;
            }
        }
        if (!builtHatchTunnel) {
            SewerSegment hs;
            hs.width = 3; hs.height = 3; hs.channelWidth = 1; hs.channelOffset = 2;
            hs.regX = regX; hs.regZ = regZ;
            if (hr.backNormalX != 0) {
                hs.alongX = true; hs.z0 = hs.z1 = hr.hatchZ;
                hs.x0 = (hr.backNormalX > 0) ? hr.hatchX : std::max(baseX + 2, hr.hatchX - 22);
                hs.x1 = (hr.backNormalX > 0) ? std::min(baseX + cfg::REGION_SIZE - 2, hr.hatchX + 22) : hr.hatchX;
            } else {
                hs.alongX = false; hs.x0 = hs.x1 = hr.hatchX;
                hs.z0 = (hr.backNormalZ > 0) ? hr.hatchZ : std::max(baseZ + 2, hr.hatchZ - 22);
                hs.z1 = (hr.backNormalZ > 0) ? std::min(baseZ + cfg::REGION_SIZE - 2, hr.hatchZ + 22) : hr.hatchZ;
            }
            regSewers.push_back(hs);
        }
    }

    // 5c. Grow sewer network via ONLY T-junctions AND parallel side-adjacent door-separated tunnels!
    std::vector<int> segConnCount(regSewers.size(), 0);
    int localTCount = 0;
    int localParallelCount = 0;
    const size_t targetSewers = 15;

    for (int attempt = 0; attempt < 160 && regSewers.size() < targetSewers; ++attempt) {
        int pIdx = srng.rangeInt(0, static_cast<int>(regSewers.size()) - 1);
        if (attempt < 24) {
            for (size_t k = 0; k < regSewers.size(); ++k) {
                if (segConnCount[k] == 0) { pIdx = static_cast<int>(k); break; }
            }
        }
        if (segConnCount[pIdx] >= 3) continue;
        const SewerSegment parent = regSewers[pIdx];

        bool wantParallel = (localParallelCount < localTCount) ? true
                          : (localTCount < localParallelCount) ? false
                          : srng.chance(0.5f);

        int wB = srng.rangeInt(2, 6);
        int hB = srng.rangeInt(2, 3);
        int lenB = srng.rangeInt(20, 60);

        if (wantParallel) {
            int endSign = srng.chance(0.5f) ? 1 : -1;
            if (parent.alongX) {
                if (parent.x0 <= baseX + 1) endSign = 1;
                else if (parent.x1 >= baseX + cfg::REGION_SIZE - 1) endSign = -1;
            } else {
                if (parent.z0 <= baseZ + 1) endSign = 1;
                else if (parent.z1 >= baseZ + cfg::REGION_SIZE - 1) endSign = -1;
            }
            int side = srng.chance(0.5f) ? 1 : -1;
            int overlap = srng.rangeInt(4, 7);

            SewerSegment cand;
            cand.alongX = parent.alongX;
            cand.width = wB;
            cand.height = hB;
            cand.joinedByParallelDoor = true;
            cand.regX = regX;
            cand.regZ = regZ;
            makeChannel(cand);

            SewerDoorSpec dSpec{};
            dSpec.segAIdx = pIdx;
            dSpec.door.width = 1.0f;
            dSpec.door.height = 2.0f;
            dSpec.door.isSewerDoor = true;
            dSpec.door.locked = srng.chance(0.10f);
            dSpec.door.regX = regX;
            dSpec.door.regZ = regZ;

            if (parent.alongX) {
                int wallZ = (side > 0) ? (parent.z0 + parent.width) : (parent.z0 - 1);
                cand.z0 = cand.z1 = (side > 0) ? (wallZ + 1) : (wallZ - wB);
                if (endSign > 0) {
                    cand.x0 = parent.x1 - overlap;
                    cand.x1 = std::min(baseX + cfg::REGION_SIZE - 4, cand.x0 + lenB);
                    dSpec.doorX = parent.x1 - 2;
                } else {
                    cand.x1 = parent.x0 + overlap;
                    cand.x0 = std::max(baseX + 4, cand.x1 - lenB);
                    dSpec.doorX = parent.x0 + 2;
                }
                int actualLen = cand.x1 - cand.x0;
                if (actualLen < 20 || actualLen > 60) continue;
                if (cand.z0 < baseZ + 4 || cand.z0 + cand.width > baseZ + cfg::REGION_SIZE - 4) continue;
                dSpec.doorZ = wallZ;
                if (side > 0) {
                    dSpec.door.hingePos = {static_cast<float>(dSpec.doorX), static_cast<float>(SEWER_FLOOR_Y), static_cast<float>(wallZ) + 0.92f};
                    dSpec.door.closedYaw = 0.0f;
                    dSpec.door.openSign = -1.0f;
                } else {
                    dSpec.door.hingePos = {static_cast<float>(dSpec.doorX + 1), static_cast<float>(SEWER_FLOOR_Y), static_cast<float>(wallZ) + 0.08f};
                    dSpec.door.closedYaw = PI;
                    dSpec.door.openSign = -1.0f;
                }
            } else {
                int wallX = (side > 0) ? (parent.x0 + parent.width) : (parent.x0 - 1);
                cand.x0 = cand.x1 = (side > 0) ? (wallX + 1) : (wallX - wB);
                if (endSign > 0) {
                    cand.z0 = parent.z1 - overlap;
                    cand.z1 = std::min(baseZ + cfg::REGION_SIZE - 4, cand.z0 + lenB);
                    dSpec.doorZ = parent.z1 - 2;
                } else {
                    cand.z1 = parent.z0 + overlap;
                    cand.z0 = std::max(baseZ + 4, cand.z1 - lenB);
                    dSpec.doorZ = parent.z0 + 2;
                }
                int actualLen = cand.z1 - cand.z0;
                if (actualLen < 20 || actualLen > 60) continue;
                if (cand.x0 < baseX + 4 || cand.x0 + cand.width > baseX + cfg::REGION_SIZE - 4) continue;
                dSpec.doorX = wallX;
                if (side > 0) {
                    dSpec.door.hingePos = {static_cast<float>(wallX) + 0.92f, static_cast<float>(SEWER_FLOOR_Y), static_cast<float>(dSpec.doorZ)};
                    dSpec.door.closedYaw = -PI * 0.5f;
                    dSpec.door.openSign = 1.0f;
                } else {
                    dSpec.door.hingePos = {static_cast<float>(wallX) + 0.08f, static_cast<float>(SEWER_FLOOR_Y), static_cast<float>(dSpec.doorZ + 1)};
                    dSpec.door.closedYaw = PI * 0.5f;
                    dSpec.door.openSign = 1.0f;
                }
            }

            if (overlapsExistingSewer(cand, pIdx, 2)) continue;

            int bIdx = static_cast<int>(regSewers.size());
            dSpec.segBIdx = bIdx;
            regSewers.push_back(cand);
            segConnCount.push_back(1);
            segConnCount[pIdx]++;
            regSewerDoors.push_back(dSpec);
            int alongC = parent.alongX ? dSpec.doorX : dSpec.doorZ;
            regSewerBridges.push_back({pIdx, alongC});
            regSewerBridges.push_back({bIdx, alongC});
            localParallelCount++;
            state.sewerParallelDoorsCreated++;
        } else {
            int dir = srng.chance(0.5f) ? 1 : -1;
            SewerSegment cand;
            cand.alongX = !parent.alongX;
            cand.width = wB;
            cand.height = hB;
            cand.joinedByTJunction = true;
            cand.regX = regX;
            cand.regZ = regZ;
            makeChannel(cand);

            int tAlongCoord = 0;
            if (parent.alongX) {
                int minBX = parent.x0 + 4;
                int maxBX = parent.x1 - wB - 4;
                if (maxBX <= minBX) continue;
                int branchX = srng.rangeInt(minBX, maxBX);
                cand.x0 = cand.x1 = branchX;
                if (dir > 0) {
                    cand.z0 = parent.z0 + parent.width;
                    cand.z1 = std::min(baseZ + cfg::REGION_SIZE - 4, cand.z0 + lenB);
                } else {
                    cand.z1 = parent.z0 - 1;
                    cand.z0 = std::max(baseZ + 4, cand.z1 - lenB);
                }
                int actualLen = cand.z1 - cand.z0;
                if (actualLen < 20 || actualLen > 60) continue;
                bool oppExists = false;
                for (size_t j = 0; j < regSewers.size(); ++j) {
                    if (static_cast<int>(j) == pIdx || regSewers[j].alongX) continue;
                    int oMinX, oMaxX, oMinZ, oMaxZ;
                    sewerBounds(regSewers[j], oMinX, oMaxX, oMinZ, oMaxZ);
                    if (intervalsOverlap(branchX, branchX + wB - 1, oMinX, oMaxX, 3) &&
                        intervalsOverlap(parent.z0 - 2, parent.z0 + parent.width + 1, oMinZ, oMaxZ, 1)) {
                        oppExists = true;
                        break;
                    }
                }
                if (oppExists) continue;
                tAlongCoord = branchX + wB / 2;
            } else {
                int minBZ = parent.z0 + 4;
                int maxBZ = parent.z1 - wB - 4;
                if (maxBZ <= minBZ) continue;
                int branchZ = srng.rangeInt(minBZ, maxBZ);
                cand.z0 = cand.z1 = branchZ;
                if (dir > 0) {
                    cand.x0 = parent.x0 + parent.width;
                    cand.x1 = std::min(baseX + cfg::REGION_SIZE - 4, cand.x0 + lenB);
                } else {
                    cand.x1 = parent.x0 - 1;
                    cand.x0 = std::max(baseX + 4, cand.x1 - lenB);
                }
                int actualLen = cand.x1 - cand.x0;
                if (actualLen < 20 || actualLen > 60) continue;
                bool oppExists = false;
                for (size_t j = 0; j < regSewers.size(); ++j) {
                    if (static_cast<int>(j) == pIdx || !regSewers[j].alongX) continue;
                    int oMinX, oMaxX, oMinZ, oMaxZ;
                    sewerBounds(regSewers[j], oMinX, oMaxX, oMinZ, oMaxZ);
                    if (intervalsOverlap(branchZ, branchZ + wB - 1, oMinZ, oMaxZ, 3) &&
                        intervalsOverlap(parent.x0 - 2, parent.x0 + parent.width + 1, oMinX, oMaxX, 1)) {
                        oppExists = true;
                        break;
                    }
                }
                if (oppExists) continue;
                tAlongCoord = branchZ + wB / 2;
            }

            if (overlapsExistingSewer(cand, pIdx, 2)) continue;

            regSewers.push_back(cand);
            segConnCount.push_back(1);
            segConnCount[pIdx]++;
            regSewerBridges.push_back({pIdx, tAlongCoord});
            localTCount++;
            state.sewerTJunctionsCreated++;
        }
    }

    // 5d. Carve all Sewer shells -> interiors + 1m-deep drainage channels -> doorways -> 6m ladder shafts!
    for (const auto& s : regSewers) {
        fillSewerShell(state.world, s);
    }
    for (const auto& hr : hatchRooms) {
        state.world.fillBox(hr.hatchX - 1, SEWER_FLOOR_Y - 1, hr.hatchZ - 1,
                            hr.hatchX + 1, FLOOR_Y - 2, hr.hatchZ + 1,
                            BlockType::SewerBrick);
    }
    for (const auto& s : regSewers) {
        carveSewerTunnel(state.world, s, protectedFloorCells);
    }
    for (const auto& existing : state.sewerTunnels) {
        if (std::abs(existing.regX - regX) <= 1 && std::abs(existing.regZ - regZ) <= 1) {
            carveSewerTunnel(state.world, existing, protectedFloorCells);
        }
    }
    for (const auto& ds : regSewerDoors) {
        state.world.fillBox(ds.doorX, SEWER_FLOOR_Y, ds.doorZ,
                            ds.doorX, SEWER_FLOOR_Y + 1, ds.doorZ, BlockType::Air);
        state.world.setBlock(ds.doorX, SEWER_FLOOR_Y - 1, ds.doorZ, BlockType::SewerFloor);
        state.sewerDoors.push_back(ds.door);
    }
    for (const auto& hr : hatchRooms) {
        state.world.fillBox(hr.hatchX, SEWER_FLOOR_Y, hr.hatchZ,
                            hr.hatchX, FLOOR_Y - 1, hr.hatchZ, BlockType::Air);
        state.world.setBlock(hr.hatchX, SEWER_FLOOR_Y - 1, hr.hatchZ, BlockType::SewerFloor);
        buildLadderProps(state.world, hr.hatchX, hr.hatchZ, hr.backNormalX, hr.backNormalZ, regX, regZ);
        PointLight3D shaftLight;
        shaftLight.pos = {hr.hatchX + 0.5f, static_cast<float>(SEWER_FLOOR_Y) + 2.2f, hr.hatchZ + 0.5f};
        shaftLight.color = {0.74f, 0.88f, 0.42f};
        shaftLight.radius = 12.0f;
        shaftLight.intensity = 1.15f;
        shaftLight.regX = regX;
        shaftLight.regZ = regZ;
        state.pointLights.push_back(shaftLight);
    }
    for (const auto& hp : state.hatches) {
        if (std::abs(hp.regX - regX) <= 1 && std::abs(hp.regZ - regZ) <= 1) {
            state.world.fillBox(hp.cellX, SEWER_FLOOR_Y, hp.cellZ,
                                hp.cellX, FLOOR_Y - 1, hp.cellZ, BlockType::Air);
            state.world.setBlock(hp.cellX, SEWER_FLOOR_Y - 1, hp.cellZ, BlockType::SewerFloor);
        }
    }

    // 5e. Place grate bridges at doorways/junctions & populate distinct Sewer interior props!
    for (const auto& br : regSewerBridges) {
        if (br.segIdx >= 0 && br.segIdx < static_cast<int>(regSewers.size())) {
            placeSewerBridgeAt(state.world, regSewers[br.segIdx], br.alongCoord);
        }
    }
    for (const auto& s : regSewers) {
        populateSewerTunnel(state.world, s, state.pointLights, state.lootSurfaces,
                            state.mossPatches, state.ratBurrows, state.spawnPos, settings,
                            protectedFloorCells, srng);
        state.sewerTunnels.push_back(s);
    }
}

} // namespace mega::gen_detail
