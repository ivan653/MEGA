#include <gtest/gtest.h>
#include "core/Config.hpp"
#include "world/Biome.hpp"
#include "world/WorldGrid.hpp"
#include "world/gen/DowntownInternal.hpp"
#include "world/gen/MegaGenerator.hpp"
#include <cmath>
#include <cstdio>
#include <fstream>

using namespace mega;

TEST(DowntownConfigTest, PerBiomeFogAndStreetLampConfigLoadsFromTempFile) {
    const std::string tmpPath = "/tmp/mega_downtown_cfg_test.cfg";
    {
        std::ofstream out(tmpPath, std::ios::trunc);
        out << "downtown_fog_start = 25.0\n"
            << "downtown_fog_end = 225.0\n"
            << "downtown_fog_density = 0.009\n"
            << "sewers_fog_start = 2.5\n"
            << "sewers_fog_end = 55.0\n"
            << "sewers_fog_density = 0.050\n"
            << "street_lamp_radius = 42.0\n"
            << "street_lamp_intensity = 2.10\n"
            << "courtyard_lamp_radius = 22.0\n"
            << "street_lamp_spacing = 30.0\n"
            << "street_lamp_flicker_chance = 0.05\n"
            << "window_light_chance = 0.05\n"
            << "start_biome = downtown\n";
    }

    GameSettings s = GameSettings::loadOrCreate(tmpPath);
    std::remove(tmpPath.c_str());

    BiomeFogConfig dtFog = getBiomeFog(BiomeType::Downtown, s);
    EXPECT_NEAR(dtFog.start, 25.0f, 1e-4f);
    EXPECT_NEAR(dtFog.end, 225.0f, 1e-4f);
    EXPECT_NEAR(dtFog.density, 0.009f, 1e-5f);

    BiomeFogConfig swFog = getBiomeFog(BiomeType::CorrosionSewers, s);
    EXPECT_NEAR(swFog.start, 2.5f, 1e-4f);
    EXPECT_NEAR(swFog.end, 55.0f, 1e-4f);
    EXPECT_NEAR(swFog.density, 0.050f, 1e-5f);

    EXPECT_NEAR(s.streetLampRadius, 42.0f, 1e-4f);
    EXPECT_NEAR(s.streetLampIntensity, 2.10f, 1e-4f);
    EXPECT_NEAR(s.courtyardLampRadius, 22.0f, 1e-4f);
    EXPECT_NEAR(s.streetLampSpacing, 30.0f, 1e-4f);
    EXPECT_NEAR(s.streetLampFlickerChance, 0.05f, 1e-4f);
    EXPECT_NEAR(s.windowLightChance, 0.05f, 1e-4f);
    EXPECT_EQ(s.startBiome, "downtown");
}

TEST(DowntownEngineTest, TranslucentGlassAndHighVerticalBounds) {
    WorldGrid w = WorldGrid::createInfinite(BlockType::Air);
    EXPECT_TRUE(w.inBounds(0, 0, 0));
    EXPECT_TRUE(w.inBounds(0, downtown::CEILING_Y, 0));
    EXPECT_TRUE(w.inBounds(0, -16, 0));
    EXPECT_FALSE(w.inBounds(0, cfg::WORLD_MAX_Y, 0));

    w.setBlock(12, 80, 12, BlockType::Glass);
    Cell c = w.getCell(12, 80, 12);
    EXPECT_EQ(c.type, BlockType::Glass);
    EXPECT_TRUE(c.isSolid());
    EXPECT_FALSE(c.isOpaque());
    EXPECT_TRUE(c.isTranslucent());
}

