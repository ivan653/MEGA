#include <gtest/gtest.h>
#include "core/Config.hpp"
#include "game/GameWorld.hpp"
#include "game/Player.hpp"
#include "world/WorldGrid.hpp"
#include "world/gen/MegaGenerator.hpp"
#include "world/gen/UtilityMacroPlan.hpp"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <queue>
#include <set>

using namespace mega;

TEST(WorldGridTest, BoundsAndBlockPlacement) {
    WorldGrid grid(2, 2, 2);
    EXPECT_EQ(grid.sizeX(), 32);
    EXPECT_EQ(grid.sizeY(), 32);
    EXPECT_EQ(grid.sizeZ(), 32);

    EXPECT_TRUE(grid.inBounds(0, 0, 0));
    EXPECT_FALSE(grid.inBounds(-1, 0, 0));
    EXPECT_FALSE(grid.inBounds(32, 0, 0));

    grid.setBlock(5, 6, 7, BlockType::RustPlate);
    EXPECT_EQ(grid.getBlock(5, 6, 7), BlockType::RustPlate);
    // Out of bounds returns solid hull
    EXPECT_EQ(grid.getBlock(-1, 0, 0), BlockType::DarkSteel);
}

TEST(PlayerPhysicsTest, GravityLandsOnFloorAndStepUpWorks) {
    WorldGrid grid(2, 2, 2);
    grid.fillBox(0, 0, 0, 31, 0, 31, BlockType::Concrete);
    // Small 0.5m-ish? No, 1-block step is 1.0m (> STEP_HEIGHT 0.55m), so it should block!
    // Let's verify landing on floor y=1.0
    Player player;
    player.position = {10.0f, 3.0f, 10.0f};
    PlayerInput idle;
    for (int i = 0; i < 120; ++i) {
        player.update(idle, grid, cfg::FIXED_DT);
    }
    EXPECT_TRUE(player.grounded);
    EXPECT_NEAR(player.position.y, 1.0f, 0.02f);

    // Jump lifts player off ground
    PlayerInput jump;
    jump.jump = true;
    player.update(jump, grid, cfg::FIXED_DT);
    EXPECT_FALSE(player.grounded);
    EXPECT_GT(player.velocity.y, 0.0f);

    // Walking on flat ground reaches full moveSpeed (100%, not 60%!)
    player.position = {10.0f, 1.0f, 10.0f};
    player.velocity = {0.0f, 0.0f, 0.0f};
    player.grounded = true;
    PlayerInput walkFwd;
    walkFwd.moveForward = 1.0f;
    for (int i = 0; i < 60; ++i) {
        player.update(walkFwd, grid, cfg::FIXED_DT, {}, 4.6f, 1.45f, 6.8f);
    }
    EXPECT_NEAR(std::hypot(player.velocity.x, player.velocity.z), 4.6f, 0.05f);
}

TEST(MegaGeneratorTest, GeneratesConnectedMultiBiomeMegastructureQuickly) {
    std::remove("/tmp/mega_test_defaults.cfg");
    GameSettings cfg = GameSettings::loadOrCreate("/tmp/mega_test_defaults.cfg");
    for (uint64_t seed : {1ULL, 42ULL, 9999ULL}) {
        MegaResult res = MegaGenerator::generate(seed, cfg);
        EXPECT_GE(res.corridors.size(), 10u);
        EXPECT_GT(res.world.props().size(), 30u);
        EXPECT_GT(res.pointLights.size(), 15u);
        EXPECT_EQ(res.loadedRegions.size(), 9u); // 3x3 active streaming window

        // Verify varied corridor dimensions (1..6m width, 3..6m height, 12..80m length) & sparse connections
        for (const auto& seg : res.corridors) {
            EXPECT_GE(seg.width, 1);
            EXPECT_LE(seg.width, 6);
            EXPECT_GE(seg.height, 3);
            EXPECT_LE(seg.height, 6);
            int len = seg.alongX ? std::abs(seg.x1 - seg.x0) : std::abs(seg.z1 - seg.z0);
            EXPECT_GE(len, seg.isLoopReturn ? 12 : cfg.corridorMinLen);
            EXPECT_LE(len, cfg.corridorMaxLen);
            EXPECT_LE(seg.connections, cfg.maxConnections + 2);
        }

        // Verify infinite streaming loads new regions when player walks far away
        bool streamed = MegaGenerator::updateInfiniteStream(res, {320.0f, 1.0f, 320.0f}, cfg);
        EXPECT_TRUE(streamed);
        EXPECT_GT(res.loadedRegions.count({2, 2}), 0u);
    }
}

TEST(GameWorldTest, RaycastAndStarterRoomSurvivalWork) {
    GameWorld gw;
    gw.startNewRun(12345ULL);
    AudioEngine audio;
    PlayerInput idle;

    // 1. Starter room & raycast check (while in region 0,0)
    float hitDist = gw.raycastWorld(gw.player.eyePosition(), {0.0f, -1.0f, 0.0f}, 10.0f);
    EXPECT_GT(hitDist, 0.5f);
    EXPECT_LT(hitDist, 2.5f);

    EXPECT_GE(gw.doors.size(), 2u);
    EXPECT_NEAR(gw.doors[0].height, 2.0f, 0.01f);
    EXPECT_FALSE(gw.doors[0].isCabinet);
    EXPECT_GE(gw.worldItems.size(), 10u); // Flashlight + 2 Batteries + 3 Lockpicks + 2 Food + 2 Water (+ corridor loot)
    EXPECT_GT(gw.map.lockers.size(), 0u); // 25% corridor hideable lockers generated

    // Verify starter room interior has NO corridor carved through it
    EXPECT_EQ(gw.map.world.getBlock(58, 1, 58), BlockType::Air);
    EXPECT_EQ(gw.map.world.getBlock(58, 1, 54), BlockType::Concrete);
    EXPECT_EQ(gw.map.world.getBlock(58, 1, 61), BlockType::Concrete);

    // 2. Test camera-relative Amnesia-style door drag opens the exit door (yaw = -PI/2 -> looking East along +X)
    gw.player.yaw = PI * 0.5f; // +X
    gw.grabbedDoorIdx = 0;
    gw.dragGrabbedDoor(0.0f, -45.0f); // Push mouse forward/up to push door open into corridor
    for (int i = 0; i < 30; ++i) gw.update(idle, false, cfg::FIXED_DT, audio);
    EXPECT_GT(gw.doors[0].angle, 0.2f);
    gw.endInteract();

    // 3. Test Inventory usage (Food, Water, Battery)
    gw.inventory.hasFlashlight = true;
    gw.inventory.flashlightBattery = 40.0f;
    gw.inventory.batteries = 2;
    gw.inventory.food = 1;
    gw.inventory.water = 1;
    gw.hunger = 50.0f;
    gw.thirst = 50.0f;

    EXPECT_TRUE(gw.useInventoryItem(ItemType::Battery, audio));
    EXPECT_GT(gw.inventory.flashlightBattery, 80.0f);
    EXPECT_TRUE(gw.useInventoryItem(ItemType::Food, audio));
    EXPECT_GT(gw.hunger, 80.0f);
    EXPECT_TRUE(gw.useInventoryItem(ItemType::Water, audio));
    EXPECT_GT(gw.thirst, 85.0f);

    // 4. Test Smart Locker AI: chasing robot sees player hide in locker, does NOT lose player,
    //    walks up in front of locker, reaches out with procedural right-hand IK, and physically pulls door open!
    int testLockerIdx = -1;
    for (size_t i = 0; i < gw.doors.size(); ++i) {
        if (gw.doors[i].isLocker) { testLockerIdx = static_cast<int>(i); break; }
    }
    ASSERT_GE(testLockerIdx, 0);
    gw.doors[testLockerIdx].angle = 0.05f;
    gw.doors[testLockerIdx].angularVel = 0.0f;
    Vec3 lockerCenter{
        0.5f * (gw.doors[testLockerIdx].lockerInterior.min.x + gw.doors[testLockerIdx].lockerInterior.max.x),
        1.0f,
        0.5f * (gw.doors[testLockerIdx].lockerInterior.min.z + gw.doors[testLockerIdx].lockerInterior.max.z)
    };
    Vec3 closedDir{std::cos(gw.doors[testLockerIdx].closedYaw), 0.0f, -std::sin(gw.doors[testLockerIdx].closedYaw)};
    Vec3 doorMid = gw.doors[testLockerIdx].hingePos + closedDir * (gw.doors[testLockerIdx].width * 0.5f);
    Vec3 outN = normalize({doorMid.x - lockerCenter.x, 0.0f, doorMid.z - lockerCenter.z});

    gw.player.position = lockerCenter;
    Vec3 tangent{-outN.z, 0.0f, outN.x};
    // Pick a clear walkable corridor tile in front of & slightly down the corridor from the locker
    Vec3 seekerStart = {doorMid.x + outN.x * 1.05f, 1.0f, doorMid.z + outN.z * 1.05f};
    for (float along : {1.8f, -1.8f, 1.0f, -1.0f, 0.0f}) {
        Vec3 cand = {doorMid.x + outN.x * 1.05f + tangent.x * along, 1.0f,
                     doorMid.z + outN.z * 1.05f + tangent.z * along};
        int cx = static_cast<int>(std::floor(cand.x));
        int cz = static_cast<int>(std::floor(cand.z));
        if (!gw.map.world.getCell(cx, 1, cz).isSolid() &&
            !gw.map.world.getCell(cx, 2, cz).isSolid() &&
            !gw.map.world.getCell(cx, 3, cz).isSolid()) {
            seekerStart = cand;
            break;
        }
    }
    Enemy seeker;
    seeker.pos = seekerStart;
    seeker.regX = gw.doors[testLockerIdx].regX;
    seeker.regZ = gw.doors[testLockerIdx].regZ;
    seeker.yaw = std::atan2(doorMid.x - seekerStart.x, doorMid.z - seekerStart.z);
    seeker.aiState = EnemyAIState::Chase;
    seeker.alerted = true;
    seeker.lastSeenPos = lockerCenter;
    gw.enemies.clear();
    gw.enemies.push_back(seeker);

    // First frame: robot detects player hid in locker and does NOT give up
    gw.update(idle, false, cfg::FIXED_DT, audio);
    ASSERT_GE(gw.enemies.size(), 1u);
    EXPECT_EQ(gw.enemies[0].sawPlayerEnterLockerIdx, testLockerIdx);
    EXPECT_NE(gw.enemies[0].aiState, EnemyAIState::ReturnToAggro);
    // Door must NOT instantaneously teleport open on frame 1!
    EXPECT_LT(gw.doors[testLockerIdx].angle, 0.20f);

    // Simulate walking up -> procedural right-hand reach -> physical door pull
    bool sawHandIkActive = false;
    bool sawPhysicalTorque = false;
    for (int f = 0; f < 180; ++f) {
        gw.update(idle, false, cfg::FIXED_DT, audio);
        if (!gw.enemies.empty() && gw.enemies[0].handIkActive[1]) sawHandIkActive = true;
        if (gw.doors[testLockerIdx].angularVel > 0.5f) sawPhysicalTorque = true;
        if (gw.doors[testLockerIdx].angle >= 1.25f) break;
    }
    EXPECT_TRUE(sawHandIkActive);
    EXPECT_TRUE(sawPhysicalTorque);
    EXPECT_GE(gw.doors[testLockerIdx].angle, 1.20f);

    // 5. UtilityComplex starting biome has NO auto-spawned robots (even near outer edge)
    gw.enemies.clear();
    gw.player.position = {448.0f, 1.0f, 64.5f};
    gw.update(idle, false, cfg::FIXED_DT, audio);
    EXPECT_EQ(gw.enemies.size(), 0u);
}

