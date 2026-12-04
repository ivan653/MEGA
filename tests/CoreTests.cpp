#include <gtest/gtest.h>
#include "world/WorldGrid.hpp"
#include "world/gen/MegaGenerator.hpp"
#include "game/Player.hpp"
#include "game/GameWorld.hpp"
#include "game/LockpickMinigame.hpp"
#include "core/ObjLoader.hpp"
#include "core/MeshValidator.hpp"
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
    GameSettings cfg = GameSettings::loadOrCreate("mega.cfg");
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

TEST(LockpickTest, SlowPushOverforceBreakAndGentleTapPhysics) {
    AudioEngine audio;
    LockpickMinigame lp;
    lp.open(0, 777ULL, 0.0f);

    // 1. Slow push up to max pick height (0.20) then drop -> NEVER reaches target (0.44..0.82), falls back to 0
    lp.pins[0].target = 0.55f;
    lp.pickX = 0.5f;
    lp.pickY = -0.05f;
    for (int i = 0; i < 30; ++i) {
        lp.handleMouseMove(0.0f, -2.0f); // Very slow push
        lp.update(cfg::FIXED_DT, audio);
    }
    lp.pickY = -0.05f;
    for (int i = 0; i < 60; ++i) lp.update(cfg::FIXED_DT, audio);
    EXPECT_FALSE(lp.pins[0].pinned);
    EXPECT_LT(lp.pins[0].pos, 0.1f);

    // 2. Detailed physical flick sweep (dy = -4 .. -44 px) to verify pure physics usability & accessibility
    std::printf("=== LOCKPICK PURE PHYSICS SWEEP (target=0.60) ===\n");
    int pinnedCount = 0;
    int brokeCount = 0;
    int shortCount = 0;
    for (int dy = 4; dy <= 44; dy += 2) {
        lp.open(0, 777ULL, 0.0f);
        lp.pins[0].target = 0.60f;
        lp.pickX = 0.5f;
        lp.pickY = 0.0f;
        // Simulate 5 high-polling USB mouse packets in a single 60Hz frame
        for (int pkt = 0; pkt < 5; ++pkt) {
            lp.handleMouseMove(0.0f, -static_cast<float>(dy) / 5.0f);
        }
        float maxH = 0.0f;
        bool broke = false;
        for (int f = 0; f < 80; ++f) {
            lp.update(cfg::FIXED_DT, audio);
            lp.pickY = -0.05f; // Natural release after flick
            maxH = std::max(maxH, lp.pins[0].pos);
            if (lp.pins[0].brokenTimer > 0.0f) broke = true;
        }
        const char* status = lp.pins[0].pinned ? "PINNED!" : (broke ? "CEILING_BREAK" : "FELL_SHORT");
        if (lp.pins[0].pinned) pinnedCount++;
        else if (broke) brokeCount++;
        else shortCount++;
        std::printf("dy=-%2dpx/frame (%4.0f px/s) | maxH=%.2f | %s\n", dy, dy * 60.0f, maxH, status);
    }
    // Verify all 3 physical regimes emerge naturally AND there is a comfortable human window to pin!
    EXPECT_GT(shortCount, 0);
    EXPECT_GE(pinnedCount, 3); // At least 6px+ wide sweet spot for human mouse flicks!
    EXPECT_GT(brokeCount, 0);

    // 3. Verify EVERY target height in [0.44 .. 0.82] is reliably reachable & pinnable!
    for (float tgt : {0.44f, 0.55f, 0.68f, 0.82f}) {
        bool reachable = false;
        for (int dy = 4; dy <= 35; ++dy) {
            lp.open(0, 777ULL, 0.0f);
            lp.pins[0].target = tgt;
            lp.pickX = 0.5f;
            lp.pickY = 0.0f;
            lp.handleMouseMove(0.0f, static_cast<float>(-dy));
            for (int f = 0; f < 80; ++f) {
                lp.update(cfg::FIXED_DT, audio);
                lp.pickY = -0.05f;
            }
            if (lp.pins[0].pinned) {
                reachable = true;
                break;
            }
        }
        EXPECT_TRUE(reachable) << "Target height " << tgt << " was not reachable!";
    }

    // 4. Pick wall collision: cannot lift between chambers, cannot exceed 20% height, and cannot exit chamber walls
    lp.open(0, 777ULL);
    lp.pickX = 1.0f;
    lp.pickY = -0.05f;
    lp.handleMouseMove(0.0f, -100.0f);
    EXPECT_LE(lp.pickY, 0.025f);

    lp.pickX = 0.5f;
    lp.pickY = 0.15f;
    lp.handleMouseMove(200.0f, -200.0f);
    EXPECT_LE(lp.pickX, 0.70f);
    EXPECT_LE(lp.pickY, 0.205f);
}

TEST(RobotSimTest, ObservePatrolAndChaseFootKinematics) {
    GameWorld gw;
    gw.startNewRun(12345ULL);

    // Manually spawn a robot in the central corridor to observe its Patrol & Chase kinematics
    Enemy testBot;
    testBot.pos = {64.5f, 1.0f, 70.0f};
    testBot.dirX = 0; testBot.dirZ = 1;
    testBot.pendingDirX = 0; testBot.pendingDirZ = 1;
    testBot.yaw = 0.0f;
    testBot.aiState = EnemyAIState::Patrol;
    testBot.alerted = false;
    testBot.regX = 0; testBot.regZ = 0;
    gw.enemies.clear();
    gw.enemies.push_back(testBot);

    // Move player around a corner behind a wall (same region so it isn't unloaded)
    gw.player.position = {40.0f, 1.0f, 64.5f};
    AudioEngine audio;
    PlayerInput idle;

    std::printf("=== PATROL OBSERVATION (0.0s .. 6.0s, constant speed, 1 step / 1.5s) ===\n");
    int firstStepLeg = -1;
    std::vector<float> stepPlantTimes;
    bool prevStep[2] = {false, false};
    for (int f = 0; f < 360; ++f) {
        gw.update(idle, false, cfg::FIXED_DT, audio);
        const Enemy& rob = gw.enemies[0];
        float t = f * cfg::FIXED_DT;
        for (int leg = 0; leg < 2; ++leg) {
            if (!prevStep[leg] && rob.feet[leg].stepping) {
                if (firstStepLeg == -1) firstStepLeg = leg;
                std::printf("[t=%.2fs] %s FOOT LIFTED  (bodyZ=%.2f, v=%.2f)\n",
                            t, leg == 1 ? "RIGHT" : "LEFT", rob.pos.z, std::hypot(rob.vel.x, rob.vel.z));
            }
            if (prevStep[leg] && !rob.feet[leg].stepping) {
                stepPlantTimes.push_back(t);
                std::printf("[t=%.2fs] %s FOOT PLANTED (bodyZ=%.2f, footZ=%.2f, strideFromBody=%.2fm)\n",
                            t, leg == 1 ? "RIGHT" : "LEFT", rob.pos.z, rob.feet[leg].worldPos.z,
                            rob.feet[leg].worldPos.z - rob.pos.z);
            }
            prevStep[leg] = rob.feet[leg].stepping;
        }
        if (f > 5) {
            EXPECT_NEAR(std::hypot(rob.vel.x, rob.vel.z), 0.44f, 0.05f);
        }
    }
    EXPECT_EQ(firstStepLeg, 1); // Right foot (idx=1) MUST step first!
    ASSERT_GE(stepPlantTimes.size(), 3u);
    for (size_t i = 1; i < stepPlantTimes.size(); ++i) {
        float dtStep = stepPlantTimes[i] - stepPlantTimes[i - 1];
        std::printf("Step interval #%zu: %.2fs\n", i, dtStep);
        EXPECT_NEAR(dtStep, 1.50f, 0.25f);
    }

    // Now place player 10m ahead in +Z to trigger Chase!
    gw.player.position = {gw.enemies[0].pos.x, 1.0f, gw.enemies[0].pos.z + 10.0f};
    std::printf("\n=== CHASE OBSERVATION (0.0s .. 1.5s) ===\n");
    for (int f = 0; f < 90; ++f) {
        gw.update(idle, false, cfg::FIXED_DT, audio);
        const Enemy& rob = gw.enemies[0];
        if (f % 4 == 0) {
            float dL = std::hypot(rob.feet[0].worldPos.x - rob.pos.x, rob.feet[0].worldPos.z - rob.pos.z);
            float dR = std::hypot(rob.feet[1].worldPos.x - rob.pos.x, rob.feet[1].worldPos.z - rob.pos.z);
            std::printf("t=%.2fs | alert=%d | bodyZ=%.2f | v=%.2f | L_step=%d y=%.2f d=%.2f | R_step=%d y=%.2f d=%.2f\n",
                        f * cfg::FIXED_DT, rob.alerted ? 1 : 0, rob.pos.z, std::hypot(rob.vel.x, rob.vel.z),
                        rob.feet[0].stepping ? 1 : 0, rob.feet[0].worldPos.y, dL,
                        rob.feet[1].stepping ? 1 : 0, rob.feet[1].worldPos.y, dR);
        }
        EXPECT_LE(std::hypot(rob.feet[0].worldPos.x - rob.pos.x, rob.feet[0].worldPos.z - rob.pos.z), 0.80f);
        EXPECT_LE(std::hypot(rob.feet[1].worldPos.x - rob.pos.x, rob.feet[1].worldPos.z - rob.pos.z), 0.80f);
    }
}

