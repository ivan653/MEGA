#include "editor/core/AssetDatabase.hpp"
#include "editor/core/DebugMetrics.hpp"
#include "editor/core/EditorCommand.hpp"
#include "editor/core/EditorEventBus.hpp"
#include "editor/core/GameSyncService.hpp"
#include "editor/core/GizmoMath.hpp"
#include "editor/core/RoomAuthoringOps.hpp"
#include "editor/core/RoomBrushTool.hpp"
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

TEST(EditorCoreTests, RoomBrushZoneClipboardAndPlaceholderPrimitivesWork) {
    // 1. Escapists 2 / RimWorld Room Brush builds perimeter walls + doorway + floor + ceiling
    RoomBrushSettings rbs;
    rbs.roomHeight = 4.0f;
    rbs.autoDoorway = true;
    rbs.doorSide = 0; // South
    rbs.includeFloor = true;
    rbs.includeCeiling = true;
    auto parts = buildRoomBrushBoxes(1.0f, 1.0f, 7.0f, 6.0f, rbs, "Room_Test");
    ASSERT_GE(parts.size(), 7u); // floor + ceiling + N + W + E + S_L + S_R + S_Lintel

    // 2. Verify all 22 industrial & interior multi-part placeholder primitives build valid boxes
    const char* prefabIds[] = {
        "ind_boiler", "ind_generator", "ind_console", "ind_server_rack", "ind_fusebox",
        "ind_pipe_manifold", "ind_pipe_straight", "ind_pipe_corner", "ind_vent_duct",
        "ind_barrels", "ind_pallet", "ind_barrier", "arch_stairs", "arch_catwalk",
        "arch_glass_part", "arch_grate_fence", "furn_workbench", "furn_table",
        "furn_desk", "furn_bunk", "furn_bench", "furn_medkit"
    };
    for (const char* pid : prefabIds) {
        auto p = buildPrimitivePrefabBoxes(pid, {2.0f, 0.0f, 2.0f}, pid);
        EXPECT_FALSE(p.empty()) << "Missing primitive builder for " << pid;
    }

    // 3. ZoneClipboard copy, rotate 90 CW, ghost preview AABBs, and paste into tile
    TileTypeDef tile;
    tile.id = "clip_room";
    tile.width = 16; tile.depth = 16;
    tile.baseFloorY = 1; tile.baseCeilingY = 5;
    for (auto& pt : parts) tile.customBoxes.push_back(pt);

    SelectionModel sel;
    for (int i = 0; i < static_cast<int>(tile.customBoxes.size()); ++i) {
        sel.add({ObjectKind::TileBox, static_cast<uint64_t>(i), i});
    }

    ZoneClipboard clip;
    ASSERT_TRUE(clip.copyFromSelection(tile, sel, false, 0));
    EXPECT_EQ(clip.itemCount(), parts.size());
    Vec3 szBefore = clip.footprintSize();
    clip.rotateCW();
    Vec3 szAfter = clip.footprintSize();
    EXPECT_NEAR(szAfter.x, szBefore.z, 0.05f);
    EXPECT_NEAR(szAfter.z, szBefore.x, 0.05f);

    auto ghosts = clip.previewAABBs({8.0f, 0.0f, 8.0f}, 1.0f);
    EXPECT_EQ(ghosts.size(), parts.size());

    std::vector<ObjectRef> created;
    ASSERT_TRUE(clip.pasteIntoTile(tile, {8.0f, 0.0f, 8.0f}, false, 0, created));
    EXPECT_EQ(created.size(), parts.size());
    EXPECT_EQ(tile.customBoxes.size(), parts.size() * 2);
}