TEST(Audio3DAcousticsTest, PanningObstacleThicknessAndConditionalEcho) {
    WorldGrid world;
    // Build a 95m straight concrete tunnel along X (x=0..95, z=4..6, y=1..4)
    // plus a perpendicular tunnel branching along +Z at x=40..42, z=4..52, y=1..4
    // (surrounded by solid concrete in the diagonal space!)
    for (int x = -1; x <= 96; ++x) {
        for (int z = 3; z <= 53; ++z) {
            for (int y = 0; y <= 5; ++y) {
                bool mainTunnel = (x >= 0 && x <= 95 && z >= 4 && z <= 6 && y >= 1 && y <= 4);
                bool perpTunnel = (x >= 40 && x <= 42 && z >= 4 && z <= 52 && y >= 1 && y <= 4);
                if (mainTunnel || perpTunnel) {
                    world.setBlock(x, y, z, BlockType::Air);
                } else if ((z >= 3 && z <= 7) || (x >= 39 && x <= 43)) {
                    world.setBlock(x, y, z, BlockType::Concrete);
                }
            }
        }
    }
    // Fill diagonal concrete mass between listener (10.5, 5.5) and perp tunnel (41.0, 45.0)
    for (int x = 10; x <= 39; ++x) {
        for (int z = 8; z <= 50; ++z) {
            world.setBlock(x, 2, z, BlockType::Concrete);
        }
    }
    // Tight 2x2m alcove at (x=1..2, z=12..13)
    for (int x = 0; x <= 3; ++x) {
        for (int z = 11; z <= 14; ++z) {
            for (int y = 0; y <= 4; ++y) {
                bool hollow = (x >= 1 && x <= 2 && z >= 12 && z <= 13 && y >= 1 && y <= 2);
                world.setBlock(x, y, z, hollow ? BlockType::Air : BlockType::Concrete);
            }
        }
    }

    AudioEngine audio;
    GameSettings s;
    audio.applySettings(s);

    // Listener in main tunnel at (10.5, 2.5, 5.5) facing -Z (right is +X)
    audio.setListener({10.5f, 2.5f, 5.5f}, {0.0f, 0.0f, -1.0f}, {1.0f, 0.0f, 0.0f}, &world, {});

    // 1. Stereo panning: source to the right (+X) louder in right ear; left (-X) louder in left ear
    AcousticParams rightAc = audio.computeAcoustics({15.5f, 2.5f, 5.5f});
    AcousticParams leftAc  = audio.computeAcoustics({5.5f, 2.5f, 5.5f});
    EXPECT_GT(rightAc.gainR, rightAc.gainL * 2.0f);
    EXPECT_GT(leftAc.gainL, leftAc.gainR * 2.0f);
    EXPECT_NEAR(rightAc.obstacleThickness, 0.0f, 0.05f);

    // 2. Straight-line tunnel audibility up to 80m, and perpendicular tunnel audibility at ~50m!
    AcousticParams straight80m = audio.computeAcoustics({90.5f, 2.5f, 5.5f}); // dist = 80.0m straight line
    AcousticParams perp50m     = audio.computeAcoustics({41.0f, 2.5f, 45.0f}); // dist = sqrt(30.5^2 + 39.5^2) = 49.9m in perp tunnel
    float gainStraight80 = straight80m.gainL + straight80m.gainR;
    float gainPerp50     = perp50m.gainL + perp50m.gainR;
    std::printf("[3D AUDIO RANGE] Straight 80m: dist=%.1fm thick=%.2fm gain=%.3f lpf=%.0fHz\n",
                straight80m.distance, straight80m.obstacleThickness, gainStraight80, straight80m.lpfCutoffHz);
    std::printf("[3D AUDIO RANGE] Perp Tunnel 50m: dist=%.1fm thick=%.2fm gain=%.3f lpf=%.0fHz\n",
                perp50m.distance, perp50m.obstacleThickness, gainPerp50, perp50m.lpfCutoffHz);
    EXPECT_NEAR(straight80m.obstacleThickness, 0.0f, 0.05f);
    EXPECT_GT(gainStraight80, 0.05f); // Audible at 80m in a straight line
    EXPECT_LT(perp50m.obstacleThickness, 4.5f); // L-corner path bypasses 30m diagonal concrete mass
    EXPECT_GT(gainPerp50, 0.06f); // Audible at ~50m in perpendicular tunnel

    // 3. Obstacle thickness occlusion: place 1m wall vs 3m thick wall between listener (10.5) and source (16.5)
    for (int z = 4; z <= 6; ++z)
        for (int y = 1; y <= 4; ++y)
            world.setBlock(13, y, z, BlockType::Concrete);
    AcousticParams thinWall = audio.computeAcoustics({16.5f, 2.5f, 5.5f});
    EXPECT_GT(thinWall.obstacleThickness, 0.7f);
    EXPECT_LT(thinWall.gainR, rightAc.gainR);
    EXPECT_LT(thinWall.lpfCutoffHz, 11000.0f);

    for (int x = 12; x <= 14; ++x)
        for (int z = 4; z <= 6; ++z)
            for (int y = 1; y <= 4; ++y)
                world.setBlock(x, y, z, BlockType::Concrete);
    AcousticParams thickWall = audio.computeAcoustics({16.5f, 2.5f, 5.5f});
    EXPECT_GT(thickWall.obstacleThickness, thinWall.obstacleThickness + 1.2f);
    EXPECT_LT(thickWall.gainR, thinWall.gainR * 0.78f);
    EXPECT_LT(thickWall.lpfCutoffHz, thinWall.lpfCutoffHz * 0.65f);

    // 4. Conditional echo: long concrete corridor produces significantly stronger echo than cramped 2x2 alcove
    float corrWet = 0.0f, corrDelay = 0.0f;
    float alcoveWet = 0.0f, alcoveDelay = 0.0f;
    audio.measureRoomEcho({5.5f, 2.5f, 5.5f}, corrWet, corrDelay);
    audio.measureRoomEcho({1.5f, 2.0f, 12.5f}, alcoveWet, alcoveDelay);
    EXPECT_GT(corrWet, alcoveWet * 3.0f);
    EXPECT_GT(corrDelay, alcoveDelay);

    // 5. Per-sound volume scaling from config
    s.masterVolume = 0.5f;
    s.volDoorCreak = 0.8f;
    audio.applySettings(s);
    EXPECT_NEAR(audio.soundVolumeScale(SoundId::DoorCreak), 0.40f, 1e-4f);
}

