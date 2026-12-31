#include "editor/core/AssetDatabase.hpp"
#include "editor/core/DebugMetrics.hpp"
#include "editor/core/EditorCommand.hpp"
#include "editor/core/EditorEventBus.hpp"
#include "editor/core/GizmoMath.hpp"
#include "editor/core/SelectionModel.hpp"
#include "editor/core/TileValidator.hpp"
#include "editor/core/ViewportCamera.hpp"
#include "world/gen/ModularTileGenerator.hpp"
#include <gtest/gtest.h>
#include <cmath>
#include <filesystem>
#include <fstream>

using namespace mega;
using namespace mega::editor;

TEST(EditorCoreTests, CommandStackUndoRedoDirtyAndMerge) {
    int value = 10;
    CommandStack stack(8);
    EXPECT_FALSE(stack.isDirty());
    EXPECT_FALSE(stack.canUndo());

    stack.execute(std::make_unique<SnapshotCommand<int>>("Set 20", &value, 10, 20, nullptr, 42), false);
    EXPECT_EQ(value, 20);
    EXPECT_TRUE(stack.isDirty());
    EXPECT_TRUE(stack.canUndo());
    EXPECT_STREQ(stack.undoLabel(), "Set 20");

    // Merge consecutive command with same mergeKey
    stack.execute(std::make_unique<SnapshotCommand<int>>("Set 25", &value, 20, 25, nullptr, 42), true);
    EXPECT_EQ(value, 25);
    EXPECT_EQ(stack.undoCount(), 1u);

    // Undo restores original 10 and clears dirty flag (back at epoch 0)
    EXPECT_TRUE(stack.undo());
    EXPECT_EQ(value, 10);
    EXPECT_FALSE(stack.isDirty());
    EXPECT_TRUE(stack.canRedo());

    // Redo restores 25
    EXPECT_TRUE(stack.redo());
    EXPECT_EQ(value, 25);
    EXPECT_TRUE(stack.isDirty());

    stack.markSaved();
    EXPECT_FALSE(stack.isDirty());
}

TEST(EditorCoreTests, CompoundCommandAtomicUndoRedo) {
    int a = 1, b = 2;
    CommandStack stack;
    auto grp = std::make_unique<CompoundCommand>("Batch Edit");
    grp->add(std::make_unique<SnapshotCommand<int>>("A", &a, 1, 10));
    grp->add(std::make_unique<SnapshotCommand<int>>("B", &b, 2, 20));

    stack.execute(std::move(grp));
    EXPECT_EQ(a, 10);
    EXPECT_EQ(b, 20);
    EXPECT_EQ(stack.undoCount(), 1u);

    EXPECT_TRUE(stack.undo());
    EXPECT_EQ(a, 1);
    EXPECT_EQ(b, 2);

    EXPECT_TRUE(stack.redo());
    EXPECT_EQ(a, 10);
    EXPECT_EQ(b, 20);
}

TEST(EditorCoreTests, SelectionModelMultiSelectAndActive) {
    SelectionModel sel;
    ObjectRef r1{ObjectKind::TileBox, 1, 0};
    ObjectRef r2{ObjectKind::TileProp, 2, 1};

    sel.selectSingle(r1);
    EXPECT_EQ(sel.size(), 1u);
    EXPECT_EQ(sel.active(), r1);

    sel.toggle(r2);
    EXPECT_EQ(sel.size(), 2u);
    EXPECT_EQ(sel.active(), r2);
    EXPECT_TRUE(sel.isSelected(r1));
    EXPECT_TRUE(sel.isSelected(r2));

    sel.toggle(r1);
    EXPECT_EQ(sel.size(), 1u);
    EXPECT_FALSE(sel.isSelected(r1));

    sel.clear();
    EXPECT_TRUE(sel.empty());
}

TEST(EditorCoreTests, EventBusPubSubAndUnsubscribe) {
    EditorEventBus bus;
    int received = 0;
    auto subId = bus.subscribe<TileMutatedEvent>([&](const TileMutatedEvent& ev) {
        if (ev.requestRegenerate) ++received;
    });

    bus.publish(TileMutatedEvent{true});
    EXPECT_EQ(received, 1);

    bus.unsubscribe(subId);
    bus.publish(TileMutatedEvent{true});
    EXPECT_EQ(received, 1);
}