TEST(EditorCoreTests, UtilityComplexStarterAndPinnedRoomsRoundTripAndGenerate) {
    TileSetConfig cfg = createUtilityComplexTileSetConfig();
    EXPECT_TRUE(cfg.regionGeneratorId.empty()); // Legacy macro override disabled!
    EXPECT_TRUE(cfg.flowGraph.enabled);
    EXPECT_GE(cfg.flowGraph.clusters.size(), 3u);
    EXPECT_GE(cfg.flowGraph.branchRules.size(), 3u);
    EXPECT_GE(cfg.tiles.size(), 9u);
    EXPECT_TRUE(validateTileSetConfig(cfg).empty());

    // 1. Verify BiomeFlowGraph JSON round-trip in /tmp/
    std::filesystem::path tmpJson = std::filesystem::temp_directory_path() / "mega_test_flow_graph.json";
    ASSERT_TRUE(saveTileSetToJson(tmpJson.string(), cfg));
    TileSetConfig loaded;
    ASSERT_TRUE(loadTileSetFromJson(tmpJson.string(), loaded));
    std::filesystem::remove(tmpJson);

    EXPECT_TRUE(loaded.flowGraph.enabled);
    EXPECT_EQ(loaded.flowGraph.clusters.size(), cfg.flowGraph.clusters.size());
    EXPECT_EQ(loaded.flowGraph.branchRules.size(), cfg.flowGraph.branchRules.size());

    // 2. Verify BiomeFlowGraph generates main spine + clusters with ZERO overlapping rooms/tunnels!
    ModularGenOutput flowOut = ModularTileGenerator::generate(loaded, 404ULL);
    EXPECT_GE(flowOut.placedTiles.size(), 10u);
    int overlaps = 0;
    for (size_t i = 0; i < flowOut.placedTiles.size(); ++i) {
        const auto& a = flowOut.placedTiles[i];
        for (size_t j = i + 1; j < flowOut.placedTiles.size(); ++j) {
            const auto& b = flowOut.placedTiles[j];
            if (a.worldX < b.worldX + b.sizeX && a.worldX + a.sizeX > b.worldX &&
                a.worldZ < b.worldZ + b.sizeZ && a.worldZ + a.sizeZ > b.worldZ) {
                overlaps++;
            }
        }
    }
    EXPECT_EQ(overlaps, 0);

    // 3. Verify REAL carved port openings: every horizontal TilePort opens BlockType::Air in perimeter wall!
    const TileTypeDef* starter = loaded.findTile("utility_starter");
    ASSERT_NE(starter, nullptr);
    WorldGrid portWorld;
    TileCarveContext pctx{*starter, starter->variants.front(), 0, 0, starter->width, starter->depth, 1, 5, 0};
    Rng prng(1ULL);
    (*TileCarverRegistry::instance().find("box_room"))(portWorld, pctx, prng);
    applyTileOverrides(portWorld, pctx);
    // East port at offsetAlong=3, width=2 -> x = width - 1 = 7, z = 3..4, y = 1..3 must be Air!
    EXPECT_EQ(portWorld.getBlock(starter->width - 1, 1, 3), BlockType::Air);
    EXPECT_EQ(portWorld.getBlock(starter->width - 1, 2, 3), BlockType::Air);

    // 4. Verify PrefabCluster mode + PinnedTiles still work cleanly
    loaded.flowGraph.enabled = false;
    loaded.pinnedTiles.push_back({"utility_boiler_hall", 0, 0, 1, 7, 0});
    loaded.pinnedTiles.push_back({"utility_control_room", 12, 2, 1, 4, 0});
    loaded.targetTileCount = 14;
    ModularGenOutput gen = ModularTileGenerator::generate(loaded, 777ULL);
    ASSERT_GE(gen.placedTiles.size(), 4u);
    EXPECT_EQ(gen.placedTiles[0].tileTypeId, "utility_boiler_hall");
    EXPECT_EQ(gen.placedTiles[1].tileTypeId, "utility_control_room");
}