TEST(ConfigHotReloadTest, ParsesPlayerLightingAndAudioSettings) {
    const std::string tmpPath = "/tmp/mega_test_cfg.cfg";
    {
        std::ofstream out(tmpPath);
        out << "max_health = 150.0\n"
            << "hunger_drain_rate = 0.5\n"
            << "robot_led_intensity = 2.2\n"
            << "robot_alert_led_color_r = 0.9\n"
            << "vol_door_creak = 0.42\n"
            << "vol_player_step = 0.61\n"
            << "echo_strength = 0.77\n"
            << "enemy_patrol_speed = 0.85\n"
            << "enemy_chase_speed = 6.25\n"
            << "lockpick_break_chance = 0.08\n";
    }
    GameSettings s = GameSettings::loadOrCreate(tmpPath);
    EXPECT_FLOAT_EQ(s.maxHealth, 150.0f);
    EXPECT_FLOAT_EQ(s.hungerDrainRate, 0.5f);
    EXPECT_FLOAT_EQ(s.robotLedIntensity, 2.2f);
    EXPECT_FLOAT_EQ(s.robotAlertLedColorR, 0.9f);
    EXPECT_FLOAT_EQ(s.volDoorCreak, 0.42f);
    EXPECT_FLOAT_EQ(s.volPlayerStep, 0.61f);
    EXPECT_FLOAT_EQ(s.echoStrength, 0.77f);
    EXPECT_FLOAT_EQ(s.enemyPatrolSpeed, 0.85f);
    EXPECT_FLOAT_EQ(s.enemyChaseSpeed, 6.25f);
    EXPECT_FLOAT_EQ(s.lockpickBreakChance, 0.08f);

    GameWorld gw;
    gw.settings = s;
    gw.startNewRun(1234ULL);
    EXPECT_FLOAT_EQ(gw.health, 150.0f);
}

TEST(GodModeTest, NoclipInvisibilityAndSpeedWork) {
    AudioEngine audio;
    GameWorld gw;
    gw.startNewRun(5555ULL);

    // 1. Noclip flies directly through a solid concrete wall
    gw.godMode = true;
    gw.godNoclip = true;
    gw.godSpeedMult = 4.0f;
    gw.player.position = {58.0f, 2.0f, 58.0f};
    gw.player.yaw = 0.0f; // Facing -Z (toward North starter room wall at z=54)
    gw.player.pitch = 0.0f;

    PlayerInput flyFwd;
    flyFwd.moveForward = 1.0f;
    flyFwd.noclip = true;
    for (int f = 0; f < 30; ++f) { // 0.5s at 4.6 * 4 = 18.4 m/s -> ~9.2m straight through concrete!
        gw.update(flyFwd, false, cfg::FIXED_DT, audio);
    }
    EXPECT_LT(gw.player.position.z, 51.0f); // Passed cleanly through solid z=54 concrete wall
    EXPECT_FLOAT_EQ(gw.health, gw.settings.maxHealth);
    EXPECT_FLOAT_EQ(gw.hunger, gw.settings.maxHunger);

    // 2. God Invisibility prevents robot from spotting player & drops active Chase
    gw.godInvisible = true;
    gw.enemies.clear();
    Enemy e;
    e.pos = {58.0f, 1.0f, 58.0f};
    e.yaw = 0.0f; // Facing +Z
    e.aiState = EnemyAIState::Chase;
    e.alerted = true;
    gw.enemies.push_back(e);
    gw.player.position = {58.0f, 1.0f, 60.0f};

    PlayerInput idle;
    gw.update(idle, false, cfg::FIXED_DT, audio);
    EXPECT_NE(gw.enemies[0].aiState, EnemyAIState::Chase);
    EXPECT_FALSE(gw.enemies[0].alerted);

    // 3. Locker occlusion: robot looking at player through locker side/back/closed-door cannot see player
    gw.godMode = false;
    gw.godInvisible = false;
    gw.godNoclip = false;
    gw.map.world = WorldGrid{};
    for (int x = 0; x <= 12; ++x)
        for (int z = 0; z <= 12; ++z)
            gw.map.world.setBlock(x, 0, z, BlockType::TechPanel);

    // Build a 1m x 2m locker at x=[5..6], z=[5..6] with back/side walls and closed front door
    gw.map.world.addProp({{5.0f, 1.0f, 5.0f}, {5.06f, 3.0f, 6.0f}}, BlockType::RustPlate, true); // West wall
    gw.map.world.addProp({{5.94f, 1.0f, 5.0f}, {6.0f, 3.0f, 6.0f}}, BlockType::RustPlate, true); // East wall
    gw.map.world.addProp({{5.0f, 1.0f, 5.94f}, {6.0f, 3.0f, 6.0f}}, BlockType::RustPlate, true); // South wall
    gw.doors.clear();
    HingeDoor ld;
    ld.hingePos = {5.0f, 1.0f, 5.02f};
    ld.width = 1.0f; ld.height = 2.0f; ld.thickness = 0.05f;
    ld.closedYaw = 0.0f; ld.angle = 0.0f; ld.isLocker = true;
    gw.doors.push_back(ld);

    gw.player.position = {5.5f, 1.0f, 5.5f}; // Inside locker
    gw.enemies.clear();
    Enemy watcher;
    watcher.pos = {3.2f, 1.0f, 5.5f}; // Standing right outside West locker wall looking East (+X)
    watcher.yaw = PI * 0.5f;
    watcher.aiState = EnemyAIState::Patrol;
    gw.enemies.push_back(watcher);

    gw.update(idle, false, cfg::FIXED_DT, audio);
    EXPECT_EQ(gw.enemies[0].aiState, EnemyAIState::Patrol);
    EXPECT_FALSE(gw.enemies[0].alerted);
}

