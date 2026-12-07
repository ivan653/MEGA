#include "world/gen/DowntownInternal.hpp"
#include <algorithm>
#include <cmath>
#include <vector>

namespace mega::downtown {

namespace {

inline bool inRegX(int x, int rx0, int rx1) { return x >= rx0 && x < rx1; }
inline bool inRegZ(int z, int rz0, int rz1) { return z >= rz0 && z < rz1; }
inline bool inReg(int x, int z, int rx0, int rx1, int rz0, int rz1) {
    return x >= rx0 && x < rx1 && z >= rz0 && z < rz1;
}

inline void setBlockClipped(WorldGrid& w, int x, int y, int z, BlockType type,
                            int rx0, int rx1, int rz0, int rz1, bool halfSlab = false) {
    if (!inReg(x, z, rx0, rx1, rz0, rz1)) return;
    w.setBlock(x, y, z, type, halfSlab);
}

inline void fillBoxClipped(WorldGrid& w, int x0, int y0, int z0, int x1, int y1, int z1,
                           BlockType type, int rx0, int rx1, int rz0, int rz1, bool halfSlab = false) {
    int cx0 = std::max(std::min(x0, x1), rx0);
    int cx1 = std::min(std::max(x0, x1), rx1 - 1);
    int cz0 = std::max(std::min(z0, z1), rz0);
    int cz1 = std::min(std::max(z0, z1), rz1 - 1);
    if (cx0 > cx1 || cz0 > cz1) return;
    int cy0 = std::min(y0, y1);
    int cy1 = std::max(y0, y1);
    for (int y = cy0; y <= cy1; ++y) {
        for (int z = cz0; z <= cz1; ++z) {
            for (int x = cx0; x <= cx1; ++x) {
                w.setBlock(x, y, z, type, halfSlab);
            }
        }
    }
}

// Builds a walkable stairwell + adjacent 2x2 elevator shaft with ladder + 3 apartment doors per floor
// (or a straight central corridor with side apartments when building depth >= DEEP_BUILDING_THRESHOLD)
// + top stairwell exit bulkhead room opening onto the playable roof.
void buildStairwellModule(MegaResult& state, const DowntownBlock& blk,
                          int entryX, int entryZ, int inDirX, int inDirZ,
                          int rx0, int rx1, int rz0, int rz1,
                          int regX, int regZ) {
    // Only instantiate the stairwell if its center falls inside this region (avoids duplicate doors/ladders)
    int centerX = entryX + inDirX * 4;
    int centerZ = entryZ + inDirZ * 4;
    if (!inReg(centerX, centerZ, rx0, rx1, rz0, rz1)) return;

    WorldGrid& w = state.world;
    const bool deepBuilding = (blk.depth >= DEEP_BUILDING_THRESHOLD);
    const int numFloors = blk.height / FLOOR_HEIGHT;

    // Local basis: forward = (inDirX, inDirZ) into building, right = (-inDirZ, inDirX)
    const int fX = inDirX, fZ = inDirZ;
    const int rX = -inDirZ, rZ = inDirX;

    auto toWorld = [&](int fwd, int right, int& wx, int& wz) {
        wx = entryX + fX * fwd + rX * right;
        wz = entryZ + fZ * fwd + rZ * right;
    };

    auto setLocal = [&](int fwd, int y, int right, BlockType bt, bool halfSlab = false) {
        int wx, wz;
        toWorld(fwd, right, wx, wz);
        w.setBlock(wx, y, wz, bt, halfSlab);
    };

    // Shaft interior footprint: fwd in [1..7], right in [-3..3] (7m x 7m)
    // Outer shell walls at fwd=0, fwd=8, right=-4, right=+4
    for (int f = 0; f < numFloors; ++f) {
        int floorY = 1 + f * FLOOR_HEIGHT;

        // Clear interior & build shaft shell walls
        for (int dy = 0; dy < FLOOR_HEIGHT; ++dy) {
            int y = floorY + dy;
            for (int fwd = 0; fwd <= 8; ++fwd) {
                for (int rt = -4; rt <= 4; ++rt) {
                    bool isShell = (fwd == 0 || fwd == 8 || rt == -4 || rt == 4);
                    if (isShell) {
                        setLocal(fwd, y, rt, BlockType::Concrete);
                    } else {
                        setLocal(fwd, y, rt, BlockType::Air);
                    }
                }
            }
        }

        // Floor landing slab (y = floorY - 1), leaving stair cutout (rt in [1..2], fwd in [2..6])
        // and elevator shaft cutout (rt in [-3..-2], fwd in [5..6])
        if (f > 0) {
            for (int fwd = 1; fwd <= 7; ++fwd) {
                for (int rt = -3; rt <= 3; ++rt) {
                    bool stairHole = (rt >= 1 && rt <= 2 && fwd >= 2 && fwd <= 6);
                    bool elevHole = (rt >= -3 && rt <= -2 && fwd >= 5 && fwd <= 6);
                    if (!stairHole && !elevHole) {
                        setLocal(fwd, floorY - 1, rt, BlockType::Concrete);
                    }
                }
            }
        }

        // Walkable switchback stairs climbing 4m (0.5m increments via halfSlab -> STEP_HEIGHT = 0.52m)
        // Lower flight along rt = 1 (fwd = 2..5 -> +0.5, +1.0, +1.5, +2.0)
        setLocal(2, floorY + 0, 1, BlockType::Concrete, true);
        setLocal(3, floorY + 0, 1, BlockType::Concrete, false);
        setLocal(4, floorY + 1, 1, BlockType::Concrete, true);
        setLocal(5, floorY + 1, 1, BlockType::Concrete, false);
        // Mid landing at fwd = 6, rt = 1..2 at height +2.0
        setLocal(6, floorY + 1, 1, BlockType::Concrete, false);
        setLocal(6, floorY + 1, 2, BlockType::Concrete, false);
        // Upper flight along rt = 2 (fwd = 5..2 -> +2.5, +3.0, +3.5, +4.0)
        setLocal(5, floorY + 2, 2, BlockType::Concrete, true);
        setLocal(4, floorY + 2, 2, BlockType::Concrete, false);
        setLocal(3, floorY + 3, 2, BlockType::Concrete, true);
        setLocal(2, floorY + 3, 2, BlockType::Concrete, false);

        // Elevator shaft partition wall around rt in [-3..-2], fwd in [5..6] with access doorway at fwd=4, rt=-2
        for (int dy = 0; dy < FLOOR_HEIGHT; ++dy) {
            int y = floorY + dy;
            setLocal(4, y, -3, BlockType::DarkSteel);
            setLocal(5, y, -1, BlockType::DarkSteel);
            setLocal(6, y, -1, BlockType::DarkSteel);
            if (dy >= 3) {
                setLocal(4, y, -2, BlockType::DarkSteel);
            }
        }

        // Ground-floor entrance doorway from street/courtyard (fwd = 0, rt in [-1..0], dy in [0..2])
        if (f == 0) {
            for (int dy = 0; dy < 3; ++dy) {
                setLocal(0, floorY + dy, -1, BlockType::Air);
                setLocal(0, floorY + dy, 0, BlockType::Air);
            }
        }

        // Apartment doors on every floor (3 doors: left rt=-4, center fwd=8, right rt=+4)
        // Left apartment doorway + empty placeholder box
        for (int dy = 0; dy < 2; ++dy) {
            setLocal(2, floorY + dy, -4, BlockType::Air);
            setLocal(2, floorY + dy, 4, BlockType::Air);
        }
        if (deepBuilding) {
            // Deep building (>= 40m): replace middle apartment door with straight central corridor
            // with apartment doorways along both sides (empty interior placeholders)
            const int corrLen = std::min(blk.depth - 12, 20);
            for (int cf = 8; cf <= 8 + corrLen; ++cf) {
                for (int rt = -2; rt <= 2; ++rt) {
                    bool isWall = (rt == -2 || rt == 2 || cf == 8 + corrLen);
                    setLocal(cf, floorY - 1, rt, BlockType::Concrete);
                    setLocal(cf, floorY + 3, rt, BlockType::Concrete);
                    for (int dy = 0; dy < 3; ++dy) {
                        if (isWall) {
                            setLocal(cf, floorY + dy, rt, BlockType::Concrete);
                        } else {
                            setLocal(cf, floorY + dy, rt, BlockType::Air);
                        }
                    }
                }
                // Side apartment doorways every 6m along the straight corridor
                if (cf > 9 && cf < 8 + corrLen - 2 && ((cf - 8) % 6 == 3)) {
                    for (int dy = 0; dy < 2; ++dy) {
                        setLocal(cf, floorY + dy, -2, BlockType::Air);
                        setLocal(cf, floorY + dy, 2, BlockType::Air);
                    }
                }
            }
        } else {
            // Standard depth: 3rd (middle) apartment door at fwd = 8, rt = 0
            for (int dy = 0; dy < 2; ++dy) {
                setLocal(8, floorY + dy, 0, BlockType::Air);
            }
        }

        // Place hinged RoomDoorPlacement on ground & lower floors (keep entity count lean on 25-floor towers)
        if (f < 4) {
            auto addAptDoor = [&](int fwd, int rt, float yaw) {
                int wx, wz;
                toWorld(fwd, rt, wx, wz);
                RoomDoorPlacement rd;
                rd.hingePos = {static_cast<float>(wx), static_cast<float>(floorY), static_cast<float>(wz)};
                rd.closedYaw = yaw;
                rd.openSign = 1.0f;
                rd.width = 1.0f;
                rd.height = 2.0f;
                rd.locked = false;
                rd.regX = regX;
                rd.regZ = regZ;
                state.roomDoors.push_back(rd);
            };
            float yawSide = (fX != 0) ? 0.0f : 1.570796f;
            float yawFwd = (fX != 0) ? 1.570796f : 0.0f;
            addAptDoor(2, -4, yawSide);
            addAptDoor(2, 4, yawSide);
            if (!deepBuilding) {
                addAptDoor(8, 0, yawFwd);
            }
        }
    }

    // Elevator shaft continuous ladder from ground floor (y = 1) to roof (y = blk.height + 1)
    {
        int lx, lz;
        toWorld(6, -3, lx, lz);
        float topY = static_cast<float>(blk.height + 1);
        LadderPlacement lad;
        lad.climbBox = {
            {static_cast<float>(lx) + 0.1f, 1.0f, static_cast<float>(lz) + 0.1f},
            {static_cast<float>(lx) + 0.9f, topY, static_cast<float>(lz) + 0.9f}
        };
        lad.wallNormal = {static_cast<float>(-fX), 0.0f, static_cast<float>(-fZ)};
        lad.bottomY = 1.0f;
        lad.topY = topY;
        lad.regX = regX;
        lad.regZ = regZ;
        state.ladders.push_back(lad);

        // Visual ladder rails inside elevator shaft
        float px = static_cast<float>(lx) + 0.5f;
        float pz = static_cast<float>(lz) + 0.5f;
        w.addProp({{px - 0.28f, 1.0f, pz - 0.06f}, {px - 0.22f, topY, pz + 0.06f}},
                  BlockType::DarkSteel, false, false, false, regX, regZ);
        w.addProp({{px + 0.22f, 1.0f, pz - 0.06f}, {px + 0.28f, topY, pz + 0.06f}},
                  BlockType::DarkSteel, false, false, false, regX, regZ);
    }

    // Top stairwell room (кімната кінця сходової клітки) on roof: y = blk.height + 1 .. blk.height + 4
    const int roofFloorY = blk.height + 1;
    for (int dy = 0; dy < FLOOR_HEIGHT; ++dy) {
        int y = roofFloorY + dy;
        for (int fwd = 0; fwd <= 8; ++fwd) {
            for (int rt = -4; rt <= 4; ++rt) {
                bool isWall = (fwd == 0 || fwd == 8 || rt == -4 || rt == 4);
                bool isRoofDoor = (fwd == 0 && rt >= -1 && rt <= 0 && dy < 3);
                if (isRoofDoor) {
                    setLocal(fwd, y, rt, BlockType::Air);
                } else if (isWall) {
                    setLocal(fwd, y, rt, BlockType::Concrete);
                } else {
                    setLocal(fwd, y, rt, BlockType::Air);
                }
            }
        }
    }
    // Bulkhead roof cap at y = roofFloorY + FLOOR_HEIGHT
    for (int fwd = 0; fwd <= 8; ++fwd) {
        for (int rt = -4; rt <= 4; ++rt) {
            setLocal(fwd, roofFloorY + FLOOR_HEIGHT, rt, BlockType::Concrete);
        }
    }
    // Clear stair exit opening in roof slab (y = blk.height)
    for (int fwd = 2; fwd <= 6; ++fwd) {
        setLocal(fwd, blk.height, 1, BlockType::Air);
        setLocal(fwd, blk.height, 2, BlockType::Air);
    }
    for (int fwd = 5; fwd <= 6; ++fwd) {
        setLocal(fwd, blk.height, -3, BlockType::Air);
        setLocal(fwd, blk.height, -2, BlockType::Air);
    }
}

// Carves a 6m wide x 5m high road arch through the full building depth into the inner courtyard
void buildRoadArch(WorldGrid& w, int entryX, int entryZ, int inDirX, int inDirZ, int depth,
                   int rx0, int rx1, int rz0, int rz1) {
    const int fX = inDirX, fZ = inDirZ;
    const int rX = -inDirZ, rZ = inDirX;

    auto setLocal = [&](int fwd, int y, int right, BlockType bt) {
        int wx = entryX + fX * fwd + rX * right;
        int wz = entryZ + fZ * fwd + rZ * right;
        setBlockClipped(w, wx, y, wz, bt, rx0, rx1, rz0, rz1);
    };

    // Width = 6m (rt in [-3..2]), Height = 5m (y in [1..5])
    for (int fwd = 0; fwd < depth; ++fwd) {
        for (int rt = -4; rt <= 3; ++rt) {
            bool isSideWall = (rt == -4 || rt == 3);
            setLocal(fwd, 0, rt, isSideWall ? BlockType::Concrete : BlockType::DarkSteel);
            setLocal(fwd, ARCH_HEIGHT + 1, rt, BlockType::Concrete);
            for (int y = 1; y <= ARCH_HEIGHT; ++y) {
                setLocal(fwd, y, rt, isSideWall ? BlockType::Concrete : BlockType::Air);
            }
        }
    }
}

// Builds a single skybridge crossing a 50m street between two facing buildings.
// Corridor: 8m wide, 4m high, continuous translucent glass windows from 1.5m to 3.5m above floor.
void buildStreetSkybridge(MegaResult& state, bool alongX,
                          int spanStart, int spanEnd, int centerCross, int floorY,
                          int rx0, int rx1, int rz0, int rz1,
                          int regX, int regZ) {
    WorldGrid& w = state.world;
    // Interior walkable width = 8m: cross in [centerCross - 4 .. centerCross + 3]
    // Side walls at centerCross - 5 and centerCross + 4
    const int cMin = centerCross - (SKYBRIDGE_WIDTH / 2);     // -4
    const int cMax = centerCross + (SKYBRIDGE_WIDTH / 2) - 1; // +3
    const int wallLo = cMin - 1;                              // -5
    const int wallHi = cMax + 1;                              // +4

    // Check overlap with region
    if (alongX) {
        if (spanEnd < rx0 || spanStart >= rx1 || wallHi < rz0 || wallLo >= rz1) return;
    } else {
        if (spanEnd < rz0 || spanStart >= rz1 || wallHi < rx0 || wallLo >= rx1) return;
    }

    auto setBridge = [&](int along, int y, int cross, BlockType bt, bool halfSlab = false) {
        int wx = alongX ? along : cross;
        int wz = alongX ? cross : along;
        setBlockClipped(w, wx, y, wz, bt, rx0, rx1, rz0, rz1, halfSlab);
    };

    // Carve openings into both facing building facades (spanStart - 1 and spanEnd)
    for (int along = spanStart - 1; along <= spanEnd; ++along) {
        bool isFacadeEnd = (along == spanStart - 1 || along == spanEnd);
        for (int c = cMin; c <= cMax; ++c) {
            setBridge(along, floorY - 1, c, BlockType::TechPanel);
            for (int dy = 0; dy < SKYBRIDGE_HEIGHT; ++dy) {
                setBridge(along, floorY + dy, c, BlockType::Air);
            }
            setBridge(along, floorY + SKYBRIDGE_HEIGHT, c, BlockType::Concrete);
        }
        if (!isFacadeEnd) {
            // Side walls: 0..1m solid concrete + 1..1.5m concrete halfSlab sill
            for (int wallC : {wallLo, wallHi}) {
                setBridge(along, floorY - 1, wallC, BlockType::Concrete);
                setBridge(along, floorY, wallC, BlockType::Concrete);
                setBridge(along, floorY + 1, wallC, BlockType::Concrete, true); // 1.0..1.5m sill
                setBridge(along, floorY + 2, wallC, BlockType::Air);
                setBridge(along, floorY + 3, wallC, BlockType::Air);
                setBridge(along, floorY + SKYBRIDGE_HEIGHT, wallC, BlockType::Concrete);
            }
        }
    }

    // Continuous translucent glass windows (1.5m to 3.5m above floor -> exact 2.0m height)
    // plus upper concrete header beam (3.5m to 4.0m), clipped to region bounds
    int clipA0 = std::max(spanStart, alongX ? rx0 : rz0);
    int clipA1 = std::min(spanEnd, alongX ? rx1 : rz1);
    if (clipA0 < clipA1) {
        float winY0 = static_cast<float>(floorY) + SKYBRIDGE_WIN_BOTTOM;
        float winY1 = winY0 + SKYBRIDGE_WIN_HEIGHT;
        float headY1 = static_cast<float>(floorY + SKYBRIDGE_HEIGHT);

        for (int wallC : {wallLo, wallHi}) {
            if (alongX && !inRegZ(wallC, rz0, rz1)) continue;
            if (!alongX && !inRegX(wallC, rx0, rx1)) continue;

            float c0 = static_cast<float>(wallC) + 0.35f;
            float c1 = static_cast<float>(wallC) + 0.65f;
            float wc0 = static_cast<float>(wallC);
            float wc1 = static_cast<float>(wallC + 1);
            float a0 = static_cast<float>(clipA0);
            float a1 = static_cast<float>(clipA1);

            if (alongX) {
                w.addProp({{a0, winY0, c0}, {a1, winY1, c1}},
                          BlockType::Glass, true, false, false, regX, regZ);
                w.addProp({{a0, winY1, wc0}, {a1, headY1, wc1}},
                          BlockType::Concrete, true, false, false, regX, regZ);
            } else {
                w.addProp({{c0, winY0, a0}, {c1, winY1, a1}},
                          BlockType::Glass, true, false, false, regX, regZ);
                w.addProp({{wc0, winY1, a0}, {wc1, headY1, a1}},
                          BlockType::Concrete, true, false, false, regX, regZ);
            }
        }

        // Subtle interior ceiling lighting inside skybridge every 16m
        for (int a = clipA0 + 4; a < clipA1; a += 16) {
            float wx = alongX ? static_cast<float>(a) + 0.5f : static_cast<float>(centerCross);
            float wz = alongX ? static_cast<float>(centerCross) : static_cast<float>(a) + 0.5f;
            w.addProp({{wx - 0.5f, static_cast<float>(floorY + SKYBRIDGE_HEIGHT) - 0.14f, wz - 0.5f},
                       {wx + 0.5f, static_cast<float>(floorY + SKYBRIDGE_HEIGHT), wz + 0.5f}},
                      BlockType::ReactorGlow, false, true, false, regX, regZ);
        }
    }

    // Count once when bridge midpoint lies in this region
    int midA = (spanStart + spanEnd) / 2;
    int midX = alongX ? midA : centerCross;
    int midZ = alongX ? centerCross : midA;
    if (inReg(midX, midZ, rx0, rx1, rz0, rz1)) {
        state.downtownSkybridgesCreated++;
    }
}

void buildFacadeWall(MegaResult& state, const DowntownBlock& blk,
                     bool alongX, int fixedCoord, int startC, int endC, int inwardDir,
                     int rx0, int rx1, int rz0, int rz1,
                     int regX, int regZ, const GameSettings& settings) {
    WorldGrid& w = state.world;
    if (alongX && !inRegZ(fixedCoord, rz0, rz1)) return;
    if (!alongX && !inRegX(fixedCoord, rx0, rx1)) return;

    int c0 = std::max(startC, alongX ? rx0 : rz0);
    int c1 = std::min(endC, alongX ? rx1 : rz1);
    if (c0 >= c1) return;

    const int numFloors = blk.height / FLOOR_HEIGHT;
    for (int c = c0; c < c1; ++c) {
        int wx = alongX ? c : fixedCoord;
        int wz = alongX ? fixedCoord : c;
        int localC = c - startC;
        bool isWindowCol = (localC >= 2 && localC < (endC - startC) - 2) && ((localC % 4) == 1 || (localC % 4) == 2);
        int windowGroup = localC / 4;

        for (int f = 0; f < numFloors; ++f) {
            int yBase = 1 + f * FLOOR_HEIGHT;
            bool isLit = false;
            if (f >= 1 && isWindowCol && (localC % 4) == 1) {
                uint64_t wh = mixHash(state.seed, blk.bx * 31 + blk.bz, fixedCoord * 13 + windowGroup, f * 97 + (alongX ? 1 : 2));
                double roll = static_cast<double>(wh % 10000ULL) / 10000.0;
                isLit = (roll < static_cast<double>(settings.windowLightChance));
                state.downtownTotalWindowsCreated++;
                if (isLit) {
                    state.downtownLitWindowsCreated++;
                    // Place glowing blue-white backing panel just behind the 2x2 glass window
                    float px0 = alongX ? static_cast<float>(wx) + 0.05f : static_cast<float>(wx + inwardDir) + 0.25f;
                    float px1 = alongX ? static_cast<float>(wx) + 1.95f : static_cast<float>(wx + inwardDir) + 0.75f;
                    float pz0 = alongX ? static_cast<float>(wz + inwardDir) + 0.25f : static_cast<float>(wz) + 0.05f;
                    float pz1 = alongX ? static_cast<float>(wz + inwardDir) + 0.75f : static_cast<float>(wz) + 1.95f;
                    w.addProp({{px0, static_cast<float>(yBase + 1) + 0.05f, pz0},
                               {px1, static_cast<float>(yBase + 3) - 0.05f, pz1}},
                              BlockType::ReactorGlow, false, true, false, regX, regZ);
                }
            }

            for (int dy = 0; dy < FLOOR_HEIGHT; ++dy) {
                int y = yBase + dy;
                bool isWindow = (f >= 1) && isWindowCol && (dy == 1 || dy == 2);
                w.setBlock(wx, y, wz, isWindow ? BlockType::Glass : BlockType::Concrete);
            }
        }
        // Roof parapet wall (1m tall above roof slab)
        w.setBlock(wx, blk.height, wz, BlockType::Concrete);
        w.setBlock(wx, blk.height + 1, wz, BlockType::Concrete);
    }
}

} // namespace

void generateDowntownRegion(MegaResult& state, int regX, int regZ, const GameSettings& settings) {
    WorldGrid& w = state.world;
    const int rx0 = regX * cfg::REGION_SIZE;
    const int rx1 = rx0 + cfg::REGION_SIZE;
    const int rz0 = regZ * cfg::REGION_SIZE;
    const int rz1 = rz0 + cfg::REGION_SIZE;

    // Query deterministic macro-grid bands overlapping this region (with 1-band margin for skybridges)
    auto xBands = queryAxisBands(state.seed, 0, rx0 - STREET_TOTAL_WIDTH, rx1 + STREET_TOTAL_WIDTH);
    auto zBands = queryAxisBands(state.seed, 1, rz0 - STREET_TOTAL_WIDTH, rz1 + STREET_TOTAL_WIDTH);

    auto classifyAxis = [](const std::vector<AxisBand>& bands, int coord) -> int {
        // 0 = road, 1 = sidewalk, 2 = block
        for (const auto& b : bands) {
            if (coord >= b.roadStart && coord < b.roadEnd) return 0;
            if (coord >= b.streetStart && coord < b.streetEnd) return 1;
            if (coord >= b.blockStart && coord < b.blockEnd) return 2;
        }
        return 2;
    };

    // 1. Flat concrete ceiling at Y = 150m & Ground plane at Y = 0
    for (int z = rz0; z < rz1; ++z) {
        int cz = classifyAxis(zBands, z);
        for (int x = rx0; x < rx1; ++x) {
            w.setBlock(x, CEILING_Y, z, BlockType::Concrete);
            int cx = classifyAxis(xBands, x);
            BlockType ground = BlockType::Concrete;
            if (cx == 0 || cz == 0) {
                ground = BlockType::DarkSteel; // 30m roadway
            } else if (cx == 1 || cz == 1) {
                ground = BlockType::TechPanel; // 10m sidewalk
            }
            w.setBlock(x, 0, z, ground);
        }
    }

    const int lampStep = std::max(8, static_cast<int>(std::round(settings.streetLampSpacing)));

    // 2. Z-running streets (fixed X band, varying Z)
    for (const auto& bx : xBands) {
        if (bx.streetEnd <= rx0 || bx.streetStart >= rx1) continue;

        // 10m Streetlamps every 30m along both sidewalks
        int zStart = rz0 - WorldGrid::floorMod(rz0, lampStep);
        for (int z = zStart; z < rz1; z += lampStep) {
            if (z < rz0) continue;
            if (classifyAxis(zBands, z) != 2) continue; // Skip intersections
            float fz = static_cast<float>(z) + 0.5f;

            float lxL = static_cast<float>(bx.roadStart) - 1.2f;
            if (inRegX(static_cast<int>(lxL), rx0, rx1)) {
                placeDowntownLamp(state, lxL, fz, static_cast<float>(STREET_LAMP_HEIGHT),
                                  1.0f, 0.0f, false, mixHash(state.seed, bx.index, z, 301),
                                  regX, regZ, settings);
            }
            float lxR = static_cast<float>(bx.roadEnd) + 1.2f;
            if (inRegX(static_cast<int>(lxR), rx0, rx1)) {
                placeDowntownLamp(state, lxR, fz, static_cast<float>(STREET_LAMP_HEIGHT),
                                  -1.0f, 0.0f, false, mixHash(state.seed, bx.index, z, 302),
                                  regX, regZ, settings);
            }
        }

        // Sidewalk props (hexagonal kiosks, bulletin boards, trash cans, benches)
        int pStart = rz0 - WorldGrid::floorMod(rz0, 20);
        for (int z = pStart; z < rz1; z += 20) {
            if (z < rz0 || classifyAxis(zBands, z) != 2) continue;
            float fz = static_cast<float>(z) + 0.5f;
            for (int side = 0; side < 2; ++side) {
                float sx = (side == 0) ? (static_cast<float>(bx.streetStart) + 4.8f)
                                       : (static_cast<float>(bx.streetEnd) - 4.8f);
                if (!inRegX(static_cast<int>(sx), rx0, rx1)) continue;
                uint64_t ph = mixHash(state.seed, bx.index * 2 + side, z, 405);
                int roll = static_cast<int>(ph % 12ULL);
                if (roll == 0) {
                    placeHexagonalKiosk(w, sx, fz, (side == 0) ? 3 : 2, regX, regZ);
                } else if (roll == 2 || roll == 3) {
                    placeBulletinBoard(w, sx, fz, false, regX, regZ);
                } else if (roll == 5 || roll == 6) {
                    placeBench(w, sx, fz, false, regX, regZ);
                } else if (roll == 8 || roll == 9) {
                    placeTrashCan(w, sx + (side == 0 ? 2.8f : -2.8f), fz, regX, regZ);
                }
            }
        }

        // Infrequent road details (lane dashes, curb grates, rare barrier)
        int rStart = rz0 - WorldGrid::floorMod(rz0, 16);
        float roadMidX = static_cast<float>(bx.roadStart + ROAD_WIDTH / 2);
        for (int z = rStart; z < rz1; z += 16) {
            if (z < rz0 || classifyAxis(zBands, z) != 2) continue;
            float fz = static_cast<float>(z) + 0.5f;
            if (inRegX(static_cast<int>(roadMidX), rx0, rx1)) {
                placeRoadDetail(w, roadMidX, fz, false, 0, regX, regZ);
            }
            uint64_t rh = mixHash(state.seed, bx.index, z, 511);
            if ((rh % 5ULL) == 0 && inRegX(bx.roadStart + 1, rx0, rx1)) {
                placeRoadDetail(w, static_cast<float>(bx.roadStart) + 0.8f, fz, false, 1, regX, regZ);
            }
            if ((rh % 19ULL) == 0 && inRegX(static_cast<int>(roadMidX) + 5, rx0, rx1)) {
                placeRoadDetail(w, roadMidX + 5.0f, fz, false, 2, regX, regZ);
            }
        }
    }

    // 3. X-running streets (fixed Z band, varying X)
    for (const auto& bz : zBands) {
        if (bz.streetEnd <= rz0 || bz.streetStart >= rz1) continue;

        int xStart = rx0 - WorldGrid::floorMod(rx0, lampStep);
        for (int x = xStart; x < rx1; x += lampStep) {
            if (x < rx0) continue;
            if (classifyAxis(xBands, x) != 2) continue; // Skip intersections
            float fx = static_cast<float>(x) + 0.5f;

            float lzT = static_cast<float>(bz.roadStart) - 1.2f;
            if (inRegZ(static_cast<int>(lzT), rz0, rz1)) {
                placeDowntownLamp(state, fx, lzT, static_cast<float>(STREET_LAMP_HEIGHT),
                                  0.0f, 1.0f, false, mixHash(state.seed, bz.index, x, 311),
                                  regX, regZ, settings);
            }
            float lzB = static_cast<float>(bz.roadEnd) + 1.2f;
            if (inRegZ(static_cast<int>(lzB), rz0, rz1)) {
                placeDowntownLamp(state, fx, lzB, static_cast<float>(STREET_LAMP_HEIGHT),
                                  0.0f, -1.0f, false, mixHash(state.seed, bz.index, x, 312),
                                  regX, regZ, settings);
            }
        }

        int pStart = rx0 - WorldGrid::floorMod(rx0, 20);
        for (int x = pStart; x < rx1; x += 20) {
            if (x < rx0 || classifyAxis(xBands, x) != 2) continue;
            float fx = static_cast<float>(x) + 0.5f;
            for (int side = 0; side < 2; ++side) {
                float sz = (side == 0) ? (static_cast<float>(bz.streetStart) + 4.8f)
                                       : (static_cast<float>(bz.streetEnd) - 4.8f);
                if (!inRegZ(static_cast<int>(sz), rz0, rz1)) continue;
                uint64_t ph = mixHash(state.seed, bz.index * 2 + side, x, 415);
                int roll = static_cast<int>(ph % 12ULL);
                if (roll == 0) {
                    placeHexagonalKiosk(w, fx, sz, (side == 0) ? 0 : 1, regX, regZ);
                } else if (roll == 2 || roll == 3) {
                    placeBulletinBoard(w, fx, sz, true, regX, regZ);
                } else if (roll == 5 || roll == 6) {
                    placeBench(w, fx, sz, true, regX, regZ);
                } else if (roll == 8 || roll == 9) {
                    placeTrashCan(w, fx, sz + (side == 0 ? 2.8f : -2.8f), regX, regZ);
                }
            }
        }

        int rStart = rx0 - WorldGrid::floorMod(rx0, 16);
        float roadMidZ = static_cast<float>(bz.roadStart + ROAD_WIDTH / 2);
        for (int x = rStart; x < rx1; x += 16) {
            if (x < rx0 || classifyAxis(xBands, x) != 2) continue;
            float fx = static_cast<float>(x) + 0.5f;
            if (inRegZ(static_cast<int>(roadMidZ), rz0, rz1)) {
                placeRoadDetail(w, fx, roadMidZ, true, 0, regX, regZ);
            }
            uint64_t rh = mixHash(state.seed, bz.index, x, 521);
            if ((rh % 5ULL) == 0 && inRegZ(bz.roadStart + 1, rz0, rz1)) {
                placeRoadDetail(w, fx, static_cast<float>(bz.roadStart) + 0.8f, true, 1, regX, regZ);
            }
            if ((rh % 19ULL) == 0 && inRegZ(static_cast<int>(roadMidZ) + 5, rz0, rz1)) {
                placeRoadDetail(w, fx, roadMidZ + 5.0f, true, 2, regX, regZ);
            }
        }
    }

    // 4. Residential Blocks (Buildings, Courtyards, Stairwells, Roofs)
    for (const auto& bx : xBands) {
        if (bx.blockEnd <= rx0 || bx.blockStart >= rx1) continue;
        for (const auto& bz : zBands) {
            if (bz.blockEnd <= rz0 || bz.blockStart >= rz1) continue;

            DowntownBlock blk = describeBlock(state.seed, bx, bz);
            if (inReg(blk.x0 + 2, blk.z0 + 2, rx0, rx1, rz0, rz1)) {
                state.downtownBuildingsCreated++;
            }

            // Outer street-facing facades (4 sides)
            buildFacadeWall(state, blk, true, blk.z0, blk.x0, blk.x1, 1, rx0, rx1, rz0, rz1, regX, regZ, settings);
            buildFacadeWall(state, blk, true, blk.z1 - 1, blk.x0, blk.x1, -1, rx0, rx1, rz0, rz1, regX, regZ, settings);
            buildFacadeWall(state, blk, false, blk.x0, blk.z0, blk.z1, 1, rx0, rx1, rz0, rz1, regX, regZ, settings);
            buildFacadeWall(state, blk, false, blk.x1 - 1, blk.z0, blk.z1, -1, rx0, rx1, rz0, rz1, regX, regZ, settings);

            // Inner courtyard facades (4 sides)
            if (blk.hasCourtyard) {
                buildFacadeWall(state, blk, true, blk.courtyardZ0 - 1, blk.courtyardX0 - 1, blk.courtyardX1 + 1, -1,
                                rx0, rx1, rz0, rz1, regX, regZ, settings);
                buildFacadeWall(state, blk, true, blk.courtyardZ1, blk.courtyardX0 - 1, blk.courtyardX1 + 1, 1,
                                rx0, rx1, rz0, rz1, regX, regZ, settings);
                buildFacadeWall(state, blk, false, blk.courtyardX0 - 1, blk.courtyardZ0 - 1, blk.courtyardZ1 + 1, -1,
                                rx0, rx1, rz0, rz1, regX, regZ, settings);
                buildFacadeWall(state, blk, false, blk.courtyardX1, blk.courtyardZ0 - 1, blk.courtyardZ1 + 1, 1,
                                rx0, rx1, rz0, rz1, regX, regZ, settings);
            }

            // Playable flat roof slab at y = blk.height across the building ring
            int rfX0 = std::max(blk.x0, rx0);
            int rfX1 = std::min(blk.x1, rx1);
            int rfZ0 = std::max(blk.z0, rz0);
            int rfZ1 = std::min(blk.z1, rz1);
            for (int z = rfZ0; z < rfZ1; ++z) {
                for (int x = rfX0; x < rfX1; ++x) {
                    bool inYard = blk.hasCourtyard &&
                                  x >= blk.courtyardX0 && x < blk.courtyardX1 &&
                                  z >= blk.courtyardZ0 && z < blk.courtyardZ1;
                    if (!inYard) {
                        w.setBlock(x, blk.height, z, BlockType::Concrete);
                    }
                }
            }

            // Roof antennas, HVAC & decorations
            placeRoofDecorations(w, blk, rx0, rx1, rz0, rz1, state.seed, regX, regZ);

            // Ground-floor bays along all 4 street facades: road arches (6x5m), stairwells, shops/cafes
            auto populateSideBays = [&](bool alongX, int wallCoord, int cStart, int cEnd, int inDir) {
                int span = cEnd - cStart;
                int midC = (cStart + cEnd) / 2;
                // Always place a 6x5m road arch at the middle of each side so the courtyard is accessible
                if (blk.hasCourtyard) {
                    int ax = alongX ? midC : wallCoord;
                    int az = alongX ? wallCoord : midC;
                    buildRoadArch(w, ax, az, alongX ? 0 : inDir, alongX ? inDir : 0, blk.depth,
                                  rx0, rx1, rz0, rz1);
                }

                // Other bays every 28m (stairwells, shops, cafes)
                for (int offset = 16; offset < span - 16; offset += 28) {
                    int c = cStart + offset;
                    if (std::abs(c - midC) < 14) continue; // Keep clear of road arch
                    uint64_t bh = mixHash(state.seed, blk.bx * 19 + blk.bz, wallCoord, c);
                    int bayKind = static_cast<int>(bh % 3ULL); // 0 = stairwell, 1 = shop, 2 = cafe
                    int bxW = alongX ? c : wallCoord;
                    int bzW = alongX ? wallCoord : c;
                    int dirX = alongX ? 0 : inDir;
                    int dirZ = alongX ? inDir : 0;

                    if (bayKind == 0) {
                        buildStairwellModule(state, blk, bxW, bzW, dirX, dirZ, rx0, rx1, rz0, rz1, regX, regZ);
                    } else if (bayKind == 1) {
                        buildGroceryStore(state, bxW, bzW, dirX, dirZ, rx0, rx1, rz0, rz1, regX, regZ);
                    } else {
                        buildCafe(state, bxW, bzW, dirX, dirZ, rx0, rx1, rz0, rz1, regX, regZ);
                    }
                }
            };

            populateSideBays(true, blk.z0, blk.x0, blk.x1, 1);
            populateSideBays(true, blk.z1 - 1, blk.x0, blk.x1, -1);
            populateSideBays(false, blk.x0, blk.z0, blk.z1, 1);
            populateSideBays(false, blk.x1 - 1, blk.z0, blk.z1, -1);

            // Courtyard-facing stairwell entrances + park (leafless trees + 5m lamps)
            if (blk.hasCourtyard) {
                // One courtyard stairwell entrance on the North courtyard facade
                int cyEntryX = (blk.courtyardX0 + blk.courtyardX1) / 2 - 12;
                if (cyEntryX > blk.courtyardX0 + 6 && cyEntryX < blk.courtyardX1 - 6) {
                    buildStairwellModule(state, blk, cyEntryX, blk.courtyardZ0 - 1, 0, -1,
                                         rx0, rx1, rz0, rz1, regX, regZ);
                }

                int cyMidX = (blk.courtyardX0 + blk.courtyardX1) / 2;
                int cyMidZ = (blk.courtyardZ0 + blk.courtyardZ1) / 2;

                // Courtyard ground: dark park ground + cross-pathways
                int gx0 = std::max(blk.courtyardX0, rx0);
                int gx1 = std::min(blk.courtyardX1, rx1);
                int gz0 = std::max(blk.courtyardZ0, rz0);
                int gz1 = std::min(blk.courtyardZ1, rz1);
                for (int z = gz0; z < gz1; ++z) {
                    for (int x = gx0; x < gx1; ++x) {
                        bool isPath = (std::abs(x - cyMidX) <= 2 || std::abs(z - cyMidZ) <= 2);
                        w.setBlock(x, 0, z, isPath ? BlockType::TechPanel : BlockType::SewerFloor);
                    }
                }

                // Scattered leafless trees & 5m courtyard lamps
                int tx0 = blk.courtyardX0 + 6;
                int tz0 = blk.courtyardZ0 + 6;
                for (int z = tz0; z < blk.courtyardZ1 - 5; z += 16) {
                    if (!inRegZ(z, rz0, rz1)) continue;
                    for (int x = tx0; x < blk.courtyardX1 - 5; x += 16) {
                        if (!inRegX(x, rx0, rx1)) continue;
                        if (std::abs(x - cyMidX) <= 4 || std::abs(z - cyMidZ) <= 4) continue;
                        uint64_t th = mixHash(state.seed, x, z, 707);
                        if ((th % 3ULL) != 0) {
                            placeLeaflessTree(w, static_cast<float>(x) + 0.5f, static_cast<float>(z) + 0.5f,
                                              th, regX, regZ);
                        } else {
                            placeBench(w, static_cast<float>(x) + 0.5f, static_cast<float>(z) + 0.5f,
                                       (th & 8ULL) != 0, regX, regZ);
                        }
                    }
                }

                // 5m tall courtyard lamps along central pathways
                for (int x = blk.courtyardX0 + 8; x < blk.courtyardX1 - 6; x += 26) {
                    if (inReg(x, cyMidZ - 3, rx0, rx1, rz0, rz1)) {
                        placeDowntownLamp(state, static_cast<float>(x) + 0.5f,
                                          static_cast<float>(cyMidZ - 3) + 0.5f,
                                          static_cast<float>(COURTYARD_LAMP_HEIGHT),
                                          0.0f, 1.0f, true, mixHash(state.seed, x, cyMidZ, 801),
                                          regX, regZ, settings);
                    }
                }
                for (int z = blk.courtyardZ0 + 8; z < blk.courtyardZ1 - 6; z += 26) {
                    if (std::abs(z - cyMidZ) < 10) continue;
                    if (inReg(cyMidX + 3, z, rx0, rx1, rz0, rz1)) {
                        placeDowntownLamp(state, static_cast<float>(cyMidX + 3) + 0.5f,
                                          static_cast<float>(z) + 0.5f,
                                          static_cast<float>(COURTYARD_LAMP_HEIGHT),
                                          -1.0f, 0.0f, true, mixHash(state.seed, cyMidX, z, 802),
                                          regX, regZ, settings);
                    }
                }
            }
        }
    }

    // 5. Skybridges (ONLY crossing streets, connecting facing buildings at top & intermediate floors)
    // 5a. Bridges crossing Z-running streets (spanning along X across [bx.streetStart .. bx.streetEnd))
    for (size_t xi = 1; xi < xBands.size(); ++xi) {
        const auto& prevX = xBands[xi - 1];
        const auto& currX = xBands[xi];
        // Street between prevX.blockEnd and currX.blockStart is [currX.streetStart .. currX.streetEnd)
        for (const auto& bz : zBands) {
            if (bz.blockEnd <= rz0 || bz.blockStart >= rz1) continue;
            DowntownBlock blkA = describeBlock(state.seed, prevX, bz);
            DowntownBlock blkB = describeBlock(state.seed, currX, bz);
            int minH = std::min(blkA.height, blkB.height);
            int spanZ = bz.blockEnd - bz.blockStart;
            if (spanZ < 40) continue;

            uint64_t sh = mixHash(state.seed, currX.index, bz.index, 601);
            int bridgeZ = bz.blockStart + 20 + static_cast<int>(sh % static_cast<uint64_t>(spanZ - 40));

            // Top-level skybridge
            int topFloorY = minH - FLOOR_HEIGHT + 1;
            buildStreetSkybridge(state, true, currX.streetStart, currX.streetEnd, bridgeZ, topFloorY,
                                 rx0, rx1, rz0, rz1, regX, regZ);

            // Optional intermediate-floor skybridge
            if ((sh & 1ULL) == 0 && minH >= 64) {
                int midFloor = 5 + static_cast<int>((sh >> 4) % static_cast<uint64_t>((minH / FLOOR_HEIGHT) - 8));
                int midFloorY = 1 + midFloor * FLOOR_HEIGHT;
                int bridgeZ2 = bz.blockStart + 20 + static_cast<int>((sh >> 12) % static_cast<uint64_t>(spanZ - 40));
                buildStreetSkybridge(state, true, currX.streetStart, currX.streetEnd, bridgeZ2, midFloorY,
                                     rx0, rx1, rz0, rz1, regX, regZ);
            }
        }
    }

    // 5b. Bridges crossing X-running streets (spanning along Z across [bz.streetStart .. bz.streetEnd))
    for (size_t zi = 1; zi < zBands.size(); ++zi) {
        const auto& prevZ = zBands[zi - 1];
        const auto& currZ = zBands[zi];
        for (const auto& bx : xBands) {
            if (bx.blockEnd <= rx0 || bx.blockStart >= rx1) continue;
            DowntownBlock blkA = describeBlock(state.seed, bx, prevZ);
            DowntownBlock blkB = describeBlock(state.seed, bx, currZ);
            int minH = std::min(blkA.height, blkB.height);
            int spanX = bx.blockEnd - bx.blockStart;
            if (spanX < 40) continue;

            uint64_t sh = mixHash(state.seed, bx.index, currZ.index, 611);
            int bridgeX = bx.blockStart + 20 + static_cast<int>(sh % static_cast<uint64_t>(spanX - 40));

            int topFloorY = minH - FLOOR_HEIGHT + 1;
            buildStreetSkybridge(state, false, currZ.streetStart, currZ.streetEnd, bridgeX, topFloorY,
                                 rx0, rx1, rz0, rz1, regX, regZ);

            if ((sh & 1ULL) == 0 && minH >= 64) {
                int midFloor = 5 + static_cast<int>((sh >> 4) % static_cast<uint64_t>((minH / FLOOR_HEIGHT) - 8));
                int midFloorY = 1 + midFloor * FLOOR_HEIGHT;
                int bridgeX2 = bx.blockStart + 20 + static_cast<int>((sh >> 12) % static_cast<uint64_t>(spanX - 40));
                buildStreetSkybridge(state, false, currZ.streetStart, currZ.streetEnd, bridgeX2, midFloorY,
                                     rx0, rx1, rz0, rz1, regX, regZ);
            }
        }
    }
}

} // namespace mega::downtown
