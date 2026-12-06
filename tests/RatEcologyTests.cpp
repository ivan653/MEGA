#include <gtest/gtest.h>
#include "core/ObjLoader.hpp"
#include "game/GameWorld.hpp"
#include <cmath>

using namespace mega;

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
        GameSettings defCfg;
        EXPECT_NEAR(defCfg.ratBurrowSpawnChance, 0.11f, 1e-4f);
        EXPECT_EQ(defCfg.maxRatsPerBurrow, 1);
        EXPECT_NEAR(defCfg.ratHideDuration, 24.0f, 1e-4f);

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