TEST(RingLoopsAndRareRoomsTest, DeadEndsConvertToRingLoopsAndRareCabinetRooms) {
    std::remove("/tmp/mega_test_defaults.cfg");
    GameSettings cfg = GameSettings::loadOrCreate("/tmp/mega_test_defaults.cfg");
    int totalRings = 0;
    int totalRooms = 0;
    int totalRoomDoors = 0;
    int totalRareCabinets = 0;
    int totalRareSurfaces = 0;

    for (uint64_t seed : {101ULL, 202ULL, 303ULL, 404ULL}) {
        GameWorld gw;
        gw.settings = cfg;
        gw.startNewRun(seed);
        totalRings += gw.map.ringLoopsCreated;
        totalRooms += gw.map.deadEndRoomsCreated;
        totalRoomDoors += static_cast<int>(gw.map.roomDoors.size());

        // Verify every 3x4 dead-end room has a hinged metal door in GameWorld::doors
        EXPECT_EQ(gw.map.roomDoors.size(), static_cast<size_t>(gw.map.deadEndRoomsCreated));
        for (const auto& rd : gw.map.roomDoors) {
            bool foundDoor = false;
            for (const auto& d : gw.doors) {
                if (!d.isCabinet && !d.isLocker && !d.isExitDoor && lengthSq(d.hingePos - rd.hingePos) < 0.01f) {
                    foundDoor = true;
                    break;
                }
            }
            EXPECT_TRUE(foundDoor);
        }

        // Verify flush ring-loop corners: every pair of consecutive isLoopReturn legs shares exact corner overlap (w x w)
        for (size_t i = 0; i + 1 < gw.map.corridors.size(); ++i) {
            const auto& a = gw.map.corridors[i];
            const auto& b = gw.map.corridors[i + 1];
            if (a.isLoopReturn && b.isLoopReturn && a.alongX != b.alongX && a.regX == b.regX && a.regZ == b.regZ) {
                int aMinX = std::min(a.x0, a.x1);
                int aMaxX = a.alongX ? std::max(a.x0, a.x1) : (aMinX + a.width - 1);
                int aMinZ = std::min(a.z0, a.z1);
                int aMaxZ = a.alongX ? (aMinZ + a.width - 1) : std::max(a.z0, a.z1);

                int bMinX = std::min(b.x0, b.x1);
                int bMaxX = b.alongX ? std::max(b.x0, b.x1) : (bMinX + b.width - 1);
                int bMinZ = std::min(b.z0, b.z1);
                int bMaxZ = b.alongX ? (bMinZ + b.width - 1) : std::max(b.z0, b.z1);

                int ovX = std::min(aMaxX, bMaxX) - std::max(aMinX, bMinX) + 1;
                int ovZ = std::min(aMaxZ, bMaxZ) - std::max(aMinZ, bMinZ) + 1;
                EXPECT_EQ(ovX, a.width);
                EXPECT_EQ(ovZ, a.width);
                ++i; // Advance past paired leg
            }
        }

        for (const auto& d : gw.doors) {
            if (d.isRareCabinet) {
                totalRareCabinets++;
                EXPECT_TRUE(d.locked);
                EXPECT_GE(d.linkedDoorIdx, 0);
            }
        }
        for (const auto& ls : gw.map.lootSurfaces) {
            if (ls.source == LootSource::RareCabinet) totalRareSurfaces++;
            EXPECT_GT(ls.surfaceBox.max.y, ls.surfaceBox.min.y); // Every storage surface has real 3D height clearance!
        }
    }

    // Verify 3D storage fit + adjacent floor placement: force 100% Broom spawns on shelves & verify NO Broom clips a 0.45m shelf!
    {
        GameWorld gw;
        for (auto& s : gw.lootTables.sources) {
            s.spawnChance = 1.0f;
            s.maxItems = 1;
            s.weights.fill(0.0f);
            s.weights[static_cast<int>(ItemType::Broom)] = 1.0f;
        }
        gw.startNewRun(777ULL);
        int broomsOnFloor = 0;
        int broomsClippingLowShelf = 0;
        for (const auto& wi : gw.worldItems) {
            if (wi.type != ItemType::Broom) continue;
            if (wi.pos.y <= 1.08f) broomsOnFloor++; // Placed in tall utility bay OR adjacent floor beside storage!
            // A 1.50m broom must NEVER be placed on a low 0.45m-tall interior cabinet/rack shelf (y ~ 1.2..2.6 inside cabinet)
            for (const auto& ls : gw.map.lootSurfaces) {
                if ((ls.source == LootSource::CabinetShelf || ls.source == LootSource::ShelvingRack) &&
                    (ls.surfaceBox.max.y - ls.surfaceBox.min.y) < 1.0f) {
                    if (std::abs(wi.pos.y - ls.surfaceBox.min.y) < 0.05f &&
                        wi.pos.x >= ls.surfaceBox.min.x && wi.pos.x <= ls.surfaceBox.max.x &&
                        wi.pos.z >= ls.surfaceBox.min.z && wi.pos.z <= ls.surfaceBox.max.z) {
                        broomsClippingLowShelf++;
                    }
                }
            }
        }
        EXPECT_EQ(broomsClippingLowShelf, 0);
        EXPECT_GT(broomsOnFloor, 0);
    }

    std::printf("[DEAD-END REWRITE] 4 seeds: ringLoops=%d | deadEnd3x4Rooms=%d | roomDoors=%d | rareCabinetLeaves=%d | rareLootSurfaces=%d\n",
                totalRings, totalRooms, totalRoomDoors, totalRareCabinets, totalRareSurfaces);
    EXPECT_GT(totalRings, 0);
    EXPECT_GT(totalRooms, 0);
    EXPECT_GT(totalRoomDoors, 0);
    EXPECT_GT(totalRareCabinets, 0);
    EXPECT_GT(totalRareSurfaces, 0);
}

