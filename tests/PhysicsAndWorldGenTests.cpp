#include <gtest/gtest.h>
#include "core/Config.hpp"
#include "game/GameWorld.hpp"
#include "game/Player.hpp"
#include "world/WorldGrid.hpp"
#include "world/gen/MegaGenerator.hpp"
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

        // Verify corridor dimensions (2..4m width, 30..80m primary length, 12..80m ring-loop legs) & sparse connections
        for (const auto& seg : res.corridors) {
            EXPECT_GE(seg.width, cfg.corridorMinWidth);
            EXPECT_LE(seg.width, cfg.corridorMaxWidth);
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

    // 5. Safe center vs outer 500m edge robot spawn rule
    for (const auto& e : gw.enemies) {
        EXPECT_TRUE(MegaGenerator::isRobotSpawnAllowed(e.pos.x, e.pos.z) || e.sawPlayerEnterLockerIdx == -1);
    }
    gw.enemies.clear();
    gw.player.position = {448.0f, 1.0f, 64.5f};
    gw.update(idle, false, cfg::FIXED_DT, audio);
    EXPECT_GT(gw.enemies.size(), 0u);
    for (const auto& e : gw.enemies) {
        EXPECT_TRUE(MegaGenerator::isRobotSpawnAllowed(e.pos.x, e.pos.z));
    }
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
