#include <gtest/gtest.h>
#include "audio/AudioEngine.hpp"
#include "core/Config.hpp"
#include "core/MeshValidator.hpp"
#include "core/ObjLoader.hpp"
#include "game/GameWorld.hpp"
#include <cmath>
#include <map>
#include <vector>

using namespace mega;

namespace {

// Helper: builds a clean flat sewer test corridor at y = -5.0 from x=[0..24], z=[0..10]
void buildTestSewerArena(GameWorld& gw, bool addWaterChannel = false, bool addClosedDoor = false) {
    gw.startNewRun(12345ULL);
    gw.enemies.clear();
    gw.creatures.clear();
    gw.saberStags.clear();
    gw.doors.clear();
    gw.godInvisible = false;
    gw.godMode = false;

    // Carve open sewer chamber: floor at y=-6, air at y=-5..-3, ceiling at y=-2
    gw.map.world.fillBox(-2, -8, -2, 26, -1, 12, BlockType::SewerBrick);
    gw.map.world.fillBox(0, -5, 0, 24, -3, 10, BlockType::Air);
    gw.map.world.fillBox(0, -6, 0, 24, -6, 10, BlockType::SewerFloor);
    gw.map.world.fillBox(0, -7, 0, 24, -7, 10, BlockType::SewerFloor);

    if (addWaterChannel) {
        // 1m-wide drainage channel at x=12 across z=0..10
        gw.map.world.fillBox(12, -6, 0, 12, -6, 10, BlockType::Air);
    }
    if (addClosedDoor) {
        // Solid wall at x=12 with a 1m doorway at z=5 blocked by a closed steel sewer door
        gw.map.world.fillBox(12, -5, 0, 12, -3, 10, BlockType::SewerBrick);
        gw.map.world.fillBox(12, -5, 5, 12, -4, 5, BlockType::Air);
        HingeDoor d;
        d.hingePos = {12.05f, -5.0f, 5.0f};
        d.width = 1.0f;
        d.height = 2.0f;
        d.thickness = 0.08f;
        d.closedYaw = -PI * 0.5f;
        d.openSign = 1.0f;
        d.angle = 0.0f;
        d.isSewerDoor = true;
        d.locked = true;
        gw.doors.push_back(d);
    }

    // Place player far away on upper level by default so tests control player proximity explicitly
    gw.player.position = {58.0f, 1.0f, 58.5f};
    gw.player.grounded = true;
}

SaberStag makeTestStag(int id, const Vec3& pos, float dominance, StagState state = StagState::Patrol) {
    SaberStag s;
    s.entityId = id;
    s.pos = pos;
    s.homePos = pos;
    s.groundY = -5.0f;
    s.territoryRadius = 150.0f;
    s.hp = 85.0f;
    s.maxHp = 85.0f;
    s.dominance = dominance;
    s.state = state;
    s.rngState = 0x5A8E57A60000ULL ^ static_cast<uint64_t>(id * 7919);
    s.initRigFromPose();
    return s;
}

} // namespace

