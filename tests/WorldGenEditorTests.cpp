#include "world/gen/MegaGenerator.hpp"
#include "world/gen/ModularTileGenerator.hpp"
#include "world/gen/TileSetConfig.hpp"
#include "world/gen/UtilityMacroPlan.hpp"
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

TEST(WorldGenEditorTests, CustomPaintedWallsAndExact5cmPropsWorkAndSerialize) {
    TileSetConfig cfg = createDefaultTileSetConfig();
    cfg.targetTileCount = 1;

    // Paint an interior wall at local (2, 2) with DarkSteel, and erase a perimeter wall cell at (0, 2)
    cfg.tiles[0].customCells.push_back({2, 2, BlockType::DarkSteel, true});
    cfg.tiles[0].customCells.push_back({0, 2, BlockType::Air, true});

    // Place a Crate at exact 5cm-snapped tile-local position (3.35, 0.0, 2.15)
    TilePropSpawnDef exactCrate;
    exactCrate.kind = TilePropKind::Crate;
    exactCrate.spawnChance = 1.0f;
    exactCrate.useExactPos = true;
    exactCrate.exactPos = {3.35f, 0.0f, 2.15f};
    exactCrate.yawDeg = 90.0f;
    exactCrate.lootTableId = "crate_default";
    cfg.tiles[0].props.clear();
    cfg.tiles[0].props.push_back(exactCrate);

    // JSON round-trip
    const std::string jsonPath = "/tmp/mega_custom_walls_props_test.json";
    ASSERT_TRUE(saveTileSetToJson(jsonPath, cfg));
    TileSetConfig loaded;
    ASSERT_TRUE(loadTileSetFromJson(jsonPath, loaded));
    ASSERT_EQ(loaded.tiles[0].customCells.size(), 2u);
    ASSERT_EQ(loaded.tiles[0].props.size(), 1u);
    EXPECT_TRUE(loaded.tiles[0].props[0].useExactPos);
    EXPECT_NEAR(loaded.tiles[0].props[0].exactPos.x, 3.35f, 1e-4f);
    EXPECT_NEAR(loaded.tiles[0].props[0].exactPos.z, 2.15f, 1e-4f);
    EXPECT_NEAR(loaded.tiles[0].props[0].yawDeg, 90.0f, 1e-4f);

    // Generate and verify carved walls & exact prop placement
    ModularGenOutput out = ModularTileGenerator::generate(loaded, 12345ULL);
    ASSERT_EQ(out.placedTiles.size(), 1u);
    int fy = out.placedTiles[0].floorY;
    EXPECT_EQ(out.result.world.getCell(2, fy, 2).type, BlockType::DarkSteel);
    EXPECT_EQ(out.result.world.getCell(0, fy, 2).type, BlockType::Air);
    ASSERT_EQ(out.result.lootSurfaces.size(), 1u);
    Vec3 lsCenter = (out.result.lootSurfaces[0].surfaceBox.min + out.result.lootSurfaces[0].surfaceBox.max) * 0.5f;
    EXPECT_NEAR(lsCenter.x, 3.35f, 0.05f);
    EXPECT_NEAR(lsCenter.z, 2.15f, 0.05f);

    std::filesystem::remove(jsonPath);
}

