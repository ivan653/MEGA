#pragma once

#include "core/Rng.hpp"
#include "world/gen/MegaGenerator.hpp"
#include <algorithm>
#include <cstdint>
#include <set>
#include <utility>
#include <vector>

namespace mega {
struct TileTypeDef;
} // namespace mega

namespace mega::gen_detail {

inline constexpr int FLOOR_Y = 1;
inline constexpr int CEIL_H  = 4;
inline constexpr int SEWER_FLOOR_Y = -5; // 6m below Utility Complex floor (1.0 - (-5.0) = 6.0m ladder!)

inline uint64_t regionSeed(uint64_t baseSeed, int rx, int rz) {
    uint64_t hx = static_cast<uint64_t>(static_cast<uint32_t>(rx)) * 0x9E3779B97F4A7C15ULL;
    uint64_t hz = static_cast<uint64_t>(static_cast<uint32_t>(rz)) * 0xBF58476D1CE4E5B9ULL;
    return baseSeed ^ hx ^ (hz << 1);
}

inline uint64_t borderPortalSeed(uint64_t baseSeed, int bx, int bz, int axis) {
    uint64_t h = baseSeed ^ 0x5E7E9B09DE4ULL;
    h ^= static_cast<uint64_t>(static_cast<uint32_t>(bx)) * 0x9E3779B97F4A7C15ULL;
    h ^= static_cast<uint64_t>(static_cast<uint32_t>(bz)) * 0xBF58476D1CE4E5B9ULL;
    h ^= static_cast<uint64_t>(axis + 1) * 0x94D049BB133111EBULL;
    return h;
}

inline bool intervalsOverlap(int a0, int a1, int b0, int b1, int margin = 0) {
    return (std::min(a0, a1) - margin <= std::max(b0, b1)) &&
           (std::max(a0, a1) + margin >= std::min(b0, b1));
}

struct DeadEndRoom {
    int x0, z0, x1, z1;
    int doorX, doorZ;
    RoomDoorPlacement door;
    float cabWallX, cabWallZ;
    int cabNormalX, cabNormalZ;
};

struct HatchRoom {
    int x0, z0, x1, z1;
    int doorX, doorZ;
    RoomDoorPlacement door;
    int hatchX, hatchZ;
    int backNormalX, backNormalZ; // Points from back wall into room
    HatchPlacement hatch;
    LadderPlacement ladder;
};

struct SewerBorderPortal {
    int coord = 0;       // Z coord for vertical border, X coord for horizontal border
    int width = 3;       // 2..6
    int height = 3;      // 2..3
    int channelOffset = 0;
    int channelWidth = 1;
};

// Utility Complex props, carving & starter room (UtilityProps.cpp)
UtilityZone pickUtilityZone(uint64_t baseSeed, int regX, int regZ, int worldX, int worldZ);
bool canPlaceProp(const WorldGrid& w, const AABB& box, const Vec3& spawnPos, float clearanceMargin = 0.15f);
void placeWallLamp(WorldGrid& w, std::vector<PointLight3D>& lights,
                   float wallX, float wallZ, int normalX, int normalZ,
                   int regX, int regZ, const GameSettings& settings,
                   UtilityZone zone = UtilityZone::EmergencyAmber,
                   int ceilH = CEIL_H,
                   bool ignoreLightDedupe = false);
void placeWoodenCrates(WorldGrid& w, std::vector<LootSurface>& lootSurfaces,
                       float wallX, float wallZ, int normalX, int normalZ,
                       int regX, int regZ, const Vec3& spawnPos, Rng& rng,
                       int ceilH = CEIL_H);
void placeMetalCabinet(WorldGrid& w, std::vector<DoubleCabinetPlacement>& cabinets,
                       std::vector<LootSurface>& lootSurfaces,
                       float wallX, float wallZ, int normalX, int normalZ,
                       int regX, int regZ, const Vec3& spawnPos, Rng& rng,
                       bool isRare = false);
void placeShelvingRack(WorldGrid& w, std::vector<LootSurface>& lootSurfaces,
                       float wallX, float wallZ, int normalX, int normalZ,
                       int regX, int regZ, const Vec3& spawnPos, Rng& rng);
void fillCorridorShell(WorldGrid& w, const CorridorSegment& seg);
void carveCorridor(WorldGrid& w, const CorridorSegment& seg);
void placeHideableLocker(WorldGrid& w, std::vector<LockerPlacement>& lockers,
                         std::vector<LootSurface>& lootSurfaces,
                         float wallX, float wallZ, int normalX, int normalZ,
                         int regX, int regZ, const Vec3& spawnPos,
                         float clearanceMargin = 0.25f);
void placeRatBurrow(WorldGrid& w, std::vector<RatBurrowPlacement>& burrows,
                    float wallX, float wallZ, int normalX, int normalZ,
                    float floorY, int regX, int regZ, const Vec3& spawnPos, Rng& rng);
void populateCorridor(WorldGrid& w, const CorridorSegment& seg,
                      std::vector<PointLight3D>& lights,
                      std::vector<LockerPlacement>& lockers,
                      std::vector<DoubleCabinetPlacement>& cabinets,
                      std::vector<LootSurface>& lootSurfaces,
                      std::vector<RatBurrowPlacement>& ratBurrows,
                      std::vector<PipeHazardPlacement>& pipeHazards,
                      int& steamLeaksCreated, int& gasLeaksCreated,
                      const Vec3& spawnPos, const GameSettings& settings, Rng& rng);
void buildStarterRoom(MegaResult& state, const GameSettings& settings);

// Utility Complex functional POI rooms (UtilityRooms.cpp)
struct PoiRoomPlan {
    UtilityPoiType type = UtilityPoiType::BoilerHall;
    UtilityZone zone = UtilityZone::EmergencyAmber;
    UtilityCluster cluster = UtilityCluster::Neutral;
    int x0 = 0, z0 = 0, x1 = 0, z1 = 0; // Interior bounds (inclusive)
    int ceilingHeight = 4;
    int entrySide = 0; // 0=North(-Z), 1=South(+Z), 2=West(-X), 3=East(+X)
    int entryX0 = 0, entryZ0 = 0, entryX1 = 0, entryZ1 = 0; // Primary doorway/archway voxel span
    bool hasSecondEntry = false;
    int entry2X0 = 0, entry2Z0 = 0, entry2X1 = 0, entry2Z1 = 0; // Optional 2nd through-pass archway
    bool hasThirdEntry = false;
    int entry3X0 = 0, entry3Z0 = 0, entry3X1 = 0, entry3Z1 = 0; // Optional 3rd archway (BoilerHall deep vault spur)
    bool hasDoor = false;
    bool hasViewingWindow = false;
    int winX0 = 0, winZ0 = 0, winX1 = 0, winZ1 = 0;
    RoomDoorPlacement door{};
    uint64_t steamCircuitId = 0;
    uint64_t gasCircuitId = 0;
    int regX = 0, regZ = 0;
    std::string customTileId; // Non-empty when this slot is populated by a custom room from activeTileSet
};

void fillPoiRoomShell(WorldGrid& w, const PoiRoomPlan& plan);
void carvePoiRoom(MegaResult& state, const PoiRoomPlan& plan);
void furnishPoiRoom(MegaResult& state, const PoiRoomPlan& plan,
                    const GameSettings& settings, Rng& rng);
const TileTypeDef* selectCustomUtilityRoom(const TileSetConfig& cfg, uint64_t seed,
                                           int regX, int regZ,
                                           int roomX0, int roomZ0,
                                           int roomW, int roomD);
bool carvePinnedTilesForRegion(MegaResult& state, int regX, int regZ,
                               const GameSettings& settings, Rng& rng);

// Sewer props, drainage carving & 6m vertical ladders (SewerProps.cpp)
void sewerBounds(const SewerSegment& s, int& minX, int& maxX, int& minZ, int& maxZ);
void fillSewerShell(WorldGrid& w, const SewerSegment& seg);
void carveSewerTunnel(WorldGrid& w, const SewerSegment& seg,
                      const std::set<std::pair<int, int>>& protectedFloorCells);
void placeSewerWallLamp(WorldGrid& w, std::vector<PointLight3D>& lights,
                        float wallX, float wallZ, int normalX, int normalZ,
                        int tunnelHeight, int regX, int regZ);
void placeSewerBridgeAt(WorldGrid& w, const SewerSegment& seg, int alongCoord);
void populateSewerTunnel(WorldGrid& w, const SewerSegment& seg,
                         std::vector<PointLight3D>& lights,
                         std::vector<LootSurface>& lootSurfaces,
                         std::vector<MossPatchPlacement>& mossPatches,
                         std::vector<RatBurrowPlacement>& ratBurrows,
                         const Vec3& spawnPos,
                         const GameSettings& settings,
                         const std::set<std::pair<int, int>>& protectedFloorCells,
                         Rng& rng);
void buildLadderProps(WorldGrid& w, int hx, int hz, int backNormalX, int backNormalZ, int regX, int regZ);

// Biome region topology generators (UtilityComplexGen.cpp & SewerBiomeGen.cpp)
std::vector<HatchRoom> generateUtilityComplexRegion(MegaResult& state, int regX, int regZ,
                                                    const GameSettings& settings);
void generateSewerBiomeRegion(MegaResult& state, int regX, int regZ,
                              const std::vector<HatchRoom>& hatchRooms,
                              const GameSettings& settings);

} // namespace mega::gen_detail