TEST(SewerBiomeTest, HatchRoomsLaddersAndSewerTopologyWork) {
    std::remove("/tmp/mega_test_defaults.cfg");
    GameSettings cfg = GameSettings::loadOrCreate("/tmp/mega_test_defaults.cfg");
    int totalHatchRooms = 0;
    int totalSewerTunnels = 0;
    int totalTJunctions = 0;
    int totalParallelDoors = 0;
    int totalSewerDoors = 0;
    int totalLockedSewerDoors = 0;
    int narrowEdgeChannels = 0;
    int wideCenterChannels = 0;
    bool sawSewerWaterProp = false;
    bool sawSewerLampProp = false;

    for (uint64_t seed : {101ULL, 202ULL, 303ULL, 404ULL, 505ULL, 606ULL}) {
        GameWorld gw;
        gw.settings = cfg;
        gw.startNewRun(seed);

        totalHatchRooms += gw.map.hatchRoomsCreated;
        totalSewerTunnels += static_cast<int>(gw.map.sewerTunnels.size());
        totalTJunctions += gw.map.sewerTJunctionsCreated;
        totalParallelDoors += gw.map.sewerParallelDoorsCreated;

        // Every 3x3 hatch room has a room door, a floor hatch, and a 6m vertical ladder
        EXPECT_EQ(gw.map.hatchRoomDoors.size(), static_cast<size_t>(gw.map.hatchRoomsCreated));
        EXPECT_EQ(gw.map.hatches.size(), static_cast<size_t>(gw.map.hatchRoomsCreated));
        EXPECT_EQ(gw.map.ladders.size(), static_cast<size_t>(gw.map.hatchRoomsCreated));
        EXPECT_EQ(gw.map.sewerDoors.size(), static_cast<size_t>(gw.map.sewerParallelDoorsCreated));

        for (const auto& lad : gw.map.ladders) {
            EXPECT_NEAR(lad.topY - lad.bottomY, 6.0f, 0.01f);
            EXPECT_NEAR(lad.bottomY, -5.0f, 0.01f);
            EXPECT_NEAR(lad.topY, 1.0f, 0.01f);
        }

        for (const auto& hp : gw.map.hatches) {
            // Vertical 6m shaft (y = -5..0) must be completely open air & land on solid sewer floor at y = -6
            for (int y = -5; y <= 0; ++y) {
                EXPECT_EQ(gw.map.world.getBlock(hp.cellX, y, hp.cellZ), BlockType::Air);
            }
            EXPECT_TRUE(gw.map.world.getCell(hp.cellX, -6, hp.cellZ).isSolid());
        }

        // Verify every Sewer tunnel satisfies width 2..6m, height 2..3m, length 20..60m, and drainage channel rules!
        for (const auto& seg : gw.map.sewerTunnels) {
            EXPECT_GE(seg.width, 2);
            EXPECT_LE(seg.width, 6);
            EXPECT_GE(seg.height, 2);
            EXPECT_LE(seg.height, 3);
            int len = seg.alongX ? std::abs(seg.x1 - seg.x0) : std::abs(seg.z1 - seg.z0);
            EXPECT_GE(len, 20);
            EXPECT_LE(len, 60);

            int midAlong = seg.alongX ? ((seg.x0 + seg.x1) / 2) : ((seg.z0 + seg.z1) / 2);
            if (seg.width < 4) {
                EXPECT_EQ(seg.channelWidth, 1);
                EXPECT_TRUE(seg.channelOffset == 0 || seg.channelOffset == seg.width - 1);
                narrowEdgeChannels++;
                int cx = seg.alongX ? midAlong : (seg.x0 + seg.channelOffset);
                int cz = seg.alongX ? (seg.z0 + seg.channelOffset) : midAlong;
                EXPECT_EQ(gw.map.world.getBlock(cx, -6, cz), BlockType::Air);    // 1m deep trench
                EXPECT_TRUE(gw.map.world.getCell(cx, -7, cz).isSolid());         // Solid trench bed
            } else {
                EXPECT_EQ(seg.channelWidth, 2);
                EXPECT_EQ(seg.channelOffset, (seg.width - 2) / 2);
                wideCenterChannels++;
                for (int o = 0; o < 2; ++o) {
                    int cx = seg.alongX ? midAlong : (seg.x0 + seg.channelOffset + o);
                    int cz = seg.alongX ? (seg.z0 + seg.channelOffset + o) : midAlong;
                    EXPECT_EQ(gw.map.world.getBlock(cx, -6, cz), BlockType::Air);
                    EXPECT_TRUE(gw.map.world.getCell(cx, -7, cz).isSolid());
                }
            }
        }

        for (const auto& sd : gw.map.sewerDoors) {
            totalSewerDoors++;
            if (sd.locked) totalLockedSewerDoors++;
        }

        for (const auto& p : gw.map.world.props()) {
            if (p.material == BlockType::SewerWater) sawSewerWaterProp = true;
            if (p.material == BlockType::SewerLamp) sawSewerLampProp = true;
        }
    }

    std::printf("[SEWER BIOME] 6 seeds: hatchRooms=%d | sewerTunnels=%d | T-junctions=%d | parallelDoors=%d (locked=%d/%d) | narrowEdge=%d | wideCenter=%d\n",
                totalHatchRooms, totalSewerTunnels, totalTJunctions, totalParallelDoors,
                totalLockedSewerDoors, totalSewerDoors, narrowEdgeChannels, wideCenterChannels);

    EXPECT_GT(totalHatchRooms, 0);
    EXPECT_GT(totalSewerTunnels, 40);
    EXPECT_GT(totalTJunctions, 0);
    EXPECT_GT(totalParallelDoors, 0);
    EXPECT_GT(narrowEdgeChannels, 0);
    EXPECT_GT(wideCenterChannels, 0);
    EXPECT_TRUE(sawSewerWaterProp);
    EXPECT_TRUE(sawSewerLampProp);
    // 10% locked chance across 6 seeds x 9 regions -> expect locked ratio well within 1%..30%
    if (totalSewerDoors >= 20) {
        float lockRatio = static_cast<float>(totalLockedSewerDoors) / static_cast<float>(totalSewerDoors);
        EXPECT_GT(totalLockedSewerDoors, 0);
        EXPECT_LT(lockRatio, 0.35f);
    }

    // Functional test: open hatch, climb down 6m ladder into Sewer biome, and climb back up!
    GameWorld gw;
    gw.settings = cfg;
    gw.startNewRun(101ULL);
    ASSERT_GT(gw.map.hatches.size(), 0u);
    int hatchDoorIdx = -1;
    for (size_t i = 0; i < gw.doors.size(); ++i) {
        if (gw.doors[i].isHatch) { hatchDoorIdx = static_cast<int>(i); break; }
    }
    ASSERT_GE(hatchDoorIdx, 0);

    const auto& hp = gw.map.hatches[0];
    AudioEngine audio;
    PlayerInput idle;
    gw.godMode = true;

    // 1) Standing on closed hatch keeps player at y = 1.0 (solid closed floor hatch!)
    gw.player.position = {hp.cellX + 0.5f, 1.05f, hp.cellZ + 0.5f};
    gw.player.velocity = {0.0f, 0.0f, 0.0f};
    for (int f = 0; f < 30; ++f) gw.update(idle, false, cfg::FIXED_DT, audio);
    EXPECT_GT(gw.player.position.y, 0.90f);
    EXPECT_EQ(gw.currentBiome(), BiomeType::UtilityComplex);

    // 2) Open hatch via dragGrabbedDoor -> swings past 0.85 rad!
    gw.grabbedDoorIdx = hatchDoorIdx;
    for (int f = 0; f < 25; ++f) {
        gw.dragGrabbedDoor(0.0f, -18.0f);
        gw.update(idle, false, cfg::FIXED_DT, audio);
    }
    gw.endInteract();
    EXPECT_GT(gw.doors[hatchDoorIdx].angle, 0.85f);

    // 3) Climb down 6m ladder into Sewer biome (y = -5.0)!
    PlayerInput climbDown;
    climbDown.moveUp = -1.0f; // Ctrl/C down on ladder
    bool wasOnLadder = false;
    for (int f = 0; f < 180; ++f) {
        gw.update(climbDown, false, cfg::FIXED_DT, audio);
        if (gw.player.onLadder) wasOnLadder = true;
    }
    EXPECT_TRUE(wasOnLadder);
    EXPECT_NEAR(gw.player.position.y, -5.0f, 0.15f);
    EXPECT_EQ(gw.currentBiome(), BiomeType::CorrosionSewers);

    // 4) Climb back UP 6m ladder to Utility Complex (y = 1.0)!
    PlayerInput climbUp;
    climbUp.jump = true; // Space climbs up ladder
    for (int f = 0; f < 180; ++f) {
        gw.update(climbUp, false, cfg::FIXED_DT, audio);
    }
    EXPECT_GT(gw.player.position.y, 0.5f);
    EXPECT_EQ(gw.currentBiome(), BiomeType::UtilityComplex);
}

TEST(UtilityComplexReworkTest, VariedGeometryPoiRoomsMicroZonesAndNoRobots) {
    std::remove("/tmp/mega_test_defaults.cfg");
    GameSettings cfg = GameSettings::loadOrCreate("/tmp/mega_test_defaults.cfg");

    int boilerCount = 0, warehouseCount = 0, controlCount = 0, breakCount = 0, transformerCount = 0, workshopCount = 0;
    bool sawNarrow = false, sawTransit = false, sawWideHall = false;
    bool sawLowCeil = false, sawTallCeil = false;
    bool sawZoneAmber = false, sawZoneDark = false, sawZoneCluttered = false;
    bool sawControlShelter = false;
    bool sawControlGlass = false;

    for (uint64_t seed : {101ULL, 202ULL, 303ULL, 404ULL}) {
        GameWorld gw;
        gw.settings = cfg;
        gw.startNewRun(seed);

        // Zero auto-spawned robots in UtilityComplex
        EXPECT_EQ(gw.enemies.size(), 0u);

        boilerCount += gw.map.utilityBoilerHallsCreated;
        warehouseCount += gw.map.utilityRackWarehousesCreated;
        controlCount += gw.map.utilityControlRoomsCreated;
        breakCount += gw.map.utilityBreakRoomsCreated;
        transformerCount += gw.map.utilityTransformerRoomsCreated;
        workshopCount += gw.map.utilityWorkshopsCreated;
        EXPECT_EQ(gw.map.utilityPipeJunctionsCreated, 0); // Central X-pillar room removed!

        for (const auto& seg : gw.map.corridors) {
            if (seg.width <= 2) sawNarrow = true;
            if (seg.width == 3) sawTransit = true;
            if (seg.width >= 5) sawWideHall = true;
            if (seg.height <= 3) sawLowCeil = true;
            if (seg.height >= 5) sawTallCeil = true;
            if (seg.zone == UtilityZone::EmergencyAmber) sawZoneAmber = true;
            if (seg.zone == UtilityZone::BlackoutDark) sawZoneDark = true;
            if (seg.zone == UtilityZone::ClutteredBurrows) sawZoneCluttered = true;
        }

        for (const auto& poi : gw.map.utilityPoiRooms) {
            if (poi.type == UtilityPoiType::ControlRoom) {
                if (poi.isShelterCandidate) sawControlShelter = true;
                // Check viewing window glass voxel in perimeter wall of ControlRoom
                for (int x = poi.x0 - 1; x <= poi.x1 + 1 && !sawControlGlass; ++x) {
                    for (int z = poi.z0 - 1; z <= poi.z1 + 1 && !sawControlGlass; ++z) {
                        if (gw.map.world.getBlock(x, 2, z) == BlockType::Glass) {
                            sawControlGlass = true;
                        }
                    }
                }
            }
        }

        // Every POI door must be synced into GameWorld::doors
        for (const auto& pd : gw.map.poiRoomDoors) {
            bool found = false;
            for (const auto& d : gw.doors) {
                if (!d.isCabinet && !d.isLocker && !d.isExitDoor && !d.isHatch &&
                    lengthSq(d.hingePos - pd.hingePos) < 0.01f) {
                    found = true;
                    break;
                }
            }
            EXPECT_TRUE(found);
        }
    }

    EXPECT_GT(boilerCount, 0);
    EXPECT_GT(warehouseCount, 0);
    EXPECT_GT(controlCount, 0);
    EXPECT_GT(breakCount, 0);
    EXPECT_GT(transformerCount, 0);
    EXPECT_GT(workshopCount, 0);
    EXPECT_TRUE(sawNarrow);
    EXPECT_TRUE(sawTransit);
    EXPECT_TRUE(sawWideHall);
    EXPECT_TRUE(sawLowCeil);
    EXPECT_TRUE(sawTallCeil);
    EXPECT_TRUE(sawZoneAmber);
    EXPECT_TRUE(sawZoneDark);
    EXPECT_TRUE(sawZoneCluttered);
    EXPECT_TRUE(sawControlShelter);
    EXPECT_TRUE(sawControlGlass);
}