TEST(DowntownGenTest, MacroGridStreetsBlocksAndDimensionsMatchSpec) {
    const uint64_t seed = 0xD0B701234567ULL;
    auto xBands = downtown::queryAxisBands(seed, 0, -256, 512);
    auto zBands = downtown::queryAxisBands(seed, 1, -256, 512);
    ASSERT_GE(xBands.size(), 2u);
    ASSERT_GE(zBands.size(), 2u);

    for (const auto& b : xBands) {
        EXPECT_EQ(b.roadStart - b.streetStart, downtown::SIDEWALK_WIDTH); // 10m sidewalk
        EXPECT_EQ(b.roadEnd - b.roadStart, downtown::ROAD_WIDTH);         // 30m road
        EXPECT_EQ(b.streetEnd - b.roadEnd, downtown::SIDEWALK_WIDTH);     // 10m sidewalk
        int blockLen = b.blockEnd - b.blockStart;
        EXPECT_GE(blockLen, downtown::BLOCK_MIN_SIZE);                    // >= 100m
        EXPECT_LE(blockLen, downtown::BLOCK_MAX_SIZE);                    // <= 300m
    }

    for (const auto& bx : xBands) {
        for (const auto& bz : zBands) {
            auto blk = downtown::describeBlock(seed, bx, bz);
            EXPECT_GE(blk.height, 50);
            EXPECT_LE(blk.height, 100);
            EXPECT_EQ(blk.height % downtown::FLOOR_HEIGHT, 0);
            EXPECT_GE(blk.depth, downtown::BUILDING_MIN_DEPTH);
            EXPECT_LE(blk.depth, downtown::BUILDING_MAX_DEPTH);
            EXPECT_TRUE(blk.hasCourtyard);
        }
    }
}

TEST(DowntownGenTest, GeneratesCeilingStreetsLampsBuildingsSkybridgesAndLadders) {
    GameSettings settings;
    settings.streamRadius = 1;
    settings.streetLampRadius = 36.0f;
    settings.streetLampSpacing = 30.0f;

    MegaResult res = MegaGenerator::generateBiome(BiomeType::Downtown, 0x123456789ABCDEF0ULL, settings);
    EXPECT_EQ(res.activeBiome, BiomeType::Downtown);

    // Flat concrete ceiling at Y = 150m
    EXPECT_EQ(res.world.getBlock(25, downtown::CEILING_Y, 65), BlockType::Concrete);
    EXPECT_EQ(res.world.getBlock(45, downtown::CEILING_Y, 65), BlockType::Concrete);
    EXPECT_EQ(res.world.getBlock(25, downtown::CEILING_Y - 1, 65), BlockType::Air);

    // Street 0 ground: [0..9] sidewalk, [10..39] 30m road, [40..49] sidewalk
    EXPECT_EQ(res.world.getBlock(5, 0, 80), BlockType::TechPanel);
    EXPECT_EQ(res.world.getBlock(25, 0, 80), BlockType::DarkSteel);
    EXPECT_EQ(res.world.getBlock(45, 0, 80), BlockType::TechPanel);

    // Streetlamps use configured radius & ~1/20 flicker
    EXPECT_GT(res.downtownStreetLampsCreated, 10);
    bool foundConfiguredStreetRadius = false;
    bool foundCourtyardLamp = false;
    for (const auto& l : res.pointLights) {
        if (std::abs(l.radius - settings.streetLampRadius) < 0.01f && l.pos.y > 9.0f) {
            foundConfiguredStreetRadius = true;
        }
        if (std::abs(l.radius - settings.courtyardLampRadius) < 0.01f && l.pos.y > 4.0f && l.pos.y < 7.0f) {
            foundCourtyardLamp = true;
        }
    }
    EXPECT_TRUE(foundConfiguredStreetRadius);
    EXPECT_TRUE(foundCourtyardLamp);

    // Buildings, lit windows (~1/20), elevator ladders, skybridges, and translucent glass props
    EXPECT_GT(res.downtownBuildingsCreated, 0);
    EXPECT_GT(res.downtownTotalWindowsCreated, 100);
    EXPECT_GT(res.downtownLitWindowsCreated, 0);
    float litRatio = static_cast<float>(res.downtownLitWindowsCreated) /
                     static_cast<float>(res.downtownTotalWindowsCreated);
    EXPECT_GT(litRatio, 0.01f);
    EXPECT_LT(litRatio, 0.12f);

    EXPECT_GT(res.ladders.size(), 0u);
    EXPECT_GT(res.downtownSkybridgesCreated, 0);

    bool foundSkybridgeGlass = false;
    for (const auto& p : res.world.props()) {
        if (p.material == BlockType::Glass) {
            float h = p.box.max.y - p.box.min.y;
            if (std::abs(h - downtown::SKYBRIDGE_WIN_HEIGHT) < 0.05f && p.box.min.y > 10.0f) {
                foundSkybridgeGlass = true;
                break;
            }
        }
    }
    EXPECT_TRUE(foundSkybridgeGlass);
}