TEST(SaberStagTest, SpawnsOneToTwoPerRegionAndRespectsTerritoryAndClosedDoors) {
    // 1. Verify natural sewer spawning: 1..2 stags per loaded region at y = -5.0
    GameWorld gw;
    gw.startNewRun(777ULL);
    ASSERT_FALSE(gw.saberStags.empty());

    std::map<std::pair<int, int>, int> perRegion;
    for (const auto& s : gw.saberStags) {
        EXPECT_NEAR(s.pos.y, -5.0f, 0.25f);
        EXPECT_NEAR(s.territoryRadius, gw.settings.saberStagTerritoryRadius, 1e-3f);
        EXPECT_NEAR(s.maxHp, gw.settings.saberStagMaxHp, 1e-3f);
        perRegion[{s.regX, s.regZ}]++;
    }
    for (const auto& [rk, cnt] : perRegion) {
        EXPECT_GE(cnt, gw.settings.saberStagMinPerRegion);
        EXPECT_LE(cnt, gw.settings.saberStagMaxPerRegion);
    }

    // 2. Closed steel door strictly blocks stag passage
    AudioEngine audio;
    audio.enableHeadlessForTest();
    buildTestSewerArena(gw, false, true);
    SaberStag st = makeTestStag(1, {8.5f, -5.0f, 5.5f}, 0.6f, StagState::ChasingPlayer);
    gw.saberStags.push_back(st);
    gw.player.position = {16.5f, -5.0f, 5.5f};

    PlayerInput idle{};
    for (int f = 0; f < 120; ++f) {
        gw.update(idle, false, cfg::FIXED_DT, audio);
    }
    EXPECT_LT(gw.saberStags[0].pos.x, 12.0f);
    EXPECT_NEAR(gw.doors[0].angle, 0.0f, 1e-3f);

    // 3. Patrol stays within home territory radius
    buildTestSewerArena(gw, true, false);
    SaberStag patroller = makeTestStag(2, {4.5f, -5.0f, 5.5f}, 0.5f, StagState::Patrol);
    patroller.territoryRadius = 15.0f;
    patroller.patrolGoal = {18.5f, -5.0f, 5.5f};
    patroller.hasPatrolGoal = true;
    gw.saberStags.push_back(patroller);
    for (int f = 0; f < 240; ++f) {
        gw.update(idle, false, cfg::FIXED_DT, audio);
        float dHome = std::hypot(gw.saberStags[0].pos.x - patroller.homePos.x,
                                 gw.saberStags[0].pos.z - patroller.homePos.z);
        EXPECT_LE(dHome, patroller.territoryRadius + 2.0f);
    }
}

TEST(SaberStagTest, DominanceStandOffWeakerRetreatsAndEqualDuels) {
    AudioEngine audio;
    audio.enableHeadlessForTest();
    PlayerInput idle{};

    // Case A: Dominant (0.90) vs Submissive (0.20) -> weaker retreats after ThreatDisplay
    {
        GameWorld gw;
        buildTestSewerArena(gw);
        gw.saberStags.push_back(makeTestStag(10, {6.5f, -5.0f, 5.5f}, 0.90f, StagState::Patrol));
        gw.saberStags.push_back(makeTestStag(11, {12.5f, -5.0f, 5.5f}, 0.20f, StagState::Patrol));

        bool sawThreat = false;
        bool weakRetreated = false;
        for (int f = 0; f < 180; ++f) {
            gw.update(idle, false, cfg::FIXED_DT, audio);
            if (gw.saberStags[0].state == StagState::ThreatDisplay ||
                gw.saberStags[1].state == StagState::ThreatDisplay) {
                sawThreat = true;
            }
            if (gw.saberStags[1].state == StagState::RetreatingFromStag) {
                weakRetreated = true;
            }
        }
        EXPECT_TRUE(sawThreat);
        EXPECT_TRUE(weakRetreated);
        EXPECT_NE(gw.saberStags[0].state, StagState::RetreatingFromStag);
    }

    // Case B: Equal dominance (0.60 vs 0.58) -> enter FightingStag and clash antlers until damage & retreat/death
    {
        GameWorld gw;
        buildTestSewerArena(gw);
        gw.saberStags.push_back(makeTestStag(20, {8.0f, -5.0f, 5.5f}, 0.60f, StagState::Patrol));
        gw.saberStags.push_back(makeTestStag(21, {11.0f, -5.0f, 5.5f}, 0.58f, StagState::Patrol));

        bool sawFight = false;
        bool duelResolved = false;
        for (int f = 0; f < 600; ++f) {
            gw.update(idle, false, cfg::FIXED_DT, audio);
            if (gw.saberStags[0].state == StagState::FightingStag ||
                gw.saberStags[1].state == StagState::FightingStag) {
                sawFight = true;
            }
            if (gw.saberStags[0].state == StagState::RetreatingFromStag ||
                gw.saberStags[1].state == StagState::RetreatingFromStag ||
                gw.saberStags[0].state == StagState::Dead ||
                gw.saberStags[1].state == StagState::Dead) {
                duelResolved = true;
                break;
            }
        }
        EXPECT_TRUE(sawFight);
        EXPECT_TRUE(duelResolved);
        EXPECT_LT(std::min(gw.saberStags[0].hp, gw.saberStags[1].hp), 85.0f);
    }
}

