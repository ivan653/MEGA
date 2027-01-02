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
}

void carveOpenGround(WorldGrid& world, const TileCarveContext& ctx, Rng& /*rng*/) {
    int x0 = ctx.worldX;
    int z0 = ctx.worldZ;
    int x1 = x0 + ctx.sizeX - 1;
    int z1 = z0 + ctx.sizeZ - 1;
    int fy = ctx.floorY;
    int cy = std::max(fy + 2, ctx.ceilingY);

    for (int x = x0; x <= x1; ++x) {
        for (int z = z0; z <= z1; ++z) {
            world.setBlock(x, fy - 1, z, ctx.variant.floorBlock);
            for (int y = fy; y <= cy; ++y) {
                world.setBlock(x, y, z, BlockType::Air);
            }
        }
    }
}

void applySingleBoxOverride(WorldGrid& world, const TileCarveContext& ctx, const TileWallBoxDef& boxDef) {
    int x0 = ctx.worldX;
    int z0 = ctx.worldZ;
    int fy = ctx.floorY;

    Vec3 p0 = boxDef.pos;
    Vec3 sz = {std::max(0.05f, boxDef.size.x),
               std::max(0.05f, boxDef.size.y),
               std::max(0.05f, boxDef.size.z)};

    // Apply box local yawDeg around its XZ center
    float yawRad = radians(boxDef.yawDeg);
    float c = std::abs(std::cos(yawRad));
    float s = std::abs(std::sin(yawRad));
    Vec3 center = p0 + sz * 0.5f;
    float rotSX = sz.x * c + sz.z * s;
    float rotSZ = sz.x * s + sz.z * c;
    Vec3 rp0{center.x - rotSX * 0.5f, p0.y, center.z - rotSZ * 0.5f};
    Vec3 rp1{center.x + rotSX * 0.5f, p0.y + sz.y, center.z + rotSZ * 0.5f};

    // Rotate [rp0, rp1] CW inside tile footprint
    float minX = rp0.x, maxX = rp1.x;
    float minZ = rp0.z, maxZ = rp1.z;
    float curW = static_cast<float>(ctx.tile.width);
    float curD = static_cast<float>(ctx.tile.depth);
    for (int r = 0; r < (ctx.rotation90 & 3); ++r) {
        float nMinX = curD - maxZ;
        float nMaxX = curD - minZ;
        float nMinZ = minX;
        float nMaxZ = maxX;
        minX = nMinX; maxX = nMaxX;
        minZ = nMinZ; maxZ = nMaxZ;
        std::swap(curW, curD);
    }

    AABB wb{
        {static_cast<float>(x0) + minX, static_cast<float>(fy) + rp0.y, static_cast<float>(z0) + minZ},
        {static_cast<float>(x0) + maxX, static_cast<float>(fy) + rp1.y, static_cast<float>(z0) + maxZ}
    };

    // Windows & cutouts carve intersecting voxel cells so you can see/walk through
    if (boxDef.kind == TileBoxKind::Window || boxDef.kind == TileBoxKind::Cutout) {
        int ix0 = static_cast<int>(std::floor(wb.min.x));
        int ix1 = static_cast<int>(std::floor(wb.max.x - 0.001f));
        int iy0 = static_cast<int>(std::floor(wb.min.y));
        int iy1 = static_cast<int>(std::floor(wb.max.y - 0.001f));
        int iz0 = static_cast<int>(std::floor(wb.min.z));
        int iz1 = static_cast<int>(std::floor(wb.max.z - 0.001f));
        for (int vx = ix0; vx <= ix1; ++vx) {
            for (int vy = iy0; vy <= iy1; ++vy) {
                for (int vz = iz0; vz <= iz1; ++vz) {
                    world.setBlock(vx, vy, vz, BlockType::Air);
                }
            }
        }
        if (boxDef.kind == TileBoxKind::Cutout) return;

        // Add translucent glass pane + slim dark steel frame
        world.addProp(wb, BlockType::Glass, boxDef.collidable, boxDef.emissive, true, ctx.regX, ctx.regZ);
        float fT = 0.08f;
        world.addProp({{wb.min.x, wb.min.y, wb.min.z}, {wb.max.x, wb.min.y + fT, wb.max.z}},
                      BlockType::DarkSteel, false, false, true, ctx.regX, ctx.regZ);
        world.addProp({{wb.min.x, wb.max.y - fT, wb.min.z}, {wb.max.x, wb.max.y, wb.max.z}},
                      BlockType::DarkSteel, false, false, true, ctx.regX, ctx.regZ);
        return;
    }

    // Solid shapes: Box, Arch, LShape, Sloped
    float wx = wb.max.x - wb.min.x;
    float wy = wb.max.y - wb.min.y;
    float wz = wb.max.z - wb.min.z;
    if (boxDef.shape == TileBoxShape::Arch && std::max(wx, wz) >= 1.2f && wy >= 1.2f) {
        float jamb = std::min(0.45f, std::max(wx, wz) * 0.25f);
        float lintel = std::min(0.55f, wy * 0.25f);
        if (wx >= wz) {
            world.addProp({wb.min, {wb.min.x + jamb, wb.max.y - lintel, wb.max.z}},
                          boxDef.block, boxDef.collidable, boxDef.emissive, true, ctx.regX, ctx.regZ);
            world.addProp({{wb.max.x - jamb, wb.min.y, wb.min.z}, {wb.max.x, wb.max.y - lintel, wb.max.z}},
                          boxDef.block, boxDef.collidable, boxDef.emissive, true, ctx.regX, ctx.regZ);
        } else {
            world.addProp({wb.min, {wb.max.x, wb.max.y - lintel, wb.min.z + jamb}},
                          boxDef.block, boxDef.collidable, boxDef.emissive, true, ctx.regX, ctx.regZ);
            world.addProp({{wb.min.x, wb.min.y, wb.max.z - jamb}, {wb.max.x, wb.max.y - lintel, wb.max.z}},
                          boxDef.block, boxDef.collidable, boxDef.emissive, true, ctx.regX, ctx.regZ);
        }
        world.addProp({{wb.min.x, wb.max.y - lintel, wb.min.z}, wb.max},
                      boxDef.block, boxDef.collidable, boxDef.emissive, true, ctx.regX, ctx.regZ);
    } else if (boxDef.shape == TileBoxShape::LShape && wx >= 0.6f && wz >= 0.6f) {
        float thick = std::min(0.45f, std::min(wx, wz) * 0.4f);
        world.addProp({wb.min, {wb.max.x, wb.max.y, wb.min.z + thick}},
                      boxDef.block, boxDef.collidable, boxDef.emissive, true, ctx.regX, ctx.regZ);
        world.addProp({{wb.min.x, wb.min.y, wb.min.z + thick}, {wb.min.x + thick, wb.max.y, wb.max.z}},
                      boxDef.block, boxDef.collidable, boxDef.emissive, true, ctx.regX, ctx.regZ);
    } else if (boxDef.shape == TileBoxShape::Sloped) {
        constexpr int STEPS = 4;
        for (int st = 0; st < STEPS; ++st) {
            float t0 = static_cast<float>(st) / STEPS;
            float t1 = static_cast<float>(st + 1) / STEPS;
            float h = wy * t1;
            AABB stepBox = (wx >= wz)
                ? AABB{{wb.min.x + wx * t0, wb.min.y, wb.min.z},
                       {wb.min.x + wx * t1, wb.min.y + h, wb.max.z}}
                : AABB{{wb.min.x, wb.min.y, wb.min.z + wz * t0},
                       {wb.max.x, wb.min.y + h, wb.min.z + wz * t1}};
            world.addProp(stepBox, boxDef.block, boxDef.collidable, boxDef.emissive, true, ctx.regX, ctx.regZ);
        }
    } else {
        world.addProp(wb, boxDef.block, boxDef.collidable, boxDef.emissive, true, ctx.regX, ctx.regZ);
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

void applyTileOverrides(WorldGrid& world, const TileCarveContext& ctx, bool carvePorts) {
    int x0 = ctx.worldX;
    int z0 = ctx.worldZ;
    int fy = ctx.floorY;
    int cy = std::max(fy + 2, ctx.ceilingY);

    // Per-cell painted floor (isFloor=true -> fy-1) and wall/opening overrides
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
        if (ov.isFloor) {
            world.setBlock(wx, fy - 1, wz, ov.block);
        } else {
            int topY = ov.fullHeight ? cy : std::min(cy, fy + 1);
            for (int y = fy; y < topY; ++y) {
                world.setBlock(wx, y, wz, ov.block);
            }
        }
    }

    // Carve REAL open passages/doorways through perimeter walls for every TilePort!
    // (When carvePorts=false, e.g. BiomeFlowGraph rooms, carvePassageBetween opens ONLY connected walls so no holes lead to void!)
    if (carvePorts) for (const auto& p : ctx.tile.ports) {
        if (p.side == PortSide::Up || p.side == PortSide::Down) continue;
        PortSide rs = rotatePortSideCW(p.side, ctx.rotation90);
        int py0 = fy + p.localY;
        int py1 = std::min(cy - 1, py0 + std::max(2, p.height) - 1);
        int pw = std::max(1, p.width);
        int off = p.offsetAlong;
        if (rs == PortSide::North) {
            int ox0 = x0 + std::clamp(off, 1, std::max(1, ctx.sizeX - 2));
            int ox1 = std::min(x0 + ctx.sizeX - 2, ox0 + pw - 1);
            world.fillBox(ox0, py0, z0, ox1, py1, z0, BlockType::Air);
            world.fillBox(ox0, py0 - 1, z0, ox1, py0 - 1, z0, ctx.variant.floorBlock);
        } else if (rs == PortSide::South) {
            int ox0 = x0 + std::clamp(off, 1, std::max(1, ctx.sizeX - 2));
            int ox1 = std::min(x0 + ctx.sizeX - 2, ox0 + pw - 1);
            int wz = z0 + ctx.sizeZ - 1;
            world.fillBox(ox0, py0, wz, ox1, py1, wz, BlockType::Air);
            world.fillBox(ox0, py0 - 1, wz, ox1, py0 - 1, wz, ctx.variant.floorBlock);
        } else if (rs == PortSide::West) {
            int oz0 = z0 + std::clamp(off, 1, std::max(1, ctx.sizeZ - 2));
            int oz1 = std::min(z0 + ctx.sizeZ - 2, oz0 + pw - 1);
            world.fillBox(x0, py0, oz0, x0, py1, oz1, BlockType::Air);
            world.fillBox(x0, py0 - 1, oz0, x0, py0 - 1, oz1, ctx.variant.floorBlock);
        } else if (rs == PortSide::East) {
            int oz0 = z0 + std::clamp(off, 1, std::max(1, ctx.sizeZ - 2));
            int oz1 = std::min(z0 + ctx.sizeZ - 2, oz0 + pw - 1);
            int wx = x0 + ctx.sizeX - 1;
            world.fillBox(wx, py0, oz0, wx, py1, oz1, BlockType::Air);
            world.fillBox(wx, py0 - 1, oz0, wx, py0 - 1, oz1, ctx.variant.floorBlock);
        }
    }

    // Tile-level + Variant-specific 3D boxes
    for (const auto& boxDef : ctx.tile.customBoxes) {
        applySingleBoxOverride(world, ctx, boxDef);
    }
    for (const auto& boxDef : ctx.variant.extraBoxes) {
        applySingleBoxOverride(world, ctx, boxDef);
    }
}

TileCarverRegistry::TileCarverRegistry() {
    registerCarver("box_room", carveBoxRoom);
    registerCarver("open_ground", carveOpenGround);
    registerCarver("corridor_drain", carveCorridorDrain);
    registerCarver("hatch_shaft", carveHatchShaft);
    registerCarver("atrium_hall", carveAtriumHall);
}

TileCarverRegistry& TileCarverRegistry::instance() {
    static TileCarverRegistry reg;
    static bool initializedBiomes = false;
    if (!initializedBiomes) {
        initializedBiomes = true;
        registerUtilityAndSewerCarvers();
    }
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
        case TilePropKind::CustomModel:  return "CustomModel";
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

const char* tileBoxKindName(TileBoxKind k) {
    switch (k) {
        case TileBoxKind::Wall:      return "Wall";
        case TileBoxKind::Window:    return "Window";
        case TileBoxKind::Pillar:    return "Pillar";
        case TileBoxKind::FloorSlab: return "FloorSlab";
        case TileBoxKind::Cutout:    return "Cutout";
    }
    return "Wall";
}

const char* tileBoxShapeName(TileBoxShape s) {
    switch (s) {
        case TileBoxShape::Box:    return "Box";
        case TileBoxShape::Arch:   return "Arch";
        case TileBoxShape::LShape: return "L-Shape";
        case TileBoxShape::Sloped: return "Sloped";
    }
    return "Box";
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
        case ItemType::Bandage:    return "Bandage";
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
         {0.02f, 0.21f, 0.28f, 0.23f, 0.10f, 0.01f, 0.01f, 0.06f, 0.03f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.05f}},
        {"cabinet_standard", "Metal Cabinet", 0.68f, 2,
         {0.07f, 0.24f, 0.17f, 0.17f, 0.14f, 0.02f, 0.02f, 0.05f, 0.04f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.08f}},
        {"rare_cabinet", "Rare Supply Cabinet", 0.88f, 3,
         {0.06f, 0.13f, 0.09f, 0.09f, 0.11f, 0.11f, 0.11f, 0.11f, 0.11f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.08f}},
        {"locker_corridor", "Corridor Locker", 0.30f, 1,
         {0.02f, 0.17f, 0.13f, 0.15f, 0.34f, 0.03f, 0.03f, 0.04f, 0.03f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.06f}}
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
        j["regionGeneratorId"] = cfg.regionGeneratorId;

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
                json jv = {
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
                };
                if (!v.extraBoxes.empty()) {
                    json jEB = json::array();
                    for (const auto& bx : v.extraBoxes) {
                        jEB.push_back({
                            {"name", bx.name}, {"groupName", bx.groupName},
                            {"kind", static_cast<int>(bx.kind)}, {"shape", static_cast<int>(bx.shape)},
                            {"pos", {bx.pos.x, bx.pos.y, bx.pos.z}},
                            {"size", {bx.size.x, bx.size.y, bx.size.z}},
                            {"yawDeg", bx.yawDeg}, {"block", static_cast<int>(bx.block)},
                            {"collidable", bx.collidable}, {"emissive", bx.emissive}
                        });
                    }
                    jv["extraBoxes"] = jEB;
                }
                if (!v.extraProps.empty()) {
                    json jEP = json::array();
                    for (const auto& pr : v.extraProps) {
                        jEP.push_back({
                            {"kind", static_cast<int>(pr.kind)}, {"anchor", static_cast<int>(pr.anchor)},
                            {"localOffset", {pr.localOffset.x, pr.localOffset.y, pr.localOffset.z}},
                            {"spawnChance", pr.spawnChance}, {"minCount", pr.minCount}, {"maxCount", pr.maxCount},
                            {"lootTableId", pr.lootTableId}, {"useExactPos", pr.useExactPos},
                            {"exactPos", {pr.exactPos.x, pr.exactPos.y, pr.exactPos.z}},
                            {"yawDeg", pr.yawDeg}, {"scale", {pr.scale.x, pr.scale.y, pr.scale.z}},
                            {"modelPath", pr.modelPath}
                        });
                    }
                    jv["extraProps"] = jEP;
                }
                jVars.push_back(jv);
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
                    {"yawDeg", pr.yawDeg},
                    {"scale", {pr.scale.x, pr.scale.y, pr.scale.z}},
                    {"modelPath", pr.modelPath}
                });
            }
            jt["props"] = jProps;

            json jCells = json::array();
            for (const auto& ov : t.customCells) {
                jCells.push_back({
                    {"x", ov.x},
                    {"z", ov.z},
                    {"block", static_cast<int>(ov.block)},
                    {"fullHeight", ov.fullHeight},
                    {"isFloor", ov.isFloor}
                });
            }
            jt["customCells"] = jCells;

            json jBoxes = json::array();
            for (const auto& bx : t.customBoxes) {
                jBoxes.push_back({
                    {"name", bx.name},
                    {"groupName", bx.groupName},
                    {"kind", static_cast<int>(bx.kind)},
                    {"shape", static_cast<int>(bx.shape)},
                    {"pos", {bx.pos.x, bx.pos.y, bx.pos.z}},
                    {"size", {bx.size.x, bx.size.y, bx.size.z}},
                    {"yawDeg", bx.yawDeg},
                    {"block", static_cast<int>(bx.block)},
                    {"collidable", bx.collidable},
                    {"emissive", bx.emissive}
                });
            }
            jt["customBoxes"] = jBoxes;
            if (!t.suppressedCarverCenters.empty()) {
                json jSupp = json::array();
                for (const auto& sc : t.suppressedCarverCenters) {
                    jSupp.push_back({sc.x, sc.y, sc.z});
                }
                jt["suppressedCarverCenters"] = jSupp;
            }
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

        json jPinned = json::array();
        for (const auto& pt : cfg.pinnedTiles) {
            jPinned.push_back({
                {"tileTypeId", pt.tileTypeId},
                {"worldX", pt.worldX},
                {"worldZ", pt.worldZ},
                {"floorY", pt.floorY},
                {"ceilingY", pt.ceilingY},
                {"rotation90", pt.rotation90}
            });
        }
        j["pinnedTiles"] = jPinned;

        // Serialize BiomeFlowGraph (spine, branch rules, and hierarchical clusters)
        {
            json jFg;
            jFg["enabled"] = cfg.flowGraph.enabled;
            jFg["spineLength"] = cfg.flowGraph.spineLength;
            jFg["spineSegmentMeters"] = cfg.flowGraph.spineSegmentMeters;
            jFg["spineWidth"] = cfg.flowGraph.spineWidth;
            jFg["spineHeight"] = cfg.flowGraph.spineHeight;
            jFg["spineTurnChance"] = cfg.flowGraph.spineTurnChance;

            json jBr = json::array();
            for (const auto& br : cfg.flowGraph.branchRules) {
                jBr.push_back({
                    {"name", br.name},
                    {"enabled", br.enabled},
                    {"chance", br.chance},
                    {"side", static_cast<int>(br.side)},
                    {"minSpacing", br.minSpacing},
                    {"maxInstances", br.maxInstances},
                    {"viaSubTunnel", br.viaSubTunnel},
                    {"subTunnelLength", br.subTunnelLength},
                    {"subTunnelWidth", br.subTunnelWidth},
                    {"targetClusterId", br.targetClusterId},
                    {"targetTileId", br.targetTileId}
                });
            }
            jFg["branchRules"] = jBr;

            json jCl = json::array();
            for (const auto& cl : cfg.flowGraph.clusters) {
                json jc;
                jc["id"] = cl.id;
                jc["name"] = cl.name;
                jc["color"] = {cl.colorR, cl.colorG, cl.colorB};
                jc["mode"] = static_cast<int>(cl.mode);
                jc["chaos"] = cl.chaos;
                jc["organicRoomPool"] = cl.organicRoomPool;
                jc["organicRoomBudget"] = cl.organicRoomBudget;

                json jSt = json::array();
                for (const auto& st : cl.stages) {
                    jSt.push_back({
                        {"name", st.name},
                        {"allowedTileIds", st.allowedTileIds},
                        {"minCount", st.minCount},
                        {"maxCount", st.maxCount},
                        {"sideTileIds", st.sideTileIds},
                        {"sideBranchChance", st.sideBranchChance}
                    });
                }
                jc["stages"] = jSt;

                json jPr = json::array();
                for (const auto& pr : cl.prefabRooms) {
                    jPr.push_back({
                        {"tileTypeId", pr.tileTypeId},
                        {"relX", pr.relX},
                        {"relZ", pr.relZ},
                        {"rotation90", pr.rotation90}
                    });
                }
                jc["prefabRooms"] = jPr;
                jCl.push_back(jc);
            }
            jFg["clusters"] = jCl;
            j["flowGraph"] = jFg;
        }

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
        cfg.regionGeneratorId = j.value("regionGeneratorId", "");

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
                        if (jv.contains("extraBoxes") && jv["extraBoxes"].is_array()) {
                            for (const auto& jb : jv["extraBoxes"]) {
                                TileWallBoxDef bx;
                                bx.name = jb.value("name", "Wall");
                                bx.groupName = jb.value("groupName", "");
                                bx.kind = static_cast<TileBoxKind>(jb.value("kind", 0));
                                bx.shape = static_cast<TileBoxShape>(jb.value("shape", 0));
                                if (jb.contains("pos") && jb["pos"].is_array() && jb["pos"].size() == 3)
                                    bx.pos = {jb["pos"][0].get<float>(), jb["pos"][1].get<float>(), jb["pos"][2].get<float>()};
                                if (jb.contains("size") && jb["size"].is_array() && jb["size"].size() == 3)
                                    bx.size = {jb["size"][0].get<float>(), jb["size"][1].get<float>(), jb["size"][2].get<float>()};
                                bx.yawDeg = jb.value("yawDeg", 0.0f);
                                bx.block = static_cast<BlockType>(jb.value("block", 1));
                                bx.collidable = jb.value("collidable", true);
                                bx.emissive = jb.value("emissive", false);
                                v.extraBoxes.push_back(bx);
                            }
                        }
                        if (jv.contains("extraProps") && jv["extraProps"].is_array()) {
                            for (const auto& jpr : jv["extraProps"]) {
                                TilePropSpawnDef pr;
                                pr.kind = static_cast<TilePropKind>(jpr.value("kind", 0));
                                pr.anchor = static_cast<PropAnchor>(jpr.value("anchor", 0));
                                if (jpr.contains("localOffset") && jpr["localOffset"].is_array() && jpr["localOffset"].size() == 3)
                                    pr.localOffset = {jpr["localOffset"][0].get<float>(), jpr["localOffset"][1].get<float>(), jpr["localOffset"][2].get<float>()};
                                pr.spawnChance = jpr.value("spawnChance", 0.5f);
                                pr.minCount = jpr.value("minCount", 1);
                                pr.maxCount = jpr.value("maxCount", 1);
                                pr.lootTableId = jpr.value("lootTableId", "");
                                pr.useExactPos = jpr.value("useExactPos", false);
                                if (jpr.contains("exactPos") && jpr["exactPos"].is_array() && jpr["exactPos"].size() == 3)
                                    pr.exactPos = {jpr["exactPos"][0].get<float>(), jpr["exactPos"][1].get<float>(), jpr["exactPos"][2].get<float>()};
                                pr.yawDeg = jpr.value("yawDeg", 0.0f);
                                if (jpr.contains("scale") && jpr["scale"].is_array() && jpr["scale"].size() == 3)
                                    pr.scale = {jpr["scale"][0].get<float>(), jpr["scale"][1].get<float>(), jpr["scale"][2].get<float>()};
                                pr.modelPath = jpr.value("modelPath", "");
                                v.extraProps.push_back(pr);
                            }
                        }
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
                        if (jpr.contains("scale") && jpr["scale"].is_array() && jpr["scale"].size() == 3) {
                            pr.scale = {
                                jpr["scale"][0].get<float>(),
                                jpr["scale"][1].get<float>(),
                                jpr["scale"][2].get<float>()
                            };
                        }
                        pr.modelPath = jpr.value("modelPath", "");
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
                        ov.isFloor = jc.value("isFloor", false);
                        t.customCells.push_back(ov);
                    }
                }
                if (jt.contains("customBoxes") && jt["customBoxes"].is_array()) {
                    for (const auto& jb : jt["customBoxes"]) {
                        TileWallBoxDef bx;
                        bx.name = jb.value("name", "Wall");
                        bx.groupName = jb.value("groupName", "");
                        bx.kind = static_cast<TileBoxKind>(jb.value("kind", 0));
                        bx.shape = static_cast<TileBoxShape>(jb.value("shape", 0));
                        if (jb.contains("pos") && jb["pos"].is_array() && jb["pos"].size() == 3) {
                            bx.pos = {jb["pos"][0].get<float>(), jb["pos"][1].get<float>(), jb["pos"][2].get<float>()};
                        }
                        if (jb.contains("size") && jb["size"].is_array() && jb["size"].size() == 3) {
                            bx.size = {jb["size"][0].get<float>(), jb["size"][1].get<float>(), jb["size"][2].get<float>()};
                        }
                        bx.yawDeg = jb.value("yawDeg", 0.0f);
                        bx.block = static_cast<BlockType>(jb.value("block", 1));
                        bx.collidable = jb.value("collidable", true);
                        bx.emissive = jb.value("emissive", false);
                        t.customBoxes.push_back(bx);
                    }
                }
                if (jt.contains("suppressedCarverCenters") && jt["suppressedCarverCenters"].is_array()) {
                    for (const auto& js : jt["suppressedCarverCenters"]) {
                        if (js.is_array() && js.size() == 3) {
                            t.suppressedCarverCenters.push_back({js[0].get<float>(), js[1].get<float>(), js[2].get<float>()});
                        }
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

        if (j.contains("pinnedTiles") && j["pinnedTiles"].is_array()) {
            for (const auto& jp : j["pinnedTiles"]) {
                PinnedTilePlacement pt;
                pt.tileTypeId = jp.value("tileTypeId", "");
                pt.worldX = jp.value("worldX", 0);
                pt.worldZ = jp.value("worldZ", 0);
                pt.floorY = jp.value("floorY", 1);
                pt.ceilingY = jp.value("ceilingY", 5);
                pt.rotation90 = jp.value("rotation90", 0);
                if (!pt.tileTypeId.empty()) cfg.pinnedTiles.push_back(pt);
            }
        }

        if (j.contains("flowGraph") && j["flowGraph"].is_object()) {
            const auto& jFg = j["flowGraph"];
            cfg.flowGraph.enabled = jFg.value("enabled", false);
            cfg.flowGraph.spineLength = jFg.value("spineLength", 10);
            cfg.flowGraph.spineSegmentMeters = jFg.value("spineSegmentMeters", 10);
            cfg.flowGraph.spineWidth = jFg.value("spineWidth", 5);
            cfg.flowGraph.spineHeight = jFg.value("spineHeight", 4);
            cfg.flowGraph.spineTurnChance = jFg.value("spineTurnChance", 0.2f);
            if (jFg.contains("branchRules") && jFg["branchRules"].is_array()) {
                for (const auto& jb : jFg["branchRules"]) {
                    SpineBranchRule br;
                    br.name = jb.value("name", "Branch");
                    br.enabled = jb.value("enabled", true);
                    br.chance = jb.value("chance", 0.4f);
                    br.side = static_cast<BranchSideMode>(jb.value("side", 0));
                    br.minSpacing = jb.value("minSpacing", 2);
                    br.maxInstances = jb.value("maxInstances", 4);
                    br.viaSubTunnel = jb.value("viaSubTunnel", true);
                    br.subTunnelLength = jb.value("subTunnelLength", 8);
                    br.subTunnelWidth = jb.value("subTunnelWidth", 4);
                    br.targetClusterId = jb.value("targetClusterId", "");
                    br.targetTileId = jb.value("targetTileId", "");
                    cfg.flowGraph.branchRules.push_back(std::move(br));
                }
            }
            if (jFg.contains("clusters") && jFg["clusters"].is_array()) {
                for (const auto& jc : jFg["clusters"]) {
                    ClusterDef cl;
                    cl.id = jc.value("id", "cluster");
                    cl.name = jc.value("name", cl.id);
                    if (jc.contains("color") && jc["color"].is_array() && jc["color"].size() == 3) {
                        cl.colorR = jc["color"][0].get<float>();
                        cl.colorG = jc["color"][1].get<float>();
                        cl.colorB = jc["color"][2].get<float>();
                    }
                    cl.mode = static_cast<ClusterStructureMode>(jc.value("mode", 0));
                    cl.chaos = jc.value("chaos", 0.2f);
                    if (jc.contains("organicRoomPool") && jc["organicRoomPool"].is_array()) {
                        for (const auto& s : jc["organicRoomPool"]) cl.organicRoomPool.push_back(s.get<std::string>());
                    }
                    cl.organicRoomBudget = jc.value("organicRoomBudget", 5);
                    if (jc.contains("stages") && jc["stages"].is_array()) {
                        for (const auto& js : jc["stages"]) {
                            ClusterStageDef st;
                            st.name = js.value("name", "Stage");
                            if (js.contains("allowedTileIds") && js["allowedTileIds"].is_array()) {
                                for (const auto& s : js["allowedTileIds"]) st.allowedTileIds.push_back(s.get<std::string>());
                            }
                            st.minCount = js.value("minCount", 1);
                            st.maxCount = js.value("maxCount", 1);
                            if (js.contains("sideTileIds") && js["sideTileIds"].is_array()) {
                                for (const auto& s : js["sideTileIds"]) st.sideTileIds.push_back(s.get<std::string>());
                            }
                            st.sideBranchChance = js.value("sideBranchChance", 0.0f);
                            cl.stages.push_back(std::move(st));
                        }
                    }
                    if (jc.contains("prefabRooms") && jc["prefabRooms"].is_array()) {
                        for (const auto& jp : jc["prefabRooms"]) {
                            PrefabClusterRoom pr;
                            pr.tileTypeId = jp.value("tileTypeId", "");
                            pr.relX = jp.value("relX", 0);
                            pr.relZ = jp.value("relZ", 0);
                            pr.rotation90 = jp.value("rotation90", 0);
                            if (!pr.tileTypeId.empty()) cl.prefabRooms.push_back(std::move(pr));
                        }
                    }
                    cfg.flowGraph.clusters.push_back(std::move(cl));
                }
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
                << pr.yawDeg << "f, {" << pr.scale.x << "f, " << pr.scale.y << "f, " << pr.scale.z << "f}});\n";
        }
        for (const auto& ov : t.customCells) {
            out << "        t.customCells.push_back({" << ov.x << ", " << ov.z
                << ", static_cast<BlockType>(" << static_cast<int>(ov.block) << "), "
                << (ov.fullHeight ? "true" : "false") << "});\n";
        }
        for (const auto& bx : t.customBoxes) {
            out << "        t.customBoxes.push_back({" << std::quoted(bx.name)
                << ", static_cast<TileBoxKind>(" << static_cast<int>(bx.kind)
                << "), static_cast<TileBoxShape>(" << static_cast<int>(bx.shape)
                << "), {" << bx.pos.x << "f, " << bx.pos.y << "f, " << bx.pos.z << "f}, {"
                << bx.size.x << "f, " << bx.size.y << "f, " << bx.size.z << "f}, static_cast<BlockType>("
                << static_cast<int>(bx.block) << "), " << (bx.collidable ? "true" : "false") << ", "
                << (bx.emissive ? "true" : "false") << "});\n";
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