TEST(EditorCoreTests, FlowGraphStrictThreeCrateRoomChainsInRowWithoutVoidHoles) {
    TileSetConfig cfg;
    cfg.name = "3-Crate Chain Test";
    cfg.rootTileId = "__none__"; // Start straight on the Main Tunnel Spine (no extra starter room!)
    cfg.flowGraph.enabled = true;
    cfg.flowGraph.spineLength = 6;
    cfg.flowGraph.spineSegmentMeters = 10;
    cfg.flowGraph.spineWidth = 5;
    cfg.flowGraph.spineHeight = 4;
    cfg.flowGraph.spineTurnChance = 0.0f; // Straight East (+X) spine

    // Single custom room with 2 base crates + 1 variant extraProp crate (= 3 crates total)
    // and an unconnected South port that MUST NOT punch a hole to void!
    TileTypeDef crateRoom;
    crateRoom.id = "three_crate_room";
    crateRoom.name = "Three Crate Room";
    crateRoom.category = TileCategory::Room;
    crateRoom.width = 6;
    crateRoom.depth = 6;
    crateRoom.baseFloorY = 1;
    crateRoom.baseCeilingY = 5;
    crateRoom.ports.push_back({PortSide::South, 2, 0, 0, 2, 3, "corridor_3m", false});
    TileVariantDef v;
    v.id = "default"; v.name = "Standard";
    TilePropSpawnDef p3;
    p3.kind = TilePropKind::Crate; p3.useExactPos = true; p3.exactPos = {4.5f, 0.0f, 3.0f}; p3.spawnChance = 1.0f;
    v.extraProps.push_back(p3);
    crateRoom.variants.push_back(v);
    for (int i = 0; i < 2; ++i) {
        TilePropSpawnDef pr;
        pr.kind = TilePropKind::Crate; pr.useExactPos = true;
        pr.exactPos = {1.5f + i * 1.5f, 0.0f, 3.0f}; pr.spawnChance = 1.0f;
        crateRoom.props.push_back(pr);
    }
    cfg.tiles.push_back(crateRoom);

    ClusterDef cl;
    cl.id = "chain3"; cl.name = "Three In A Row";
    cl.mode = ClusterStructureMode::StrictSequence;
    cl.stages.push_back({"3-Crate Chain", {"three_crate_room"}, /*min=*/3, /*max=*/3, {}, 0.0f});
    cfg.flowGraph.clusters.push_back(cl);

    SpineBranchRule br;
    br.name = "South 3-Crate Chain";
    br.enabled = true;
    br.chance = 1.0f;
    br.side = BranchSideMode::Right; // South (+Z) from East-going spine
    br.minSpacing = 2;
    br.maxInstances = 2;
    br.viaSubTunnel = false;
    br.targetClusterId = "chain3";
    cfg.flowGraph.branchRules.push_back(br);

    ModularGenOutput out = ModularTileGenerator::generate(cfg, 42ULL);

    // Count placed custom rooms (ONLY three_crate_room + main_tunnel, zero starter rooms!)
    int roomCount = 0;
    int tunnelCount = 0;
    for (const auto& t : out.placedTiles) {
        if (t.tileTypeId == "three_crate_room") roomCount++;
        else if (t.tileTypeId == "main_tunnel") tunnelCount++;
        else FAIL() << "Unexpected tile spawned: " << t.tileTypeId;
    }
    EXPECT_EQ(tunnelCount, 6);
    EXPECT_EQ(roomCount, 6); // Exactly 2 chains * 3 rooms strictly in a row!

    // Every single 3-crate room must have all 3 crate loot surfaces (2 base + 1 variant extraProp!)
    EXPECT_EQ(out.result.lootSurfaces.size(), 6u * 3u);

    // Verify all 3 rooms in the first chain are strictly collinear along Z (same worldX, stepped +6 in Z)
    std::vector<PlacedTileRecord> rooms;
    for (const auto& t : out.placedTiles) {
        if (t.tileTypeId == "three_crate_room") rooms.push_back(t);
    }
    ASSERT_GE(rooms.size(), 3u);
    EXPECT_EQ(rooms[0].worldX, rooms[1].worldX);
    EXPECT_EQ(rooms[1].worldX, rooms[2].worldX);
    EXPECT_EQ(rooms[1].worldZ, rooms[0].worldZ + 6);
    EXPECT_EQ(rooms[2].worldZ, rooms[1].worldZ + 6);

    // Verify the far unconnected South wall of the 3rd room is SOLID Concrete (NO hole into void!)
    const auto& endRoom = rooms[2];
    int southWallZ = endRoom.worldZ + endRoom.sizeZ - 1;
    EXPECT_NE(out.result.world.getBlock(endRoom.worldX + 2, 1, southWallZ), BlockType::Air);
}