TEST(DowntownInteriorTest, GroceryStoreAndCafeInteriorsMatchSpecifications) {
    MegaResult res(BiomeType::Downtown);
    res.seed = 0xCAFE5011ULL;

    // Build a grocery store at (30, 30) facing +Z and a cafe at (70, 30) facing +Z inside region (0, 0)
    downtown::buildGroceryStore(res, 30, 30, 0, 1, 0, 128, 0, 128, 0, 0);
    downtown::buildCafe(res, 70, 30, 0, 1, 0, 128, 0, 128, 0, 0);

    EXPECT_EQ(res.downtownShopsCreated, 1);
    EXPECT_EQ(res.downtownCafesCreated, 1);

    // Grocery store shell: grey tile floor, white tile lower walls (y=1..2), green paint upper walls (y=3..4), white ceiling (y=5)
    EXPECT_EQ(res.world.getBlock(30, 0, 38), BlockType::GreyTile);
    EXPECT_EQ(res.world.getBlock(30, 5, 38), BlockType::WhitePaint);
    EXPECT_EQ(res.world.getBlock(30, 1, 46), BlockType::WhiteTile);
    EXPECT_EQ(res.world.getBlock(30, 2, 46), BlockType::WhiteTile);
    EXPECT_EQ(res.world.getBlock(30, 3, 46), BlockType::GreenPaint);
    EXPECT_EQ(res.world.getBlock(30, 4, 46), BlockType::GreenPaint);
    EXPECT_EQ(res.world.getBlock(30, 1, 30), BlockType::Air);   // Open doorway
    EXPECT_EQ(res.world.getBlock(26, 2, 30), BlockType::Glass); // Storefront window

    // Cafe shell: grey tile floor, black-white mosaic lower walls (y=1..2), white paint upper walls (y=3..4), white ceiling (y=5)
    EXPECT_EQ(res.world.getBlock(70, 0, 38), BlockType::GreyTile);
    EXPECT_EQ(res.world.getBlock(70, 5, 38), BlockType::WhitePaint);
    EXPECT_EQ(res.world.getBlock(70, 1, 46), BlockType::BlackWhiteMosaic);
    EXPECT_EQ(res.world.getBlock(70, 2, 46), BlockType::BlackWhiteMosaic);
    EXPECT_EQ(res.world.getBlock(70, 3, 46), BlockType::WhitePaint);
    EXPECT_EQ(res.world.getBlock(70, 4, 46), BlockType::WhitePaint);

    // Verify key props across grocery store & cafe
    bool hasGroceryGoods = false, hasBakeryGoods = false, hasGranite = false;
    bool hasRedLeather = false, hasPortrait = false, hasMenu = false;
    int clockCount = 0, warmBulbCount = 0;
    for (const auto& p : res.world.props()) {
        if (p.material == BlockType::GroceryGoods) hasGroceryGoods = true;
        if (p.material == BlockType::BakeryGoods) hasBakeryGoods = true;
        if (p.material == BlockType::Granite) hasGranite = true;
        if (p.material == BlockType::RedLeather) hasRedLeather = true;
        if (p.material == BlockType::PortraitLenin && p.stretchUV) hasPortrait = true;
        if (p.material == BlockType::CafeMenuBoard && p.stretchUV) hasMenu = true;
        if (p.material == BlockType::WallClock && p.stretchUV) clockCount++;
        if (p.material == BlockType::WarmBulb && p.emissive) warmBulbCount++;
    }
    EXPECT_TRUE(hasGroceryGoods);
    EXPECT_TRUE(hasBakeryGoods);
    EXPECT_TRUE(hasGranite);
    EXPECT_TRUE(hasRedLeather);
    EXPECT_TRUE(hasPortrait);
    EXPECT_TRUE(hasMenu);
    EXPECT_GE(clockCount, 3);    // 2 wall clocks (shop + cafe) + scale dial face
    EXPECT_EQ(warmBulbCount, 8); // 4 bulbs in shop + 4 bulbs in cafe
    EXPECT_EQ(res.pointLights.size(), 4u); // 2 warm lights in shop + 2 warm lights in cafe
}