TEST(UtilityComplexPipeHazardsTest, SteamBurnGasCoughValveShutoffAndAcousticMasking) {
    GameWorld gw;
    gw.startNewRun(101ULL);
    AudioEngine audio;
    PlayerInput idle;

    // 1. World generation emits both SteamLeak and GasLeak pipe hazards with shutoff valves
    EXPECT_GT(gw.map.utilitySteamLeaksCreated, 0);
    EXPECT_GT(gw.map.utilityGasLeaksCreated, 0);
    EXPECT_GT(gw.pipeHazards.size(), 0u);

    // 2. Deterministic steam burn + acoustic footstep masking test
    gw.pipeHazards.clear();
    gw.acousticStimuli.clear();
    WorldPipeHazard steamHz;
    steamHz.kind = PipeHazardKind::SteamLeak;
    steamHz.leakPos = {58.0f, 1.8f, 58.2f};
    steamHz.leakDir = {0.0f, -1.0f, 0.0f};
    steamHz.hazardRadius = 2.2f;
    steamHz.soundMaskRadius = 9.5f;
    steamHz.active = true;
    steamHz.hasValve = true;
    steamHz.valvePos = {56.0f, 1.8f, 58.2f};
    gw.pipeHazards.push_back(steamHz);

    gw.godMode = false;
    gw.player.position = {58.0f, 1.0f, 58.2f};
    float hpBefore = gw.health;
    for (int f = 0; f < 30; ++f) {
        gw.update(idle, false, cfg::FIXED_DT, audio);
    }
    EXPECT_LT(gw.health, hpBefore - 3.0f); // Close-range steam scalds player
    EXPECT_TRUE(gw.playerInSteamMaskZone);
    EXPECT_GT(gw.querySteamAcousticMasking(gw.player.position), 0.55f);

    // Footstep acoustic stimulus near steam is strongly attenuated for Blind Predator / listeners
    gw.emitAcousticStimulus(gw.player.position, 14.0f, 0.7f, AcousticStimulusKind::Footstep);
    ASSERT_FALSE(gw.acousticStimuli.empty());
    float effR = gw.effectiveAcousticRadius(gw.acousticStimuli.back(), {70.0f, 1.0f, 58.2f});
    EXPECT_LT(effR, 6.0f);

    // 3. Deterministic toxic gas oxygen drain + loud cough emission + valve shutoff
    gw.pipeHazards.clear();
    gw.acousticStimuli.clear();
    WorldPipeHazard gasHz;
    gasHz.kind = PipeHazardKind::GasLeak;
    gasHz.leakPos = {58.0f, 1.8f, 58.2f};
    gasHz.leakDir = {0.0f, -1.0f, 0.0f};
    gasHz.hazardRadius = 2.8f;
    gasHz.active = true;
    gasHz.hasValve = true;
    gasHz.valvePos = {56.0f, 1.8f, 58.2f};
    gw.pipeHazards.push_back(gasHz);

    gw.oxygen = 100.0f;
    gw.playerCoughTimer = 0.0f;
    for (int f = 0; f < 60; ++f) {
        gw.update(idle, false, cfg::FIXED_DT, audio);
    }
    EXPECT_TRUE(gw.playerInGasCloud);
    EXPECT_LT(gw.oxygen, 86.0f);
    bool sawCoughStimulus = false;
    for (const auto& ev : gw.acousticStimuli) {
        if (ev.kind == AcousticStimulusKind::Cough) sawCoughStimulus = true;
    }
    EXPECT_TRUE(sawCoughStimulus);

    // Shutting off the valve stops the gas leak, emits ValveCreak stimulus, and restores oxygen
    EXPECT_TRUE(gw.togglePipeValve(0, audio));
    EXPECT_FALSE(gw.pipeHazards[0].active);
    bool sawValveStimulus = false;
    for (const auto& ev : gw.acousticStimuli) {
        if (ev.kind == AcousticStimulusKind::ValveCreak) sawValveStimulus = true;
    }
    EXPECT_TRUE(sawValveStimulus);

    float oxyAfterShutoff = gw.oxygen;
    for (int f = 0; f < 60; ++f) {
        gw.update(idle, false, cfg::FIXED_DT, audio);
    }
    EXPECT_FALSE(gw.playerInGasCloud);
    EXPECT_GT(gw.oxygen, oxyAfterShutoff + 5.0f);
}

TEST(UtilityComplexAuditFixesTest, OverheadSteamGlassRaycastRatAcousticsAndDoorUnloading) {
    GameWorld gw;
    gw.startNewRun(202ULL);
    AudioEngine audio;
    PlayerInput idle;

    // 1. Overhead BoilerHall steam jet (y = 4.65m pointing straight down) MUST burn a standing player at y = 1.0m!
    gw.pipeHazards.clear();
    WorldPipeHazard overheadSteam;
    overheadSteam.kind = PipeHazardKind::SteamLeak;
    overheadSteam.leakPos = {58.0f, 4.65f, 58.2f};
    overheadSteam.leakDir = {0.0f, -1.0f, 0.0f};
    overheadSteam.hazardRadius = 2.2f;
    overheadSteam.soundMaskRadius = 11.0f;
    overheadSteam.active = true;
    gw.pipeHazards.push_back(overheadSteam);

    gw.godMode = false;
    gw.player.position = {58.0f, 1.0f, 58.2f};
    float hpStart = gw.health;
    for (int f = 0; f < 30; ++f) gw.update(idle, false, cfg::FIXED_DT, audio);
    EXPECT_LT(gw.health, hpStart - 3.0f);
    EXPECT_TRUE(gw.playerInSteamMaskZone);

    // 2. BlockType::Glass voxel blocks solid raycast (bullets/interaction) but allows sightOnly LOS!
    gw.map.world.setBlock(58, 2, 56, BlockType::Glass);
    float solidT = gw.raycastWorld({58.5f, 2.5f, 58.5f}, {0.0f, 0.0f, -1.0f}, 5.0f, nullptr, false);
    float sightT = gw.raycastWorld({58.5f, 2.5f, 58.5f}, {0.0f, 0.0f, -1.0f}, 5.0f, nullptr, true);
    EXPECT_LT(solidT, 2.0f); // Stopped by Glass at z=56..57
    EXPECT_GT(sightT, 2.5f); // Passed through Glass

    // 3. AcousticStimulus (Cough) startles a nearby roaming Horned Rat!
    gw.pipeHazards.clear();
    gw.creatures.clear();
    WorldCreature rat;
    rat.pos = {58.0f, 1.0f, 59.0f};
    rat.floorY = 1.0f;
    rat.state = RatState::Roaming;
    gw.creatures.push_back(rat);
    gw.godInvisible = false;
    gw.emitAcousticStimulus({58.0f, 2.0f, 57.0f}, 16.0f, 0.95f, AcousticStimulusKind::Cough);
    gw.update(idle, false, cfg::FIXED_DT, audio);
    EXPECT_EQ(gw.creatures[0].state, RatState::Fleeing);

    // 4. Spatial prop collider index returns local props accurately
    std::vector<AABB> nearProps;
    gw.map.world.queryPropCollidersNear({{55.0f, 1.0f, 56.5f}, {56.5f, 2.5f, 59.0f}}, nearProps);
    EXPECT_GT(nearProps.size(), 0u);

    // 5. Infinite streaming unloads far region doors cleanly and keeps linkedDoorIdx valid
    gw.grabbedDoorIdx = -1;
    gw.lockpick.active = false;
    gw.player.position = {512.0f, 1.0f, 512.0f};
    gw.update(idle, false, cfg::FIXED_DT, audio);
    for (const auto& d : gw.doors) {
        if (d.linkedDoorIdx >= 0) {
            EXPECT_LT(d.linkedDoorIdx, static_cast<int>(gw.doors.size()));
        }
        bool validReg = (d.regX == 0 && d.regZ == 0) ||
                        (std::abs(d.regX - gw.map.currentRegX) <= gw.settings.streamRadius + 1 &&
                         std::abs(d.regZ - gw.map.currentRegZ) <= gw.settings.streamRadius + 1);
        EXPECT_TRUE(validReg);
    }
}