TEST(SaberStagTest, HuntsKillsAndEatsSewerRatToRestoreHp) {
    GameWorld gw;
    AudioEngine audio;
    audio.enableHeadlessForTest();
    buildTestSewerArena(gw);

    SaberStag hunter = makeTestStag(30, {6.5f, -5.0f, 5.5f}, 0.7f, StagState::Patrol);
    hunter.hp = 55.0f; // Injured stag should heal after eating rat
    gw.saberStags.push_back(hunter);

    WorldCreature rat;
    rat.pos = {10.5f, -5.0f, 5.5f};
    rat.floorY = -5.0f;
    rat.hp = 20.0f;
    rat.state = RatState::Roaming;
    rat.initMarkersFromPose();
    gw.creatures.push_back(rat);

    PlayerInput idle{};
    bool sawHunt = false;
    bool sawEat = false;
    for (int f = 0; f < 420; ++f) {
        gw.update(idle, false, cfg::FIXED_DT, audio);
        if (gw.saberStags[0].state == StagState::HuntingRat) sawHunt = true;
        if (gw.saberStags[0].state == StagState::EatingRat) sawEat = true;
        if (gw.creatures[0].harvested) break;
    }

    EXPECT_TRUE(sawHunt);
    EXPECT_TRUE(sawEat);
    EXPECT_EQ(gw.creatures[0].state, RatState::Dead);
    EXPECT_TRUE(gw.creatures[0].harvested);
    EXPECT_GT(gw.saberStags[0].hp, 65.0f);
}

TEST(SaberStagTest, SleepStealthCrouchPassesQuietlyButNoiseAndFlashlightWake) {
    AudioEngine audio;
    audio.enableHeadlessForTest();

    // 1. Crouched player walks quietly right past sleeping stag -> stag remains asleep!
    {
        GameWorld gw;
        buildTestSewerArena(gw);
        gw.saberStags.push_back(makeTestStag(40, {10.5f, -5.0f, 5.5f}, 0.5f, StagState::Sleeping));
        gw.saberStags[0].sleepDuration = 60.0f;
        gw.player.position = {7.0f, -5.0f, 5.5f};
        gw.player.yaw = -PI * 0.5f; // Face +X toward stag
        gw.player.crouched = true;
        gw.flashlightOn = false;

        PlayerInput crouchWalk{};
        crouchWalk.crouch = true;
        crouchWalk.moveForward = 1.0f;
        for (int f = 0; f < 90; ++f) {
            gw.update(crouchWalk, false, cfg::FIXED_DT, audio);
        }
        EXPECT_EQ(gw.saberStags[0].state, StagState::Sleeping);
    }

    // 2. Uncrouched running footsteps wake sleeping stag immediately
    {
        GameWorld gw;
        buildTestSewerArena(gw);
        gw.saberStags.push_back(makeTestStag(41, {12.5f, -5.0f, 5.5f}, 0.5f, StagState::Sleeping));
        gw.player.position = {7.0f, -5.0f, 5.5f};
        gw.player.yaw = -PI * 0.5f;
        gw.player.crouched = false;

        PlayerInput runIn{};
        runIn.moveForward = 1.0f;
        runIn.sprint = true;
        for (int f = 0; f < 25; ++f) {
            gw.update(runIn, false, cfg::FIXED_DT, audio);
        }
        EXPECT_EQ(gw.saberStags[0].state, StagState::ChasingPlayer);
    }

    // 3. Close direct flashlight beam wakes sleeping stag even while crouched & still
    {
        GameWorld gw;
        buildTestSewerArena(gw);
        gw.saberStags.push_back(makeTestStag(42, {10.5f, -5.0f, 5.5f}, 0.5f, StagState::Sleeping));
        gw.player.position = {7.5f, -5.0f, 5.5f};
        gw.player.yaw = PI * 0.5f; // forwardDir = (sin(yaw), 0, -cos(yaw)) -> +X
        gw.player.pitch = -0.10f;
        gw.player.crouched = true;
        gw.inventory.hasFlashlight = true;
        gw.inventory.flashlightBattery = 100.0f;
        gw.flashlightOn = true;

        PlayerInput crouchIdle{};
        crouchIdle.crouch = true;
        for (int f = 0; f < 10; ++f) {
            gw.update(crouchIdle, false, cfg::FIXED_DT, audio);
        }
        EXPECT_TRUE(gw.saberStags[0].state == StagState::ChasingPlayer ||
                    gw.saberStags[0].state == StagState::Lunging);
    }
}

