#include <gtest/gtest.h>
#include "core/Config.hpp"
#include "core/MeshValidator.hpp"
#include "core/ObjLoader.hpp"
#include "game/GameWorld.hpp"
#include <cmath>
#include <cstdio>

using namespace mega;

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
