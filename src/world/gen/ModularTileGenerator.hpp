#pragma once

#include "core/Config.hpp"
#include "core/Math3D.hpp"
#include "world/gen/MegaGenerator.hpp"
#include "world/gen/TileSetConfig.hpp"
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace mega {

// 2D heightmap override editable in the 2D preview (floor & ceiling Y deltas in meters)
struct HeightMapOverride {
    int cellSize = 4; // Resolution in meters per heightmap cell
    std::unordered_map<int64_t, int> floorDelta;
    std::unordered_map<int64_t, int> ceilingDelta;

    static int64_t packKey(int gx, int gz) {
        return (static_cast<int64_t>(gx) << 32) ^ static_cast<uint32_t>(gz);
    }

    int worldToGrid(int w) const {
        int cs = std::max(1, cellSize);
        return (w >= 0) ? (w / cs) : ((w - cs + 1) / cs);
    }

    int getFloorDelta(int wx, int wz) const {
        auto it = floorDelta.find(packKey(worldToGrid(wx), worldToGrid(wz)));
        return (it != floorDelta.end()) ? it->second : 0;
    }

    int getCeilingDelta(int wx, int wz) const {
        auto it = ceilingDelta.find(packKey(worldToGrid(wx), worldToGrid(wz)));
        return (it != ceilingDelta.end()) ? it->second : 0;
    }

    void addFloorDelta(int wx, int wz, int delta, int radiusCells = 0) {
        int gx0 = worldToGrid(wx);
        int gz0 = worldToGrid(wz);
        for (int dz = -radiusCells; dz <= radiusCells; ++dz) {
            for (int dx = -radiusCells; dx <= radiusCells; ++dx) {
                int64_t k = packKey(gx0 + dx, gz0 + dz);
                int v = std::clamp(floorDelta[k] + delta, -12, 12);
                if (v == 0) floorDelta.erase(k);
                else floorDelta[k] = v;
            }
        }
    }

    void addCeilingDelta(int wx, int wz, int delta, int radiusCells = 0) {
        int gx0 = worldToGrid(wx);
        int gz0 = worldToGrid(wz);
        for (int dz = -radiusCells; dz <= radiusCells; ++dz) {
            for (int dx = -radiusCells; dx <= radiusCells; ++dx) {
                int64_t k = packKey(gx0 + dx, gz0 + dz);
                int v = std::clamp(ceilingDelta[k] + delta, -8, 12);
                if (v == 0) ceilingDelta.erase(k);
                else ceilingDelta[k] = v;
            }
        }
    }

    void clear() {
        floorDelta.clear();
        ceilingDelta.clear();
    }

    bool empty() const {
        return floorDelta.empty() && ceilingDelta.empty();
    }
};

struct WorldPortInstance {
    PortSide side = PortSide::North;
    int worldX = 0;
    int worldY = 1;
    int worldZ = 0;
    int width = 2;
    int height = 3;
    std::string portTag;
    int connectedToTile = -1; // PlacedTileRecord::instanceId, or -1 if open
};

struct PlacedTileRecord {
    int instanceId = 0;
    std::string tileTypeId;
    std::string variantId;
    TileCategory category = TileCategory::Room;
    int worldX = 0;
    int worldZ = 0;
    int sizeX = 4;
    int sizeZ = 4;
    int floorY = 1;
    int ceilingY = 5;
    int rotation90 = 0;
    int graphDepth = 0;
    AABB bounds{};
    std::vector<WorldPortInstance> ports;
};

struct ModularGenOutput {
    MegaResult result{BiomeType::Downtown}; // Uses Air-filled WorldGrid for clean 3D preview
    std::vector<PlacedTileRecord> placedTiles;
    int rejectedOverlaps = 0;
    int rejectedRules = 0;
    double generationMs = 0.0;
};

class ModularTileGenerator {
public:
    static ModularGenOutput generate(const TileSetConfig& cfg,
                                     uint64_t seed,
                                     const GameSettings& settings = GameSettings{},
                                     const HeightMapOverride* heightOverride = nullptr);
};

} // namespace mega