TEST(WorldGenEditorTests, ScalableWallsWindowsShapesAndPropScaleSerializeAndCarve) {
    TileSetConfig cfg = createDefaultTileSetConfig();
    cfg.targetTileCount = 1;
    cfg.tiles[0].props.clear();

    // Add a scalable Window (carves Air + places Glass), an Arch wall, and a scaled 2x Crate
    cfg.tiles[0].customBoxes.push_back({"WideWindow", TileBoxKind::Window, TileBoxShape::Box,
                                        {2.0f, 1.0f, 0.0f}, {2.0f, 2.0f, 1.0f}, BlockType::Glass, true, false});
    cfg.tiles[0].customBoxes.push_back({"StoneArch", TileBoxKind::Wall, TileBoxShape::Arch,
                                        {1.5f, 0.0f, 3.0f}, {2.5f, 3.0f, 0.5f}, BlockType::Concrete, true, false});
    TilePropSpawnDef bigCrate;
    bigCrate.kind = TilePropKind::Crate;
    bigCrate.spawnChance = 1.0f;
    bigCrate.useExactPos = true;
    bigCrate.exactPos = {3.0f, 0.0f, 2.0f};
    bigCrate.scale = {2.0f, 1.5f, 2.0f};
    bigCrate.lootTableId = "crate_default";
    cfg.tiles[0].props.push_back(bigCrate);

    const std::string jsonPath = "/tmp/mega_scalable_boxes_test.json";
    ASSERT_TRUE(saveTileSetToJson(jsonPath, cfg));
    TileSetConfig loaded;
    ASSERT_TRUE(loadTileSetFromJson(jsonPath, loaded));
    ASSERT_EQ(loaded.tiles[0].customBoxes.size(), 2u);
    EXPECT_EQ(loaded.tiles[0].customBoxes[0].kind, TileBoxKind::Window);
    EXPECT_EQ(loaded.tiles[0].customBoxes[1].shape, TileBoxShape::Arch);
    EXPECT_NEAR(loaded.tiles[0].props[0].scale.x, 2.0f, 1e-4f);

    ModularGenOutput out = ModularTileGenerator::generate(loaded, 555ULL);
    ASSERT_EQ(out.placedTiles.size(), 1u);
    int fy = out.placedTiles[0].floorY;
    // Window carved voxel wall at (2, fy+1, 0) to Air and placed translucent Glass prop
    EXPECT_EQ(out.result.world.getBlock(2, fy + 1, 0), BlockType::Air);
    bool foundGlassProp = false;
    bool foundScaledCrate = false;
    for (const auto& pb : out.result.world.props()) {
        if (pb.material == BlockType::Glass) foundGlassProp = true;
        if (pb.material == BlockType::HazardStripe && (pb.box.max.x - pb.box.min.x) > 1.5f) {
            foundScaledCrate = true;
        }
    }
    EXPECT_TRUE(foundGlassProp);
    EXPECT_TRUE(foundScaledCrate);

    std::filesystem::remove(jsonPath);
}

TEST(WorldGenEditorTests, DowntownCodeFirstTileSetPreservesAllBiomePatterns) {
    TileSetConfig dtCfg = createDowntownTileSetConfig();
    auto errs = validateTileSetConfig(dtCfg);
    EXPECT_TRUE(errs.empty()) << (errs.empty() ? "" : errs.front());
    EXPECT_EQ(dtCfg.regionGeneratorId, "downtown_macro");
    EXPECT_GE(dtCfg.tiles.size(), 7u);
    EXPECT_NE(dtCfg.findTile("downtown_stairwell"), nullptr);
    EXPECT_NE(dtCfg.findTile("downtown_apartment"), nullptr);
    for (const auto& t : dtCfg.tiles) {
        EXPECT_TRUE(t.customBoxes.empty()) << "Unexpected test box in tile " << t.id;
        EXPECT_TRUE(t.customCells.empty()) << "Unexpected test cell in tile " << t.id;
    }

    // Generate full Downtown through the code-first ModularTileGenerator pipeline
    GameSettings settings;
    settings.streamRadius = 1;
    ModularGenOutput out = ModularTileGenerator::generate(dtCfg, 0x123456789ABCDEF0ULL, settings);
    EXPECT_EQ(out.result.activeBiome, BiomeType::Downtown);
    EXPECT_EQ(out.result.world.getBlock(25, 150, 65), BlockType::Concrete);   // Ceiling Y=150
    EXPECT_EQ(out.result.world.getBlock(5, 0, 80), BlockType::TechPanel);    // 10m Sidewalk
    EXPECT_EQ(out.result.world.getBlock(25, 0, 80), BlockType::DarkSteel);   // 30m Roadway
    EXPECT_GT(out.result.downtownBuildingsCreated, 0);
    EXPECT_GT(out.result.downtownTotalWindowsCreated, 50);
    EXPECT_GT(out.result.downtownStreetLampsCreated, 5);
    EXPECT_FALSE(out.placedTiles.empty());
}

