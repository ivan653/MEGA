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
        EXPECT_GE(plan.checkpointGates.size(), 3u);
        int pillaredHalls = 0;
        for (const auto& rm : plan.rooms) {
            if (rm.hasCenterPillar) pillaredHalls++;
        }
        EXPECT_GE(pillaredHalls, 3) << "Initial 2x2 cells must have pillared 3x3 halls!";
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
    // Block the starter room's adjacent vertical artery on BOTH sides (north & south of doorway)
    // so NO BoilerHall is reachable!
    brokenPlan.checkpointGates.clear();
    const auto& sr = brokenPlan.starterRoom;
    const std::pair<int, int> arteryCuts[2] = {{sr.arteryX + 1, sr.doorWallZ - 8}, {sr.arteryX + 1, sr.doorWallZ + 8}};
    for (int i = 0; i < 2; ++i) {
        CheckpointGate g;
        g.checkpointIdx = i;
        g.x = arteryCuts[i].first;
        g.z = arteryCuts[i].second;
        g.tunnelWidth = 4;
        g.alongX = false;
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

TEST(UtilityGameplayTests, NoCentralHubStarterNearCrossroadAndOrganicGuidingPipes) {
    GameSettings settings;
    settings.utilityGasGateChance = 0.65f;
    int totalGasGatesChecked = 0;

    for (uint64_t seed : {101ULL, 202ULL, 303ULL, 404ULL, 1337ULL, 2026ULL}) {
        UtilityMacroPlan plan = buildUtilityMacroPlan(seed, settings);

        // 1. NO central room, NO central crossroad, NO 4 central spokes inside center (0,0) between the 4 crossroads
        for (const auto& c : plan.corridors) {
            int cx0 = c.x0, cz0 = c.z0;
            int cx1 = c.alongX ? c.x1 : (c.x0 + c.width - 1);
            int cz1 = c.alongX ? (c.z0 + c.width - 1) : c.z1;
            EXPECT_FALSE(cx0 <= 0 && cx1 >= 0 && cz0 <= 0 && cz1 >= 0)
                << "Center (0,0) must NOT contain a central crossroad or central spoke! seed=" << seed;
        }
        for (const auto& r : plan.rooms) {
            EXPECT_FALSE(r.x0 <= 0 && r.x1 >= 0 && r.z0 <= 0 && r.z1 >= 0)
                << "Center (0,0) must NOT contain a central room! seed=" << seed;
        }

        // 2. Starter room is NOT at the old central (55,55) and connects to a crossroad artery
        const auto& sr = plan.starterRoom;
        EXPECT_FALSE(sr.x0 == 55 && sr.z0 == 55) << "Starter room must move near a crossroad! seed=" << seed;
        bool opensIntoArtery = false;
        for (const auto& c : plan.corridors) {
            int cx0 = c.x0, cz0 = c.z0;
            int cx1 = c.alongX ? c.x1 : (c.x0 + c.width - 1);
            int cz1 = c.alongX ? (c.z0 + c.width - 1) : c.z1;
            if (cx0 <= sr.arteryX && cx1 >= sr.arteryX && cz0 <= sr.doorWallZ && cz1 >= sr.doorWallZ) {
                opensIntoArtery = true;
                break;
            }
        }
        EXPECT_TRUE(opensIntoArtery) << "Starter room doorway must open directly into a main artery! seed=" << seed;

        // 3. Organic ~20m multi-pipe hazard zones + continuous guiding pipes for GasBlocked gates
        for (const auto& g : plan.checkpointGates) {
            if (g.kind != CheckpointGateKind::GasBlocked || g.gasCircuitId == 0) continue;
            totalGasGatesChecked++;

            int organicRuns = 0;
            int totalLeaks = 0;
            bool sawUpwardLeak = false;
            bool sawDownwardLeak = false;
            bool sawVariedAngle = false;
            float minAlong = 1e9f, maxAlong = -1e9f;
            int guideSegments = 0;

            for (const auto& pr : plan.pipeRuns) {
                if (pr.circuitId != g.gasCircuitId) continue;
                if (!pr.leaks.empty()) {
                    organicRuns++;
                    for (const auto& lk : pr.leaks) {
                        totalLeaks++;
                        float coord = g.alongX ? lk.x : lk.z;
                        minAlong = std::min(minAlong, coord);
                        maxAlong = std::max(maxAlong, coord);
                        if (lk.dir.y > 0.25f) sawUpwardLeak = true;
                        if (lk.dir.y < -0.35f) sawDownwardLeak = true;
                        if (std::abs(lk.dir.y) < 0.92f) sawVariedAngle = true;
                    }
                } else {
                    guideSegments++;
                }
            }

            EXPECT_GE(organicRuns, 3) << "GasBlocked gate must have multiple staggered pipe runs! seed=" << seed;
            EXPECT_GE(totalLeaks, 8) << "GasBlocked gate must have multiple organic breaches! seed=" << seed;
            EXPECT_GE(maxAlong - minAlong, 12.0f) << "Blocked zone must span ~20m along tunnel! seed=" << seed;
            EXPECT_TRUE(sawUpwardLeak) << "Low leg-level pipe should vent upward! seed=" << seed;
            EXPECT_TRUE(sawDownwardLeak) << "Overhead pipe should vent diagonally downward! seed=" << seed;
            EXPECT_TRUE(sawVariedAngle) << "Leaks must vent at organic varied angles, not straight down! seed=" << seed;
            EXPECT_GE(guideSegments, 1) << "Must emit continuous guiding pipe segments toward BoilerHall! seed=" << seed;
        }
    }
    EXPECT_GT(totalGasGatesChecked, 0);
}

TEST(UtilityGameplayTests, InfiniteStreamingPast2KmNoThinWallsAndPipesReachBoilerHall) {
    GameSettings settings;
    settings.utilityGasGateChance = 0.70f;
    settings.streamRadius = 1;

    // 1. Infinite streaming MUST continue well past 2 km (2.6 km & 4.0 km!)
    MegaResult res = MegaGenerator::generateBiome(BiomeType::UtilityComplex, 2027ULL, settings);
    ASSERT_NE(res.utilityMacroPlan, nullptr);
    const auto& plan = *res.utilityMacroPlan;

    bool streamed2600 = MegaGenerator::updateInfiniteStream(res, {2600.0f, 1.0f, 0.0f}, settings);
    EXPECT_TRUE(streamed2600);
    EXPECT_GT(res.loadedRegions.count({20, 0}), 0u) << "Region (20,0) at 2.6km must generate!";

    bool streamed3840 = MegaGenerator::updateInfiniteStream(res, {3840.0f, 1.0f, -1280.0f}, settings);
    EXPECT_TRUE(streamed3840);
    EXPECT_GT(res.loadedRegions.count({30, -10}), 0u) << "Region (30,-10) at ~4.0km must generate!";

    // Verify far outer regions (~4 km away from spawn) ALSO spawn real pipes & hazards!
    int farPipeProps = 0;
    for (const auto& p : res.world.props()) {
        if (p.box.min.x < 3500.0f || p.box.max.y < 1.05f) continue;
        float sx = p.box.max.x - p.box.min.x;
        float sy = p.box.max.y - p.box.min.y;
        float sz = p.box.max.z - p.box.min.z;
        if ((p.material == BlockType::RustPlate || p.material == BlockType::DarkSteel) &&
            sy >= 0.20f && sy <= 0.45f &&
            ((sx >= 2.0f && sz <= 0.45f) || (sz >= 2.0f && sx <= 0.45f))) {
            farPipeProps++;
        }
    }
    EXPECT_GT(farPipeProps, 0) << "Outer regions at ~4km must spawn real pipes, not only near spawn!";

    // 2. Verify guiding pipe chains start at the GasBlocked gate and physically reach the owning BoilerHall!
    int verifiedGuides = 0;
    for (const auto& g : plan.checkpointGates) {
        if (g.kind != CheckpointGateKind::GasBlocked || g.gasCircuitId == 0) continue;
        if (g.masterValveRoomIdx < 0 || g.masterValveRoomIdx >= static_cast<int>(plan.rooms.size())) continue;
        const auto& hall = plan.rooms[g.masterValveRoomIdx];

        bool touchesGate = false;
        bool touchesHall = false;
        for (const auto& pr : plan.pipeRuns) {
            if (pr.circuitId != g.gasCircuitId || !pr.leaks.empty()) continue;
            if (pr.x0 - 4 <= g.x && pr.x1 + 4 >= g.x && pr.z0 - 4 <= g.z && pr.z1 + 4 >= g.z) {
                touchesGate = true;
            }
            if (pr.x0 <= hall.x1 + 2 && pr.x1 >= hall.x0 - 2 && pr.z0 <= hall.z1 + 2 && pr.z1 >= hall.z0 - 2) {
                touchesHall = true;
            }
        }
        EXPECT_TRUE(touchesGate) << "Guiding pipe must start at GasBlocked gate #" << g.checkpointIdx;
        EXPECT_TRUE(touchesHall) << "Guiding pipe must reach owning BoilerHall for gate #" << g.checkpointIdx;
        verifiedGuides++;
    }
    EXPECT_GT(verifiedGuides, 0);

    // 3. Zero 1m Concrete walls blocking any carved MacroCorridor inside the core 2x2 grid [-128..127]!
    MegaResult core = MegaGenerator::generateBiome(BiomeType::UtilityComplex, 2027ULL, settings);
    for (int rz = -1; rz <= 1; ++rz) {
        for (int rx = -1; rx <= 1; ++rx) {
            MegaGenerator::generateRegion(core, rx, rz, settings);
        }
    }
    int blockedCorridorVoxels = 0;
    for (const auto& mc : core.utilityMacroPlan->corridors) {
        int cx0 = mc.x0, cz0 = mc.z0;
        int cx1 = mc.alongX ? mc.x1 : (mc.x0 + mc.width - 1);
        int cz1 = mc.alongX ? (mc.z0 + mc.width - 1) : mc.z1;
        int lx0 = std::max(-128, cx0), lx1 = std::min(127, cx1);
        int lz0 = std::max(-128, cz0), lz1 = std::min(127, cz1);
        for (int z = lz0; z <= lz1; ++z) {
            for (int x = lx0; x <= lx1; ++x) {
                if (core.world.getBlock(x, 1, z) != BlockType::Air ||
                    core.world.getBlock(x, 2, z) != BlockType::Air) {
                    blockedCorridorVoxels++;
                }
            }
        }
    }
    EXPECT_EQ(blockedCorridorVoxels, 0) << "No 1m Concrete wall may block any loaded MacroCorridor!";
}

TEST(UtilityGameplayTests, MultiSeedZeroOverlapZeroFloatingPipesZeroDeadEndsAudit) {
    GameSettings settings;
    settings.utilityGasGateChance = 0.45f;
    settings.streamRadius = 1;

    auto boxOverlap2D = [](int ax0, int az0, int ax1, int az1,
                           int bx0, int bz0, int bx1, int bz1, int margin) {
        return (ax0 - margin <= bx1 && ax1 + margin >= bx0 &&
                az0 - margin <= bz1 && az1 + margin >= bz0);
    };
    auto aabbStrictOverlap = [](const AABB& a, const AABB& b, float eps) {
        return (a.min.x + eps < b.max.x && a.max.x - eps > b.min.x &&
                a.min.y + eps < b.max.y && a.max.y - eps > b.min.y &&
                a.min.z + eps < b.max.z && a.max.z - eps > b.min.z);
    };

    for (uint64_t seed : {1ULL, 2ULL, 7ULL, 42ULL, 101ULL, 404ULL, 1337ULL, 2026ULL, 9999ULL}) {
        MegaResult res = MegaGenerator::generateBiome(BiomeType::UtilityComplex, seed, settings);
        for (int rz = -2; rz <= 1; ++rz) {
            for (int rx = -2; rx <= 1; ++rx) {
                MegaGenerator::generateRegion(res, rx, rz, settings);
            }
        }
        const auto& plan = *res.utilityMacroPlan;

        // 1. Zero room-room and room-corridor overlaps (core AND outer 128m cells!)
        for (size_t i = 0; i < plan.rooms.size(); ++i) {
            for (size_t j = i + 1; j < plan.rooms.size(); ++j) {
                EXPECT_FALSE(boxOverlap2D(plan.rooms[i].x0, plan.rooms[i].z0, plan.rooms[i].x1, plan.rooms[i].z1,
                                          plan.rooms[j].x0, plan.rooms[j].z0, plan.rooms[j].x1, plan.rooms[j].z1, 1))
                    << "Room-room overlap on seed=" << seed;
            }
            for (const auto& c : plan.corridors) {
                int cx0 = c.x0, cz0 = c.z0;
                int cx1 = c.alongX ? c.x1 : (c.x0 + c.width - 1);
                int cz1 = c.alongX ? (c.z0 + c.width - 1) : c.z1;
                int margin = c.isLoopReturn ? 0 : 1;
                EXPECT_FALSE(boxOverlap2D(plan.rooms[i].x0, plan.rooms[i].z0, plan.rooms[i].x1, plan.rooms[i].z1,
                                          cx0, cz0, cx1, cz1, margin))
                    << "Room-corridor overlap on seed=" << seed;
            }
        }

        // 2. Zero floating low pipes, zero tall ceiling hanger poles, zero pipe-pipe/pipe-furniture overlaps
        std::vector<AABB> pipeBoxes;
        std::vector<AABB> furnBoxes;
        for (const auto& p : res.world.props()) {
            if (p.box.max.y < 1.05f) continue;
            float sx = p.box.max.x - p.box.min.x;
            float sy = p.box.max.y - p.box.min.y;
            float sz = p.box.max.z - p.box.min.z;
            if (p.material == BlockType::DarkSteel && !p.collidable &&
                sx <= 0.15f && sz <= 0.15f && p.box.min.y >= 1.2f) {
                EXPECT_LE(sy, 0.70f) << "Ceiling hanger pole too tall on seed=" << seed;
            }
            bool isPipe = ((p.material == BlockType::RustPlate || p.material == BlockType::DarkSteel) &&
                           sy >= 0.20f && sy <= 0.45f &&
                           ((sx >= 2.0f && sz <= 0.45f) || (sz >= 2.0f && sx <= 0.45f)));
            if (isPipe) {
                pipeBoxes.push_back(p.box);
                if (p.box.min.y < 3.6f) {
                    bool alongX = (sx >= sz);
                    int iy = static_cast<int>(std::floor(p.box.min.y + 0.1f));
                    if (alongX) {
                        int iz = static_cast<int>(std::floor(0.5f * (p.box.min.z + p.box.max.z)));
                        int x0 = static_cast<int>(std::floor(p.box.min.x + 0.2f));
                        int x1 = static_cast<int>(std::floor(p.box.max.x - 0.2f));
                        for (int x = x0; x <= x1; ++x) {
                            bool backed = (res.world.getBlock(x, iy, iz - 1) != BlockType::Air ||
                                           res.world.getBlock(x, iy, iz + 1) != BlockType::Air);
                            EXPECT_TRUE(backed) << "Floating low pipe across opening on seed=" << seed;
                        }
                    } else {
                        int ix = static_cast<int>(std::floor(0.5f * (p.box.min.x + p.box.max.x)));
                        int z0 = static_cast<int>(std::floor(p.box.min.z + 0.2f));
                        int z1 = static_cast<int>(std::floor(p.box.max.z - 0.2f));
                        for (int z = z0; z <= z1; ++z) {
                            bool backed = (res.world.getBlock(ix - 1, iy, z) != BlockType::Air ||
                                           res.world.getBlock(ix + 1, iy, z) != BlockType::Air);
                            EXPECT_TRUE(backed) << "Floating low pipe across opening on seed=" << seed;
                        }
                    }
                }
            } else if (p.collidable && sy >= 0.50f && sx < 2.5f && sz < 2.5f) {
                furnBoxes.push_back(p.box);
            }
        }
        for (size_t i = 0; i < pipeBoxes.size(); ++i) {
            for (size_t j = i + 1; j < pipeBoxes.size(); ++j) {
                if (aabbStrictOverlap(pipeBoxes[i], pipeBoxes[j], 0.04f)) {
                    float ox = std::min(pipeBoxes[i].max.x, pipeBoxes[j].max.x) - std::max(pipeBoxes[i].min.x, pipeBoxes[j].min.x);
                    float oz = std::min(pipeBoxes[i].max.z, pipeBoxes[j].max.z) - std::max(pipeBoxes[i].min.z, pipeBoxes[j].min.z);
                    EXPECT_FALSE(ox > 0.40f || oz > 0.40f) << "Pipe-pipe overlap on seed=" << seed;
                }
            }
            for (const auto& fb : furnBoxes) {
                EXPECT_FALSE(aabbStrictOverlap(pipeBoxes[i], fb, 0.04f)) << "Pipe-furniture overlap on seed=" << seed;
            }
        }

        // 3. Zero border dead-ends across all 4x4 loaded cells (and core Master Valve reachability)
        UtilityMacroPlan basePlan = buildUtilityMacroPlan(seed, settings);
        EXPECT_TRUE(verifyMacroPlanMasterValveReachability(basePlan)) << "Unreachable Master Valve on seed=" << seed;
        for (int rz = -2; rz <= 1; ++rz) {
            for (int rx = -2; rx <= 1; ++rx) {
                if (rx < 1) {
                    int bx = (rx + 1) * 128, bz = rz * 128 + 63;
                    EXPECT_FALSE(res.world.getBlock(bx - 1, 1, bz) == BlockType::Air &&
                                 res.world.getBlock(bx, 1, bz) != BlockType::Air)
                        << "Border dead-end X on seed=" << seed;
                }
                if (rz < 1) {
                    int bx = rx * 128 + 63, bz = (rz + 1) * 128;
                    EXPECT_FALSE(res.world.getBlock(bx, 1, bz - 1) == BlockType::Air &&
                                 res.world.getBlock(bx, 1, bz) != BlockType::Air)
                        << "Border dead-end Z on seed=" << seed;
                }
            }
        }
    }
}

} // namespace mega