TEST(EditorCoreTests, GameSyncServiceAppliesAtomicallyAndSyncsMultipleMegaCfgs) {
    namespace fs = std::filesystem;
    const fs::path tmpRoot = fs::temp_directory_path() / "mega_gamesync_unit_test";
    std::error_code ec;
    fs::remove_all(tmpRoot, ec);
    fs::create_directories(tmpRoot / "src", ec);
    fs::create_directories(tmpRoot / "build", ec);
    { std::ofstream f(tmpRoot / "CMakeLists.txt"); f << "project(MEGA)\n"; }

    const fs::path buildCfg = tmpRoot / "build" / "mega.cfg";
    const fs::path rootCfg  = tmpRoot / "mega.cfg";
    GameSettings::loadOrCreate(buildCfg.string());
    GameSettings::loadOrCreate(rootCfg.string());

    // CWD-independent project root & config discovery
    EXPECT_EQ(resolveProjectRoot(tmpRoot / "build"), fs::weakly_canonical(tmpRoot));
    auto discovered = discoverGameConfigPaths(tmpRoot);
    ASSERT_EQ(discovered.size(), 2u);

    TileSetConfig cfg = createUtilityComplexTileSetConfig();
    cfg.regionGeneratorId = "utility_macro";
    cfg.flowGraph.enabled = false;

    const fs::path tilesetPath = tmpRoot / "assets" / "world_gen" / "utility_complex_macro.json";
    auto res1 = applyTilesetToGame(cfg, tilesetPath.string(), discovered);
    ASSERT_TRUE(res1.ok) << res1.error;
    EXPECT_TRUE(res1.isInfiniteMacro);
    EXPECT_EQ(res1.updatedConfigs.size(), 2u);
    EXPECT_FALSE(fs::exists(tilesetPath.string() + ".tmp"));

    // Both mega.cfg files point to the exact same canonical path
    EXPECT_EQ(GameSettings::loadOrCreate(buildCfg.string()).worldGenConfigPath, res1.canonicalTilesetPath);
    EXPECT_EQ(GameSettings::loadOrCreate(rootCfg.string()).worldGenConfigPath, res1.canonicalTilesetPath);
    EXPECT_EQ(findActiveWorldGenConfig(tmpRoot), res1.canonicalTilesetPath);

    // Mutate tileset by adding a new custom room and re-apply -> never stale!
    TileTypeDef custom;
    custom.id = "custom_sync_room";
    custom.name = "Sync Test Room";
    custom.category = TileCategory::Room;
    custom.width = 8;
    custom.depth = 8;
    custom.variants.push_back(TileVariantDef{});
    custom.ports.push_back({PortSide::South, 3, 0, 0, 2, 3, "corridor_3m", false});
    cfg.tiles.push_back(custom);

    auto res2 = applyTilesetToGame(cfg, tilesetPath.string(), discovered);
    ASSERT_TRUE(res2.ok) << res2.error;

    TileSetConfig reloaded;
    ASSERT_TRUE(loadTileSetFromJson(GameSettings::loadOrCreate(buildCfg.string()).worldGenConfigPath, reloaded));
    EXPECT_NE(reloaded.findTile("custom_sync_room"), nullptr);

    // Invalid empty tileset must be rejected without clobbering the valid JSON on disk
    TileSetConfig broken;
    broken.tiles.clear();
    auto resBad = applyTilesetToGame(broken, tilesetPath.string(), discovered);
    EXPECT_FALSE(resBad.ok);
    TileSetConfig stillValid;
    ASSERT_TRUE(loadTileSetFromJson(res2.canonicalTilesetPath, stillValid));
    EXPECT_NE(stillValid.findTile("custom_sync_room"), nullptr);

    // Reset clears world_gen_config in all discovered mega.cfg files
    auto resetRes = resetGameToBuiltInBiomes(discovered);
    ASSERT_TRUE(resetRes.ok);
    EXPECT_TRUE(GameSettings::loadOrCreate(buildCfg.string()).worldGenConfigPath.empty());
    EXPECT_TRUE(GameSettings::loadOrCreate(rootCfg.string()).worldGenConfigPath.empty());
    EXPECT_TRUE(findActiveWorldGenConfig(tmpRoot).empty());

    fs::remove_all(tmpRoot, ec);
}