TEST(WorldGenEditorTests, CustomTileSetIsProtectedFromInfiniteStreamAndConfigPersists) {
    TileSetConfig dtCfg = createDowntownTileSetConfig();
    // Add a custom box onto downtown_street in the editor and verify it appears in generated world
    dtCfg.tiles[0].customBoxes.push_back({"TestBarrier", TileBoxKind::Wall, TileBoxShape::Box,
                                          {2.0f, 0.0f, 2.0f}, {2.0f, 2.0f, 0.5f}, BlockType::HazardStripe, true, false});
    ModularGenOutput out = ModularTileGenerator::generate(dtCfg, 0x123456789ABCDEF0ULL);
    EXPECT_TRUE(out.result.isCustomTileSet);
    bool foundBarrier = false;
    for (const auto& pb : out.result.world.props()) {
        if (pb.material == BlockType::HazardStripe &&
            std::abs((pb.box.max.x - pb.box.min.x) - 2.0f) < 0.05f &&
            std::abs((pb.box.max.y - pb.box.min.y) - 2.0f) < 0.05f) {
            foundBarrier = true;
            break;
        }
    }
    EXPECT_TRUE(foundBarrier);

    // Verify updateInfiniteStream does not overwrite non-macro custom modular tilesets
    TileSetConfig modCfg = createDefaultTileSetConfig();
    modCfg.targetTileCount = 6;
    MegaResult modRes = MegaGenerator::generateFromTileSet(modCfg, 111ULL);
    EXPECT_TRUE(modRes.isCustomTileSet);
    GameSettings s;
    EXPECT_FALSE(MegaGenerator::updateInfiniteStream(modRes, {500.0f, 1.0f, 500.0f}, s));

    // Verify Downtown macro tileset keeps infinite streaming enabled in-game
    MegaResult dtGameRes = MegaGenerator::generateFromTileSet(dtCfg, 111ULL, s);
    EXPECT_FALSE(dtGameRes.isCustomTileSet);
    EXPECT_TRUE(MegaGenerator::updateInfiniteStream(dtGameRes, {500.0f, 1.0f, 500.0f}, s));

    // Verify saveUserPreferences persists world_gen_config to /tmp
    const std::string cfgPath = "/tmp/mega_worldgen_pref_test.cfg";
    s.worldGenConfigPath = "/tmp/some_tileset.json";
    ASSERT_TRUE(s.saveUserPreferences(cfgPath));
    GameSettings loaded = GameSettings::loadOrCreate(cfgPath);
    EXPECT_EQ(loaded.worldGenConfigPath, "/tmp/some_tileset.json");
    std::filesystem::remove(cfgPath);
}

TEST(WorldGenEditorTests, DowntownRoomPresetEditsApplyInGameGeneration) {
    TileSetConfig dtCfg = createDowntownTileSetConfig();
    TileTypeDef* cafeDef = nullptr;
    for (auto& t : dtCfg.tiles) {
        if (t.id == "downtown_cafe") {
            cafeDef = &t;
            break;
        }
    }
    ASSERT_NE(cafeDef, nullptr);

    // Author a custom HazardStripe wall inside downtown_cafe and change its upper wall material
    cafeDef->customBoxes.push_back({"CafeDivider", TileBoxKind::Wall, TileBoxShape::Box,
                                    {4.0f, 0.0f, 8.5f}, {2.0f, 3.0f, 0.35f},
                                    BlockType::HazardStripe, true, false});
    ASSERT_FALSE(cafeDef->variants.empty());
    cafeDef->variants[0].wallBlock = BlockType::RedLeather;

    const std::string jsonPath = "/tmp/mega_dt_cafe_preset_test.json";
    std::string ioErr;
    ASSERT_TRUE(saveTileSetToJson(jsonPath, dtCfg, &ioErr)) << ioErr;

    GameSettings s;
    s.streamRadius = 1;
    s.worldGenConfigPath = jsonPath;
    MegaResult gameRes = MegaGenerator::generate(0x123456789ABCDEF0ULL, s);

    EXPECT_EQ(gameRes.activeBiome, BiomeType::Downtown);
    EXPECT_FALSE(gameRes.isCustomTileSet);
    EXPECT_GT(gameRes.downtownCafesCreated, 0);

    bool foundCafeDivider = false;
    for (const auto& pb : gameRes.world.props()) {
        if (pb.material == BlockType::HazardStripe &&
            std::abs((pb.box.max.x - pb.box.min.x) - 2.0f) < 0.05f &&
            std::abs((pb.box.max.y - pb.box.min.y) - 3.0f) < 0.05f) {
            foundCafeDivider = true;
            break;
        }
    }
    EXPECT_TRUE(foundCafeDivider);

    std::filesystem::remove(jsonPath);
}