TEST(EditorCoreTests, ViewportCameraRayAndFrameAABB) {
    ViewportCamera cam;
    cam.lookAtPoint({0.0f, 5.0f, 10.0f}, {0.0f, 1.0f, 0.0f});

    Vec3 o, d;
    cam.screenToWorldRay(0.5f, 0.5f, 16.0f / 9.0f, o, d);
    EXPECT_NEAR(dot(d, cam.forward()), 1.0f, 1e-4f);

    AABB box{{10.0f, 1.0f, 10.0f}, {14.0f, 4.0f, 14.0f}};
    cam.frameAABB(box, false);
    EXPECT_NEAR(cam.orbitTarget.x, 12.0f, 1e-3f);
    EXPECT_NEAR(cam.orbitTarget.y, 2.5f, 1e-3f);
    EXPECT_NEAR(cam.orbitTarget.z, 12.0f, 1e-3f);
}

TEST(EditorCoreTests, GizmoMathSnapPickAndDelta) {
    EXPECT_NEAR(snapValue(1.23f, GridSnapMode::Snap5cm), 1.25f, 1e-5f);
    EXPECT_NEAR(snapValue(1.37f, GridSnapMode::Snap25cm), 1.25f, 1e-5f);
    EXPECT_NEAR(snapValue(1.60f, GridSnapMode::Snap1m), 2.00f, 1e-5f);
    EXPECT_NEAR(snapAngleDeg(38.0f, 15.0f), 45.0f, 1e-5f);

    Vec3 origin{0.0f, 0.0f, 0.0f};
    // Ray aimed right at +X shaft (0.6, 0, 0) from (0.6, 0, 5)
    GizmoAxis hit = pickGizmoAxis({0.6f, 0.0f, 5.0f}, {0.0f, 0.0f, -1.0f}, origin, GizmoMode::Translate, 1.0f);
    EXPECT_EQ(hit, GizmoAxis::X);

    Vec3 delta = computeAxisTranslateDelta({0.5f, 0.0f, 5.0f}, {0.0f, 0.0f, -1.0f},
                                           {1.75f, 0.0f, 5.0f}, {0.0f, 0.0f, -1.0f},
                                           origin, GizmoAxis::X);
    EXPECT_NEAR(delta.x, 1.25f, 1e-3f);
    EXPECT_NEAR(delta.y, 0.0f, 1e-3f);
    EXPECT_NEAR(delta.z, 0.0f, 1e-3f);

    // 90-degree rotation around Y axis in XZ plane
    float rotDeg = computeAxisRotateDeltaDeg({1.0f, 5.0f, 0.0f}, {0.0f, -1.0f, 0.0f},
                                             {0.0f, 5.0f, -1.0f}, {0.0f, -1.0f, 0.0f},
                                             origin, GizmoAxis::Y);
    EXPECT_NEAR(rotDeg, 90.0f, 1e-2f);
}

TEST(EditorCoreTests, AssetDatabaseScanCrudAndHotReload) {
    namespace fs = std::filesystem;
    fs::path tmpRoot = fs::temp_directory_path() / "mega_editor_asset_db_test";
    std::error_code ec;
    fs::remove_all(tmpRoot, ec);
    fs::create_directories(tmpRoot / "world_gen", ec);
    {
        std::ofstream f(tmpRoot / "world_gen" / "sample_tileset.json");
        f << "{}";
    }

    AssetDatabase db;
    db.setRoots({tmpRoot.string()});
    db.scan();

    auto found = db.search("sample_tileset");
    ASSERT_EQ(found.size(), 1u);
    EXPECT_EQ(found[0]->type, AssetType::TilesetJson);

    std::string dupPath;
    EXPECT_TRUE(db.duplicateAsset(found[0]->relPath, &dupPath));
    EXPECT_NE(db.findByRelPath(dupPath), nullptr);

    EXPECT_TRUE(db.createFolder(tmpRoot.generic_string(), "sub_dir"));
    EXPECT_TRUE(db.renameAsset(dupPath, "renamed_tileset.json"));
    auto renamed = db.search("renamed_tileset");
    ASSERT_EQ(renamed.size(), 1u);

    EXPECT_TRUE(db.deleteAsset(renamed[0]->relPath));
    EXPECT_TRUE(db.search("renamed_tileset").empty());

    fs::remove_all(tmpRoot, ec);
}