TEST(SaberStagTest, AttacksPlayerAndFleesAtLowHpAndButchersForSixMeat) {
    GameWorld gw;
    AudioEngine audio;
    audio.enableHeadlessForTest();
    buildTestSewerArena(gw);

    // 1. Lunge attack on player deals ~22 damage
    gw.saberStags.push_back(makeTestStag(50, {9.0f, -5.0f, 5.5f}, 0.7f, StagState::ChasingPlayer));
    gw.player.position = {11.2f, -5.0f, 5.5f};
    gw.health = 100.0f;

    PlayerInput idle{};
    bool sawLunge = false;
    for (int f = 0; f < 60; ++f) {
        gw.update(idle, false, cfg::FIXED_DT, audio);
        if (gw.saberStags[0].state == StagState::Lunging) sawLunge = true;
        if (gw.health < 100.0f) break;
    }
    EXPECT_TRUE(sawLunge);
    EXPECT_NEAR(gw.health, 100.0f - gw.settings.saberStagAttackDamage, 0.5f);

    // 2. Low-HP flight at HP <= 30%
    gw.settings.saberStagFleeChance = 1.0f; // Deterministic check for flee trigger
    gw.damageSaberStag(gw.saberStags[0], 65.0f, {-1.0f, 0.0f, 0.0f}, gw.player.position, audio);
    EXPECT_GT(gw.saberStags[0].hp, 0.0f);
    EXPECT_LE(gw.saberStags[0].hp, gw.saberStags[0].maxHp * 0.30f);
    EXPECT_EQ(gw.saberStags[0].state, StagState::Fleeing);

    // 3. Kill stag -> ragdoll -> butcher with Knife yields 6x meat
    gw.damageSaberStag(gw.saberStags[0], 50.0f, {-1.0f, 0.0f, 0.0f}, gw.player.position, audio);
    EXPECT_EQ(gw.saberStags[0].state, StagState::Dead);
    EXPECT_TRUE(gw.saberStags[0].ragdoll.active);
    for (int f = 0; f < 45; ++f) {
        gw.update(idle, false, cfg::FIXED_DT, audio);
    }

    gw.hasHeldItem = true;
    gw.heldItemType = ItemType::Knife;
    Vec3 stPos = gw.saberStags[0].pos;
    gw.mossMinigame.open(-1, 999ULL, &stPos, nullptr, ScrapeMode::ButcherStag);
    gw.mossMinigame.targetStagIdx = 0;
    gw.mossMinigame.completedJustNow = true;
    gw.update(idle, false, cfg::FIXED_DT, audio);

    EXPECT_TRUE(gw.saberStags[0].harvested);
    int totalMeat = 0;
    for (const auto& bi : gw.backpack.items) {
        if (bi.type == ItemType::RatMeat) totalMeat++;
    }
    for (const auto& wi : gw.worldItems) {
        if (!wi.pickedUp && wi.type == ItemType::RatMeat) totalMeat++;
    }
    EXPECT_EQ(totalMeat, gw.settings.saberStagButcherMeatCount);
    EXPECT_EQ(totalMeat, 6);
}

