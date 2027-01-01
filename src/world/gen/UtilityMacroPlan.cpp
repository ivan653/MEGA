#include "world/gen/UtilityMacroPlan.hpp"
#include "core/Rng.hpp"
#include <algorithm>
#include <cmath>
#include <queue>
#include <utility>

namespace mega {

namespace {

// Clamps world coordinates strictly inside the 11x11 UtilityComplex biome [-632..+759]
constexpr int WORLD_MIN = MegaGenerator::BIOME_MIN_REG * cfg::REGION_SIZE + 8;
constexpr int WORLD_MAX = (MegaGenerator::BIOME_MAX_REG + 1) * cfg::REGION_SIZE - 9;

void corridorBounds(const MacroCorridor& c, int& x0, int& z0, int& x1, int& z1) {
    x0 = c.x0;
    z0 = c.z0;
    x1 = c.alongX ? c.x1 : (c.x0 + c.width - 1);
    z1 = c.alongX ? (c.z0 + c.width - 1) : c.z1;
}

bool boxOverlaps(int ax0, int az0, int ax1, int az1,
                 int bx0, int bz0, int bx1, int bz1, int margin) {
    return (ax0 - margin <= bx1 && ax1 + margin >= bx0 &&
            az0 - margin <= bz1 && az1 + margin >= bz0);
}

// Keep Region (0,0) ([0..127] x [0..127]) completely clear of MacroRooms so the
// Starter Room & local (0,0) generator never collide with outer MacroPlan rooms!
bool hitsRegionZero(int x0, int z0, int x1, int z1, int margin) {
    return boxOverlaps(x0, z0, x1, z1, 0, 0, cfg::REGION_SIZE - 1, cfg::REGION_SIZE - 1, margin);
}

// Strict invariant: a MacroRoom must have >= 1-voxel solid wall separation from EVERY
// other MacroRoom AND from EVERY main artery corridor (margin 0 for isLoopReturn L-corridors).
bool roomIsClear(const UtilityMacroPlan& plan, int x0, int z0, int x1, int z1) {
    if (x0 < WORLD_MIN + 2 || x1 > WORLD_MAX - 2 || z0 < WORLD_MIN + 2 || z1 > WORLD_MAX - 2) {
        return false;
    }
    if (hitsRegionZero(x0, z0, x1, z1, 2)) return false;
    for (const auto& r : plan.rooms) {
        if (boxOverlaps(x0, z0, x1, z1, r.x0, r.z0, r.x1, r.z1, 1)) return false;
    }
    for (const auto& c : plan.corridors) {
        int cx0 = 0, cz0 = 0, cx1 = 0, cz1 = 0;
        corridorBounds(c, cx0, cz0, cx1, cz1);
        int margin = c.isLoopReturn ? 0 : 1;
        if (boxOverlaps(x0, z0, x1, z1, cx0, cz0, cx1, cz1, margin)) return false;
    }
    return true;
}

int heightForPoi(UtilityPoiType t, bool isHall) {
    switch (t) {
        case UtilityPoiType::BoilerHall:          return isHall ? 6 : 5;
        case UtilityPoiType::RackWarehouse:       return isHall ? 5 : 4;
        case UtilityPoiType::TransformerRoom:     return isHall ? 5 : 4;
        case UtilityPoiType::MaintenanceWorkshop: return 4;
        case UtilityPoiType::ControlRoom:         return 3;
        case UtilityPoiType::BreakRoom:           return 3;
        default:                                  return 4;
    }
}

// Helper: safely adds a MacroRoom if clear; returns room index or -1
int tryAddRoom(UtilityMacroPlan& plan, const MacroRoom& rm) {
    if (!roomIsClear(plan, rm.x0, rm.z0, rm.x1, rm.z1)) return -1;
    plan.rooms.push_back(rm);
    return static_cast<int>(plan.rooms.size()) - 1;
}

// Archetype B: Straddling 2xN Twin-Row Corridor Block flanking a horizontal artery [cz .. cz+arteryW-1]
void buildTwinRowBlock(UtilityMacroPlan& plan, int xRight, int cz, int arteryW,
                       UtilityCluster cluster, uint64_t steamCid, uint64_t gasCid, Rng& rng) {
    const int rw = rng.rangeInt(5, 7);
    const int rd = rng.rangeInt(5, 7);
    const int count = rng.chance(0.75f) ? 3 : 2;
    const UtilityPoiType pool[3] = {
        UtilityPoiType::BreakRoom, UtilityPoiType::MaintenanceWorkshop, UtilityPoiType::RackWarehouse
    };
    const int rot = rng.rangeInt(0, 2);

    int northIds[3] = {-1, -1, -1};
    int southIds[3] = {-1, -1, -1};

    for (int i = 0; i < count; ++i) {
        int rx1 = xRight - i * (rw + 1);
        int rx0 = rx1 - rw + 1;
        int mx = (rx0 + rx1) / 2;

        // North row room (south wall at cz - 1 opens into horizontal artery)
        {
            MacroRoom r;
            r.x0 = rx0; r.x1 = rx1;
            r.z1 = cz - 2; r.z0 = r.z1 - rd + 1;
            r.poiType = pool[(i + rot) % 3];
            r.ceilingHeight = heightForPoi(r.poiType, false);
            r.cluster = cluster;
            r.zone = UtilityZone::ClutteredBurrows;
            r.steamCircuitId = steamCid;
            r.gasCircuitId = gasCid;
            r.entrySide = 1;
            bool useDoor = (r.poiType == UtilityPoiType::BreakRoom);
            r.openings.push_back({useDoor ? mx : (mx - 1), cz - 1, mx, cz - 1, useDoor ? 2 : 3, useDoor, false, 1});
            northIds[i] = tryAddRoom(plan, r);
        }

        // South row room (north wall at cz + arteryW opens into horizontal artery)
        {
            MacroRoom r;
            r.x0 = rx0; r.x1 = rx1;
            r.z0 = cz + arteryW + 1; r.z1 = r.z0 + rd - 1;
            r.poiType = pool[(i + rot + 1) % 3];
            r.ceilingHeight = heightForPoi(r.poiType, false);
            r.cluster = cluster;
            r.zone = UtilityZone::ClutteredBurrows;
            r.steamCircuitId = steamCid;
            r.gasCircuitId = gasCid;
            r.entrySide = 0;
            bool useDoor = (r.poiType == UtilityPoiType::BreakRoom);
            r.openings.push_back({useDoor ? mx : (mx - 1), cz + arteryW, mx, cz + arteryW, useDoor ? 2 : 3, useDoor, false, 0});
            southIds[i] = tryAddRoom(plan, r);
        }
    }

    // Inter-room doorways between adjacent rooms in each row
    for (int i = 0; i < count - 1; ++i) {
        if (northIds[i] >= 0 && northIds[i + 1] >= 0) {
            auto& ra = plan.rooms[northIds[i]];
            int wx = ra.x0 - 1;
            int mz = (ra.z0 + ra.z1) / 2;
            ra.openings.push_back({wx, mz - 1, wx, mz, 3, false, false, 2});
        }
        if (southIds[i] >= 0 && southIds[i + 1] >= 0) {
            auto& ra = plan.rooms[southIds[i]];
            int wx = ra.x0 - 1;
            int mz = (ra.z0 + ra.z1) / 2;
            ra.openings.push_back({wx, mz - 1, wx, mz, 3, false, false, 2});
        }
    }
    plan.districtsCreated++;
}

// Archetype A: L-Shaped Bypass Corridor Wing lined on outer and inner sides with rectangular rooms
void buildLWing(UtilityMacroPlan& plan, int cx, int cz, int arteryW, int sx, int sz,
                int legOffsetX, int legOffsetZ, UtilityCluster cluster,
                uint64_t steamCid, uint64_t gasCid, Rng& rng) {
    constexpr int LW = 3; // 3m wide L-corridor
    const int offX = legOffsetX + rng.rangeInt(-2, 2);
    const int offZ = legOffsetZ + rng.rangeInt(-2, 2);

    // Corner origin of the L-corridor (3x3 flush bend)
    int lx0 = (sx < 0) ? (cx - offX - LW) : (cx + arteryW + offX);
    int lz0 = (sz < 0) ? (cz - offZ - LW) : (cz + arteryW + offZ);

    // Horizontal leg connecting vertical artery <-> L-corner
    MacroCorridor hLeg;
    hLeg.alongX = true;
    hLeg.width = LW;
    hLeg.height = 3;
    hLeg.kind = CorridorKind::LoopReturn;
    hLeg.zone = UtilityZone::BlackoutDark;
    hLeg.cluster = cluster;
    hLeg.isLoopReturn = true;
    hLeg.z0 = hLeg.z1 = lz0;
    if (sx < 0) {
        hLeg.x0 = lx0;
        hLeg.x1 = cx - 1;
    } else {
        hLeg.x0 = cx + arteryW;
        hLeg.x1 = lx0 + LW - 1;
    }
    plan.corridors.push_back(hLeg);

    // Vertical leg connecting horizontal artery <-> L-corner
    MacroCorridor vLeg;
    vLeg.alongX = false;
    vLeg.width = LW;
    vLeg.height = 3;
    vLeg.kind = CorridorKind::LoopReturn;
    vLeg.zone = UtilityZone::BlackoutDark;
    vLeg.cluster = cluster;
    vLeg.isLoopReturn = true;
    vLeg.x0 = vLeg.x1 = lx0;
    if (sz < 0) {
        vLeg.z0 = lz0;
        vLeg.z1 = cz - 1;
    } else {
        vLeg.z0 = cz + arteryW;
        vLeg.z1 = lz0 + LW - 1;
    }
    plan.corridors.push_back(vLeg);

    const int rw = rng.rangeInt(4, 6);
    const int rd = rng.rangeInt(4, 6);
    const int hCount = rng.chance(0.75f) ? 3 : 2;
    const int vCount = rng.chance(0.75f) ? 3 : 2;

    // 1) Outer horizontal row along outer side of hLeg
    for (int i = 0; i < hCount; ++i) {
        int rx0 = (sx < 0) ? (lx0 + i * (rw + 1)) : (lx0 + LW - 1 - rw + 1 - i * (rw + 1));
        int rx1 = rx0 + rw - 1;
        MacroRoom r;
        r.x0 = rx0; r.x1 = rx1;
        r.poiType = (i == 1 || rng.chance(0.35f)) ? UtilityPoiType::MaintenanceWorkshop : UtilityPoiType::BreakRoom;
        r.ceilingHeight = heightForPoi(r.poiType, false);
        r.cluster = cluster;
        r.zone = UtilityZone::ClutteredBurrows;
        r.steamCircuitId = steamCid;
        r.gasCircuitId = gasCid;
        int mx = (rx0 + rx1) / 2;
        if (sz < 0) {
            r.z1 = lz0 - 2; r.z0 = r.z1 - rd + 1;
            r.entrySide = 1;
            r.openings.push_back({mx, lz0 - 1, mx, lz0 - 1, 2, true, false, 1});
        } else {
            r.z0 = lz0 + LW + 1; r.z1 = r.z0 + rd - 1;
            r.entrySide = 0;
            r.openings.push_back({mx, lz0 + LW, mx, lz0 + LW, 2, true, false, 0});
        }
        tryAddRoom(plan, r);
    }

    // 2) Outer vertical row along outer side of vLeg
    for (int i = 0; i < vCount; ++i) {
        int rz0 = (sz < 0) ? (lz0 + i * (rd + 1)) : (lz0 + LW - 1 - rd + 1 - i * (rd + 1));
        int rz1 = rz0 + rd - 1;
        MacroRoom r;
        r.z0 = rz0; r.z1 = rz1;
        r.poiType = (i == 1 || rng.chance(0.35f)) ? UtilityPoiType::RackWarehouse : UtilityPoiType::BreakRoom;
        r.ceilingHeight = heightForPoi(r.poiType, false);
        r.cluster = cluster;
        r.zone = UtilityZone::ClutteredBurrows;
        r.steamCircuitId = steamCid;
        r.gasCircuitId = gasCid;
        int mz = (rz0 + rz1) / 2;
        if (sx < 0) {
            r.x1 = lx0 - 2; r.x0 = r.x1 - rw + 1;
            r.entrySide = 3;
            r.openings.push_back({lx0 - 1, mz, lx0 - 1, mz, 2, true, false, 3});
        } else {
            r.x0 = lx0 + LW + 1; r.x1 = r.x0 + rw - 1;
            r.entrySide = 2;
            r.openings.push_back({lx0 + LW, mz, lx0 + LW, mz, 2, true, false, 2});
        }
        tryAddRoom(plan, r);
    }

    // 3) Inner corner rooms (2 rooms tucked inside the L-bend, opening into hLeg & vLeg)
    {
        MacroRoom r;
        r.poiType = UtilityPoiType::RackWarehouse;
        r.ceilingHeight = 4;
        r.cluster = cluster;
        r.zone = UtilityZone::BlackoutDark;
        r.steamCircuitId = steamCid;
        r.gasCircuitId = gasCid;
        if (sx < 0) { r.x0 = lx0 + LW + 1; r.x1 = r.x0 + 5; }
        else        { r.x1 = lx0 - 2;      r.x0 = r.x1 - 5; }
        if (sz < 0) { r.z0 = lz0 + LW + 1; r.z1 = r.z0 + 5; r.entrySide = 0; }
        else        { r.z1 = lz0 - 2;      r.z0 = r.z1 - 5; r.entrySide = 1; }
        int mx = (r.x0 + r.x1) / 2;
        int wz = (sz < 0) ? (lz0 + LW) : (lz0 - 1);
        r.openings.push_back({mx - 1, wz, mx, wz, 3, false, false, r.entrySide});
        tryAddRoom(plan, r);

        MacroRoom r2;
        r2.poiType = UtilityPoiType::BreakRoom;
        r2.ceilingHeight = 3;
        r2.cluster = cluster;
        r2.zone = UtilityZone::ClutteredBurrows;
        r2.steamCircuitId = steamCid;
        r2.gasCircuitId = gasCid;
        r2.x0 = r.x0; r2.x1 = r.x1;
        if (sz < 0) { r2.z0 = r.z1 + 2; r2.z1 = r2.z0 + 5; }
        else        { r2.z1 = r.z0 - 2; r2.z0 = r2.z1 - 5; }
        int mz = (r2.z0 + r2.z1) / 2;
        int wx = (sx < 0) ? (lx0 + LW) : (lx0 - 1);
        r2.entrySide = (sx < 0) ? 2 : 3;
        r2.openings.push_back({wx, mz, wx, mz, 2, true, false, r2.entrySide});
        tryAddRoom(plan, r2);
    }

    plan.districtsCreated++;
}

// Archetype C: 3x3 Pillared Industrial Hall (+ optional 2-3 room Enfilade Annex + small alcoves)
void buildPillaredHallCluster(UtilityMacroPlan& plan, int cx, int cz, int arteryW,
                              int sx, int sz, bool withEnfilade,
                              UtilityPoiType hallType, UtilityCluster cluster,
                              uint64_t steamCid, uint64_t gasCid, Rng& rng) {
    const int hallSize = 13 + 2 * rng.rangeInt(0, 2); // 13, 15, or 17m (odd for centered 3x3 pillar)

    MacroRoom hall;
    hall.poiType = hallType;
    hall.ceilingHeight = heightForPoi(hallType, true);
    hall.cluster = cluster;
    hall.zone = (hallType == UtilityPoiType::BoilerHall) ? UtilityZone::EmergencyAmber : UtilityZone::BlackoutDark;
    hall.isLargeHall = true;
    hall.hasCenterPillar = true;
    hall.steamCircuitId = steamCid;
    hall.gasCircuitId = gasCid;

    if (sx > 0) {
        hall.x0 = cx + arteryW + 1;
        hall.x1 = hall.x0 + hallSize - 1;
    } else {
        hall.x1 = cx - 2;
        hall.x0 = hall.x1 - hallSize + 1;
    }
    if (sz < 0) {
        hall.z1 = cz - 2;
        hall.z0 = hall.z1 - hallSize + 1;
        hall.entrySide = 1; // Opens South to horizontal artery
        int mx = (hall.x0 + hall.x1) / 2;
        hall.openings.push_back({mx - 1, cz - 1, mx, cz - 1, 3, false, false, 1});
    } else {
        hall.z0 = cz + arteryW + 1;
        hall.z1 = hall.z0 + hallSize - 1;
        hall.entrySide = 0; // Opens North to horizontal artery
        int mx = (hall.x0 + hall.x1) / 2;
        hall.openings.push_back({mx - 1, cz + arteryW, mx, cz + arteryW, 3, false, false, 0});
    }
    // Second wide industrial archway into the perpendicular vertical artery!
    int hmz = (hall.z0 + hall.z1) / 2;
    if (sx > 0) {
        hall.openings.push_back({cx + arteryW, hmz - 1, cx + arteryW, hmz, 3, false, false, 2});
    } else {
        hall.openings.push_back({cx - 1, hmz - 1, cx - 1, hmz, 3, false, false, 3});
    }

    int hallIdx = tryAddRoom(plan, hall);
    if (hallIdx < 0) return;

    // Emit continuous Gas & Steam pipe runs extending from BoilerHall along the adjacent artery
    if (hallType == UtilityPoiType::BoilerHall) {
        MacroPipeRun gasRun;
        gasRun.alongX = true;
        gasRun.x0 = std::max(WORLD_MIN, hall.x0 - 24);
        gasRun.x1 = std::min(WORLD_MAX, hall.x1 + 36);
        gasRun.z0 = gasRun.z1 = (sz < 0) ? cz : (cz + arteryW - 1);
        gasRun.yPipe = 3.60f;
        gasRun.kind = PipeHazardKind::GasLeak;
        gasRun.circuitId = gasCid;
        gasRun.hasLeak = true;
        gasRun.leakX = hall.x0 + 4;
        gasRun.leakZ = gasRun.z0;
        plan.pipeRuns.push_back(gasRun);

        MacroPipeRun steamRun;
        steamRun.alongX = true;
        steamRun.x0 = std::max(WORLD_MIN, hall.x0 - 20);
        steamRun.x1 = std::min(WORLD_MAX, hall.x1 + 30);
        steamRun.z0 = steamRun.z1 = (sz < 0) ? (cz + arteryW - 1) : cz;
        steamRun.yPipe = 3.95f;
        steamRun.kind = PipeHazardKind::SteamLeak;
        steamRun.circuitId = steamCid;
        steamRun.hasLeak = true;
        steamRun.leakX = hall.x1 + 6;
        steamRun.leakZ = steamRun.z0;
        plan.pipeRuns.push_back(steamRun);
    }

    // Optional 2-3 Room Enfilade Chain extending East from the Pillared Hall + small alcoves
    if (withEnfilade && sx > 0) {
        const UtilityPoiType enfPois[3] = {
            UtilityPoiType::MaintenanceWorkshop, UtilityPoiType::TransformerRoom, UtilityPoiType::RackWarehouse
        };
        const int enfCount = rng.chance(0.75f) ? 3 : 2;
        int curX0 = hall.x1 + 2;
        const int enfDepth = rng.rangeInt(9, 11);
        const int enfZ0 = (sz < 0) ? (hall.z1 - enfDepth) : hall.z0;
        const int enfZ1 = enfZ0 + enfDepth;
        const int enfMidZ = (enfZ0 + enfZ1) / 2;

        for (int i = 0; i < enfCount; ++i) {
            int erW = rng.rangeInt(7, 9);
            MacroRoom er;
            er.x0 = curX0;
            er.x1 = curX0 + erW - 1;
            er.z0 = enfZ0;
            er.z1 = enfZ1;
            er.poiType = enfPois[i];
            er.ceilingHeight = heightForPoi(er.poiType, false);
            er.cluster = cluster;
            er.zone = (i == 1) ? UtilityZone::BlackoutDark : UtilityZone::EmergencyAmber;
            er.entrySide = 2; // Connects West to previous room/hall
            er.steamCircuitId = steamCid;
            er.gasCircuitId = gasCid;
            er.openings.push_back({curX0 - 1, enfMidZ - 1, curX0 - 1, enfMidZ, 3, false, false, 2});
            int erIdx = tryAddRoom(plan, er);

            // Small protruding alcoves on Room 0 (inner side) and Room 2 (outer side) matching blueprint!
            if (erIdx >= 0 && (i == 0 || i == 2)) {
                MacroRoom alc;
                alc.x0 = er.x0 + 2;
                alc.x1 = alc.x0 + 3; // 4x3m alcove nook
                alc.poiType = UtilityPoiType::BreakRoom;
                alc.ceilingHeight = 3;
                alc.cluster = cluster;
                alc.zone = UtilityZone::ClutteredBurrows;
                alc.steamCircuitId = steamCid;
                alc.gasCircuitId = gasCid;
                int amx = (alc.x0 + alc.x1) / 2;
                bool outerSide = (i == 2);
                bool goNorth = (sz < 0) ? outerSide : !outerSide;
                if (goNorth) {
                    alc.z1 = er.z0 - 2; alc.z0 = alc.z1 - 2;
                    alc.entrySide = 1;
                    alc.openings.push_back({amx, er.z0 - 1, amx, er.z0 - 1, 2, true, false, 1});
                } else {
                    alc.z0 = er.z1 + 2; alc.z1 = alc.z0 + 2;
                    alc.entrySide = 0;
                    alc.openings.push_back({amx, er.z1 + 1, amx, er.z1 + 1, 2, true, false, 0});
                }
                tryAddRoom(plan, alc);
            }
            curX0 = er.x1 + 2;
        }
    }

    plan.districtsCreated++;
}

// Archetype D: Compact Checkpoint / Control Suite across the horizontal artery
void buildControlSuite(UtilityMacroPlan& plan, int cx, int cz, int arteryW, bool addSouthFlank,
                       uint64_t steamCid, uint64_t gasCid, Rng& rng) {
    const int ctrlW = rng.rangeInt(6, 8);
    const int ctrlH = rng.rangeInt(6, 8);
    // East ControlRoom overlooking the horizontal artery via a 2m Glass viewing window + hinged door
    MacroRoom ctrl;
    ctrl.x1 = cx - rng.rangeInt(3, 5);
    ctrl.x0 = ctrl.x1 - ctrlW + 1;
    ctrl.z1 = cz - 2;
    ctrl.z0 = ctrl.z1 - ctrlH + 1;
    ctrl.poiType = UtilityPoiType::ControlRoom;
    ctrl.ceilingHeight = 3;
    ctrl.cluster = UtilityCluster::RecreationStaff;
    ctrl.zone = UtilityZone::EmergencyAmber;
    ctrl.entrySide = 1;
    ctrl.steamCircuitId = steamCid;
    ctrl.gasCircuitId = gasCid;
    ctrl.openings.push_back({ctrl.x1 - 1, cz - 1, ctrl.x1 - 1, cz - 1, 2, true, false, 1});
    ctrl.openings.push_back({ctrl.x0 + 2, cz - 1, ctrl.x0 + 3, cz - 1, 2, false, true, 1});
    int ctrlIdx = tryAddRoom(plan, ctrl);
    if (ctrlIdx >= 0) plan.checkpointsCreated++;

    // Two small stacked guard/storage rooms immediately West of the ControlRoom
    MacroRoom westBot;
    westBot.x1 = ctrl.x0 - 2;
    westBot.x0 = westBot.x1 - 4;
    westBot.z1 = cz - 2;
    westBot.z0 = westBot.z1 - 3;
    westBot.poiType = UtilityPoiType::BreakRoom;
    westBot.ceilingHeight = 3;
    westBot.cluster = UtilityCluster::RecreationStaff;
    westBot.zone = UtilityZone::ClutteredBurrows;
    westBot.entrySide = 1;
    westBot.openings.push_back({(westBot.x0 + westBot.x1) / 2, cz - 1, (westBot.x0 + westBot.x1) / 2, cz - 1, 2, true, false, 1});
    tryAddRoom(plan, westBot);

    MacroRoom westTop;
    westTop.x0 = westBot.x0;
    westTop.x1 = westBot.x1;
    westTop.z1 = westBot.z0 - 2;
    westTop.z0 = westTop.z1 - 3;
    westTop.poiType = UtilityPoiType::BreakRoom;
    westTop.ceilingHeight = 3;
    westTop.cluster = UtilityCluster::RecreationStaff;
    westTop.zone = UtilityZone::ClutteredBurrows;
    westTop.entrySide = 1;
    int wtmx = (westTop.x0 + westTop.x1) / 2;
    westTop.openings.push_back({wtmx, westTop.z1 + 1, wtmx, westTop.z1 + 1, 2, true, false, 1});
    tryAddRoom(plan, westTop);

    // Optional long narrow flanking service room on the South side of the West arm (BR crossroad in blueprint!)
    if (addSouthFlank) {
        MacroRoom flank;
        flank.x0 = westBot.x0;
        flank.x1 = ctrl.x1;
        flank.z0 = cz + arteryW + 1;
        flank.z1 = flank.z0 + 4;
        flank.poiType = UtilityPoiType::RackWarehouse;
        flank.ceilingHeight = 4;
        flank.cluster = UtilityCluster::StorageSewer;
        flank.zone = UtilityZone::BlackoutDark;
        flank.entrySide = 0;
        int fmx = (flank.x0 + flank.x1) / 2;
        flank.openings.push_back({fmx - 1, cz + arteryW, fmx, cz + arteryW, 3, false, false, 0});
        tryAddRoom(plan, flank);
    }
}

} // namespace

UtilityMacroPlan buildUtilityMacroPlan(uint64_t seed, const GameSettings& settings) {
    UtilityMacroPlan plan;
    plan.seed = seed;
    Rng rng(seed ^ 0xA17B93E5C21DULL);

    // Polyline artery builder: guarantees exact w x w flush corners at every turn (zero 1m pinches or gaps!)
    auto addArteryPolyline = [&](const std::vector<std::pair<int, int>>& pts, int w, int h, UtilityZone z) {
        for (size_t i = 0; i + 1 < pts.size(); ++i) {
            int xA = pts[i].first, zA = pts[i].second;
            int xB = pts[i + 1].first, zB = pts[i + 1].second;
            MacroCorridor c;
            c.width = w;
            c.height = h;
            c.kind = (w >= 5) ? CorridorKind::TechHall : CorridorKind::MainTransit;
            c.zone = z;
            if (zA == zB) {
                c.alongX = true;
                c.x0 = std::min(xA, xB);
                c.x1 = std::max(xA, xB) + w - 1;
                c.z0 = c.z1 = zA;
            } else {
                c.alongX = false;
                c.x0 = c.x1 = xA;
                c.z0 = std::min(zA, zB);
                c.z1 = std::max(zA, zB) + w - 1;
            }
            plan.corridors.push_back(c);
        }
    };

    // =========================================================================
    // 1. 2x2 BLUEPRINT CROSSROAD GRID WITH MID-ARTERY Z-JOGS (DOGLEGS)
    //    Matches the uploaded architectural schematic cleanly around Region (0,0) [0..127]!
    // =========================================================================
    constexpr int AW = 4; // 4m wide main arteries
    const int xL = -88 + rng.rangeInt(-4, 4);
    const int xR = 208 + rng.rangeInt(-4, 4);
    const int zT = -88 + rng.rangeInt(-4, 4);
    const int zB = 208 + rng.rangeInt(-4, 4);
    const int jogH = rng.rangeInt(8, 13);
    const int jogV = rng.rangeInt(8, 13);
    const int midX = 56 + rng.rangeInt(-16, 16);
    const int midZ = 56 + rng.rangeInt(-16, 16);

    // Top horizontal artery: TL (xL, zT) -> Z-jog South -> TR (xR, zT + jogH) -> East perimeter
    addArteryPolyline({
        {WORLD_MIN, zT}, {midX, zT}, {midX, zT + jogH}, {WORLD_MAX - AW, zT + jogH}
    }, AW, 4, UtilityZone::EmergencyAmber);

    // Bottom horizontal artery: BL (xL + jogV, zB) -> Z-jog South -> BR (xR + jogV, zB + jogH) -> East perimeter
    addArteryPolyline({
        {WORLD_MIN, zB}, {midX, zB}, {midX, zB + jogH}, {WORLD_MAX - AW, zB + jogH}
    }, AW, 4, UtilityZone::ClutteredBurrows);

    // Left vertical artery: North perimeter -> TL (xL, zT) -> Z-jog East -> BL (xL + jogV, zB) -> South perimeter
    addArteryPolyline({
        {xL, WORLD_MIN}, {xL, midZ}, {xL + jogV, midZ}, {xL + jogV, WORLD_MAX - AW}
    }, AW, 4, UtilityZone::BlackoutDark);

    // Right vertical artery: North perimeter -> TR (xR, zT + jogH) -> Z-jog East -> BR (xR + jogV, zB + jogH) -> South perimeter
    addArteryPolyline({
        {xR, WORLD_MIN}, {xR, midZ}, {xR + jogV, midZ}, {xR + jogV, WORLD_MAX - AW}
    }, AW, 4, UtilityZone::BlackoutDark);

    // 4 Spokes linking Region (0,0) borders [0..127] cleanly into the 4 sides of the 2x2 blueprint loop!
    addArteryPolyline({{63,   0}, {63, zT + (63 >= midX ? jogH : 0)}}, AW, 4, UtilityZone::EmergencyAmber);
    addArteryPolyline({{127, 63}, {xR + (63 >= midZ ? jogV : 0), 63}}, AW, 4, UtilityZone::ClutteredBurrows);
    addArteryPolyline({{63, 127}, {63, zB + (63 >= midX ? jogH : 0)}}, AW, 4, UtilityZone::ClutteredBurrows);
    addArteryPolyline({{0,   63}, {xL + (63 >= midZ ? jogV : 0), 63}}, AW, 4, UtilityZone::BlackoutDark);

    // Circuit IDs for the crossroad hubs
    const uint64_t steamCidTL = seed ^ 0x57EA1101ULL;
    const uint64_t gasCidTL   = seed ^ 0x6A5C1201ULL;
    const uint64_t steamCidBL = seed ^ 0x57EA1102ULL;
    const uint64_t gasCidBL   = seed ^ 0x6A5C1202ULL;
    const uint64_t steamCidTR = seed ^ 0x57EA1103ULL;
    const uint64_t gasCidTR   = seed ^ 0x6A5C1203ULL;
    const uint64_t steamCidBR = seed ^ 0x57EA1104ULL;
    const uint64_t gasCidBR   = seed ^ 0x6A5C1204ULL;

    // Procedurally assign which 2 crossroads host the BoilerHall Master Valves (always >= 2!)
    const int boilerPair = rng.rangeInt(0, 1);
    const bool tlIsBoiler = (boilerPair == 0) || rng.chance(0.5f);
    const bool blIsBoiler = (boilerPair == 0) || !tlIsBoiler;
    const UtilityPoiType tlHallType = tlIsBoiler ? UtilityPoiType::BoilerHall : UtilityPoiType::RackWarehouse;
    const UtilityPoiType blHallType = blIsBoiler ? UtilityPoiType::BoilerHall : UtilityPoiType::TransformerRoom;

    // =========================================================================
    // 2. FOUR PROCEDURAL CROSSROAD HUB CLUSTERS FOLLOWING BLUEPRINT PRINCIPLES
    // =========================================================================

    // --- CROSSROAD 1: TOP-LEFT (xL, zT) ---
    buildLWing(plan, xL, zT, AW, -1, -1, 26, 22, UtilityCluster::RecreationStaff, steamCidTL, gasCidTL, rng);
    buildTwinRowBlock(plan, xL - 4, zT, AW, UtilityCluster::StorageSewer, steamCidTL, gasCidTL, rng);
    buildPillaredHallCluster(plan, xL, zT, AW, +1, -1, true,
                             tlHallType, tlIsBoiler ? UtilityCluster::ThermalCore : UtilityCluster::StorageSewer,
                             steamCidTL, gasCidTL, rng);

    // --- CROSSROAD 2: TOP-RIGHT (xR, zT + jogH) ---
    const int zTR = zT + jogH;
    buildLWing(plan, xR, zTR, AW, +1, -1, 22, 22, UtilityCluster::RecreationStaff, steamCidTR, gasCidTR, rng);
    buildPillaredHallCluster(plan, xR, zTR, AW, -1, +1, false,
                             UtilityPoiType::RackWarehouse, UtilityCluster::StorageSewer,
                             steamCidTR, gasCidTR, rng);
    buildControlSuite(plan, xR, zTR, AW, rng.chance(0.35f), steamCidTR, gasCidTR, rng);

    // --- CROSSROAD 3: BOTTOM-LEFT (xL + jogV, zB) ---
    const int xBL = xL + jogV;
    buildLWing(plan, xBL, zB, AW, -1, +1, 26, 22, UtilityCluster::RecreationStaff, steamCidBL, gasCidBL, rng);
    buildTwinRowBlock(plan, xBL - 4, zB, AW, UtilityCluster::StorageSewer, steamCidBL, gasCidBL, rng);
    buildPillaredHallCluster(plan, xBL, zB, AW, +1, +1, true,
                             blHallType, blIsBoiler ? UtilityCluster::ThermalCore : UtilityCluster::IndustrialWorkshop,
                             steamCidBL, gasCidBL, rng);

    // --- CROSSROAD 4: BOTTOM-RIGHT (xR + jogV, zB + jogH) ---
    const int xBR = xR + jogV;
    const int zBR = zB + jogH;
    buildLWing(plan, xBR, zBR, AW, +1, +1, 22, 22, UtilityCluster::RecreationStaff, steamCidBR, gasCidBR, rng);
    buildPillaredHallCluster(plan, xBR, zBR, AW, +1, -1, false,
                             UtilityPoiType::TransformerRoom, UtilityCluster::IndustrialWorkshop,
                             steamCidBR, gasCidBR, rng);
    buildControlSuite(plan, xBR, zBR, AW, true, steamCidBR, gasCidBR, rng);

    // =========================================================================
    // 3. TEN RED GATE SPOTS DERIVED FROM PROCEDURAL CROSSROAD & JOG COORDS
    // =========================================================================
    struct RedGateSpec {
        int idx;
        int gx, gz;
        int width;
        bool alongX;
    };
    const RedGateSpec redGates[] = {
        {0, xL + 2,       zT - 42,      AW, false}, // 0: North-West outgoing
        {1, xR + 2,       zTR - 42,     AW, false}, // 1: North-East outgoing
        {2, xL - 48,      zT + 2,       AW, true},  // 2: West-Top outgoing
        {3, xR + 48,      zTR + 2,      AW, true},  // 3: East-Top outgoing
        {4, midX + 24,    zTR + 2,      AW, true},  // 4: Top-Middle Z-jog
        {5, xBL + 2,      midZ + 24,    AW, false}, // 5: Left-Middle Z-jog
        {6, xBR + 2,      midZ + 24,    AW, false}, // 6: Right-Middle Z-jog
        {7, xBL - 48,     zB + 2,       AW, true},  // 7: West-Bottom outgoing
        {8, midX + 24,    zBR + 2,      AW, true},  // 8: Bottom-Middle Z-jog
        {9, xBR + 48,     zBR + 2,      AW, true},  // 9: East-Bottom outgoing
    };

    // Collect all ThermalCore BoilerHall rooms that own a gasCircuitId Master Valve
    std::vector<int> boilerRoomIndices;
    for (size_t i = 0; i < plan.rooms.size(); ++i) {
        if (plan.rooms[i].poiType == UtilityPoiType::BoilerHall && plan.rooms[i].gasCircuitId != 0) {
            boilerRoomIndices.push_back(static_cast<int>(i));
        }
    }

    Rng gateRng(seed ^ 0x6A7E57A1ULL);
    auto worldToReg = [](int w) -> int {
        return (w >= 0) ? (w / cfg::REGION_SIZE) : -(((-w - 1) / cfg::REGION_SIZE) + 1);
    };

    for (const auto& gs : redGates) {
        CheckpointGate g;
        g.checkpointIdx = gs.idx;
        g.x = gs.gx;
        g.z = gs.gz;
        g.tunnelWidth = gs.width;
        g.alongX = gs.alongX;
        g.regX = worldToReg(gs.gx);
        g.regZ = worldToReg(gs.gz);

        float roll = gateRng.nextFloat();
        float gasP = std::clamp(settings.utilityGasGateChance, 0.0f, 1.0f);
        float stalkerP = std::clamp(settings.utilityStalkerGateChance, 0.0f, 1.0f);
        if (roll < gasP && !boilerRoomIndices.empty()) {
            g.kind = CheckpointGateKind::GasBlocked;
            int bestRoom = boilerRoomIndices[0];
            float bestD2 = 1e30f;
            for (int rIdx : boilerRoomIndices) {
                const auto& rm = plan.rooms[rIdx];
                float rx = 0.5f * (rm.x0 + rm.x1);
                float rz = 0.5f * (rm.z0 + rm.z1);
                float dx = rx - static_cast<float>(gs.gx);
                float dz = rz - static_cast<float>(gs.gz);
                float d2 = dx * dx + dz * dz;
                if (d2 < bestD2) {
                    bestD2 = d2;
                    bestRoom = rIdx;
                }
            }
            g.masterValveRoomIdx = bestRoom;
            g.gasCircuitId = plan.rooms[bestRoom].gasCircuitId;
        } else if (roll < gasP + stalkerP) {
            g.kind = CheckpointGateKind::StalkerPatrol;
        } else {
            g.kind = CheckpointGateKind::Clear;
        }
        plan.checkpointGates.push_back(g);
    }

    // Enforce BFS no-softlock invariant: clear any blocking GasBlocked gate(s) until
    // 100% of remaining GasBlocked gates' linked Master Valve BoilerHalls are reachable!
    std::vector<int> unreachable;
    for (int iter = 0; iter < static_cast<int>(plan.checkpointGates.size()); ++iter) {
        if (verifyMacroPlanMasterValveReachability(plan, &unreachable)) {
            break;
        }
        int toClear = -1;
        // Prefer clearing an inner Z-jog gas gate (4, 5, 6, 8) if one is cutting off the loop
        for (int innerIdx : {4, 5, 6, 8}) {
            if (innerIdx < static_cast<int>(plan.checkpointGates.size()) &&
                plan.checkpointGates[innerIdx].kind == CheckpointGateKind::GasBlocked) {
                toClear = innerIdx;
                break;
            }
        }
        if (toClear < 0 && !unreachable.empty()) {
            toClear = unreachable.front();
        }
        if (toClear < 0 || toClear >= static_cast<int>(plan.checkpointGates.size())) break;
        plan.checkpointGates[toClear].kind = CheckpointGateKind::Clear;
        plan.checkpointGates[toClear].gasCircuitId = 0;
        plan.checkpointGates[toClear].masterValveRoomIdx = -1;
    }

    return plan;
}

bool verifyMacroPlanMasterValveReachability(const UtilityMacroPlan& plan,
                                            std::vector<int>* outUnreachableGateIndices) {
    if (outUnreachableGateIndices) outUnreachableGateIndices->clear();

    bool anyGasGate = false;
    for (const auto& g : plan.checkpointGates) {
        if (g.kind == CheckpointGateKind::GasBlocked) {
            anyGasGate = true;
            break;
        }
    }
    if (!anyGasGate) return true;

    int minX = 0, maxX = 127, minZ = 0, maxZ = 127;
    for (const auto& c : plan.corridors) {
        int cx0 = 0, cz0 = 0, cx1 = 0, cz1 = 0;
        corridorBounds(c, cx0, cz0, cx1, cz1);
        minX = std::min(minX, cx0); maxX = std::max(maxX, cx1);
        minZ = std::min(minZ, cz0); maxZ = std::max(maxZ, cz1);
    }
    for (const auto& r : plan.rooms) {
        minX = std::min(minX, r.x0); maxX = std::max(maxX, r.x1);
        minZ = std::min(minZ, r.z0); maxZ = std::max(maxZ, r.z1);
    }
    minX = std::max(minX, WORLD_MIN);
    maxX = std::min(maxX, WORLD_MAX);
    minZ = std::max(minZ, WORLD_MIN);
    maxZ = std::min(maxZ, WORLD_MAX);

    const int W = maxX - minX + 1;
    const int H = maxZ - minZ + 1;
    if (W <= 0 || H <= 0) return false;

    std::vector<uint8_t> walkable(static_cast<size_t>(W) * static_cast<size_t>(H), 0);
    auto fillWalk = [&](int x0, int z0, int x1, int z1, uint8_t val) {
        int lx0 = std::max(minX, x0), lx1 = std::min(maxX, x1);
        int lz0 = std::max(minZ, z0), lz1 = std::min(maxZ, z1);
        for (int z = lz0; z <= lz1; ++z) {
            size_t row = static_cast<size_t>(z - minZ) * static_cast<size_t>(W);
            for (int x = lx0; x <= lx1; ++x) {
                walkable[row + static_cast<size_t>(x - minX)] = val;
            }
        }
    };

    // 1) Region (0,0) primary cross spines connecting (63,63) to all 4 spoke borders
    fillWalk(63, 0, 65, 127, 1);
    fillWalk(0, 63, 127, 65, 1);

    // 2) All MacroCorridors, MacroRooms, and walkable non-glass openings
    for (const auto& c : plan.corridors) {
        int cx0 = 0, cz0 = 0, cx1 = 0, cz1 = 0;
        corridorBounds(c, cx0, cz0, cx1, cz1);
        fillWalk(cx0, cz0, cx1, cz1, 1);
    }
    for (const auto& r : plan.rooms) {
        fillWalk(r.x0, r.z0, r.x1, r.z1, 1);
        for (const auto& op : r.openings) {
            if (!op.isGlassWindow) {
                fillWalk(op.x0, op.z0, op.x1, op.z1, 1);
            }
        }
    }

    // 3) Stamp impassable GasBlocked barriers across the full tunnel cross-section
    for (const auto& g : plan.checkpointGates) {
        if (g.kind != CheckpointGateKind::GasBlocked) continue;
        int halfW = g.tunnelWidth / 2 + 1;
        if (g.alongX) {
            fillWalk(g.x - 1, g.z - halfW, g.x + 1, g.z + halfW, 0);
        } else {
            fillWalk(g.x - halfW, g.z - 1, g.x + halfW, g.z + 1, 0);
        }
    }

    // 4) Run 4-connected BFS from Region (0,0) spawn hub (63, 63)
    const int sx = 63 - minX;
    const int sz = 63 - minZ;
    if (sx < 0 || sx >= W || sz < 0 || sz >= H) return false;
    std::vector<uint8_t> visited(walkable.size(), 0);
    std::queue<int> q;
    int startIdx = sz * W + sx;
    if (walkable[startIdx]) {
        visited[startIdx] = 1;
        q.push(startIdx);
    }
    static constexpr int DX[4] = {1, -1, 0, 0};
    static constexpr int DZ[4] = {0, 0, 1, -1};
    while (!q.empty()) {
        int cur = q.front();
        q.pop();
        int cx = cur % W;
        int cz = cur / W;
        for (int d = 0; d < 4; ++d) {
            int nx = cx + DX[d];
            int nz = cz + DZ[d];
            if (nx < 0 || nx >= W || nz < 0 || nz >= H) continue;
            int nIdx = nz * W + nx;
            if (!visited[nIdx] && walkable[nIdx]) {
                visited[nIdx] = 1;
                q.push(nIdx);
            }
        }
    }

    // 5) Check every GasBlocked gate's linked Master Valve BoilerHall room is reached
    bool allReachable = true;
    for (size_t gi = 0; gi < plan.checkpointGates.size(); ++gi) {
        const auto& g = plan.checkpointGates[gi];
        if (g.kind != CheckpointGateKind::GasBlocked) continue;
        bool reached = false;
        if (g.masterValveRoomIdx >= 0 &&
            g.masterValveRoomIdx < static_cast<int>(plan.rooms.size())) {
            const auto& rm = plan.rooms[g.masterValveRoomIdx];
            // Probe around room perimeter (away from any center pillar!)
            int rx = std::clamp(rm.x0 + 1, minX, maxX) - minX;
            int rz = std::clamp(rm.z0 + 1, minZ, maxZ) - minZ;
            if (visited[static_cast<size_t>(rz) * static_cast<size_t>(W) + static_cast<size_t>(rx)]) {
                reached = true;
            }
        }
        if (!reached) {
            allReachable = false;
            if (outUnreachableGateIndices) {
                outUnreachableGateIndices->push_back(static_cast<int>(gi));
            }
        }
    }
    return allReachable;
}

void ensureUtilityMacroCellsForRegion(UtilityMacroPlan& plan, int regX, int regZ,
                                      const GameSettings& settings) {
    // Each outer macro-cell covers 2x2 streaming regions (256x256m)
    constexpr int MACRO_SPAN = cfg::REGION_SIZE * 2; // 256m
    constexpr int AW = 4;

    auto floorDiv2 = [](int v) -> int {
        return (v >= 0) ? (v / 2) : -(((-v - 1) / 2) + 1);
    };
    const int mx = floorDiv2(regX);
    const int mz = floorDiv2(regZ);

    // Core 2x2 crossroad grid already covers regions [-2..2] x [-2..2] (macro cells [-1..0] x [-1..0] & borders)
    if (regX >= -2 && regX <= 2 && regZ >= -2 && regZ <= 2) return;
    if (plan.generatedCells.count({mx, mz}) > 0) return;
    plan.generatedCells.insert({mx, mz});

    const int ox = mx * MACRO_SPAN;
    const int oz = mz * MACRO_SPAN;
    const uint64_t cellSeed = plan.seed ^
                              (static_cast<uint64_t>(static_cast<uint32_t>(mx)) * 0x9E3779B97F4A7C15ULL) ^
                              (static_cast<uint64_t>(static_cast<uint32_t>(mz)) * 0xBF58476D1CE4E5B9ULL);
    Rng rng(cellSeed);

    // Crossroad positioned procedurally inside the 256x256m cell
    const int cx = ox + 112 + rng.rangeInt(-24, 24);
    const int cz = oz + 112 + rng.rangeInt(-24, 24);
    const int seamX = ox + 63; // Matches neighbor cell border portal along X
    const int seamZ = oz + 63; // Matches neighbor cell border portal along Z

    auto addSeg = [&](int x0, int z0, int x1, int z1, bool alongX) {
        MacroCorridor c;
        c.width = AW;
        c.height = 4;
        c.kind = CorridorKind::MainTransit;
        c.zone = rng.chance(0.5f) ? UtilityZone::BlackoutDark : UtilityZone::EmergencyAmber;
        c.alongX = alongX;
        if (alongX) {
            c.x0 = std::min(x0, x1);
            c.x1 = std::max(x0, x1);
            c.z0 = c.z1 = z0;
        } else {
            c.x0 = c.x1 = x0;
            c.z0 = std::min(z0, z1);
            c.z1 = std::max(z0, z1);
        }
        plan.corridors.push_back(c);
    };

    // Seamless cross-arteries through the cell with clean Z-jog connectors to border seams
    addSeg(ox, seamZ, cx, seamZ, true);
    addSeg(cx, std::min(seamZ, cz), cx, std::max(seamZ, cz) + AW - 1, false);
    addSeg(cx, cz, ox + MACRO_SPAN - 1, cz, true);
    addSeg(ox + MACRO_SPAN - AW, std::min(cz, seamZ), ox + MACRO_SPAN - AW, std::max(cz, seamZ) + AW - 1, false);

    addSeg(seamX, oz, seamX, cz, false);
    addSeg(std::min(seamX, cx), cz, std::max(seamX, cx) + AW - 1, cz, true);
    addSeg(cx, cz, cx, oz + MACRO_SPAN - 1, false);
    addSeg(std::min(cx, seamX), oz + MACRO_SPAN - AW, std::max(cx, seamX) + AW - 1, oz + MACRO_SPAN - AW, true);

    const uint64_t steamCid = cellSeed ^ 0x57EA1100ULL;
    const uint64_t gasCid   = cellSeed ^ 0x6A5C1200ULL;

    // Procedurally stamp the exact blueprint cluster archetypes around (cx, cz)
    const int lxSign = rng.chance(0.5f) ? 1 : -1;
    const int lzSign = rng.chance(0.5f) ? 1 : -1;
    auto safeAddOuterRoom = [&](const MacroRoom& r) -> int {
        if (r.x0 < ox + 4 || r.x1 > ox + MACRO_SPAN - 5 ||
            r.z0 < oz + 4 || r.z1 > oz + MACRO_SPAN - 5) return -1;
        for (const auto& ex : plan.rooms) {
            if (boxOverlaps(r.x0, r.z0, r.x1, r.z1, ex.x0, ex.z0, ex.x1, ex.z1, 1)) return -1;
        }
        plan.rooms.push_back(r);
        return static_cast<int>(plan.rooms.size()) - 1;
    };

    // 1) 3x3 Pillared Hall (BoilerHall with local Master Valve so cell gas circuits are self-contained!)
    const int hallSize = 13 + 2 * rng.rangeInt(0, 2);
    MacroRoom hall;
    hall.poiType = UtilityPoiType::BoilerHall;
    hall.ceilingHeight = 6;
    hall.cluster = UtilityCluster::ThermalCore;
    hall.zone = UtilityZone::EmergencyAmber;
    hall.isLargeHall = true;
    hall.hasCenterPillar = true;
    hall.steamCircuitId = steamCid;
    hall.gasCircuitId = gasCid;
    hall.x0 = (lxSign > 0) ? (cx + AW + 1) : (cx - hallSize - 1);
    hall.x1 = hall.x0 + hallSize - 1;
    hall.z0 = (lzSign > 0) ? (cz + AW + 1) : (cz - hallSize - 1);
    hall.z1 = hall.z0 + hallSize - 1;
    int hmx = (hall.x0 + hall.x1) / 2;
    int wz = (lzSign > 0) ? (cz + AW) : (cz - 1);
    hall.entrySide = (lzSign > 0) ? 0 : 1;
    hall.openings.push_back({hmx - 1, wz, hmx, wz, 3, false, false, hall.entrySide});
    int hallIdx = safeAddOuterRoom(hall);

    // 2) Twin-row cluster along the opposite horizontal arm
    const int rowDir = -lxSign;
    const int rw = rng.rangeInt(5, 7);
    const int rd = rng.rangeInt(5, 7);
    for (int i = 0; i < 2; ++i) {
        int rx0 = (rowDir > 0) ? (cx + AW + 8 + i * (rw + 1)) : (cx - 8 - (i + 1) * rw - i);
        int rx1 = rx0 + rw - 1;
        int rmx = (rx0 + rx1) / 2;
        MacroRoom rn;
        rn.x0 = rx0; rn.x1 = rx1;
        rn.z1 = cz - 2; rn.z0 = rn.z1 - rd + 1;
        rn.poiType = (i == 0) ? UtilityPoiType::BreakRoom : UtilityPoiType::MaintenanceWorkshop;
        rn.ceilingHeight = heightForPoi(rn.poiType, false);
        rn.cluster = UtilityCluster::StorageSewer;
        rn.zone = UtilityZone::ClutteredBurrows;
        rn.entrySide = 1;
        rn.openings.push_back({rmx, cz - 1, rmx, cz - 1, 2, true, false, 1});
        safeAddOuterRoom(rn);

        MacroRoom rs;
        rs.x0 = rx0; rs.x1 = rx1;
        rs.z0 = cz + AW + 1; rs.z1 = rs.z0 + rd - 1;
        rs.poiType = (i == 0) ? UtilityPoiType::RackWarehouse : UtilityPoiType::BreakRoom;
        rs.ceilingHeight = heightForPoi(rs.poiType, false);
        rs.cluster = UtilityCluster::StorageSewer;
        rs.zone = UtilityZone::ClutteredBurrows;
        rs.entrySide = 0;
        rs.openings.push_back({rmx, cz + AW, rmx, cz + AW, 2, true, false, 0});
        safeAddOuterRoom(rs);
    }

    // 3) Outgoing Red Gate Spots (GasBlocked / StalkerPatrol / Clear)
    auto worldToReg = [](int w) -> int {
        return (w >= 0) ? (w / cfg::REGION_SIZE) : -(((-w - 1) / cfg::REGION_SIZE) + 1);
    };
    const int gateX = ox + MACRO_SPAN - 20;
    const int gateZ = cz + 2;
    CheckpointGate g;
    g.checkpointIdx = 100 + ((mx & 0xFF) << 8) + (mz & 0xFF);
    g.x = gateX;
    g.z = gateZ;
    g.tunnelWidth = AW;
    g.alongX = true;
    g.regX = worldToReg(gateX);
    g.regZ = worldToReg(gateZ);
    float roll = rng.nextFloat();
    if (roll < settings.utilityGasGateChance && hallIdx >= 0) {
        g.kind = CheckpointGateKind::GasBlocked;
        g.gasCircuitId = gasCid;
        g.masterValveRoomIdx = hallIdx;
    } else if (roll < settings.utilityGasGateChance + settings.utilityStalkerGateChance) {
        g.kind = CheckpointGateKind::StalkerPatrol;
    } else {
        g.kind = CheckpointGateKind::Clear;
    }
    plan.checkpointGates.push_back(g);
}

} // namespace mega