TEST(WorldGenEditorTests, CustomEditorRoomSpawnsInInfiniteUtilityComplexAndStreamsCleanly) {
    TileSetConfig cfg = createUtilityComplexTileSetConfig();
    cfg.regionGeneratorId = "utility_macro";
    cfg.flowGraph.enabled = false;

    // Author a distinct custom room as a user would in mega_editor (+ Room -> add wall box + crate + lamp)
    TileTypeDef medbay;
    medbay.id = "custom_medbay";
    medbay.name = "Custom Medbay";
    medbay.category = TileCategory::Room;
    medbay.width = 8;
    medbay.depth = 8;
    medbay.baseFloorY = 1;
    medbay.baseCeilingY = 5;
    medbay.spawnWeight = 4.0f;
    medbay.allowRotation = true;
    medbay.ports.push_back({PortSide::South, 3, 0, 0, 2, 3, "corridor_3m", false});
    TileVariantDef var;
    var.id = "medbay_std";
    var.floorBlock = BlockType::GreyTile;
    medbay.variants.push_back(var);
    medbay.customBoxes.push_back({"MedbayPartition", TileBoxKind::Wall, TileBoxShape::Box,
                                  {2.5f, 0.0f, 3.0f}, {2.0f, 2.2f, 0.35f},
                                  BlockType::RedLeather, true, false});
    TilePropSpawnDef crate;
    crate.kind = TilePropKind::Crate;
    crate.useExactPos = true;
    crate.exactPos = {4.0f, 0.0f, 4.5f};
    crate.spawnChance = 1.0f;
    medbay.props.push_back(crate);
    TilePropSpawnDef lamp;
    lamp.kind = TilePropKind::Lamp;
    lamp.useExactPos = true;
    lamp.exactPos = {4.0f, 3.7f, 4.0f};
    lamp.spawnChance = 1.0f;
    medbay.props.push_back(lamp);
    cfg.tiles.push_back(medbay);

    // Also stamp a pinned custom room in region (0, 0) to verify WYSIWYG parity
    PinnedTilePlacement pin;
    pin.tileTypeId = "custom_medbay";
    pin.worldX = 16;
    pin.worldZ = 16;
    pin.floorY = 1;
    pin.ceilingY = 5;
    pin.rotation90 = 0;
    cfg.pinnedTiles.push_back(pin);

    const std::string jsonPath = "/tmp/mega_custom_utility_room_test.json";
    std::string ioErr;
    ASSERT_TRUE(saveTileSetToJson(jsonPath, cfg, &ioErr)) << ioErr;

    GameSettings s;
    s.streamRadius = 1;
    s.worldGenConfigPath = jsonPath;
    constexpr uint64_t kSeed = 0x55AA11223344ULL;
    MegaResult gameRes = MegaGenerator::generate(kSeed, s);

    // Must remain infinite UtilityComplex (NOT finite FlowGraph!)
    EXPECT_EQ(gameRes.activeBiome, BiomeType::UtilityComplex);
    EXPECT_FALSE(gameRes.isCustomTileSet);
    ASSERT_NE(gameRes.utilityMacroPlan, nullptr);
    EXPECT_TRUE(verifyMacroPlanMasterValveReachability(*gameRes.utilityMacroPlan));

    // Custom room must spawn in real UtilityComplex POI slots AND pinnedTiles
    EXPECT_GT(gameRes.utilityCustomRoomsCreated, 0);
    int customPoiCount = 0;
    bool foundPinnedRecord = false;
    for (const auto& rm : gameRes.utilityPoiRooms) {
        if (rm.customTileId == "custom_medbay") {
            customPoiCount++;
            if (rm.x0 == 17 && rm.z0 == 17) foundPinnedRecord = true;
        }
    }
    EXPECT_GE(customPoiCount, 2);
    EXPECT_TRUE(foundPinnedRecord);

    // Distinctive RedLeather partition box must exist in world props
    int redLeatherPropsNearOrigin = 0;
    for (const auto& pb : gameRes.world.props()) {
        if (pb.material == BlockType::RedLeather) redLeatherPropsNearOrigin++;
    }
    EXPECT_GT(redLeatherPropsNearOrigin, 0);

    // Stream far into outer UtilityComplex (region (4, 4)): custom rooms must spawn there with proper regX/regZ
    // and old (0, 0) custom props must unload cleanly!
    EXPECT_TRUE(MegaGenerator::updateInfiniteStream(gameRes, {576.0f, 1.0f, 576.0f}, s));
    bool foundOuterCustomRoom = false;
    bool foundOuterTaggedProp = false;
    bool leakedOriginProp = false;
    for (const auto& rm : gameRes.utilityPoiRooms) {
        if (rm.customTileId == "custom_medbay" && rm.regX >= 3 && rm.regZ >= 3) {
            foundOuterCustomRoom = true;
        }
    }
    for (const auto& pb : gameRes.world.props()) {
        if (pb.material == BlockType::RedLeather) {
            if (pb.regX >= 3 && pb.regZ >= 3) foundOuterTaggedProp = true;
            if (pb.regX == 0 && pb.regZ == 0) leakedOriginProp = true;
        }
    }
    EXPECT_TRUE(foundOuterCustomRoom);
    EXPECT_TRUE(foundOuterTaggedProp);
    EXPECT_FALSE(leakedOriginProp);

    // Editor preview in utility_macro mode must also surface custom_medbay in placedTiles
    ModularGenOutput preview = ModularTileGenerator::generate(cfg, kSeed, s);
    bool previewHasCustom = false;
    for (const auto& pt : preview.placedTiles) {
        if (pt.tileTypeId == "custom_medbay") {
            previewHasCustom = true;
            break;
        }
    }
    EXPECT_TRUE(previewHasCustom);

    std::filesystem::remove(jsonPath);
}
