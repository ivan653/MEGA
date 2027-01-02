#pragma once

#include "core/LootTable.hpp"
#include "core/Math3D.hpp"
#include "core/Rng.hpp"
#include "world/WorldGrid.hpp"
#include "world/gen/BiomeFlowGraph.hpp"
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace mega {

// 3D port face direction on a modular tile
enum class PortSide : uint8_t {
    North = 0, // -Z face
    East  = 1, // +X face
    South = 2, // +Z face
    West  = 3, // -X face
    Up    = 4, // +Y face (ceiling hatch / stairwell up)
    Down  = 5  // -Y face (floor hatch / ladder shaft down)
};

inline PortSide oppositePortSide(PortSide s) {
    switch (s) {
        case PortSide::North: return PortSide::South;
        case PortSide::South: return PortSide::North;
        case PortSide::East:  return PortSide::West;
        case PortSide::West:  return PortSide::East;
        case PortSide::Up:    return PortSide::Down;
        case PortSide::Down:  return PortSide::Up;
    }
    return PortSide::South;
}

inline PortSide rotatePortSideCW(PortSide s, int steps90) {
    if (s == PortSide::Up || s == PortSide::Down) return s;
    int idx = (static_cast<int>(s) + ((steps90 % 4) + 4)) % 4;
    return static_cast<PortSide>(idx);
}

enum class TileCategory : uint8_t {
    Corridor = 0,
    Room     = 1,
    Junction = 2,
    Shaft    = 3,
    DeadEnd  = 4,
    Custom   = 5
};

enum class TilePropKind : uint8_t {
    Crate        = 0,
    Cabinet      = 1,
    RareCabinet  = 2,
    ShelvingRack = 3,
    Locker       = 4,
    RoomDoor     = 5,
    Hatch        = 6,
    Ladder       = 7,
    RatBurrow    = 8,
    MossPatch    = 9,
    Lamp         = 10,
    CustomModel  = 11
};

enum class PropAnchor : uint8_t {
    Center    = 0,
    WallNorth = 1,
    WallEast  = 2,
    WallSouth = 3,
    WallWest  = 4,
    CornerNE  = 5,
    CornerNW  = 6,
    CornerSE  = 7,
    CornerSW  = 8
};

// 3D connection port on a modular tile
struct TilePort {
    PortSide side = PortSide::North;
    int offsetAlong = 1;  // Local offset along wall (X for N/S, Z for E/W, X for Up/Down)
    int offsetDepth = 1;  // Used for Up/Down ports (local Z offset)
    int localY = 0;       // Elevation relative to tile floorY (meters)
    int width = 2;        // Opening width (meters)
    int height = 3;       // Opening height (meters, horizontal ports)
    std::string portTag = "corridor_3m";
    bool required = false;
};

enum class TileBoxKind : uint8_t {
    Wall      = 0,
    Window    = 1,
    Pillar    = 2,
    FloorSlab = 3,
    Cutout    = 4
};

enum class TileBoxShape : uint8_t {
    Box    = 0,
    Arch   = 1,
    LShape = 2,
    Sloped = 3
};

// Object / prop placement rule inside a tile
struct TilePropSpawnDef {
    TilePropKind kind = TilePropKind::Crate;
    PropAnchor anchor = PropAnchor::WallNorth;
    Vec3 localOffset{0.0f, 0.0f, 0.0f};
    float spawnChance = 0.65f;
    int minCount = 1;
    int maxCount = 1;
    std::string lootTableId = "crate_default";
    bool useExactPos = false;             // True when placed/dragged directly in 3D Tile Editor
    Vec3 exactPos{2.0f, 0.0f, 2.0f};      // Tile-local coordinates in meters (5cm / 1m grid snap)
    float yawDeg = 0.0f;                  // Local rotation in degrees (0, 90, 180, 270)
    Vec3 scale{1.0f, 1.0f, 1.0f};         // 3D scale multiplier (X, Y, Z)
    std::string modelPath;                // Optional .obj asset path for TilePropKind::CustomModel
};

// Scalable 3D wall, window, pillar, slab, or cutout authored in the 3D Tile Editor
struct TileWallBoxDef {
    std::string name = "Wall";
    TileBoxKind kind = TileBoxKind::Wall;
    TileBoxShape shape = TileBoxShape::Box;
    Vec3 pos{1.5f, 0.0f, 1.5f};           // Tile-local min corner (meters, 5cm / 1m snap)
    Vec3 size{2.0f, 3.0f, 0.4f};          // 3D dimensions (width X, height Y, depth Z)
    BlockType block = BlockType::Concrete;
    bool collidable = true;
    bool emissive = false;
    float yawDeg = 0.0f;                  // Local Y rotation in degrees
    std::string groupName;                // Optional prefab/group tag (e.g. "Car_01")
};

// Weighted material/structural variant of a TileTypeDef (can also add variant-specific boxes/props)
struct TileVariantDef {
    std::string id = "default";
    std::string name = "Standard";
    float weight = 1.0f;
    BlockType wallBlock    = BlockType::Concrete;
    BlockType floorBlock   = BlockType::TechPanel;
    BlockType ceilingBlock = BlockType::DarkSteel;
    BlockType trimBlock    = BlockType::RustPlate;
    int heightDelta        = 0;     // Added to baseCeilingY - baseFloorY
    bool hasDrainageChannel = false;
    bool hasPillars         = false;
    bool hasWindows         = false;
    std::vector<TileWallBoxDef> extraBoxes;
    std::vector<TilePropSpawnDef> extraProps;
};

// Per-cell custom wall / opening / floor override authored in the Tile Editor
struct TileCellOverride {
    int x = 0;                            // Local X in [0 .. width-1]
    int z = 0;                            // Local Z in [0 .. depth-1]
    BlockType block = BlockType::Concrete;// Air = remove wall / open space; solid = paint wall/pillar/floor
    bool fullHeight = true;               // True: floorY..ceilingY-1, False: waist-high (1m)
    bool isFloor = false;                 // True: paints the floor voxel at (floorY - 1) instead of wall
};

// Modular generation tile type (Code-First: binds optional C++ carverId)
struct TileTypeDef {
    std::string id;
    std::string name;
    TileCategory category = TileCategory::Room;
    int width = 4;         // Size along X (meters)
    int depth = 4;         // Size along Z (meters)
    int baseFloorY = 1;    // Default walkable floor Y
    int baseCeilingY = 5;  // Default ceiling Y
    float spawnWeight = 1.0f;
    bool allowRotation = true;
    std::string carverId = "box_room"; // Code-first C++ carver in TileCarverRegistry
    std::vector<TilePort> ports;
    std::vector<TileVariantDef> variants;
    std::vector<TilePropSpawnDef> props;
    std::vector<TileCellOverride> customCells;
    std::vector<TileWallBoxDef> customBoxes;
    std::vector<Vec3> suppressedCarverCenters; // Tile-local centers of carver props converted/deleted in editor
};

// Pairwise tile-to-tile adjacency & interaction rule
struct TileInteractionRule {
    std::string tileTypeA = "*"; // "*" matches any tile type
    std::string portTagA  = "*"; // "*" matches any port tag
    std::string tileTypeB = "*";
    std::string portTagB  = "*";
    bool allowed = true;
    float weightMultiplier = 1.0f;
    int minDistanceBetween = 0;  // Minimum graph hops between same tileTypeB
    float doorSpawnChance = 0.0f;
    float lockedDoorChance = 0.0f;
};

// Named custom loot table compatible with LootSourceTable
struct CustomLootTableDef {
    std::string id = "crate_default";
    std::string name = "Default Crate";
    float spawnChance = 0.48f;
    int maxItems = 2;
    std::array<float, ITEM_TYPE_COUNT> weights = {
        0.02f, 0.21f, 0.28f, 0.23f, 0.10f, 0.01f, 0.01f,
        0.06f, 0.03f, 0.0f,  0.0f,  0.0f,  0.0f,  0.0f, 0.05f
    };

    LootSourceTable toLootSourceTable() const {
        LootSourceTable t;
        t.spawnChance = spawnChance;
        t.maxItems = maxItems;
        t.weights = weights;
        return t;
    }
};

// Hand-painted / stamped room placement authored in the 2D World Map Editor.
// Placed first during ModularTileGenerator::generate and seamlessly extended via open ports!
struct PinnedTilePlacement {
    std::string tileTypeId;
    int worldX = 0;
    int worldZ = 0;
    int floorY = 1;
    int ceilingY = 5;    // <= floorY uses tile's default height
    int rotation90 = 0;  // 0, 1, 2, 3 (CW)
};

// Complete serializable & code-first world generation tileset configuration
struct TileSetConfig {
    std::string name = "MEGA Default Tileset";
    int version = 1;
    uint64_t defaultSeed = 0x4D4547410001ULL;
    int targetTileCount = 36;
    std::string rootTileId = "starter_hub";
    std::string regionGeneratorId = ""; // Optional macro-region generator (e.g. "downtown_macro")
    std::vector<TileTypeDef> tiles;
    std::vector<TileInteractionRule> interactions;
    std::vector<CustomLootTableDef> lootTables;
    std::vector<PinnedTilePlacement> pinnedTiles;
    BiomeFlowGraph flowGraph;

    const TileTypeDef* findTile(const std::string& id) const;
    const CustomLootTableDef* findLootTable(const std::string& id) const;
};

// Context passed to code-first C++ TileCarverFn callbacks
struct TileCarveContext {
    const TileTypeDef& tile;
    const TileVariantDef& variant;
    int worldX = 0;
    int worldZ = 0;
    int sizeX = 4;      // Effective X size after rotation
    int sizeZ = 4;      // Effective Z size after rotation
    int floorY = 1;
    int ceilingY = 5;
    int rotation90 = 0; // 0, 1, 2, 3 (CW)
    int regX = 0;       // Streaming region X owner for emitted props
    int regZ = 0;       // Streaming region Z owner for emitted props
};

using TileCarverFn = std::function<void(WorldGrid&, const TileCarveContext&, Rng&)>;

// Universal post-carver override applier (customCells floor/wall + customBoxes + variant extraBoxes)
void applyTileOverrides(WorldGrid& world, const TileCarveContext& ctx, bool carvePorts = true);

// Code-first C++ carver registry (extensible by developers and agents in C++)
class TileCarverRegistry {
public:
    static TileCarverRegistry& instance();

    void registerCarver(const std::string& id, TileCarverFn fn);
    const TileCarverFn* find(const std::string& id) const;
    std::vector<std::string> listIds() const;

private:
    TileCarverRegistry();
    std::unordered_map<std::string, TileCarverFn> carvers_;
};

// String conversion helpers for UI & JSON
const char* portSideName(PortSide s);
const char* tileCategoryName(TileCategory c);
const char* tilePropKindName(TilePropKind k);
const char* propAnchorName(PropAnchor a);
const char* tileBoxKindName(TileBoxKind k);
const char* tileBoxShapeName(TileBoxShape s);
const char* blockTypeName(BlockType b);
const char* itemTypeName(ItemType t);

// Built-in default code-first tilesets & validation/serialization
void registerUtilityAndSewerCarvers();
TileSetConfig createDefaultTileSetConfig();
TileSetConfig createUtilityComplexTileSetConfig();
TileSetConfig createSewerTileSetConfig();
TileSetConfig createDowntownTileSetConfig();
std::vector<std::string> validateTileSetConfig(const TileSetConfig& cfg);
bool saveTileSetToJson(const std::string& path, const TileSetConfig& cfg, std::string* outError = nullptr);
bool loadTileSetFromJson(const std::string& path, TileSetConfig& out, std::string* outError = nullptr);
bool exportTileSetToCpp(const std::string& path, const TileSetConfig& cfg, std::string* outError = nullptr);

} // namespace mega
