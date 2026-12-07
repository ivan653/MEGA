#include "world/gen/MegaGenerator.hpp"
#include "world/gen/ModularTileGenerator.hpp"
#include "world/gen/TileSetConfig.hpp"
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <string>

using namespace mega;

TEST(WorldGenEditorTests, DefaultTileSetIsValidAndExportsJsonAndCpp) {
    TileSetConfig cfg = createDefaultTileSetConfig();
    auto errs = validateTileSetConfig(cfg);
    EXPECT_TRUE(errs.empty()) << (errs.empty() ? "" : errs.front());

    const std::string jsonPath = "/tmp/mega_test_tileset.json";
    const std::string cppPath = "/tmp/mega_test_tileset_export.cpp";
    std::string ioErr;
    ASSERT_TRUE(saveTileSetToJson(jsonPath, cfg, &ioErr)) << ioErr;

    TileSetConfig loaded;
    ASSERT_TRUE(loadTileSetFromJson(jsonPath, loaded, &ioErr)) << ioErr;
    EXPECT_EQ(loaded.name, cfg.name);
    EXPECT_EQ(loaded.tiles.size(), cfg.tiles.size());
    EXPECT_EQ(loaded.interactions.size(), cfg.interactions.size());
    EXPECT_EQ(loaded.lootTables.size(), cfg.lootTables.size());
    EXPECT_EQ(loaded.rootTileId, cfg.rootTileId);

    ASSERT_TRUE(exportTileSetToCpp(cppPath, cfg, &ioErr)) << ioErr;
    std::ifstream in(cppPath);
    std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    EXPECT_NE(content.find("createExportedTileSetConfig"), std::string::npos);
    EXPECT_NE(content.find("starter_hub"), std::string::npos);

    std::filesystem::remove(jsonPath);
    std::filesystem::remove(cppPath);
}

TEST(WorldGenEditorTests, ValidatorCatchesBadReferencesAndNegativeWeights) {
    TileSetConfig cfg = createDefaultTileSetConfig();
    cfg.tiles[0].carverId = "nonexistent_carver";
    cfg.tiles[0].variants[0].weight = -1.0f;
    cfg.tiles[0].props[1].lootTableId = "missing_loot_table";

    auto errs = validateTileSetConfig(cfg);
    EXPECT_GE(errs.size(), 3u);
}

TEST(WorldGenEditorTests, ModularGeneratorIsDeterministicAndPopulatesPropsAndLoot) {
    TileSetConfig cfg = createDefaultTileSetConfig();
    cfg.targetTileCount = 18;
    const uint64_t seed = 0x123456789ABCDEF0ULL;

    ModularGenOutput a = ModularTileGenerator::generate(cfg, seed);
    ModularGenOutput b = ModularTileGenerator::generate(cfg, seed);

    ASSERT_GT(a.placedTiles.size(), 4u);
    ASSERT_EQ(a.placedTiles.size(), b.placedTiles.size());
    for (size_t i = 0; i < a.placedTiles.size(); ++i) {
        EXPECT_EQ(a.placedTiles[i].tileTypeId, b.placedTiles[i].tileTypeId);
        EXPECT_EQ(a.placedTiles[i].worldX, b.placedTiles[i].worldX);
        EXPECT_EQ(a.placedTiles[i].worldZ, b.placedTiles[i].worldZ);
        EXPECT_EQ(a.placedTiles[i].floorY, b.placedTiles[i].floorY);
        EXPECT_EQ(a.placedTiles[i].rotation90, b.placedTiles[i].rotation90);
    }
    EXPECT_GT(a.result.lootSurfaces.size(), 0u);
}

TEST(WorldGenEditorTests, InteractionDenyRuleBlocksDisallowedConnections) {
    TileSetConfig cfg = createDefaultTileSetConfig();
    cfg.targetTileCount = 16;
    // Explicitly deny rare_supply_room from connecting to anything
    cfg.interactions.push_back({"*", "*", "rare_supply_room", "*", false, 0.0f, 0, 0.0f, 0.0f});

    ModularGenOutput out = ModularTileGenerator::generate(cfg, 0xCAFEBABEULL);
    for (const auto& t : out.placedTiles) {
        EXPECT_NE(t.tileTypeId, "rare_supply_room");
    }
}

TEST(WorldGenEditorTests, HeightMapOverrideShiftsFloorAndCeilingInWorldGrid) {
    TileSetConfig cfg = createDefaultTileSetConfig();
    cfg.targetTileCount = 8;

    HeightMapOverride hm;
    hm.cellSize = 4;
    // Raise root tile area (0..6, 0..6) floor by +3m and ceiling by +2m
    hm.addFloorDelta(3, 3, +3, 1);
    hm.addCeilingDelta(3, 3, +2, 1);

    ModularGenOutput base = ModularTileGenerator::generate(cfg, 42ULL, GameSettings{}, nullptr);
    ModularGenOutput lifted = ModularTileGenerator::generate(cfg, 42ULL, GameSettings{}, &hm);

    ASSERT_FALSE(base.placedTiles.empty());
    ASSERT_FALSE(lifted.placedTiles.empty());
    EXPECT_EQ(lifted.placedTiles[0].floorY, base.placedTiles[0].floorY + 3);
    EXPECT_EQ(lifted.placedTiles[0].ceilingY, base.placedTiles[0].ceilingY + 5);

    // Check actual WorldGrid floor block at lifted root center
    int cx = lifted.placedTiles[0].worldX + lifted.placedTiles[0].sizeX / 2;
    int cz = lifted.placedTiles[0].worldZ + lifted.placedTiles[0].sizeZ / 2;
    int fy = lifted.placedTiles[0].floorY;
    EXPECT_TRUE(lifted.result.world.getCell(cx, fy - 1, cz).isSolid());
    EXPECT_FALSE(lifted.result.world.getCell(cx, fy, cz).isSolid());
}

TEST(WorldGenEditorTests, CustomCodeFirstCarverHookIsInvoked) {
    bool invoked = false;
    TileCarverRegistry::instance().registerCarver(
        "test_custom_carver",
        [&](WorldGrid& world, const TileCarveContext& ctx, Rng& /*rng*/) {
            invoked = true;
            world.setBlock(ctx.worldX + 1, ctx.floorY - 1, ctx.worldZ + 1, BlockType::BioWall);
        });

    TileSetConfig cfg = createDefaultTileSetConfig();
    cfg.tiles[0].carverId = "test_custom_carver";
    cfg.targetTileCount = 1;

    ModularGenOutput out = ModularTileGenerator::generate(cfg, 7ULL);
    EXPECT_TRUE(invoked);
    EXPECT_EQ(out.result.world.getCell(1, out.placedTiles[0].floorY - 1, 1).type, BlockType::BioWall);
}

TEST(WorldGenEditorTests, MegaGeneratorCanLoadCustomTileSetJson) {
    TileSetConfig cfg = createDefaultTileSetConfig();
    cfg.targetTileCount = 10;
    const std::string jsonPath = "/tmp/mega_gen_custom_test.json";
    ASSERT_TRUE(saveTileSetToJson(jsonPath, cfg));

    GameSettings settings;
    settings.worldGenConfigPath = jsonPath;
    MegaResult res = MegaGenerator::generate(99ULL, settings);
    EXPECT_GT(res.lootSurfaces.size(), 0u);
    EXPECT_GT(res.pointLights.size(), 0u);

    std::filesystem::remove(jsonPath);
}