TEST(RobotSimTest, ObserveMapNavigationPatrolAndChase) {
    GameWorld gw;
    gw.startNewRun(12345ULL);

    AudioEngine audio;
    PlayerInput idle;

    // Place 2 test robots in region (0, 0) corridors for patrol & chase navigation verification
    gw.enemies.clear();
    Enemy r0;
    r0.pos = {97.5f, 1.0f, 64.5f}; r0.dirX = 1; r0.dirZ = 0; r0.pendingDirX = 1; r0.pendingDirZ = 0;
    r0.yaw = PI * 0.5f; r0.regX = 0; r0.regZ = 0;
    Enemy r1;
    r1.pos = {64.5f, 1.0f, 114.5f}; r1.dirX = 0; r1.dirZ = 1; r1.pendingDirX = 0; r1.pendingDirZ = 1;
    r1.yaw = 0.0f; r1.regX = 0; r1.regZ = 0;
    gw.enemies.push_back(r0);
    gw.enemies.push_back(r1);

    // --- PART 1: 45-second Patrol navigation test ---
    gw.player.position = {10.0f, 1.0f, 10.0f};
    std::printf("=== MAP NAVIGATION: PATROL (45s) ===\n");
    std::vector<int> reg0Idx = {0, 1};

    std::vector<Vec3> prevCheckpoint(reg0Idx.size());
    std::vector<int> turnCount(reg0Idx.size(), 0);
    std::vector<int> prevDirX(reg0Idx.size()), prevDirZ(reg0Idx.size());
    for (size_t k = 0; k < reg0Idx.size(); ++k) {
        const auto& r = gw.enemies[reg0Idx[k]];
        prevCheckpoint[k] = r.pos;
        prevDirX[k] = r.dirX;
        prevDirZ[k] = r.dirZ;
        std::printf("Robot#%zu start=(%.2f, %.2f) dir=(%d,%d)\n", k, r.pos.x, r.pos.z, r.dirX, r.dirZ);
    }

    int stuckWarnings = 0;
    for (int f = 1; f <= 2700; ++f) { // 45s
        gw.update(idle, false, cfg::FIXED_DT, audio);
        for (size_t k = 0; k < reg0Idx.size(); ++k) {
            const auto& r = gw.enemies[reg0Idx[k]];
            if (r.dirX != prevDirX[k] || r.dirZ != prevDirZ[k]) {
                turnCount[k]++;
                std::printf("[t=%.1fs] Robot#%zu TURNED to (%d,%d) at (%.2f, %.2f)\n",
                            f * cfg::FIXED_DT, k, r.dirX, r.dirZ, r.pos.x, r.pos.z);
                prevDirX[k] = r.dirX;
                prevDirZ[k] = r.dirZ;
            }
            if (f % 300 == 0) { // Every 5s check progress
                float moved5s = std::hypot(r.pos.x - prevCheckpoint[k].x, r.pos.z - prevCheckpoint[k].z);
                if (moved5s < 0.5f) {
                    stuckWarnings++;
                    std::printf("[WARN t=%.1fs] Robot#%zu moved only %.2fm in 5s at (%.2f, %.2f) dir=(%d,%d) pause=%.2f\n",
                                f * cfg::FIXED_DT, k, moved5s, r.pos.x, r.pos.z, r.dirX, r.dirZ, r.turnPauseTimer);
                }
                prevCheckpoint[k] = r.pos;
            }
        }
    }
    for (size_t k = 0; k < reg0Idx.size(); ++k) {
        const auto& r = gw.enemies[reg0Idx[k]];
        std::printf("Robot#%zu end=(%.2f, %.2f) turns=%d\n", k, r.pos.x, r.pos.z, turnCount[k]);
    }
    std::printf("Patrol stuck warnings: %d\n\n", stuckWarnings);

    // --- PART 2: Chase around 90-degree corner, lose LOS, investigate, return to aggro ---
    std::printf("=== MAP NAVIGATION: CHASE -> CORNER -> LOSE LOS -> RETURN ===\n");
    Enemy& chaser = gw.enemies[reg0Idx[0]];
    chaser.pos = {64.5f, 1.0f, 54.0f};
    chaser.dirX = 0; chaser.dirZ = 1;
    chaser.yaw = 0.0f;
    chaser.aiState = EnemyAIState::Patrol;
    chaser.alerted = false;
    chaser.turnPauseTimer = 0.0f;
    chaser.feet[0].initialized = false;
    chaser.feet[1].initialized = false;

    // Place player at central junction (64.5, 64.5) in front of robot -> triggers Chase
    gw.player.position = {64.5f, 1.0f, 64.5f};

    const char* stateNames[] = {"Patrol", "Chase", "InvestigateLastSeen", "ReturnToAggro"};
    EnemyAIState lastSt = chaser.aiState;
    for (int f = 0; f < 1800; ++f) { // 30s
        float t = f * cfg::FIXED_DT;
        // At t=1.2s, player runs around the 90-degree corner east to (82.0, 64.5) and hides behind a wall!
        if (f == 72) {
            gw.player.position = {82.0f, 1.0f, 64.5f};
            std::printf("[t=%.2fs] Player ran around corner to (82.0, 64.5)\n", t);
        }
        // At t=3.5s, player teleports far away to test losing LOS completely
        if (f == 210) {
            gw.player.position = {20.0f, 1.0f, 20.0f};
            std::printf("[t=%.2fs] Player hid completely out of LOS\n", t);
        }

        gw.update(idle, false, cfg::FIXED_DT, audio);
        const Enemy& c = gw.enemies[reg0Idx[0]];
        if (c.aiState != lastSt) {
            std::printf("[t=%.2fs] State: %s -> %s at (%.2f, %.2f)\n",
                        t, stateNames[static_cast<int>(lastSt)],
                        stateNames[static_cast<int>(c.aiState)], c.pos.x, c.pos.z);
            lastSt = c.aiState;
        }
        if (f % 120 == 0) {
            std::printf("[t=%.2fs] pos=(%.2f, %.2f) state=%s wp=(%.1f, %.1f)\n",
                        t, c.pos.x, c.pos.z, stateNames[static_cast<int>(c.aiState)],
                        c.nextWaypoint.x, c.nextWaypoint.z);
        }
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

TEST(LockpickItemAndExitDoorTest, FivePercentBreakChanceAndSafeExitDoor) {
    AudioEngine audio;
    GameWorld gw;
    gw.startNewRun(424242ULL);

    // Starter room spawns lockpicks on the table and locks the 2m steel exit door
    int tableLockpicks = 0;
    for (const auto& it : gw.worldItems) {
        if (it.type == ItemType::Lockpick) tableLockpicks++;
    }
    EXPECT_GE(tableLockpicks, 3);
    ASSERT_FALSE(gw.doors.empty());
    EXPECT_TRUE(gw.doors[0].isExitDoor);
    EXPECT_TRUE(gw.doors[0].locked);

    // Cannot open lockpick minigame with 0 lockpicks
    gw.inventory.lockpicks = 0;
    gw.player.position = {59.8f, 1.0f, 58.5f};
    gw.player.yaw = PI * 0.5f; // Face East (+X) toward exit door
    gw.player.pitch = 0.0f;
    gw.beginInteract(audio);
    EXPECT_FALSE(gw.lockpick.active);

    // With lockpicks, exit door opens with 0% break chance
    gw.inventory.lockpicks = 2;
    gw.beginInteract(audio);
    ASSERT_TRUE(gw.lockpick.active);
    EXPECT_FLOAT_EQ(gw.lockpick.breakChance, 0.0f);

    // 500 pin contacts on exit door (0% break chance) -> ZERO snaps
    for (int k = 0; k < 500; ++k) {
        gw.lockpick.pickX = 0.5f;
        gw.lockpick.pickY = -0.05f;
        gw.lockpick.pins[0].pos = 0.0f;
        gw.lockpick.pins[0].vel = 0.0f;
        gw.lockpick.pins[0].pinned = false;
        gw.lockpick.update(cfg::FIXED_DT, audio);
        gw.lockpick.handleMouseMove(0.0f, -12.0f); // contact pin
        gw.lockpick.update(cfg::FIXED_DT, audio);
        EXPECT_FALSE(gw.lockpick.pickSnappedJustNow);
    }

    // 500 gentle contacts (< 5% lift) on regular 5%-break lock -> ZERO snaps!
    LockpickMinigame gentleLock;
    gentleLock.open(1, 55555ULL, 0.05f);
    for (int k = 0; k < 500; ++k) {
        gentleLock.pickX = 0.5f;
        gentleLock.pickY = 0.02f; // Lifts pin by only 2% (< 5%)
        gentleLock.pins[0].pos = 0.0f;
        gentleLock.pins[0].vel = 0.0f;
        gentleLock.pins[0].pinned = false;
        gentleLock.pins[0].wasTouchingPick = false;
        gentleLock.pins[0].strikeBreakRolled = false;
        gentleLock.update(cfg::FIXED_DT, audio);
        EXPECT_FALSE(gentleLock.pickSnappedJustNow);
        EXPECT_FALSE(gentleLock.snapped);
    }

    // 2000 pin strikes lifting >= 5% on a regular lock (5% break chance) -> ~5% snaps (within 2.5%..8%)
    LockpickMinigame regLock;
    regLock.open(1, 99999ULL, 0.05f);
    int snaps = 0;
    for (int k = 0; k < 2000; ++k) {
        regLock.pickSnappedJustNow = false;
        regLock.snapped = false;
        regLock.snapTimer = 0.0f;
        regLock.pickX = 0.5f;
        regLock.pickY = -0.05f;
        regLock.pins[0].pos = 0.0f;
        regLock.pins[0].vel = 0.0f;
        regLock.pins[0].pinned = false;
        regLock.pins[0].wasTouchingPick = false;
        regLock.pins[0].strikeBreakRolled = false;
        regLock.handleMouseMove(0.0f, -15.0f);
        regLock.update(cfg::FIXED_DT, audio);
        regLock.update(cfg::FIXED_DT, audio);
        if (regLock.pickSnappedJustNow) snaps++;
    }
    EXPECT_GT(snaps, 50);
    EXPECT_LT(snaps, 160);
    std::printf("[LOCKPICK BREAK TEST] 5%% chance over 2000 >=5%% strikes -> %d snaps (%.2f%%)\n",
                snaps, (snaps * 100.0f) / 2000.0f);

    // Visual snap & 1.5s replacement check: force 100% break chance -> snapped=true, tip falls, replaced after 1.5s!
    LockpickMinigame snapAnim;
    snapAnim.open(1, 77777ULL, 1.0f);
    snapAnim.pickX = 0.5f;
    snapAnim.pickY = -0.05f;
    snapAnim.handleMouseMove(0.0f, -15.0f);
    snapAnim.update(cfg::FIXED_DT, audio);
    snapAnim.update(cfg::FIXED_DT, audio);
    ASSERT_TRUE(snapAnim.snapped);
    float tipStart = snapAnim.brokenTipY;
    for (int f = 0; f < 30; ++f) snapAnim.update(cfg::FIXED_DT, audio); // 0.5s
    EXPECT_TRUE(snapAnim.snapped);
    EXPECT_LT(snapAnim.brokenTipY, tipStart); // Detached tip fell downward
    for (int f = 0; f < 65; ++f) snapAnim.update(cfg::FIXED_DT, audio); // > 1.5s total
    EXPECT_FALSE(snapAnim.snapped); // Automatically replaced by new lockpick!

    // Break-chance seed must mutate after every failure (snap, ceiling slam, or failed flick)
    // and persist on the door across close/reopen without altering pin targets!
    {
        GameWorld gw2;
        gw2.startNewRun(77777ULL);
        int lockedIdx = -1;
        for (size_t i = 0; i < gw2.doors.size(); ++i) {
            if (gw2.doors[i].locked && !gw2.doors[i].isExitDoor) {
                lockedIdx = static_cast<int>(i);
                break;
            }
        }
        ASSERT_GE(lockedIdx, 0);
        auto& door = gw2.doors[lockedIdx];
        uint64_t initialBreakSeed = door.lockSeed ^ 0xB7E151628AED2A6BULL;
        gw2.inventory.lockpicks = 3;
        gw2.lockpick.open(lockedIdx, door.lockSeed, 1.0f, nullptr, initialBreakSeed);
        float origTarget0 = gw2.lockpick.pins[0].target;

        // Trigger a snap failure
        gw2.lockpick.pickX = 0.5f;
        gw2.lockpick.pickY = -0.05f;
        gw2.lockpick.handleMouseMove(0.0f, -15.0f);
        gw2.update(PlayerInput{}, false, cfg::FIXED_DT, audio);
        gw2.update(PlayerInput{}, false, cfg::FIXED_DT, audio);
        EXPECT_NE(door.lockBreakSeed, initialBreakSeed);
        uint64_t afterSnapSeed = door.lockBreakSeed;

        // Reopen same door: pin target remains identical, but break seed is different!
        gw2.lockpick.close();
        gw2.lockpick.open(lockedIdx, door.lockSeed, 0.0f, nullptr, door.lockBreakSeed);
        EXPECT_FLOAT_EQ(gw2.lockpick.pins[0].target, origTarget0);
        // Trigger a ceiling-slam failure -> break seed mutates again
        gw2.lockpick.pickX = 0.5f;
        gw2.lockpick.pickY = -0.05f;
        gw2.lockpick.handleMouseMove(0.0f, -40.0f);
        for (int f = 0; f < 10; ++f) gw2.update(PlayerInput{}, false, cfg::FIXED_DT, audio);
        EXPECT_NE(door.lockBreakSeed, afterSnapSeed);
    }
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

TEST(RobotNavigationTest, CenterlineBypassAndCooperativePassing) {
    AudioEngine audio;
    GameWorld gw;
    gw.startNewRun(1111ULL);
    gw.godInvisible = true; // Keep player out of AI aggro

    // Build a clean 3m-wide straight corridor: x=10..42, z=4..6 (centerline z=5.5), y=1..4
    gw.map.world = WorldGrid{};
    for (int x = 9; x <= 43; ++x) {
        for (int z = 3; z <= 7; ++z) {
            for (int y = 0; y <= 5; ++y) {
                bool hollow = (x >= 10 && x <= 42 && z >= 4 && z <= 6 && y >= 1 && y <= 4);
                gw.map.world.setBlock(x, y, z, hollow ? BlockType::Air : BlockType::Concrete);
            }
        }
    }
    gw.player.position = {11.0f, 1.0f, 5.5f};

    // --- PART A: Diagonal obstacle bypass & return to centerline ---
    gw.map.world.addProp({{20.1f, 1.0f, 5.15f}, {20.9f, 2.2f, 5.85f}}, BlockType::HazardStripe, true);
    gw.enemies.clear();
    Enemy r;
    r.pos = {15.0f, 1.0f, 5.5f};
    r.dirX = 1; r.dirZ = 0;
    r.pendingDirX = 1; r.pendingDirZ = 0;
    r.yaw = PI * 0.5f;
    r.decisionCooldown = 999.0f;
    gw.enemies.push_back(r);

    PlayerInput idle;
    float maxOffsetNearProp = 0.0f;
    for (int f = 0; f < 1600; ++f) { // ~26.7s at 0.44m/s -> ~11.7m travel (x: 15 -> 26.7)
        gw.update(idle, false, cfg::FIXED_DT, audio);
        const auto& e = gw.enemies[0];
        if (e.pos.x >= 19.0f && e.pos.x <= 22.0f) {
            maxOffsetNearProp = std::max(maxOffsetNearProp, std::abs(e.pos.z - 5.5f));
        }
    }
    std::printf("[NAV OBSTACLE BYPASS] final=(%.2f, %.2f) maxSidestep=%.2fm\n",
                gw.enemies[0].pos.x, gw.enemies[0].pos.z, maxOffsetNearProp);
    EXPECT_GT(gw.enemies[0].pos.x, 24.0f);       // Passed cleanly around the obstacle
    EXPECT_GT(maxOffsetNearProp, 0.30f);         // Diagonally sidestepped around the crate
    EXPECT_LT(std::abs(gw.enemies[0].pos.z - 5.5f), 0.22f); // Returned to corridor centerline!

    // --- PART B: Cooperative robot-vs-robot passing in the 3m corridor ---
    gw.map.world = WorldGrid{};
    for (int x = 9; x <= 43; ++x) {
        for (int z = 3; z <= 7; ++z) {
            for (int y = 0; y <= 5; ++y) {
                bool hollow = (x >= 10 && x <= 42 && z >= 4 && z <= 6 && y >= 1 && y <= 4);
                gw.map.world.setBlock(x, y, z, hollow ? BlockType::Air : BlockType::Concrete);
            }
        }
    }
    gw.enemies.clear();
    Enemy rA, rB;
    rA.pos = {16.0f, 1.0f, 5.5f}; rA.dirX = 1;  rA.dirZ = 0; rA.yaw =  PI * 0.5f; rA.decisionCooldown = 999.0f;
    rB.pos = {24.0f, 1.0f, 5.5f}; rB.dirX = -1; rB.dirZ = 0; rB.yaw = -PI * 0.5f; rB.decisionCooldown = 999.0f;
    gw.enemies.push_back(rA);
    gw.enemies.push_back(rB);

    bool negotiatedOpposite = false;
    float minRobotDist = 999.0f;
    for (int f = 0; f < 1800; ++f) { // 30s -> each travels ~13m, must cross each other cleanly
        gw.update(idle, false, cfg::FIXED_DT, audio);
        const auto& a = gw.enemies[0];
        const auto& b = gw.enemies[1];
        float d = std::hypot(a.pos.x - b.pos.x, a.pos.z - b.pos.z);
        minRobotDist = std::min(minRobotDist, d);
        if (a.yieldTimer > 0.0f && b.yieldTimer > 0.0f &&
            (a.yieldLateralDirZ * b.yieldLateralDirZ < -0.1f)) {
            negotiatedOpposite = true;
        }
    }
    std::printf("[NAV COOP PASS] A=(%.2f, %.2f) B=(%.2f, %.2f) minDist=%.2fm negotiated=%d\n",
                gw.enemies[0].pos.x, gw.enemies[0].pos.z,
                gw.enemies[1].pos.x, gw.enemies[1].pos.z,
                minRobotDist, negotiatedOpposite ? 1 : 0);
    EXPECT_TRUE(negotiatedOpposite);
    EXPECT_GT(gw.enemies[0].pos.x, 24.0f);       // Robot A passed all the way past B's start
    EXPECT_LT(gw.enemies[1].pos.x, 16.0f);       // Robot B passed all the way past A's start
    EXPECT_GT(minRobotDist, 0.70f);              // Never clipped through each other
    EXPECT_LT(std::abs(gw.enemies[0].pos.z - 5.5f), 0.25f); // Returned to center
    EXPECT_LT(std::abs(gw.enemies[1].pos.z - 5.5f), 0.25f); // Returned to center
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

TEST(Inventory3DTest, VolumeRotationTopBlockingAndWorldGridPlacement) {
    Backpack3D bp;
    // Verify item 3D dimensions
    Int3 fSz = itemBaseGridSize(ItemType::Flashlight);
    EXPECT_EQ(fSz.x, 2); EXPECT_EQ(fSz.y, 2); EXPECT_EQ(fSz.z, 4);
    Int3 barSz = itemBaseGridSize(ItemType::Food);
    EXPECT_EQ(barSz.x, 1); EXPECT_EQ(barSz.y, 1); EXPECT_EQ(barSz.z, 2);

    // 3-axis rotation swaps dimensions accurately
    ItemOrientation ori;
    ori.rotateY(); // 2x2x4 -> 4x2x2
    Int3 rotY = ori.applyToSize(fSz);
    EXPECT_EQ(rotY.x, 4); EXPECT_EQ(rotY.y, 2); EXPECT_EQ(rotY.z, 2);
    ori.rotateX(); // 4x2x2 -> 4x2x2; test with Food (1x1x2)
    ItemOrientation barOri;
    barOri.rotateX(); // 1x1x2 -> 1x2x1 (standing upright!)
    Int3 barUp = barOri.applyToSize(barSz);
    EXPECT_EQ(barUp.x, 1); EXPECT_EQ(barUp.y, 2); EXPECT_EQ(barUp.z, 1);

    // Gravity/support inside 6x8x4 backpack: cannot float at gy=2 with nothing below!
    EXPECT_FALSE(bp.canPlaceAt(0, 2, 0, ItemType::Food, {}));
    int bottomId = bp.placeAt(0, 0, 0, ItemType::Flashlight, {}); // occupies x=[0..2), y=[0..2), z=[0..4)
    ASSERT_GT(bottomId, 0);
    EXPECT_FALSE(bp.isBlockedFromAbove(bottomId));

    // Stack a Food bar directly on top of the Flashlight at gy=2 -> now Flashlight IS blocked from above!
    int topId = bp.placeAt(0, 2, 0, ItemType::Food, {});
    ASSERT_GT(topId, 0);
    EXPECT_TRUE(bp.isBlockedFromAbove(bottomId));
    EXPECT_FALSE(bp.isBlockedFromAbove(topId));

    // Removing the top item unblocks the bottom Flashlight!
    EXPECT_TRUE(bp.removeById(topId));
    EXPECT_FALSE(bp.isBlockedFromAbove(bottomId));

    // Auto-pack fills cleanly and respects 6x8x4 volume limits
    int autoId = bp.tryAutoAdd(ItemType::Water);
    EXPECT_GT(autoId, 0);
    EXPECT_EQ(bp.countType(ItemType::Water), 1);

    // Diegetic backpack: LMB takes unblocked item into hand and returns backpack to back!
    AudioEngine audio;
    GameWorld gw;
    gw.startNewRun(7070ULL);
    int id1 = gw.backpack.placeAt(0, 0, 0, ItemType::Food, {});
    int id2 = gw.backpack.placeAt(0, 1, 0, ItemType::Battery, {});
    gw.syncInventoryCounts();
    gw.toggleBackpackInHands();
    EXPECT_EQ(gw.backpackMode, BackpackMode::InHands);

    // Attempting to consume bottom Food while Battery sits above it must fail!
    gw.hunger = 50.0f;
    EXPECT_FALSE(gw.useInventoryItem(ItemType::Food, audio));
    // Removing top Battery unblocks Food!
    EXPECT_TRUE(gw.backpack.removeById(id2));
    gw.syncInventoryCounts();
    EXPECT_FALSE(gw.backpack.isBlockedFromAbove(id1));
    EXPECT_TRUE(gw.useInventoryItem(ItemType::Food, audio));

    // Place backpack on the ground & verify mode switches cleanly
    EXPECT_TRUE(gw.togglePlaceBackpackOnGround(audio));
    EXPECT_EQ(gw.backpackMode, BackpackMode::OnGround);
    EXPECT_TRUE(gw.togglePlaceBackpackOnGround(audio));
    EXPECT_EQ(gw.backpackMode, BackpackMode::OnBack);

    // 3D world-grid snap places item cleanly on floor snapped to CELL_SIZE (0.05m)
    Vec3 snapped{};
    Vec3 downOrig = {58.0f, 2.2f, 58.0f};
    Vec3 downDir  = {0.0f, -1.0f, 0.0f};
    ASSERT_TRUE(gw.computeWorldGridSnap(downOrig, downDir, ItemType::Food, {}, snapped));
    EXPECT_NEAR(snapped.y, 1.0f, 0.02f);
    EXPECT_NEAR(snapped.x, std::round(snapped.x / Backpack3D::CELL_SIZE) * Backpack3D::CELL_SIZE, 0.001f);
}

TEST(DoubleDoorAndLootTableTest, Lockers90PercentOpenMetalCabinetsAlwaysLockedAndLootTablesWork) {
    // 1. Custom loot_tables.cfg parsing
    const std::string tmpLoot = "/tmp/mega_test_loot.cfg";
    {
        std::ofstream out(tmpLoot);
        out << "crate.spawn_chance = 1.0\n"
            << "crate.max_items = 2\n"
            << "crate.weight_lockpick = 1.0\n"
            << "crate.weight_flashlight = 0.0\n"
            << "crate.weight_battery = 0.0\n"
            << "crate.weight_food = 0.0\n"
            << "crate.weight_water = 0.0\n"
            << "crate.weight_broom = 0.0\n"
            << "crate.weight_mop = 0.0\n"
            << "crate.weight_tape = 0.0\n"
            << "crate.weight_knife = 0.0\n";
    }
    LootTables lt = LootTables::loadOrCreate(tmpLoot);
    EXPECT_FLOAT_EQ(lt.get(LootSource::Crate).spawnChance, 1.0f);
    EXPECT_EQ(lt.get(LootSource::Crate).maxItems, 2);
    Rng r(123ULL);
    EXPECT_EQ(lt.get(LootSource::Crate).rollItem(r), ItemType::Lockpick);

    // 2. Starter room double doors + metal corridor cabinets (always locked, paired leaves) + 90% open lockers
    GameWorld gw;
    gw.lootTables = lt;
    gw.startNewRun(8888ULL);

    // Starter room cabinet has double doors (indices 1 & 2 linked together)
    ASSERT_GE(gw.doors.size(), 3u);
    EXPECT_TRUE(gw.doors[1].isCabinet);
    EXPECT_TRUE(gw.doors[2].isCabinet);
    EXPECT_EQ(gw.doors[1].linkedDoorIdx, 2);
    EXPECT_EQ(gw.doors[2].linkedDoorIdx, 1);

    // Metal corridor cabinets (linked double doors beyond starter room) MUST ALWAYS be locked
    int metalCabinetLeaves = 0;
    int lockersTotal = 0;
    int lockersOpen = 0;
    for (size_t i = 3; i < gw.doors.size(); ++i) {
        const auto& d = gw.doors[i];
        if (d.isLocker) {
            lockersTotal++;
            if (!d.locked) lockersOpen++;
        } else if (d.isCabinet && d.linkedDoorIdx >= 0) {
            metalCabinetLeaves++;
            EXPECT_TRUE(d.locked);
            EXPECT_EQ(gw.doors[d.linkedDoorIdx].linkedDoorIdx, static_cast<int>(i));
        }
    }
    EXPECT_GT(metalCabinetLeaves, 0);
    EXPECT_GT(lockersTotal, 0);
    float openPct = static_cast<float>(lockersOpen) / std::max(1, lockersTotal);
    std::printf("[LOCKERS & CABINETS] lockers=%d open=%.1f%% | metalCabinetLeaves=%d | lootSurfaces=%zu | items=%zu\n",
                lockersTotal, openPct * 100.0f, metalCabinetLeaves, gw.map.lootSurfaces.size(), gw.worldItems.size());
    EXPECT_GT(openPct, 0.70f); // Statistically ~90% open
    EXPECT_GT(gw.map.lootSurfaces.size(), 10u);
    EXPECT_GT(gw.worldItems.size(), 15u);
}

TEST(RingLoopsAndRareRoomsTest, DeadEndsConvertToRingLoopsAndRareCabinetRooms) {
    GameSettings cfg = GameSettings::loadOrCreate("mega.cfg");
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

TEST(BackSlotMeleeAndCraftingTest, RearStrapSlotBreakingWeaponsAndSurfaceSpearCraft) {
    // 1. Rear 2x30x6 strap slot accepts tall items (>= 20 cells) and rejects short items (< 20 cells)!
    Backpack3D bp;
    EXPECT_TRUE(Backpack3D::isEligibleForBackSlot(ItemType::Broom, {}));
    EXPECT_TRUE(Backpack3D::isEligibleForBackSlot(ItemType::Mop, {}));
    EXPECT_TRUE(Backpack3D::isEligibleForBackSlot(ItemType::Stick, {}));
    EXPECT_TRUE(Backpack3D::isEligibleForBackSlot(ItemType::Spear, {}));

    // Short items must be rejected from the rear strap slot
    EXPECT_FALSE(Backpack3D::isEligibleForBackSlot(ItemType::Knife, {}));      // 1x6x1 (< 20)
    EXPECT_FALSE(Backpack3D::isEligibleForBackSlot(ItemType::Tape, {}));       // 2x1x2 (< 20)
    EXPECT_FALSE(Backpack3D::isEligibleForBackSlot(ItemType::Flashlight, {})); // 2x2x4 (< 20)
    EXPECT_FALSE(bp.canPlaceInBackSlot(0, 0, 0, ItemType::Knife, {}));
    EXPECT_FALSE(bp.canPlaceInBackSlot(0, 0, 0, ItemType::Tape, {}));

    // Rotating Broom horizontally (rotX=1 -> 2x2x30) makes height 2 (< 20) -> rejected!
    ItemOrientation flatOri;
    flatOri.rotX = 1;
    EXPECT_FALSE(Backpack3D::isEligibleForBackSlot(ItemType::Broom, flatOri));

    // Upright Broom & Mop fit cleanly side-by-side inside the 6x30x2 rear strap slot!
    int broomId = bp.tryAutoAdd(ItemType::Broom, 2);
    int mopId = bp.tryAutoAdd(ItemType::Mop, 3);
    ASSERT_GT(broomId, 0);
    ASSERT_GT(mopId, 0);
    ASSERT_NE(bp.findById(broomId), nullptr);
    ASSERT_NE(bp.findById(mopId), nullptr);
    EXPECT_TRUE(bp.findById(broomId)->inBackSlot);
    EXPECT_TRUE(bp.findById(mopId)->inBackSlot);
    EXPECT_FALSE(bp.isBlockedFromAbove(broomId));
    EXPECT_FALSE(bp.isBlockedFromAbove(mopId));

    // 2. RMB-hold rotation changes backpackWorldMatrix cleanly
    AudioEngine audio;
    GameWorld gw;
    gw.startNewRun(9001ULL);
    gw.toggleBackpackInHands();
    EXPECT_EQ(gw.backpackMode, BackpackMode::InHands);
    Mat4 mBefore = gw.backpackWorldMatrix();
    gw.rotateBackpackView(180.0f, 40.0f);
    Mat4 mAfter = gw.backpackWorldMatrix();
    EXPECT_GT(std::abs(gw.backpackViewYaw), 0.5f);
    EXPECT_NE(mBefore.m[0], mAfter.m[0]);
    gw.toggleBackpackInHands(); // Closes backpack and resets rotation

    // 3. Melee combat: Broom/Mop damages robot and breaks after 1..3 hits into Stick!
    gw.player.position = {58.0f, 1.0f, 58.0f};
    gw.player.yaw = 0.0f; // Facing -Z
    gw.player.pitch = 0.0f;
    gw.enemies.clear();
    Enemy targetBot;
    targetBot.pos = {58.0f, 1.0f, 56.2f}; // 1.8m straight ahead (-Z)
    targetBot.hp = 100.0f;
    targetBot.alive = true;
    gw.enemies.push_back(targetBot);

    gw.hasHeldItem = true;
    gw.heldItemType = ItemType::Broom;
    gw.heldItemDurability = 2; // Breaks on 2nd hit
    gw.meleeCooldown = 0.0f;

    EXPECT_TRUE(gw.performMeleeAttack(audio));
    EXPECT_LT(gw.enemies[0].hp, 100.0f);
    EXPECT_EQ(gw.heldItemType, ItemType::Broom);
    EXPECT_EQ(gw.heldItemDurability, 1);

    gw.meleeCooldown = 0.0f;
    EXPECT_TRUE(gw.performMeleeAttack(audio));
    EXPECT_EQ(gw.heldItemType, ItemType::Stick); // Broom head snapped -> transformed into Stick!

    // 4. Surface Crafting: Stick + Tape + Knife placed near each other on a 3D surface crafts Spear!
    gw.hasHeldItem = false;
    gw.worldItems.clear();
    gw.doors.clear();
    // Place all 3 ingredients near each other on the starter room floor in front of player (y=1.0)
    gw.worldItems.push_back({{58.00f, 1.0f, 57.00f}, ItemType::Stick, false, 0, 0, {1, 0, 0}, 0});
    gw.worldItems.push_back({{58.15f, 1.0f, 57.05f}, ItemType::Tape,  false, 0, 0, {}, 0});
    gw.worldItems.push_back({{57.85f, 1.0f, 57.05f}, ItemType::Knife, false, 0, 0, {}, 0});

    // Aim directly down-forward at the Tape at (58.15, 1.025, 57.05) from (58.15, 2.58, 57.55)
    gw.player.position = {58.15f, 1.0f, 57.55f};
    Vec3 toTape = Vec3{58.15f, 1.025f, 57.05f} - gw.player.eyePosition();
    gw.player.yaw = std::atan2(toTape.x, -toTape.z);
    gw.player.pitch = std::atan2(toTape.y, std::hypot(toTape.x, toTape.z));

    gw.updateHover();
    ASSERT_GE(gw.hoveredItemIdx, 0);
    ASSERT_FALSE(gw.availableCrafts.empty());
    EXPECT_EQ(gw.availableCrafts[0].result, ItemType::Spear);

    size_t prevCount = gw.worldItems.size();
    EXPECT_TRUE(gw.performCraft(0, audio));
    EXPECT_TRUE(gw.worldItems[0].pickedUp); // Stick consumed
    EXPECT_TRUE(gw.worldItems[1].pickedUp); // Tape consumed
    EXPECT_TRUE(gw.worldItems[2].pickedUp); // Knife consumed
    ASSERT_EQ(gw.worldItems.size(), prevCount + 1);
    EXPECT_EQ(gw.worldItems.back().type, ItemType::Spear);
    EXPECT_FALSE(gw.worldItems.back().pickedUp);

    // 5. Held-item ground placement preview appears ONLY after pressing RMB (heldPlaceMode)!
    gw.hasHeldItem = true;
    gw.heldPlaceMode = false;
    gw.heldItemType = ItemType::Food;
    gw.heldItemOrient = {};
    gw.hoveredDoorIdx = -1;
    gw.hoveredItemIdx = -1;
    Vec3 downOrig{58.0f, 2.2f, 58.0f};
    Vec3 downDir{0.0f, -1.0f, 0.0f};

    // Before pressing RMB -> NO placement ghost preview on the floor!
    gw.updateCursorHover(downOrig, downDir);
    EXPECT_FALSE(gw.placementPreview.active);

    // Press RMB with item in hand -> enters heldPlaceMode and shows ground placement preview!
    EXPECT_TRUE(gw.handleSecondaryClick(downOrig, downDir, audio));
    EXPECT_TRUE(gw.heldPlaceMode);
    EXPECT_TRUE(gw.placementPreview.active);

    // Click LMB -> places item onto floor and exits heldPlaceMode!
    EXPECT_TRUE(gw.handlePrimaryClick(downOrig, downDir, audio));
    EXPECT_FALSE(gw.hasHeldItem);
    EXPECT_FALSE(gw.heldPlaceMode);
    EXPECT_FALSE(gw.placementPreview.active);
}

TEST(RealisticConsumptionAndFixedHandPoseTest, FixedHandGripWaterDrinkingAndFoodBitingWork) {
    AudioEngine audio;
    GameWorld gw;
    gw.startNewRun(4242ULL);
    gw.player.position = {58.0f, 1.0f, 58.0f};
    gw.player.yaw = 0.0f;
    gw.player.pitch = 0.0f;
    gw.worldItems.clear();
    gw.doors.clear();
    PlayerInput idle;

    // 1. Rotating placement orientation NEVER rotates the organic fixed grip in the player's hand!
    gw.hasHeldItem = true;
    gw.heldItemType = ItemType::Flashlight;
    gw.heldItemOrient = {};
    gw.heldPlaceMode = false;
    Mat4 handBefore = gw.heldItemWorldMatrix();
    gw.rotateActiveItem(1); // Ignored when !heldPlaceMode
    EXPECT_EQ(gw.heldItemOrient.rotY, 0);

    gw.heldPlaceMode = true;
    gw.rotateActiveItem(1); // Rotates placement ghost orient, NOT hand pose!
    EXPECT_EQ(gw.heldItemOrient.rotY, 1);
    Mat4 handAfter = gw.heldItemWorldMatrix();
    for (int i = 0; i < 16; ++i) {
        EXPECT_NEAR(handBefore.m[i], handAfter.m[i], 1e-5f);
    }
    gw.heldPlaceMode = false;

    // 2. Water Bottle: Hold LMB -> cap unscrews, bottle tilts, pours water droplets, drains fill & restores thirst slowly!
    gw.hasHeldItem = true;
    gw.heldItemType = ItemType::Water;
    gw.heldItemDurability = 100;
    gw.resetHeldConsumableState(true);
    gw.thirst = 30.0f;
    gw.particles.clear();
    gw.consumeLmbHeld = true;

    bool sawCapUnscrew = false;
    bool sawPouringAndDroplets = false;
    for (int f = 0; f < 100; ++f) { // ~1.67s -> unscrews + drinks ~35% of bottle
        gw.update(idle, false, cfg::FIXED_DT, audio);
        if (gw.consumeOpenProgress > 0.5f && gw.consumeCapSpin > 4.0f) sawCapUnscrew = true;
        if (gw.consumePouring && !gw.particles.empty()) sawPouringAndDroplets = true;
    }
    EXPECT_TRUE(sawCapUnscrew);
    EXPECT_TRUE(sawPouringAndDroplets);
    EXPECT_TRUE(gw.hasHeldItem); // Still partially full!
    EXPECT_LT(gw.consumeRemaining, 0.85f);
    EXPECT_GT(gw.consumeRemaining, 0.25f);
    EXPECT_GT(gw.thirst, 35.0f); // Gradually restored thirst!

    // Release LMB midway -> bottle stops pouring, returns upright, cap screws back on, partial fill preserved!
    gw.consumeLmbHeld = false;
    for (int f = 0; f < 90; ++f) {
        gw.update(idle, false, cfg::FIXED_DT, audio);
    }
    EXPECT_FALSE(gw.consumePouring);
    EXPECT_NEAR(gw.consumeTilt, 0.0f, 0.05f);
    EXPECT_NEAR(gw.consumeOpenProgress, 0.0f, 0.05f);
    EXPECT_LT(gw.heldItemDurability, 95);
    EXPECT_GT(gw.heldItemDurability, 20);

    // 3. Ration Bar (Food): Hold LMB -> wrapper peels open, discrete bites spawn crumbs & gradually restore hunger!
    gw.hasHeldItem = true;
    gw.heldItemType = ItemType::Food;
    gw.heldItemDurability = 100;
    gw.resetHeldConsumableState(true);
    gw.hunger = 30.0f;
    gw.particles.clear();
    gw.consumeLmbHeld = true;

    bool sawWrapperOpen = false;
    bool sawCrumbBurst = false;
    for (int f = 0; f < 260; ++f) { // ~4.3s -> peels wrapper + finishes all 5 bites!
        gw.update(idle, false, cfg::FIXED_DT, audio);
        if (gw.consumeOpenProgress > 0.8f) sawWrapperOpen = true;
        if (!gw.particles.empty()) sawCrumbBurst = true;
        if (!gw.hasHeldItem) break;
    }
    // Let residual chew recovery finish smoothly
    for (int f = 0; f < 40; ++f) gw.update(idle, false, cfg::FIXED_DT, audio);

    EXPECT_TRUE(sawWrapperOpen);
    EXPECT_TRUE(sawCrumbBurst);
    EXPECT_FALSE(gw.hasHeldItem); // Ration completely eaten!
    EXPECT_GT(gw.hunger, 55.0f);  // Hunger restored gradually!
}

TEST(SewerBiomeTest, HatchRoomsLaddersAndSewerTopologyWork) {
    GameSettings cfg = GameSettings::loadOrCreate("mega.cfg");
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

TEST(GameplayUpgradesTest, ColumnPackingWorldDragBatteryLmbWeaponHotkeysAndSafePeekWork) {
    // 1. Column-first backpack packing: same item types stack vertically so EVERY type stays accessible!
    {
        Backpack3D bp;
        for (int i = 0; i < 3; ++i) EXPECT_GE(bp.tryAutoAdd(ItemType::Food, 100), 0);
        for (int i = 0; i < 3; ++i) EXPECT_GE(bp.tryAutoAdd(ItemType::Battery, 0), 0);
        for (int i = 0; i < 2; ++i) EXPECT_GE(bp.tryAutoAdd(ItemType::Water, 100), 0);
        for (int i = 0; i < 3; ++i) EXPECT_GE(bp.tryAutoAdd(ItemType::Lockpick, 0), 0);

        EXPECT_GE(bp.findFirstAccessible(ItemType::Food), 0);
        EXPECT_GE(bp.findFirstAccessible(ItemType::Battery), 0);
        EXPECT_GE(bp.findFirstAccessible(ItemType::Water), 0);
        EXPECT_GE(bp.findFirstAccessible(ItemType::Lockpick), 0);

        // Verify stacked Food items share the same (gx, gz) column!
        std::vector<const PackedItem*> foods;
        for (const auto& it : bp.items) {
            if (it.type == ItemType::Food) foods.push_back(&it);
        }
        ASSERT_EQ(foods.size(), 3u);
        EXPECT_EQ(foods[0]->gx, foods[1]->gx);
        EXPECT_EQ(foods[0]->gz, foods[1]->gz);
        EXPECT_EQ(foods[0]->gx, foods[2]->gx);
        EXPECT_EQ(foods[0]->gz, foods[2]->gz);
    }

    // 2. Fixed vs Random seed switching & Config settings
    {
        GameWorld gw;
        gw.settings.fixedSeed = 0x12345678ULL;
        gw.settings.useRandomSeed = false;
        EXPECT_EQ(gw.nextRunSeed(), 0x12345678ULL);
        EXPECT_EQ(gw.nextRunSeed(), 0x12345678ULL);

        gw.settings.useRandomSeed = true;
        uint64_t r1 = gw.nextRunSeed();
        uint64_t r2 = gw.nextRunSeed();
        EXPECT_NE(r1, r2);
    }

    // 3. LMB Battery recharge, Accessible Weapon Hotkeys, and RMB World-Item Dragging
    {
        GameWorld gw;
        gw.startNewRun(42ULL);
        AudioEngine audio;

        // LMB uses Battery when held in hand
        gw.inventory.hasFlashlight = true;
        gw.inventory.flashlightBattery = 35.0f;
        gw.hasHeldItem = true;
        gw.heldItemType = ItemType::Battery;
        gw.heldPlaceMode = false;
        // Aim South (+Z, blank wall, not hovering North cabinet doors or West table items!)
        gw.player.yaw = PI;
        gw.player.pitch = 0.0f;
        gw.player.position = {58.0f, 1.0f, 58.0f};
        Vec3 ro = gw.player.eyePosition();
        Vec3 rd = gw.player.forwardDir();
        gw.updateHover();
        EXPECT_TRUE(gw.handlePrimaryClick(ro, rd, audio));
        EXPECT_FALSE(gw.hasHeldItem);
        EXPECT_GT(gw.inventory.flashlightBattery, 75.0f);

        // Accessible weapon hotkeys: unblocked Knife equips on slot 0; blocked Knife is NOT accessible!
        gw.backpack.clear();
        int knifeId = gw.backpack.placeAt(0, 0, 0, ItemType::Knife, {0, 0, 0});
        ASSERT_GE(knifeId, 0);
        auto slots = gw.getAccessibleWeaponSlots();
        ASSERT_EQ(slots.size(), 1u);
        EXPECT_EQ(slots[0], ItemType::Knife);
        EXPECT_TRUE(gw.equipWeaponHotkey(0, audio));
        EXPECT_TRUE(gw.hasHeldItem);
        EXPECT_EQ(gw.heldItemType, ItemType::Knife);
        // Pressing hotkey again stows Knife back into backpack
        EXPECT_TRUE(gw.equipWeaponHotkey(0, audio));
        EXPECT_FALSE(gw.hasHeldItem);

        // Place an item directly on top of the Knife so it is blocked from above -> hotkey must NOT expose it!
        gw.backpack.clear();
        ASSERT_GE(gw.backpack.placeAt(0, 0, 0, ItemType::Knife, {0, 0, 0}), 0);
        ASSERT_GE(gw.backpack.placeAt(0, 6, 0, ItemType::Food, {0, 0, 0}), 0);
        EXPECT_TRUE(gw.getAccessibleWeaponSlots().empty());
        EXPECT_FALSE(gw.equipWeaponHotkey(0, audio));

        // RMB dragging a grounded world item across the 3D grid!
        gw.worldItems.clear();
        Vec3 origPos{58.0f, 1.0f, 57.0f};
        gw.worldItems.push_back({origPos, ItemType::Tape, false, 0, 0, {}, 0});
        gw.player.position = {58.0f, 1.0f, 58.0f};
        gw.player.yaw = 0.0f;   // Facing -Z toward (58, 1, 57)
        gw.player.pitch = -0.95f;
        gw.updateHover();
        ASSERT_EQ(gw.hoveredItemIdx, 0);
        EXPECT_TRUE(gw.handleSecondaryClick(gw.player.eyePosition(), gw.player.forwardDir(), audio));
        EXPECT_TRUE(gw.draggingItem);
        EXPECT_TRUE(gw.dragFromWorld);
        EXPECT_EQ(gw.dragItemType, ItemType::Tape);
        // Rotate & place on a shifted grid spot with LMB
        gw.rotateActiveItem(1);
        Vec3 newDir = normalize(Vec3{0.25f, -0.75f, -0.62f});
        EXPECT_TRUE(gw.handlePrimaryClick(gw.player.eyePosition(), newDir, audio));
        EXPECT_FALSE(gw.draggingItem);
        EXPECT_FALSE(gw.dragFromWorld);
        // Verify new placed Tape exists in worldItems at a shifted position
        bool foundMoved = false;
        for (const auto& wi : gw.worldItems) {
            if (!wi.pickedUp && wi.type == ItemType::Tape && length(wi.pos - origPos) > 0.05f) {
                foundMoved = true;
                break;
            }
        }
        EXPECT_TRUE(foundMoved);
    }

    // 4. Crouch & Q/E Corner Peek: camera shifts around corner, detectionEyePosition stays behind cover,
    //    so enemy around the corner does NOT get triggered!
    {
        GameWorld gw;
        gw.startNewRun(42ULL);
        AudioEngine audio;

        // Place player inside starter room just west of the open doorway wall corner (x=60.35, z=56.6)
        // Wall at x=61..62 is SOLID at z=56..57, doorway is at z=58!
        // Facing North (-Z, yaw=0) or East (+X, yaw=+PI/2):
        // Let's stand at (60.4, 1.0, 56.9) facing East (+X, yaw=+PI/2) so rightDir = +Z (toward open doorway z=58)!
        gw.doors[0].locked = false;
        gw.doors[0].angle = 1.6f; // Open starter exit door cleanly
        gw.player.position = {60.45f, 1.0f, 57.55f};
        gw.player.yaw = PI * 0.5f; // Looking East (+X); rightDir = (0, 0, +1) toward open doorway z=58.5!
        gw.player.pitch = 0.0f;

        // Place a patrolling robot in the corridor outside at (64.5, 1.0, 58.5) facing West toward doorway!
        gw.enemies.clear();
        Enemy bot;
        bot.pos = {64.5f, 1.0f, 58.5f};
        bot.dirX = 0; bot.dirZ = 1;
        bot.pendingDirX = 0; bot.pendingDirZ = 1;
        bot.yaw = -PI * 0.5f;
        bot.aiState = EnemyAIState::Patrol;
        bot.alerted = false;
        bot.regX = 0; bot.regZ = 0;
        gw.enemies.push_back(bot);

        // Hold E (leanInput = +1.0 -> lean right toward z=58.05) + crouch!
        PlayerInput peekCrouch;
        peekCrouch.leanInput = 1.0f;
        peekCrouch.crouch = true;

        Vec3 startPos = gw.player.position;
        for (int f = 0; f < 45; ++f) {
            gw.update(peekCrouch, false, cfg::FIXED_DT, audio);
        }

        // Verify crouch lowered height & eye Y
        EXPECT_TRUE(gw.player.crouched);
        EXPECT_NEAR(gw.player.currentHeight, cfg::PLAYER_CROUCH_HEIGHT, 0.02f);
        EXPECT_LT(gw.player.currentEyeY, 1.05f);

        // Verify camera eye shifted sideways (+Z) while body position & detectionEyePosition did NOT move laterally!
        EXPECT_GT(gw.player.eyePosition().z - gw.player.position.z, 0.35f);
        EXPECT_NEAR(gw.player.position.x, startPos.x, 0.01f);
        EXPECT_NEAR(gw.player.position.z, startPos.z, 0.01f);
        EXPECT_NEAR(gw.player.detectionEyePosition().x, gw.player.position.x, 1e-4f);
        EXPECT_NEAR(gw.player.detectionEyePosition().z, gw.player.position.z, 1e-4f);

        // Enemy must NOT trigger on the peeking player because detection collider stayed behind cover!
        ASSERT_GE(gw.enemies.size(), 1u);
        EXPECT_FALSE(gw.enemies[0].alerted);
        EXPECT_EQ(gw.enemies[0].aiState, EnemyAIState::Patrol);
    }

    // 5. Room-in-corridor overlap regression check across 6 seeds:
    //    Verify NO room door or hatch cell sits inside a non-parent corridor!
    {
        GameSettings cfg = GameSettings::loadOrCreate("mega.cfg");
        for (uint64_t seed : {101ULL, 202ULL, 303ULL, 404ULL, 505ULL, 606ULL}) {
            MegaResult res = MegaGenerator::generate(seed, cfg);
            for (const auto& hp : res.hatches) {
                // Every hatch cell is inside a 3x3 room, NEVER inside any corridor segment!
                for (const auto& c : res.corridors) {
                    int cMinX = c.alongX ? std::min(c.x0, c.x1) : c.x0;
                    int cMaxX = c.alongX ? std::max(c.x0, c.x1) : (c.x0 + c.width - 1);
                    int cMinZ = c.alongX ? c.z0 : std::min(c.z0, c.z1);
                    int cMaxZ = c.alongX ? (c.z0 + c.width - 1) : std::max(c.z0, c.z1);
                    bool insideCorridor = (hp.cellX >= cMinX && hp.cellX <= cMaxX &&
                                           hp.cellZ >= cMinZ && hp.cellZ <= cMaxZ);
                    EXPECT_FALSE(insideCorridor);
                }
            }
        }
    }
}

TEST(SewerMossAndSettingsSaveTest, SettingsPersistConfigurableMossSpawnAndKnifeScrapingWork) {
    // 1. Settings persistence across restarts (preserves custom keys & comments while updating saved preferences!)
    {
        const std::string tmpCfg = "/tmp/mega_test_persist_prefs.cfg";
        {
            std::ofstream out(tmpCfg, std::ios::trunc);
            out << "# Custom user config\n"
                << "lamp_intensity = 2.15 # keep me\n"
                << "master_volume = 1.00\n"
                << "mouse_sensitivity = 0.0020\n"
                << "fullscreen = 0\n";
        }
        GameSettings s = GameSettings::loadOrCreate(tmpCfg);
        EXPECT_NEAR(s.lampIntensity, 2.15f, 0.001f);

        s.masterVolume = 0.60f;
        s.mouseSensitivity = 0.0036f;
        s.fullscreen = true;
        s.useRandomSeed = true;
        s.fixedSeed = 987654321ULL;
        s.sewerMossSpawnChance = 0.72f;
        EXPECT_TRUE(s.saveUserPreferences(tmpCfg));

        GameSettings reloaded = GameSettings::loadOrCreate(tmpCfg);
        EXPECT_NEAR(reloaded.lampIntensity, 2.15f, 0.001f); // Custom untouched key preserved!
        EXPECT_NEAR(reloaded.masterVolume, 0.60f, 0.01f);
        EXPECT_NEAR(reloaded.mouseSensitivity, 0.0036f, 0.0001f);
        EXPECT_TRUE(reloaded.fullscreen);
        EXPECT_TRUE(reloaded.useRandomSeed);
        EXPECT_EQ(reloaded.fixedSeed, 987654321ULL);
        EXPECT_NEAR(reloaded.sewerMossSpawnChance, 0.72f, 0.01f);
        std::remove(tmpCfg.c_str());
    }

    // 2. Configurable Sewer Wall Moss spawn frequency (0% vs 25% vs 100%)
    {
        GameSettings sZero;
        sZero.sewerMossSpawnChance = 0.0f;
        MegaResult rZero = MegaGenerator::generate(303ULL, sZero);
        EXPECT_EQ(rZero.mossPatches.size(), 0u);

        GameSettings sLow;
        sLow.sewerMossSpawnChance = 0.25f;
        MegaResult rLow = MegaGenerator::generate(303ULL, sLow);
        EXPECT_GT(rLow.mossPatches.size(), 0u);

        GameSettings sFull;
        sFull.sewerMossSpawnChance = 1.0f;
        MegaResult rFull = MegaGenerator::generate(303ULL, sFull);
        EXPECT_GT(rFull.mossPatches.size(), rLow.mossPatches.size());
    }

    // 3. ItemType::Moss is 2x1x2, requires a Knife to scrape, spawns falling chunks & 3D particles on Hold-LMB,
    //    and adds 2x1x2 Moss into the backpack when fully scraped!
    {
        Int3 mossSz = itemBaseGridSize(ItemType::Moss);
        EXPECT_EQ(mossSz.x, 2);
        EXPECT_EQ(mossSz.y, 1);
        EXPECT_EQ(mossSz.z, 2);

        GameWorld gw;
        gw.settings.sewerMossSpawnChance = 0.85f;
        gw.startNewRun(303ULL);
        ASSERT_GT(gw.mossPatches.size(), 0u);
        AudioEngine audio;
        PlayerInput idle;

        // Stand in front of the first sewer moss patch looking straight at it
        const auto& mp = gw.mossPatches[0];
        Vec3 outN{static_cast<float>(mp.normalX), 0.0f, static_cast<float>(mp.normalZ)};
        gw.player.position = {
            mp.pos.x + outN.x * 1.15f,
            mp.pos.y - cfg::PLAYER_EYE_Y,
            mp.pos.z + outN.z * 1.15f
        };
        gw.player.yaw = std::atan2(-outN.x, outN.z);
        gw.player.pitch = 0.0f;
        gw.backpack.clear();
        gw.hasHeldItem = false;

        // Without a Knife -> cannot open MossMinigame!
        gw.updateHover();
        ASSERT_EQ(gw.hoveredMossIdx, 0);
        EXPECT_TRUE(gw.beginInteract(audio));
        EXPECT_FALSE(gw.mossMinigame.active);

        // Equip a Knife in hand -> interacting opens MossMinigame!
        gw.hasHeldItem = true;
        gw.heldItemType = ItemType::Knife;
        EXPECT_TRUE(gw.beginInteract(audio));
        ASSERT_TRUE(gw.mossMinigame.active);
        int initCells = gw.mossMinigame.remainingMossCells;
        ASSERT_GT(initCells, 200);

        // Moving mouse WITHOUT holding LMB does NOT scrape any moss!
        gw.mossMinigame.scrapingHeld = false;
        gw.mossMinigame.handleMouseMove(-120.0f, -80.0f);
        for (int f = 0; f < 15; ++f) gw.update(idle, false, cfg::FIXED_DT, audio);
        EXPECT_EQ(gw.mossMinigame.remainingMossCells, initCells);

        // Hold LMB and sweep the knife methodically in horizontal passes across [0.05..0.95] x [0.05..0.95]
        gw.mossMinigame.scrapingHeld = true;
        gw.particles.clear();
        bool saw2DChunks = false;
        bool saw3DParticles = false;

        for (int row = 0; row <= 8 && gw.mossMinigame.active; ++row) {
            float ty = 0.08f + row * 0.105f;
            float txStart = (row % 2 == 0) ? 0.05f : 0.95f;
            float txEnd   = (row % 2 == 0) ? 0.95f : 0.05f;
            gw.mossMinigame.targetX = txStart;
            gw.mossMinigame.targetY = ty;
            for (int f = 0; f < 25 && gw.mossMinigame.active; ++f) {
                gw.update(idle, false, cfg::FIXED_DT, audio);
                if (!gw.mossMinigame.chunks.empty()) saw2DChunks = true;
                if (!gw.particles.empty()) saw3DParticles = true;
            }
            gw.mossMinigame.targetX = txEnd;
            gw.mossMinigame.targetY = ty;
            for (int f = 0; f < 45 && gw.mossMinigame.active; ++f) {
                gw.update(idle, false, cfg::FIXED_DT, audio);
                if (!gw.mossMinigame.chunks.empty()) saw2DChunks = true;
                if (!gw.particles.empty()) saw3DParticles = true;
            }
        }
        // Allow brief finishing crumble timer (0.28s) to complete
        for (int f = 0; f < 30 && gw.mossMinigame.active; ++f) {
            gw.update(idle, false, cfg::FIXED_DT, audio);
        }

        EXPECT_TRUE(saw2DChunks);
        EXPECT_TRUE(saw3DParticles);
        EXPECT_FALSE(gw.mossMinigame.active);
        EXPECT_TRUE(gw.mossPatches[0].scraped);
        EXPECT_EQ(gw.backpack.countType(ItemType::Moss), 1);
    }
}

TEST(ObjModelAndCreatureScaleTest, LoadsHornedCreatureObjAtExactFiveCmPerGridCellScale) {
    ObjModelData model;
    ASSERT_TRUE(ObjLoader::loadFromFile("assets/models/horned_rat.obj", model));

    // Crisp flat-shaded low-poly faceted mesh (~600 triangles with materials, flat normals & UVs)
    EXPECT_GE(model.triangleCount(), 300u);
    EXPECT_LE(model.triangleCount(), 1500u);
    EXPECT_GE(model.vertices.size(), 900u);

    // Verify 1 notebook grid square = 5 cm (0.05 m) scale:
    // - Paws sit cleanly on y = 0.00 m
    // - Height to antler tips (~9.3 squares) = ~0.46 m
    // - Total nose+whiskers to curled tail tip (~21.6 squares) = ~1.08 m
    // - Lateral span across ears/haunches (~4.6 squares) = ~0.23 m
    Vec3 sz = model.size();
    EXPECT_NEAR(model.bounds.min.y, 0.0f, 0.005f);
    EXPECT_NEAR(sz.y, 0.464f, 0.04f);
    EXPECT_NEAR(sz.z, 1.081f, 0.08f);
    EXPECT_GT(sz.x, 0.18f);
    EXPECT_LT(sz.x, 0.35f);

    // Verify GameWorld spawns observable creature in Starter Room + burrows in BOTH biomes
    GameWorld gw;
    gw.startNewRun(303ULL);
    EXPECT_GE(gw.creatures.size(), 2u);
    std::vector<Mat4> mats;
    gw.gatherCreatureTransforms(mats);
    EXPECT_EQ(mats.size(), gw.creatures.size());
}

TEST(RatBurrowEcologyTest, DualBiomeBurrowsSoundStealthFleeHideRespawnBackSlotAndButcherWork) {
    // 1. Configurable burrow spawn chance & maxRatsPerBurrow in BOTH Utility Complex (y=1) and Sewer (y=-5)
    {
        GameSettings sZero;
        sZero.ratBurrowSpawnChance = 0.0f;
        MegaResult rZero = MegaGenerator::generate(303ULL, sZero);
        EXPECT_EQ(rZero.ratBurrows.size(), 0u);

        GameWorld gwLow;
        gwLow.settings.ratBurrowSpawnChance = 0.55f;
        gwLow.settings.maxRatsPerBurrow = 1;
        gwLow.startNewRun(303ULL);
        int upperBurrows = 0, sewerBurrows = 0;
        for (const auto& b : gwLow.map.ratBurrows) {
            if (b.floorY > 0.0f) upperBurrows++;
            else sewerBurrows++;
        }
        EXPECT_GT(upperBurrows, 0);
        EXPECT_GT(sewerBurrows, 0);

        GameWorld gwMulti;
        gwMulti.settings.ratBurrowSpawnChance = 0.55f;
        gwMulti.settings.maxRatsPerBurrow = 3;
        gwMulti.startNewRun(303ULL);
        EXPECT_GE(gwMulti.creatures.size(), gwLow.creatures.size() * 2);
    }

    // 2. Sound detection (uncrouched vs silent crouch), fleeing, hiding in burrow, and re-emerging
    {
        GameWorld gw;
        gw.settings.ratHideDuration = 1.5f;
        gw.startNewRun(303ULL);
        AudioEngine audio;
        ASSERT_GT(gw.map.ratBurrows.size(), 0u);

        // Find a burrow in Utility Complex (y=1)
        int bIdx = -1;
        for (size_t i = 0; i < gw.map.ratBurrows.size(); ++i) {
            if (gw.map.ratBurrows[i].floorY > 0.0f) { bIdx = static_cast<int>(i); break; }
        }
        ASSERT_GE(bIdx, 0);
        const auto& br = gw.map.ratBurrows[bIdx];

        gw.creatures.clear();
        WorldCreature rat;
        rat.pos = {br.pos.x + br.normalX * 2.2f, br.floorY, br.pos.z + br.normalZ * 2.2f};
        rat.floorY = br.floorY;
        rat.burrowIdx = bIdx;
        rat.state = RatState::Roaming;
        gw.creatures.push_back(rat);

        // Place player out of direct LOS (around starter room wall, or crouched nearby with godInvisible=false)
        // First test: crouched movement makes ZERO noise (playerNoiseRadius == 0)
        gw.player.position = {58.0f, 1.0f, 58.0f};
        gw.player.grounded = true;
        PlayerInput crouchWalk;
        crouchWalk.crouch = true;
        crouchWalk.moveForward = 1.0f;
        for (int f = 0; f < 10; ++f) gw.update(crouchWalk, false, cfg::FIXED_DT, audio);
        EXPECT_NEAR(gw.playerNoiseRadius, 0.0f, 1e-4f);

        // Uncrouched walking along the corridor emits sound (playerNoiseRadius > 10m) and triggers nearby rat to flee & hide!
        float tangX = -static_cast<float>(br.normalZ);
        float tangZ = static_cast<float>(br.normalX);
        float pOffAlong = 2.6f;
        if (gw.map.world.getBlock(static_cast<int>(std::floor(br.pos.x + br.normalX * 1.1f + tangX * pOffAlong)), 1,
                                   static_cast<int>(std::floor(br.pos.z + br.normalZ * 1.1f + tangZ * pOffAlong))) != BlockType::Air) {
            pOffAlong = -2.6f;
        }
        gw.player.position = {
            br.pos.x + br.normalX * 1.1f + tangX * pOffAlong,
            1.0f,
            br.pos.z + br.normalZ * 1.1f + tangZ * pOffAlong
        };
        gw.player.yaw = std::atan2(-tangX * (pOffAlong > 0 ? 1.0f : -1.0f),
                                   tangZ * (pOffAlong > 0 ? 1.0f : -1.0f));
        gw.player.grounded = true;
        PlayerInput standWalk;
        standWalk.moveForward = 1.0f;
        bool sawFlee = false;
        bool sawHide = false;
        for (int f = 0; f < 120; ++f) {
            gw.update(standWalk, false, cfg::FIXED_DT, audio);
            if (gw.creatures[0].state == RatState::Fleeing) sawFlee = true;
            if (gw.creatures[0].state == RatState::InsideBurrow) { sawHide = true; break; }
            if (f >= 4) standWalk.moveForward = 0.0f; // Stand still after emitting noise so rat can reach burrow
        }
        EXPECT_TRUE(sawFlee);
        EXPECT_TRUE(sawHide);

        // After ratHideDuration (1.5s), rat emerges back out to Roaming!
        gw.player.position = {58.0f, 1.0f, 58.0f};
        PlayerInput idle;
        for (int f = 0; f < 110; ++f) gw.update(idle, false, cfg::FIXED_DT, audio);
        EXPECT_EQ(gw.creatures[0].state, RatState::Roaming);
    }

    // 3. Killing a rat, respawning from burrow, attaching RatCarcass (4x20x2) to rear backpack slot,
    //    and butchering a rat with a Knife to obtain 3x RatMeat (3x2x2)!
    {
        Int3 carcassSz = itemBaseGridSize(ItemType::RatCarcass);
        EXPECT_EQ(carcassSz.x, 4);
        EXPECT_EQ(carcassSz.y, 20);
        EXPECT_EQ(carcassSz.z, 2);
        EXPECT_TRUE(Backpack3D::isEligibleForBackSlot(ItemType::RatCarcass, {}));

        Int3 meatSz = itemBaseGridSize(ItemType::RatMeat);
        EXPECT_EQ(meatSz.x, 3);
        EXPECT_EQ(meatSz.y, 2);
        EXPECT_EQ(meatSz.z, 2);

        GameWorld gw;
        gw.settings.ratRespawnTime = 2.0f;
        gw.startNewRun(303ULL);
        AudioEngine audio;
        PlayerInput idle;

        ASSERT_GE(gw.map.ratBurrows.size(), 1u);
        gw.creatures.clear();
        WorldCreature targetRat;
        targetRat.pos = {58.0f, 1.0f, 57.0f};
        targetRat.floorY = 1.0f;
        targetRat.burrowIdx = 0;
        targetRat.state = RatState::Roaming;
        gw.creatures.push_back(targetRat);

        // Kill rat with a Knife strike
        gw.player.position = {58.0f, 1.0f, 58.0f};
        gw.player.yaw = 0.0f; // Facing -Z toward (58, 1, 57)
        gw.player.pitch = -0.96f; // Aims directly from eyeY=2.56 at rat body (y ~ 1.14, dz = 1.0)
        gw.hasHeldItem = true;
        gw.heldItemType = ItemType::Knife;
        EXPECT_TRUE(gw.performMeleeAttack(audio));
        EXPECT_EQ(gw.creatures[0].state, RatState::Dead);
        EXPECT_EQ(gw.burrowRespawns.size(), 1u);

        // Strap dead rat carcass onto rear 2x30x6 backpack slot!
        gw.backpack.clear();
        gw.updateHover();
        ASSERT_EQ(gw.hoveredCreatureIdx, 0);
        EXPECT_TRUE(gw.beginInteract(audio, true)); // F -> strap carcass on rear of backpack
        EXPECT_TRUE(gw.creatures[0].harvested);
        EXPECT_EQ(gw.backpack.countType(ItemType::RatCarcass), 1);
        ASSERT_EQ(gw.backpack.items.size(), 1u);
        EXPECT_TRUE(gw.backpack.items[0].inBackSlot);

        // Verify burrow respawns a fresh rat after ratRespawnTime (2.0s)
        for (int f = 0; f < 135; ++f) gw.update(idle, false, cfg::FIXED_DT, audio);
        EXPECT_EQ(gw.burrowRespawns.size(), 0u);
        bool foundRespawned = false;
        for (const auto& cr : gw.creatures) {
            if (!cr.harvested && cr.state != RatState::Dead && cr.burrowIdx == 0) {
                foundRespawned = true;
                break;
            }
        }
        EXPECT_TRUE(foundRespawned);

        // Butcher a dead rat with Knife -> minigame yields 3x 3x2x2 RatMeat!
        WorldCreature deadRat2;
        deadRat2.pos = {58.0f, 1.0f, 57.0f};
        deadRat2.floorY = 1.0f;
        deadRat2.state = RatState::Dead;
        gw.creatures.push_back(deadRat2);
        gw.backpack.clear();
        gw.player.position = {58.0f, 1.0f, 58.0f};
        gw.player.yaw = 0.0f;
        gw.player.pitch = -0.96f;
        gw.hasHeldItem = true;
        gw.heldItemType = ItemType::Knife;
        gw.updateHover();
        ASSERT_GE(gw.hoveredCreatureIdx, 0);
        EXPECT_TRUE(gw.beginInteract(audio, false)); // LMB with Knife -> ButcherRat minigame!
        ASSERT_TRUE(gw.mossMinigame.active);
        ASSERT_EQ(gw.mossMinigame.mode, ScrapeMode::ButcherRat);

        gw.mossMinigame.scrapingHeld = true;
        for (int row = 0; row <= 8 && gw.mossMinigame.active; ++row) {
            float ty = 0.12f + row * 0.095f;
            gw.mossMinigame.targetX = (row % 2 == 0) ? 0.10f : 0.90f;
            gw.mossMinigame.targetY = ty;
            for (int f = 0; f < 22 && gw.mossMinigame.active; ++f) gw.update(idle, false, cfg::FIXED_DT, audio);
            gw.mossMinigame.targetX = (row % 2 == 0) ? 0.90f : 0.10f;
            gw.mossMinigame.targetY = ty;
            for (int f = 0; f < 40 && gw.mossMinigame.active; ++f) gw.update(idle, false, cfg::FIXED_DT, audio);
        }
        for (int f = 0; f < 30 && gw.mossMinigame.active; ++f) gw.update(idle, false, cfg::FIXED_DT, audio);

        EXPECT_FALSE(gw.mossMinigame.active);
        EXPECT_EQ(gw.backpack.countType(ItemType::RatMeat), 3);
    }
}

TEST(OptimizationAndFrustumCullingTest, RatAi100mCutoffAndCameraFrustumCulling) {
    // 1. Verify Gribb-Hartmann Frustum plane extraction & sphere/AABB culling
    {
        float aspect = static_cast<float>(cfg::RETRO_WIDTH) / static_cast<float>(cfg::RETRO_HEIGHT);
        Mat4 proj = Mat4::perspective(radians(cfg::FOV_DEGREES), aspect, cfg::NEAR_PLANE, cfg::FAR_PLANE);
        // Camera at (0, 2, 0) looking straight along -Z
        Mat4 view = Mat4::lookAt({0.0f, 2.0f, 0.0f}, {0.0f, 2.0f, -10.0f}, {0.0f, 1.0f, 0.0f});
        Frustum f = Frustum::fromMatrix(proj * view);

        // Directly in front inside FOV -> visible
        EXPECT_TRUE(f.intersectsSphere({0.0f, 2.0f, -15.0f}, 0.5f));
        EXPECT_TRUE(f.intersectsAABB({{-1.0f, 1.0f, -20.0f}, {1.0f, 3.0f, -18.0f}}));

        // Behind camera (+Z) -> culled
        EXPECT_FALSE(f.intersectsSphere({0.0f, 2.0f, 8.0f}, 0.8f));
        EXPECT_FALSE(f.intersectsAABB({{-2.0f, 0.0f, 4.0f}, {2.0f, 4.0f, 12.0f}}));

        // Far outside left/right FOV at z = -10 -> culled
        EXPECT_FALSE(f.intersectsSphere({40.0f, 2.0f, -10.0f}, 1.0f));
        EXPECT_FALSE(f.intersectsSphere({-40.0f, 2.0f, -10.0f}, 1.0f));

        // Beyond FAR_PLANE (140m) -> culled
        EXPECT_FALSE(f.intersectsSphere({0.0f, 2.0f, -165.0f}, 1.0f));
    }

    // 2. Verify Rat AI sleeps ONLY beyond 100m (active at 80m, asleep at 115m)
    //    AND entity gatherers cull off-screen creatures, robots, doors, items, moss & particles!
    {
        GameWorld gw;
        gw.startNewRun(404ULL);
        AudioEngine audio;
        PlayerInput idle;

        gw.player.position = {58.0f, 1.0f, 58.0f};
        gw.player.yaw = 0.0f;   // Looking along -Z
        gw.player.pitch = 0.0f;

        // Carve walkable floor tiles at z = -22 (80m in front) and z = -57 (115m in front)
        for (int z : {-22, -23, -21, -57, -58, -56}) {
            for (int x = 56; x <= 60; ++x) {
                gw.map.world.setBlock(x, 0, z, BlockType::Concrete);
                gw.map.world.setBlock(x, 1, z, BlockType::Air);
                gw.map.world.setBlock(x, 2, z, BlockType::Air);
            }
        }

        gw.creatures.clear();
        WorldCreature activeRat80m;
        activeRat80m.pos = {58.5f, 1.0f, -22.0f}; // Distance = 80.0m (< 100m -> MUST update!)
        activeRat80m.floorY = 1.0f;
        activeRat80m.state = RatState::Roaming;
        activeRat80m.wanderDirX = 0.0f;
        activeRat80m.wanderDirZ = -1.0f;
        activeRat80m.wanderTimer = 5.0f;
        gw.creatures.push_back(activeRat80m);

        WorldCreature sleepingRat115m;
        sleepingRat115m.pos = {58.5f, 1.0f, -57.0f}; // Distance = 115.0m (> 100m -> MUST sleep!)
        sleepingRat115m.floorY = 1.0f;
        sleepingRat115m.state = RatState::Roaming;
        sleepingRat115m.wanderDirX = 0.0f;
        sleepingRat115m.wanderDirZ = -1.0f;
        sleepingRat115m.wanderTimer = 5.0f;
        gw.creatures.push_back(sleepingRat115m);

        WorldCreature behindRat;
        behindRat.pos = {58.5f, 1.0f, 70.0f}; // 12m behind camera (+Z) -> culled from GPU!
        behindRat.floorY = 1.0f;
        behindRat.state = RatState::Roaming;
        behindRat.wanderTimer = 5.0f;
        gw.creatures.push_back(behindRat);

        float startZ80 = gw.creatures[0].pos.z;
        float startZ115 = gw.creatures[1].pos.z;
        for (int f = 0; f < 10; ++f) {
            gw.update(idle, false, cfg::FIXED_DT, audio);
        }
        // 80m rat moved (< 100m cutoff), while 115m rat stayed completely asleep!
        EXPECT_NE(gw.creatures[0].pos.z, startZ80);
        EXPECT_FLOAT_EQ(gw.creatures[1].pos.z, startZ115);

        // Verify Frustum Culling filters out entities behind camera & beyond far plane
        float aspect = static_cast<float>(cfg::RETRO_WIDTH) / static_cast<float>(cfg::RETRO_HEIGHT);
        Mat4 proj = Mat4::perspective(radians(cfg::FOV_DEGREES), aspect, cfg::NEAR_PLANE, cfg::FAR_PLANE);
        Frustum camFrustum = Frustum::fromMatrix(proj * gw.player.viewMatrix());

        std::vector<Mat4> visCreatures;
        gw.gatherCreatureTransforms(visCreatures, &camFrustum);
        // activeRat80m (80m ahead) + sleepingRat115m (115m ahead, < 140m FAR_PLANE) are in front; behindRat (behind camera) is culled!
        EXPECT_EQ(visCreatures.size(), 2u);

        // Robots: one in front (z = 48), one behind camera (z = 75)
        gw.enemies.clear();
        Enemy frontBot; frontBot.pos = {58.0f, 1.0f, 48.0f}; frontBot.alive = true;
        Enemy backBot;  backBot.pos  = {58.0f, 1.0f, 75.0f}; backBot.alive  = true;
        gw.enemies.push_back(frontBot);
        gw.enemies.push_back(backBot);
        std::vector<RobotRenderState> visBots;
        gw.gatherRobots(visBots, &camFrustum);
        EXPECT_EQ(visBots.size(), 1u);

        // World items & particles: front kept, behind culled
        gw.worldItems.clear();
        gw.worldItems.push_back({{58.0f, 1.0f, 52.0f}, ItemType::Battery, false, 0, 0});
        gw.worldItems.push_back({{58.0f, 1.0f, 72.0f}, ItemType::Battery, false, 0, 0});
        std::vector<DoorRenderState> visDoors;
        std::vector<ItemRenderState> visItems;
        std::vector<MossRenderState> visMoss;
        gw.hoveredItemIdx = -1;
        gw.gatherInteractables(visDoors, visItems, &visMoss, &camFrustum);
        EXPECT_EQ(visItems.size(), 1u);

        gw.particles.clear();
        gw.particles.push_back({{58.0f, 1.8f, 52.0f}, {}, 1.0f, {1, 1, 1}, 0.1f});
        gw.particles.push_back({{58.0f, 1.8f, 72.0f}, {}, 1.0f, {1, 1, 1}, 0.1f});
        std::vector<BillboardInstance> visSprites;
        gw.gatherBillboards(visSprites, 0.0f, &camFrustum);
        EXPECT_EQ(visSprites.size(), 1u);

        // Verify Voxel Wall Occlusion + Vertical Slab Culling (occludeWalls = true):
        // activeRat80m at z=-22 is inside the camera frustum, but hidden behind the starter room wall at z=54!
        // Adding a visible rat inside the starter room at z=55.5 keeps 1 visible rat while culling the occluded ones.
        WorldCreature inRoomRat;
        inRoomRat.pos = {58.0f, 1.0f, 55.5f};
        inRoomRat.floorY = 1.0f;
        inRoomRat.state = RatState::Roaming;
        gw.creatures.push_back(inRoomRat);

        WorldCreature sewerUnderFloorRat;
        sewerUnderFloorRat.pos = {58.0f, -5.0f, 55.5f}; // Sealed below concrete floor slab!
        sewerUnderFloorRat.floorY = -5.0f;
        sewerUnderFloorRat.state = RatState::Roaming;
        gw.creatures.push_back(sewerUnderFloorRat);

        std::vector<Mat4> unoccludedCreatures;
        gw.gatherCreatureTransforms(unoccludedCreatures, &camFrustum, true);
        EXPECT_EQ(unoccludedCreatures.size(), 1u);
    }
}

TEST(RatRagdollAndProceduralAnimTest, RagdollPhysicsProceduralGaitsObjectCollisionsAndGuineaPigAudio) {
    // 1. Verify all 4 procedural animation patterns produce distinct articulated 7-bone poses
    {
        WorldCreature rat;
        rat.pos = {58.0f, 1.0f, 57.0f};
        rat.yaw = 0.0f;
        rat.animTime = 0.7f;
        rat.gaitPhase = 1.2f;

        std::array<Mat4, RAT_BONE_COUNT> roamBones{}, fleeBones{}, emergeBones{}, enterBones{};

        rat.state = RatState::Roaming;
        rat.speed = 0.65f;
        rat.computeBoneMatrices(roamBones);

        rat.state = RatState::Fleeing;
        rat.speed = 3.65f;
        rat.computeBoneMatrices(fleeBones);

        rat.state = RatState::Emerging;
        rat.stateTimer = 0.10f;
        rat.computeBoneMatrices(emergeBones);

        rat.state = RatState::EnteringBurrow;
        rat.stateTimer = 0.12f;
        rat.computeBoneMatrices(enterBones);

        auto matDiff = [](const Mat4& a, const Mat4& b) {
            float sum = 0.0f;
            for (int i = 0; i < 16; ++i) sum += std::abs(a.m[i] - b.m[i]);
            return sum;
        };

        // Diagonal trot vs bounding gallop vs emerging vs entering burrow must all differ
        EXPECT_GT(matDiff(roamBones[5], fleeBones[5]), 0.05f);
        EXPECT_GT(matDiff(roamBones[0], emergeBones[0]), 0.05f);
        EXPECT_GT(matDiff(emergeBones[0], enterBones[0]), 0.05f);
        EXPECT_GT(matDiff(fleeBones[4], enterBones[4]), 0.05f);
    }

    // 1b. Rain World-style marker kinematics & 4-paw stepping + furniture/item obstacle bypass (zero getting stuck!)
    {
        GameWorld gw;
        gw.startNewRun(303ULL);
        AudioEngine audio;
        PlayerInput idle;
        gw.godInvisible = true;

        // Place a rat in the starter room facing a solid crate blocking its straight path to a burrow
        gw.creatures.clear();
        WorldCreature rat;
        rat.pos = {58.0f, 1.0f, 59.0f};
        rat.floorY = 1.0f;
        rat.yaw = 0.0f; // Facing -Z (actually +Z is yaw=0, let's set wanderDirZ = -1)
        rat.state = RatState::Roaming;
        rat.wanderDirX = 0.0f;
        rat.wanderDirZ = -1.0f;
        rat.wanderTimer = 10.0f;
        gw.creatures.push_back(rat);

        // Put a crate directly ahead at z in [57.8, 58.4], x in [57.6, 58.4], and a floor item nearby
        gw.map.world.addProp({{57.6f, 1.0f, 57.8f}, {58.4f, 1.7f, 58.4f}}, BlockType::HazardStripe, true, false, false, 0, 0);
        gw.worldItems.push_back({{58.6f, 1.0f, 58.2f}, ItemType::Battery, false, 0, 0});

        bool sawPawStep = false;
        bool sawSteerAround = false;
        for (int f = 0; f < 210; ++f) {
            gw.update(idle, false, cfg::FIXED_DT, audio);
            const auto& r = gw.creatures[0];
            for (int k = 0; k < 4; ++k) {
                if (r.paws[k].stepping) sawPawStep = true;
            }
            if (std::abs(r.pos.x - 58.0f) > 0.25f) sawSteerAround = true;
        }
        EXPECT_TRUE(gw.creatures[0].markersInitialized);
        EXPECT_TRUE(sawPawStep);
        EXPECT_TRUE(sawSteerAround);
        // Rat must keep moving past the obstacle rather than getting stuck at z ~ 58.55
        EXPECT_LT(gw.creatures[0].pos.z, 58.4f);
    }

    // 1c. Max turn-rate clamp & symmetric front paws in horned_rat.obj
    {
        ObjModelData ratModel;
        ASSERT_TRUE(ObjLoader::loadFromFile("assets/models/horned_rat.obj", ratModel));
        int flCount = 0, frCount = 0;
        float flMinY = 1e9f, frMinY = 1e9f;
        for (const auto& v : ratModel.vertices) {
            if (v.y < 0.09f && v.z > 0.08f) {
                if (v.x > 0.0f) { flCount++; flMinY = std::min(flMinY, v.y); }
                else            { frCount++; frMinY = std::min(frMinY, v.y); }
            }
        }
        EXPECT_GT(flCount, 0);
        EXPECT_EQ(flCount, frCount);
        EXPECT_NEAR(flMinY, frMinY, 0.005f);

        GameWorld gw;
        gw.startNewRun(303ULL);
        AudioEngine audio;
        PlayerInput idle;
        gw.godInvisible = true;
        gw.creatures.clear();
        WorldCreature rat;
        rat.pos = {58.0f, 1.0f, 58.0f};
        rat.floorY = 1.0f;
        rat.yaw = 0.0f; // Facing +Z
        rat.state = RatState::Fleeing;
        gw.creatures.push_back(rat);
        gw.player.position = {58.0f, 1.0f, 59.0f}; // Player directly ahead -> forces 180-deg reversal!

        for (int f = 0; f < 10; ++f) {
            float prevY = gw.creatures[0].yaw;
            gw.update(idle, false, cfg::FIXED_DT, audio);
            float dYaw = gw.creatures[0].yaw - prevY;
            while (dYaw > PI) dYaw -= 2.0f * PI;
            while (dYaw < -PI) dYaw += 2.0f * PI;
            EXPECT_LE(std::abs(dYaw), 8.5f * cfg::FIXED_DT + 1e-4f);
            EXPECT_LE(std::abs(gw.creatures[0].turnRate), 8.5f + 1e-4f);
        }
    }

    // 2. Verify Ragdoll activation on death, physical collision with a crate PropBox, and settling
    {
        GameWorld gw;
        gw.startNewRun(303ULL);
        AudioEngine audio;
        PlayerInput idle;

        gw.creatures.clear();
        WorldCreature rat;
        rat.pos = {58.0f, 1.0f, 57.0f};
        rat.floorY = 1.0f;
        rat.yaw = 0.0f;
        rat.state = RatState::Roaming;
        gw.creatures.push_back(rat);

        // Place a solid crate right behind/north of the rat at z in [55.5, 56.3]
        gw.map.world.addProp({{57.2f, 1.0f, 55.5f}, {58.8f, 1.8f, 56.3f}}, BlockType::HazardStripe, true, false, false, 0, 0);

        // Kill rat with Bolter gunshot from z=58.5 aiming -Z toward rat
        gw.player.position = {58.0f, 1.0f, 58.5f};
        gw.player.yaw = 0.0f;
        gw.player.pitch = -0.82f;
        gw.weapon = WeaponType::Bolter;
        gw.ammo = 10;
        gw.fireWeapon(audio);

        ASSERT_EQ(gw.creatures[0].state, RatState::Dead);
        ASSERT_TRUE(gw.creatures[0].ragdoll.active);
        EXPECT_FALSE(gw.creatures[0].ragdoll.settled);

        for (int f = 0; f < 120; ++f) {
            gw.update(idle, false, cfg::FIXED_DT, audio);
        }
        EXPECT_TRUE(gw.creatures[0].ragdoll.settled);
        // Every ragdoll node should remain above the floor (y >= 1.0) and not penetrate inside the crate's 3D volume
        for (const auto& n : gw.creatures[0].ragdoll.nodes) {
            EXPECT_GE(n.pos.y, 1.0f);
            bool insideCrate3D = (n.pos.x > 57.25f && n.pos.x < 58.75f &&
                                  n.pos.y < 1.75f &&
                                  n.pos.z > 55.55f && n.pos.z < 56.25f);
            EXPECT_FALSE(insideCrate3D);
        }

        // Skinned gather should produce 7 bone matrices for the settled ragdoll
        std::vector<CreatureRenderInstance> skinned;
        gw.gatherCreatureSkinnedTransforms(skinned);
        ASSERT_EQ(skinned.size(), 1u);
    }

    // 3. Live rat physical interactions: PropBox avoidance & swinging HingeDoor knock/startle
    {
        GameWorld gw;
        gw.startNewRun(303ULL);
        AudioEngine audio;
        PlayerInput idle;
        gw.godInvisible = true;

        gw.creatures.clear();
        WorldCreature rat;
        rat.pos = {58.0f, 1.0f, 57.0f};
        rat.floorY = 1.0f;
        rat.state = RatState::Roaming;
        rat.wanderDirX = 0.0f;
        rat.wanderDirZ = -1.0f;
        rat.wanderTimer = 5.0f;
        gw.creatures.push_back(rat);

        // Place a swinging door right in front of the rat and swing it into the rat
        HingeDoor d;
        d.hingePos = {57.5f, 1.0f, 56.8f};
        d.width = 1.0f;
        d.height = 2.0f;
        d.thickness = 0.10f;
        d.closedYaw = 0.0f;
        d.angle = 0.05f;
        d.angularVel = 2.2f; // Swinging fast into the rat!
        gw.doors.push_back(d);

        for (int f = 0; f < 10; ++f) {
            gw.update(idle, false, cfg::FIXED_DT, audio);
        }
        EXPECT_EQ(gw.creatures[0].state, RatState::Fleeing);
    }

        // 4. Guinea pig-like audio synthesis produces non-zero bounded waveforms for all 4 calls
    {
        AudioEngine audio;
        audio.enableHeadlessForTest();
        audio.applySettings(GameSettings{});
        for (SoundId sid : {SoundId::RatWheek, SoundId::RatPurr, SoundId::RatChirp, SoundId::RatSqueal}) {
            audio.play(sid, 0.9f, 0.5f, 0.5f);
            std::vector<float> buf(2048 * 2, 0.0f);
            audio.renderSamples(buf.data(), 2048);
            float peak = 0.0f;
            for (float s : buf) {
                EXPECT_TRUE(std::isfinite(s));
                peak = std::max(peak, std::abs(s));
            }
            EXPECT_GT(peak, 0.01f);
            EXPECT_LE(peak, 1.0f);
        }
    }
}

TEST(PlayerExplorerModelAndAnimTest, FacetedAssetBoundsNormalsSymmetryAndProceduralIKAnimations) {
    // 1. Validate assets/models/player_explorer.obj + .mtl geometry, materials, outward CCW normals & 5cm grid bounds
    {
        ObjModelData playerModel;
        ASSERT_TRUE(ObjLoader::loadFromFile("assets/models/player_explorer.obj", playerModel));
        EXPECT_EQ(playerModel.triangleCount(), 1136u);
        EXPECT_EQ(playerModel.vertices.size(), 1136u * 3u);

        // Grounded at y = 0.00m and exact 5cm cell dimensions: 0.55m x 1.75m x 0.30m (11 x 35 x 6 cells)
        EXPECT_NEAR(playerModel.bounds.min.y, 0.0f, 1e-4f);
        EXPECT_NEAR(playerModel.bounds.max.y, cfg::PLAYER_HEIGHT, 1e-4f);
        Vec3 sz = playerModel.size();
        EXPECT_NEAR(sz.x, 0.55f, 1e-3f);
        EXPECT_NEAR(sz.y, 1.75f, 1e-3f);
        EXPECT_NEAR(sz.z, 0.30f, 1e-3f);

        int emissiveCatchlightVerts = 0;
        int glossyGoggleVerts = 0;
        int leftBootVerts = 0, rightBootVerts = 0;
        float leftBootMinY = 1e9f, rightBootMinY = 1e9f;

        for (const auto& v : playerModel.vertices) {
            EXPECT_GT(v.spec, 0.05f);
            if (v.emissive > 0.5f) emissiveCatchlightVerts++;
            if (v.spec > 0.80f && v.emissive < 0.5f) glossyGoggleVerts++;
            if (v.y < 0.14f) {
                if (v.x > 0.0f) { leftBootVerts++; leftBootMinY = std::min(leftBootMinY, v.y); }
                else if (v.x < 0.0f) { rightBootVerts++; rightBootMinY = std::min(rightBootMinY, v.y); }
            }
        }
        EXPECT_GT(emissiveCatchlightVerts, 0);
        EXPECT_GT(glossyGoggleVerts, 0);
        EXPECT_GT(leftBootVerts, 0);
        EXPECT_EQ(leftBootVerts, rightBootVerts);
        EXPECT_NEAR(leftBootMinY, 0.0f, 1e-4f);
        EXPECT_NEAR(rightBootMinY, 0.0f, 1e-4f);

        // Verify every triangle winding matches its flat outward normal ((v1-v0)x(v2-v0) . vn > 0)
        for (size_t i = 0; i + 2 < playerModel.indices.size(); i += 3) {
            const auto& a = playerModel.vertices[playerModel.indices[i]];
            const auto& b = playerModel.vertices[playerModel.indices[i + 1]];
            const auto& c = playerModel.vertices[playerModel.indices[i + 2]];
            Vec3 p0{a.x, a.y, a.z}, p1{b.x, b.y, b.z}, p2{c.x, c.y, c.z};
            Vec3 geoN = cross(p1 - p0, p2 - p0);
            Vec3 vn{a.nx, a.ny, a.nz};
            EXPECT_GT(dot(geoN, vn), 1e-8f);
        }
    }

    // 2. Verify procedural locomotion states (Idle, Walk, Sprint, Crouch, Jump/Landing, Lean, Held/Door IK)
    //    and exact 2-bone analytical IK joint continuity
    {
        GameWorld gw;
        gw.startNewRun(303ULL);
        AudioEngine audio;
        gw.player.position = {58.0f, 1.0f, 59.4f};
        gw.player.yaw = 0.0f; // Facing -Z inside starter room (clear runway from z=59.4 to z=56.5)
        gw.player.grounded = true;
        gw.playerAnim = PlayerAnimState{};
        gw.updatePlayerAnimation(0.0f, gw.player.position, false);
        EXPECT_EQ(gw.playerAnim.mode, PlayerAnimLocomotion::Idle);

        // Walk forward and verify procedural foot stepping & alternating gait
        PlayerInput walkIn;
        walkIn.moveForward = 1.0f;
        bool sawFootStep = false;
        bool sawBothSteppingSimultaneously = false;
        for (int f = 0; f < 22; ++f) {
            gw.update(walkIn, false, cfg::FIXED_DT, audio);
            if (gw.playerAnim.feet[0].stepping || gw.playerAnim.feet[1].stepping) sawFootStep = true;
            if (gw.playerAnim.feet[0].stepping && gw.playerAnim.feet[1].stepping) {
                sawBothSteppingSimultaneously = true;
            }
        }
        EXPECT_TRUE(sawFootStep);
        EXPECT_FALSE(sawBothSteppingSimultaneously);
        EXPECT_EQ(gw.playerAnim.mode, PlayerAnimLocomotion::Walk);

        // Sprint mode
        gw.player.position = {58.0f, 1.0f, 59.6f};
        gw.player.velocity = {0.0f, 0.0f, 0.0f};
        gw.playerAnim = PlayerAnimState{};
        PlayerInput sprintIn;
        sprintIn.moveForward = 1.0f;
        sprintIn.sprint = true;
        for (int f = 0; f < 18; ++f) {
            gw.update(sprintIn, false, cfg::FIXED_DT, audio);
        }
        EXPECT_EQ(gw.playerAnim.mode, PlayerAnimLocomotion::Sprint);

        // Crouch & CrouchWalk lowers pelvis smoothly and bends knees while keeping exact knee/ankle socket continuity
        PlayerInput crouchIn;
        crouchIn.crouch = true;
        for (int f = 0; f < 25; ++f) {
            gw.update(crouchIn, false, cfg::FIXED_DT, audio);
        }
        EXPECT_EQ(gw.playerAnim.mode, PlayerAnimLocomotion::Crouch);
        EXPECT_GT(gw.playerAnim.crouchBlend, 0.85f);

        std::array<Mat4, PLAYER_BONE_COUNT> crouchBones{};
        gw.computePlayerBones(crouchBones, false);
        // Verify exact knee & ankle joint continuity under deep crouch IK!
        const Vec3 rKneeL{0.095f, 0.480f, 0.005f};
        const Vec3 rAnkleL{0.095f, 0.120f, 0.0f};
        const Vec3 rElbowR{-0.215f, 1.100f, 0.0f};
        EXPECT_LT(length(crouchBones[7].transformPoint(rKneeL) - crouchBones[8].transformPoint(rKneeL)), 1e-4f);
        EXPECT_LT(length(crouchBones[8].transformPoint(rAnkleL) - crouchBones[9].transformPoint(rAnkleL)), 1e-4f);
        EXPECT_LT(length(crouchBones[5].transformPoint(rElbowR) - crouchBones[6].transformPoint(rElbowR)), 1e-4f);

        // Jump -> Airborne -> Landing absorption impulse
        PlayerInput standIdle;
        for (int f = 0; f < 15; ++f) gw.update(standIdle, false, cfg::FIXED_DT, audio);
        PlayerInput jumpIn;
        jumpIn.jump = true;
        gw.update(jumpIn, false, cfg::FIXED_DT, audio);
        EXPECT_EQ(gw.playerAnim.mode, PlayerAnimLocomotion::Airborne);

        float minPelvisOffset = 0.0f;
        for (int f = 0; f < 65; ++f) {
            gw.update(standIdle, false, cfg::FIXED_DT, audio);
            minPelvisOffset = std::min(minPelvisOffset, gw.playerAnim.pelvisOffsetY);
        }
        EXPECT_TRUE(gw.player.grounded);
        EXPECT_LT(minPelvisOffset, -0.015f); // Landing knee compression!

        // Held two-handed Spear activates both Right (main grip) and Left (support shaft) hand IK!
        gw.hasHeldItem = true;
        gw.heldItemType = ItemType::Spear;
        gw.update(standIdle, false, cfg::FIXED_DT, audio);
        EXPECT_TRUE(gw.playerAnim.handIkActive[0]);
        EXPECT_TRUE(gw.playerAnim.handIkActive[1]);
    }

    // 3. Verify 1st-person head culling vs 3rd-person camera wall clamping, OnBack backpack & /tmp config persistence
    {
        GameWorld gw;
        gw.startNewRun(303ULL);
        gw.player.position = {58.0f, 1.0f, 58.0f};
        gw.player.yaw = 0.0f;

        std::array<Mat4, PLAYER_BONE_COUNT> fpBones{}, tpBones{};
        gw.computePlayerBones(fpBones, true);
        gw.computePlayerBones(tpBones, false);

        // In 1st-person, head vertices collapse onto neck pivot so head never clips camera; in 3rd-person head has full height!
        Vec3 crownRest{0.0f, 1.750f, 0.0f};
        Vec3 neckRest{0.0f, 1.470f, 0.0f};
        EXPECT_LT(length(fpBones[2].transformPoint(crownRest) - fpBones[2].transformPoint(neckRest)), 1e-5f);
        EXPECT_NEAR(length(tpBones[2].transformPoint(crownRest) - tpBones[2].transformPoint(neckRest)), 0.280f, 1e-3f);

        // BackpackMode::OnBack is hidden in 1st-person and visible & spine-mounted in 3rd-person!
        gw.backpackMode = BackpackMode::OnBack;
        gw.settings.thirdPersonCamera = false;
        EXPECT_FALSE(gw.isThirdPersonViewActive());
        EXPECT_FALSE(gw.gatherBackpackState().visible);

        gw.settings.thirdPersonCamera = true;
        gw.settings.thirdPersonDistance = 3.5f;
        EXPECT_TRUE(gw.isThirdPersonViewActive());
        BackpackRenderState bpOnBack = gw.gatherBackpackState();
        EXPECT_TRUE(bpOnBack.visible);

        // Wall-clamped 3rd-person camera must stay inside the starter room (south wall is at z=61.0)
        Vec3 tpCam = gw.renderCameraPos();
        EXPECT_GT(tpCam.z, gw.player.eyePosition().z);
        EXPECT_LT(tpCam.z, 60.95f);
        int camCellX = static_cast<int>(std::floor(tpCam.x));
        int camCellY = static_cast<int>(std::floor(tpCam.y));
        int camCellZ = static_cast<int>(std::floor(tpCam.z));
        EXPECT_FALSE(gw.map.world.getCell(camCellX, camCellY, camCellZ).isSolid());

        // Inspecting backpack in hands temporarily returns to 1st-person focus
        gw.toggleBackpackInHands();
        EXPECT_FALSE(gw.isThirdPersonViewActive());
        gw.toggleBackpackInHands();
        EXPECT_TRUE(gw.isThirdPersonViewActive());

        // Verify /tmp config persistence for third_person_camera & third_person_distance
        const std::string tmpCfg = "/tmp/mega_test_third_person_prefs.cfg";
        gw.settings.thirdPersonCamera = true;
        gw.settings.thirdPersonDistance = 2.65f;
        EXPECT_TRUE(gw.settings.saveUserPreferences(tmpCfg));
        GameSettings loaded = GameSettings::loadOrCreate(tmpCfg);
        EXPECT_TRUE(loaded.thirdPersonCamera);
        EXPECT_NEAR(loaded.thirdPersonDistance, 2.65f, 0.01f);
        std::remove(tmpCfg.c_str());
    }
}

TEST(SaberStagModelAssetTest, ValidatesFacetedPredatorObjBoundsMaterialsSymmetryAndOutwardNormals) {
    ObjModelData stag;
    ASSERT_TRUE(ObjLoader::loadFromFile("assets/models/saber_stag.obj", stag));
    EXPECT_EQ(stag.triangleCount(), 1380u);
    EXPECT_EQ(stag.vertices.size(), 1380u * 3u);

    // Grounded at y = 0.00m and aligned to 0.05m grid cells: 0.50m (W) x 0.95m (H, legs -5cm) x 0.70m (L)
    EXPECT_NEAR(stag.bounds.min.y, 0.0f, 1e-4f);
    Vec3 sz = stag.size();
    EXPECT_NEAR(sz.x, 0.50f, 0.01f);
    EXPECT_NEAR(sz.y, 0.95f, 0.01f);
    EXPECT_NEAR(sz.z, 0.70f, 0.01f);

    int emissiveCatchlightVerts = 0;
    int glossyEyeVerts = 0;
    int leftHoofVerts = 0, rightHoofVerts = 0;
    float leftHoofMinY = 1e9f, rightHoofMinY = 1e9f;

    for (const auto& v : stag.vertices) {
        EXPECT_GT(v.spec, 0.05f);
        if (v.emissive > 0.5f) emissiveCatchlightVerts++;
        if (v.spec > 0.80f && v.emissive < 0.5f) glossyEyeVerts++;
        if (v.y < 0.055f) {
            if (v.x > 0.0f) { leftHoofVerts++; leftHoofMinY = std::min(leftHoofMinY, v.y); }
            else if (v.x < 0.0f) { rightHoofVerts++; rightHoofMinY = std::min(rightHoofMinY, v.y); }
        }
    }
    EXPECT_GT(emissiveCatchlightVerts, 0);
    EXPECT_GT(glossyEyeVerts, 0);
    EXPECT_GT(leftHoofVerts, 0);
    EXPECT_EQ(leftHoofVerts, rightHoofVerts);
    EXPECT_NEAR(leftHoofMinY, 0.0f, 1e-4f);
    EXPECT_NEAR(rightHoofMinY, 0.0f, 1e-4f);

    // Every triangle winding must match its flat outward normal ((v1 - v0) x (v2 - v0) . vn > 0)
    for (size_t i = 0; i + 2 < stag.indices.size(); i += 3) {
        const auto& a = stag.vertices[stag.indices[i]];
        const auto& b = stag.vertices[stag.indices[i + 1]];
        const auto& c = stag.vertices[stag.indices[i + 2]];
        Vec3 p0{a.x, a.y, a.z}, p1{b.x, b.y, b.z}, p2{c.x, c.y, c.z};
        Vec3 geoN = cross(p1 - p0, p2 - p0);
        Vec3 vn{a.nx, a.ny, a.nz};
        EXPECT_GT(dot(geoN, vn), 1e-8f);
    }
}

TEST(MeshAndAnimationValidatorTest, ValidatesProductionAssetsAnimationsAndDetectsInjectedTopologyAndSkinningBugs) {
    auto hasIssueCode = [](const ValidationReport& r, const char* code) {
        for (const auto& iss : r.issues) {
            if (iss.code == code) return true;
        }
        return false;
    };

    // 1. Production Static Topology Validation: saber_stag.obj & player_explorer.obj pass with 0 errors and 0 warnings
    {
        ObjModelData stag;
        ASSERT_TRUE(ObjLoader::loadFromFile("assets/models/saber_stag.obj", stag));
        TopologyValidationConfig stagCfg;
        stagCfg.checkGridCellAlignment = true;
        ValidationReport stagRep = MeshValidator::analyzeTopology(stag, "saber_stag.obj", stagCfg);
        EXPECT_TRUE(stagRep.ok()) << stagRep.formatSummary(true);
        EXPECT_FALSE(stagRep.hasWarnings()) << stagRep.formatSummary(true);
        EXPECT_NEAR(stagRep.maxIslandGapMeters, 0.0f, 1e-4f);

        ObjModelData explorer;
        ASSERT_TRUE(ObjLoader::loadFromFile("assets/models/player_explorer.obj", explorer));
        TopologyValidationConfig expCfg;
        expCfg.checkGridCellAlignment = true;
        expCfg.maxAllowedIslandGap = 0.045f; // Articulated IK limb islands
        ValidationReport expRep = MeshValidator::analyzeTopology(explorer, "player_explorer.obj", expCfg);
        EXPECT_TRUE(expRep.ok()) << expRep.formatSummary(true);
        EXPECT_FALSE(expRep.hasWarnings()) << expRep.formatSummary(true);
    }

    // 2. Production Procedural Animation LBS Deformation Validation: Player (all gaits, crouch, jump, peek, IK) & HornedRat
    {
        ObjModelData explorer;
        ASSERT_TRUE(ObjLoader::loadFromFile("assets/models/player_explorer.obj", explorer));
        std::vector<SkinVertexWeight> pWeights;
        MeshValidator::computeSkinWeights(explorer, ModelSkinProfile::HumanoidExplorer, pWeights);

        GameWorld gw;
        gw.startNewRun(303ULL);
        AudioEngine audio;
        audio.enableHeadlessForTest();
        gw.player.position = {58.0f, 1.0f, 59.6f};
        gw.player.yaw = 0.0f;
        gw.player.grounded = true;
        gw.playerAnim = PlayerAnimState{};
        gw.updatePlayerAnimation(0.0f, gw.player.position, false);

        std::vector<AnimationPoseSample> pPoses;
        auto pushPlayerPose = [&](const std::string& name, float dt, bool fp) {
            AnimationPoseSample ps;
            ps.name = name;
            ps.rootPos = gw.player.position;
            ps.dt = dt;
            std::array<Mat4, PLAYER_BONE_COUNT> b{};
            gw.computePlayerBones(b, fp);
            ps.bones.assign(b.begin(), b.end());
            pPoses.push_back(std::move(ps));
        };

        pushPlayerPose("Idle_3P", 0.0f, false);
        pushPlayerPose("Idle_1P_HeadCulled", 0.0f, true);

        PlayerInput walkIn; walkIn.moveForward = 1.0f;
        for (int f = 0; f < 18; ++f) {
            gw.update(walkIn, false, cfg::FIXED_DT, audio);
            pushPlayerPose("Walk_" + std::to_string(f), (f == 0) ? 0.0f : cfg::FIXED_DT, false);
        }

        gw.player.position = {58.0f, 1.0f, 59.6f};
        gw.player.velocity = {};
        gw.playerAnim = PlayerAnimState{};
        PlayerInput sprintIn; sprintIn.moveForward = 1.0f; sprintIn.sprint = true;
        for (int f = 0; f < 14; ++f) {
            gw.update(sprintIn, false, cfg::FIXED_DT, audio);
            pushPlayerPose("Sprint_" + std::to_string(f), (f == 0) ? 0.0f : cfg::FIXED_DT, false);
        }

        PlayerInput crouchLean; crouchLean.crouch = true; crouchLean.leanInput = 1.0f;
        for (int f = 0; f < 20; ++f) {
            gw.update(crouchLean, false, cfg::FIXED_DT, audio);
            pushPlayerPose("CrouchPeek_" + std::to_string(f), (f == 0) ? 0.0f : cfg::FIXED_DT, false);
        }

        gw.hasHeldItem = true;
        gw.heldItemType = ItemType::Spear;
        gw.performMeleeAttack(audio);
        PlayerInput standIdle;
        for (int f = 0; f < 18; ++f) {
            gw.update(standIdle, false, cfg::FIXED_DT, audio);
            pushPlayerPose("SpearMelee_" + std::to_string(f), (f == 0) ? 0.0f : cfg::FIXED_DT, false);
        }

        PlayerInput jumpIn; jumpIn.jump = true;
        gw.update(jumpIn, false, cfg::FIXED_DT, audio);
        pushPlayerPose("Jump_0", 0.0f, false);
        for (int f = 0; f < 45; ++f) {
            gw.update(standIdle, false, cfg::FIXED_DT, audio);
            pushPlayerPose("AirLand_" + std::to_string(f), cfg::FIXED_DT, false);
        }

        AnimationValidationConfig pAnimCfg;
        pAnimCfg.boneCount = PLAYER_BONE_COUNT;
        pAnimCfg.allowedZeroScaleBones = {2};
        pAnimCfg.jointConstraints = MeshValidator::humanoidExplorerJointConstraints();
        ValidationReport pAnimRep = MeshValidator::analyzeAnimation(
            explorer, pWeights, pPoses, "PlayerProceduralIKSuite", pAnimCfg);
        EXPECT_TRUE(pAnimRep.ok()) << pAnimRep.formatSummary(true);
        EXPECT_FALSE(pAnimRep.hasWarnings()) << pAnimRep.formatSummary(true);
        EXPECT_EQ(pAnimRep.invertedAnimTriangles, 0u);

        // HornedRat multi-state procedural skinning check
        ObjModelData ratObj;
        ASSERT_TRUE(ObjLoader::loadFromFile("assets/models/horned_rat.obj", ratObj));
        std::vector<SkinVertexWeight> rWeights;
        MeshValidator::computeSkinWeights(ratObj, ModelSkinProfile::HornedRat, rWeights);

        WorldCreature rat;
        rat.pos = {58.0f, 1.0f, 58.0f};
        rat.floorY = 1.0f;
        std::vector<AnimationPoseSample> rPoses;
        for (RatState st : {RatState::Roaming, RatState::Fleeing, RatState::Emerging, RatState::EnteringBurrow}) {
            rat.state = st;
            rat.stateTimer = 0.08f;
            for (int f = 0; f < 8; ++f) {
                rat.gaitPhase = f * 0.45f;
                AnimationPoseSample rs;
                rs.name = "RatState_" + std::to_string(static_cast<int>(st)) + "_" + std::to_string(f);
                rs.rootPos = rat.pos;
                std::array<Mat4, RAT_BONE_COUNT> rb{};
                rat.computeBoneMatrices(rb);
                rs.bones.assign(rb.begin(), rb.end());
                rPoses.push_back(std::move(rs));
            }
        }
        AnimationValidationConfig rAnimCfg;
        rAnimCfg.boneCount = RAT_BONE_COUNT;
        rAnimCfg.maxRigidEdgeStretch = 1.32f;   // Rat single-bone front legs use axial reach stretch [0.80..1.28]
        rAnimCfg.minRigidEdgeCompress = 0.76f;
        rAnimCfg.maxBoneShearCos = 0.18f;
        rAnimCfg.maxBlendedEdgeStretch = 1.75f;
        rAnimCfg.minBlendedEdgeCompress = 0.38f;
        ValidationReport rAnimRep = MeshValidator::analyzeAnimation(
            ratObj, rWeights, rPoses, "HornedRatProceduralGaits", rAnimCfg);
        EXPECT_TRUE(rAnimRep.ok()) << rAnimRep.formatSummary(true);
    }

    // 3. Fault-Injection Suite: verify every topology & animation defect triggers its specific warning/error code!
    auto makeClosedBoxObj = [](const Vec3& mn, const Vec3& mx, bool insideOut = false) -> ObjModelData {
        ObjModelData d;
        d.bounds = {mn, mx};
        const Vec3 corners[8] = {
            {mn.x, mn.y, mx.z}, {mx.x, mn.y, mx.z}, {mx.x, mx.y, mx.z}, {mn.x, mx.y, mx.z},
            {mn.x, mn.y, mn.z}, {mx.x, mn.y, mn.z}, {mx.x, mx.y, mn.z}, {mn.x, mx.y, mn.z}
        };
        const int quads[6][4] = {
            {0, 1, 2, 3}, {5, 4, 7, 6}, {4, 0, 3, 7},
            {1, 5, 6, 2}, {3, 2, 6, 7}, {4, 5, 1, 0}
        };
        for (int q = 0; q < 6; ++q) {
            Vec3 p0 = corners[quads[q][0]];
            Vec3 p1 = corners[quads[q][1]];
            Vec3 p2 = corners[quads[q][2]];
            Vec3 p3 = corners[quads[q][3]];
            if (insideOut) std::swap(p1, p3);
            Vec3 fn = normalize(cross(p1 - p0, p2 - p0));
            uint32_t base = static_cast<uint32_t>(d.vertices.size());
            for (const Vec3& p : {p0, p1, p2, p3}) {
                d.vertices.push_back({p.x, p.y, p.z, fn.x, fn.y, fn.z, 0.0f, 0.0f, 0.8f, 0.8f, 0.8f, 0.2f, 0.0f});
            }
            d.indices.insert(d.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
        }
        return d;
    };

    // 3a. Open boundary hole + bilateral asymmetry + inverted face normal + inside-out island + floating air gap
    {
        ObjModelData cleanBox = makeClosedBoxObj({-0.10f, 0.0f, -0.10f}, {0.10f, 0.20f, 0.10f});
        ValidationReport cleanRep = MeshValidator::analyzeTopology(cleanBox, "CleanBox");
        EXPECT_TRUE(cleanRep.ok());
        EXPECT_FALSE(cleanRep.hasWarnings());

        // Remove 1 triangle -> open boundary hole!
        ObjModelData holeBox = cleanBox;
        holeBox.indices.resize(holeBox.indices.size() - 3);
        ValidationReport holeRep = MeshValidator::analyzeTopology(holeBox, "HoleBox");
        EXPECT_TRUE(hasIssueCode(holeRep, "OPEN_BOUNDARY_EDGES"));

        // Flip vn on 1 face -> inverted face normal error!
        ObjModelData flipNrmBox = cleanBox;
        flipNrmBox.vertices[0].nx *= -1.0f;
        flipNrmBox.vertices[0].ny *= -1.0f;
        flipNrmBox.vertices[0].nz *= -1.0f;
        ValidationReport flipRep = MeshValidator::analyzeTopology(flipNrmBox, "FlipNrmBox");
        EXPECT_FALSE(flipRep.ok());
        EXPECT_TRUE(hasIssueCode(flipRep, "INVERTED_FACE_NORMALS"));

        // Inside-out closed box -> negative signed volume error!
        ObjModelData invBox = makeClosedBoxObj({-0.10f, 0.0f, -0.10f}, {0.10f, 0.20f, 0.10f}, true);
        ValidationReport invRep = MeshValidator::analyzeTopology(invBox, "InsideOutBox");
        EXPECT_FALSE(invRep.ok());
        EXPECT_TRUE(hasIssueCode(invRep, "INSIDE_OUT_ISLAND"));

        // Floating island separated by 12.0 mm air gap -> ISLAND_AIR_GAP warning!
        ObjModelData floatingPart = makeClosedBoxObj({-0.04f, 0.212f, -0.04f}, {0.04f, 0.28f, 0.04f});
        ObjModelData twoIslands = cleanBox;
        uint32_t vOff = static_cast<uint32_t>(twoIslands.vertices.size());
        twoIslands.vertices.insert(twoIslands.vertices.end(), floatingPart.vertices.begin(), floatingPart.vertices.end());
        for (uint32_t idx : floatingPart.indices) twoIslands.indices.push_back(vOff + idx);
        twoIslands.bounds.max.y = 0.28f;
        ValidationReport gapRep = MeshValidator::analyzeTopology(twoIslands, "FloatingIslandGap");
        EXPECT_TRUE(hasIssueCode(gapRep, "ISLAND_AIR_GAP"));
        EXPECT_NEAR(gapRep.maxIslandGapMeters, 0.012f, 0.001f);

        // Shift +X vertices only -> BILATERAL_ASYMMETRY warning!
        ObjModelData asymBox = cleanBox;
        for (auto& v : asymBox.vertices) {
            if (v.x > 0.0f) v.x += 0.04f;
        }
        ValidationReport asymRep = MeshValidator::analyzeTopology(asymBox, "AsymBox");
        EXPECT_TRUE(hasIssueCode(asymRep, "BILATERAL_ASYMMETRY"));
    }

    // 3b. Animation fault injection: mirror determinant, joint dislocation, rubber-hose stretch, candy-wrapper pinch & IK velocity spike
    {
        ObjModelData explorer;
        ASSERT_TRUE(ObjLoader::loadFromFile("assets/models/player_explorer.obj", explorer));
        std::vector<SkinVertexWeight> pWeights;
        MeshValidator::computeSkinWeights(explorer, ModelSkinProfile::HumanoidExplorer, pWeights);

        AnimationValidationConfig cfg;
        cfg.boneCount = PLAYER_BONE_COUNT;
        cfg.jointConstraints = MeshValidator::humanoidExplorerJointConstraints();

        AnimationPoseSample basePose;
        basePose.name = "RestPose";
        basePose.bones.assign(PLAYER_BONE_COUNT, Mat4::identity());

        // Inject negative determinant (-X mirror on LeftUpperArm) + LeftKnee dislocation + 2.5x stretch on RightForearm
        AnimationPoseSample brokenPose = basePose;
        brokenPose.name = "BrokenIKPose";
        brokenPose.dt = cfg::FIXED_DT;
        brokenPose.bones[3] = Mat4::scale({-1.0f, 1.0f, 1.0f});     // Negative determinant!
        brokenPose.bones[8] = Mat4::translate({0.0f, -0.045f, 0.65f}); // 45mm knee dislocation + 39 m/s 1-frame jump!
        brokenPose.bones[6] = Mat4::scale({1.0f, 2.40f, 1.0f});     // Extreme rigid stretch!

        // Also twist Torso(1) by 180 deg around Y while Pelvis(0) stays still -> candy-wrapper pinch at waist!
        AnimationPoseSample twistedWaist = basePose;
        twistedWaist.name = "CandyWrapperWaist";
        twistedWaist.bones[1] = Mat4::rotateY(PI);

        ValidationReport brokenRep = MeshValidator::analyzeAnimation(
            explorer, pWeights, {basePose, brokenPose, twistedWaist}, "FaultInjectedAnim", cfg);
        EXPECT_FALSE(brokenRep.ok());
        EXPECT_TRUE(hasIssueCode(brokenRep, "NEGATIVE_BONE_DETERMINANT"));
        EXPECT_TRUE(hasIssueCode(brokenRep, "JOINT_SOCKET_DISLOCATION"));
        EXPECT_TRUE(hasIssueCode(brokenRep, "RIGID_PART_DEFORMATION"));
        EXPECT_TRUE(hasIssueCode(brokenRep, "CANDY_WRAPPER_PINCH"));
        EXPECT_TRUE(hasIssueCode(brokenRep, "IK_POLE_FLIP_SPIKE"));
    }
}
