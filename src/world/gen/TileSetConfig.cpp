#include "world/gen/TileSetConfig.hpp"
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <nlohmann/json.hpp>
#include <set>
#include <sstream>

namespace mega {

using json = nlohmann::json;

namespace {

void carveBoxRoom(WorldGrid& world, const TileCarveContext& ctx, Rng& /*rng*/) {
    int x0 = ctx.worldX;
    int z0 = ctx.worldZ;
    int x1 = x0 + ctx.sizeX - 1;
    int z1 = z0 + ctx.sizeZ - 1;
    int fy = ctx.floorY;
    int cy = std::max(fy + 2, ctx.ceilingY);

    // Outer shell: floor (fy-1), ceiling (cy), perimeter walls
    for (int x = x0; x <= x1; ++x) {
        for (int z = z0; z <= z1; ++z) {
            bool isWall = (x == x0 || x == x1 || z == z0 || z == z1);
            world.setBlock(x, fy - 1, z, ctx.variant.floorBlock);
            world.setBlock(x, cy, z, ctx.variant.ceilingBlock);

            for (int y = fy; y < cy; ++y) {
                if (isWall) {
                    bool windowBand = ctx.variant.hasWindows && (y == fy + 1) &&
                                      !((x == x0 || x == x1) && (z == z0 || z == z1));
                    BlockType b = windowBand ? BlockType::Glass
                                             : (y == fy ? ctx.variant.trimBlock : ctx.variant.wallBlock);
                    world.setBlock(x, y, z, b);
                } else {
                    world.setBlock(x, y, z, BlockType::Air);
                }
            }
        }
    }

    // Optional interior pillars for larger rooms
    if (ctx.variant.hasPillars && ctx.sizeX >= 6 && ctx.sizeZ >= 6) {
        int px[2] = {x0 + 2, x1 - 2};
        int pz[2] = {z0 + 2, z1 - 2};
        for (int ix = 0; ix < 2; ++ix) {
            for (int iz = 0; iz < 2; ++iz) {
                for (int y = fy; y < cy; ++y) {
                    world.setBlock(px[ix], y, pz[iz], ctx.variant.trimBlock);
                }
            }
        }
    }

    // Optional central drainage channel
    if (ctx.variant.hasDrainageChannel && ctx.sizeX >= 4 && ctx.sizeZ >= 4) {
        bool alongX = (ctx.sizeX >= ctx.sizeZ);
        if (alongX) {
            int midZ = (z0 + z1) / 2;
            for (int x = x0 + 1; x <= x1 - 1; ++x) {
                world.setBlock(x, fy - 1, midZ, BlockType::SewerWater);
                world.setBlock(x, fy - 2, midZ, BlockType::SewerBrick);
            }
        } else {
            int midX = (x0 + x1) / 2;
            for (int z = z0 + 1; z <= z1 - 1; ++z) {
                world.setBlock(midX, fy - 1, z, BlockType::SewerWater);
                world.setBlock(midX, fy - 2, z, BlockType::SewerBrick);
            }
        }
    }

    // Apply custom wall / opening overrides painted in the Tile Editor (rotated with tile)
    for (const auto& ov : ctx.tile.customCells) {
        if (ov.x < 0 || ov.x >= ctx.tile.width || ov.z < 0 || ov.z >= ctx.tile.depth) continue;
        int rx = ov.x;
        int rz = ov.z;
        int curW = ctx.tile.width;
        int curD = ctx.tile.depth;
        for (int r = 0; r < (ctx.rotation90 & 3); ++r) {
            int nx = curD - 1 - rz;
            int nz = rx;
            rx = nx;
            rz = nz;
            std::swap(curW, curD);
        }
        int wx = x0 + rx;
        int wz = z0 + rz;
        int topY = ov.fullHeight ? cy : std::min(cy, fy + 1);
        for (int y = fy; y < topY; ++y) {
            world.setBlock(wx, y, wz, ov.block);
        }
    }
}

void carveCorridorDrain(WorldGrid& world, const TileCarveContext& ctx, Rng& rng) {
    TileVariantDef v = ctx.variant;
    v.hasDrainageChannel = true;
    TileCarveContext mod{ctx.tile, v, ctx.worldX, ctx.worldZ, ctx.sizeX, ctx.sizeZ,
                         ctx.floorY, ctx.ceilingY, ctx.rotation90};
    carveBoxRoom(world, mod, rng);
}

void carveHatchShaft(WorldGrid& world, const TileCarveContext& ctx, Rng& rng) {
    carveBoxRoom(world, ctx, rng);
    // Open a 1x1 central shaft floor/ceiling opening for Up/Down ports
    int mx = ctx.worldX + ctx.sizeX / 2;
    int mz = ctx.worldZ + ctx.sizeZ / 2;
    for (const auto& p : ctx.tile.ports) {
        if (p.side == PortSide::Down) {
            world.setBlock(mx, ctx.floorY - 1, mz, BlockType::Air);
        } else if (p.side == PortSide::Up) {
            world.setBlock(mx, std::max(ctx.floorY + 2, ctx.ceilingY), mz, BlockType::Air);
        }
    }
}

void carveAtriumHall(WorldGrid& world, const TileCarveContext& ctx, Rng& rng) {
    TileVariantDef v = ctx.variant;
    v.hasPillars = true;
    TileCarveContext mod{ctx.tile, v, ctx.worldX, ctx.worldZ, ctx.sizeX, ctx.sizeZ,
                         ctx.floorY, ctx.ceilingY + 2, ctx.rotation90};
    carveBoxRoom(world, mod, rng);
}

} // namespace

TileCarverRegistry::TileCarverRegistry() {
    registerCarver("box_room", carveBoxRoom);
    registerCarver("corridor_drain", carveCorridorDrain);
    registerCarver("hatch_shaft", carveHatchShaft);
    registerCarver("atrium_hall", carveAtriumHall);
}

TileCarverRegistry& TileCarverRegistry::instance() {
    static TileCarverRegistry reg;
    return reg;
}

void TileCarverRegistry::registerCarver(const std::string& id, TileCarverFn fn) {
    carvers_[id] = std::move(fn);
}

const TileCarverFn* TileCarverRegistry::find(const std::string& id) const {
    auto it = carvers_.find(id);
    return (it != carvers_.end()) ? &it->second : nullptr;
}

std::vector<std::string> TileCarverRegistry::listIds() const {
    std::vector<std::string> ids;
    ids.reserve(carvers_.size());
    for (const auto& kv : carvers_) ids.push_back(kv.first);
    std::sort(ids.begin(), ids.end());
    return ids;
}

const TileTypeDef* TileSetConfig::findTile(const std::string& id) const {
    for (const auto& t : tiles) {
        if (t.id == id) return &t;
    }
    return nullptr;
}

const CustomLootTableDef* TileSetConfig::findLootTable(const std::string& id) const {
    for (const auto& l : lootTables) {
        if (l.id == id) return &l;
    }
    return nullptr;
}

const char* portSideName(PortSide s) {
    switch (s) {
        case PortSide::North: return "North";
        case PortSide::East:  return "East";
        case PortSide::South: return "South";
        case PortSide::West:  return "West";
        case PortSide::Up:    return "Up";
        case PortSide::Down:  return "Down";
    }
    return "North";
}

const char* tileCategoryName(TileCategory c) {
    switch (c) {
        case TileCategory::Corridor: return "Corridor";
        case TileCategory::Room:     return "Room";
        case TileCategory::Junction: return "Junction";
        case TileCategory::Shaft:    return "Shaft";
        case TileCategory::DeadEnd:  return "DeadEnd";
        case TileCategory::Custom:   return "Custom";
    }
    return "Room";
}

const char* tilePropKindName(TilePropKind k) {
    switch (k) {
        case TilePropKind::Crate:        return "Crate";
        case TilePropKind::Cabinet:      return "Cabinet";
        case TilePropKind::RareCabinet:  return "RareCabinet";
        case TilePropKind::ShelvingRack: return "ShelvingRack";
        case TilePropKind::Locker:       return "Locker";
        case TilePropKind::RoomDoor:     return "RoomDoor";
        case TilePropKind::Hatch:        return "Hatch";
        case TilePropKind::Ladder:       return "Ladder";
        case TilePropKind::RatBurrow:    return "RatBurrow";
        case TilePropKind::MossPatch:    return "MossPatch";
        case TilePropKind::Lamp:         return "Lamp";
    }
    return "Crate";
}

const char* propAnchorName(PropAnchor a) {
    switch (a) {
        case PropAnchor::Center:    return "Center";
        case PropAnchor::WallNorth: return "WallNorth";
        case PropAnchor::WallEast:  return "WallEast";
        case PropAnchor::WallSouth: return "WallSouth";
        case PropAnchor::WallWest:  return "WallWest";
        case PropAnchor::CornerNE:  return "CornerNE";
        case PropAnchor::CornerNW:  return "CornerNW";
        case PropAnchor::CornerSE:  return "CornerSE";
        case PropAnchor::CornerSW:  return "CornerSW";
    }
    return "Center";
}

const char* blockTypeName(BlockType b) {
    switch (b) {
        case BlockType::Air:              return "Air";
        case BlockType::Concrete:         return "Concrete";
        case BlockType::RustPlate:        return "RustPlate";
        case BlockType::HazardStripe:     return "HazardStripe";
        case BlockType::Grate:            return "Grate";
        case BlockType::TechPanel:        return "TechPanel";
        case BlockType::ReactorGlow:      return "ReactorGlow";
        case BlockType::DarkSteel:        return "DarkSteel";
        case BlockType::BioWall:          return "BioWall";
        case BlockType::SewerBrick:       return "SewerBrick";
        case BlockType::SewerFloor:       return "SewerFloor";
        case BlockType::SewerWater:       return "SewerWater";
        case BlockType::SewerLamp:        return "SewerLamp";
        case BlockType::Glass:            return "Glass";
        case BlockType::GreyTile:         return "GreyTile";
        case BlockType::WhiteTile:        return "WhiteTile";
        case BlockType::GreenPaint:       return "GreenPaint";
        case BlockType::WhitePaint:       return "WhitePaint";
        case BlockType::BlackWhiteMosaic: return "BlackWhiteMosaic";
        case BlockType::RedLeather:       return "RedLeather";
        case BlockType::Granite:          return "Granite";
        case BlockType::WoodWarm:         return "WoodWarm";
        case BlockType::WallClock:        return "WallClock";
        case BlockType::PortraitLenin:    return "PortraitLenin";
        case BlockType::CafeMenuBoard:    return "CafeMenuBoard";
        case BlockType::GroceryGoods:     return "GroceryGoods";
        case BlockType::BakeryGoods:      return "BakeryGoods";
        case BlockType::WarmBulb:         return "WarmBulb";
        default:                          return "Concrete";
    }
}

const char* itemTypeName(ItemType t) {
    switch (t) {
        case ItemType::Flashlight: return "Flashlight";
        case ItemType::Battery:    return "Battery";
        case ItemType::Food:       return "Food";
        case ItemType::Water:      return "Water";
        case ItemType::Lockpick:   return "Lockpick";
        case ItemType::Broom:      return "Broom";
        case ItemType::Mop:        return "Mop";
        case ItemType::Tape:       return "Tape";
        case ItemType::Knife:      return "Knife";
        case ItemType::Stick:      return "Stick";
        case ItemType::Spear:      return "Spear";
        case ItemType::Moss:       return "Moss";
        case ItemType::RatCarcass: return "RatCarcass";
        case ItemType::RatMeat:    return "RatMeat";
    }
    return "Food";
}

TileSetConfig createDefaultTileSetConfig() {
    TileSetConfig cfg;
    cfg.name = "MEGA Utility & Sewer Modular Set";
    cfg.version = 1;
    cfg.defaultSeed = 0x4D4547410001ULL;
    cfg.targetTileCount = 32;
    cfg.rootTileId = "starter_hub";

    // Default loot tables
    cfg.lootTables = {
        {"crate_default", "Wooden Crate", 0.50f, 2,
         {0.02f, 0.22f, 0.30f, 0.24f, 0.11f, 0.01f, 0.01f, 0.06f, 0.03f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f}},
        {"cabinet_standard", "Metal Cabinet", 0.68f, 2,
         {0.08f, 0.26f, 0.18f, 0.18f, 0.15f, 0.02f, 0.02f, 0.06f, 0.05f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f}},
        {"rare_cabinet", "Rare Supply Cabinet", 0.88f, 3,
         {0.06f, 0.14f, 0.10f, 0.10f, 0.12f, 0.12f, 0.12f, 0.12f, 0.12f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f}},
        {"locker_corridor", "Corridor Locker", 0.30f, 1,
         {0.02f, 0.18f, 0.14f, 0.16f, 0.36f, 0.03f, 0.03f, 0.05f, 0.03f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f}}
    };

    // 1. Starter Hub (6x6, 4-way)
    TileTypeDef hub;
    hub.id = "starter_hub";
    hub.name = "Starter Hub";
    hub.category = TileCategory::Junction;
    hub.width = 6;
    hub.depth = 6;
    hub.baseFloorY = 1;
    hub.baseCeilingY = 5;
    hub.spawnWeight = 0.4f;
    hub.carverId = "box_room";
    hub.ports = {
        {PortSide::North, 2, 0, 0, 2, 3, "corridor_3m", false},
        {PortSide::East,  2, 0, 0, 2, 3, "corridor_3m", false},
        {PortSide::South, 2, 0, 0, 2, 3, "corridor_3m", false},
        {PortSide::West,  2, 0, 0, 2, 3, "corridor_3m", false}
    };
    hub.variants = {
        {"concrete_clean", "Clean Utility", 1.0f, BlockType::Concrete, BlockType::TechPanel, BlockType::DarkSteel, BlockType::RustPlate, 0, false, false, false}
    };
    hub.props = {
        {TilePropKind::Lamp, PropAnchor::Center, {0.0f, 3.6f, 0.0f}, 1.0f, 1, 1, ""},
        {TilePropKind::Crate, PropAnchor::CornerNW, {0.8f, 0.0f, 0.8f}, 0.85f, 1, 1, "crate_default"}
    };
    cfg.tiles.push_back(hub);

    // 2. Straight Corridor (4x8)
    TileTypeDef corr;
    corr.id = "corridor_straight";
    corr.name = "Straight Corridor";
    corr.category = TileCategory::Corridor;
    corr.width = 4;
    corr.depth = 8;
    corr.baseFloorY = 1;
    corr.baseCeilingY = 5;
    corr.spawnWeight = 2.5f;
    corr.carverId = "box_room";
    corr.ports = {
        {PortSide::North, 1, 0, 0, 2, 3, "corridor_3m", false},
        {PortSide::South, 1, 0, 0, 2, 3, "corridor_3m", false}
    };
    corr.variants = {
        {"standard", "Concrete Corridor", 0.7f, BlockType::Concrete, BlockType::TechPanel, BlockType::DarkSteel, BlockType::RustPlate, 0, false, false, false},
        {"rusted", "Rusted Serviceway", 0.3f, BlockType::RustPlate, BlockType::Grate, BlockType::DarkSteel, BlockType::HazardStripe, 0, false, false, false}
    };
    corr.props = {
        {TilePropKind::Lamp, PropAnchor::Center, {0.0f, 3.6f, 0.0f}, 0.9f, 1, 1, ""},
        {TilePropKind::Locker, PropAnchor::WallWest, {0.6f, 0.0f, 0.0f}, 0.45f, 1, 1, "locker_corridor"},
        {TilePropKind::RatBurrow, PropAnchor::WallEast, {-0.1f, 0.0f, 0.0f}, 0.25f, 1, 1, ""}
    };
    cfg.tiles.push_back(corr);

    // 3. T-Junction (6x6)
    TileTypeDef tjunc;
    tjunc.id = "junction_t";
    tjunc.name = "T-Junction";
    tjunc.category = TileCategory::Junction;
    tjunc.width = 6;
    tjunc.depth = 6;
    tjunc.baseFloorY = 1;
    tjunc.baseCeilingY = 5;
    tjunc.spawnWeight = 1.4f;
    tjunc.carverId = "box_room";
    tjunc.ports = {
        {PortSide::North, 2, 0, 0, 2, 3, "corridor_3m", false},
        {PortSide::East,  2, 0, 0, 2, 3, "corridor_3m", false},
        {PortSide::West,  2, 0, 0, 2, 3, "corridor_3m", false}
    };
    tjunc.variants = {
        {"standard", "Concrete Junction", 1.0f, BlockType::Concrete, BlockType::TechPanel, BlockType::DarkSteel, BlockType::RustPlate, 0, false, false, false}
    };
    tjunc.props = {
        {TilePropKind::Lamp, PropAnchor::Center, {0.0f, 3.6f, 0.0f}, 1.0f, 1, 1, ""},
        {TilePropKind::Cabinet, PropAnchor::WallSouth, {0.0f, 0.0f, -0.7f}, 0.55f, 1, 1, "cabinet_standard"}
    };
    cfg.tiles.push_back(tjunc);

    // 4. Rare Supply Dead-End Room (5x6)
    TileTypeDef rare;
    rare.id = "rare_supply_room";
    rare.name = "Rare Supply Room";
    rare.category = TileCategory::DeadEnd;
    rare.width = 5;
    rare.depth = 6;
    rare.baseFloorY = 1;
    rare.baseCeilingY = 5;
    rare.spawnWeight = 0.7f;
    rare.carverId = "box_room";
    rare.ports = {
        {PortSide::South, 1, 0, 0, 2, 3, "corridor_3m", true}
    };
    rare.variants = {
        {"reinforced", "Reinforced Vault", 1.0f, BlockType::DarkSteel, BlockType::TechPanel, BlockType::DarkSteel, BlockType::HazardStripe, 0, false, false, false}
    };
    rare.props = {
        {TilePropKind::RareCabinet, PropAnchor::WallNorth, {0.0f, 0.0f, 0.8f}, 1.0f, 1, 1, "rare_cabinet"},
        {TilePropKind::Crate, PropAnchor::CornerSE, {-0.8f, 0.0f, -0.8f}, 0.7f, 1, 1, "crate_default"},
        {TilePropKind::Lamp, PropAnchor::Center, {0.0f, 3.6f, 0.0f}, 1.0f, 1, 1, ""}
    };
    cfg.tiles.push_back(rare);

    // 5. Vertical Hatch Shaft Room (5x5, has Down 3D port!)
    TileTypeDef hatch;
    hatch.id = "hatch_shaft_room";
    hatch.name = "Sewer Hatch Room";
    hatch.category = TileCategory::Shaft;
    hatch.width = 5;
    hatch.depth = 5;
    hatch.baseFloorY = 1;
    hatch.baseCeilingY = 5;
    hatch.spawnWeight = 0.55f;
    hatch.carverId = "hatch_shaft";
    hatch.ports = {
        {PortSide::South, 1, 0, 0, 2, 3, "corridor_3m", false},
        {PortSide::Down,  2, 2, 0, 1, 1, "hatch_shaft", false}
    };
    hatch.variants = {
        {"shaft_std", "Steel Hatch Room", 1.0f, BlockType::Concrete, BlockType::Grate, BlockType::DarkSteel, BlockType::HazardStripe, 0, false, false, false}
    };
    hatch.props = {
        {TilePropKind::Hatch, PropAnchor::Center, {0.0f, 0.0f, 0.0f}, 1.0f, 1, 1, ""},
        {TilePropKind::Ladder, PropAnchor::Center, {0.0f, 0.0f, 0.0f}, 1.0f, 1, 1, ""}
    };
    cfg.tiles.push_back(hatch);

    // 6. Lower Sewer Drain Tunnel (5x8, connects via Up 3D port & sewer_drain horizontal ports)
    TileTypeDef sewer;
    sewer.id = "sewer_tunnel";
    sewer.name = "Sewer Drain Tunnel";
    sewer.category = TileCategory::Corridor;
    sewer.width = 5;
    sewer.depth = 8;
    sewer.baseFloorY = -5;
    sewer.baseCeilingY = -1;
    sewer.spawnWeight = 1.2f;
    sewer.carverId = "corridor_drain";
    sewer.ports = {
        {PortSide::Up,    2, 4, 4, 1, 1, "hatch_shaft", false},
        {PortSide::North, 1, 0, 0, 3, 3, "sewer_drain", false},
        {PortSide::South, 1, 0, 0, 3, 3, "sewer_drain", false}
    };
    sewer.variants = {
        {"wet_brick", "Damp Sewer Masonry", 1.0f, BlockType::SewerBrick, BlockType::SewerFloor, BlockType::Concrete, BlockType::RustPlate, 0, true, false, false}
    };
    sewer.props = {
        {TilePropKind::MossPatch, PropAnchor::WallWest, {0.05f, 1.2f, 0.0f}, 0.75f, 1, 2, ""},
        {TilePropKind::RatBurrow, PropAnchor::WallEast, {-0.05f, 0.0f, 0.0f}, 0.5f, 1, 1, ""}
    };
    cfg.tiles.push_back(sewer);

    // Default interaction rules
    cfg.interactions = {
        {"*", "corridor_3m", "*", "corridor_3m", true, 1.0f, 0, 0.15f, 0.05f},
        {"*", "corridor_3m", "rare_supply_room", "corridor_3m", true, 0.8f, 3, 0.95f, 0.65f},
        {"hatch_shaft_room", "hatch_shaft", "sewer_tunnel", "hatch_shaft", true, 2.0f, 2, 0.0f, 0.0f},
        {"sewer_tunnel", "sewer_drain", "sewer_tunnel", "sewer_drain", true, 1.2f, 0, 0.10f, 0.0f},
        {"rare_supply_room", "*", "rare_supply_room", "*", false, 0.0f, 4, 0.0f, 0.0f}
    };

    return cfg;
}

std::vector<std::string> validateTileSetConfig(const TileSetConfig& cfg) {
    std::vector<std::string> errors;
    if (cfg.tiles.empty()) {
        errors.push_back("TileSetConfig has no tile types.");
    }
    std::set<std::string> tileIds;
    for (const auto& t : cfg.tiles) {
        if (t.id.empty()) errors.push_back("A tile type has an empty id.");
        if (!tileIds.insert(t.id).second) {
            errors.push_back("Duplicate tile id: " + t.id);
        }
        if (t.width < 3 || t.depth < 3) {
            errors.push_back("Tile '" + t.id + "' dimensions must be at least 3x3.");
        }
        if (t.baseCeilingY <= t.baseFloorY + 1) {
            errors.push_back("Tile '" + t.id + "' ceilingY must be >= floorY + 2.");
        }
        if (t.spawnWeight < 0.0f) {
            errors.push_back("Tile '" + t.id + "' has negative spawnWeight.");
        }
        if (!TileCarverRegistry::instance().find(t.carverId)) {
            errors.push_back("Tile '" + t.id + "' references unknown carverId: " + t.carverId);
        }
        if (t.variants.empty()) {
            errors.push_back("Tile '" + t.id + "' has no variants.");
        }
        for (const auto& v : t.variants) {
            if (v.weight < 0.0f) {
                errors.push_back("Tile '" + t.id + "' variant '" + v.id + "' has negative weight.");
            }
        }
        for (const auto& p : t.props) {
            if (!p.lootTableId.empty() && !cfg.findLootTable(p.lootTableId)) {
                errors.push_back("Tile '" + t.id + "' prop references unknown lootTableId: " + p.lootTableId);
            }
        }
    }
    if (!cfg.rootTileId.empty() && tileIds.count(cfg.rootTileId) == 0) {
        errors.push_back("rootTileId '" + cfg.rootTileId + "' does not exist in tiles.");
    }
    for (const auto& lt : cfg.lootTables) {
        if (lt.id.empty()) errors.push_back("A loot table has an empty id.");
        for (float w : lt.weights) {
            if (w < 0.0f) {
                errors.push_back("Loot table '" + lt.id + "' has negative item weight.");
                break;
            }
        }
    }
    return errors;
}

bool saveTileSetToJson(const std::string& path, const TileSetConfig& cfg, std::string* outError) {
    try {
        json j;
        j["name"] = cfg.name;
        j["version"] = cfg.version;
        j["defaultSeed"] = cfg.defaultSeed;
        j["targetTileCount"] = cfg.targetTileCount;
        j["rootTileId"] = cfg.rootTileId;

        json jLoot = json::array();
        for (const auto& lt : cfg.lootTables) {
            json entry;
            entry["id"] = lt.id;
            entry["name"] = lt.name;
            entry["spawnChance"] = lt.spawnChance;
            entry["maxItems"] = lt.maxItems;
            entry["weights"] = lt.weights;
            jLoot.push_back(entry);
        }
        j["lootTables"] = jLoot;

        json jTiles = json::array();
        for (const auto& t : cfg.tiles) {
            json jt;
            jt["id"] = t.id;
            jt["name"] = t.name;
            jt["category"] = static_cast<int>(t.category);
            jt["width"] = t.width;
            jt["depth"] = t.depth;
            jt["baseFloorY"] = t.baseFloorY;
            jt["baseCeilingY"] = t.baseCeilingY;
            jt["spawnWeight"] = t.spawnWeight;
            jt["allowRotation"] = t.allowRotation;
            jt["carverId"] = t.carverId;

            json jPorts = json::array();
            for (const auto& p : t.ports) {
                jPorts.push_back({
                    {"side", static_cast<int>(p.side)},
                    {"offsetAlong", p.offsetAlong},
                    {"offsetDepth", p.offsetDepth},
                    {"localY", p.localY},
                    {"width", p.width},
                    {"height", p.height},
                    {"portTag", p.portTag},
                    {"required", p.required}
                });
            }
            jt["ports"] = jPorts;

            json jVars = json::array();
            for (const auto& v : t.variants) {
                jVars.push_back({
                    {"id", v.id},
                    {"name", v.name},
                    {"weight", v.weight},
                    {"wallBlock", static_cast<int>(v.wallBlock)},
                    {"floorBlock", static_cast<int>(v.floorBlock)},
                    {"ceilingBlock", static_cast<int>(v.ceilingBlock)},
                    {"trimBlock", static_cast<int>(v.trimBlock)},
                    {"heightDelta", v.heightDelta},
                    {"hasDrainageChannel", v.hasDrainageChannel},
                    {"hasPillars", v.hasPillars},
                    {"hasWindows", v.hasWindows}
                });
            }
            jt["variants"] = jVars;

            json jProps = json::array();
            for (const auto& pr : t.props) {
                jProps.push_back({
                    {"kind", static_cast<int>(pr.kind)},
                    {"anchor", static_cast<int>(pr.anchor)},
                    {"localOffset", {pr.localOffset.x, pr.localOffset.y, pr.localOffset.z}},
                    {"spawnChance", pr.spawnChance},
                    {"minCount", pr.minCount},
                    {"maxCount", pr.maxCount},
                    {"lootTableId", pr.lootTableId},
                    {"useExactPos", pr.useExactPos},
                    {"exactPos", {pr.exactPos.x, pr.exactPos.y, pr.exactPos.z}},
                    {"yawDeg", pr.yawDeg}
                });
            }
            jt["props"] = jProps;

            json jCells = json::array();
            for (const auto& ov : t.customCells) {
                jCells.push_back({
                    {"x", ov.x},
                    {"z", ov.z},
                    {"block", static_cast<int>(ov.block)},
                    {"fullHeight", ov.fullHeight}
                });
            }
            jt["customCells"] = jCells;
            jTiles.push_back(jt);
        }
        j["tiles"] = jTiles;

        json jRules = json::array();
        for (const auto& r : cfg.interactions) {
            jRules.push_back({
                {"tileTypeA", r.tileTypeA},
                {"portTagA", r.portTagA},
                {"tileTypeB", r.tileTypeB},
                {"portTagB", r.portTagB},
                {"allowed", r.allowed},
                {"weightMultiplier", r.weightMultiplier},
                {"minDistanceBetween", r.minDistanceBetween},
                {"doorSpawnChance", r.doorSpawnChance},
                {"lockedDoorChance", r.lockedDoorChance}
            });
        }
        j["interactions"] = jRules;

        std::ofstream out(path);
        if (!out) {
            if (outError) *outError = "Cannot open file for writing: " + path;
            return false;
        }
        out << j.dump(2) << '\n';
        return true;
    } catch (const std::exception& e) {
        if (outError) *outError = e.what();
        return false;
    }
}

bool loadTileSetFromJson(const std::string& path, TileSetConfig& out, std::string* outError) {
    try {
        std::ifstream in(path);
        if (!in) {
            if (outError) *outError = "Cannot open file for reading: " + path;
            return false;
        }
        json j;
        in >> j;

        TileSetConfig cfg;
        cfg.name = j.value("name", cfg.name);
        cfg.version = j.value("version", 1);
        cfg.defaultSeed = j.value("defaultSeed", cfg.defaultSeed);
        cfg.targetTileCount = j.value("targetTileCount", 32);
        cfg.rootTileId = j.value("rootTileId", "");

        if (j.contains("lootTables") && j["lootTables"].is_array()) {
            for (const auto& entry : j["lootTables"]) {
                CustomLootTableDef lt;
                lt.id = entry.value("id", "");
                lt.name = entry.value("name", lt.id);
                lt.spawnChance = entry.value("spawnChance", 0.5f);
                lt.maxItems = entry.value("maxItems", 2);
                if (entry.contains("weights") && entry["weights"].is_array()) {
                    const auto& arr = entry["weights"];
                    for (size_t i = 0; i < std::min(arr.size(), lt.weights.size()); ++i) {
                        lt.weights[i] = arr[i].get<float>();
                    }
                }
                cfg.lootTables.push_back(lt);
            }
        }

        if (j.contains("tiles") && j["tiles"].is_array()) {
            for (const auto& jt : j["tiles"]) {
                TileTypeDef t;
                t.id = jt.value("id", "");
                t.name = jt.value("name", t.id);
                t.category = static_cast<TileCategory>(jt.value("category", 1));
                t.width = jt.value("width", 4);
                t.depth = jt.value("depth", 4);
                t.baseFloorY = jt.value("baseFloorY", 1);
                t.baseCeilingY = jt.value("baseCeilingY", 5);
                t.spawnWeight = jt.value("spawnWeight", 1.0f);
                t.allowRotation = jt.value("allowRotation", true);
                t.carverId = jt.value("carverId", "box_room");

                if (jt.contains("ports") && jt["ports"].is_array()) {
                    for (const auto& jp : jt["ports"]) {
                        TilePort p;
                        p.side = static_cast<PortSide>(jp.value("side", 0));
                        p.offsetAlong = jp.value("offsetAlong", 1);
                        p.offsetDepth = jp.value("offsetDepth", 1);
                        p.localY = jp.value("localY", 0);
                        p.width = jp.value("width", 2);
                        p.height = jp.value("height", 3);
                        p.portTag = jp.value("portTag", "corridor_3m");
                        p.required = jp.value("required", false);
                        t.ports.push_back(p);
                    }
                }
                if (jt.contains("variants") && jt["variants"].is_array()) {
                    for (const auto& jv : jt["variants"]) {
                        TileVariantDef v;
                        v.id = jv.value("id", "default");
                        v.name = jv.value("name", v.id);
                        v.weight = jv.value("weight", 1.0f);
                        v.wallBlock = static_cast<BlockType>(jv.value("wallBlock", 1));
                        v.floorBlock = static_cast<BlockType>(jv.value("floorBlock", 5));
                        v.ceilingBlock = static_cast<BlockType>(jv.value("ceilingBlock", 7));
                        v.trimBlock = static_cast<BlockType>(jv.value("trimBlock", 2));
                        v.heightDelta = jv.value("heightDelta", 0);
                        v.hasDrainageChannel = jv.value("hasDrainageChannel", false);
                        v.hasPillars = jv.value("hasPillars", false);
                        v.hasWindows = jv.value("hasWindows", false);
                        t.variants.push_back(v);
                    }
                }
                if (jt.contains("props") && jt["props"].is_array()) {
                    for (const auto& jpr : jt["props"]) {
                        TilePropSpawnDef pr;
                        pr.kind = static_cast<TilePropKind>(jpr.value("kind", 0));
                        pr.anchor = static_cast<PropAnchor>(jpr.value("anchor", 0));
                        if (jpr.contains("localOffset") && jpr["localOffset"].is_array() && jpr["localOffset"].size() == 3) {
                            pr.localOffset = {
                                jpr["localOffset"][0].get<float>(),
                                jpr["localOffset"][1].get<float>(),
                                jpr["localOffset"][2].get<float>()
                            };
                        }
                        pr.spawnChance = jpr.value("spawnChance", 0.5f);
                        pr.minCount = jpr.value("minCount", 1);
                        pr.maxCount = jpr.value("maxCount", 1);
                        pr.lootTableId = jpr.value("lootTableId", "");
                        pr.useExactPos = jpr.value("useExactPos", false);
                        if (jpr.contains("exactPos") && jpr["exactPos"].is_array() && jpr["exactPos"].size() == 3) {
                            pr.exactPos = {
                                jpr["exactPos"][0].get<float>(),
                                jpr["exactPos"][1].get<float>(),
                                jpr["exactPos"][2].get<float>()
                            };
                        }
                        pr.yawDeg = jpr.value("yawDeg", 0.0f);
                        t.props.push_back(pr);
                    }
                }
                if (jt.contains("customCells") && jt["customCells"].is_array()) {
                    for (const auto& jc : jt["customCells"]) {
                        TileCellOverride ov;
                        ov.x = jc.value("x", 0);
                        ov.z = jc.value("z", 0);
                        ov.block = static_cast<BlockType>(jc.value("block", 1));
                        ov.fullHeight = jc.value("fullHeight", true);
                        t.customCells.push_back(ov);
                    }
                }
                cfg.tiles.push_back(t);
            }
        }

        if (j.contains("interactions") && j["interactions"].is_array()) {
            for (const auto& jr : j["interactions"]) {
                TileInteractionRule r;
                r.tileTypeA = jr.value("tileTypeA", "*");
                r.portTagA = jr.value("portTagA", "*");
                r.tileTypeB = jr.value("tileTypeB", "*");
                r.portTagB = jr.value("portTagB", "*");
                r.allowed = jr.value("allowed", true);
                r.weightMultiplier = jr.value("weightMultiplier", 1.0f);
                r.minDistanceBetween = jr.value("minDistanceBetween", 0);
                r.doorSpawnChance = jr.value("doorSpawnChance", 0.0f);
                r.lockedDoorChance = jr.value("lockedDoorChance", 0.0f);
                cfg.interactions.push_back(r);
            }
        }

        out = std::move(cfg);
        return true;
    } catch (const std::exception& e) {
        if (outError) *outError = e.what();
        return false;
    }
}

bool exportTileSetToCpp(const std::string& path, const TileSetConfig& cfg, std::string* outError) {
    std::ofstream out(path);
    if (!out) {
        if (outError) *outError = "Cannot open C++ export path: " + path;
        return false;
    }

    out << "// Auto-generated by mega_editor (Code-First TileSetConfig)\n";
    out << "#include \"world/gen/TileSetConfig.hpp\"\n\n";
    out << "namespace mega {\n\n";
    out << "TileSetConfig createExportedTileSetConfig() {\n";
    out << "    TileSetConfig cfg;\n";
    out << "    cfg.name = " << std::quoted(cfg.name) << ";\n";
    out << "    cfg.version = " << cfg.version << ";\n";
    out << "    cfg.defaultSeed = " << cfg.defaultSeed << "ULL;\n";
    out << "    cfg.targetTileCount = " << cfg.targetTileCount << ";\n";
    out << "    cfg.rootTileId = " << std::quoted(cfg.rootTileId) << ";\n\n";

    for (const auto& lt : cfg.lootTables) {
        out << "    cfg.lootTables.push_back({" << std::quoted(lt.id) << ", " << std::quoted(lt.name)
            << ", " << lt.spawnChance << "f, " << lt.maxItems << ", {";
        for (size_t i = 0; i < lt.weights.size(); ++i) {
            if (i > 0) out << ", ";
            out << lt.weights[i] << "f";
        }
        out << "}});\n";
    }
    out << "\n";

    for (size_t i = 0; i < cfg.tiles.size(); ++i) {
        const auto& t = cfg.tiles[i];
        out << "    {\n";
        out << "        TileTypeDef t;\n";
        out << "        t.id = " << std::quoted(t.id) << ";\n";
        out << "        t.name = " << std::quoted(t.name) << ";\n";
        out << "        t.category = static_cast<TileCategory>(" << static_cast<int>(t.category) << ");\n";
        out << "        t.width = " << t.width << "; t.depth = " << t.depth << ";\n";
        out << "        t.baseFloorY = " << t.baseFloorY << "; t.baseCeilingY = " << t.baseCeilingY << ";\n";
        out << "        t.spawnWeight = " << t.spawnWeight << "f;\n";
        out << "        t.allowRotation = " << (t.allowRotation ? "true" : "false") << ";\n";
        out << "        t.carverId = " << std::quoted(t.carverId) << ";\n";
        for (const auto& p : t.ports) {
            out << "        t.ports.push_back({static_cast<PortSide>(" << static_cast<int>(p.side)
                << "), " << p.offsetAlong << ", " << p.offsetDepth << ", " << p.localY
                << ", " << p.width << ", " << p.height << ", " << std::quoted(p.portTag)
                << ", " << (p.required ? "true" : "false") << "});\n";
        }
        for (const auto& v : t.variants) {
            out << "        t.variants.push_back({" << std::quoted(v.id) << ", " << std::quoted(v.name)
                << ", " << v.weight << "f, static_cast<BlockType>(" << static_cast<int>(v.wallBlock)
                << "), static_cast<BlockType>(" << static_cast<int>(v.floorBlock)
                << "), static_cast<BlockType>(" << static_cast<int>(v.ceilingBlock)
                << "), static_cast<BlockType>(" << static_cast<int>(v.trimBlock)
                << "), " << v.heightDelta
                << ", " << (v.hasDrainageChannel ? "true" : "false")
                << ", " << (v.hasPillars ? "true" : "false")
                << ", " << (v.hasWindows ? "true" : "false") << "});\n";
        }
        for (const auto& pr : t.props) {
            out << "        t.props.push_back({static_cast<TilePropKind>(" << static_cast<int>(pr.kind)
                << "), static_cast<PropAnchor>(" << static_cast<int>(pr.anchor)
                << "), {" << pr.localOffset.x << "f, " << pr.localOffset.y << "f, " << pr.localOffset.z << "f}, "
                << pr.spawnChance << "f, " << pr.minCount << ", " << pr.maxCount << ", "
                << std::quoted(pr.lootTableId) << ", " << (pr.useExactPos ? "true" : "false")
                << ", {" << pr.exactPos.x << "f, " << pr.exactPos.y << "f, " << pr.exactPos.z << "f}, "
                << pr.yawDeg << "f});\n";
        }
        for (const auto& ov : t.customCells) {
            out << "        t.customCells.push_back({" << ov.x << ", " << ov.z
                << ", static_cast<BlockType>(" << static_cast<int>(ov.block) << "), "
                << (ov.fullHeight ? "true" : "false") << "});\n";
        }
        out << "        cfg.tiles.push_back(std::move(t));\n";
        out << "    }\n";
    }
    out << "\n";

    for (const auto& r : cfg.interactions) {
        out << "    cfg.interactions.push_back({" << std::quoted(r.tileTypeA) << ", " << std::quoted(r.portTagA)
            << ", " << std::quoted(r.tileTypeB) << ", " << std::quoted(r.portTagB)
            << ", " << (r.allowed ? "true" : "false") << ", " << r.weightMultiplier << "f, "
            << r.minDistanceBetween << ", " << r.doorSpawnChance << "f, " << r.lockedDoorChance << "f});\n";
    }

    out << "    return cfg;\n";
    out << "}\n\n";
    out << "} // namespace mega\n";
    return true;
}

} // namespace mega