TEST(EditorCoreTests, TileValidatorAndBlueprintImport) {
    TileTypeDef tile;
    tile.id = "test_room";
    tile.width = 6;
    tile.depth = 6;
    tile.baseFloorY = 1;
    tile.baseCeilingY = 5;

    TilePort port;
    port.side = PortSide::North;
    port.offsetAlong = 2;
    port.width = 2;
    port.height = 3;
    tile.ports.push_back(port);

    // Add a box that blocks the North port AND is off the 5cm grid
    TileWallBoxDef blocker;
    blocker.name = "BlockingWall";
    blocker.pos = {2.02f, 0.0f, 0.0f};
    blocker.size = {2.0f, 3.0f, 0.4f};
    tile.customBoxes.push_back(blocker);

    auto diags = validateTileArchitecture(tile);
    bool sawSnapWarn = false;
    bool sawPortBlockErr = false;
    for (const auto& d : diags) {
        if (d.code == "L0-SNAP") sawSnapWarn = true;
        if (d.code == "L2-PORT-BLOCK") sawPortBlockErr = true;
    }
    EXPECT_TRUE(sawSnapWarn);
    EXPECT_TRUE(sawPortBlockErr);

    // Blueprint JSON import test in /tmp
    std::filesystem::path bpPath = std::filesystem::temp_directory_path() / "mega_test_blueprint.json";
    {
        std::ofstream f(bpPath);
        f << R"({"id":"bp_hub","name":"Blueprint Hub","width_m":10,"depth_m":8,"height_m":4,"boxes":[{"name":"Divider","x":2.0,"y":0.0,"z":3.0,"w":4.0,"h":3.0,"d":0.3}]})";
    }
    TileTypeDef imported;
    EXPECT_TRUE(importBlueprintJsonToTile(bpPath.string(), imported));
    EXPECT_EQ(imported.id, "bp_hub");
    EXPECT_EQ(imported.width, 10);
    EXPECT_EQ(imported.depth, 8);
    ASSERT_EQ(imported.customBoxes.size(), 1u);
    EXPECT_EQ(imported.customBoxes[0].name, "Divider");
    std::filesystem::remove(bpPath);
}

TEST(EditorCoreTests, DebugMetricsBufferStats) {
    DebugMetricsBuffer<16> buf;
    for (int i = 0; i < 20; ++i) {
        FrameMetrics fm;
        fm.frameMs = (i == 19) ? 25.0f : 10.0f;
        fm.fps = 1000.0f / fm.frameMs;
        buf.push(fm);
    }
    EXPECT_EQ(buf.count(), 16u);
    EXPECT_GT(buf.avgFps(), 80.0f);
    EXPECT_NEAR(buf.onePercentLowFps(), 40.0f, 1.0f);
}

TEST(EditorCoreTests, ApartmentFloorPaintAndThreeCratesWork) {
    TileSetConfig dt = createDowntownTileSetConfig();
    const TileTypeDef* aptBase = dt.findTile("downtown_apartment");
    ASSERT_NE(aptBase, nullptr);

    TileTypeDef apt = *aptBase;
    apt.variants[0].floorBlock = BlockType::GreyTile;
    // Paint localized floor cell in bedroom
    apt.customCells.push_back({3, 3, BlockType::BlackWhiteMosaic, true, /*isFloor=*/true});
    // Add 3 crates
    for (int i = 0; i < 3; ++i) {
        TilePropSpawnDef cr;
        cr.kind = TilePropKind::Crate;
        cr.useExactPos = true;
        cr.exactPos = {2.0f + static_cast<float>(i), 0.0f, 3.0f};
        cr.spawnChance = 1.0f;
        apt.props.push_back(cr);
    }

    TileSetConfig single;
    single.targetTileCount = 1;
    single.rootTileId = apt.id;
    single.lootTables = dt.lootTables;
    single.tiles.push_back(apt);

    ModularGenOutput out = ModularTileGenerator::generate(single, 42ULL);
    ASSERT_EQ(out.placedTiles.size(), 1u);
    int fy = out.placedTiles[0].floorY;
    EXPECT_EQ(out.result.world.getBlock(3, fy - 1, 3), BlockType::BlackWhiteMosaic);
    EXPECT_GE(out.result.lootSurfaces.size(), 3u);
}