TEST(EditorCoreTests, RoomTemplatesAllPassValidatorWithZeroErrors) {
    const auto& presets = roomTemplatePresets();
    ASSERT_EQ(presets.size(), 5u);

    TileSetConfig cfg;
    for (const auto& info : presets) {
        RoomTemplateParams params;
        params.kind = info.kind;
        params.id = makeUniqueTileId(cfg, info.idPrefix);
        TileTypeDef tile = createRoomFromTemplate(params);

        EXPECT_EQ(tile.width, info.defaultWidth);
        EXPECT_EQ(tile.depth, info.defaultDepth);
        EXPECT_EQ(tile.baseCeilingY - tile.baseFloorY, info.defaultHeight);
        EXPECT_FALSE(tile.ports.empty());
        EXPECT_FALSE(tile.variants.empty());

        auto diags = validateTileArchitecture(tile);
        int errCount = 0;
        int warnCount = 0;
        for (const auto& d : diags) {
            if (d.severity == DiagnosticSeverity::Error) ++errCount;
            if (d.severity == DiagnosticSeverity::Warning) ++warnCount;
        }
        EXPECT_EQ(errCount, 0) << "Template " << info.name << " produced validator errors";
        EXPECT_EQ(warnCount, 0) << "Template " << info.name << " produced validator warnings";

        auto zones = computePortClearanceZones(tile, 0);
        ASSERT_EQ(zones.size(), tile.ports.size());
        for (const auto& z : zones) {
            EXPECT_FALSE(z.blocked) << "Template " << info.name << " port blocked: " << z.blockReason;
            EXPECT_GE(z.clearWidth, 0.80f);
            EXPECT_GE(z.clearHeight, 2.00f);
        }

        if (info.kind == RoomTemplateKind::ControlShelter) {
            bool hasGlassWindow = false;
            for (const auto& bx : tile.customBoxes) {
                if (bx.kind == TileBoxKind::Window && bx.block == BlockType::Glass) {
                    hasGlassWindow = true;
                }
            }
            EXPECT_TRUE(hasGlassWindow);
        }
        if (info.kind == RoomTemplateKind::PillaredHall) {
            int pillars = 0;
            for (const auto& bx : tile.customBoxes) {
                if (bx.kind == TileBoxKind::Pillar) ++pillars;
            }
            EXPECT_EQ(pillars, 4);
        }

        cfg.tiles.push_back(tile);
    }

    // Unique ID collision handling
    EXPECT_EQ(makeUniqueTileId(cfg, "small_utility"), "small_utility_1");
}

TEST(EditorCoreTests, MirrorSelectionBoxesPropsAndRotationsWithUndo) {
    // Rotation helpers
    EXPECT_EQ(mirrorRotation90(0, MirrorAxis::X), 0);
    EXPECT_EQ(mirrorRotation90(1, MirrorAxis::X), 3);
    EXPECT_EQ(mirrorRotation90(2, MirrorAxis::X), 2);
    EXPECT_EQ(mirrorRotation90(3, MirrorAxis::X), 1);

    EXPECT_EQ(mirrorRotation90(0, MirrorAxis::Z), 2);
    EXPECT_EQ(mirrorRotation90(1, MirrorAxis::Z), 1);
    EXPECT_EQ(mirrorRotation90(2, MirrorAxis::Z), 0);
    EXPECT_EQ(mirrorRotation90(3, MirrorAxis::Z), 3);

    EXPECT_NEAR(mirrorYawDeg(90.0f, MirrorAxis::X), 270.0f, 1e-3f);
    EXPECT_NEAR(mirrorYawDeg(0.0f, MirrorAxis::Z), 180.0f, 1e-3f);

    TileTypeDef tile = createRoomFromTemplate({RoomTemplateKind::EmptyShell, "mir_room", "Mirror", 8, 6, 4});
    TileWallBoxDef bx;
    bx.name = "Desk";
    bx.pos = {1.50f, 0.0f, 1.20f};
    bx.size = {1.00f, 0.80f, 0.60f};
    bx.yawDeg = 90.0f;
    tile.customBoxes.push_back(bx);

    TilePropSpawnDef pr;
    pr.kind = TilePropKind::Crate;
    pr.useExactPos = true;
    pr.exactPos = {2.00f, 0.0f, 1.50f};
    pr.yawDeg = 90.0f;
    tile.props.push_back(pr);
    int propIdx = static_cast<int>(tile.props.size()) - 1;

    SelectionModel sel;
    sel.add({ObjectKind::TileBox, 0, 0});
    sel.add({ObjectKind::TileProp, static_cast<uint64_t>(propIdx), propIdx});

    CommandStack stack;
    TileTypeDef before = tile;
    int changed = mirrorSelection(tile, sel, MirrorAxis::X, true);
    EXPECT_EQ(changed, 2);
    // Room width = 8 -> center X = 4.0. Box [1.5..2.5] mirrors to [5.5..6.5]
    EXPECT_NEAR(tile.customBoxes[0].pos.x, 5.50f, 1e-3f);
    EXPECT_NEAR(tile.customBoxes[0].yawDeg, 270.0f, 1e-3f);
    // Prop x = 2.0 mirrors to 6.0, yaw 90 -> 270
    EXPECT_NEAR(tile.props[propIdx].exactPos.x, 6.00f, 1e-3f);
    EXPECT_NEAR(tile.props[propIdx].yawDeg, 270.0f, 1e-3f);

    stack.pushApplied(std::make_unique<SnapshotCommand<TileTypeDef>>("Mirror X", &tile, before, tile));
    EXPECT_TRUE(stack.undo());
    EXPECT_NEAR(tile.customBoxes[0].pos.x, 1.50f, 1e-3f);
    EXPECT_NEAR(tile.props[propIdx].exactPos.x, 2.00f, 1e-3f);
    EXPECT_TRUE(stack.redo());
    EXPECT_NEAR(tile.customBoxes[0].pos.x, 5.50f, 1e-3f);

    // Mirror Z across room depth = 6 -> center Z = 3.0
    mirrorSelection(tile, sel, MirrorAxis::Z, true);
    // Box z [1.2..1.8] mirrors to [4.2..4.8]
    EXPECT_NEAR(tile.customBoxes[0].pos.z, 4.20f, 1e-3f);
    EXPECT_NEAR(tile.props[propIdx].exactPos.z, 4.50f, 1e-3f);
}

