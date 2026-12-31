#include "world/gen/DowntownInternal.hpp"
#include "world/gen/TileSetConfig.hpp"
#include <algorithm>

namespace mega {

namespace {

void carveDowntownStreetTile(WorldGrid& world, const TileCarveContext& ctx, Rng& /*rng*/) {
    int x0 = ctx.worldX;
    int z0 = ctx.worldZ;
    int x1 = x0 + ctx.sizeX - 1;
    int z1 = z0 + ctx.sizeZ - 1;
    int fy = ctx.floorY;

    // 10m sidewalk (trimBlock) + 30m roadway (floorBlock) + 10m sidewalk (scaled to tile width)
    int sw = std::max(2, ctx.sizeX / 5);
    BlockType roadBlk = ctx.variant.floorBlock;
    BlockType walkBlk = ctx.variant.trimBlock;
    for (int x = x0; x <= x1; ++x) {
        int lx = x - x0;
        bool isSidewalk = (lx < sw || lx >= ctx.sizeX - sw);
        BlockType ground = isSidewalk ? walkBlk : roadBlk;
        for (int z = z0; z <= z1; ++z) {
            world.setBlock(x, fy - 1, z, ground);
            for (int y = fy; y < ctx.ceilingY; ++y) {
                world.setBlock(x, y, z, BlockType::Air);
            }
        }
    }
    // Street furniture along sidewalk edges matching DowntownProps
    downtown::placeBench(world, static_cast<float>(x0) + 1.5f, static_cast<float>(z0) + 3.0f, false, 0, 0);
    downtown::placeTrashCan(world, static_cast<float>(x0) + 1.5f, static_cast<float>(z0) + 5.2f, 0, 0);
    downtown::placeBulletinBoard(world, static_cast<float>(x1) - 1.5f, static_cast<float>(z0) + 4.0f, false, 0, 0);
}

void carveDowntownIntersectionTile(WorldGrid& world, const TileCarveContext& ctx, Rng& /*rng*/) {
    int x0 = ctx.worldX;
    int z0 = ctx.worldZ;
    int x1 = x0 + ctx.sizeX - 1;
    int z1 = z0 + ctx.sizeZ - 1;
    int fy = ctx.floorY;

    // 4-way road intersection: corner sidewalks (trimBlock) + cross roadway (floorBlock)
    int swX = std::max(2, ctx.sizeX / 4);
    int swZ = std::max(2, ctx.sizeZ / 4);
    BlockType roadBlk = ctx.variant.floorBlock;
    BlockType walkBlk = ctx.variant.trimBlock;
    for (int x = x0; x <= x1; ++x) {
        int lx = x - x0;
        bool edgeX = (lx < swX || lx >= ctx.sizeX - swX);
        for (int z = z0; z <= z1; ++z) {
            int lz = z - z0;
            bool edgeZ = (lz < swZ || lz >= ctx.sizeZ - swZ);
            bool isCornerSidewalk = edgeX && edgeZ;
            world.setBlock(x, fy - 1, z, isCornerSidewalk ? walkBlk : roadBlk);
            for (int y = fy; y < ctx.ceilingY; ++y) {
                world.setBlock(x, y, z, BlockType::Air);
            }
        }
    }
}

void carveDowntownTowerTile(WorldGrid& world, const TileCarveContext& ctx, Rng& /*rng*/) {
    int x0 = ctx.worldX;
    int z0 = ctx.worldZ;
    int x1 = x0 + ctx.sizeX - 1;
    int z1 = z0 + ctx.sizeZ - 1;
    int fy = ctx.floorY;
    int cy = std::max(fy + 8, ctx.ceilingY);

    // Multi-story brutalist concrete facade with 4m floor rhythm & translucent Glass windows
    for (int y = fy - 1; y <= cy; ++y) {
        bool isFloorSlab = ((y - (fy - 1)) % downtown::FLOOR_HEIGHT == 0);
        int localFloorY = (y - fy) % downtown::FLOOR_HEIGHT;
        bool isWinBand = (y >= fy + 1 && y < cy - 1 && (localFloorY == 1 || localFloorY == 2));

        for (int x = x0; x <= x1; ++x) {
            for (int z = z0; z <= z1; ++z) {
                bool perim = (x == x0 || x == x1 || z == z0 || z == z1);
                if (isFloorSlab) {
                    world.setBlock(x, y, z, BlockType::Concrete);
                } else if (perim) {
                    bool corner = ((x == x0 || x == x1) && (z == z0 || z == z1));
                    bool winSlot = isWinBand && !corner && (((x + z) % 3) != 0);
                    world.setBlock(x, y, z, winSlot ? BlockType::Glass : BlockType::Concrete);
                } else {
                    world.setBlock(x, y, z, BlockType::Air);
                }
            }
        }
    }
}

void carveDowntownGroceryTile(WorldGrid& world, const TileCarveContext& ctx, Rng& /*rng*/) {
    MegaResult tmp(BiomeType::Downtown);
    int entryX = ctx.worldX + ctx.sizeX / 2;
    int entryZ = ctx.worldZ + ctx.sizeZ - 1;
    downtown::buildGroceryStore(tmp, entryX, entryZ, 0, -1,
                                ctx.worldX, ctx.worldX + ctx.sizeX,
                                ctx.worldZ, ctx.worldZ + ctx.sizeZ, 0, 0);
    for (int x = ctx.worldX; x < ctx.worldX + ctx.sizeX; ++x) {
        for (int z = ctx.worldZ; z < ctx.worldZ + ctx.sizeZ; ++z) {
            for (int y = ctx.floorY - 1; y <= ctx.ceilingY; ++y) {
                Cell c = tmp.world.getCell(x, y, z);
                world.setBlock(x, y, z, c.type, c.halfSlab);
            }
        }
    }
    for (const auto& pb : tmp.world.props()) {
        world.addProp(pb.box, pb.material, pb.collidable, pb.emissive, pb.stretchUV, 0, 0);
    }
}

void carveDowntownCafeTile(WorldGrid& world, const TileCarveContext& ctx, Rng& /*rng*/) {
    MegaResult tmp(BiomeType::Downtown);
    int entryX = ctx.worldX + ctx.sizeX / 2;
    int entryZ = ctx.worldZ + ctx.sizeZ - 1;
    downtown::buildCafe(tmp, entryX, entryZ, 0, -1,
                        ctx.worldX, ctx.worldX + ctx.sizeX,
                        ctx.worldZ, ctx.worldZ + ctx.sizeZ, 0, 0);
    for (int x = ctx.worldX; x < ctx.worldX + ctx.sizeX; ++x) {
        for (int z = ctx.worldZ; z < ctx.worldZ + ctx.sizeZ; ++z) {
            for (int y = ctx.floorY - 1; y <= ctx.ceilingY; ++y) {
                Cell c = tmp.world.getCell(x, y, z);
                world.setBlock(x, y, z, c.type, c.halfSlab);
            }
        }
    }
    for (const auto& pb : tmp.world.props()) {
        world.addProp(pb.box, pb.material, pb.collidable, pb.emissive, pb.stretchUV, 0, 0);
    }
}

void carveDowntownSkybridgeTile(WorldGrid& world, const TileCarveContext& ctx, Rng& /*rng*/) {
    int x0 = ctx.worldX;
    int z0 = ctx.worldZ;
    int x1 = x0 + ctx.sizeX - 1;
    int z1 = z0 + ctx.sizeZ - 1;
    int fy = ctx.floorY;
    int cy = std::max(fy + downtown::SKYBRIDGE_HEIGHT, ctx.ceilingY);

    for (int x = x0; x <= x1; ++x) {
        for (int z = z0; z <= z1; ++z) {
            bool sideWall = (x == x0 || x == x1);
            world.setBlock(x, fy - 1, z, BlockType::TechPanel);
            world.setBlock(x, cy, z, BlockType::DarkSteel);
            for (int y = fy; y < cy; ++y) {
                if (sideWall) {
                    bool glassBand = (y >= fy + 1 && y <= fy + 2);
                    world.setBlock(x, y, z, glassBand ? BlockType::Glass : BlockType::Concrete);
                } else {
                    world.setBlock(x, y, z, BlockType::Air);
                }
            }
        }
    }
}

void carveDowntownStairwellTile(WorldGrid& world, const TileCarveContext& ctx, Rng& /*rng*/) {
    MegaResult tmp(BiomeType::Downtown);
    downtown::DowntownBlock blk;
    blk.height = 8; // 2-floor preview in Tile Editor
    blk.depth = 18;
    blk.hasCourtyard = true;
    int entryX = ctx.worldX + ctx.sizeX / 2;
    int entryZ = ctx.worldZ + ctx.sizeZ - 1;
    downtown::buildStandardPanelSection(tmp, blk, entryX, entryZ, 0, -1, 0,
                                        ctx.worldX - 16, ctx.worldX + ctx.sizeX + 16,
                                        ctx.worldZ - 16, ctx.worldZ + ctx.sizeZ + 16, 0, 0);
    for (int x = ctx.worldX; x < ctx.worldX + ctx.sizeX; ++x) {
        for (int z = ctx.worldZ; z < ctx.worldZ + ctx.sizeZ; ++z) {
            for (int y = ctx.floorY - 1; y <= ctx.ceilingY; ++y) {
                Cell c = tmp.world.getCell(x, y, z);
                world.setBlock(x, y, z, c.type, c.halfSlab);
            }
        }
    }
    for (const auto& pb : tmp.world.props()) {
        if (pb.box.min.x >= ctx.worldX && pb.box.max.x <= ctx.worldX + ctx.sizeX &&
            pb.box.min.z >= ctx.worldZ && pb.box.max.z <= ctx.worldZ + ctx.sizeZ) {
            world.addProp(pb.box, pb.material, pb.collidable, pb.emissive, pb.stretchUV, 0, 0);
        }
    }
}

void carveDowntownApartmentTile(WorldGrid& world, const TileCarveContext& ctx, Rng& /*rng*/) {
    MegaResult tmp(BiomeType::Downtown);
    downtown::DowntownBlock blk;
    blk.height = 4;
    blk.depth = 18;
    blk.hasCourtyard = true;
    // Preview one 38x18 section sliced to the apartment footprint
    int entryX = ctx.worldX + 19;
    int entryZ = ctx.worldZ + ctx.sizeZ - 1;
    downtown::buildStandardPanelSection(tmp, blk, entryX, entryZ, 0, -1, 0,
                                        ctx.worldX, ctx.worldX + 38,
                                        ctx.worldZ - 18, ctx.worldZ + 18, 0, 0);
    for (int x = ctx.worldX; x < ctx.worldX + ctx.sizeX; ++x) {
        for (int z = ctx.worldZ; z < ctx.worldZ + ctx.sizeZ; ++z) {
            for (int y = ctx.floorY - 1; y <= ctx.ceilingY; ++y) {
                Cell c = tmp.world.getCell(x, y, z);
                BlockType bt = c.type;
                if (y == ctx.floorY - 1 && bt == BlockType::WoodWarm && ctx.variant.floorBlock != BlockType::WoodWarm) {
                    bt = ctx.variant.floorBlock;
                }
                world.setBlock(x, y, z, bt, c.halfSlab);
            }
        }
    }
    for (const auto& pb : tmp.world.props()) {
        if (pb.box.min.x >= ctx.worldX && pb.box.max.x <= ctx.worldX + ctx.sizeX &&
            pb.box.min.z >= ctx.worldZ && pb.box.max.z <= ctx.worldZ + ctx.sizeZ) {
            world.addProp(pb.box, pb.material, pb.collidable, pb.emissive, pb.stretchUV, 0, 0);
        }
    }
}

struct DowntownCarverRegistrar {
    DowntownCarverRegistrar() {
        auto& reg = TileCarverRegistry::instance();
        reg.registerCarver("downtown_street", carveDowntownStreetTile);
        reg.registerCarver("downtown_intersection", carveDowntownIntersectionTile);
        reg.registerCarver("downtown_tower", carveDowntownTowerTile);
        reg.registerCarver("downtown_grocery", carveDowntownGroceryTile);
        reg.registerCarver("downtown_cafe", carveDowntownCafeTile);
        reg.registerCarver("downtown_skybridge", carveDowntownSkybridgeTile);
        reg.registerCarver("downtown_stairwell", carveDowntownStairwellTile);
        reg.registerCarver("downtown_apartment", carveDowntownApartmentTile);
    }
};

static DowntownCarverRegistrar g_downtownCarvers;

} // namespace

TileSetConfig createDowntownTileSetConfig() {
    TileSetConfig cfg;
    cfg.name = "MEGA Downtown Biome (Code-First)";
    cfg.version = 1;
    cfg.defaultSeed = 0x123456789ABCDEF0ULL;
    cfg.targetTileCount = 24;
    cfg.rootTileId = "downtown_street";
    cfg.regionGeneratorId = "downtown_macro";

    cfg.lootTables = {
        {"downtown_grocery_loot", "Soviet Grocery Shelf", 0.72f, 3,
         {0.02f, 0.10f, 0.42f, 0.34f, 0.04f, 0.01f, 0.01f, 0.03f, 0.03f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f}},
        {"downtown_cafe_loot", "Soviet Cafe Counter", 0.65f, 2,
         {0.02f, 0.08f, 0.40f, 0.38f, 0.04f, 0.01f, 0.01f, 0.02f, 0.04f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f}},
        {"downtown_apartment_loot", "Tower Apartment Cabinet", 0.60f, 2,
         {0.08f, 0.24f, 0.20f, 0.18f, 0.16f, 0.02f, 0.02f, 0.06f, 0.04f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f}}
    };

    // 1. Downtown Avenue Street Segment
    TileTypeDef street;
    street.id = "downtown_street";
    street.name = "Downtown Street (Sidewalk + Road)";
    street.category = TileCategory::Corridor;
    street.width = 14;
    street.depth = 14;
    street.baseFloorY = 1;
    street.baseCeilingY = 9;
    street.spawnWeight = 2.0f;
    street.carverId = "downtown_street";
    street.ports = {
        {PortSide::North, 5, 0, 0, 4, 5, "dt_street", false},
        {PortSide::South, 5, 0, 0, 4, 5, "dt_street", false},
        {PortSide::East,  5, 0, 0, 3, 4, "dt_frontage", false},
        {PortSide::West,  5, 0, 0, 3, 4, "dt_frontage", false}
    };
    street.variants = {
        {"avenue_std", "Asphalt & Sidewalk", 1.0f, BlockType::Concrete, BlockType::DarkSteel, BlockType::Concrete, BlockType::TechPanel, 0, false, false, false}
    };
    street.props = {};
    cfg.tiles.push_back(street);

    // 1b. Downtown 4-Way Road Intersection (with Clear & Car-Wreck variants)
    TileTypeDef intersection;
    intersection.id = "downtown_intersection";
    intersection.name = "Downtown Road Intersection";
    intersection.category = TileCategory::Junction;
    intersection.width = 14;
    intersection.depth = 14;
    intersection.baseFloorY = 1;
    intersection.baseCeilingY = 9;
    intersection.spawnWeight = 1.2f;
    intersection.carverId = "downtown_intersection";
    intersection.ports = {
        {PortSide::North, 5, 0, 0, 4, 5, "dt_street", false},
        {PortSide::South, 5, 0, 0, 4, 5, "dt_street", false},
        {PortSide::East,  5, 0, 0, 4, 5, "dt_street", false},
        {PortSide::West,  5, 0, 0, 4, 5, "dt_street", false}
    };
    TileVariantDef clearInter{"inter_clear", "Clear Intersection", 1.0f, BlockType::Concrete, BlockType::DarkSteel, BlockType::Concrete, BlockType::TechPanel, 0, false, false, false, {}, {}};
    TileVariantDef carInter = clearInter;
    carInter.id = "inter_car";
    carInter.name = "Intersection + Car Wreck";
    carInter.weight = 0.8f;
    carInter.extraBoxes = {
        {"Car_Chassis", TileBoxKind::Wall, TileBoxShape::Box, {5.2f, 0.25f, 6.0f}, {3.8f, 0.65f, 1.75f}, BlockType::RustPlate, true, false, 0.0f, "Car_01"},
        {"Car_Cabin",   TileBoxKind::Wall, TileBoxShape::Box, {6.0f, 0.90f, 6.10f}, {2.0f, 0.60f, 1.55f}, BlockType::Glass, true, false, 0.0f, "Car_01"},
        {"Car_WheelFL", TileBoxKind::Pillar, TileBoxShape::Box, {5.55f, 0.0f, 5.90f}, {0.55f, 0.55f, 0.25f}, BlockType::DarkSteel, true, false, 0.0f, "Car_01"},
        {"Car_WheelFR", TileBoxKind::Pillar, TileBoxShape::Box, {5.55f, 0.0f, 7.60f}, {0.55f, 0.55f, 0.25f}, BlockType::DarkSteel, true, false, 0.0f, "Car_01"},
        {"Car_WheelRL", TileBoxKind::Pillar, TileBoxShape::Box, {8.05f, 0.0f, 5.90f}, {0.55f, 0.55f, 0.25f}, BlockType::DarkSteel, true, false, 0.0f, "Car_01"},
        {"Car_WheelRR", TileBoxKind::Pillar, TileBoxShape::Box, {8.05f, 0.0f, 7.60f}, {0.55f, 0.55f, 0.25f}, BlockType::DarkSteel, true, false, 0.0f, "Car_01"}
    };
    intersection.variants = {clearInter, carInter};
    cfg.tiles.push_back(intersection);

    // 2. Brutalist Multi-Story Tower Module
    TileTypeDef tower;
    tower.id = "downtown_block_tower";
    tower.name = "Brutalist Residential Tower";
    tower.category = TileCategory::Room;
    tower.width = 12;
    tower.depth = 12;
    tower.baseFloorY = 1;
    tower.baseCeilingY = 13;
    tower.spawnWeight = 1.5f;
    tower.carverId = "downtown_tower";
    tower.ports = {
        {PortSide::South, 4, 0, 0, 3, 4, "dt_frontage", false},
        {PortSide::North, 4, 0, 0, 4, 4, "dt_courtyard", false},
        {PortSide::East,  4, 0, 4, 3, 4, "dt_skybridge", false},
        {PortSide::Up,    6, 6, 8, 1, 1, "dt_elevator", false}
    };
    tower.variants = {
        {"concrete_brutalist", "Brutalist Concrete", 1.0f, BlockType::Concrete, BlockType::TechPanel, BlockType::Concrete, BlockType::DarkSteel, 0, false, false, true}
    };
    tower.customBoxes = {};
    tower.props = {};
    cfg.tiles.push_back(tower);

    // 3. Soviet Grocery Store (Гастроном) - exact 15x17 interior from DowntownInteriors.cpp
    TileTypeDef grocery;
    grocery.id = "downtown_grocery";
    grocery.name = "Soviet Grocery Store";
    grocery.category = TileCategory::Room;
    grocery.width = 15;
    grocery.depth = 17;
    grocery.baseFloorY = 1;
    grocery.baseCeilingY = 5;
    grocery.spawnWeight = 1.0f;
    grocery.carverId = "downtown_grocery";
    grocery.ports = {
        {PortSide::South, 6, 0, 0, 3, 3, "dt_frontage", true}
    };
    grocery.variants = {
        {"soviet_gastronom", "Soviet Gastronom", 1.0f, BlockType::GreenPaint, BlockType::GreyTile, BlockType::WhitePaint, BlockType::WhiteTile, 0, false, false, true}
    };
    grocery.props = {}; // Exact interior furniture is carved by downtown::buildGroceryStore; add extra props in Tile Editor!
    cfg.tiles.push_back(grocery);

    // 4. Soviet Cafe (Кафе) - exact 15x17 interior from DowntownInteriors.cpp
    TileTypeDef cafe;
    cafe.id = "downtown_cafe";
    cafe.name = "Soviet Cafe";
    cafe.category = TileCategory::Room;
    cafe.width = 15;
    cafe.depth = 17;
    cafe.baseFloorY = 1;
    cafe.baseCeilingY = 5;
    cafe.spawnWeight = 1.0f;
    cafe.carverId = "downtown_cafe";
    cafe.ports = {
        {PortSide::South, 6, 0, 0, 3, 3, "dt_frontage", true}
    };
    cafe.variants = {
        {"soviet_cafe", "Mosaic & Leather Cafe", 1.0f, BlockType::WhitePaint, BlockType::GreyTile, BlockType::WhitePaint, BlockType::BlackWhiteMosaic, 0, false, false, true}
    };
    cafe.props = {}; // Exact interior furniture is carved by downtown::buildCafe; add extra props in Tile Editor!
    cfg.tiles.push_back(cafe);

    // 5. Translucent Glass Skybridge
    TileTypeDef bridge;
    bridge.id = "downtown_skybridge";
    bridge.name = "Glass Skybridge";
    bridge.category = TileCategory::Corridor;
    bridge.width = 8;
    bridge.depth = 12;
    bridge.baseFloorY = 5;
    bridge.baseCeilingY = 9;
    bridge.spawnWeight = 0.9f;
    bridge.carverId = "downtown_skybridge";
    bridge.ports = {
        {PortSide::North, 2, 0, 0, 4, 3, "dt_skybridge", false},
        {PortSide::South, 2, 0, 0, 4, 3, "dt_skybridge", false}
    };
    bridge.variants = {
        {"glass_bridge", "Translucent Skybridge", 1.0f, BlockType::Glass, BlockType::TechPanel, BlockType::DarkSteel, BlockType::Concrete, 0, false, false, true}
    };
    cfg.tiles.push_back(bridge);

    // 6. Residential Stairwell (Під'їзд) - narrow 3m Soviet stairwell, elevator, trash chute, vestibule
    TileTypeDef stairwell;
    stairwell.id = "downtown_stairwell";
    stairwell.name = "Residential Stairwell";
    stairwell.category = TileCategory::Corridor;
    stairwell.width = 7;
    stairwell.depth = 17;
    stairwell.baseFloorY = 1;
    stairwell.baseCeilingY = 9;
    stairwell.spawnWeight = 1.0f;
    stairwell.carverId = "downtown_stairwell";
    stairwell.ports = {
        {PortSide::South, 4, 0, 0, 2, 3, "dt_frontage", false},
        {PortSide::East,  7, 0, 0, 1, 2, "dt_apartment", true},
        {PortSide::West,  7, 0, 0, 1, 2, "dt_apartment", true}
    };
    stairwell.variants = {
        {"soviet_stairwell", "Soviet Stairwell", 1.0f, BlockType::WhitePaint, BlockType::GreyTile, BlockType::WhitePaint, BlockType::GreenPaint, 0, false, false, true}
    };
    cfg.tiles.push_back(stairwell);

    // 7. Soviet Apartment (Квартира) - 10x9 panelka shell (15cm interior walls, hallway, WC, bath, kitchen, 1-2 rooms, windows)
    TileTypeDef apartment;
    apartment.id = "downtown_apartment";
    apartment.name = "Soviet Apartment";
    apartment.category = TileCategory::Room;
    apartment.width = 10;
    apartment.depth = 9;
    apartment.baseFloorY = 1;
    apartment.baseCeilingY = 4;
    apartment.spawnWeight = 1.0f;
    apartment.carverId = "downtown_apartment";
    apartment.ports = {
        {PortSide::West, 7, 0, 0, 1, 2, "dt_apartment", true}
    };
    apartment.variants = {
        {"soviet_apartment", "Soviet Apartment", 1.0f, BlockType::WhitePaint, BlockType::WoodWarm, BlockType::WhitePaint, BlockType::GreenPaint, 0, false, false, true}
    };
    cfg.tiles.push_back(apartment);

    cfg.interactions = {
        {"downtown_street", "dt_street", "downtown_street", "dt_street", true, 1.5f, 0, 0.0f, 0.0f},
        {"downtown_street", "dt_street", "downtown_intersection", "dt_street", true, 1.2f, 1, 0.0f, 0.0f},
        {"downtown_street", "dt_frontage", "downtown_block_tower", "dt_frontage", true, 1.4f, 0, 0.25f, 0.0f},
        {"downtown_street", "dt_frontage", "downtown_stairwell", "dt_frontage", true, 1.2f, 0, 0.0f, 0.0f},
        {"downtown_street", "dt_frontage", "downtown_grocery", "dt_frontage", true, 1.1f, 2, 0.85f, 0.0f},
        {"downtown_street", "dt_frontage", "downtown_cafe", "dt_frontage", true, 1.1f, 2, 0.85f, 0.0f},
        {"downtown_stairwell", "dt_apartment", "downtown_apartment", "dt_apartment", true, 1.5f, 0, 1.0f, 0.0f},
        {"downtown_block_tower", "dt_skybridge", "downtown_skybridge", "dt_skybridge", true, 1.2f, 1, 0.0f, 0.0f}
    };

    return cfg;
}

} // namespace mega