TEST(DowntownInteriorTest, ResidentialStairwellsAndApartmentsGenerateCleanly) {
    MegaResult res(BiomeType::Downtown);
    res.seed = 0xA9A70001ULL;

    downtown::DowntownBlock blk;
    blk.height = 16; // 4 floors
    blk.depth = 18;  // 38.0m x 18.0m blueprint depth
    blk.hasCourtyard = true;

    // Place a 38m x 18m standard residential section entering at (64, 20) facing +Z (rX=-1, rZ=0)
    downtown::buildStandardPanelSection(res, blk, 64, 20, 0, 1, 0, 0, 128, 0, 128, 0, 0);

    EXPECT_EQ(res.downtownStairwellsCreated, 1);
    EXPECT_EQ(res.downtownApartmentsCreated, 12); // 3 apartments per floor x 4 floors

    // Stairwell core GreyTile floor & open stair shaft on floor 1 (xBp=17, zBp=15 -> rt=-2, fwd=2 -> x=66, z=22)
    EXPECT_EQ(res.world.getBlock(66, 0, 22), BlockType::GreyTile);
    EXPECT_EQ(res.world.getBlock(66, 4, 22), BlockType::Air);

    // Living room wood floor & top ceiling (xBp=4, zBp=4 -> rt=-15, fwd=13 -> x=79, z=33)
    EXPECT_EQ(res.world.getBlock(79, 0, 33), BlockType::WoodWarm);
    EXPECT_EQ(res.world.getBlock(79, 16, 33), BlockType::WhitePaint);

    // Verify 0.50m Concrete exterior/core walls, 0.10m Glass window panes, 0.15m WhitePaint partitions,
    // 0.35m stair steps, NO placeholder furniture, WarmBulb & ReactorGlow lamps, and loot containers
    bool hasExtWall50cm = false, hasGlassPane10cm = false, hasThinPartition15cm = false;
    bool hasStairStep = false, hasPlaceholderFurniture = false, hasWarmBulb = false, hasReactorGlow = false;
    for (const auto& p : res.world.props()) {
        float dx = p.box.max.x - p.box.min.x;
        float dy = p.box.max.y - p.box.min.y;
        float dz = p.box.max.z - p.box.min.z;
        if (p.material == BlockType::Concrete && (std::abs(dx - 0.50f) < 0.02f || std::abs(dz - 0.50f) < 0.02f)) {
            hasExtWall50cm = true;
        }
        if (p.material == BlockType::Glass && (std::abs(dx - 0.10f) < 0.02f || std::abs(dz - 0.10f) < 0.02f)) {
            hasGlassPane10cm = true;
        }
        if (p.material == BlockType::WhitePaint && (std::abs(dx - 0.15f) < 0.02f || std::abs(dz - 0.15f) < 0.02f)) {
            hasThinPartition15cm = true;
        }
        if (p.material == BlockType::Concrete && std::abs(dy - 0.55f) < 0.02f) {
            hasStairStep = true;
        }
        if (p.material == BlockType::TechPanel && std::abs(dy - 0.80f) < 0.02f) {
            hasPlaceholderFurniture = true;
        }
        if (p.material == BlockType::WarmBulb && p.emissive) hasWarmBulb = true;
        if (p.material == BlockType::ReactorGlow && p.emissive) hasReactorGlow = true;
    }
    EXPECT_TRUE(hasExtWall50cm);
    EXPECT_TRUE(hasGlassPane10cm);
    EXPECT_TRUE(hasThinPartition15cm);
    EXPECT_TRUE(hasStairStep);
    EXPECT_FALSE(hasPlaceholderFurniture);
    EXPECT_TRUE(hasWarmBulb);
    EXPECT_TRUE(hasReactorGlow);
    EXPECT_GE(res.roomDoors.size(), 54u);
    EXPECT_GE(res.cabinets.size(), 4u);
    EXPECT_GE(res.lockers.size(), 4u);
    EXPECT_FALSE(res.lootSurfaces.empty());
    EXPECT_FALSE(res.pointLights.empty());

    // Verify orientation-exact door heights & hollow locker hinge offset from interior center
    for (const auto& rd : res.roomDoors) {
        EXPECT_NEAR(rd.height, 2.15f, 0.02f);
        EXPECT_GE(rd.width, 0.80f);
        EXPECT_LE(rd.width, 1.05f);
    }
    for (const auto& lk : res.lockers) {
        Vec3 c = (lk.interiorBox.min + lk.interiorBox.max) * 0.5f;
        float distXZ = std::hypot(lk.hingePos.x - c.x, lk.hingePos.z - c.z);
        EXPECT_GT(distXZ, 0.25f);
    }

    // Verify FloorSlab infills seal the 1m voxel shaft cutout margins on floor 1 (y = 4.0..5.0)
    // For entry=(64,20), inDir=(0,1): worldX = 84.0 - xBp, worldZ = 38.0 - zBp
    auto hasFloorInfillAt = [&](float wx, float wz) {
        for (const auto& p : res.world.props()) {
            if (p.collidable && p.box.min.y <= 4.01f && p.box.max.y >= 4.99f &&
                wx >= p.box.min.x && wx <= p.box.max.x &&
                wz >= p.box.min.z && wz <= p.box.max.z) {
                return true;
            }
        }
        return false;
    };
    EXPECT_TRUE(hasFloorInfillAt(84.0f - 19.8f, 38.0f - 13.0f)); // Corridor between stairs & elevator
    EXPECT_TRUE(hasFloorInfillAt(84.0f - 21.0f, 38.0f - 15.5f)); // South lobby east of mid-landing
}