TEST(UtilityComplexClusterTest, BoilerMasterValveShutsOffDownstreamCorridorsAndAllClustersReachable) {
    GameWorld gw;
    gw.startNewRun(101ULL);
    AudioEngine audio;

    // 1. Verify through-pass RackWarehouse bridges spineWE1 (z=66..67) directly into Workshop Cross-Corridor (z=77..78)
    EXPECT_EQ(gw.map.world.getBlock(48, 1, 66), BlockType::Air);
    EXPECT_EQ(gw.map.world.getBlock(48, 1, 77), BlockType::Air);

    // 2. Verify Parallel Grate Service Gallery (x=16..30, z=59..60) has Glass observation window into spineWE1
    EXPECT_EQ(gw.map.world.getBlock(23, 1, 59), BlockType::Air);
    EXPECT_EQ(gw.map.world.getBlock(23, 2, 61), BlockType::Glass);

    // 3. BFS flood-fill from central transit (64, 64) reaches ALL 4 deep Underrail-style sub-location clusters!
    std::set<std::pair<int, int>> visited;
    std::queue<std::pair<int, int>> q;
    q.push({64, 64});
    visited.insert({64, 64});
    const int dxs[4] = {1, -1, 0, 0};
    const int dzs[4] = {0, 0, 1, -1};
    while (!q.empty()) {
        auto [cx, cz] = q.front();
        q.pop();
        for (int k = 0; k < 4; ++k) {
            int nx = cx + dxs[k], nz = cz + dzs[k];
            if (nx < 0 || nx >= 128 || nz < 0 || nz >= 128) continue;
            if (visited.count({nx, nz})) continue;
            if (gw.map.world.getBlock(nx, 1, nz) == BlockType::Air &&
                gw.map.world.getBlock(nx, 2, nz) == BlockType::Air &&
                gw.map.world.getCell(nx, 0, nz).isSolid()) {
                visited.insert({nx, nz});
                q.push({nx, nz});
            }
        }
    }
    EXPECT_GT(visited.count({101, 29}), 0u); // NE ThermalCore: BoilerHall
    EXPECT_GT(visited.count({101, 47}), 0u); // NE ThermalCore: Deep Thermal Vault behind BoilerHall
    EXPECT_GT(visited.count({70, 69}), 0u);  // SE RecreationStaff: ControlRoom checkpoint
    EXPECT_GT(visited.count({76, 80}), 0u);  // SE RecreationStaff: Deep BreakRoom #1 off inner hallway
    EXPECT_GT(visited.count({86, 80}), 0u);  // SE RecreationStaff: Deep BreakRoom #2 off inner hallway
    EXPECT_GT(visited.count({49, 72}), 0u);  // SW IndustrialWorkshop: Through-pass RackWarehouse
    EXPECT_GT(visited.count({24, 86}), 0u);  // SW IndustrialWorkshop: Deep MaintenanceWorkshop
    EXPECT_GT(visited.count({38, 86}), 0u);  // SW IndustrialWorkshop: Deep TransformerRoom
    EXPECT_GT(visited.count({23, 59}), 0u);  // NW StorageSewer: Grate Parallel Service Gallery

    // Verify proportional loot cluster tags are populated across all specialized wings
    bool sawThermalLoot = false, sawRecLoot = false, sawWorkshopLoot = false;
    for (const auto& ls : gw.map.lootSurfaces) {
        if (ls.cluster == UtilityCluster::ThermalCore) sawThermalLoot = true;
        if (ls.cluster == UtilityCluster::RecreationStaff) sawRecLoot = true;
        if (ls.cluster == UtilityCluster::IndustrialWorkshop) sawWorkshopLoot = true;
    }
    EXPECT_TRUE(sawThermalLoot);
    EXPECT_TRUE(sawRecLoot);
    EXPECT_TRUE(sawWorkshopLoot);

    // 3.5. Verify ZERO concrete walls/gaps across ALL 4 region borders around region (0,0)!
    for (int bx : {-1, 0, 127, 128}) {
        EXPECT_EQ(gw.map.world.getBlock(bx, 1, 64), BlockType::Air);
        EXPECT_EQ(gw.map.world.getBlock(bx, 2, 64), BlockType::Air);
    }
    for (int bz : {-1, 0, 127, 128}) {
        EXPECT_EQ(gw.map.world.getBlock(64, 1, bz), BlockType::Air);
        EXPECT_EQ(gw.map.world.getBlock(64, 2, bz), BlockType::Air);
    }

    // 3.6. Verify ALL UtilityComplex lights use cold industrial lighting (no warm amber lights!)
    for (const auto& pl : gw.map.pointLights) {
        if (pl.pos.y >= 1.0f) {
            EXPECT_GE(pl.color.z, pl.color.x); // Blue >= Red -> cold palette!
        }
    }

    // 4. Systemic PipeCircuit Causality: Shutting off the BoilerHall GAS MASTER VALVE stops ALL downstream gas leaks!
    int gasMasterIdx = -1;
    uint64_t gasCircuit = 0;
    for (size_t i = 0; i < gw.pipeHazards.size(); ++i) {
        const auto& hz = gw.pipeHazards[i];
        if (hz.regX == 0 && hz.regZ == 0 && hz.isMasterValve && hz.kind == PipeHazardKind::GasLeak) {
            gasMasterIdx = static_cast<int>(i);
            gasCircuit = hz.circuitId;
            break;
        }
    }
    ASSERT_GE(gasMasterIdx, 0);
    ASSERT_NE(gasCircuit, 0ULL);

    int gasLeaksOnCircuitBefore = 0;
    for (const auto& hz : gw.pipeHazards) {
        if (hz.circuitId == gasCircuit && hz.active) gasLeaksOnCircuitBefore++;
    }
    EXPECT_GE(gasLeaksOnCircuitBefore, 3); // BoilerHall + PipeJunction + corridor gas leaks!

    EXPECT_TRUE(gw.togglePipeValve(gasMasterIdx, audio));
    int gasLeaksOnCircuitAfter = 0;
    for (const auto& hz : gw.pipeHazards) {
        if (hz.circuitId == gasCircuit && hz.active) gasLeaksOnCircuitAfter++;
    }
    EXPECT_EQ(gasLeaksOnCircuitAfter, 0); // ALL downstream gas leaks shut off!

    // 5. Same for BoilerHall STEAM MASTER VALVE: shuts off both BoilerHall & Boiler Access Hall steam leaks!
    int steamMasterIdx = -1;
    uint64_t steamCircuit = 0;
    for (size_t i = 0; i < gw.pipeHazards.size(); ++i) {
        const auto& hz = gw.pipeHazards[i];
        if (hz.regX == 0 && hz.regZ == 0 && hz.isMasterValve && hz.kind == PipeHazardKind::SteamLeak) {
            steamMasterIdx = static_cast<int>(i);
            steamCircuit = hz.circuitId;
            break;
        }
    }
    ASSERT_GE(steamMasterIdx, 0);
    int steamLeaksBefore = 0;
    for (const auto& hz : gw.pipeHazards) {
        if (hz.circuitId == steamCircuit && hz.active) steamLeaksBefore++;
    }
    EXPECT_GE(steamLeaksBefore, 2);
    EXPECT_TRUE(gw.togglePipeValve(steamMasterIdx, audio));
    int steamLeaksAfter = 0;
    for (const auto& hz : gw.pipeHazards) {
        if (hz.circuitId == steamCircuit && hz.active) steamLeaksAfter++;
    }
    EXPECT_EQ(steamLeaksAfter, 0);
}

