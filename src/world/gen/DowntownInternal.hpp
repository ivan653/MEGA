#pragma once

#include "core/Rng.hpp"
#include "world/gen/MegaGenerator.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace mega {
struct TileTypeDef;
}

namespace mega::downtown {

inline constexpr int ROAD_WIDTH              = 30;
inline constexpr int SIDEWALK_WIDTH          = 10;
inline constexpr int STREET_TOTAL_WIDTH      = ROAD_WIDTH + 2 * SIDEWALK_WIDTH; // 50m
inline constexpr int BLOCK_MIN_SIZE          = 100;
inline constexpr int BLOCK_MAX_SIZE          = 300;
inline constexpr int FLOOR_HEIGHT            = 4;
inline constexpr int BUILDING_MIN_HEIGHT     = 52;  // 13 floors (~50m+)
inline constexpr int BUILDING_MAX_HEIGHT     = 100; // 25 floors (100m)
inline constexpr int BUILDING_MIN_DEPTH      = 18;  // Standard 38x18m residential section depth
inline constexpr int BUILDING_MAX_DEPTH      = 50;  // Deep corridor building up to 50m
inline constexpr int PANEL_SECTION_WIDTH     = 38;  // 38.0m x 18.0m 3-apt residential section
inline constexpr int DEEP_SECTION_WIDTH      = 24;  // 24.0m DBN deep corridor section
inline constexpr int DEEP_BUILDING_THRESHOLD = 40;
inline constexpr int CEILING_Y               = 150;
inline constexpr int STREET_LAMP_HEIGHT      = 10;
inline constexpr int COURTYARD_LAMP_HEIGHT   = 5;
inline constexpr int ARCH_WIDTH              = 6;
inline constexpr int ARCH_HEIGHT             = 5;
inline constexpr int SKYBRIDGE_WIDTH         = 8;
inline constexpr int SKYBRIDGE_HEIGHT        = 4;
inline constexpr float SKYBRIDGE_WIN_BOTTOM  = 1.5f;
inline constexpr float SKYBRIDGE_WIN_HEIGHT  = 2.0f;

struct AxisBand {
    int index = 0;
    int streetStart = 0;
    int roadStart = 10;
    int roadEnd = 40;
    int streetEnd = 50;
    int blockStart = 50;
    int blockEnd = 200;
};

struct DowntownBlock {
    int bx = 0;
    int bz = 0;
    int x0 = 0;
    int x1 = 0;
    int z0 = 0;
    int z1 = 0;
    int height = 64;   // [52..100], multiple of 4
    int depth = 30;    // [25..60], clamped to leave a valid courtyard
    int courtyardX0 = 0;
    int courtyardX1 = 0;
    int courtyardZ0 = 0;
    int courtyardZ1 = 0;
    bool hasCourtyard = true;
};

inline uint64_t mixHash(uint64_t seed, int64_t a, int64_t b = 0, int64_t c = 0) {
    uint64_t h = seed ^ 0xD0B701A5C3E91234ULL;
    h ^= static_cast<uint64_t>(a) * 0x9E3779B97F4A7C15ULL;
    h = (h ^ (h >> 30)) * 0xBF58476D1CE4E5B9ULL;
    h ^= static_cast<uint64_t>(b) * 0x94D049BB133111EBULL;
    h = (h ^ (h >> 27)) * 0x94D049BB133111EBULL;
    h ^= static_cast<uint64_t>(c) * 0x517CC1B727220A95ULL;
    return h ^ (h >> 31);
}

inline int blockLengthForBand(uint64_t seed, int axis, int bandIdx) {
    uint64_t h = mixHash(seed, axis, bandIdx, 17);
    // Range [100..300] snapped to 4m increments for clean architectural rhythm
    int steps = (BLOCK_MAX_SIZE - BLOCK_MIN_SIZE) / 4; // 50 steps
    int len = BLOCK_MIN_SIZE + static_cast<int>(h % static_cast<uint64_t>(steps + 1)) * 4;
    return std::clamp(len, BLOCK_MIN_SIZE, BLOCK_MAX_SIZE);
}

inline AxisBand makeBandStartingAt(uint64_t seed, int axis, int bandIdx, int streetStart) {
    AxisBand b;
    b.index = bandIdx;
    b.streetStart = streetStart;
    b.roadStart = streetStart + SIDEWALK_WIDTH;
    b.roadEnd = b.roadStart + ROAD_WIDTH;
    b.streetEnd = streetStart + STREET_TOTAL_WIDTH;
    b.blockStart = b.streetEnd;
    b.blockEnd = b.blockStart + blockLengthForBand(seed, axis, bandIdx);
    return b;
}

// Returns all deterministic 1D bands intersecting [minCoord, maxCoord)
inline std::vector<AxisBand> queryAxisBands(uint64_t seed, int axis, int minCoord, int maxCoord) {
    std::vector<AxisBand> out;
    // Band 0 starts at streetStart = 0
    int idx = 0;
    int start = 0;

    if (minCoord < 0) {
        while (start > minCoord) {
            --idx;
            start -= (STREET_TOTAL_WIDTH + blockLengthForBand(seed, axis, idx));
        }
    } else {
        while (true) {
            int span = STREET_TOTAL_WIDTH + blockLengthForBand(seed, axis, idx);
            if (start + span > minCoord) break;
            start += span;
            ++idx;
        }
    }

    while (start < maxCoord) {
        AxisBand b = makeBandStartingAt(seed, axis, idx, start);
        out.push_back(b);
        start = b.blockEnd;
        ++idx;
    }
    return out;
}

inline DowntownBlock describeBlock(uint64_t seed, const AxisBand& bx, const AxisBand& bz) {
    DowntownBlock blk;
    blk.bx = bx.index;
    blk.bz = bz.index;
    blk.x0 = bx.blockStart;
    blk.x1 = bx.blockEnd;
    blk.z0 = bz.blockStart;
    blk.z1 = bz.blockEnd;

    uint64_t hH = mixHash(seed, bx.index, bz.index, 101);
    int minFloors = BUILDING_MIN_HEIGHT / FLOOR_HEIGHT; // 13 (52m)
    int maxFloors = BUILDING_MAX_HEIGHT / FLOOR_HEIGHT; // 25 (100m)
    int floors = minFloors + static_cast<int>(hH % static_cast<uint64_t>(maxFloors - minFloors + 1));
    blk.height = floors * FLOOR_HEIGHT;

    uint64_t hD = mixHash(seed, bx.index, bz.index, 202);
    int minSide = std::min(blk.x1 - blk.x0, blk.z1 - blk.z0);
    // ~75% standard 38x18m residential sections (18m deep), ~25% deep corridor buildings (44..50m) on large blocks
    if (minSide >= 160 && (hD % 4ULL) == 0) {
        int deepD = 44 + static_cast<int>((hD >> 2) % 7ULL); // 44..50m
        int maxAllowedDepth = std::max(44, (minSide - 24) / 2);
        blk.depth = std::clamp(deepD, 44, std::min(BUILDING_MAX_DEPTH, maxAllowedDepth));
    } else {
        blk.depth = BUILDING_MIN_DEPTH; // 18m
    }

    blk.courtyardX0 = blk.x0 + blk.depth;
    blk.courtyardX1 = blk.x1 - blk.depth;
    blk.courtyardZ0 = blk.z0 + blk.depth;
    blk.courtyardZ1 = blk.z1 - blk.depth;
    blk.hasCourtyard = (blk.courtyardX1 - blk.courtyardX0 >= 16) &&
                       (blk.courtyardZ1 - blk.courtyardZ0 >= 16);
    return blk;
}

// Props & decorative structures (DowntownProps.cpp)
void placeDowntownLamp(MegaResult& state, float x, float z, float height,
                       float armDirX, float armDirZ, bool isCourtyard,
                       uint64_t lampHash, int regX, int regZ,
                       const GameSettings& settings);
void placeHexagonalKiosk(WorldGrid& w, float cx, float cz, int doorSide, int regX, int regZ);
void placeBulletinBoard(WorldGrid& w, float cx, float cz, bool alongX, int regX, int regZ);
void placeTrashCan(WorldGrid& w, float cx, float cz, int regX, int regZ);
void placeBench(WorldGrid& w, float cx, float cz, bool alongX, int regX, int regZ);
void placeLeaflessTree(WorldGrid& w, float cx, float cz, uint64_t treeSeed, int regX, int regZ);
void placeRoadDetail(WorldGrid& w, float cx, float cz, bool alongX, int kind, int regX, int regZ);
void placeRoofDecorations(WorldGrid& w, const DowntownBlock& blk,
                          int rx0, int rx1, int rz0, int rz1,
                          uint64_t seed, int regX, int regZ);

// Ground-floor interiors & tile edit application (DowntownInteriors.cpp)
void applyTileEditsInRoomFrame(MegaResult& state, const TileTypeDef& def,
                               int originX, int floorY, int originZ,
                               int inDirX, int inDirZ,
                               int rx0, int rx1, int rz0, int rz1,
                               int regX, int regZ);
void buildGroceryStore(MegaResult& state, int entryX, int entryZ, int inDirX, int inDirZ,
                       int rx0, int rx1, int rz0, int rz1, int regX, int regZ);
void buildCafe(MegaResult& state, int entryX, int entryZ, int inDirX, int inDirZ,
               int rx0, int rx1, int rz0, int rz1, int regX, int regZ);

// Residential interiors: Soviet panelka sections (DowntownResidential.cpp)
// 1. Standard 38.0m x 18.0m section: 8x8m stairwell+elevator core + 3 spacious apartments per floor
void buildStandardPanelSection(MegaResult& state, const DowntownBlock& blk,
                               int entryX, int entryZ, int inDirX, int inDirZ,
                               int startFloor, int rx0, int rx1, int rz0, int rz1,
                               int regX, int regZ);
// 2. Deep parametric 24.0m x [16+12N]m DBN corridor section (Tail + N*12m bays + 10m Head core)
void buildDeepCorridorSection(MegaResult& state, const DowntownBlock& blk,
                              int entryX, int entryZ, int inDirX, int inDirZ,
                              int startFloor, int rx0, int rx1, int rz0, int rz1,
                              int regX, int regZ);

// Main region generator (DowntownGen.cpp)
void generateDowntownRegion(MegaResult& state, int regX, int regZ, const GameSettings& settings);

} // namespace mega::downtown
