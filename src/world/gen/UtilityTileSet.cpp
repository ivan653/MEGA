#include "world/gen/GeneratorInternal.hpp"
#include "world/gen/TileSetConfig.hpp"
#include <algorithm>

namespace mega {

namespace {

// Helper: invoke the REAL in-game UtilityRooms.cpp carver & furnisher (BoilerHall, ControlRoom,
// BreakRoom, RackWarehouse, TransformerRoom, MaintenanceWorkshop) for 1:1 editor-to-game parity!
void carveRealUtilityPoiTile(WorldGrid& world, const TileCarveContext& ctx, Rng& rng,
                             UtilityPoiType poiType, UtilityZone zone, UtilityCluster cluster) {
    int x0 = ctx.worldX;
    int z0 = ctx.worldZ;
    int x1 = x0 + ctx.sizeX - 1;
    int z1 = z0 + ctx.sizeZ - 1;
    int fy = ctx.floorY;
    int ceilH = std::clamp(ctx.ceilingY - fy, 3, 6);

    MegaResult tmp(BiomeType::UtilityComplex);
    tmp.spawnPos = {static_cast<float>(x0) - 20.0f, static_cast<float>(fy), static_cast<float>(z0) - 20.0f};

    gen_detail::PoiRoomPlan plan;
    plan.type = poiType;
    plan.zone = zone;
    plan.cluster = cluster;
    // Interior sits 1 voxel inside the tile shell so the tile's perimeter Concrete walls remain intact
    plan.x0 = x0 + 1;
    plan.z0 = z0 + 1;
    plan.x1 = std::max(plan.x0 + 2, x1 - 1);
    plan.z1 = std::max(plan.z0 + 2, z1 - 1);
    plan.ceilingHeight = ceilH;
    plan.entrySide = 1; // South entry facing +Z
    int mx = (plan.x0 + plan.x1) / 2;
    plan.entryX0 = mx;
    plan.entryX1 = std::min(plan.x1, mx + 1);
    plan.entryZ0 = plan.z1 + 1;
    plan.entryZ1 = plan.z1 + 1;
    plan.hasDoor = (poiType == UtilityPoiType::ControlRoom || poiType == UtilityPoiType::BreakRoom);
    if (poiType == UtilityPoiType::ControlRoom && (plan.x1 - plan.x0) >= 4) {
        plan.hasViewingWindow = true;
        plan.winX0 = plan.x0 + 1;
        plan.winX1 = std::min(plan.x1 - 1, plan.x0 + 2);
        plan.winZ0 = plan.z1 + 1;
        plan.winZ1 = plan.z1 + 1;
    }
    plan.steamCircuitId = 0x57EA11ULL;
    plan.gasCircuitId   = 0x6A5C12ULL;
    plan.regX = 0;
    plan.regZ = 0;

    GameSettings gs;
    gen_detail::fillPoiRoomShell(tmp.world, plan);
    gen_detail::carvePoiRoom(tmp, plan);
    gen_detail::furnishPoiRoom(tmp, plan, gs, rng);

    // Copy voxels (shifting from gen_detail::FLOOR_Y to ctx.floorY)
    int yShift = fy - gen_detail::FLOOR_Y;
    for (int x = x0; x <= x1; ++x) {
        for (int z = z0; z <= z1; ++z) {
            for (int y = gen_detail::FLOOR_Y - 1; y <= gen_detail::FLOOR_Y + ceilH; ++y) {
                Cell c = tmp.world.getCell(x, y, z);
                BlockType bt = c.type;
                // Honor variant wall/floor material overrides when user paints them in Inspector
                if (y == gen_detail::FLOOR_Y - 1 && bt != BlockType::Air &&
                    ctx.variant.floorBlock != BlockType::TechPanel) {
                    bt = ctx.variant.floorBlock;
                } else if (bt == BlockType::Concrete && ctx.variant.wallBlock != BlockType::Concrete) {
                    bt = ctx.variant.wallBlock;
                }
                world.setBlock(x, y + yShift, z, bt, c.halfSlab);
            }
        }
    }

    // Copy all real 5cm PropBoxes (boilers, consoles, workbenches, lockers, racks, pipes, valves)
    for (const auto& pb : tmp.world.props()) {
        AABB shifted{
            {pb.box.min.x, pb.box.min.y + static_cast<float>(yShift), pb.box.min.z},
            {pb.box.max.x, pb.box.max.y + static_cast<float>(yShift), pb.box.max.z}
        };
        world.addProp(shifted, pb.material, pb.collidable, pb.emissive, pb.stretchUV, 0, 0);
    }
}

void carveUtilityBoilerTile(WorldGrid& w, const TileCarveContext& ctx, Rng& rng) {
    carveRealUtilityPoiTile(w, ctx, rng, UtilityPoiType::BoilerHall,
                            UtilityZone::EmergencyAmber, UtilityCluster::ThermalCore);
}

void carveUtilityWarehouseTile(WorldGrid& w, const TileCarveContext& ctx, Rng& rng) {
    carveRealUtilityPoiTile(w, ctx, rng, UtilityPoiType::RackWarehouse,
                            UtilityZone::BlackoutDark, UtilityCluster::StorageSewer);
}

void carveUtilityControlTile(WorldGrid& w, const TileCarveContext& ctx, Rng& rng) {
    carveRealUtilityPoiTile(w, ctx, rng, UtilityPoiType::ControlRoom,
                            UtilityZone::EmergencyAmber, UtilityCluster::RecreationStaff);
}

void carveUtilityBreakTile(WorldGrid& w, const TileCarveContext& ctx, Rng& rng) {
    carveRealUtilityPoiTile(w, ctx, rng, UtilityPoiType::BreakRoom,
                            UtilityZone::ClutteredBurrows, UtilityCluster::RecreationStaff);
}

void carveUtilityTransformerTile(WorldGrid& w, const TileCarveContext& ctx, Rng& rng) {
    carveRealUtilityPoiTile(w, ctx, rng, UtilityPoiType::TransformerRoom,
                            UtilityZone::BlackoutDark, UtilityCluster::IndustrialWorkshop);
}

void carveUtilityWorkshopTile(WorldGrid& w, const TileCarveContext& ctx, Rng& rng) {
    carveRealUtilityPoiTile(w, ctx, rng, UtilityPoiType::MaintenanceWorkshop,
                            UtilityZone::ClutteredBurrows, UtilityCluster::IndustrialWorkshop);
}

void carveSewerTunnelTile(WorldGrid& w, const TileCarveContext& ctx, Rng& /*rng*/) {
    int x0 = ctx.worldX, z0 = ctx.worldZ;
    int x1 = x0 + ctx.sizeX - 1, z1 = z0 + ctx.sizeZ - 1;
    int fy = ctx.floorY;
    int cy = std::max(fy + 3, ctx.ceilingY);

    w.fillBox(x0, fy - 2, z0, x1, cy, z1, ctx.variant.wallBlock);
    w.fillBox(x0 + 1, fy, z0 + 1, x1 - 1, cy - 1, z1 - 1, BlockType::Air);
    w.fillBox(x0 + 1, fy - 1, z0 + 1, x1 - 1, fy - 1, z1 - 1, ctx.variant.floorBlock);

    // Central wastewater drainage channel + metal grate footbridge
    int midX = (x0 + x1) / 2;
    for (int z = z0 + 1; z <= z1 - 1; ++z) {
        w.setBlock(midX, fy - 1, z, BlockType::SewerWater);
    }
    int midZ = (z0 + z1) / 2;
    w.addProp({{static_cast<float>(midX) - 0.1f, static_cast<float>(fy) - 0.08f, static_cast<float>(midZ) - 0.6f},
               {static_cast<float>(midX) + 1.1f, static_cast<float>(fy), static_cast<float>(midZ) + 0.6f}},
              BlockType::Grate, true, false, true, 0, 0);
    // Overhead sewer pipe + green sewer lamp
    w.addProp({{static_cast<float>(x0 + 1) + 0.05f, static_cast<float>(cy) - 0.45f, static_cast<float>(z0 + 1)},
               {static_cast<float>(x0 + 1) + 0.30f, static_cast<float>(cy) - 0.20f, static_cast<float>(z1)}},
              BlockType::RustPlate, false, false, true, 0, 0);
    w.addProp({{static_cast<float>(x1) - 0.15f, static_cast<float>(fy) + 2.2f, static_cast<float>(midZ) - 0.2f},
               {static_cast<float>(x1), static_cast<float>(fy) + 2.5f, static_cast<float>(midZ) + 0.2f}},
              BlockType::SewerLamp, false, true, true, 0, 0);
}

} // namespace

void carveUtilityStarterTile(WorldGrid& w, const TileCarveContext& ctx, Rng& /*rng*/) {
    int x0 = ctx.worldX, z0 = ctx.worldZ;
    int x1 = x0 + ctx.sizeX - 1, z1 = z0 + ctx.sizeZ - 1;
    int fy = ctx.floorY;
    int cy = std::max(fy + 3, ctx.ceilingY);

    w.fillBox(x0, fy - 1, z0, x1, cy, z1, ctx.variant.wallBlock);
    w.fillBox(x0 + 1, fy, z0 + 1, x1 - 1, cy - 1, z1 - 1, BlockType::Air);
    w.fillBox(x0 + 1, fy - 1, z0 + 1, x1 - 1, fy - 1, z1 - 1, ctx.variant.floorBlock);
    w.fillBox(x0 + 1, cy, z0 + 1, x1 - 1, cy, z1 - 1, ctx.variant.ceilingBlock);

    // Cold industrial ceiling fixture + starter survival furniture (desk, locker, crate, floor vent)
    float cx = static_cast<float>(x0 + x1 + 1) * 0.5f;
    float cz = static_cast<float>(z0 + z1 + 1) * 0.5f;
    w.addProp({{cx - 0.35f, static_cast<float>(cy) - 0.10f, cz - 0.18f},
               {cx + 0.35f, static_cast<float>(cy), cz + 0.18f}},
              BlockType::ReactorGlow, false, true, true, 0, 0);
    // Corner locker against West wall
    w.addProp({{static_cast<float>(x0 + 1) + 0.05f, static_cast<float>(fy), static_cast<float>(z0 + 1) + 0.25f},
               {static_cast<float>(x0 + 1) + 0.80f, static_cast<float>(fy) + 2.05f, static_cast<float>(z0 + 1) + 1.15f}},
              BlockType::TechPanel, true, false, true, 0, 0);
    // Wooden supply table against North wall
    float tx0 = cx - 0.85f;
    float tz0 = static_cast<float>(z0 + 1) + 0.12f;
    w.addProp({{tx0, static_cast<float>(fy) + 0.72f, tz0},
               {tx0 + 1.70f, static_cast<float>(fy) + 0.82f, tz0 + 0.80f}},
              BlockType::WoodWarm, true, false, true, 0, 0);
    w.addProp({{tx0 + 0.06f, static_cast<float>(fy), tz0 + 0.06f},
               {tx0 + 0.18f, static_cast<float>(fy) + 0.72f, tz0 + 0.74f}},
              BlockType::DarkSteel, true, false, true, 0, 0);
    w.addProp({{tx0 + 1.52f, static_cast<float>(fy), tz0 + 0.06f},
               {tx0 + 1.64f, static_cast<float>(fy) + 0.72f, tz0 + 0.74f}},
              BlockType::DarkSteel, true, false, true, 0, 0);
    // Grounded crate in SW corner
    w.addProp({{static_cast<float>(x0 + 1) + 0.20f, static_cast<float>(fy), static_cast<float>(z1 - 1) - 0.15f},
               {static_cast<float>(x0 + 1) + 1.00f, static_cast<float>(fy) + 0.80f, static_cast<float>(z1 - 1) + 0.65f}},
              BlockType::HazardStripe, true, false, true, 0, 0);
}

void carveUtilityCorridorTile(WorldGrid& w, const TileCarveContext& ctx, Rng& rng,
                              CorridorKind kind) {
    int x0 = ctx.worldX, z0 = ctx.worldZ;
    int x1 = x0 + ctx.sizeX - 1, z1 = z0 + ctx.sizeZ - 1;
    int fy = ctx.floorY;
    int ceilH = std::clamp(ctx.ceilingY - fy, 3, 6);
    int cy = fy + ceilH;

    w.fillBox(x0, fy - 1, z0, x1, cy, z1, ctx.variant.wallBlock);
    w.fillBox(x0 + 1, fy, z0 + 1, x1 - 1, cy - 1, z1 - 1, BlockType::Air);
    w.fillBox(x0 + 1, fy - 1, z0 + 1, x1 - 1, fy - 1, z1 - 1, ctx.variant.floorBlock);
    w.fillBox(x0 + 1, cy, z0 + 1, x1 - 1, cy, z1 - 1, ctx.variant.ceilingBlock);

    // Run REAL in-game UtilityProps::populateCorridor (lamps, lockers, cabinets, crates, pipes, burrows!)
    CorridorSegment seg;
    bool alongX = (ctx.sizeX > ctx.sizeZ);
    seg.alongX = alongX;
    seg.kind = kind;
    seg.zone = (kind == CorridorKind::ServiceBypass) ? UtilityZone::ClutteredBurrows
             : (kind == CorridorKind::TechHall)      ? UtilityZone::BlackoutDark
                                                     : UtilityZone::EmergencyAmber;
    seg.height = ceilH;
    seg.width = std::max(1, (alongX ? ctx.sizeZ : ctx.sizeX) - 2);
    if (alongX) {
        seg.x0 = x0 + 1; seg.x1 = x1 - 1;
        seg.z0 = seg.z1 = z0 + 1;
    } else {
        seg.x0 = seg.x1 = x0 + 1;
        seg.z0 = z0 + 1; seg.z1 = z1 - 1;
    }

    std::vector<PointLight3D> lights;
    std::vector<LockerPlacement> lockers;
    std::vector<DoubleCabinetPlacement> cabinets;
    std::vector<LootSurface> loot;
    std::vector<RatBurrowPlacement> burrows;
    std::vector<PipeHazardPlacement> pipes;
    int steamC = 0, gasC = 0;
    GameSettings gs;
    Vec3 farSpawn{static_cast<float>(x0) - 50.0f, static_cast<float>(fy), static_cast<float>(z0) - 50.0f};
    gen_detail::populateCorridor(w, seg, lights, lockers, cabinets, loot, burrows, pipes,
                                 steamC, gasC, farSpawn, gs, rng);
}

void carveUtilityCorridor3mTile(WorldGrid& w, const TileCarveContext& ctx, Rng& rng) {
    carveUtilityCorridorTile(w, ctx, rng, CorridorKind::MainTransit);
}

void carveUtilityCollector5mTile(WorldGrid& w, const TileCarveContext& ctx, Rng& rng) {
    carveUtilityCorridorTile(w, ctx, rng, CorridorKind::TechHall);
}

void carveUtilityServiceBypassTile(WorldGrid& w, const TileCarveContext& ctx, Rng& rng) {
    carveUtilityCorridorTile(w, ctx, rng, CorridorKind::ServiceBypass);
}

void carveUtilityPipeJunctionTile(WorldGrid& w, const TileCarveContext& ctx, Rng& rng) {
    carveRealUtilityPoiTile(w, ctx, rng, UtilityPoiType::PipeJunction,
                            UtilityZone::BlackoutDark, UtilityCluster::ThermalCore);
}

void carveUtilityHatchRoomTile(WorldGrid& w, const TileCarveContext& ctx, Rng& /*rng*/) {
    int x0 = ctx.worldX, z0 = ctx.worldZ;
    int x1 = x0 + ctx.sizeX - 1, z1 = z0 + ctx.sizeZ - 1;
    int fy = ctx.floorY;
    int cy = std::max(fy + 3, ctx.ceilingY);

    w.fillBox(x0, fy - 1, z0, x1, cy, z1, ctx.variant.wallBlock);
    w.fillBox(x0 + 1, fy, z0 + 1, x1 - 1, cy - 1, z1 - 1, BlockType::Air);
    w.fillBox(x0 + 1, fy - 1, z0 + 1, x1 - 1, fy - 1, z1 - 1, ctx.variant.floorBlock);
    w.fillBox(x0 + 1, cy, z0 + 1, x1 - 1, cy, z1 - 1, ctx.variant.ceilingBlock);

    int mx = (x0 + x1) / 2;
    int mz = (z0 + z1) / 2;
    // Open steel hatch shaft hole in floor + hazard curb + cold lamp
    w.setBlock(mx, fy - 1, mz, BlockType::Air);
    w.addProp({{static_cast<float>(mx) - 0.12f, static_cast<float>(fy) - 0.05f, static_cast<float>(mz) - 0.12f},
               {static_cast<float>(mx) + 1.12f, static_cast<float>(fy) + 0.06f, static_cast<float>(mz) + 1.12f}},
              BlockType::HazardStripe, false, false, true, 0, 0);
    w.addProp({{static_cast<float>(mx) + 0.15f, static_cast<float>(cy) - 0.12f, static_cast<float>(mz) + 0.15f},
               {static_cast<float>(mx) + 0.85f, static_cast<float>(cy), static_cast<float>(mz) + 0.85f}},
              BlockType::ReactorGlow, false, true, true, 0, 0);
}

void registerUtilityAndSewerCarvers() {
    auto& reg = TileCarverRegistry::instance();
    reg.registerCarver("utility_starter",        carveUtilityStarterTile);
    reg.registerCarver("utility_corridor_3m",    carveUtilityCorridor3mTile);
    reg.registerCarver("utility_collector_5m",   carveUtilityCollector5mTile);
    reg.registerCarver("utility_service_bypass", carveUtilityServiceBypassTile);
    reg.registerCarver("utility_pipe_junction",  carveUtilityPipeJunctionTile);
    reg.registerCarver("utility_hatch_room",     carveUtilityHatchRoomTile);
    reg.registerCarver("utility_boiler_hall",    carveUtilityBoilerTile);
    reg.registerCarver("utility_rack_warehouse", carveUtilityWarehouseTile);
    reg.registerCarver("utility_control_room",   carveUtilityControlTile);
    reg.registerCarver("utility_break_room",     carveUtilityBreakTile);
    reg.registerCarver("utility_transformer",    carveUtilityTransformerTile);
    reg.registerCarver("utility_workshop",       carveUtilityWorkshopTile);
    reg.registerCarver("sewer_drain_tunnel",     carveSewerTunnelTile);
}

TileSetConfig createUtilityComplexTileSetConfig() {
    registerUtilityAndSewerCarvers();

    TileSetConfig cfg;
    cfg.name = "MEGA Utility Complex (Flow Graph)";
    cfg.version = 1;
    cfg.defaultSeed = 404ULL;
    cfg.targetTileCount = 48;
    cfg.rootTileId = "utility_starter";
    cfg.regionGeneratorId = ""; // Unified BiomeFlowGraph generator (no legacy macro override!)
    cfg.flowGraph = createDefaultUtilityFlowGraph();

    cfg.lootTables = createDefaultTileSetConfig().lootTables;

    // 1. Starter Room (8x8 shell around 6x6 interior) — REAL Starter Room furniture!
    {
        TileTypeDef t;
        t.id = "utility_starter"; t.name = "Starter Room"; t.category = TileCategory::Junction;
        t.width = 8; t.depth = 8; t.baseFloorY = 1; t.baseCeilingY = 5;
        t.spawnWeight = 0.0f; t.allowRotation = false; t.carverId = "utility_starter";
        t.ports = {
            {PortSide::East, 3, 0, 0, 2, 3, "corridor_3m", false}
        };
        t.variants = {{"cold_concrete", "Cold Utility", 1.0f, BlockType::Concrete, BlockType::TechPanel, BlockType::DarkSteel, BlockType::RustPlate, 0, false, false, false, {}, {}}};
        cfg.tiles.push_back(std::move(t));
    }

    // 2. Boiler & Pump Hall (12x14, H=6m) — REAL UtilityRooms.cpp BoilerHall carver!
    {
        TileTypeDef t;
        t.id = "utility_boiler_hall"; t.name = "Boiler & Pump Hall"; t.category = TileCategory::Room;
        t.width = 12; t.depth = 14; t.baseFloorY = 1; t.baseCeilingY = 7;
        t.spawnWeight = 1.0f; t.carverId = "utility_boiler_hall";
        t.ports = {
            {PortSide::South, 5, 0, 0, 2, 3, "corridor_3m", false},
            {PortSide::North, 5, 0, 0, 2, 3, "corridor_3m", false}
        };
        t.variants = {{"boiler", "Thermal Core", 1.0f, BlockType::Concrete, BlockType::TechPanel, BlockType::DarkSteel, BlockType::RustPlate, 0, false, false, false, {}, {}}};
        cfg.tiles.push_back(std::move(t));
    }

    // 3. Rack Warehouse (11x13, H=5m) — REAL UtilityRooms.cpp RackWarehouse carver!
    {
        TileTypeDef t;
        t.id = "utility_rack_warehouse"; t.name = "Rack Warehouse"; t.category = TileCategory::Room;
        t.width = 11; t.depth = 13; t.baseFloorY = 1; t.baseCeilingY = 6;
        t.spawnWeight = 1.1f; t.carverId = "utility_rack_warehouse";
        t.ports = {
            {PortSide::South, 4, 0, 0, 2, 3, "corridor_3m", false},
            {PortSide::East,  5, 0, 0, 2, 3, "corridor_3m", false}
        };
        t.variants = {{"warehouse", "Cargo Bays", 1.0f, BlockType::Concrete, BlockType::TechPanel, BlockType::DarkSteel, BlockType::HazardStripe, 0, false, false, false, {}, {}}};
        cfg.tiles.push_back(std::move(t));
    }

    // 4. Security Control Room (8x8, H=3m) — REAL UtilityRooms.cpp ControlRoom carver!
    {
        TileTypeDef t;
        t.id = "utility_control_room"; t.name = "Security Control Room"; t.category = TileCategory::Room;
        t.width = 8; t.depth = 8; t.baseFloorY = 1; t.baseCeilingY = 4;
        t.spawnWeight = 0.9f; t.carverId = "utility_control_room";
        t.ports = {
            {PortSide::South, 3, 0, 0, 1, 2, "corridor_3m", false}
        };
        t.variants = {{"control", "Security Post", 1.0f, BlockType::Concrete, BlockType::GreyTile, BlockType::DarkSteel, BlockType::TechPanel, 0, false, false, false, {}, {}}};
        cfg.tiles.push_back(std::move(t));
    }

    // 5. Staff Break Room (8x9, H=3m) — REAL UtilityRooms.cpp BreakRoom carver!
    {
        TileTypeDef t;
        t.id = "utility_break_room"; t.name = "Staff Break Room"; t.category = TileCategory::Room;
        t.width = 8; t.depth = 9; t.baseFloorY = 1; t.baseCeilingY = 4;
        t.spawnWeight = 0.95f; t.carverId = "utility_break_room";
        t.ports = {
            {PortSide::South, 3, 0, 0, 1, 2, "corridor_3m", false}
        };
        t.variants = {{"breakroom", "Staff Quarters", 1.0f, BlockType::Concrete, BlockType::GreyTile, BlockType::DarkSteel, BlockType::WoodWarm, 0, false, false, false, {}, {}}};
        cfg.tiles.push_back(std::move(t));
    }

    // 6. Transformer Room (10x11, H=5m) — REAL UtilityRooms.cpp TransformerRoom carver!
    {
        TileTypeDef t;
        t.id = "utility_transformer"; t.name = "Transformer Substation"; t.category = TileCategory::Room;
        t.width = 10; t.depth = 11; t.baseFloorY = 1; t.baseCeilingY = 6;
        t.spawnWeight = 0.85f; t.carverId = "utility_transformer";
        t.ports = {
            {PortSide::South, 4, 0, 0, 2, 3, "corridor_3m", false}
        };
        t.variants = {{"transformer", "High Voltage", 1.0f, BlockType::Concrete, BlockType::TechPanel, BlockType::DarkSteel, BlockType::HazardStripe, 0, false, false, false, {}, {}}};
        cfg.tiles.push_back(std::move(t));
    }

    // 7. Maintenance Workshop (10x11, H=4m) — REAL UtilityRooms.cpp MaintenanceWorkshop carver!
    {
        TileTypeDef t;
        t.id = "utility_workshop"; t.name = "Maintenance Workshop"; t.category = TileCategory::Room;
        t.width = 10; t.depth = 11; t.baseFloorY = 1; t.baseCeilingY = 5;
        t.spawnWeight = 1.0f; t.carverId = "utility_workshop";
        t.ports = {
            {PortSide::South, 4, 0, 0, 2, 3, "corridor_3m", false},
            {PortSide::West,  4, 0, 0, 2, 3, "corridor_3m", false}
        };
        t.variants = {{"workshop", "Tool Bay", 1.0f, BlockType::Concrete, BlockType::TechPanel, BlockType::DarkSteel, BlockType::RustPlate, 0, false, false, false, {}, {}}};
        cfg.tiles.push_back(std::move(t));
    }

    // 8. Utility Corridor 3m (5x12, H=4m) — REAL populated corridor with lamps, lockers, pipes & burrows!
    {
        TileTypeDef t;
        t.id = "utility_corridor_3m"; t.name = "Utility Corridor (3m)"; t.category = TileCategory::Corridor;
        t.width = 5; t.depth = 12; t.baseFloorY = 1; t.baseCeilingY = 5;
        t.spawnWeight = 2.8f; t.carverId = "utility_corridor_3m";
        t.ports = {
            {PortSide::North, 1, 0, 0, 3, 3, "corridor_3m", false},
            {PortSide::South, 1, 0, 0, 3, 3, "corridor_3m", false},
            {PortSide::East,  5, 0, 0, 2, 3, "corridor_3m", false}
        };
        t.variants = {{"concrete", "Concrete Hall", 1.0f, BlockType::Concrete, BlockType::TechPanel, BlockType::DarkSteel, BlockType::RustPlate, 0, false, false, false, {}, {}}};
        cfg.tiles.push_back(std::move(t));
    }

    // 9. Industrial Ring Collector 5m (7x12, H=5m) — REAL wide populated industrial collector!
    {
        TileTypeDef t;
        t.id = "utility_collector_5m"; t.name = "Industrial Collector (5m)"; t.category = TileCategory::Corridor;
        t.width = 7; t.depth = 12; t.baseFloorY = 1; t.baseCeilingY = 6;
        t.spawnWeight = 1.6f; t.carverId = "utility_collector_5m";
        t.ports = {
            {PortSide::North, 1, 0, 0, 5, 4, "corridor_3m", false},
            {PortSide::South, 1, 0, 0, 5, 4, "corridor_3m", false},
            {PortSide::East,  5, 0, 0, 2, 3, "corridor_3m", false},
            {PortSide::West,  5, 0, 0, 2, 3, "corridor_3m", false}
        };
        t.variants = {{"collector", "Wide Ring Collector", 1.0f, BlockType::Concrete, BlockType::TechPanel, BlockType::DarkSteel, BlockType::RustPlate, 0, false, true, false, {}, {}}};
        cfg.tiles.push_back(std::move(t));
    }

    // 10. Narrow Service Bypass 2m (4x10, H=3m) — REAL cluttered pipe/burrow bypass!
    {
        TileTypeDef t;
        t.id = "utility_service_bypass"; t.name = "Service Bypass (2m)"; t.category = TileCategory::Corridor;
        t.width = 4; t.depth = 10; t.baseFloorY = 1; t.baseCeilingY = 4;
        t.spawnWeight = 1.1f; t.carverId = "utility_service_bypass";
        t.ports = {
            {PortSide::North, 1, 0, 0, 2, 2, "corridor_3m", false},
            {PortSide::South, 1, 0, 0, 2, 2, "corridor_3m", false}
        };
        t.variants = {{"service", "Pipe Service Tunnel", 1.0f, BlockType::Concrete, BlockType::TechPanel, BlockType::DarkSteel, BlockType::RustPlate, 0, false, false, false, {}, {}}};
        cfg.tiles.push_back(std::move(t));
    }

    // 11. Pipe Junction Hub (7x7, H=5m) — REAL central pillar + risers + valve!
    {
        TileTypeDef t;
        t.id = "utility_pipe_junction"; t.name = "Pipe Junction Hub"; t.category = TileCategory::Junction;
        t.width = 7; t.depth = 7; t.baseFloorY = 1; t.baseCeilingY = 6;
        t.spawnWeight = 0.7f; t.carverId = "utility_pipe_junction";
        t.ports = {
            {PortSide::North, 2, 0, 0, 3, 3, "corridor_3m", false},
            {PortSide::South, 2, 0, 0, 3, 3, "corridor_3m", false},
            {PortSide::East,  2, 0, 0, 3, 3, "corridor_3m", false},
            {PortSide::West,  2, 0, 0, 3, 3, "corridor_3m", false}
        };
        t.variants = {{"pipe_hub", "Valve & Riser Hub", 1.0f, BlockType::Concrete, BlockType::TechPanel, BlockType::DarkSteel, BlockType::RustPlate, 0, false, false, false, {}, {}}};
        cfg.tiles.push_back(std::move(t));
    }

    // 12. Sewer Hatch Room (5x5, H=4m) — REAL floor hatch access to CorrosionSewers!
    {
        TileTypeDef t;
        t.id = "utility_hatch_room"; t.name = "Sewer Hatch Room"; t.category = TileCategory::Shaft;
        t.width = 5; t.depth = 5; t.baseFloorY = 1; t.baseCeilingY = 5;
        t.spawnWeight = 0.5f; t.carverId = "utility_hatch_room";
        t.ports = {
            {PortSide::South, 2, 0, 0, 1, 2, "corridor_3m", false},
            {PortSide::Down,  2, 2, 0, 1, 1, "hatch_shaft", false}
        };
        t.variants = {{"hatch", "Steel Hatch Shaft", 1.0f, BlockType::Concrete, BlockType::Grate, BlockType::DarkSteel, BlockType::HazardStripe, 0, false, false, false, {}, {}}};
        cfg.tiles.push_back(std::move(t));
    }

    cfg.interactions = {
        {"*", "corridor_3m", "*", "corridor_3m", true, 1.0f, 0, 0.12f, 0.04f},
        {"*", "corridor_3m", "utility_control_room", "corridor_3m", true, 1.0f, 2, 0.90f, 0.35f},
        {"*", "corridor_3m", "utility_break_room", "corridor_3m", true, 1.0f, 2, 0.85f, 0.20f},
        {"utility_boiler_hall", "*", "utility_boiler_hall", "*", false, 0.0f, 3, 0.0f, 0.0f}
    };

    return cfg;
}

TileSetConfig createSewerTileSetConfig() {
    registerUtilityAndSewerCarvers();

    TileSetConfig cfg;
    cfg.name = "MEGA Corrosion Sewers (Flow Graph)";
    cfg.version = 1;
    cfg.defaultSeed = 404ULL;
    cfg.targetTileCount = 36;
    cfg.rootTileId = "sewer_drain_tunnel";
    cfg.regionGeneratorId = ""; // Unified BiomeFlowGraph (no legacy macro override!)
    cfg.flowGraph.enabled = true;
    cfg.flowGraph.spineLength = 10;
    cfg.flowGraph.spineSegmentMeters = 10;
    cfg.flowGraph.spineWidth = 5;
    cfg.flowGraph.spineHeight = 4;
    cfg.flowGraph.spineTurnChance = 0.25f;
    {
        ClusterDef c;
        c.id = "sewer_cistern_wing";
        c.name = "Cistern & Drain Wing";
        c.colorR = 0.30f; c.colorG = 0.75f; c.colorB = 0.65f;
        c.mode = ClusterStructureMode::SemiStructured;
        c.chaos = 0.35f;
        c.stages = {
            {"1. Drain Junction", {"sewer_junction"}, 1, 1, {"sewer_drain_tunnel"}, 0.45f},
            {"2. Cistern Hall",   {"sewer_cistern"},  1, 1, {}, 0.0f}
        };
        cfg.flowGraph.clusters.push_back(std::move(c));
        cfg.flowGraph.branchRules = {
            {"Side Cistern Branch", true, 0.50f, BranchSideMode::Both, 2, 4, true, 8, 4, "sewer_cistern_wing", ""}
        };
    }

    cfg.lootTables = createDefaultTileSetConfig().lootTables;

    {
        TileTypeDef t;
        t.id = "sewer_drain_tunnel"; t.name = "Sewer Drain Tunnel"; t.category = TileCategory::Corridor;
        t.width = 6; t.depth = 10; t.baseFloorY = -5; t.baseCeilingY = -1;
        t.spawnWeight = 2.5f; t.carverId = "sewer_drain_tunnel";
        t.ports = {
            {PortSide::North, 2, 0, 0, 2, 3, "sewer_drain", false},
            {PortSide::South, 2, 0, 0, 2, 3, "sewer_drain", false}
        };
        t.variants = {{"wet_brick", "Damp Sewer Brick", 1.0f, BlockType::SewerBrick, BlockType::SewerFloor, BlockType::Concrete, BlockType::RustPlate, 0, true, false, false, {}, {}}};
        cfg.tiles.push_back(std::move(t));
    }

    {
        TileTypeDef t;
        t.id = "sewer_junction"; t.name = "Sewer T-Junction"; t.category = TileCategory::Junction;
        t.width = 7; t.depth = 7; t.baseFloorY = -5; t.baseCeilingY = -1;
        t.spawnWeight = 1.4f; t.carverId = "sewer_drain_tunnel";
        t.ports = {
            {PortSide::North, 2, 0, 0, 2, 3, "sewer_drain", false},
            {PortSide::South, 2, 0, 0, 2, 3, "sewer_drain", false},
            {PortSide::East,  2, 0, 0, 2, 3, "sewer_drain", false},
            {PortSide::West,  2, 0, 0, 2, 3, "sewer_drain", false}
        };
        t.variants = {{"wet_brick", "Damp Sewer Junction", 1.0f, BlockType::SewerBrick, BlockType::SewerFloor, BlockType::Concrete, BlockType::RustPlate, 0, true, false, false, {}, {}}};
        cfg.tiles.push_back(std::move(t));
    }

    {
        TileTypeDef t;
        t.id = "sewer_cistern"; t.name = "Sewer Cistern Hall"; t.category = TileCategory::Room;
        t.width = 10; t.depth = 10; t.baseFloorY = -5; t.baseCeilingY = 0;
        t.spawnWeight = 0.8f; t.carverId = "sewer_drain_tunnel";
        t.ports = {
            {PortSide::South, 4, 0, 0, 2, 3, "sewer_drain", false}
        };
        t.variants = {{"cistern", "Flooded Cistern", 1.0f, BlockType::SewerBrick, BlockType::SewerFloor, BlockType::Concrete, BlockType::RustPlate, 0, true, false, false, {}, {}}};
        cfg.tiles.push_back(std::move(t));
    }

    cfg.interactions = {
        {"*", "sewer_drain", "*", "sewer_drain", true, 1.0f, 0, 0.10f, 0.0f}
    };
    return cfg;
}

} // namespace mega