TEST(EditorCoreTests, DropSelectionToSupportFloorAndTable) {
    TileTypeDef tile = createRoomFromTemplate({RoomTemplateKind::EmptyShell, "drop_room", "Drop", 8, 8, 4});

    // Unselected table at y = 0..0.85
    TileWallBoxDef table;
    table.name = "Table";
    table.pos = {2.00f, 0.0f, 2.00f};
    table.size = {2.00f, 0.85f, 1.50f};
    table.collidable = true;
    tile.customBoxes.push_back(table);

    // Floating box above table
    TileWallBoxDef crateOnTable;
    crateOnTable.name = "SmallBox";
    crateOnTable.pos = {2.50f, 2.40f, 2.50f};
    crateOnTable.size = {0.50f, 0.50f, 0.50f};
    tile.customBoxes.push_back(crateOnTable);

    // Floating prop above open floor
    TilePropSpawnDef floatingCrate;
    floatingCrate.kind = TilePropKind::Crate;
    floatingCrate.useExactPos = true;
    floatingCrate.exactPos = {5.50f, 1.93f, 5.50f};
    tile.props.push_back(floatingCrate);
    int propIdx = static_cast<int>(tile.props.size()) - 1;

    SelectionModel sel;
    sel.add({ObjectKind::TileBox, 1, 1});
    sel.add({ObjectKind::TileProp, static_cast<uint64_t>(propIdx), propIdx});

    int moved = dropSelectionToSupport(tile, sel);
    EXPECT_EQ(moved, 2);
    EXPECT_NEAR(tile.customBoxes[1].pos.y, 0.85f, 1e-3f);
    EXPECT_NEAR(tile.props[propIdx].exactPos.y, 0.0f, 1e-3f);

    // Dropping again when already resting should move 0 objects
    EXPECT_EQ(dropSelectionToSupport(tile, sel), 0);
}

