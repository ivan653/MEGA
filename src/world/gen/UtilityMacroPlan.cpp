#include "world/gen/UtilityMacroPlan.hpp"
#include "core/Rng.hpp"
#include <algorithm>
#include <cmath>
#include <queue>
#include <utility>

namespace mega {

namespace {

constexpr int MACRO_SPAN = cfg::REGION_SIZE; // 128m unified infinite crossroad cell
constexpr int AW = 4;                        // 4m wide main arteries

struct CellBounds {
    int minX = -124;
    int minZ = -124;
    int maxX =  123;
    int maxZ =  123;
};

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

bool hitsStarterRoom(const UtilityMacroPlan& plan, int x0, int z0, int x1, int z1, int margin) {
    const auto& sr = plan.starterRoom;
    return boxOverlaps(x0, z0, x1, z1, sr.x0 - 1, sr.z0 - 1, sr.x1 + 2, sr.z1 + 1, margin);
}

// Strict invariant: every MacroRoom has >= 1-voxel solid wall separation from EVERY
// other MacroRoom AND from EVERY main artery corridor (margin 0 for isLoopReturn L-corridors),
// and stays strictly inside its owning 128x128m cell bounds!
bool roomIsClear(const UtilityMacroPlan& plan, int x0, int z0, int x1, int z1, const CellBounds& b) {
    if (x0 < b.minX || x1 > b.maxX || z0 < b.minZ || z1 > b.maxZ) return false;
    if (hitsStarterRoom(plan, x0, z0, x1, z1, 1)) return false;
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

int tryAddRoom(UtilityMacroPlan& plan, const MacroRoom& rm, const CellBounds& b) {
    if (!roomIsClear(plan, rm.x0, rm.z0, rm.x1, rm.z1, b)) return -1;
    plan.rooms.push_back(rm);
    return static_cast<int>(plan.rooms.size()) - 1;
}

// Deterministic per-cell crossroad center (cx, cz) — computed identically before & during cell generation!
void computeCellCrossroad(uint64_t seed, int mx, int mz, int& outCx, int& outCz) {
    const int ox = mx * MACRO_SPAN;
    const int oz = mz * MACRO_SPAN;
    const uint64_t cellSeed = seed ^
                              (static_cast<uint64_t>(static_cast<uint32_t>(mx)) * 0x9E3779B97F4A7C15ULL) ^
                              (static_cast<uint64_t>(static_cast<uint32_t>(mz)) * 0xBF58476D1CE4E5B9ULL);
    Rng rng(cellSeed);
    outCx = ox + 60 + rng.rangeInt(-6, 6);
    outCz = oz + 60 + rng.rangeInt(-6, 6);
}

// Archetype B: Straddling 2xN Twin-Row Corridor Block flanking a horizontal artery [armZ .. armZ+AW-1]
void buildTwinRowBlock(UtilityMacroPlan& plan, int xRight, int armZ, int arteryW,
                       UtilityCluster cluster, uint64_t steamCid, uint64_t gasCid,
                       const CellBounds& b, Rng& rng) {
    const int rw = rng.rangeInt(5, 6);
    const int rd = rng.rangeInt(5, 6);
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

        // North row room
        {
            MacroRoom r;
            r.x0 = rx0; r.x1 = rx1;
            r.z1 = armZ - 2; r.z0 = r.z1 - rd + 1;
            r.poiType = pool[(i + rot) % 3];
            r.ceilingHeight = heightForPoi(r.poiType, false);
            r.cluster = cluster;
            r.zone = UtilityZone::ClutteredBurrows;
            r.steamCircuitId = steamCid;
            r.gasCircuitId = gasCid;
            r.entrySide = 1;
            bool useDoor = (r.poiType == UtilityPoiType::BreakRoom);
            r.openings.push_back({useDoor ? mx : (mx - 1), armZ - 1, mx, armZ - 1, useDoor ? 2 : 3, useDoor, false, 1});
            northIds[i] = tryAddRoom(plan, r, b);
        }

        // South row room
        {
            MacroRoom r;
            r.x0 = rx0; r.x1 = rx1;
            r.z0 = armZ + arteryW + 1; r.z1 = r.z0 + rd - 1;
            r.poiType = pool[(i + rot + 1) % 3];
            r.ceilingHeight = heightForPoi(r.poiType, false);
            r.cluster = cluster;
            r.zone = UtilityZone::ClutteredBurrows;
            r.steamCircuitId = steamCid;
            r.gasCircuitId = gasCid;
            r.entrySide = 0;
            bool useDoor = (r.poiType == UtilityPoiType::BreakRoom);
            r.openings.push_back({useDoor ? mx : (mx - 1), armZ + arteryW, mx, armZ + arteryW, useDoor ? 2 : 3, useDoor, false, 0});
            southIds[i] = tryAddRoom(plan, r, b);
        }
    }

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
void buildLWing(UtilityMacroPlan& plan, int cx, int cz, int armX, int armZ, int arteryW,
                int sx, int sz, int legOffsetX, int legOffsetZ, UtilityCluster cluster,
                uint64_t steamCid, uint64_t gasCid, const CellBounds& b, Rng& rng) {
    constexpr int LW = 3;
    const int offX = legOffsetX + rng.rangeInt(-2, 2);
    const int offZ = legOffsetZ + rng.rangeInt(-2, 2);

    // Anchor to actual vertical artery (armX) & horizontal artery (armZ) for this quadrant
    int lx0 = (sx < 0) ? (armX - offX - LW) : (armX + arteryW + offX);
    int lz0 = (sz < 0) ? (armZ - offZ - LW) : (armZ + arteryW + offZ);
    if (lx0 < b.minX + 6 || lx0 + LW > b.maxX - 6 ||
        lz0 < b.minZ + 6 || lz0 + LW > b.maxZ - 6) return;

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
    if (sx < 0) { hLeg.x0 = lx0; hLeg.x1 = armX - 1; }
    else        { hLeg.x0 = armX + arteryW; hLeg.x1 = lx0 + LW - 1; }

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
    if (sz < 0) { vLeg.z0 = lz0; vLeg.z1 = armZ - 1; }
    else        { vLeg.z0 = armZ + arteryW; vLeg.z1 = lz0 + LW - 1; }

    // Reject L-wing if either leg would clip the starter room or any existing room!
    auto legClear = [&](const MacroCorridor& leg) {
        int x0 = 0, z0 = 0, x1 = 0, z1 = 0;
        corridorBounds(leg, x0, z0, x1, z1);
        if (x0 < b.minX || x1 > b.maxX || z0 < b.minZ || z1 > b.maxZ) return false;
        if (hitsStarterRoom(plan, x0, z0, x1, z1, 1)) return false;
        for (const auto& r : plan.rooms) {
            if (boxOverlaps(x0, z0, x1, z1, r.x0, r.z0, r.x1, r.z1, 0)) return false;
        }
        return true;
    };
    if (!legClear(hLeg) || !legClear(vLeg)) return;

    plan.corridors.push_back(hLeg);
    plan.corridors.push_back(vLeg);

    const int rw = rng.rangeInt(4, 5);
    const int rd = rng.rangeInt(4, 5);
    const int hCount = rng.chance(0.75f) ? 3 : 2;
    const int vCount = rng.chance(0.75f) ? 3 : 2;

    // 1) Outer horizontal row
    for (int i = 0; i < hCount; ++i) {
        int rx0 = (sx < 0) ? (lx0 + i * (rw + 1)) : (lx0 + LW - rw - i * (rw + 1));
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
        tryAddRoom(plan, r, b);
    }

    // 2) Outer vertical row
    for (int i = 0; i < vCount; ++i) {
        int rz0 = (sz < 0) ? (lz0 + i * (rd + 1)) : (lz0 + LW - rd - i * (rd + 1));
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
        tryAddRoom(plan, r, b);
    }

    // 3) Inner corner rooms tucked inside the L-bend
    {
        MacroRoom r;
        r.poiType = UtilityPoiType::RackWarehouse;
        r.ceilingHeight = 4;
        r.cluster = cluster;
        r.zone = UtilityZone::BlackoutDark;
        r.steamCircuitId = steamCid;
        r.gasCircuitId = gasCid;
        if (sx < 0) { r.x0 = lx0 + LW + 1; r.x1 = r.x0 + 4; }
        else        { r.x1 = lx0 - 2;      r.x0 = r.x1 - 4; }
        if (sz < 0) { r.z0 = lz0 + LW + 1; r.z1 = r.z0 + 4; r.entrySide = 0; }
        else        { r.z1 = lz0 - 2;      r.z0 = r.z1 - 4; r.entrySide = 1; }
        int mx = (r.x0 + r.x1) / 2;
        int wz = (sz < 0) ? (lz0 + LW) : (lz0 - 1);
        r.openings.push_back({mx - 1, wz, mx, wz, 3, false, false, r.entrySide});
        tryAddRoom(plan, r, b);

        MacroRoom r2;
        r2.poiType = UtilityPoiType::BreakRoom;
        r2.ceilingHeight = 3;
        r2.cluster = cluster;
        r2.zone = UtilityZone::ClutteredBurrows;
        r2.steamCircuitId = steamCid;
        r2.gasCircuitId = gasCid;
        r2.x0 = r.x0; r2.x1 = r.x1;
        if (sz < 0) { r2.z0 = r.z1 + 2; r2.z1 = r2.z0 + 4; }
        else        { r2.z1 = r.z0 - 2; r2.z0 = r2.z1 - 4; }
        int mz = (r2.z0 + r2.z1) / 2;
        int wx = (sx < 0) ? (lx0 + LW) : (lx0 - 1);
        r2.entrySide = (sx < 0) ? 2 : 3;
        r2.openings.push_back({wx, mz, wx, mz, 2, true, false, r2.entrySide});
        tryAddRoom(plan, r2, b);
    }

    (void)cx; (void)cz;
    plan.districtsCreated++;
}

// Archetype C: 3x3 Pillared Industrial Hall (+ optional 2-3 room Enfilade Annex + small alcoves)
int buildPillaredHallCluster(UtilityMacroPlan& plan, int armX, int armZ, int arteryW,
                             int sx, int sz, bool withEnfilade,
                             UtilityPoiType hallType, UtilityCluster cluster,
                             uint64_t steamCid, uint64_t gasCid,
                             const CellBounds& b, Rng& rng) {
    int hallIdx = -1;
    MacroRoom hall;
    for (int szTry : {13, 11}) {
        MacroRoom cand;
        cand.poiType = hallType;
        cand.ceilingHeight = heightForPoi(hallType, true);
        cand.cluster = cluster;
        cand.zone = (hallType == UtilityPoiType::BoilerHall) ? UtilityZone::EmergencyAmber : UtilityZone::BlackoutDark;
        cand.isLargeHall = true;
        cand.hasCenterPillar = true;
        cand.steamCircuitId = steamCid;
        cand.gasCircuitId = gasCid;

        if (sx > 0) { cand.x0 = armX + arteryW + 1; cand.x1 = cand.x0 + szTry - 1; }
        else        { cand.x1 = armX - 2;           cand.x0 = cand.x1 - szTry + 1; }
        if (sz < 0) {
            cand.z1 = armZ - 2; cand.z0 = cand.z1 - szTry + 1;
            cand.entrySide = 1;
            int mx = (cand.x0 + cand.x1) / 2;
            cand.openings.push_back({mx - 1, armZ - 1, mx, armZ - 1, 3, false, false, 1});
        } else {
            cand.z0 = armZ + arteryW + 1; cand.z1 = cand.z0 + szTry - 1;
            cand.entrySide = 0;
            int mx = (cand.x0 + cand.x1) / 2;
            cand.openings.push_back({mx - 1, armZ + arteryW, mx, armZ + arteryW, 3, false, false, 0});
        }
        int hmz = (cand.z0 + cand.z1) / 2;
        if (sx > 0) cand.openings.push_back({armX + arteryW, hmz - 1, armX + arteryW, hmz, 3, false, false, 2});
        else        cand.openings.push_back({armX - 1,       hmz - 1, armX - 1,       hmz, 3, false, false, 3});

        hallIdx = tryAddRoom(plan, cand, b);
        if (hallIdx >= 0) { hall = cand; break; }
    }
    if (hallIdx < 0) return -1;

    if (hallType == UtilityPoiType::BoilerHall) {
        MacroPipeRun steamRun;
        steamRun.alongX = true;
        steamRun.x0 = std::max(b.minX, hall.x0 - 12);
        steamRun.x1 = std::min(b.maxX, hall.x1 + 14);
        steamRun.z0 = steamRun.z1 = (sz < 0) ? (armZ + arteryW - 1) : armZ;
        steamRun.wallSide = (sz < 0) ? 1 : -1;
        steamRun.yPipe = 4.56f;
        steamRun.kind = PipeHazardKind::SteamLeak;
        steamRun.circuitId = steamCid;
        steamRun.hasLeak = true;
        steamRun.leakX = std::clamp(hall.x1 + 4, b.minX + 1, b.maxX - 1);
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
        const int enfDepth = rng.rangeInt(8, 10);
        const int enfZ0 = (sz < 0) ? (hall.z1 - enfDepth) : hall.z0;
        const int enfZ1 = enfZ0 + enfDepth;
        const int enfMidZ = (enfZ0 + enfZ1) / 2;

        for (int i = 0; i < enfCount; ++i) {
            int erW = rng.rangeInt(6, 8);
            MacroRoom er;
            er.x0 = curX0; er.x1 = curX0 + erW - 1;
            er.z0 = enfZ0; er.z1 = enfZ1;
            er.poiType = enfPois[i];
            er.ceilingHeight = heightForPoi(er.poiType, false);
            er.cluster = cluster;
            er.zone = (i == 1) ? UtilityZone::BlackoutDark : UtilityZone::EmergencyAmber;
            er.entrySide = 2;
            er.steamCircuitId = steamCid;
            er.gasCircuitId = gasCid;
            er.openings.push_back({curX0 - 1, enfMidZ - 1, curX0 - 1, enfMidZ, 3, false, false, 2});
            int erIdx = tryAddRoom(plan, er, b);
            if (erIdx < 0) break;

            if (i == 0 || i == 2) {
                MacroRoom alc;
                alc.x0 = er.x0 + 1; alc.x1 = alc.x0 + 3;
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
                tryAddRoom(plan, alc, b);
            }
            curX0 = er.x1 + 2;
        }
    }

    plan.districtsCreated++;
    return hallIdx;
}

// Archetype D: Compact Checkpoint / Control Suite across the horizontal artery
void buildControlSuite(UtilityMacroPlan& plan, int armX, int armZ, int arteryW, bool addSouthFlank,
                       uint64_t steamCid, uint64_t gasCid, const CellBounds& b, Rng& rng) {
    const int ctrlW = rng.rangeInt(6, 7);
    const int ctrlH = rng.rangeInt(5, 7);
    MacroRoom ctrl;
    ctrl.x1 = armX - rng.rangeInt(3, 4);
    ctrl.x0 = ctrl.x1 - ctrlW + 1;
    ctrl.z1 = armZ - 2;
    ctrl.z0 = ctrl.z1 - ctrlH + 1;
    ctrl.poiType = UtilityPoiType::ControlRoom;
    ctrl.ceilingHeight = 3;
    ctrl.cluster = UtilityCluster::RecreationStaff;
    ctrl.zone = UtilityZone::EmergencyAmber;
    ctrl.entrySide = 1;
    ctrl.steamCircuitId = steamCid;
    ctrl.gasCircuitId = gasCid;
    ctrl.openings.push_back({ctrl.x1 - 1, armZ - 1, ctrl.x1 - 1, armZ - 1, 2, true, false, 1});
    ctrl.openings.push_back({ctrl.x0 + 2, armZ - 1, ctrl.x0 + 3, armZ - 1, 2, false, true, 1});
    int ctrlIdx = tryAddRoom(plan, ctrl, b);
    if (ctrlIdx >= 0) plan.checkpointsCreated++;

    MacroRoom westBot;
    westBot.x1 = ctrl.x0 - 2;
    westBot.x0 = westBot.x1 - 4;
    westBot.z1 = armZ - 2;
    westBot.z0 = westBot.z1 - 3;
    westBot.poiType = UtilityPoiType::BreakRoom;
    westBot.ceilingHeight = 3;
    westBot.cluster = UtilityCluster::RecreationStaff;
    westBot.zone = UtilityZone::ClutteredBurrows;
    westBot.entrySide = 1;
    westBot.openings.push_back({(westBot.x0 + westBot.x1) / 2, armZ - 1, (westBot.x0 + westBot.x1) / 2, armZ - 1, 2, true, false, 1});
    tryAddRoom(plan, westBot, b);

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
    tryAddRoom(plan, westTop, b);

    if (addSouthFlank) {
        MacroRoom flank;
        flank.x0 = westBot.x0;
        flank.x1 = ctrl.x1;
        flank.z0 = armZ + arteryW + 1;
        flank.z1 = flank.z0 + 4;
        flank.poiType = UtilityPoiType::RackWarehouse;
        flank.ceilingHeight = 4;
        flank.cluster = UtilityCluster::StorageSewer;
        flank.zone = UtilityZone::BlackoutDark;
        flank.entrySide = 0;
        int fmx = (flank.x0 + flank.x1) / 2;
        flank.openings.push_back({fmx - 1, armZ + arteryW, fmx, armZ + arteryW, 3, false, false, 0});
        tryAddRoom(plan, flank, b);
    }
}

// =========================================================================
// UNIFIED INFINITE 128x128m BLUEPRINT CELL GENERATOR
// Used identically for EVERY cell (mx, mz) in the entire infinite world —
// ZERO special "core vs outer" split! Every crossroad gets full rich clusters!
// =========================================================================
void generateMacroCell(UtilityMacroPlan& plan, int mx, int mz,
                       const GameSettings& settings, bool emitGate) {
    const int ox = mx * MACRO_SPAN;
    const int oz = mz * MACRO_SPAN;
    const CellBounds b{ox + 4, oz + 4, ox + MACRO_SPAN - 5, oz + MACRO_SPAN - 5};
    const uint64_t cellSeed = plan.seed ^
                              (static_cast<uint64_t>(static_cast<uint32_t>(mx)) * 0x9E3779B97F4A7C15ULL) ^
                              (static_cast<uint64_t>(static_cast<uint32_t>(mz)) * 0xBF58476D1CE4E5B9ULL);
    Rng rng(cellSeed);

    int cx = 0, cz = 0;
    computeCellCrossroad(plan.seed, mx, mz, cx, cz);
    (void)rng.rangeInt(-6, 6);
    (void)rng.rangeInt(-6, 6);

    const int seamX = ox + 63; // Exact shared border portal along X
    const int seamZ = oz + 63; // Exact shared border portal along Z

    int hallIdx = -1;
    const bool alreadyBuilt = (plan.generatedCells.count({mx, mz}) > 0);
    if (!alreadyBuilt) {
    plan.generatedCells.insert({mx, mz});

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

    // Seamless 4-way cross-arteries with clean 90-degree Z-jogs matching ALL 4 borders (ZERO dead ends!)
    // West arm runs on seamZ, East arm runs on cz; North arm runs on seamX, South arm runs on cx.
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

    // Pick 1 of the 4 full blueprint hub archetypes uniformly across the entire infinite grid!
    const int hubStyle = ((mx & 1) + 2 * (mz & 1)) & 3;
    // Guarantee every checkerboard cell (and 65% of remaining) has a BoilerHall so every gate has one 100-300m away!
    const bool isBoilerCell = (((mx + mz) & 1) == 0) || rng.chance(0.55f);
    const UtilityPoiType hallType = isBoilerCell
        ? UtilityPoiType::BoilerHall
        : (rng.chance(0.5f) ? UtilityPoiType::RackWarehouse : UtilityPoiType::TransformerRoom);
    const UtilityCluster hallCluster = isBoilerCell
        ? UtilityCluster::ThermalCore
        : (hallType == UtilityPoiType::RackWarehouse ? UtilityCluster::StorageSewer : UtilityCluster::IndustrialWorkshop);

    if (hubStyle == 0) {
        // TL-style: NW L-wing + West Twin-Row + NE Pillared Hall + Enfilade + Alcoves
        buildLWing(plan, cx, cz, seamX, seamZ, AW, -1, -1, 18, 18, UtilityCluster::RecreationStaff, steamCid, gasCid, b, rng);
        buildTwinRowBlock(plan, cx - 3, seamZ, AW, UtilityCluster::StorageSewer, steamCid, gasCid, b, rng);
        hallIdx = buildPillaredHallCluster(plan, seamX, cz, AW, +1, -1, true, hallType, hallCluster, steamCid, gasCid, b, rng);
    } else if (hubStyle == 1) {
        // TR-style: NE L-wing + SW Pillared Hall + NW Control Suite
        buildLWing(plan, cx, cz, seamX, cz, AW, +1, -1, 17, 17, UtilityCluster::RecreationStaff, steamCid, gasCid, b, rng);
        hallIdx = buildPillaredHallCluster(plan, cx, seamZ, AW, -1, +1, false, hallType, hallCluster, steamCid, gasCid, b, rng);
        buildControlSuite(plan, seamX, seamZ, AW, rng.chance(0.40f), steamCid, gasCid, b, rng);
    } else if (hubStyle == 2) {
        // BL-style: SW L-wing + West Twin-Row + SE Pillared Hall + Enfilade + Alcoves
        buildLWing(plan, cx, cz, cx, seamZ, AW, -1, +1, 18, 18, UtilityCluster::RecreationStaff, steamCid, gasCid, b, rng);
        buildTwinRowBlock(plan, cx - 3, seamZ, AW, UtilityCluster::StorageSewer, steamCid, gasCid, b, rng);
        hallIdx = buildPillaredHallCluster(plan, cx, cz, AW, +1, +1, true, hallType, hallCluster, steamCid, gasCid, b, rng);
    } else {
        // BR-style: SE L-wing + NE Pillared Hall + NW Control Suite with South Flank
        buildLWing(plan, cx, cz, cx, cz, AW, +1, +1, 17, 17, UtilityCluster::RecreationStaff, steamCid, gasCid, b, rng);
        hallIdx = buildPillaredHallCluster(plan, seamX, cz, AW, +1, -1, false, hallType, hallCluster, steamCid, gasCid, b, rng);
        buildControlSuite(plan, seamX, seamZ, AW, true, steamCid, gasCid, b, rng);
    }

    // Fallback: if starter room or Z-jog prevented the primary pillared hall quadrant, try the opposite quadrant!
    if (hallIdx < 0) {
        const int fallbacks[4][4] = {
            {cx, cz, +1, +1}, {seamX, cz, +1, -1}, {cx, seamZ, -1, +1}, {seamX, seamZ, -1, -1}
        };
        for (const auto& fb : fallbacks) {
            hallIdx = buildPillaredHallCluster(plan, fb[0], fb[1], AW, fb[2], fb[3], false,
                                               hallType, hallCluster, steamCid, gasCid, b, rng);
            if (hallIdx >= 0) break;
        }
    }

    } // end if (!alreadyBuilt)

    if (!emitGate) return;

    // Emit CheckpointGate on ANY of the 4 arms (idempotent by checkpointIdx even if cell geometry was pre-built!)
    const int myGateId = ((mx & 0xFF) << 8) | (mz & 0xFF);
    for (const auto& exG : plan.checkpointGates) {
        if (exG.checkpointIdx == myGateId) return;
    }
    Rng gateRng(cellSeed ^ 0x6A7E57A1ULL);
    auto worldToReg = [](int w) -> int {
        return (w >= 0) ? (w / cfg::REGION_SIZE) : -(((-w - 1) / cfg::REGION_SIZE) + 1);
    };
    const int armDir = gateRng.rangeInt(0, 3); // 0=East, 1=West, 2=South, 3=North
    int gateX = ox + MACRO_SPAN - 20;
    int gateZ = cz + 2;
    bool gateAlongX = true;
    int gatePipePerp = cz;
    if (armDir == 0) {
        gateX = ox + MACRO_SPAN - 20; gateZ = cz + 2;    gateAlongX = true;  gatePipePerp = cz;
    } else if (armDir == 1) {
        gateX = ox + 20;              gateZ = seamZ + 2; gateAlongX = true;  gatePipePerp = seamZ;
    } else if (armDir == 2) {
        gateX = cx + 2;               gateZ = oz + MACRO_SPAN - 20; gateAlongX = false; gatePipePerp = cx;
    } else {
        gateX = seamX + 2;            gateZ = oz + 20;   gateAlongX = false; gatePipePerp = seamX;
    }

    CheckpointGate g;
    g.checkpointIdx = myGateId;
    g.x = gateX;
    g.z = gateZ;
    g.tunnelWidth = AW;
    g.alongX = gateAlongX;
    g.regX = worldToReg(gateX);
    g.regZ = worldToReg(gateZ);
    float roll = gateRng.nextFloat();

    if (roll < settings.utilityGasGateChance) {
        // Target a BoilerHall 1 CELL AWAY (~140-230m!) in the OPPOSITE direction of the blocked arm!
        int tmx = mx, tmz = mz;
        if (armDir == 0)      { tmx = mx - 1; tmz = mz; }
        else if (armDir == 1) { tmx = mx + 1; tmz = mz; }
        else if (armDir == 2) { tmx = mx;     tmz = mz - 1; }
        else                  { tmx = mx;     tmz = mz + 1; }

        // If that orthogonal neighbor is odd-parity (may not have a BoilerHall), step diagonally by 1 cell (~190-240m, always <= 260m!)
        if (((tmx + tmz) & 1) != 0) {
            if (gateAlongX) tmz += (rng.chance(0.5f) ? 1 : -1);
            else            tmx += (rng.chance(0.5f) ? 1 : -1);
        }
        // If targeting a diagonal neighbor, also ensure the orthogonal bridge cell exists so the
        // guiding pipe and target BoilerHall are 100% connected by carved corridors!
        if (tmx != mx && tmz != mz) {
            int bmx = gateAlongX ? tmx : mx;
            int bmz = gateAlongX ? mz  : tmz;
            if (plan.generatedCells.count({bmx, bmz}) == 0) {
                generateMacroCell(plan, bmx, bmz, settings, /*emitGate=*/false);
            }
        }
        if (plan.generatedCells.count({tmx, tmz}) == 0) {
            generateMacroCell(plan, tmx, tmz, settings, /*emitGate=*/false);
        }

        const uint64_t tSeed = plan.seed ^
                               (static_cast<uint64_t>(static_cast<uint32_t>(tmx)) * 0x9E3779B97F4A7C15ULL) ^
                               (static_cast<uint64_t>(static_cast<uint32_t>(tmz)) * 0xBF58476D1CE4E5B9ULL);
        const uint64_t tGasCid = tSeed ^ 0x6A5C1200ULL;
        int targetHallIdx = -1;
        for (size_t ri = 0; ri < plan.rooms.size(); ++ri) {
            if (plan.rooms[ri].poiType == UtilityPoiType::BoilerHall &&
                plan.rooms[ri].gasCircuitId == tGasCid) {
                targetHallIdx = static_cast<int>(ri);
                break;
            }
        }
        if (targetHallIdx < 0) {
            float bestD = 1e9f;
            for (size_t ri = 0; ri < plan.rooms.size(); ++ri) {
                if (plan.rooms[ri].poiType != UtilityPoiType::BoilerHall ||
                    plan.rooms[ri].gasCircuitId == 0) continue;
                float rx = 0.5f * (plan.rooms[ri].x0 + plan.rooms[ri].x1);
                float rz = 0.5f * (plan.rooms[ri].z0 + plan.rooms[ri].z1);
                float d = std::hypot(rx - gateX, rz - gateZ);
                if (d >= 100.0f && d < bestD) { bestD = d; targetHallIdx = static_cast<int>(ri); }
            }
        }
        if (targetHallIdx < 0) targetHallIdx = hallIdx;

        if (targetHallIdx >= 0 && plan.rooms[targetHallIdx].gasCircuitId != 0) {
            const auto& th = plan.rooms[targetHallIdx];
            const uint64_t cid = th.gasCircuitId;
            g.kind = CheckpointGateKind::GasBlocked;
            g.gasCircuitId = cid;
            g.masterValveRoomIdx = targetHallIdx;
            plan.checkpointGates.push_back(g);

            // Emit organic ~20m multi-pipe hazard zone
            const int pMinBound = gateAlongX ? (ox + 2) : (oz + 2);
            const int pMaxBound = gateAlongX ? (ox + MACRO_SPAN - 3) : (oz + MACRO_SPAN - 3);
            const int gAlong = gateAlongX ? gateX : gateZ;
            const int pStart = std::max(pMinBound, gAlong - 10);
            const int pEnd   = std::min(pMaxBound, gAlong + 10);
            const int sideFlip = rng.chance(0.5f) ? 1 : -1;
            struct PipeLayer { float yPipe; int wallSide; bool mountCeiling; float radius; float pMin; float pMax; };
            const PipeLayer layers[4] = {
                {4.15f, -sideFlip, true,  0.16f, -55.0f, -38.0f},
                {3.15f,  sideFlip, false, 0.14f, -44.0f, -24.0f},
                {2.15f,  sideFlip, false, 0.15f, -28.0f,  -8.0f},
                {1.42f, -sideFlip, false, 0.14f,  28.0f,  42.0f},
            };
            for (const auto& ly : layers) {
                MacroPipeRun pr;
                pr.alongX = gateAlongX;
                if (gateAlongX) {
                    pr.x0 = pStart; pr.x1 = pEnd;
                    pr.z0 = pr.z1 = gatePipePerp + (ly.wallSide < 0 ? 0 : (AW - 1));
                } else {
                    pr.z0 = pStart; pr.z1 = pEnd;
                    pr.x0 = pr.x1 = gatePipePerp + (ly.wallSide < 0 ? 0 : (AW - 1));
                }
                pr.yPipe = ly.yPipe;
                pr.pipeRadius = ly.radius;
                pr.wallSide = ly.wallSide;
                pr.mountOnCeiling = ly.mountCeiling;
                pr.kind = PipeHazardKind::GasLeak;
                pr.circuitId = cid;
                for (int k = 0; k < 3; ++k) {
                    float along = static_cast<float>(pStart + 2) + k * 7.0f + (rng.nextFloat() - 0.5f) * 1.4f;
                    along = std::clamp(along, static_cast<float>(pStart) + 0.8f, static_cast<float>(pEnd) - 0.8f);
                    float pitch = (ly.pMin + rng.nextFloat() * (ly.pMax - ly.pMin)) * (3.14159265f / 180.0f);
                    float into = static_cast<float>(-ly.wallSide);
                    float aj = (rng.nextFloat() - 0.5f) * 0.5f;
                    Vec3 dir = gateAlongX
                        ? Vec3{aj, std::sin(pitch), into * std::cos(pitch)}
                        : Vec3{into * std::cos(pitch), std::sin(pitch), aj};
                    float dlen = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
                    if (dlen > 1e-4f) dir = {dir.x / dlen, dir.y / dlen, dir.z / dlen};
                    if (gateAlongX) {
                        pr.leaks.push_back({along, ly.yPipe + 0.08f, static_cast<float>(pr.z0) + (ly.wallSide < 0 ? 0.30f : 0.70f),
                                            dir, PipeHazardKind::GasLeak, 2.35f, 0.0f});
                    } else {
                        pr.leaks.push_back({static_cast<float>(pr.x0) + (ly.wallSide < 0 ? 0.30f : 0.70f), ly.yPipe + 0.08f, along,
                                            dir, PipeHazardKind::GasLeak, 2.35f, 0.0f});
                    }
                }
                plan.pipeRuns.push_back(std::move(pr));
            }

            // Route continuous guiding pipe along shared seams STRAIGHT INTO target BoilerHall (~150-260m)!
            const int thEntryX = (th.x0 + th.x1) / 2;
            const int thCenterZ = (th.z0 + th.z1) / 2;
            const int lane = std::abs(mx * 3 + mz * 7) % 2;
            const float gy = (lane == 0) ? 4.56f : 4.10f;
            auto emitGuide = [&](int x0, int z0, int x1, int z1, bool alongX, int wSide, bool ceil) {
                if (x0 == x1 && z0 == z1) return;
                MacroPipeRun gp;
                gp.alongX = alongX;
                gp.x0 = std::min(x0, x1); gp.x1 = std::max(x0, x1);
                gp.z0 = std::min(z0, z1); gp.z1 = std::max(z0, z1);
                gp.wallSide = wSide;
                gp.mountOnCeiling = ceil;
                gp.yPipe = gy;
                gp.pipeRadius = 0.16f;
                gp.kind = PipeHazardKind::GasLeak;
                gp.circuitId = cid;
                plan.pipeRuns.push_back(std::move(gp));
            };
            if (gateAlongX) {
                emitGuide(gateX, gatePipePerp, cx, gatePipePerp, true, -1, false);
                emitGuide(cx, gatePipePerp, cx, seamZ, false, 0, true);
                emitGuide(cx, seamZ, thEntryX, seamZ, true, -1, false);
                emitGuide(thEntryX, seamZ, thEntryX, thCenterZ, false, 0, true);
            } else {
                emitGuide(gatePipePerp, gateZ, gatePipePerp, cz, false, -1, false);
                emitGuide(gatePipePerp, cz, seamX, cz, true, 0, true);
                emitGuide(seamX, cz, seamX, thCenterZ, false, -1, false);
                emitGuide(seamX, thCenterZ, thEntryX, thCenterZ, true, 0, true);
            }
            return;
        }
    } else if (roll < settings.utilityGasGateChance + settings.utilityStalkerGateChance) {
        g.kind = CheckpointGateKind::StalkerPatrol;
    } else {
        g.kind = CheckpointGateKind::Clear;
    }
    plan.checkpointGates.push_back(g);
}

} // namespace

UtilityMacroPlan buildUtilityMacroPlan(uint64_t seed, const GameSettings& settings) {
    UtilityMacroPlan plan;
    plan.seed = seed;
    Rng rng(seed ^ 0xA17B93E5C21DULL);

    // Place Starter Room near one of the 4 initial crossroads in [-1..0] x [-1..0]
    // BEFORE generating cells so roomIsClear() automatically protects the Starter Room footprint!
    const int initCells[4][2] = {{-1, -1}, {0, -1}, {-1, 0}, {0, 0}};
    const int chosen = rng.rangeInt(0, 3);
    const int smx = initCells[chosen][0];
    const int smz = initCells[chosen][1];
    int scx = 0, scz = 0;
    computeCellCrossroad(seed, smx, smz, scx, scz);
    // Place on the West side of the South vertical artery (scx), 20..28m south of the crossroad
    const int srX0 = scx - 8;
    const int srZ0 = scz + AW + rng.rangeInt(20, 28);
    plan.starterRoom.x0 = srX0;
    plan.starterRoom.z0 = srZ0;
    plan.starterRoom.x1 = srX0 + 5;
    plan.starterRoom.z1 = srZ0 + 5;
    plan.starterRoom.doorWallX = srX0 + 6;
    plan.starterRoom.doorWallZ = srZ0 + 3;
    plan.starterRoom.arteryX = scx;
    plan.starterRoom.regX = smx;
    plan.starterRoom.regZ = smz;
    plan.starterRoom.spawnPos = {static_cast<float>(srX0) + 3.0f, 1.0f, static_cast<float>(srZ0) + 3.2f};

    // Pre-generate the initial 2x2 cells using the EXACT SAME unified generator as the rest of the infinite world!
    for (int mz = -1; mz <= 0; ++mz) {
        for (int mx = -1; mx <= 0; ++mx) {
            generateMacroCell(plan, mx, mz, settings, /*emitGate=*/true);
        }
    }

    // Enforce zero-softlock invariant on the initial pre-generated cells
    std::vector<int> unreachable;
    for (int iter = 0; iter < static_cast<int>(plan.checkpointGates.size()); ++iter) {
        if (verifyMacroPlanMasterValveReachability(plan, &unreachable)) break;
        if (unreachable.empty()) break;
        int idx = unreachable.front();
        if (idx >= 0 && idx < static_cast<int>(plan.checkpointGates.size())) {
            plan.checkpointGates[idx].kind = CheckpointGateKind::Clear;
            plan.checkpointGates[idx].gasCircuitId = 0;
            plan.checkpointGates[idx].masterValveRoomIdx = -1;
        }
    }

    return plan;
}

void ensureUtilityMacroCellsForRegion(UtilityMacroPlan& plan, int regX, int regZ,
                                      const GameSettings& settings) {
    generateMacroCell(plan, regX, regZ, settings, /*emitGate=*/true);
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

    int minX = plan.starterRoom.x0, maxX = plan.starterRoom.x1;
    int minZ = plan.starterRoom.z0, maxZ = plan.starterRoom.z1;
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

    const int W = maxX - minX + 1;
    const int H = maxZ - minZ + 1;
    if (W <= 0 || H <= 0 || static_cast<size_t>(W) * static_cast<size_t>(H) > 16000000u) return false;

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

    const auto& sr = plan.starterRoom;
    fillWalk(sr.x0, sr.z0, sr.x1, sr.z1, 1);
    fillWalk(sr.doorWallX, sr.doorWallZ, sr.arteryX, sr.doorWallZ, 1);

    for (const auto& c : plan.corridors) {
        int cx0 = 0, cz0 = 0, cx1 = 0, cz1 = 0;
        corridorBounds(c, cx0, cz0, cx1, cz1);
        fillWalk(cx0, cz0, cx1, cz1, 1);
    }
    for (const auto& r : plan.rooms) {
        fillWalk(r.x0, r.z0, r.x1, r.z1, 1);
        for (const auto& op : r.openings) {
            if (!op.isGlassWindow) fillWalk(op.x0, op.z0, op.x1, op.z1, 1);
        }
    }

    for (const auto& g : plan.checkpointGates) {
        if (g.kind != CheckpointGateKind::GasBlocked) continue;
        int halfW = g.tunnelWidth / 2 + 1;
        if (g.alongX) fillWalk(g.x - 1, g.z - halfW, g.x + 1, g.z + halfW, 0);
        else          fillWalk(g.x - halfW, g.z - 1, g.x + halfW, g.z + 1, 0);
    }

    const int sx = (sr.x0 + sr.x1) / 2 - minX;
    const int sz = (sr.z0 + sr.z1) / 2 - minZ;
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

    bool allReachable = true;
    for (size_t gi = 0; gi < plan.checkpointGates.size(); ++gi) {
        const auto& g = plan.checkpointGates[gi];
        if (g.kind != CheckpointGateKind::GasBlocked) continue;
        bool reached = false;
        if (g.masterValveRoomIdx >= 0 &&
            g.masterValveRoomIdx < static_cast<int>(plan.rooms.size())) {
            const auto& rm = plan.rooms[g.masterValveRoomIdx];
            int rx = std::clamp(rm.x0 + 1, minX, maxX) - minX;
            int rz = std::clamp(rm.z0 + 1, minZ, maxZ) - minZ;
            if (visited[static_cast<size_t>(rz) * static_cast<size_t>(W) + static_cast<size_t>(rx)]) {
                reached = true;
            }
        }
        if (!reached) {
            allReachable = false;
            if (outUnreachableGateIndices) outUnreachableGateIndices->push_back(static_cast<int>(gi));
        }
    }
    return allReachable;
}

} // namespace mega
