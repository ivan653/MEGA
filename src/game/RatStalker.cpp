#include "game/RatStalker.hpp"
#include "game/GameWorld.hpp"
#include "core/Rng.hpp"
#include <algorithm>
#include <cmath>

namespace mega {

namespace {

// Rest-pose pivots calibrated to assets/models/rat_stalker.obj:
// X=[-0.454, 0.454], Y=[0.000, 1.263], Z=[-1.320, 1.000]
const Vec3 RS_HEAD_PIVOT   { 0.00f, 0.90f,  0.50f};
const Vec3 RS_CHEST_PIVOT  { 0.00f, 0.78f,  0.20f};
const Vec3 RS_PELVIS_PIVOT { 0.00f, 0.72f, -0.25f};
const Vec3 RS_TAIL_PIVOT   { 0.00f, 0.64f, -0.58f};

// Exact rest-pose leg pivots matching rebuilt assets/models/rat_stalker.obj (1:1 HTML preview rig!):
// Front: shoulder (0.275, 0.720, 0.240) -> elbow (0.275, 0.370, 0.160) -> paw (0.275, 0.025, 0.360)
// Hind:  hip      (0.200, 0.680,-0.360) -> knee  (0.200, 0.360,-0.220) -> paw (0.200, 0.025,-0.360)
const Vec3 RS_HIP_REST[4] = {
    { 0.275f, 0.720f,  0.240f}, // 0: FL shoulder
    {-0.275f, 0.720f,  0.240f}, // 1: FR shoulder
    { 0.200f, 0.680f, -0.360f}, // 2: HL hip
    {-0.200f, 0.680f, -0.360f}  // 3: HR hip
};

const Vec3 RS_KNEE_REST[4] = {
    { 0.275f, 0.370f,  0.160f}, // 0: FL elbow (bends BACK -Z)
    {-0.275f, 0.370f,  0.160f}, // 1: FR elbow
    { 0.200f, 0.360f, -0.220f}, // 2: HL knee  (bends FORWARD +Z, matching HTML preview 1:1!)
    {-0.200f, 0.360f, -0.220f}  // 3: HR knee
};

const Vec3 RS_PAW_REST[4] = {
    { 0.275f, 0.025f,  0.360f}, // 0: FL paw
    {-0.275f, 0.025f,  0.360f}, // 1: FR paw
    { 0.200f, 0.025f, -0.360f}, // 2: HL paw
    {-0.200f, 0.025f, -0.360f}  // 3: HR paw
};

// Rest bone segment lengths derived directly from rebuilt rat_stalker.obj geometry
constexpr float RS_LIMB_L1[4] = {0.3590f, 0.3590f, 0.3493f, 0.3493f};
constexpr float RS_LIMB_L2[4] = {0.3988f, 0.3988f, 0.3631f, 0.3631f};

Vec3 dirToWorldYaw(float yaw, const Vec3& localDir) {
    float s = std::sin(yaw), c = std::cos(yaw);
    return {localDir.x * c + localDir.z * s, localDir.y, -localDir.x * s + localDir.z * c};
}

Mat4 makeSegmentTransform(const Vec3& restStart, const Vec3& restEnd,
                          const Vec3& curStart, const Vec3& curEnd,
                          const Vec3& restHint, const Vec3& poleHint) {
    Vec3 restVec = restEnd - restStart;
    float restLen = length(restVec);
    Vec3 restDir = (restLen > 1e-4f) ? (restVec / restLen) : Vec3{0.0f, -1.0f, 0.0f};

    Vec3 curVec = curEnd - curStart;
    float curLen = length(curVec);
    Vec3 curDir = (curLen > 1e-4f) ? (curVec / curLen) : restDir;

    auto buildBasis = [&](const Vec3& yAxis, const Vec3& hint) -> std::array<Vec3, 3> {
        Vec3 zAxis = hint - yAxis * dot(hint, yAxis);
        if (lengthSq(zAxis) < 1e-6f) {
            Vec3 alt = (std::abs(yAxis.z) < 0.9f) ? Vec3{0.0f, 0.0f, 1.0f} : Vec3{1.0f, 0.0f, 0.0f};
            zAxis = cross(alt, yAxis);
        }
        zAxis = normalize(zAxis);
        Vec3 xAxis = normalize(cross(yAxis, zAxis));
        zAxis = normalize(cross(xAxis, yAxis));
        return {xAxis, yAxis, zAxis};
    };

    // Match restHint to poleHint so rest pose has ZERO 180-degree twist!
    auto rB = buildBasis(restDir, restHint);
    auto cB = buildBasis(curDir, poleHint);

    // Rigid rotation mapping rest basis -> current basis, preserving bone rest length
    Mat4 rToW = Mat4::fromColumns(rB[0], rB[1], rB[2], {0.0f, 0.0f, 0.0f});
    Mat4 cToW = Mat4::fromColumns(cB[0], cB[1], cB[2], {0.0f, 0.0f, 0.0f});
    Mat4 rot = cToW * rToW.inverseRigid();
    Vec3 rotStart = rot.transformPoint(restStart);
    Vec3 trans = curStart - rotStart;
    return Mat4::translate(trans) * rot;
}

Vec3 solveSoftTwoBoneIK(const Vec3& root, const Vec3& target,
                        float l1, float l2, const Vec3& poleDir) {
    Vec3 toT = target - root;
    float rawDist = length(toT);
    float maxReach = l1 + l2 - 0.008f;
    float minReach = std::abs(l1 - l2) + 0.03f;
    if (rawDist < 1e-4f) {
        return root + normalize(poleDir) * l1;
    }
    // Smooth tanh soft-knee clamp starting at 88% of maxReach (exact rat_stalker_anim_scene.html)
    float softStart = maxReach * 0.88f;
    float dist = rawDist;
    if (dist > softStart) {
        float span = std::max(1e-4f, maxReach - softStart);
        dist = softStart + span * std::tanh((rawDist - softStart) / span);
    }
    dist = std::clamp(dist, minReach, maxReach);

    Vec3 dir = toT / rawDist;
    float cosA = std::clamp((l1 * l1 + dist * dist - l2 * l2) / (2.0f * l1 * dist), -1.0f, 1.0f);
    float sinA = std::sqrt(std::max(0.0f, 1.0f - cosA * cosA));

    Vec3 bend = poleDir - dir * dot(poleDir, dir);
    if (lengthSq(bend) < 1e-6f) bend = {0.0f, 0.0f, 1.0f};
    bend = normalize(bend);
    return root + dir * (l1 * cosA) + bend * (l1 * sinA);
}

// Closed Catmull-Rom spline sampler for motion-matched quadruped gait curves
template <size_t N>
float sampleCatmullRomLoop(const float (&keys)[N], float phase) {
    float p = std::fmod(std::fmod(phase, 1.0f) + 1.0f, 1.0f) * static_cast<float>(N);
    int i1 = static_cast<int>(std::floor(p)) % static_cast<int>(N);
    int i0 = (i1 - 1 + static_cast<int>(N)) % static_cast<int>(N);
    int i2 = (i1 + 1) % static_cast<int>(N);
    int i3 = (i1 + 2) % static_cast<int>(N);
    float t = p - std::floor(p);
    float t2 = t * t;
    float t3 = t2 * t;
    return 0.5f * (
        (2.0f * keys[i1]) +
        (-keys[i0] + keys[i2]) * t +
        (2.0f * keys[i0] - 5.0f * keys[i1] + 4.0f * keys[i2] - keys[i3]) * t2 +
        (-keys[i0] + 3.0f * keys[i1] - 3.0f * keys[i2] + keys[i3]) * t3
    );
}

// Exact 12-keyframe rotary/extended gallop curves from assets/models/rat_stalker_anims.json
// (docs/previews/rat_stalker_anim_scene.html — GIF_GALLOP)
struct StalkerGallopClip {
    static constexpr float pelvisY[12] = {0.64f, 0.66f, 0.69f, 0.75f, 0.80f, 0.82f, 0.80f, 0.76f, 0.73f, 0.71f, 0.67f, 0.64f};
    static constexpr float chestY[12]  = {0.80f, 0.84f, 0.88f, 0.92f, 0.94f, 0.92f, 0.86f, 0.80f, 0.77f, 0.77f, 0.78f, 0.79f};
    static constexpr float headY[12]   = {0.86f, 0.88f, 0.90f, 0.92f, 0.93f, 0.92f, 0.88f, 0.84f, 0.82f, 0.82f, 0.83f, 0.85f};
    static constexpr float pelvisZ[12] = {-0.31f,-0.34f,-0.38f,-0.42f,-0.46f,-0.47f,-0.45f,-0.42f,-0.38f,-0.35f,-0.32f,-0.31f};
    static constexpr float chestZ[12]  = { 0.22f, 0.25f, 0.29f, 0.33f, 0.37f, 0.38f, 0.36f, 0.33f, 0.29f, 0.25f, 0.23f, 0.22f};
    // Exact paw trajectories from rat_stalker_anims.json (scaled smoothly to mesh leg reach in computeBoneMatrices)
    static constexpr float pawZ[4][12] = {
        {-0.08f,-0.02f, 0.20f, 0.48f, 0.74f, 0.94f, 1.04f, 0.96f, 0.82f, 0.56f, 0.26f, 0.00f}, // FL
        {-0.18f,-0.02f, 0.22f, 0.46f, 0.66f, 0.82f, 0.84f, 0.68f, 0.42f, 0.16f,-0.06f,-0.18f}, // FR
        { 0.08f,-0.04f,-0.28f,-0.58f,-0.84f,-1.00f,-1.06f,-0.96f,-0.76f,-0.46f,-0.18f, 0.04f}, // HL
        { 0.00f,-0.24f,-0.52f,-0.76f,-0.94f,-1.02f,-0.94f,-0.74f,-0.44f,-0.18f, 0.02f, 0.06f}, // HR
    };
    static constexpr float pawY[4][12] = {
        {0.14f, 0.22f, 0.30f, 0.34f, 0.32f, 0.28f, 0.22f, 0.12f, 0.04f, 0.00f, 0.00f, 0.06f}, // FL
        {0.10f, 0.22f, 0.30f, 0.30f, 0.26f, 0.20f, 0.10f, 0.00f, 0.00f, 0.00f, 0.04f, 0.10f}, // FR
        {0.12f, 0.00f, 0.00f, 0.02f, 0.16f, 0.28f, 0.32f, 0.34f, 0.30f, 0.24f, 0.16f, 0.12f}, // HL
        {0.00f, 0.00f, 0.00f, 0.14f, 0.26f, 0.30f, 0.34f, 0.32f, 0.26f, 0.18f, 0.14f, 0.06f}, // HR
    };
};

// Exact 8-keyframe walk curves from assets/models/rat_stalker_anims.json
// (chestY centered cleanly on RS_CHEST_PIVOT.y=0.78 so skull/ears align seamlessly!)
struct StalkerWalkClip {
    static constexpr float pelvisY[8]   = {0.71f, 0.73f, 0.71f, 0.69f, 0.71f, 0.73f, 0.71f, 0.69f};
    static constexpr float chestY[8]    = {0.80f, 0.78f, 0.76f, 0.78f, 0.80f, 0.78f, 0.76f, 0.78f};
    static constexpr float scapZ[8]     = {0.02f, 0.03f, 0.01f,-0.02f,-0.02f, 0.00f, 0.02f, 0.03f};
    static constexpr float scapY[8]     = {0.01f, 0.02f, 0.00f,-0.02f,-0.01f, 0.01f, 0.02f, 0.01f};
    static constexpr float hipRoll[8]   = {-0.07f,-0.03f, 0.03f, 0.07f, 0.06f, 0.02f,-0.03f,-0.06f};
    static constexpr float headPitch[8] = {-0.02f, 0.00f, 0.02f, 0.00f,-0.02f, 0.00f, 0.02f, 0.00f};
};

struct StalkerGallopScapClip {
    static constexpr float scapZ[8]     = {0.04f, 0.06f, 0.02f,-0.04f,-0.05f,-0.01f, 0.03f, 0.05f};
    static constexpr float scapY[8]     = {0.01f, 0.02f, 0.00f,-0.03f,-0.02f, 0.02f, 0.03f, 0.02f};
    static constexpr float hipRoll[8]   = {-0.08f,-0.04f, 0.03f, 0.08f, 0.06f, 0.01f,-0.04f,-0.07f};
    static constexpr float headPitch[8] = {-0.04f,-0.02f, 0.02f, 0.05f, 0.02f,-0.03f,-0.05f,-0.05f};
};

} // namespace

void RatStalker::initRigFromPose() {
    Mat4 root = Mat4::translate(pos) * Mat4::rotateY(yaw);
    for (int i = 0; i < 4; ++i) {
        Vec3 wp = root.transformPoint(RS_PAW_REST[i]);
        wp.y = pos.y;
        paws[i].worldPos = wp;
        paws[i].startPos = wp;
        paws[i].targetPos = wp;
        paws[i].lockedPos = wp;
        paws[i].stepping = false;
        paws[i].stepT = 0.0f;
        paws[i].initialized = true;
    }
    rigInitialized = true;
}

AABB RatStalker::worldBounds() const {
    float h = (state == RatStalkerState::Dead) ? 0.48f : 1.24f;
    float r = (state == RatStalkerState::Dead) ? 0.72f : 0.65f;
    return {
        {pos.x - r, pos.y, pos.z - r},
        {pos.x + r, pos.y + h, pos.z + r}
    };
}

void RatStalker::computeBoneMatrices(std::array<Mat4, STALKER_BONE_COUNT>& outBones) const {
    const float gB = std::clamp(gallopBlend, 0.0f, 1.0f);
    const float wB = 1.0f - gB;

    // Sample exact spine/hip/head curves from assets/models/rat_stalker_anims.json
    const float pelvisY = wB * sampleCatmullRomLoop(StalkerWalkClip::pelvisY, gaitPhase)
                        + gB * sampleCatmullRomLoop(StalkerGallopClip::pelvisY, gaitPhase);
    const float chestY  = wB * sampleCatmullRomLoop(StalkerWalkClip::chestY, gaitPhase)
                        + gB * (sampleCatmullRomLoop(StalkerGallopClip::chestY, gaitPhase) - 0.06f);
    const float headY   = wB * (chestY + 0.12f)
                        + gB * sampleCatmullRomLoop(StalkerGallopClip::headY, gaitPhase);
    const float pelvisZ = wB * RS_PELVIS_PIVOT.z
                        + gB * sampleCatmullRomLoop(StalkerGallopClip::pelvisZ, gaitPhase);
    const float chestZ  = wB * RS_CHEST_PIVOT.z
                        + gB * sampleCatmullRomLoop(StalkerGallopClip::chestZ, gaitPhase);
    const float hipRoll = wB * sampleCatmullRomLoop(StalkerWalkClip::hipRoll, gaitPhase)
                        + gB * sampleCatmullRomLoop(StalkerGallopScapClip::hipRoll, gaitPhase);
    const float wHeadP  = wB * sampleCatmullRomLoop(StalkerWalkClip::headPitch, gaitPhase)
                        + gB * sampleCatmullRomLoop(StalkerGallopScapClip::headPitch, gaitPhase);
    const float scapZ   = wB * sampleCatmullRomLoop(StalkerWalkClip::scapZ, gaitPhase)
                        + gB * sampleCatmullRomLoop(StalkerGallopScapClip::scapZ, gaitPhase);
    const float scapY   = wB * sampleCatmullRomLoop(StalkerWalkClip::scapY, gaitPhase)
                        + gB * sampleCatmullRomLoop(StalkerGallopScapClip::scapY, gaitPhase);

    // 3-segment spine bending gently into turns (clamped to ±0.22 rad so hips NEVER twist wildly!)
    const float curveBend = std::clamp(turnRate * 0.08f, -0.22f, 0.22f);
    const float pelvisBendYaw = -curveBend * 0.45f;
    const float chestBendYaw  =  curveBend * 0.55f;
    const float headBendYaw   =  curveBend * 0.90f;

    const float dropY = -0.10f * crouchBlend - 0.34f * deathBlend;
    const float rollDeath = deathBlend * (PI * 0.46f);
    const float spinePitch = std::atan2(pelvisY - chestY, std::max(0.25f, chestZ - pelvisZ)) * 0.50f;
    Mat4 baseXform = Mat4::translate({pos.x, pos.y + dropY, pos.z}) *
                     Mat4::rotateY(yaw) *
                     Mat4::rotateZ(rollDeath);

    // Bone 1: Chest follows JSON chestY / chestZ + curveBend + dynamic spine flexion
    Mat4 chestM = baseXform *
                  Mat4::translate({0.0f, chestY - RS_CHEST_PIVOT.y, chestZ - RS_CHEST_PIVOT.z}) *
                  Mat4::translate(RS_CHEST_PIVOT) *
                  Mat4::rotateY(chestBendYaw) *
                  Mat4::rotateX(spinePitch + bodyPitch * 0.35f) *
                  Mat4::rotateZ(-hipRoll * 0.5f) *
                  Mat4::translate(-RS_CHEST_PIVOT);

    // Bone 2: Pelvis follows JSON pelvisY / pelvisZ / hipRoll + counter curveBend
    Mat4 pelvisM = baseXform *
                   Mat4::translate({0.0f, pelvisY - RS_PELVIS_PIVOT.y, pelvisZ - RS_PELVIS_PIVOT.z}) *
                   Mat4::translate(RS_PELVIS_PIVOT) *
                   Mat4::rotateY(pelvisBendYaw) *
                   Mat4::rotateZ(hipRoll) *
                   Mat4::translate(-RS_PELVIS_PIVOT);

    // Bone 0: Head follows JSON headY / headPitch + curveBend + investigating scan
    Mat4 headM = baseXform *
                 Mat4::translate({0.0f, headY - RS_HEAD_PIVOT.y, chestZ - RS_CHEST_PIVOT.z}) *
                 Mat4::translate(RS_HEAD_PIVOT) *
                 Mat4::rotateY(headBendYaw + headYaw) *
                 Mat4::rotateX(wHeadP + headPitch) *
                 Mat4::translate(-RS_HEAD_PIVOT);

    // Bone 3: Tail (trails smoothly behind pelvis, clamped so it NEVER flips upside-down!)
    const float clampedTailPitch = std::clamp(-spinePitch * 0.35f - 0.05f * crouchBlend, -0.28f, 0.18f);
    const float clampedTailYaw   = std::clamp(tailSway - curveBend * 0.65f, -0.42f, 0.42f);
    Mat4 tailM = pelvisM *
                 Mat4::translate(RS_TAIL_PIVOT) *
                 Mat4::rotateY(clampedTailYaw) *
                 Mat4::rotateX(clampedTailPitch) *
                 Mat4::translate(-RS_TAIL_PIVOT);

    outBones[0] = headM;
    outBones[1] = chestM;
    outBones[2] = pelvisM;
    outBones[3] = tailM;

    // 4 articulated legs with scapula glide, exact mesh-matched pole vectors & dedicated flat paw bones (12..15):
    //   Front elbows bend OUT & BACK  (±0.18,  0.10, -1.0)
    //   Hind hocks   bend OUT & BACK  (±0.16, -0.05, -1.0)  (matches built-in Z-shaped hind leg!)
    const float chestWorldYaw  = yaw + chestBendYaw;
    const float pelvisWorldYaw = yaw + pelvisBendYaw;
    for (int i = 0; i < 4; ++i) {
        int uIdx = 4 + i * 2;
        int lIdx = uIdx + 1;
        int pIdx = 12 + i;
        bool isFront = (i < 2);
        bool isLeft = (i == 0 || i == 2);
        float sideSign = isLeft ? 1.0f : -1.0f;
        const Mat4& parentM = isFront ? chestM : pelvisM;

        if (state == RatStalkerState::Dead) {
            outBones[uIdx] = parentM;
            outBones[lIdx] = parentM;
            outBones[pIdx] = parentM;
            continue;
        }

        // Scapula glide for front shoulders, hip roll offset for hind hips
        Vec3 localRoot = RS_HIP_REST[i];
        if (isFront) {
            localRoot.y += sideSign * (scapY + hipRoll * 0.20f);
            localRoot.z += sideSign * scapZ;
        } else {
            localRoot.y += sideSign * (hipRoll * 0.16f);
        }
        Vec3 hipWorld = parentM.transformPoint(localRoot);
        Vec3 pawTarget = paws[i].initialized ? paws[i].worldPos : baseXform.transformPoint(RS_PAW_REST[i]);

        // Exact 1:1 HTML preview IK pole vectors (elbows out-back, knees out-forward!)
        // restHint matches localPole EXACTLY so rest pose has ZERO 180-degree twist!
        float segYaw = isFront ? chestWorldYaw : pelvisWorldYaw;
        Vec3 localPole = isFront ? Vec3{0.18f * sideSign, 0.10f, -1.0f}
                                 : Vec3{0.16f * sideSign, 0.12f,  1.0f};
        Vec3 poleHint = dirToWorldYaw(segYaw, localPole);

        // Anti-crossing & anti-splay guard in body-local space during sharp turns/maneuvers!
        Mat4 segInv = (Mat4::translate(pos) * Mat4::rotateY(segYaw)).inverseRigid();
        Vec3 localPaw = segInv.transformPoint(pawTarget);
        const float minLat = isFront ? 0.17f : 0.12f;
        const float maxLat = isFront ? 0.36f : 0.28f;
        float absX = std::clamp(localPaw.x * sideSign, minLat, maxLat);
        localPaw.x = absX * sideSign;
        Vec3 safePaw = (Mat4::translate(pos) * Mat4::rotateY(segYaw)).transformPoint(localPaw);

        // Clamp safePaw inside full limb reach so legs extend generously without detaching
        const float maxLegReach = (RS_LIMB_L1[i] + RS_LIMB_L2[i]) * 0.99f;
        Vec3 hipToPaw = safePaw - hipWorld;
        float hpLen = length(hipToPaw);
        Vec3 clampedPaw = (hpLen > maxLegReach && hpLen > 1e-4f)
                        ? (hipWorld + (hipToPaw / hpLen) * maxLegReach)
                        : safePaw;

        Vec3 kneeWorld = solveSoftTwoBoneIK(hipWorld, clampedPaw, RS_LIMB_L1[i], RS_LIMB_L2[i], poleHint);

        // Compute exact shin endpoint so paw+claws are 100% mathematically WELDED to the shin with ZERO gap!
        Vec3 shinVec = clampedPaw - kneeWorld;
        float shinDist = length(shinVec);
        Vec3 shinDir = (shinDist > 1e-4f) ? (shinVec / shinDist) : Vec3{0.0f, -1.0f, 0.0f};
        Vec3 actualAnkle = kneeWorld + shinDir * RS_LIMB_L2[i];

        // Upper & lower leg segments preserve rest bone lengths with ZERO rest twist!
        Vec3 footFwdHint = dirToWorldYaw(segYaw, {0.0f, 0.0f, 1.0f});
        outBones[uIdx] = makeSegmentTransform(RS_HIP_REST[i], RS_KNEE_REST[i], hipWorld, kneeWorld, localPole, poleHint);
        outBones[lIdx] = makeSegmentTransform(RS_KNEE_REST[i], RS_PAW_REST[i], kneeWorld, actualAnkle, {0.0f, 0.0f, 1.0f}, footFwdHint);

        // Dedicated flat-to-ground paw + claw bone (12..15):
        // Claws sit 100% FLAT & STRAIGHT on the floor during stance, tilting only gently while lifted in the air!
        float lift = std::max(0.0f, pawTarget.y - (pos.y + 0.025f));
        float pawPitch = std::clamp(lift * 1.4f, 0.0f, 0.28f);
        Vec3 pawAnchor = {actualAnkle.x, std::max(pos.y + 0.015f, actualAnkle.y), actualAnkle.z};
        Vec3 restPawAnchor = {RS_PAW_REST[i].x, 0.015f, RS_PAW_REST[i].z};
        outBones[pIdx] = Mat4::translate(pawAnchor) *
                         Mat4::rotateY(segYaw) *
                         Mat4::rotateX(pawPitch) *
                         Mat4::translate(-restPawAnchor);
    }
}

void GameWorld::spawnRatStalkersInLoadedRegions() {
    // Unload stalkers from far regions
    int keepRadius = settings.streamRadius + 1;
    ratStalkers.erase(
        std::remove_if(ratStalkers.begin(), ratStalkers.end(),
                       [&](const RatStalker& rs) {
                           return std::abs(rs.regX - map.currentRegX) > keepRadius ||
                                  std::abs(rs.regZ - map.currentRegZ) > keepRadius;
                       }),
        ratStalkers.end());

    if (map.activeBiome != BiomeType::UtilityComplex) return;

    // Spawn solitary rat_stalker at each materialized CheckpointGate::StalkerPatrol spawn
    for (const auto& sp : map.stalkerSpawns) {
        bool exists = false;
        for (const auto& existing : ratStalkers) {
            if (existing.checkpointIdx == sp.checkpointIdx &&
                lengthSq(existing.homePos - sp.pos) < 4.0f) {
                exists = true;
                break;
            }
        }
        if (exists) continue;

        RatStalker st;
        st.pos = sp.pos;
        st.homePos = sp.pos;
        st.patrolDir = (lengthSq(sp.patrolDir) > 1e-4f) ? normalize(sp.patrolDir) : Vec3{0.0f, 0.0f, 1.0f};
        st.patrolSpan = sp.patrolSpan;
        st.checkpointIdx = sp.checkpointIdx;
        st.rngState = sp.seed | 1ULL;
        st.yaw = std::atan2(st.patrolDir.x, st.patrolDir.z);
        st.hp = settings.ratStalkerMaxHp;
        st.maxHp = settings.ratStalkerMaxHp;
        st.state = RatStalkerState::Patrol;
        st.patrolGoal = st.homePos + st.patrolDir * (st.patrolSpan * 0.5f);
        st.hasPatrolGoal = true;
        st.lastProgressPos = st.pos;
        st.regX = sp.regX;
        st.regZ = sp.regZ;
        st.initRigFromPose();
        ratStalkers.push_back(st);
    }
}

void GameWorld::damageRatStalker(RatStalker& st, float damage, const Vec3& /*hitDir*/,
                                 const Vec3& attackerPos, AudioEngine& audio) {
    if (st.state == RatStalkerState::Dead) return;
    st.hp -= damage;
    st.hurtFlash = 0.20f;

    if (st.hp <= 0.0f) {
        st.hp = 0.0f;
        st.state = RatStalkerState::Dead;
        st.speed = 0.0f;
        kills++;
        audio.play3D(SoundId::RatSqueal, st.pos, 1.0f, 0.25f, 0.5f);
        return;
    }

    audio.play3D(SoundId::RatSqueal, st.pos, 0.90f, 0.35f, 0.5f);

    // Wounded stalker retreats into darkness instead of acting like a cheap meat-shield
    if (st.hp <= st.maxHp * settings.ratStalkerRetreatHpRatio && st.retreatCooldown <= 0.0f) {
        st.state = RatStalkerState::RetreatWounded;
        st.stateTimer = 0.0f;
        st.retreatedOnce = true;
        st.retreatCooldown = 14.0f;
        // Pick retreat point away from attacker along patrol axis
        Vec3 away = st.pos - attackerPos;
        away.y = 0.0f;
        float sign = (dot(away, st.patrolDir) >= 0.0f) ? 1.0f : -1.0f;
        st.patrolGoal = st.homePos + st.patrolDir * (sign * st.patrolSpan);
        st.hasPatrolGoal = true;
    } else if (st.state != RatStalkerState::RetreatWounded) {
        st.state = RatStalkerState::Chase;
        st.investigatePos = attackerPos;
        st.hasInvestigatePos = true;
        st.investigateTimer = 8.0f;
    }
}

void GameWorld::updateRatStalkers(float dt, AudioEngine& audio) {
    if (ratStalkers.empty()) return;

    auto isWalkable = [&](float x, float z, float y) -> bool {
        int ix = static_cast<int>(std::floor(x));
        int iz = static_cast<int>(std::floor(z));
        int iy = static_cast<int>(std::floor(y + 0.1f));
        return map.world.getCell(ix, iy - 1, iz).isSolid() &&
               map.world.getBlock(ix, iy, iz) == BlockType::Air &&
               map.world.getBlock(ix, iy + 1, iz) == BlockType::Air;
    };

    auto isSpotClear = [&](float x, float z, float y, float rad) -> bool {
        return isWalkable(x, z, y) &&
               isWalkable(x - rad, z - rad, y) &&
               isWalkable(x + rad, z - rad, y) &&
               isWalkable(x - rad, z + rad, y) &&
               isWalkable(x + rad, z + rad, y);
    };

    const bool playerHidden = (playerHiddenLockerIdx() >= 0);

    for (auto& st : ratStalkers) {
        st.animTime += dt;
        if (st.hurtFlash > 0.0f) st.hurtFlash = std::max(0.0f, st.hurtFlash - dt);
        if (st.attackCooldown > 0.0f) st.attackCooldown = std::max(0.0f, st.attackCooldown - dt);
        if (st.retreatCooldown > 0.0f) st.retreatCooldown = std::max(0.0f, st.retreatCooldown - dt);

        if (!st.rigInitialized) st.initRigFromPose();

        if (st.state == RatStalkerState::Dead) {
            st.deathBlend = std::min(1.0f, st.deathBlend + dt * 3.2f);
            st.speed = 0.0f;
            continue;
        }

        Vec3 toPlayer = player.position - st.pos;
        float horizDistSq = toPlayer.x * toPlayer.x + toPlayer.z * toPlayer.z;
        float horizDist = std::sqrt(horizDistSq);
        bool sameFloor = (std::abs(toPlayer.y) < 2.2f);

        // Sleep distant stalkers (>90m) to save CPU
        if (horizDistSq > 90.0f * 90.0f) continue;

        // =====================================================================
        // 1. BLIND / WEAK-SIGHTED SENSORY PERCEPTION (Acoustics + Scent + Flashlight glare)
        // =====================================================================
        bool heardStimulus = false;
        Vec3 bestSoundPos{};
        float bestSoundPriority = -1.0f;

        if (!godInvisible && sameFloor) {
            // A) Systemic acoustic bus (coughing in gas, valve creaks, doors, footsteps), masked by steam!
            for (const auto& ev : acousticStimuli) {
                if (ev.age > 0.65f) continue;
                if (std::abs(ev.pos.y - st.pos.y) > 3.2f) continue;
                float effR = std::min(effectiveAcousticRadius(ev, st.pos), settings.ratStalkerHearRadius);
                if (effR <= 0.5f) continue;
                float dx = ev.pos.x - st.pos.x;
                float dz = ev.pos.z - st.pos.z;
                float d2 = dx * dx + dz * dz;
                if (d2 <= effR * effR) {
                    float prio = ev.loudness / (1.0f + std::sqrt(d2) * 0.15f);
                    if (prio > bestSoundPriority) {
                        bestSoundPriority = prio;
                        bestSoundPos = ev.pos;
                        heardStimulus = true;
                    }
                }
            }

            // B) Direct player movement noise (also attenuated by active steam!)
            if (playerNoiseTimer > 0.0f && playerNoiseRadius > 0.5f &&
                std::abs(playerNoisePos.y - st.pos.y) < 2.8f) {
                AcousticStimulus footEv{playerNoisePos, playerNoiseRadius, 0.8f, 0.0f, 1.0f, AcousticStimulusKind::Footstep};
                float effR = std::min(effectiveAcousticRadius(footEv, st.pos), settings.ratStalkerHearRadius);
                float dx = playerNoisePos.x - st.pos.x;
                float dz = playerNoisePos.z - st.pos.z;
                float d2 = dx * dx + dz * dz;
                if (d2 <= effR * effR) {
                    float prio = 0.8f / (1.0f + std::sqrt(d2) * 0.15f);
                    if (prio > bestSoundPriority) {
                        bestSoundPriority = prio;
                        bestSoundPos = playerNoisePos;
                        heardStimulus = true;
                    }
                }
            }

            // C) Scent & close-range proximity (stronger if player is bleeding!)
            float smellR = settings.ratStalkerSmellRadius + (playerBleeding ? 2.5f : 0.0f);
            bool sensedClose = !playerHidden && (horizDist <= smellR);
            // D) Weak vision: only notices bright flashlight beam at close range (<4.5m) with LOS
            if (!sensedClose && !playerHidden && flashlightOn && horizDist <= 4.5f) {
                Vec3 eye{st.pos.x, st.pos.y + 0.90f, st.pos.z};
                Vec3 pEye = player.detectionEyePosition();
                Vec3 d = pEye - eye;
                float dl = length(d);
                if (dl > 0.05f && raycastWorld(eye, d / dl, dl, nullptr, true) >= dl - 0.25f) {
                    sensedClose = true;
                }
            }

            if (st.state != RatStalkerState::RetreatWounded) {
                if (sensedClose) {
                    st.state = RatStalkerState::Chase;
                    st.investigatePos = player.position;
                    st.hasInvestigatePos = true;
                    st.investigateTimer = 7.0f;
                } else if (heardStimulus) {
                    st.investigatePos = bestSoundPos;
                    st.hasInvestigatePos = true;
                    st.investigateTimer = 8.5f;
                    if (st.state == RatStalkerState::Patrol) {
                        st.state = RatStalkerState::Investigate;
                        st.stateTimer = 0.0f;
                        audio.play3D(SoundId::RatWheek, st.pos, 0.80f, 0.20f, 0.5f);
                    }
                }
            }
        }

        // =====================================================================
        // 2. STATE MACHINE & MOVEMENT
        // =====================================================================
        st.stateTimer += dt;
        Vec3 moveGoal = st.patrolGoal;
        float moveSpeed = settings.ratStalkerPatrolSpeed;
        float wantCrouch = 0.15f;

        if (st.state == RatStalkerState::RetreatWounded) {
            moveSpeed = settings.ratStalkerChaseSpeed * 1.05f;
            wantCrouch = 0.35f;
            Vec3 toG = st.patrolGoal - st.pos;
            toG.y = 0.0f;
            if (lengthSq(toG) < 2.2f * 2.2f || st.stateTimer > 6.5f) {
                st.state = RatStalkerState::Patrol;
                st.stateTimer = 0.0f;
                // Partial recovery after slipping back into darkness
                st.hp = std::min(st.maxHp, st.hp + st.maxHp * 0.15f);
            }
        } else if (st.state == RatStalkerState::Attack) {
            moveSpeed = settings.ratStalkerChaseSpeed * 0.35f;
            moveGoal = player.position;
            wantCrouch = 0.45f;
            if (!st.attackHitDealt && st.stateTimer >= 0.20f) {
                st.attackHitDealt = true;
                if (!godMode && !godInvisible && !playerHidden && sameFloor && horizDist <= 2.15f) {
                    health = std::max(0.0f, health - settings.ratStalkerAttackDamage);
                    damageFlash = 0.85f;
                    audio.play(SoundId::PlayerHurt, 0.95f);
                    Rng bRng(st.rngState ^= (st.rngState << 13) ^ 0xB1EEDULL);
                    if (bRng.chance(settings.ratStalkerBleedChance)) {
                        playerBleeding = true;
                        hudNoticeText = "BLEEDING - USE BANDAGE!";
                        hudNoticeTimer = 2.6f;
                    }
                    if (health <= 0.0f) gameOver = true;
                }
            }
            if (st.stateTimer >= 0.52f) {
                st.state = RatStalkerState::Chase;
                st.stateTimer = 0.0f;
                st.attackCooldown = 1.15f;
            }
        } else if (st.state == RatStalkerState::Chase) {
            moveSpeed = settings.ratStalkerChaseSpeed;
            wantCrouch = 0.28f;
            if (!playerHidden && sameFloor && horizDist <= 1.75f && st.attackCooldown <= 0.0f) {
                st.state = RatStalkerState::Attack;
                st.stateTimer = 0.0f;
                st.attackHitDealt = false;
                audio.play3D(SoundId::RatSqueal, st.pos, 0.95f, 0.22f, 0.5f);
            } else {
                if (!playerHidden && sameFloor && horizDist <= settings.ratStalkerSmellRadius + 3.0f) {
                    st.investigatePos = player.position;
                    st.hasInvestigatePos = true;
                    st.investigateTimer = 5.5f;
                }
                moveGoal = st.investigatePos;
                st.investigateTimer -= dt;
                if (st.investigateTimer <= 0.0f || playerHidden) {
                    st.state = RatStalkerState::Investigate;
                    st.stateTimer = 0.0f;
                    st.investigateTimer = 4.5f;
                }
            }
        } else if (st.state == RatStalkerState::Investigate) {
            moveSpeed = settings.ratStalkerPatrolSpeed * 1.45f;
            wantCrouch = 0.30f;
            moveGoal = st.investigatePos;
            st.investigateTimer -= dt;
            Vec3 toI = st.investigatePos - st.pos;
            toI.y = 0.0f;
            if (lengthSq(toI) < 1.3f * 1.3f) {
                moveSpeed = 0.0f; // Pause and sniff/listen
            }
            if (st.investigateTimer <= 0.0f) {
                st.state = RatStalkerState::Patrol;
                st.stateTimer = 0.0f;
            }
        } else {
            // Patrol along outgoing checkpoint tunnel
            moveSpeed = settings.ratStalkerPatrolSpeed;
            Vec3 toG = st.patrolGoal - st.pos;
            toG.y = 0.0f;
            if (!st.hasPatrolGoal || lengthSq(toG) < 1.8f * 1.8f) {
                st.patrolDirSign = -st.patrolDirSign;
                st.patrolGoal = st.homePos + st.patrolDir * (st.patrolDirSign * st.patrolSpan * 0.5f);
                st.hasPatrolGoal = true;
            }
            moveGoal = st.patrolGoal;
        }

        // Steering & collision-safe locomotion
        Vec3 toGoal = moveGoal - st.pos;
        toGoal.y = 0.0f;
        float distG = length(toGoal);
        float actualSpeed = 0.0f;
        if (moveSpeed > 0.05f && distG > 0.15f) {
            Vec3 dir = toGoal / distG;
            float wantYaw = std::atan2(dir.x, dir.z);
            float diff = wrapAnglePi(wantYaw - st.yaw);
            float turnRateLimit = (st.state == RatStalkerState::Chase) ? 7.5f : 4.2f;
            float appliedYaw = std::clamp(diff, -turnRateLimit * dt, turnRateLimit * dt);
            st.yaw = wrapAnglePi(st.yaw + appliedYaw);
            // Smooth turnRate so spine & tail bend organically without sudden snaps during U-turns
            float rawTurnRate = (dt > 1e-4f) ? (appliedYaw / dt) : 0.0f;
            st.turnRate += (rawTurnRate - st.turnRate) * std::min(1.0f, dt * 6.0f);

            // Realistic quadruped turn-in-place speed modulation + foot-driven tetherBrake!
            float turnSlow = 1.0f - std::clamp((std::abs(diff) - 0.35f) / 1.4f, 0.0f, 0.58f);

            // Tether brake: if any grounded stance foot exceeds 92% reach, throttle CoM speed so legs drive the body!
            float maxLegRatio = 0.0f;
            Mat4 curRoot = Mat4::translate(st.pos) * Mat4::rotateY(st.yaw);
            for (int k = 0; k < 4; ++k) {
                if (!st.paws[k].initialized || st.paws[k].stepping) continue;
                Vec3 hipW = curRoot.transformPoint(RS_HIP_REST[k]);
                float distW = length(st.paws[k].lockedPos - hipW);
                float maxR = (RS_LIMB_L1[k] + RS_LIMB_L2[k]);
                maxLegRatio = std::max(maxLegRatio, distW / std::max(0.1f, maxR));
            }
            float tetherBrake = (maxLegRatio > 0.92f)
                              ? std::clamp(1.0f - (maxLegRatio - 0.92f) * 3.5f, 0.35f, 1.0f)
                              : 1.0f;

            float effSpeed = moveSpeed * turnSlow * tetherBrake;
            float step = effSpeed * dt;
            float nx = st.pos.x + std::sin(st.yaw) * step;
            float nz = st.pos.z + std::cos(st.yaw) * step;
            if (isSpotClear(nx, nz, st.pos.y, st.radius)) {
                st.pos.x = nx;
                st.pos.z = nz;
                actualSpeed = effSpeed;
            } else if (isSpotClear(nx, st.pos.z, st.pos.y, st.radius)) {
                st.pos.x = nx;
                actualSpeed = effSpeed * 0.65f;
            } else if (isSpotClear(st.pos.x, nz, st.pos.y, st.radius)) {
                st.pos.z = nz;
                actualSpeed = effSpeed * 0.65f;
            } else {
                // Bounce patrol direction if blocked by a corridor corner or wall
                st.stuckTimer += dt;
                if (st.stuckTimer > 0.35f) {
                    st.stuckTimer = 0.0f;
                    st.patrolDirSign = -st.patrolDirSign;
                    st.patrolGoal = st.homePos + st.patrolDir * (st.patrolDirSign * st.patrolSpan * 0.5f);
                }
            }
        }
        st.speed = actualSpeed;

        // Ambient stalking growls/clicks
        st.soundTimer -= dt;
        if (st.soundTimer <= 0.0f && horizDist < 26.0f) {
            st.soundTimer = (st.state == RatStalkerState::Chase) ? 1.4f : 4.2f;
            audio.play3D(SoundId::RatPurr, st.pos, 0.65f, 0.18f, 0.5f);
        }

        // =====================================================================
        // 3. HYBRID KEYFRAME GALLOP + PROCEDURAL 4-PAW IK LOCOMOTION
        // =====================================================================
        st.crouchBlend += (wantCrouch - st.crouchBlend) * std::min(1.0f, dt * 6.0f);
        const float wantGallop = (actualSpeed > 2.2f && st.state != RatStalkerState::Attack)
                               ? std::clamp((actualSpeed - 2.2f) / 1.2f, 0.0f, 1.0f)
                               : 0.0f;
        st.gallopBlend += (wantGallop - st.gallopBlend) * std::min(1.0f, dt * 5.5f);

        // Advance phase in [0, 1) proportional to actual distance traveled
        const float cycleDist = (st.gallopBlend > 0.5f) ? 2.90f : 1.75f;
        st.gaitPhase = std::fmod(st.gaitPhase + dt * (actualSpeed / cycleDist), 1.0f);
        if (st.gaitPhase < 0.0f) st.gaitPhase += 1.0f;

        const float gPelY = sampleCatmullRomLoop(StalkerGallopClip::pelvisY, st.gaitPhase);
        const float gChY  = sampleCatmullRomLoop(StalkerGallopClip::chestY,  st.gaitPhase);
        const float walkBob = std::sin(st.gaitPhase * 4.0f * PI) * (0.014f + 0.010f * std::min(actualSpeed / 2.2f, 1.0f));
        const float gallopBob = (gChY - 0.86f) * 0.65f + (gPelY - 0.72f) * 0.35f;
        st.bodyBobY = walkBob * (1.0f - st.gallopBlend) + gallopBob * st.gallopBlend;

        const float gPitch = (gChY - gPelY - 0.14f) * 0.55f;
        st.bodyPitch = (st.state == RatStalkerState::Attack)
                     ? 0.24f
                     : ((actualSpeed * 0.018f) * (1.0f - st.gallopBlend) + gPitch * st.gallopBlend);
        st.bodyRoll = std::sin(st.gaitPhase * 2.0f * PI) * 0.042f * (1.0f - 0.5f * st.gallopBlend)
                    * std::min(actualSpeed / 2.0f, 1.0f);
        st.tailSway = std::sin(st.animTime * (2.1f + actualSpeed * 0.7f)) * 0.28f;

        float wantHeadYaw = (st.state == RatStalkerState::Investigate)
                                ? std::sin(st.animTime * 2.6f) * 0.48f
                                : 0.0f;
        float wantHeadPitch = (st.state == RatStalkerState::Attack) ? 0.28f
                            : (st.state == RatStalkerState::Investigate) ? -0.12f
                            : (0.04f * (1.0f - st.gallopBlend));
        st.headYaw += (wantHeadYaw - st.headYaw) * std::min(1.0f, dt * 6.5f);
        st.headPitch += (wantHeadPitch - st.headPitch) * std::min(1.0f, dt * 6.5f);

        Mat4 rootM = Mat4::translate(st.pos) * Mat4::rotateY(st.yaw);
        Vec3 fwd{std::sin(st.yaw), 0.0f, std::cos(st.yaw)};
        // Physically speed-coupled procedural stepping (slower = careful short steps, faster = quick wide strides!)
        const float stepTrigger = std::clamp(0.28f + actualSpeed * 0.10f, 0.28f, 0.48f);
        const float walkStepDur = std::clamp(stepTrigger / std::max(actualSpeed * 1.15f, 0.45f), 0.18f, 0.50f);
        const float walkLiftH   = std::clamp(0.08f + actualSpeed * 0.028f, 0.08f, 0.16f);
        const float predictTime = walkStepDur * 1.08f;
        const float lookAheadDist = actualSpeed * predictTime;
        const float speedScale  = std::clamp(actualSpeed / 1.45f, 0.45f, 1.40f);
        // Exact natural lateral beat ordering: HL -> FL -> HR -> FR
        static constexpr int kWalkOrder[4] = {2, 0, 3, 1};

        for (int oi = 0; oi < 4; ++oi) {
            const int i = kWalkOrder[oi];
            auto& paw = st.paws[i];
            if (!paw.initialized) {
                Vec3 wp = rootM.transformPoint(RS_PAW_REST[i]);
                wp.y = st.pos.y;
                paw.worldPos = paw.lockedPos = paw.startPos = paw.targetPos = wp;
                paw.initialized = true;
            }
            // Keyframed gallop target in world space (exact 24-frame big-cat cycle!)
            const float gZ = sampleCatmullRomLoop(StalkerGallopClip::pawZ[i], st.gaitPhase);
            const float gY = std::max(0.0f, sampleCatmullRomLoop(StalkerGallopClip::pawY[i], st.gaitPhase));
            const Vec3 gallopTarget = rootM.transformPoint({RS_PAW_REST[i].x, gY, gZ});

            if (st.gallopBlend > 0.65f) {
                const bool isStance = (gY < 0.022f);
                if (isStance) {
                    // Pin exact world contact point on touchdown -> zero foot sliding during gallop push-off!
                    if (paw.stepping) {
                        paw.stepping = false;
                        paw.lockedPos = {gallopTarget.x, st.pos.y, gallopTarget.z};
                    }
                    // Safety unpin only if foot drifts past max limb reach
                    Vec3 hipW = rootM.transformPoint(RS_HIP_REST[i]);
                    float maxR = (RS_LIMB_L1[i] + RS_LIMB_L2[i]) * 1.05f;
                    if (length(paw.lockedPos - hipW) > maxR) {
                        paw.lockedPos = {gallopTarget.x, st.pos.y, gallopTarget.z};
                    }
                    paw.worldPos = paw.lockedPos;
                } else {
                    paw.stepping = true;
                    paw.worldPos = gallopTarget;
                    paw.lockedPos = gallopTarget;
                }
                paw.stepT = 0.0f;
            } else if (paw.stepping) {
                paw.stepT += dt / std::max(0.08f, paw.stepDuration);
                const float t = std::min(1.0f, paw.stepT);
                const float u = t * t * (3.0f - 2.0f * t); // smooth natural carry (exact HTML preview)
                paw.worldPos = {
                    paw.startPos.x + (paw.targetPos.x - paw.startPos.x) * u,
                    st.pos.y + std::sin(t * PI) * paw.liftHeight,
                    paw.startPos.z + (paw.targetPos.z - paw.startPos.z) * u
                };
                if (t >= 1.0f) {
                    paw.stepping = false;
                    paw.stepT = 0.0f;
                    paw.worldPos = {paw.targetPos.x, st.pos.y, paw.targetPos.z};
                    paw.lockedPos = paw.worldPos; // Exact world-space stance pin (ZERO sliding!)
                }
            } else {
                // STANCE: literally pinned to lockedPos — ZERO sliding mathematically!
                paw.worldPos = paw.lockedPos;

                // Measure distFromIdeal strictly from REST_LOCAL (NO double-counted strideLead!)
                Vec3 ideal = rootM.transformPoint(RS_PAW_REST[i]);
                ideal.y = st.pos.y;
                float distFromIdeal = std::hypot(ideal.x - paw.lockedPos.x, ideal.z - paw.lockedPos.z);

                int sameEnd = (i == 0) ? 1 : (i == 1) ? 0 : (i == 2) ? 3 : 2;
                int airborne = 0;
                for (int k = 0; k < 4; ++k) if (st.paws[k].stepping) ++airborne;
                bool canLift = (airborne < 2 && !st.paws[sameEnd].stepping) || distFromIdeal > stepTrigger * 1.45f;

                if (actualSpeed > 0.05f && distFromIdeal > stepTrigger && canLift) {
                    paw.stepping = true;
                    paw.stepT = 0.0f;
                    paw.stepDuration = walkStepDur;
                    paw.liftHeight = walkLiftH;
                    paw.startPos = paw.lockedPos;
                    // Broad, sweeping forward reach scaled by actual speed along predicted curved arc!
                    float leadExtra = ((i < 2) ? 0.16f : 0.05f) * speedScale;
                    float arcYaw = st.yaw + std::clamp(st.turnRate * predictTime * 0.6f, -0.38f, 0.38f);
                    Vec3 futFwd{std::sin(arcYaw), 0.0f, std::cos(arcYaw)};
                    Vec3 futPos = st.pos + futFwd * lookAheadDist;
                    Mat4 futRoot = Mat4::translate(futPos) * Mat4::rotateY(arcYaw);
                    paw.targetPos = futRoot.transformPoint({RS_PAW_REST[i].x, 0.0f, RS_PAW_REST[i].z + leadExtra});
                    paw.targetPos.y = st.pos.y;
                }
            }
            if (st.gallopBlend > 0.01f && st.gallopBlend <= 0.65f) {
                paw.worldPos = paw.worldPos * (1.0f - st.gallopBlend) + gallopTarget * st.gallopBlend;
            }
        }
    }
}

void GameWorld::gatherRatStalkerSkinnedTransforms(std::vector<RatStalkerRenderInstance>& outInstances,
                                                  const Frustum* frustum,
                                                  bool occludeWalls) const {
    outInstances.clear();
    outInstances.reserve(ratStalkers.size());
    bool crossSlab = !occludeWalls || canSeeAcrossBiomeSlab();
    bool camUpper = (player.eyePosition().y > 0.25f);

    for (const auto& st : ratStalkers) {
        if (!crossSlab && ((st.pos.y > 0.25f) != camUpper)) continue;
        Vec3 center{st.pos.x, st.pos.y + 0.65f, st.pos.z};
        if (frustum && !frustum->intersectsSphere(center, 1.55f)) continue;
        if (occludeWalls && !isEntityVisibleToPlayer(center, 0.65f, 0.65f)) continue;

        RatStalkerRenderInstance inst;
        st.computeBoneMatrices(inst.bones);
        inst.tint = (st.hurtFlash > 0.0f) ? Vec3{1.45f, 0.65f, 0.65f} : Vec3{1.0f, 1.0f, 1.0f};
        outInstances.push_back(inst);
    }
}

} // namespace mega