TEST(EditorCoreTests, AlignSelectionToNearestWallFacesRoomCenter) {
    TileTypeDef tile = createRoomFromTemplate({RoomTemplateKind::EmptyShell, "wall_room", "Wall", 8, 8, 4});

    // Near North wall (z = 1.8 -> inner North wall is z = 1.0)
    TilePropSpawnDef pNorth;
    pNorth.kind = TilePropKind::Cabinet;
    pNorth.useExactPos = true;
    pNorth.exactPos = {4.00f, 0.0f, 1.80f};
    pNorth.yawDeg = 180.0f;
    tile.props.push_back(pNorth);
    int idxN = static_cast<int>(tile.props.size()) - 1;

    // Near East wall (x = 6.2 -> inner East wall is x = 7.0)
    TilePropSpawnDef pEast;
    pEast.kind = TilePropKind::Cabinet;
    pEast.useExactPos = true;
    pEast.exactPos = {6.20f, 0.0f, 4.00f};
    pEast.yawDeg = 0.0f;
    tile.props.push_back(pEast);
    int idxE = static_cast<int>(tile.props.size()) - 1;

    // Box near South wall (z = 5.5 -> inner South wall is z = 7.0)
    TileWallBoxDef bSouth;
    bSouth.name = "Console";
    bSouth.pos = {3.50f, 0.0f, 5.50f};
    bSouth.size = {1.20f, 0.90f, 0.50f};
    bSouth.yawDeg = 0.0f;
    tile.customBoxes.push_back(bSouth);

    SelectionModel sel;
    sel.add({ObjectKind::TileProp, static_cast<uint64_t>(idxN), idxN});
    sel.add({ObjectKind::TileProp, static_cast<uint64_t>(idxE), idxE});
    sel.add({ObjectKind::TileBox, 0, 0});

    int aligned = alignSelectionToNearestWall(tile, sel);
    EXPECT_EQ(aligned, 3);

    // North cabinet faces +Z (0 deg), thin half-depth 0.30 -> z = 1.30
    EXPECT_NEAR(tile.props[idxN].yawDeg, 0.0f, 1e-3f);
    EXPECT_NEAR(tile.props[idxN].exactPos.z, 1.30f, 1e-3f);

    // East cabinet faces -X (270 deg), rotated half-extent along X is 0.30 -> x = 6.70
    EXPECT_NEAR(tile.props[idxE].yawDeg, 270.0f, 1e-3f);
    EXPECT_NEAR(tile.props[idxE].exactPos.x, 6.70f, 1e-3f);

    // South box faces -Z (180 deg), flush against z = 7.0 -> pos.z = 6.50
    EXPECT_NEAR(tile.customBoxes[0].yawDeg, 180.0f, 1e-3f);
    EXPECT_NEAR(tile.customBoxes[0].pos.z, 6.50f, 1e-3f);
}

TEST(EditorCoreTests, PortClearanceZonesDetectBlockedAndClear) {
    TileTypeDef tile = createRoomFromTemplate({RoomTemplateKind::EmptyShell, "clr_room", "Clearance", 6, 6, 4});
    // EmptyShell has 1 South port at offsetAlong = 2, width = 2, height = 3
    auto zones1 = computePortClearanceZones(tile, 0);
    ASSERT_EQ(zones1.size(), 1u);
    EXPECT_FALSE(zones1[0].blocked);
    EXPECT_GE(zones1[0].clearWidth, 0.80f);
    EXPECT_GE(zones1[0].clearHeight, 2.00f);

    // Non-blocking cutout box inside doorway should NOT block
    TileWallBoxDef cutout;
    cutout.name = "TrimCutout";
    cutout.kind = TileBoxKind::Cutout;
    cutout.pos = {2.20f, 0.0f, 4.50f};
    cutout.size = {1.00f, 2.00f, 0.50f};
    tile.customBoxes.push_back(cutout);
    auto zones2 = computePortClearanceZones(tile, 0);
    EXPECT_FALSE(zones2[0].blocked);

    // Solid obstacle right in front of South port MUST flag blocked
    TileWallBoxDef blocker;
    blocker.name = "Barricade";
    blocker.kind = TileBoxKind::Wall;
    blocker.pos = {2.20f, 0.0f, 4.50f};
    blocker.size = {1.20f, 1.50f, 0.40f};
    blocker.collidable = true;
    tile.customBoxes.push_back(blocker);
    auto zones3 = computePortClearanceZones(tile, 0);
    EXPECT_TRUE(zones3[0].blocked);
    EXPECT_NE(zones3[0].blockReason.find("Barricade"), std::string::npos);

    // Remove box, add low headroom port -> blocked
    tile.customBoxes.clear();
    tile.ports[0].height = 1;
    auto zones4 = computePortClearanceZones(tile, 0);
    EXPECT_TRUE(zones4[0].blocked);
}
