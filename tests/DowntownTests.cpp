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