TEST(DowntownInteriorTest, DeepCorridorSectionGeneratesStraightCorridorAndCornerHallways) {
    MegaResult res(BiomeType::Downtown);
    res.seed = 0xBEEF5050ULL;

    downtown::DowntownBlock blk;
    blk.height = 8;  // 2 floors
    blk.depth = 40;  // 24x40m DBN parametric reference (Tail 6 + 2x Bay 12 + Head 10)
    blk.hasCourtyard = true;

    downtown::buildDeepCorridorSection(res, blk, 64, 20, 0, 1, 0, 0, 128, 0, 128, 0, 0);

    EXPECT_EQ(res.downtownStairwellsCreated, 1);
    EXPECT_EQ(res.downtownApartmentsCreated, 8); // 2 bays x 2 apts/bay x 2 floors

    // Central 3.5m GreyTile corridor & daylight WoodWarm apartment floor
    EXPECT_EQ(res.world.getBlock(64, 0, 40), BlockType::GreyTile);
    EXPECT_EQ(res.world.getBlock(64, 1, 40), BlockType::Air);
    EXPECT_EQ(res.world.getBlock(74, 0, 40), BlockType::WoodWarm);

    // Verify 0.50m Concrete walls, 0.10m Glass panes, 0.15m WhitePaint partitions,
    // WarmBulb & ReactorGlow lights, doors, and roof ladder
    bool hasWall50 = false, hasGlass10 = false, hasPart15 = false, hasWarm = false, hasGlow = false;
    for (const auto& p : res.world.props()) {
        float dx = p.box.max.x - p.box.min.x;
        float dz = p.box.max.z - p.box.min.z;
        if (p.material == BlockType::Concrete && (std::abs(dx - 0.50f) < 0.02f || std::abs(dz - 0.50f) < 0.02f)) hasWall50 = true;
        if (p.material == BlockType::Glass && (std::abs(dx - 0.10f) < 0.02f || std::abs(dz - 0.10f) < 0.02f)) hasGlass10 = true;
        if (p.material == BlockType::WhitePaint && (std::abs(dx - 0.15f) < 0.02f || std::abs(dz - 0.15f) < 0.02f)) hasPart15 = true;
        if (p.material == BlockType::WarmBulb && p.emissive) hasWarm = true;
        if (p.material == BlockType::ReactorGlow && p.emissive) hasGlow = true;
    }
    EXPECT_TRUE(hasWall50);
    EXPECT_TRUE(hasGlass10);
    EXPECT_TRUE(hasPart15);
    EXPECT_TRUE(hasWarm);
    EXPECT_TRUE(hasGlow);
    EXPECT_GE(res.roomDoors.size(), 56u);
    EXPECT_FALSE(res.pointLights.empty());
    EXPECT_EQ(res.ladders.size(), 1u);
}