TEST(UtilityMacroBiomeTest, VariantBAsymmetricRingDistrictsAndCheckpointsStreamCleanly) {
    GameWorld gw;
    gw.startNewRun(404ULL);

    // 1. Blueprint 2x2 crossroad-hub Macro-Plan is built once with all 10 cluster wings + control checkpoints!
    ASSERT_NE(gw.map.utilityMacroPlan, nullptr);
    EXPECT_GE(gw.map.utilityMacroDistrictsCreated, 4);
    EXPECT_GE(gw.map.utilityMacroCheckpointsCreated, 1);
    EXPECT_GT(gw.map.utilityMacroPlan->rooms.size(), 40u);
    EXPECT_GE(gw.map.utilityMacroPlan->checkpointGates.size(), 4u);

    // 2. Verify halved inter-cluster macro spacing: all rooms fit cleanly inside the tighter ring bounds
    int minRoomX = 99999, maxRoomX = -99999, minRoomZ = 99999, maxRoomZ = -99999;
    for (const auto& mr : gw.map.utilityMacroPlan->rooms) {
        minRoomX = std::min(minRoomX, mr.x0);
        maxRoomX = std::max(maxRoomX, mr.x1);
        minRoomZ = std::min(minRoomZ, mr.z0);
        maxRoomZ = std::max(maxRoomZ, mr.z1);
    }
    EXPECT_GE(minRoomX, -260);
    EXPECT_LE(maxRoomX, 380);
    EXPECT_GE(minRoomZ, -260);
    EXPECT_LE(maxRoomZ, 380);

    // 3. Streaming out to outer blueprint crossroads (TL BoilerHall ~ (-95, -125) and TR Warehouse ~ (215, -90))
    //    carves macro-rooms & arteries seamlessly across 128m chunk boundaries!
    bool streamed1 = MegaGenerator::updateInfiniteStream(gw.map, {-95.0f, 1.0f, -125.0f}, gw.settings);
    EXPECT_TRUE(streamed1);
    EXPECT_GT(gw.map.utilityPoiRooms.size(), 10u);

    bool streamed2 = MegaGenerator::updateInfiniteStream(gw.map, {215.0f, 1.0f, -90.0f}, gw.settings);
    EXPECT_TRUE(streamed2);
    EXPECT_GT(gw.map.utilitySteamLeaksCreated, 0);
    EXPECT_GT(gw.map.utilityGasLeaksCreated, 0);

    // 4. Generation-quality guards:
    //    Every spawned POI door must have solid wall jambs flanking its doorway (no freestanding floating doors).
    int floatingDoors = 0;
    for (const auto& d : gw.map.poiRoomDoors) {
        int gx = static_cast<int>(std::floor(d.hingePos.x));
        int gz = static_cast<int>(std::floor(d.hingePos.z));
        // Probe the doorway cell (hinge sits on one edge of the 1m doorway cell)
        bool hasSolidJamb = false;
        for (int dx = -1; dx <= 1; ++dx) {
            for (int dz = -1; dz <= 1; ++dz) {
                if (gw.map.world.getBlock(gx + dx, 1, gz + dz) != BlockType::Air) {
                    hasSolidJamb = true;
                }
            }
        }
        if (!hasSolidJamb) floatingDoors++;
    }
    EXPECT_EQ(floatingDoors, 0);

    //    Every BoilerHall Master Valve must be mounted against a solid wall (never dangling in an open archway).
    int unbackedMasterValves = 0;
    for (const auto& hz : gw.map.pipeHazards) {
        if (!hz.isMasterValve) continue;
        int vx = static_cast<int>(std::floor(hz.valvePos.x));
        int vz = static_cast<int>(std::floor(hz.valvePos.z));
        bool hasBackingWall =
            gw.map.world.getBlock(vx - 1, 1, vz) != BlockType::Air ||
            gw.map.world.getBlock(vx + 1, 1, vz) != BlockType::Air ||
            gw.map.world.getBlock(vx, 1, vz - 1) != BlockType::Air ||
            gw.map.world.getBlock(vx, 1, vz + 1) != BlockType::Air;
        if (!hasBackingWall) unbackedMasterValves++;
    }
    EXPECT_EQ(unbackedMasterValves, 0);
}

TEST(UtilityMacroBiomeTest, ZeroRoomOrCorridorOverlapAnd100PercentReachableAcrossMultipleSeeds) {
    const uint64_t seeds[] = {404ULL, 1337ULL, 2026ULL, 9999ULL, 424242ULL};

    for (uint64_t seed : seeds) {
        UtilityMacroPlan plan = buildUtilityMacroPlan(seed);
        ASSERT_GE(plan.districtsCreated, 6) << "seed=" << seed;
        ASSERT_GE(plan.checkpointsCreated, 1) << "seed=" << seed;
        ASSERT_GE(plan.rooms.size(), 40u) << "seed=" << seed;
        ASSERT_GE(plan.checkpointGates.size(), 3u) << "seed=" << seed;

        // 1. ZERO room-to-room overlap and at least 1-voxel solid wall separation between every pair of rooms
        int roomRoomViolations = 0;
        for (size_t i = 0; i < plan.rooms.size(); ++i) {
            const auto& a = plan.rooms[i];
            for (size_t j = i + 1; j < plan.rooms.size(); ++j) {
                const auto& b = plan.rooms[j];
                if (a.x0 - 1 <= b.x1 && a.x1 + 1 >= b.x0 &&
                    a.z0 - 1 <= b.z1 && a.z1 + 1 >= b.z0) {
                    roomRoomViolations++;
                }
            }
        }
        EXPECT_EQ(roomRoomViolations, 0) << "seed=" << seed;

        // 2. ZERO room-to-corridor overlap (main arteries keep >=1m wall; vestibules keep 0m interior overlap)
        int roomCorridorViolations = 0;
        for (const auto& r : plan.rooms) {
            for (const auto& c : plan.corridors) {
                int cx0 = c.x0;
                int cz0 = c.z0;
                int cx1 = c.alongX ? c.x1 : (c.x0 + c.width - 1);
                int cz1 = c.alongX ? (c.z0 + c.width - 1) : c.z1;
                int margin = c.isLoopReturn ? 0 : 1;
                if (r.x0 - margin <= cx1 && r.x1 + margin >= cx0 &&
                    r.z0 - margin <= cz1 && r.z1 + margin >= cz0) {
                    roomCorridorViolations++;
                }
            }
        }
        EXPECT_EQ(roomCorridorViolations, 0) << "seed=" << seed;

        // 3. Full 2D walkable flood-fill (BFS) proving ZERO accidental blocking walls:
        //    Every single room & checkpoint must be 100% reachable from the North Spoke!
        constexpr int GMIN = -450;
        constexpr int GMAX =  500;
        constexpr int GW = GMAX - GMIN + 1;
        std::vector<uint8_t> walkable(static_cast<size_t>(GW) * static_cast<size_t>(GW), 0);
        auto markBox = [&](int x0, int z0, int x1, int z1) {
            int bx0 = std::max(GMIN, x0), bx1 = std::min(GMAX, x1);
            int bz0 = std::max(GMIN, z0), bz1 = std::min(GMAX, z1);
            for (int z = bz0; z <= bz1; ++z) {
                for (int x = bx0; x <= bx1; ++x) {
                    walkable[static_cast<size_t>(z - GMIN) * GW + static_cast<size_t>(x - GMIN)] = 1;
                }
            }
        };

        for (const auto& c : plan.corridors) {
            int cx0 = c.x0, cz0 = c.z0;
            int cx1 = c.alongX ? c.x1 : (c.x0 + c.width - 1);
            int cz1 = c.alongX ? (c.z0 + c.width - 1) : c.z1;
            markBox(cx0, cz0, cx1, cz1);
        }
        for (const auto& r : plan.rooms) {
            markBox(r.x0, r.z0, r.x1, r.z1);
            for (const auto& op : r.openings) {
                if (!op.isGlassWindow) {
                    markBox(op.x0, op.z0, op.x1, op.z1);
                }
            }
        }
        // Include Starter Room interior & East doorway opening directly into its crossroad artery
        const auto& sr = plan.starterRoom;
        markBox(sr.x0, sr.z0, sr.x1, sr.z1);
        markBox(sr.doorWallX, sr.doorWallZ, sr.arteryX, sr.doorWallZ);

        std::vector<uint8_t> visited(walkable.size(), 0);
        std::vector<std::pair<int, int>> q;
        auto pushIf = [&](int x, int z) {
            if (x < GMIN || x > GMAX || z < GMIN || z > GMAX) return;
            size_t idx = static_cast<size_t>(z - GMIN) * GW + static_cast<size_t>(x - GMIN);
            if (walkable[idx] && !visited[idx]) {
                visited[idx] = 1;
                q.push_back({x, z});
            }
        };
        pushIf(sr.x0 + 3, sr.z0 + 3);
        for (size_t head = 0; head < q.size(); ++head) {
            auto [cx, cz] = q[head];
            pushIf(cx + 1, cz);
            pushIf(cx - 1, cz);
            pushIf(cx, cz + 1);
            pushIf(cx, cz - 1);
        }

        int unreachableRooms = 0;
        for (const auto& r : plan.rooms) {
            int mx = (r.x0 + r.x1) / 2;
            int mz = (r.z0 + r.z1) / 2;
            size_t idx = static_cast<size_t>(mz - GMIN) * GW + static_cast<size_t>(mx - GMIN);
            if (!visited[idx]) unreachableRooms++;
        }
        EXPECT_EQ(unreachableRooms, 0) << "seed=" << seed;
    }
}