TEST(SaberStagTest, SkinningProceduralIKAnimationAnd3DAudioValidation) {
    // 1. Validate saber_stag.obj topology, skin weights, and multi-pose procedural 4-leg IK via MeshValidator
    ObjModelData stagModel;
    ASSERT_TRUE(ObjLoader::loadFromFile("assets/models/saber_stag.obj", stagModel));

    TopologyValidationConfig topoCfg;
    topoCfg.checkGridCellAlignment = true;
    ValidationReport topoRep = MeshValidator::analyzeTopology(stagModel, "saber_stag.obj", topoCfg);
    EXPECT_TRUE(topoRep.ok()) << topoRep.formatSummary(true);
    EXPECT_FALSE(topoRep.hasWarnings()) << topoRep.formatSummary(true);

    std::vector<SkinVertexWeight> weights;
    MeshValidator::computeSkinWeights(stagModel, ModelSkinProfile::SaberStag, weights);
    ASSERT_EQ(weights.size(), stagModel.vertices.size());

    // Build continuous multi-state procedural animation sequence (Patrol, Chase, Threat, Lunge, Sleep, Ragdoll)
    GameWorld gw;
    AudioEngine audio;
    audio.enableHeadlessForTest();
    buildTestSewerArena(gw);
    gw.saberStags.push_back(makeTestStag(60, {6.5f, -5.0f, 5.5f}, 0.6f, StagState::Patrol));
    gw.saberStags[0].patrolGoal = {18.5f, -5.0f, 5.5f};
    gw.saberStags[0].hasPatrolGoal = true;

    std::vector<AnimationPoseSample> poses;
    auto recordPose = [&](const std::string& label, float dt) {
        AnimationPoseSample s;
        s.name = label;
        s.rootPos = gw.saberStags[0].pos;
        s.dt = dt;
        std::array<Mat4, STAG_BONE_COUNT> b{};
        gw.saberStags[0].computeBoneMatrices(b);
        s.bones.assign(b.begin(), b.end());
        poses.push_back(std::move(s));
    };

    PlayerInput idle{};
    recordPose("Rest", 0.0f);
    for (int f = 0; f < 18; ++f) {
        gw.update(idle, false, cfg::FIXED_DT, audio);
        recordPose("Patrol_" + std::to_string(f), cfg::FIXED_DT);
    }

    // Threat display pose
    gw.saberStags[0].state = StagState::ThreatDisplay;
    gw.saberStags[0].stateTimer = 0.0f;
    for (int f = 0; f < 12; ++f) {
        gw.update(idle, false, cfg::FIXED_DT, audio);
        recordPose("Threat_" + std::to_string(f), cfg::FIXED_DT);
    }

    // Sleep pose
    gw.saberStags[0].state = StagState::Sleeping;
    gw.saberStags[0].stateTimer = 0.0f;
    for (int f = 0; f < 16; ++f) {
        gw.update(idle, false, cfg::FIXED_DT, audio);
        recordPose("Sleep_" + std::to_string(f), cfg::FIXED_DT);
    }

    // Dead ragdoll pose
    gw.killSaberStagWithRagdoll(gw.saberStags[0], {1.0f, 0.0f, 0.0f}, 3.0f, audio);
    for (int f = 0; f < 16; ++f) {
        gw.update(idle, false, cfg::FIXED_DT, audio);
        recordPose("Ragdoll_" + std::to_string(f), (f == 0) ? 0.0f : cfg::FIXED_DT);
    }

    AnimationValidationConfig animCfg;
    animCfg.boneCount = STAG_BONE_COUNT;
    animCfg.jointConstraints = MeshValidator::saberStagJointConstraints();
    ValidationReport animRep = MeshValidator::analyzeAnimation(
        stagModel, weights, poses, "SaberStag Procedural 4-Leg IK", animCfg);
    EXPECT_TRUE(animRep.ok()) << animRep.formatSummary(true);
    EXPECT_FALSE(animRep.hasWarnings()) << animRep.formatSummary(true);
    EXPECT_EQ(animRep.invertedAnimTriangles, 0u);

    // 2. Verify all 5 procedural 3D stag audio sounds synthesize clean finite non-zero waveforms
    audio.setListener({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, nullptr, {});
    const SoundId stagSounds[5] = {
        SoundId::StagHoof, SoundId::StagGrowl, SoundId::StagAttack, SoundId::StagDeath, SoundId::StagSnore
    };
    for (SoundId sid : stagSounds) {
        audio.play3D(sid, {2.0f, 0.0f, 2.0f}, 1.0f, 0.5f, 0.7f);
        std::vector<float> buf(2048 * 2, 0.0f);
        audio.renderSamples(buf.data(), 2048);
        float maxAbs = 0.0f;
        for (float v : buf) {
            ASSERT_TRUE(std::isfinite(v));
            maxAbs = std::max(maxAbs, std::abs(v));
        }
        EXPECT_GT(maxAbs, 0.005f);
    }
}
