#include <gtest/gtest.h>
#include "game/GameWorld.hpp"
#include <cmath>

using namespace mega;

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