TEST(EditorCoreTests, IntersectionCarVariantAndCustomModelRoundTripJson) {
    TileSetConfig dt = createDowntownTileSetConfig();
    const TileTypeDef* inter = dt.findTile("downtown_intersection");
    ASSERT_NE(inter, nullptr);
    ASSERT_GE(inter->variants.size(), 2u);
    size_t expectedCarBoxes = inter->variants[1].extraBoxes.size();
    EXPECT_GT(expectedCarBoxes, 0u);

    // Add an open_ground tile with a rotated box, floor paint, and CustomModel prop
    TileTypeDef custom;
    custom.id = "custom_lot";
    custom.name = "Custom Lot";
    custom.width = 8;
    custom.depth = 8;
    custom.carverId = "open_ground";
    custom.variants.push_back(TileVariantDef{});
    custom.customCells.push_back({2, 2, BlockType::Granite, true, true});
    custom.customBoxes.push_back({"AngledCar", TileBoxKind::Wall, TileBoxShape::Box,
                                  {3.0f, 0.0f, 3.0f}, {3.5f, 1.2f, 1.6f}, BlockType::RustPlate, true, false, 30.0f, "Car_Grp"});
    TilePropSpawnDef mdl;
    mdl.kind = TilePropKind::CustomModel;
    mdl.useExactPos = true;
    mdl.exactPos = {5.0f, 0.0f, 5.0f};
    mdl.spawnChance = 1.0f;
    mdl.modelPath = "assets/models/barrel_plane.obj";
    custom.props.push_back(mdl);
    dt.tiles.push_back(custom);

    std::filesystem::path tmpJson = std::filesystem::temp_directory_path() / "mega_gap_roundtrip.json";
    std::string err;
    ASSERT_TRUE(saveTileSetToJson(tmpJson.string(), dt, &err)) << err;

    TileSetConfig loaded;
    ASSERT_TRUE(loadTileSetFromJson(tmpJson.string(), loaded, &err)) << err;
    std::filesystem::remove(tmpJson);

    const TileTypeDef* loadedInter = loaded.findTile("downtown_intersection");
    ASSERT_NE(loadedInter, nullptr);
    ASSERT_GE(loadedInter->variants.size(), 2u);
    EXPECT_EQ(loadedInter->variants[1].extraBoxes.size(), expectedCarBoxes);

    const TileTypeDef* loadedCustom = loaded.findTile("custom_lot");
    ASSERT_NE(loadedCustom, nullptr);
    ASSERT_EQ(loadedCustom->customCells.size(), 1u);
    EXPECT_TRUE(loadedCustom->customCells[0].isFloor);
    ASSERT_EQ(loadedCustom->customBoxes.size(), 1u);
    EXPECT_NEAR(loadedCustom->customBoxes[0].yawDeg, 30.0f, 1e-3f);
    EXPECT_EQ(loadedCustom->customBoxes[0].groupName, "Car_Grp");
    ASSERT_EQ(loadedCustom->props.size(), 1u);
    EXPECT_EQ(loadedCustom->props[0].kind, TilePropKind::CustomModel);
    EXPECT_EQ(loadedCustom->props[0].modelPath, "assets/models/barrel_plane.obj");

    // Verify open_ground carves without walls/ceiling and applies overrides
    TileSetConfig single;
    single.targetTileCount = 1;
    single.rootTileId = "custom_lot";
    single.tiles.push_back(*loadedCustom);
    ModularGenOutput out = ModularTileGenerator::generate(single, 7ULL);
    ASSERT_EQ(out.placedTiles.size(), 1u);
    EXPECT_EQ(out.result.world.getBlock(2, out.placedTiles[0].floorY - 1, 2), BlockType::Granite);
    EXPECT_EQ(out.result.world.getBlock(0, out.placedTiles[0].floorY, 0), BlockType::Air);
    EXPECT_FALSE(out.result.world.props().empty());
}

TEST(EditorCoreTests, SuppressedCarverPropDoesNotLeaveGhostDuplicate) {
    TileSetConfig dt = createDowntownTileSetConfig();
    const TileTypeDef* aptBase = dt.findTile("downtown_apartment");
    ASSERT_NE(aptBase, nullptr);

    TileSetConfig single;
    single.targetTileCount = 1;
    single.rootTileId = aptBase->id;
    single.lootTables = dt.lootTables;
    single.tiles.push_back(*aptBase);

    ModularGenOutput beforeOut = ModularTileGenerator::generate(single, 1ULL);
    ASSERT_FALSE(beforeOut.result.world.props().empty());
    size_t initialCount = beforeOut.result.world.props().size();

    // Suppress the first carver prop by its tile-local center
    const PropBox& target = beforeOut.result.world.props().front();
    Vec3 wc = (target.box.min + target.box.max) * 0.5f;
    single.tiles[0].suppressedCarverCenters.push_back(
        {wc.x, wc.y - static_cast<float>(beforeOut.placedTiles[0].floorY), wc.z});

    ModularGenOutput afterOut = ModularTileGenerator::generate(single, 1ULL);
    EXPECT_LT(afterOut.result.world.props().size(), initialCount);
}
