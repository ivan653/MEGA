#include <gtest/gtest.h>
#include "core/Config.hpp"
#include "core/MeshValidator.hpp"
#include "core/ObjLoader.hpp"
#include "game/GameWorld.hpp"
#include "world/gen/UtilityMacroPlan.hpp"
#include <cmath>
#include <cstdio>

namespace mega {

TEST(UtilityGameplayTests, NoRobotsSpawnInUtilityComplex) {
    GameWorld gw;
    gw.settings.startBiome = "utility";
    gw.startNewRun(0x4D4547410001ULL);

    // Stream outward toward outer rings where robots would normally spawn in other biomes
    MegaGenerator::updateInfiniteStream(gw.map, {260.0f, 1.0f, 64.0f}, gw.settings);
    gw.spawnRobotsInLoadedRegions();

    EXPECT_EQ(gw.map.activeBiome, BiomeType::UtilityComplex);
    EXPECT_TRUE(gw.enemies.empty()) << "UtilityComplex starting biome must NEVER spawn robots!";
}

TEST(UtilityGameplayTests, CheckpointGatingMasterValveBfsInvariant) {
    // Default probabilities across 12 distinct seeds
    GameSettings defSettings;
    int totalGasGates = 0;
    int totalStalkerGates = 0;
    for (uint64_t s = 1; s <= 12; ++s) {
        UtilityMacroPlan plan = buildUtilityMacroPlan(0x900D5EEDULL + s * 1337ULL, defSettings);
        EXPECT_EQ(plan.checkpointGates.size(), 10u);
        int pillaredHalls = 0;
        for (const auto& rm : plan.rooms) {
            if (rm.hasCenterPillar) pillaredHalls++;
        }
        EXPECT_EQ(pillaredHalls, 4) << "Blueprint must have 4 pillared 3x3 halls!";
        std::vector<int> unreachable;
        EXPECT_TRUE(verifyMacroPlanMasterValveReachability(plan, &unreachable))
            << "Seed " << s << " has an unreachable Master Valve (softlock)!";
        EXPECT_TRUE(unreachable.empty());
        for (const auto& g : plan.checkpointGates) {
            if (g.kind == CheckpointGateKind::GasBlocked) totalGasGates++;
            if (g.kind == CheckpointGateKind::StalkerPatrol) totalStalkerGates++;
        }
    }
    EXPECT_GT(totalGasGates, 0);
    EXPECT_GT(totalStalkerGates, 0);

    // Stress test: 90% gas gate chance must STILL auto-resolve to 100% reachable Master Valves
    GameSettings extremeSettings;
    extremeSettings.utilityGasGateChance = 0.90f;
    extremeSettings.utilityStalkerGateChance = 0.05f;
    for (uint64_t s = 1; s <= 6; ++s) {
        UtilityMacroPlan plan = buildUtilityMacroPlan(0xBAD5EEDULL + s * 7919ULL, extremeSettings);
        EXPECT_TRUE(verifyMacroPlanMasterValveReachability(plan))
            << "Extreme gas chance seed " << s << " must not softlock!";
    }

    // Negative check: artificially blocking ALL 4 inner Z-jog edges + spokes around a BoilerHall
    // by setting all 10 red gates + adding a synthetic spoke cut must be caught by BFS!
    UtilityMacroPlan brokenPlan = buildUtilityMacroPlan(0x4D4547410001ULL, defSettings);
    int boilerIdx = -1;
    uint64_t boilerCid = 0;
    for (size_t i = 0; i < brokenPlan.rooms.size(); ++i) {
        if (brokenPlan.rooms[i].poiType == UtilityPoiType::BoilerHall && brokenPlan.rooms[i].gasCircuitId != 0) {
            boilerIdx = static_cast<int>(i);
            boilerCid = brokenPlan.rooms[i].gasCircuitId;
            break;
        }
    }
    ASSERT_GE(boilerIdx, 0);
    // Block all 4 Region (0,0) spokes right outside Region (0,0) so NO outer BoilerHall is reachable!
    brokenPlan.checkpointGates.clear();
    const std::pair<int, int> spokeCuts[4] = {{64, -8}, {136, 64}, {64, 136}, {-8, 64}};
    for (int i = 0; i < 4; ++i) {
        CheckpointGate g;
        g.checkpointIdx = i;
        g.x = spokeCuts[i].first;
        g.z = spokeCuts[i].second;
        g.tunnelWidth = 4;
        g.alongX = (i == 1 || i == 3);
        g.kind = CheckpointGateKind::GasBlocked;
        g.gasCircuitId = boilerCid;
        g.masterValveRoomIdx = boilerIdx;
        brokenPlan.checkpointGates.push_back(g);
    }
    std::vector<int> unreachableBroken;
    EXPECT_FALSE(verifyMacroPlanMasterValveReachability(brokenPlan, &unreachableBroken));
    EXPECT_FALSE(unreachableBroken.empty());
}

TEST(UtilityGameplayTests, GasGateShutsOffViaMasterValveCircuitId) {
    GameWorld gw;
    gw.settings.startBiome = "utility";
    gw.startNewRun(0x4D4547410001ULL);
    AudioEngine audio;

    // Create a Master Valve and a downstream GasBlocked gate sharing circuitId
    const uint64_t testCircuit = 0xCAFEBABE1234ULL;
    WorldPipeHazard master;
    master.kind = PipeHazardKind::GasLeak;
    master.circuitId = testCircuit;
    master.isMasterValve = true;
    master.hasValve = true;
    master.active = true;
    master.leakPos = {58.0f, 3.0f, 58.0f};
    master.valvePos = {58.0f, 2.3f, 58.0f};

    WorldPipeHazard gateBarrier;
    gateBarrier.kind = PipeHazardKind::GasLeak;
    gateBarrier.circuitId = testCircuit;
    gateBarrier.isMasterValve = false;
    gateBarrier.hasValve = false;
    gateBarrier.active = true;
    gateBarrier.leakPos = {169.5f, 3.7f, 64.5f};

    int masterIdx = static_cast<int>(gw.pipeHazards.size());
    gw.pipeHazards.push_back(master);
    int gateIdx = static_cast<int>(gw.pipeHazards.size());
    gw.pipeHazards.push_back(gateBarrier);

    EXPECT_TRUE(gw.pipeHazards[gateIdx].active);
    EXPECT_TRUE(gw.togglePipeValve(masterIdx, audio));
    EXPECT_FALSE(gw.pipeHazards[masterIdx].active);
    EXPECT_FALSE(gw.pipeHazards[gateIdx].active)
        << "Shutting off the BoilerHall Master Valve must shut down the linked GasBlocked gate!";
}

TEST(UtilityGameplayTests, RatStalkerAcousticCoughVsSteamMasking) {
    GameWorld gw;
    gw.settings.startBiome = "utility";
    gw.startNewRun(0x4D4547410001ULL);
    AudioEngine audio;

    // Place a solitary RatStalker in Patrol state at (64, 1, 50)
    gw.ratStalkers.clear();
    RatStalker st;
    st.pos = {64.5f, 1.0f, 50.5f};
    st.homePos = st.pos;
    st.patrolDir = {0.0f, 0.0f, 1.0f};
    st.patrolSpan = 20.0f;
    st.hp = gw.settings.ratStalkerMaxHp;
    st.maxHp = gw.settings.ratStalkerMaxHp;
    st.state = RatStalkerState::Patrol;
    st.initRigFromPose();
    gw.ratStalkers.push_back(st);

    // Move player far enough that scent/proximity does not trigger (14m away > smellRadius 5.5m)
    gw.player.position = {64.5f, 1.0f, 64.5f};

    // 1) Active SteamLeak right on the cough source strongly masks the 16m cough (< 14m)
    gw.pipeHazards.clear();
    WorldPipeHazard steam;
    steam.kind = PipeHazardKind::SteamLeak;
    steam.active = true;
    steam.leakPos = {64.5f, 2.0f, 64.5f};
    steam.soundMaskRadius = 11.0f;
    gw.pipeHazards.push_back(steam);

    gw.acousticStimuli.clear();
    gw.emitAcousticStimulus({64.5f, 2.0f, 64.5f}, 16.0f, 0.95f, AcousticStimulusKind::Cough);
    gw.updateRatStalkers(1.0f / 60.0f, audio);
    EXPECT_EQ(gw.ratStalkers[0].state, RatStalkerState::Patrol)
        << "Active steam jet must mask player coughing from a distant RatStalker!";

    // 2) Turn off steam masking -> RatStalker immediately hears the 16m cough at 14m and investigates!
    gw.pipeHazards[0].active = false;
    gw.updateRatStalkers(1.0f / 60.0f, audio);
    EXPECT_EQ(gw.ratStalkers[0].state, RatStalkerState::Investigate)
        << "Without steam masking, blind RatStalker must hear coughing in gas and investigate!";
}

TEST(UtilityGameplayTests, RatStalkerWoundedRetreatAndBleedBandageLoop) {
    GameWorld gw;
    gw.settings.startBiome = "utility";
    gw.startNewRun(0x4D4547410001ULL);
    AudioEngine audio;

    // 1) Wounded retreat behavior
    RatStalker st;
    st.pos = {64.5f, 1.0f, 55.5f};
    st.homePos = st.pos;
    st.patrolDir = {0.0f, 0.0f, 1.0f};
    st.patrolSpan = 20.0f;
    st.hp = gw.settings.ratStalkerMaxHp;
    st.maxHp = gw.settings.ratStalkerMaxHp;
    st.state = RatStalkerState::Chase;
    st.initRigFromPose();

    // Deal damage dropping HP below ratStalkerRetreatHpRatio (35%) but above 0
    float dmgToRetreat = st.maxHp * (1.0f - gw.settings.ratStalkerRetreatHpRatio) + 2.0f;
    gw.damageRatStalker(st, dmgToRetreat, {0.0f, 0.0f, -1.0f}, {64.5f, 1.0f, 58.0f}, audio);
    EXPECT_GT(st.hp, 0.0f);
    EXPECT_EQ(st.state, RatStalkerState::RetreatWounded)
        << "Wounded RatStalker must retreat into darkness rather than standing still!";

    // 2) Bleeding drain & Bandage survival loop
    gw.health = 60.0f;
    gw.playerBleeding = true;
    PlayerInput idle{};
    for (int i = 0; i < 60; ++i) {
        gw.update(idle, false, 1.0f / 60.0f, audio);
    }
    EXPECT_LT(gw.health, 59.0f) << "Bleeding must drain player health over time!";
    float hpBeforeBandage = gw.health;

    // Hold and use Bandage
    gw.hasHeldItem = true;
    gw.heldItemType = ItemType::Bandage;
    EXPECT_TRUE(gw.useHeldItem(audio));
    EXPECT_FALSE(gw.playerBleeding) << "Bandage must stop player bleeding!";
    EXPECT_GT(gw.health, hpBeforeBandage + 15.0f) << "Bandage must restore health!";
    EXPECT_FALSE(gw.hasHeldItem) << "Bandage must be consumed after use!";
}

TEST(UtilityGameplayTests, RatStalkerObjSubmeshesAndSkinWeights) {
    ObjModelData model;
    ASSERT_TRUE(ObjLoader::loadFromFile("assets/models/rat_stalker.obj", model));
    EXPECT_FALSE(model.empty());
    EXPECT_FALSE(model.submeshes.empty());

    bool foundTextured = false;
    bool foundAlphaCutoutShell = false;
    for (const auto& sm : model.submeshes) {
        if (!sm.diffuseTexPath.empty()) foundTextured = true;
        if (sm.alphaCutout && sm.doubleSided &&
            (sm.materialName.rfind("Shell", 0) == 0 || sm.materialName == "FurCard")) {
            foundAlphaCutoutShell = true;
        }
    }
    EXPECT_TRUE(foundTextured);
    EXPECT_TRUE(foundAlphaCutoutShell);

    std::vector<SkinVertexWeight> weights;
    MeshValidator::computeSkinWeights(model, ModelSkinProfile::RatStalker, weights);
    ASSERT_EQ(weights.size(), model.vertices.size());
    for (const auto& w : weights) {
        EXPECT_GE(w.b0, 0.0f);
        EXPECT_LT(w.b0, static_cast<float>(STALKER_BONE_COUNT));
        EXPECT_NEAR(w.w0 + w.w1, 1.0f, 1e-4f);
    }

    RatStalker st;
    st.pos = {10.0f, 1.0f, 10.0f};
    st.initRigFromPose();
    std::array<Mat4, STALKER_BONE_COUNT> bones;
    st.computeBoneMatrices(bones);
    for (const auto& bm : bones) {
        for (int i = 0; i < 16; ++i) {
            EXPECT_TRUE(std::isfinite(bm.m[i]));
        }
    }
}

TEST(UtilityGameplayTests, ProceduralMacroPlanVariesBySeed) {
    GameSettings def;
    UtilityMacroPlan a = buildUtilityMacroPlan(101ULL, def);
    UtilityMacroPlan b = buildUtilityMacroPlan(202ULL, def);
    ASSERT_FALSE(a.rooms.empty());
    ASSERT_FALSE(b.rooms.empty());

    bool layoutDiffers = (a.rooms.size() != b.rooms.size());
    if (!layoutDiffers) {
        for (size_t i = 0; i < a.rooms.size(); ++i) {
            if (a.rooms[i].x0 != b.rooms[i].x0 || a.rooms[i].z0 != b.rooms[i].z0 ||
                a.rooms[i].x1 != b.rooms[i].x1 || a.rooms[i].z1 != b.rooms[i].z1) {
                layoutDiffers = true;
                break;
            }
        }
    }
    EXPECT_TRUE(layoutDiffers) << "Different seeds must produce distinct procedural room layouts!";
}

TEST(UtilityGameplayTests, InfiniteOuterMacroCellsAndDeterministicSpawns) {
    GameSettings def;
    def.startBiome = "utility";

    UtilityMacroPlan p1 = buildUtilityMacroPlan(84959943524353ULL, def);
    UtilityMacroPlan p2 = buildUtilityMacroPlan(84959943524353ULL, def);
    size_t coreRooms = p1.rooms.size();
    size_t coreCorrs = p1.corridors.size();
    size_t coreGates = p1.checkpointGates.size();

    // Extend into far outer regions (well beyond the initial 2x2 screenshot!)
    ensureUtilityMacroCellsForRegion(p1, 4, 3, def);
    ensureUtilityMacroCellsForRegion(p2, 4, 3, def);
    EXPECT_GT(p1.rooms.size(), coreRooms);
    EXPECT_GT(p1.corridors.size(), coreCorrs);
    EXPECT_GT(p1.checkpointGates.size(), coreGates);

    // 100% deterministic for the same seed
    EXPECT_EQ(p1.rooms.size(), p2.rooms.size());
    EXPECT_EQ(p1.checkpointGates.size(), p2.checkpointGates.size());
    for (size_t i = 0; i < p1.rooms.size(); ++i) {
        EXPECT_EQ(p1.rooms[i].x0, p2.rooms[i].x0);
        EXPECT_EQ(p1.rooms[i].z0, p2.rooms[i].z0);
        EXPECT_EQ(p1.rooms[i].poiType, p2.rooms[i].poiType);
    }
    for (size_t i = 0; i < p1.checkpointGates.size(); ++i) {
        EXPECT_EQ(p1.checkpointGates[i].kind, p2.checkpointGates[i].kind);
        EXPECT_EQ(p1.checkpointGates[i].x, p2.checkpointGates[i].x);
        EXPECT_EQ(p1.checkpointGates[i].z, p2.checkpointGates[i].z);
    }

    // Calling again for the same cell is idempotent (no duplicates!)
    size_t afterFirst = p1.rooms.size();
    ensureUtilityMacroCellsForRegion(p1, 4, 3, def);
    EXPECT_EQ(p1.rooms.size(), afterFirst);
}

TEST(UtilityGameplayTests, ConfigSettingsUtilityGameplayRoundTrip) {
    const std::string tmpPath = "/tmp/mega_utility_gameplay_cfg_test.cfg";
    std::remove(tmpPath.c_str());

    GameSettings::writeDefaultFile(tmpPath);
    GameSettings loaded = GameSettings::loadOrCreate(tmpPath);
    EXPECT_NEAR(loaded.utilityGasGateChance, 0.30f, 1e-4f);
    EXPECT_NEAR(loaded.utilityStalkerGateChance, 0.25f, 1e-4f);
    EXPECT_NEAR(loaded.ratStalkerMaxHp, 95.0f, 1e-4f);
    EXPECT_NEAR(loaded.ratStalkerHearRadius, 24.0f, 1e-4f);
    EXPECT_NEAR(loaded.bandageHealAmount, 22.0f, 1e-4f);

    std::remove(tmpPath.c_str());
}

} // namespace mega
