#include "game/GameWorld.hpp"
#include "core/Rng.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <queue>
#include <random>
#include <unordered_map>

namespace mega {

namespace {

bool rayIntersectAABB(const Vec3& orig, const Vec3& dir, const AABB& b, float maxDist,
                      float& outT, Vec3* outNormal = nullptr) {
    float tmin = 0.0f;
    float tmax = maxDist;
    float o[3] = {orig.x, orig.y, orig.z};
    float d[3] = {dir.x, dir.y, dir.z};
    float mn[3] = {b.min.x, b.min.y, b.min.z};
    float mx[3] = {b.max.x, b.max.y, b.max.z};
    int hitAxis = -1;
    float hitSign = 1.0f;

    for (int i = 0; i < 3; ++i) {
        if (std::abs(d[i]) < 1e-6f) {
            if (o[i] < mn[i] || o[i] > mx[i]) return false;
        } else {
            float inv = 1.0f / d[i];
            float t1 = (mn[i] - o[i]) * inv;
            float t2 = (mx[i] - o[i]) * inv;
            float s = -1.0f;
            if (t1 > t2) {
                std::swap(t1, t2);
                s = 1.0f;
            }
            if (t1 > tmin) {
                tmin = t1;
                hitAxis = i;
                hitSign = s;
            }
            tmax = std::min(tmax, t2);
            if (tmin > tmax) return false;
        }
    }
    if (tmax < 0.0f) return false;
    outT = tmin;
    if (outNormal) {
        *outNormal = {0.0f, 1.0f, 0.0f};
        if (hitAxis == 0) *outNormal = {hitSign, 0.0f, 0.0f};
        else if (hitAxis == 1) *outNormal = {0.0f, hitSign, 0.0f};
        else if (hitAxis == 2) *outNormal = {0.0f, 0.0f, hitSign};
    }
    return true;
}

} // namespace

AABB WorldItem::worldBounds() const {
    Int3 sz = orient.applyToSize(itemBaseGridSize(type));
    float hx = sz.x * Backpack3D::CELL_SIZE * 0.5f;
    float hy = sz.y * Backpack3D::CELL_SIZE;
    float hz = sz.z * Backpack3D::CELL_SIZE * 0.5f;
    return {
        {pos.x - hx, pos.y, pos.z - hz},
        {pos.x + hx, pos.y + hy, pos.z + hz}
    };
}

AABB WorldMossPatch::worldBounds() const {
    float hw = width * 0.5f;
    float hh = height * 0.5f;
    if (normalX != 0) {
        return {{pos.x - 0.06f, pos.y - hh, pos.z - hw},
                {pos.x + 0.06f, pos.y + hh, pos.z + hw}};
    }
    return {{pos.x - hw, pos.y - hh, pos.z - 0.06f},
            {pos.x + hw, pos.y + hh, pos.z + 0.06f}};
}

namespace {

// Rest-pose anatomical landmarks of assets/models/horned_rat.obj (+Z forward, +X left, +Y up)
static const Vec3 RAT_REST_MARKERS[RAT_MARKER_COUNT] = {
    {0.0f, 0.230f,  0.180f}, // 0: Head
    {0.0f, 0.170f,  0.070f}, // 1: Chest
    {0.0f, 0.170f, -0.110f}, // 2: Pelvis
    {0.0f, 0.080f, -0.340f}, // 3: TailMid
    {0.0f, 0.360f, -0.520f}  // 4: TailTip
};

static constexpr float RAT_MARKER_RADII[RAT_MARKER_COUNT] = {
    0.075f, 0.095f, 0.095f, 0.050f, 0.040f
};

// Rest-pose shoulder/hip roots and paw soles for 0=FL, 1=FR, 2=HL, 3=HR
static const Vec3 RAT_REST_LIMB_ROOT[4] = {
    { 0.050f, 0.175f,  0.088f}, // FL shoulder
    {-0.050f, 0.175f,  0.088f}, // FR shoulder (exact mirror of FL)
    { 0.066f, 0.172f, -0.115f}, // HL hip
    {-0.066f, 0.172f, -0.105f}  // HR hip
};

static const Vec3 RAT_REST_PAW[4] = {
    { 0.042f, 0.005f,  0.138f}, // FL paw
    {-0.042f, 0.005f,  0.138f}, // FR paw (exact mirror of FL, flat on floor)
    { 0.056f, 0.006f, -0.095f}, // HL paw
    {-0.056f, 0.006f, -0.080f}  // HR paw
};

Mat4 makeBasisMat4(const Vec3& colX, const Vec3& colY, const Vec3& colZ, const Vec3& trans = {}) {
    Mat4 m = Mat4::identity();
    m.m[0] = colX.x; m.m[1] = colX.y; m.m[2]  = colX.z; m.m[3]  = 0.0f;
    m.m[4] = colY.x; m.m[5] = colY.y; m.m[6]  = colY.z; m.m[7]  = 0.0f;
    m.m[8] = colZ.x; m.m[9] = colZ.y; m.m[10] = colZ.z; m.m[11] = 0.0f;
    m.m[12] = trans.x; m.m[13] = trans.y; m.m[14] = trans.z; m.m[15] = 1.0f;
    return m;
}

// Rigidly places a rest-pose body chunk at worldPivot oriented along fwdWorld & upHintWorld
Mat4 buildOrientedChunkBone(const Vec3& restPivot, const Vec3& worldPivot,
                            const Vec3& fwdWorld, const Vec3& upHintWorld, float uniformScale = 1.0f) {
    Vec3 F = (lengthSq(fwdWorld) > 1e-6f) ? normalize(fwdWorld) : Vec3{0.0f, 0.0f, 1.0f};
    Vec3 upH = (lengthSq(upHintWorld) > 1e-6f) ? normalize(upHintWorld) : Vec3{0.0f, 1.0f, 0.0f};
    if (std::abs(dot(F, upH)) > 0.96f) {
        upH = (std::abs(F.y) < 0.9f) ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
    }
    Vec3 L = normalize(cross(upH, F)); // +X left in model space
    Vec3 U = cross(F, L);
    Mat4 R = makeBasisMat4(L * uniformScale, U * uniformScale, F * uniformScale, worldPivot);
    return R * Mat4::translate(-restPivot);
}

// Maps rest segment (restA -> restB) onto world segment (worldA -> worldB) with volume-preserving stretch
Mat4 buildSegmentChainBone(const Vec3& restA, const Vec3& restB,
                           const Vec3& worldA, const Vec3& worldB,
                           const Vec3& leftWorldHint,
                           float minAxialScale, float maxAxialScale) {
    Vec3 vRest = restB - restA;
    float lenRest = std::max(length(vRest), 1e-4f);
    Vec3 uRest = vRest / lenRest;
    Vec3 zRest = normalize(cross(Vec3{1.0f, 0.0f, 0.0f}, uRest));
    Vec3 xRest = cross(uRest, zRest);
    // R_rest^T (transpose of [xRest | uRest | zRest])
    Mat4 rRestT = Mat4::identity();
    rRestT.m[0] = xRest.x; rRestT.m[4] = xRest.y; rRestT.m[8]  = xRest.z;
    rRestT.m[1] = uRest.x; rRestT.m[5] = uRest.y; rRestT.m[9]  = uRest.z;
    rRestT.m[2] = zRest.x; rRestT.m[6] = zRest.y; rRestT.m[10] = zRest.z;

    Vec3 vWorld = worldB - worldA;
    float lenWorld = std::max(length(vWorld), 1e-4f);
    Vec3 uWorld = vWorld / lenWorld;
    Vec3 lHint = (lengthSq(leftWorldHint) > 1e-6f) ? normalize(leftWorldHint) : Vec3{1.0f, 0.0f, 0.0f};
    if (std::abs(dot(uWorld, lHint)) > 0.94f) {
        lHint = (std::abs(uWorld.y) < 0.9f) ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{0.0f, 0.0f, 1.0f};
    }
    Vec3 zWorld = normalize(cross(lHint, uWorld));
    Vec3 xWorld = cross(uWorld, zWorld);

    float sAxial = std::clamp(lenWorld / lenRest, minAxialScale, maxAxialScale);
    float sRadial = 1.0f / std::sqrt(std::clamp(sAxial, 0.72f, 1.28f));

    Mat4 rWorldScaled = makeBasisMat4(xWorld * sRadial, uWorld * sAxial, zWorld * sRadial, worldA);
    return rWorldScaled * rRestT * Mat4::translate(-restA);
}

} // namespace

void WorldCreature::initMarkersFromPose() {
    Vec3 fwd{std::sin(yaw), 0.0f, std::cos(yaw)};
    Vec3 left{std::cos(yaw), 0.0f, -std::sin(yaw)};
    for (int i = 0; i < RAT_MARKER_COUNT; ++i) {
        const Vec3& rm = RAT_REST_MARKERS[i];
        markers[i].pos = pos + left * rm.x + Vec3{0.0f, rm.y, 0.0f} + fwd * rm.z;
        markers[i].vel = {};
        markers[i].radius = RAT_MARKER_RADII[i];
    }
    headLookDir = fwd;

    // Initialize 4 paws in staggered quadrupedal stance (FR & HL slightly trailing so diagonal pairs alternate cleanly!)
    static constexpr float STAGGER_Z[4] = {0.03f, -0.05f, -0.04f, 0.03f};
    static constexpr float SIDE_X[4]    = {0.048f, -0.048f, 0.060f, -0.060f};
    for (int k = 0; k < 4; ++k) {
        const Vec3& parentPos = (k < 2) ? markers[1].pos : markers[2].pos;
        float baseFwd = (k < 2) ? 0.055f : 0.015f;
        paws[k].worldPos = {
            parentPos.x + left.x * SIDE_X[k] + fwd.x * (baseFwd + STAGGER_Z[k]),
            pos.y,
            parentPos.z + left.z * SIDE_X[k] + fwd.z * (baseFwd + STAGGER_Z[k])
        };
        paws[k].startPos = paws[k].worldPos;
        paws[k].targetPos = paws[k].worldPos;
        paws[k].stepping = false;
        paws[k].stepT = 0.0f;
        paws[k].initialized = true;
    }
    markersInitialized = true;
}

AABB WorldCreature::worldBounds() const {
    if (state == RatState::Dead && ragdoll.active) {
        Vec3 mn{1e9f, 1e9f, 1e9f};
        Vec3 mx{-1e9f, -1e9f, -1e9f};
        for (const auto& n : ragdoll.nodes) {
            float r = n.radius + 0.08f;
            mn.x = std::min(mn.x, n.pos.x - r);
            mn.y = std::min(mn.y, n.pos.y - r);
            mn.z = std::min(mn.z, n.pos.z - r);
            mx.x = std::max(mx.x, n.pos.x + r);
            mx.y = std::max(mx.y, n.pos.y + r);
            mx.z = std::max(mx.z, n.pos.z + r);
        }
        return {mn, mx};
    }
    if (markersInitialized) {
        Vec3 mn = pos - Vec3{0.25f, 0.0f, 0.25f};
        Vec3 mx = pos + Vec3{0.25f, 0.44f, 0.25f};
        for (int i = 0; i < 3; ++i) {
            float r = markers[i].radius + 0.08f;
            mn.x = std::min(mn.x, markers[i].pos.x - r);
            mn.y = std::min(mn.y, markers[i].pos.y - r);
            mn.z = std::min(mn.z, markers[i].pos.z - r);
            mx.x = std::max(mx.x, markers[i].pos.x + r);
            mx.y = std::max(mx.y, markers[i].pos.y + r + 0.14f);
            mx.z = std::max(mx.z, markers[i].pos.z + r);
        }
        return {mn, mx};
    }
    return {
        {pos.x - 0.30f, pos.y, pos.z - 0.30f},
        {pos.x + 0.30f, pos.y + (state == RatState::Dead ? 0.28f : 0.46f), pos.z + 0.30f}
    };
}

Mat4 WorldCreature::rootTransform() const {
    if (state == RatState::Dead && ragdoll.active) {
        const Vec3& chest  = ragdoll.nodes[1].pos;
        const Vec3& pelvis = ragdoll.nodes[2].pos;
        Vec3 mid = (chest + pelvis) * 0.5f;
        Vec3 fwd = chest - pelvis;
        float fLen = length(fwd);
        float rYaw = yaw;
        float rPitch = 0.0f;
        if (fLen > 0.01f) {
            fwd = fwd / fLen;
            rYaw = std::atan2(fwd.x, fwd.z);
            rPitch = -std::asin(std::clamp(fwd.y, -0.92f, 0.92f));
        }
        return Mat4::translate({mid.x, std::max(pos.y + 0.06f, mid.y - 0.05f), mid.z})
             * Mat4::rotateY(rYaw)
             * Mat4::rotateX(rPitch)
             * Mat4::rotateZ(ragdoll.rollAngle);
    }
    if (state == RatState::Dead) {
        return Mat4::translate({pos.x, pos.y + 0.11f, pos.z})
             * Mat4::rotateY(yaw)
             * Mat4::rotateZ(PI * 0.5f);
    }
    if (markersInitialized) {
        Vec3 spine = markers[1].pos - markers[2].pos;
        float sLen = length(spine);
        Vec3 fwd = (sLen > 1e-4f) ? (spine / sLen) : Vec3{std::sin(yaw), 0.0f, std::cos(yaw)};
        float mYaw = std::atan2(fwd.x, fwd.z);
        float mPitch = -std::asin(std::clamp(fwd.y, -0.85f, 0.85f));
        Vec3 mid = (markers[1].pos + markers[2].pos) * 0.5f;
        return Mat4::translate({mid.x, mid.y - 0.17f, mid.z})
             * Mat4::rotateY(mYaw)
             * Mat4::rotateX(mPitch)
             * Mat4::rotateZ(bodyRoll);
    }
    return Mat4::translate(pos) * Mat4::rotateY(yaw);
}

void WorldCreature::computeBoneMatrices(std::array<Mat4, RAT_BONE_COUNT>& outBones,
                                        const std::vector<RatBurrowPlacement>* /*burrows*/) const {
    // Gather active world-space markers & paw positions (if uninitialized on a standalone test struct, synthesize from state!)
    Vec3 mPos[RAT_MARKER_COUNT];
    Vec3 pawPos[4];
    Vec3 hLook = headLookDir;
    float rollAngle = (state == RatState::Dead && ragdoll.active) ? ragdoll.rollAngle : bodyRoll;
    float tuckScale = 1.0f;

    if (state == RatState::Dead && ragdoll.active) {
        for (int i = 0; i < RAT_MARKER_COUNT; ++i) mPos[i] = ragdoll.nodes[i].pos;
        Vec3 sp = mPos[1] - mPos[2];
        Vec3 fwd = (lengthSq(sp) > 1e-5f) ? normalize(sp) : Vec3{std::sin(yaw), 0.0f, std::cos(yaw)};
        Vec3 upR{-std::sin(rollAngle) * fwd.z, std::cos(rollAngle), std::sin(rollAngle) * fwd.x};
        Vec3 leftR = normalize(cross(upR, fwd));
        hLook = (lengthSq(mPos[0] - mPos[1]) > 1e-5f) ? normalize(mPos[0] - mPos[1]) : fwd;
        // Limp paws rest on floor or dangle beneath rolled shoulders/hips
        for (int k = 0; k < 4; ++k) {
            const Vec3& rootM = (k < 2) ? mPos[1] : mPos[2];
            float side = (k % 2 == 0) ? 0.052f : -0.052f;
            Vec3 sh = rootM + leftR * side;
            pawPos[k] = {sh.x + leftR.x * (side * 0.45f), std::max(pos.y + 0.01f, sh.y - 0.13f), sh.z + leftR.z * (side * 0.45f)};
        }
    } else if (markersInitialized) {
        for (int i = 0; i < RAT_MARKER_COUNT; ++i) mPos[i] = markers[i].pos;
        for (int k = 0; k < 4; ++k) pawPos[k] = paws[k].worldPos;
        if (state == RatState::EnteringBurrow) {
            float t = std::clamp(stateTimer / 0.24f, 0.0f, 1.0f);
            if (t > 0.72f) tuckScale = 1.0f - 0.42f * ((t - 0.72f) / 0.28f);
        }
    } else {
        // Fallback synthesis from (pos, yaw, state, gaitPhase, stateTimer) when markers weren't stepped yet
        Vec3 fwd{std::sin(yaw), 0.0f, std::cos(yaw)};
        Vec3 left{std::cos(yaw), 0.0f, -std::sin(yaw)};
        for (int i = 0; i < RAT_MARKER_COUNT; ++i) {
            const Vec3& rm = RAT_REST_MARKERS[i];
            mPos[i] = pos + left * rm.x + Vec3{0.0f, rm.y, 0.0f} + fwd * rm.z;
        }
        hLook = fwd;
        for (int k = 0; k < 4; ++k) {
            float side = (k % 2 == 0) ? 0.052f : -0.052f;
            float baseZ = (k < 2) ? 0.125f : -0.095f;
            pawPos[k] = pos + left * side + fwd * baseZ;
        }
        if (state == RatState::Roaming) {
            float s = std::sin(gaitPhase);
            pawPos[0] += fwd * (0.05f * s) + Vec3{0.0f, std::max(0.0f, s) * 0.03f, 0.0f};
            pawPos[3] += fwd * (0.05f * s) + Vec3{0.0f, std::max(0.0f, s) * 0.03f, 0.0f};
            pawPos[1] -= fwd * (0.05f * s) - Vec3{0.0f, std::max(0.0f, -s) * 0.03f, 0.0f};
            pawPos[2] -= fwd * (0.05f * s) - Vec3{0.0f, std::max(0.0f, -s) * 0.03f, 0.0f};
            mPos[4] += left * (0.05f * std::sin(gaitPhase - 0.7f));
        } else if (state == RatState::Fleeing) {
            float s = std::sin(gaitPhase);
            mPos[1].y += 0.035f * s;
            mPos[2].y -= 0.025f * s;
            mPos[4].y -= 0.14f; // Flattened sprint tail
            pawPos[0] += fwd * (0.11f * s) + Vec3{0.0f, std::max(0.0f, std::cos(gaitPhase)) * 0.06f, 0.0f};
            pawPos[1] += fwd * (0.11f * std::sin(gaitPhase + 0.35f)) + Vec3{0.0f, std::max(0.0f, std::cos(gaitPhase + 0.35f)) * 0.06f, 0.0f};
            pawPos[2] -= fwd * (0.11f * s) - Vec3{0.0f, std::max(0.0f, -std::cos(gaitPhase)) * 0.06f, 0.0f};
            pawPos[3] -= fwd * (0.11f * std::sin(gaitPhase + 0.35f)) - Vec3{0.0f, std::max(0.0f, -std::cos(gaitPhase + 0.35f)) * 0.06f, 0.0f};
        } else if (state == RatState::Emerging) {
            float t = std::clamp(stateTimer / 0.24f, 0.0f, 1.0f);
            float scan = std::sin(t * PI * 2.5f) * (1.0f - t);
            hLook = normalize(fwd + left * (0.55f * scan) + Vec3{0.0f, 0.15f * (1.0f - t), 0.0f});
            mPos[0] += left * (0.045f * scan) - Vec3{0.0f, 0.03f * (1.0f - t), 0.0f};
            mPos[2] -= fwd * (0.06f * (1.0f - t)) + Vec3{0.0f, 0.04f * (1.0f - t), 0.0f};
            pawPos[0] += fwd * (0.06f * std::sin(t * 20.0f));
            pawPos[2] -= fwd * (0.07f * (1.0f - t));
        } else if (state == RatState::EnteringBurrow) {
            float t = std::clamp(stateTimer / 0.24f, 0.0f, 1.0f);
            hLook = normalize(fwd - Vec3{0.0f, 0.42f * std::sin(t * PI), 0.0f});
            mPos[0].y -= 0.06f * std::sin(t * PI);
            mPos[2].y += 0.03f * std::sin(t * PI);
            pawPos[0] -= fwd * (0.06f * std::sin(t * 24.0f));
            pawPos[2] -= fwd * (0.09f * std::sin(t * PI));
            if (t > 0.72f) tuckScale = 1.0f - 0.42f * ((t - 0.72f) / 0.28f);
        }
    }

    // Derive orthonormal world frames directly from the 5 body-chunk markers
    Vec3 pelvisFwd = mPos[1] - mPos[2];
    if (lengthSq(pelvisFwd) < 1e-6f) pelvisFwd = {std::sin(yaw), 0.0f, std::cos(yaw)};
    pelvisFwd = normalize(pelvisFwd);

    Vec3 chestFwd = (mPos[0] - mPos[2]);
    if (lengthSq(chestFwd) < 1e-6f) chestFwd = pelvisFwd;
    chestFwd = normalize(chestFwd);

    Vec3 headFwd = (lengthSq(hLook) > 1e-6f) ? normalize(hLook) : chestFwd;

    auto rolledUp = [](const Vec3& fwdAxis, float rAng) -> Vec3 {
        Vec3 worldUp{0.0f, 1.0f, 0.0f};
        Vec3 lAxis = (std::abs(fwdAxis.y) < 0.95f) ? normalize(cross(worldUp, fwdAxis)) : Vec3{1.0f, 0.0f, 0.0f};
        Vec3 uAxis = cross(fwdAxis, lAxis);
        return uAxis * std::cos(rAng) + lAxis * std::sin(rAng);
    };

    Vec3 chestUp  = rolledUp(chestFwd, rollAngle);
    Vec3 pelvisUp = rolledUp(pelvisFwd, rollAngle);
    Vec3 headUp   = rolledUp(headFwd, rollAngle * 0.65f);

    // 0: Head, 1: Chest, 2: Pelvis
    outBones[0] = buildOrientedChunkBone(RAT_REST_MARKERS[0], mPos[0], headFwd,   headUp,   tuckScale);
    outBones[1] = buildOrientedChunkBone(RAT_REST_MARKERS[1], mPos[1], chestFwd,  chestUp,  tuckScale);
    outBones[2] = buildOrientedChunkBone(RAT_REST_MARKERS[2], mPos[2], pelvisFwd, pelvisUp, tuckScale);

    Vec3 pelvisLeft = normalize(cross(pelvisUp, pelvisFwd));
    Vec3 chestLeft  = normalize(cross(chestUp, chestFwd));

    // 3: TailBase & 4: TailCurl — computed in Pelvis's own local coordinate frame so yaw/roll NEVER twists
    //    the sculpted spiral tail upside-down, and BFS arc-length skinning bends smoothly with zero tearing!
    auto localPivotRot = [](const Vec3& pivot, float pitchX, float yawY) -> Mat4 {
        return Mat4::translate(pivot)
             * Mat4::rotateY(yawY)
             * Mat4::rotateX(pitchX)
             * Mat4::translate(-pivot);
    };

    const Vec3 restTailRoot{0.0f, 0.076f, -0.262f};
    const Vec3 restTailMid {0.0f, 0.169f, -0.495f};
    Vec3 worldTailRoot = outBones[2].transformPoint(restTailRoot);

    Vec3 dTail0 = mPos[3] - worldTailRoot;
    float back0 = std::max(0.06f, dot(dTail0, -pelvisFwd));
    float lat0  = dot(dTail0, pelvisLeft);
    float up0   = dot(dTail0, pelvisUp);
    // Rest TailMid is at dy = +0.004 relative to restTailRoot -> rest elevation ~ 0.02 rad
    float tailYaw0   = std::clamp(std::atan2(lat0, back0), -0.55f, 0.55f);
    float tailPitch0 = std::clamp(-(std::atan2(up0, back0) - 0.02f) * 0.75f, -0.42f, 0.48f);

    Vec3 dTail1 = mPos[4] - mPos[3];
    float back1 = std::max(0.06f, dot(dTail1, -pelvisFwd));
    float lat1  = dot(dTail1, pelvisLeft);
    float up1   = dot(dTail1, pelvisUp);
    // Rest TailTip rises dy = +0.28 over dz = 0.18 (~1.0 rad upward); droop/flatten lowers pitch1
    float tailYaw1   = std::clamp(std::atan2(lat1, back1) * 0.65f, -0.48f, 0.48f);
    float tailPitch1 = std::clamp(-(std::atan2(up1, back1) - 1.00f) * 0.55f, -0.35f, 0.52f);

    outBones[3] = outBones[2] * localPivotRot(restTailRoot, tailPitch0, tailYaw0);
    outBones[4] = outBones[3] * localPivotRot(restTailMid,  tailPitch1, tailYaw1);

    // 5..6: Front-Left & Front-Right Legs (keep cross-section radial scale = 1.0 so limbs never look spindly!)
    for (int k = 0; k < 2; ++k) {
        Vec3 shoulderWorld = outBones[1].transformPoint(RAT_REST_LIMB_ROOT[k]);
        Vec3 targetPawWorld = pawPos[k] + Vec3{0.0f, 0.005f, 0.0f};
        Vec3 vRest = RAT_REST_PAW[k] - RAT_REST_LIMB_ROOT[k];
        float lenRest = std::max(length(vRest), 1e-4f);
        Vec3 uRest = vRest / lenRest;
        Vec3 zRest = normalize(cross(Vec3{1.0f, 0.0f, 0.0f}, uRest));
        Vec3 xRest = cross(uRest, zRest);
        Mat4 rRestT = Mat4::identity();
        rRestT.m[0] = xRest.x; rRestT.m[4] = xRest.y; rRestT.m[8]  = xRest.z;
        rRestT.m[1] = uRest.x; rRestT.m[5] = uRest.y; rRestT.m[9]  = uRest.z;
        rRestT.m[2] = zRest.x; rRestT.m[6] = zRest.y; rRestT.m[10] = zRest.z;

        Vec3 vWorld = targetPawWorld - shoulderWorld;
        float lenWorld = std::max(length(vWorld), 1e-4f);
        Vec3 uWorld = vWorld / lenWorld;
        Vec3 lHint = (std::abs(dot(uWorld, chestLeft)) < 0.94f) ? chestLeft : Vec3{0.0f, 1.0f, 0.0f};
        Vec3 zWorld = normalize(cross(lHint, uWorld));
        Vec3 xWorld = cross(uWorld, zWorld);
        float sAxial = std::clamp(lenWorld / lenRest, 0.80f * tuckScale, 1.28f * tuckScale);
        Mat4 rWorld = makeBasisMat4(xWorld * tuckScale, uWorld * sAxial, zWorld * tuckScale, shoulderWorld);
        outBones[5 + k] = rWorld * rRestT * Mat4::translate(-RAT_REST_LIMB_ROOT[k]);
    }

    // 7..10: Articulated 2-part Hind Legs (7=HL_Thigh, 8=HL_Foot, 9=HR_Thigh, 10=HR_Foot)
    // Thigh connects hip -> ankle; Foot attaches at ankle and stays flat on the floor (or droops slightly mid-swing)!
    static const Vec3 REST_HIND_HIP[2]   = {{ 0.066f, 0.168f, -0.115f}, {-0.066f, 0.168f, -0.105f}};
    static const Vec3 REST_HIND_ANKLE[2] = {{ 0.060f, 0.020f, -0.148f}, {-0.060f, 0.020f, -0.132f}};
    for (int h = 0; h < 2; ++h) {
        int pawIdx = 2 + h;
        Vec3 hipWorld = outBones[2].transformPoint(REST_HIND_HIP[h]);
        Vec3 pWorld = pawPos[pawIdx];
        // Ankle sits slightly behind & above the toes along pelvisFwd
        Vec3 ankleWorld = pWorld - pelvisFwd * 0.052f + Vec3{0.0f, 0.018f, 0.0f};

        outBones[7 + h * 2] = buildSegmentChainBone(REST_HIND_HIP[h], REST_HIND_ANKLE[h],
                                                    hipWorld, ankleWorld,
                                                    pelvisLeft, 0.78f * tuckScale, 1.22f * tuckScale);

        // Keep hind foot flat on the ground when planted; pitch toes down slightly when lifted in swing arc
        float airLift = std::clamp((pWorld.y - pos.y) / 0.06f, 0.0f, 1.0f);
        Vec3 footFwd = normalize(pelvisFwd - pelvisUp * (0.32f * airLift));
        outBones[8 + h * 2] = buildOrientedChunkBone(REST_HIND_ANKLE[h], ankleWorld,
                                                     footFwd, pelvisUp, tuckScale);
    }
}

AABB HingeDoor::worldBounds() const {
    if (isHatch) {
        Mat4 m = Mat4::translate(hingePos) * Mat4::rotateY(closedYaw) * Mat4::rotateX(-angle);
        float halfT = thickness * 0.5f + 0.02f;
        Vec3 mn{1e9f, 1e9f, 1e9f};
        Vec3 mx{-1e9f, -1e9f, -1e9f};
        for (float lx : {0.0f, width}) {
            for (float ly : {-halfT, halfT}) {
                for (float lz : {0.0f, height}) {
                    Vec3 p = m.transformPoint({lx, ly, lz});
                    mn.x = std::min(mn.x, p.x); mn.y = std::min(mn.y, p.y); mn.z = std::min(mn.z, p.z);
                    mx.x = std::max(mx.x, p.x); mx.y = std::max(mx.y, p.y); mx.z = std::max(mx.z, p.z);
                }
            }
        }
        return {mn, mx};
    }
    float y = currentYaw();
    float c = std::cos(y), s = std::sin(y);
    // Door extends along local +X (width) and local +-Z (thickness/2)
    float dx = c * width;
    float dz = -s * width;
    float pad = thickness * 0.5f + 0.03f;
    float minX = std::min(hingePos.x, hingePos.x + dx) - pad;
    float maxX = std::max(hingePos.x, hingePos.x + dx) + pad;
    float minZ = std::min(hingePos.z, hingePos.z + dz) - pad;
    float maxZ = std::max(hingePos.z, hingePos.z + dz) + pad;
    return {{minX, hingePos.y, minZ}, {maxX, hingePos.y + height, maxZ}};
}

void GameWorld::startNewRun(uint64_t seed) {
    baseSeed = seed;
    depth = 1;
    health = settings.maxHealth;
    hunger = settings.maxHunger;
    thirst = settings.maxThirst;
    energy = settings.maxEnergy;
    oxygen = 100.0f;
    ammo = 48;
    kills = 0;
    inventory = Inventory{};
    backpack.clear();
    backpackMode = BackpackMode::OnBack;
    backpackViewYaw = 0.0f;
    backpackViewPitch = 0.0f;
    hasHeldItem = false;
    heldPlaceMode = false;
    heldItemDurability = 0;
    meleeSwingTimer = 0.0f;
    meleeCooldown = 0.0f;
    consumeLmbHeld = false;
    consumePendingRestore = 0.0f;
    resetHeldConsumableState(false);
    draggingItem = false;
    dragItemDurability = 0;
    dragOriginBackpackId = -1;
    dragFromWorld = false;
    hoveredBackpackItemId = -1;
    hoveredBackpackBlocked = false;
    hoveredGroundedBackpack = false;
    placementPreview = GhostPreviewState{};
    availableCrafts.clear();
    lockpick.close();
    mossMinigame.close();
    flashlightOn = false;
    inventoryOpen = false;
    hoveredDoorIdx = -1;
    hoveredItemIdx = -1;
    hoveredMossIdx = -1;
    hoveredCreatureIdx = -1;
    grabbedDoorIdx = -1;
    playerAnim = PlayerAnimState{};
    playerStepDist = 0.0f;
    playerWasGrounded = true;
    prevPlayerVelY = 0.0f;
    playerNoiseTimer = 0.0f;
    playerNoiseRadius = 0.0f;
    burrowRespawns.clear();
    hudNoticeTimer = 0.0f;
    hudNoticeText.clear();
    weapon = WeaponType::Bolter;
    gameOver = false;
    damageFlash = 0.0f;
    generateLevel(seed);
}

void GameWorld::generateLevel(uint64_t seed) {
    map = MegaGenerator::generate(seed, settings);
    player.position = map.spawnPos;
    player.velocity = {0.0f, 0.0f, 0.0f};
    player.yaw = -PI * 0.5f; // Face West toward the table with Flashlight, Batteries & Lockpicks
    player.pitch = 0.0f;
    player.grounded = true;
    player.crouched = false;
    player.currentHeight = cfg::PLAYER_HEIGHT;
    player.currentEyeY = cfg::PLAYER_EYE_Y;
    player.leanAmount = 0.0f;
    player.currentLeanOffset = 0.0f;
    worldStreamChanged = true;

    enemies.clear();
    doors.clear();
    worldItems.clear();
    mossPatches.clear();
    creatures.clear();
    burrowRespawns.clear();
    pickups.clear();

    // Starter Room specimen of the 3D Horned Rat (1 grid square = 5cm scale!) in SW corner for immediate inspection!
    {
        WorldCreature starterRat;
        starterRat.pos = {56.45f, 1.0f, 59.55f};
        starterRat.yaw = 2.35f;
        starterRat.floorY = 1.0f;
        starterRat.state = RatState::Roaming;
        creatures.push_back(starterRat);
    }
    projectiles.clear();
    particles.clear();

    // 1) 2-meter Metal Exit Door leading East out of starter room (x=61.0, z=58..59) into spineNS1
    // Locked with a 0%-break-chance lockpick cylinder
    HingeDoor exitDoor;
    exitDoor.hingePos = {61.05f, 1.0f, 58.0f};
    exitDoor.width = 1.0f;
    exitDoor.height = 2.0f;
    exitDoor.thickness = 0.09f;
    exitDoor.closedYaw = -PI * 0.5f; // +X rotated by -PI/2 lies along +Z (58.0 .. 59.0)
    exitDoor.openSign = 1.0f;        // Swings outward into corridor (+X)
    exitDoor.maxAngle = 1.85f;
    exitDoor.isCabinet = false;
    exitDoor.isExitDoor = true;
    exitDoor.locked = true;
    exitDoor.lockSeed = seed ^ 0xE17D00BULL;
    doors.push_back(exitDoor);

    // 2) Double Hinged Cabinet Doors on the Food/Water cabinet against the North wall (x=57.36..58.64, z=56.05)
    HingeDoor cabLeft;
    cabLeft.hingePos = {57.36f, 1.04f, 56.05f};
    cabLeft.width = 0.635f;
    cabLeft.height = 1.76f;
    cabLeft.thickness = 0.05f;
    cabLeft.closedYaw = 0.0f;        // Extends along +X (57.36 .. 58.00)
    cabLeft.openSign = -1.0f;        // Swings open into room (+Z)
    cabLeft.maxAngle = 1.85f;
    cabLeft.isCabinet = true;
    int cabLeftIdx = static_cast<int>(doors.size());
    doors.push_back(cabLeft);

    HingeDoor cabRight;
    cabRight.hingePos = {58.64f, 1.04f, 56.05f};
    cabRight.width = 0.635f;
    cabRight.height = 1.76f;
    cabRight.thickness = 0.05f;
    cabRight.closedYaw = PI;         // Extends along -X (58.64 .. 58.00)
    cabRight.openSign = 1.0f;        // Swings open into room (+Z)
    cabRight.maxAngle = 1.85f;
    cabRight.isCabinet = true;
    cabRight.linkedDoorIdx = cabLeftIdx;
    int cabRightIdx = static_cast<int>(doors.size());
    doors[cabLeftIdx].linkedDoorIdx = cabRightIdx;
    doors.push_back(cabRight);

    // 3) Starter Room Items on West Table (x=55.15..56.15, z=57.0..58.8, y=1.84)
    worldItems.push_back({{55.65f, 1.84f, 58.38f}, ItemType::Flashlight, false, 0, 0, {}});
    worldItems.push_back({{55.55f, 1.84f, 57.35f}, ItemType::Battery, false, 0, 0, {}});
    worldItems.push_back({{55.78f, 1.84f, 57.50f}, ItemType::Battery, false, 0, 0, {}});
    worldItems.push_back({{55.56f, 1.84f, 57.82f}, ItemType::Lockpick, false, 0, 0, {}});
    worldItems.push_back({{55.76f, 1.84f, 57.94f}, ItemType::Lockpick, false, 0, 0, {}});
    worldItems.push_back({{55.58f, 1.84f, 58.08f}, ItemType::Lockpick, false, 0, 0, {}});

    // 4) Starter Room Items inside North Cabinet (Food on y=2.16, Water on y=1.64, full 100% remaining!)
    worldItems.push_back({{57.78f, 2.16f, 55.55f}, ItemType::Food, false, 0, 0, {}, 100});
    worldItems.push_back({{58.22f, 2.16f, 55.55f}, ItemType::Food, false, 0, 0, {}, 100});
    worldItems.push_back({{57.78f, 1.64f, 55.55f}, ItemType::Water, false, 0, 0, {}, 100});
    worldItems.push_back({{58.22f, 1.64f, 55.55f}, ItemType::Water, false, 0, 0, {}, 100});

    syncLockersFromMap();
    spawnRobotsInLoadedRegions();
    playerAnim = PlayerAnimState{};
    updatePlayerAnimation(0.0f, player.position, false);
}

void GameWorld::syncLockersFromMap() {
    // 1) Hideable Corridor Lockers: 90% UNLOCKED (only 10% locked!)
    for (const auto& lp : map.lockers) {
        bool exists = false;
        for (const auto& d : doors) {
            if (d.isLocker && lengthSq(d.hingePos - lp.hingePos) < 0.01f) {
                exists = true;
                break;
            }
        }
        if (exists) continue;

        HingeDoor ld;
        ld.hingePos = lp.hingePos;
        ld.width = lp.width;
        ld.height = lp.height;
        ld.thickness = 0.05f;
        ld.closedYaw = lp.closedYaw;
        ld.openSign = lp.openSign;
        ld.maxAngle = 1.90f;
        ld.isCabinet = true;
        ld.isLocker = true;
        ld.lockerInterior = lp.interiorBox;
        ld.regX = lp.regX;
        ld.regZ = lp.regZ;

        uint64_t lSeed = map.seed ^
                         (static_cast<uint64_t>(std::llround(lp.hingePos.x * 100.0f)) * 73856093ULL) ^
                         (static_cast<uint64_t>(std::llround(lp.hingePos.z * 100.0f)) * 83492791ULL);
        Rng lRng(lSeed);
        ld.locked = lRng.chance(0.10f); // 90% open, 10% locked!
        ld.lockSeed = lSeed;
        doors.push_back(ld);
    }

    // 2) Metal Corridor Storage Cabinets: Double doors (2 handles) sharing 1 lock (ALWAYS LOCKED!)
    for (const auto& cp : map.cabinets) {
        bool exists = false;
        for (const auto& d : doors) {
            if (d.isCabinet && !d.isLocker && lengthSq(d.hingePos - cp.leftHingePos) < 0.01f) {
                exists = true;
                break;
            }
        }
        if (exists) continue;

        uint64_t cSeed = map.seed ^ 0xCA81E7ULL ^
                         (static_cast<uint64_t>(std::llround(cp.leftHingePos.x * 100.0f)) * 19349663ULL) ^
                         (static_cast<uint64_t>(std::llround(cp.leftHingePos.z * 100.0f)) * 83492791ULL);

        HingeDoor leftLeaf;
        leftLeaf.hingePos = cp.leftHingePos;
        leftLeaf.width = cp.leafWidth;
        leftLeaf.height = cp.height;
        leftLeaf.thickness = 0.045f;
        leftLeaf.closedYaw = cp.leftClosedYaw;
        leftLeaf.openSign = cp.leftOpenSign;
        leftLeaf.maxAngle = 1.85f;
        leftLeaf.isCabinet = true;
        leftLeaf.isRareCabinet = cp.isRare;
        leftLeaf.locked = true; // Metal cabinets always spawn locked!
        leftLeaf.lockSeed = cSeed;
        leftLeaf.regX = cp.regX;
        leftLeaf.regZ = cp.regZ;

        HingeDoor rightLeaf = leftLeaf;
        rightLeaf.hingePos = cp.rightHingePos;
        rightLeaf.closedYaw = cp.rightClosedYaw;
        rightLeaf.openSign = cp.rightOpenSign;

        int leftIdx = static_cast<int>(doors.size());
        int rightIdx = leftIdx + 1;
        leftLeaf.linkedDoorIdx = rightIdx;
        rightLeaf.linkedDoorIdx = leftIdx;
        doors.push_back(leftLeaf);
        doors.push_back(rightLeaf);
    }

    // 2.5) Hinged Metal Doors on Walled 3x4 Dead-End Rooms
    for (const auto& rd : map.roomDoors) {
        bool exists = false;
        for (const auto& d : doors) {
            if (!d.isCabinet && !d.isLocker && !d.isExitDoor && lengthSq(d.hingePos - rd.hingePos) < 0.01f) {
                exists = true;
                break;
            }
        }
        if (exists) continue;

        HingeDoor door;
        door.hingePos = rd.hingePos;
        door.width = rd.width;
        door.height = rd.height;
        door.thickness = 0.08f;
        door.closedYaw = rd.closedYaw;
        door.openSign = rd.openSign;
        door.maxAngle = 1.85f;
        door.isCabinet = false;
        door.isLocker = false;
        door.locked = false; // Room door opens freely; rare cabinet inside holds the lock
        door.regX = rd.regX;
        door.regZ = rd.regZ;
        doors.push_back(door);
    }

    // 2.6) Hinged Metal Doors on 3x3 Sewer-Hatch Dead-End Rooms
    for (const auto& rd : map.hatchRoomDoors) {
        bool exists = false;
        for (const auto& d : doors) {
            if (!d.isCabinet && !d.isLocker && !d.isExitDoor && !d.isHatch &&
                lengthSq(d.hingePos - rd.hingePos) < 0.01f) {
                exists = true;
                break;
            }
        }
        if (exists) continue;

        HingeDoor door;
        door.hingePos = rd.hingePos;
        door.width = rd.width;
        door.height = rd.height;
        door.thickness = 0.08f;
        door.closedYaw = rd.closedYaw;
        door.openSign = rd.openSign;
        door.maxAngle = 1.85f;
        door.locked = false;
        door.regX = rd.regX;
        door.regZ = rd.regZ;
        doors.push_back(door);
    }

    // 2.7) Hinged Metal Doors Separating Parallel Sewer Tunnels (10% locked!)
    for (const auto& rd : map.sewerDoors) {
        bool exists = false;
        for (const auto& d : doors) {
            if (d.isSewerDoor && lengthSq(d.hingePos - rd.hingePos) < 0.01f) {
                exists = true;
                break;
            }
        }
        if (exists) continue;

        HingeDoor door;
        door.hingePos = rd.hingePos;
        door.width = rd.width;
        door.height = rd.height;
        door.thickness = 0.08f;
        door.closedYaw = rd.closedYaw;
        door.openSign = rd.openSign;
        door.maxAngle = 1.85f;
        door.isSewerDoor = true;
        door.locked = rd.locked;
        door.lockSeed = map.seed ^ 0x5E7ED00BULL ^
                        (static_cast<uint64_t>(std::llround(rd.hingePos.x * 100.0f)) * 19349663ULL) ^
                        (static_cast<uint64_t>(std::llround(rd.hingePos.z * 100.0f)) * 83492791ULL);
        door.regX = rd.regX;
        door.regZ = rd.regZ;
        doors.push_back(door);
    }

    // 2.8) Openable Floor Hatches in 3x3 Rooms leading down 6m ladders into Sewer Biome
    for (const auto& hp : map.hatches) {
        bool exists = false;
        for (const auto& d : doors) {
            if (d.isHatch && lengthSq(d.hingePos - hp.hingePos) < 0.01f) {
                exists = true;
                break;
            }
        }
        if (exists) continue;

        HingeDoor hatch;
        hatch.hingePos = hp.hingePos;
        hatch.width = hp.width;
        hatch.height = hp.length; // Leaf span across 1x1 shaft opening
        hatch.thickness = 0.07f;
        hatch.closedYaw = hp.closedYaw;
        hatch.openSign = 1.0f;
        hatch.maxAngle = 1.72f;   // Swings ~98.5 deg upward cleanly against room back wall
        hatch.isHatch = true;
        hatch.locked = false;
        hatch.regX = hp.regX;
        hatch.regZ = hp.regZ;
        doors.push_back(hatch);
    }

    // 2.9) Unload distant region entities so vectors stay bounded during infinite streaming
    if (!mossMinigame.active && !draggingItem) {
        int keepRadius = settings.streamRadius + 1;
        mossPatches.erase(
            std::remove_if(mossPatches.begin(), mossPatches.end(),
                           [&](const WorldMossPatch& mp) {
                               return std::abs(mp.regX - map.currentRegX) > keepRadius ||
                                      std::abs(mp.regZ - map.currentRegZ) > keepRadius;
                           }),
            mossPatches.end());
        creatures.erase(
            std::remove_if(creatures.begin(), creatures.end(),
                           [&](const WorldCreature& cr) {
                               return cr.harvested ||
                                      std::abs(cr.regX - map.currentRegX) > keepRadius ||
                                      std::abs(cr.regZ - map.currentRegZ) > keepRadius;
                           }),
            creatures.end());
        burrowRespawns.erase(
            std::remove_if(burrowRespawns.begin(), burrowRespawns.end(),
                           [&](const BurrowRespawn& br) {
                               return br.hasPos &&
                                      (std::abs(br.regX - map.currentRegX) > keepRadius ||
                                       std::abs(br.regZ - map.currentRegZ) > keepRadius);
                           }),
            burrowRespawns.end());
        worldItems.erase(
            std::remove_if(worldItems.begin(), worldItems.end(),
                           [&](const WorldItem& wi) {
                               if (wi.pickedUp) return true;
                               if (wi.regX == 0 && wi.regZ == 0) return false;
                               return std::abs(wi.regX - map.currentRegX) > keepRadius ||
                                      std::abs(wi.regZ - map.currentRegZ) > keepRadius;
                           }),
            worldItems.end());
        hoveredMossIdx = -1;
        hoveredCreatureIdx = -1;
        hoveredItemIdx = -1;
    }

    // Re-bind burrowIdx on active rats after map.ratBurrows streaming shifts
    for (auto& cr : creatures) {
        if (!cr.hasHomePos) continue;
        cr.burrowIdx = -1;
        cr.targetBurrowIdx = -1;
        for (size_t bi = 0; bi < map.ratBurrows.size(); ++bi) {
            if (lengthSq(map.ratBurrows[bi].pos - cr.homeBurrowPos) < 0.04f) {
                cr.burrowIdx = static_cast<int>(bi);
                break;
            }
        }
    }

    // Scrapeable Sewer Wall Moss Patches
    for (const auto& mp : map.mossPatches) {
        bool exists = false;
        for (const auto& existing : mossPatches) {
            if (lengthSq(existing.pos - mp.centerPos) < 0.01f) {
                exists = true;
                break;
            }
        }
        if (exists) continue;
        mossPatches.push_back({mp.centerPos, mp.normalX, mp.normalZ, mp.width, mp.height, mp.patchSeed, false, mp.regX, mp.regZ});
    }

    // 2.10) Spawn Horned Rats at Wall Burrows in BOTH biomes (configurable maxRatsPerBurrow!)
    for (size_t bIdx = 0; bIdx < map.ratBurrows.size(); ++bIdx) {
        const auto& br = map.ratBurrows[bIdx];
        int countAtBurrow = 0;
        for (const auto& existing : creatures) {
            if (existing.harvested) continue;
            bool sameBurrow = existing.hasHomePos
                                  ? (lengthSq(existing.homeBurrowPos - br.pos) < 0.04f)
                                  : (existing.burrowIdx == static_cast<int>(bIdx));
            if (sameBurrow) countAtBurrow++;
        }
        for (const auto& pending : burrowRespawns) {
            bool sameBurrow = pending.hasPos
                                  ? (lengthSq(pending.burrowPos - br.pos) < 0.04f)
                                  : (pending.burrowIdx == static_cast<int>(bIdx));
            if (sameBurrow) countAtBurrow++;
        }
        if (countAtBurrow > 0) continue;

        Rng bRng(br.seed ^ 0x52415453ULL);
        int spawnCount = std::max(1, settings.maxRatsPerBurrow);
        for (int k = 0; k < spawnCount; ++k) {
            WorldCreature rat;
            float latOff = (k - (spawnCount - 1) * 0.5f) * 0.42f;
            float tangX = -static_cast<float>(br.normalZ);
            float tangZ = static_cast<float>(br.normalX);
            rat.pos = {
                br.pos.x + br.normalX * (0.55f + k * 0.25f) + tangX * latOff,
                br.floorY,
                br.pos.z + br.normalZ * (0.55f + k * 0.25f) + tangZ * latOff
            };
            rat.yaw = std::atan2(static_cast<float>(br.normalX), static_cast<float>(br.normalZ));
            rat.animTime = bRng.nextFloat() * 6.28f;
            rat.hp = 20.0f;
            rat.state = RatState::Roaming;
            rat.burrowIdx = static_cast<int>(bIdx);
            rat.homeBurrowPos = br.pos;
            rat.hasHomePos = true;
            rat.aiCheckTimer = static_cast<float>(k % 8) * 0.01f;
            rat.floorY = br.floorY;
            rat.wanderDirX = static_cast<float>(br.normalX);
            rat.wanderDirZ = static_cast<float>(br.normalZ);
            rat.wanderTimer = 1.0f + bRng.nextFloat() * 2.5f;
            rat.regX = br.regX;
            rat.regZ = br.regZ;
            creatures.push_back(rat);
        }
    }

    // 3) Spawn Loot on Crates, Metal Cabinet Shelves, Shelving Racks & Lockers from configurable LootTables
    //    Uses strict 3D volume fit checks so long items NEVER clip through storage walls/shelves,
    //    and falls back to placing tall items (Brooms/Mops) neatly on the adjacent floor beside storage!
    constexpr float GRID = Backpack3D::CELL_SIZE;

    auto tryPlaceInVolume = [&](const AABB& vol, ItemType itType, Rng& rng, uint64_t durSeed,
                                int regX, int regZ, bool checkWorldSolid, WorldItem& outItem) -> bool {
        float volW = vol.max.x - vol.min.x;
        float volH = vol.max.y - vol.min.y;
        float volD = vol.max.z - vol.min.z;
        if (volW <= 0.02f || volH <= 0.02f || volD <= 0.02f) return false;

        // Visual padding for flared Broom/Mop heads so bristles/cotton never poke through cabinet walls
        float extraXZ = (itType == ItemType::Broom || itType == ItemType::Mop) ? 0.03f : 0.005f;
        int startYaw = rng.rangeInt(0, 3);

        // Try upright orientations first, then horizontal orientations (rotX=1, rotZ=1) if item is taller than cavity
        ItemOrientation candidates[8] = {
            {0, (startYaw + 0) & 3, 0},
            {0, (startYaw + 1) & 3, 0},
            {0, (startYaw + 2) & 3, 0},
            {0, (startYaw + 3) & 3, 0},
            {1, (startYaw + 0) & 3, 0},
            {1, (startYaw + 1) & 3, 0},
            {0, (startYaw + 0) & 3, 1},
            {0, (startYaw + 1) & 3, 1}
        };

        for (const auto& ori : candidates) {
            // Never lay a Broom/Mop flat on the floor beside storage — keep them standing neatly upright!
            if (checkWorldSolid && (ori.rotX != 0 || ori.rotZ != 0) &&
                (itType == ItemType::Broom || itType == ItemType::Mop || itType == ItemType::Stick || itType == ItemType::Spear)) {
                continue;
            }
            Int3 sz = ori.applyToSize(itemBaseGridSize(itType));
            float sx = sz.x * GRID + extraXZ * 2.0f;
            float sy = sz.y * GRID;
            float szM = sz.z * GRID + extraXZ * 2.0f;
            if (sx > volW || sy > volH || szM > volD) continue;

            float minX = vol.min.x + sx * 0.5f;
            float maxX = vol.max.x - sx * 0.5f;
            float minZ = vol.min.z + szM * 0.5f;
            float maxZ = vol.max.z - szM * 0.5f;

            for (int attempt = 0; attempt < 5; ++attempt) {
                float px = (maxX > minX) ? (minX + rng.nextFloat() * (maxX - minX)) : 0.5f * (minX + maxX);
                float pz = (maxZ > minZ) ? (minZ + rng.nextFloat() * (maxZ - minZ)) : 0.5f * (minZ + maxZ);
                float snappedX = std::round(px / GRID) * GRID;
                float snappedZ = std::round(pz / GRID) * GRID;
                px = (snappedX >= minX && snappedX <= maxX) ? snappedX : clampf(px, minX, maxX);
                pz = (snappedZ >= minZ && snappedZ <= maxZ) ? snappedZ : clampf(pz, minZ, maxZ);

                int dur = defaultItemDurability(itType, durSeed);
                WorldItem cand{{px, vol.min.y, pz}, itType, false, regX, regZ, ori, dur};
                AABB cb = cand.worldBounds();

                // Verify strict 3D containment inside target volume
                if (cb.min.x < vol.min.x - 0.002f || cb.max.x > vol.max.x + 0.002f ||
                    cb.min.y < vol.min.y - 0.002f || cb.max.y > vol.max.y + 0.002f ||
                    cb.min.z < vol.min.z - 0.002f || cb.max.z > vol.max.z + 0.002f) {
                    continue;
                }

                // For adjacent floor spots, also ensure zero collision with walls or props
                if (checkWorldSolid) {
                    bool blocked = false;
                    int ix0 = static_cast<int>(std::floor(cb.min.x + 0.005f));
                    int ix1 = static_cast<int>(std::floor(cb.max.x - 0.005f));
                    int iy0 = static_cast<int>(std::floor(cb.min.y + 0.005f));
                    int iy1 = static_cast<int>(std::floor(cb.max.y - 0.005f));
                    int iz0 = static_cast<int>(std::floor(cb.min.z + 0.005f));
                    int iz1 = static_cast<int>(std::floor(cb.max.z - 0.005f));
                    for (int y = iy0; y <= iy1 && !blocked; ++y)
                        for (int z = iz0; z <= iz1 && !blocked; ++z)
                            for (int x = ix0; x <= ix1 && !blocked; ++x)
                                if (map.world.getCell(x, y, z).isSolid()) blocked = true;
                    if (blocked) continue;

                    for (const auto& pc : map.world.propColliders()) {
                        if (cb.intersects(pc)) { blocked = true; break; }
                    }
                    if (blocked) continue;
                }

                bool overlap = false;
                for (const auto& wi : worldItems) {
                    if (!wi.pickedUp && cb.intersects(wi.worldBounds())) {
                        overlap = true;
                        break;
                    }
                }
                if (!overlap) {
                    outItem = cand;
                    return true;
                }
            }
        }
        return false;
    };

    for (const auto& ls : map.lootSurfaces) {
        Vec3 surfCenter{
            0.5f * (ls.surfaceBox.min.x + ls.surfaceBox.max.x),
            ls.surfaceBox.min.y,
            0.5f * (ls.surfaceBox.min.z + ls.surfaceBox.max.z)
        };
        // Avoid spawning twice on the same surface across region stream ticks
        bool alreadyHasItem = false;
        for (const auto& wi : worldItems) {
            if (std::abs(wi.pos.y - surfCenter.y) < 0.08f &&
                wi.pos.x >= ls.surfaceBox.min.x - 0.04f && wi.pos.x <= ls.surfaceBox.max.x + 0.04f &&
                wi.pos.z >= ls.surfaceBox.min.z - 0.04f && wi.pos.z <= ls.surfaceBox.max.z + 0.04f) {
                alreadyHasItem = true;
                break;
            }
        }
        if (alreadyHasItem) continue;

        uint64_t sSeed = map.seed ^ 0x10075EEDULL ^
                         (static_cast<uint64_t>(std::llround(surfCenter.x * 100.0f)) * 73856093ULL) ^
                         (static_cast<uint64_t>(std::llround(surfCenter.y * 100.0f)) * 19349663ULL) ^
                         (static_cast<uint64_t>(std::llround(surfCenter.z * 100.0f)) * 83492791ULL);
        Rng sRng(sSeed);

        const auto& tbl = lootTables.get(ls.source);
        if (tbl.maxItems <= 0 || !sRng.chance(tbl.spawnChance)) continue;

        int count = sRng.rangeInt(1, tbl.maxItems);
        for (int k = 0; k < count; ++k) {
            ItemType itType = tbl.rollItem(sRng);
            uint64_t durSeed = sSeed ^ static_cast<uint64_t>((k + 1) * 2654435761ULL);
            WorldItem placed{};

            // Step A: Try fitting strictly inside the storage 3D volume (never pokes through walls/shelves!)
            if (tryPlaceInVolume(ls.surfaceBox, itType, sRng, durSeed, ls.regX, ls.regZ, false, placed)) {
                worldItems.push_back(placed);
                continue;
            }
            // Step B: If too long/tall for inside storage (e.g. Broom/Mop), stand it neatly beside storage!
            if (ls.hasAdjacentFloor &&
                tryPlaceInVolume(ls.adjacentFloorBox, itType, sRng, durSeed, ls.regX, ls.regZ, true, placed)) {
                worldItems.push_back(placed);
                continue;
            }
            // Step C: Fallback re-rolls for smaller items that DO fit inside the storage cavity
            for (int retry = 0; retry < 3; ++retry) {
                ItemType altType = tbl.rollItem(sRng);
                if (tryPlaceInVolume(ls.surfaceBox, altType, sRng, durSeed ^ static_cast<uint64_t>(retry * 97),
                                     ls.regX, ls.regZ, false, placed)) {
                    worldItems.push_back(placed);
                    break;
                }
            }
        }
    }
}

int GameWorld::playerHiddenLockerIdx() const {
    AABB pBox = player.boundingBox();
    for (size_t i = 0; i < doors.size(); ++i) {
        if (!doors[i].isLocker) continue;
        if (doors[i].angle < 0.55f && doors[i].lockerInterior.intersects(pBox)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void GameWorld::spawnRobotsInLoadedRegions() {
    // Remove robots from unloaded regions
    int keepRadius = settings.streamRadius + 1;
    enemies.erase(
        std::remove_if(enemies.begin(), enemies.end(),
                       [&](const Enemy& e) {
                           return std::abs(e.regX - map.currentRegX) > keepRadius ||
                                  std::abs(e.regZ - map.currentRegZ) > keepRadius;
                       }),
        enemies.end());

    // Spawn 2-3 robots in each newly loaded region
    for (const auto& reg : map.loadedRegions) {
        int rx = reg.first, rz = reg.second;
        int existing = 0;
        for (const auto& e : enemies) {
            if (e.regX == rx && e.regZ == rz) existing++;
        }
        if (existing > 0) continue;

        std::vector<const CorridorSegment*> regSegs;
        for (const auto& seg : map.corridors) {
            if (seg.regX == rx && seg.regZ == rz) regSegs.push_back(&seg);
        }
        if (regSegs.empty()) continue;

        uint64_t rSeed = map.seed ^ (static_cast<uint64_t>(static_cast<uint32_t>(rx)) * 0x9E3779B9ULL) ^
                         (static_cast<uint64_t>(static_cast<uint32_t>(rz)) * 0xBF58476DULL);
        Rng rng(rSeed);
        int want = rng.rangeInt(2, 3);

        for (int i = 0; i < want * 4 && existing < want; ++i) {
            const auto* seg = regSegs[rng.rangeInt(0, static_cast<int>(regSegs.size()) - 1)];
            float px, pz;
            int dx = 0, dz = 0;
            if (seg->alongX) {
                int minX = std::min(seg->x0, seg->x1) + 4;
                int maxX = std::max(seg->x0, seg->x1) - 4;
                if (maxX <= minX) continue;
                px = static_cast<float>(rng.rangeInt(minX, maxX)) + 0.5f;
                pz = static_cast<float>(seg->z0) + seg->width * 0.5f;
                dx = rng.chance(0.5f) ? 1 : -1;
            } else {
                int minZ = std::min(seg->z0, seg->z1) + 4;
                int maxZ = std::max(seg->z0, seg->z1) - 4;
                if (maxZ <= minZ) continue;
                px = static_cast<float>(seg->x0) + seg->width * 0.5f;
                pz = static_cast<float>(rng.rangeInt(minZ, maxZ)) + 0.5f;
                dz = rng.chance(0.5f) ? 1 : -1;
            }

            Vec3 cand{px, 1.0f, pz};
            // Robots ONLY spawn within 500m of the 2km^2 biome edge (max(|x-64|, |z-64|) >= 204m)
            if (!MegaGenerator::isRobotSpawnAllowed(px, pz)) continue;
            if (lengthSq(cand - map.spawnPos) < 14.0f * 14.0f) continue;

            int ix = static_cast<int>(std::floor(px));
            int iz = static_cast<int>(std::floor(pz));
            if (map.world.getBlock(ix, 1, iz) != BlockType::Air ||
                map.world.getBlock(ix, 2, iz) != BlockType::Air) {
                continue;
            }

            Enemy e;
            e.pos = cand;
            e.dirX = dx;
            e.dirZ = dz;
            e.pendingDirX = dx;
            e.pendingDirZ = dz;
            e.yaw = std::atan2(static_cast<float>(dx), static_cast<float>(dz));
            e.movePulseTimer = rng.nextFloat() * 1.5f;
            e.regX = rx;
            e.regZ = rz;
            enemies.push_back(e);
            existing++;
        }
    }
}

float GameWorld::raycastWorld(const Vec3& origin, const Vec3& dir, float maxDist,
                              Vec3* outNormal) const {
    // 3D Amanatides-Woo DDA voxel traversal
    int x = static_cast<int>(std::floor(origin.x));
    int y = static_cast<int>(std::floor(origin.y));
    int z = static_cast<int>(std::floor(origin.z));

    int stepX = (dir.x > 0.0f) ? 1 : (dir.x < 0.0f ? -1 : 0);
    int stepY = (dir.y > 0.0f) ? 1 : (dir.y < 0.0f ? -1 : 0);
    int stepZ = (dir.z > 0.0f) ? 1 : (dir.z < 0.0f ? -1 : 0);

    float tDeltaX = (stepX != 0) ? std::abs(1.0f / dir.x) : 1e30f;
    float tDeltaY = (stepY != 0) ? std::abs(1.0f / dir.y) : 1e30f;
    float tDeltaZ = (stepZ != 0) ? std::abs(1.0f / dir.z) : 1e30f;

    float tMaxX = (stepX > 0) ? (std::floor(origin.x) + 1.0f - origin.x) * tDeltaX
                              : (origin.x - std::floor(origin.x)) * tDeltaX;
    float tMaxY = (stepY > 0) ? (std::floor(origin.y) + 1.0f - origin.y) * tDeltaY
                              : (origin.y - std::floor(origin.y)) * tDeltaY;
    float tMaxZ = (stepZ > 0) ? (std::floor(origin.z) + 1.0f - origin.z) * tDeltaZ
                              : (origin.z - std::floor(origin.z)) * tDeltaZ;
    if (stepX == 0) tMaxX = 1e30f;
    if (stepY == 0) tMaxY = 1e30f;
    if (stepZ == 0) tMaxZ = 1e30f;

    float bestT = maxDist;
    Vec3 bestN{0.0f, 1.0f, 0.0f};
    float t = 0.0f;
    int lastAxis = 1;
    for (int i = 0; i < 256 && t < maxDist; ++i) {
        if (map.world.getCell(x, y, z).isOpaque()) {
            bestT = t;
            if (lastAxis == 0) bestN = {static_cast<float>(-stepX), 0.0f, 0.0f};
            else if (lastAxis == 1) bestN = {0.0f, static_cast<float>(-stepY), 0.0f};
            else bestN = {0.0f, 0.0f, static_cast<float>(-stepZ)};
            break;
        }
        if (tMaxX < tMaxY && tMaxX < tMaxZ) {
            t = tMaxX;
            tMaxX += tDeltaX;
            x += stepX;
            lastAxis = 0;
        } else if (tMaxY < tMaxZ) {
            t = tMaxY;
            tMaxY += tDeltaY;
            y += stepY;
            lastAxis = 1;
        } else {
            t = tMaxZ;
            tMaxZ += tDeltaZ;
            z += stepZ;
            lastAxis = 2;
        }
    }

    // Also test against 3D solid props (locker walls, cabinets, crates, tables, shelves)
    Vec3 endPt = origin + dir * bestT;
    AABB rayBounds{
        {std::min(origin.x, endPt.x) - 0.05f, std::min(origin.y, endPt.y) - 0.05f, std::min(origin.z, endPt.z) - 0.05f},
        {std::max(origin.x, endPt.x) + 0.05f, std::max(origin.y, endPt.y) + 0.05f, std::max(origin.z, endPt.z) + 0.05f}
    };
    for (const auto& pc : map.world.propColliders()) {
        if (!rayBounds.intersects(pc)) continue;
        float pt = 0.0f;
        Vec3 pn{};
        if (rayIntersectAABB(origin, dir, pc, bestT, pt, &pn)) {
            if (pt < bestT) {
                bestT = pt;
                bestN = pn;
            }
        }
    }
    if (outNormal) *outNormal = bestN;
    return bestT;
}

void GameWorld::fireWeapon(AudioEngine& audio) {
    if (gameOver || fireCooldown > 0.0f) return;

    int cost = (weapon == WeaponType::Bolter) ? 1 : 2;
    if (ammo < cost) return;
    ammo -= cost;

    fireCooldown = (weapon == WeaponType::Bolter) ? 0.18f : 0.62f;
    audio.play(weapon == WeaponType::Bolter ? SoundId::ShootBolter : SoundId::ShootShotgun);

    int pellets = (weapon == WeaponType::Bolter) ? 1 : 6;
    float spread = (weapon == WeaponType::Bolter) ? 0.012f : 0.075f;
    float damage = (weapon == WeaponType::Bolter) ? 22.0f : 14.0f;

    Vec3 origin = player.eyePosition();
    Vec3 fwd = player.forwardDir();
    Vec3 right = player.rightDir();
    Vec3 up = cross(right, fwd);

    Rng rng(static_cast<uint64_t>(ammo * 7919 + kills * 101 + origin.x * 100));

    for (int p = 0; p < pellets; ++p) {
        float sx = (rng.nextFloat() - 0.5f) * 2.0f * spread;
        float sy = (rng.nextFloat() - 0.5f) * 2.0f * spread;
        Vec3 dir = normalize(fwd + right * sx + up * sy);
        float wallDist = raycastWorld(origin, dir, 80.0f);

        Enemy* hitEnemy = nullptr;
        WorldCreature* hitRat = nullptr;
        float bestT = wallDist;

        for (auto& e : enemies) {
            if (!e.alive) continue;
            Vec3 center = {e.pos.x, e.pos.y + e.height * 0.5f, e.pos.z};
            Vec3 oc = center - origin;
            float proj = dot(oc, dir);
            if (proj <= 0.0f || proj >= bestT) continue;
            Vec3 closest = origin + dir * proj;
            float dx = closest.x - center.x;
            float dz = closest.z - center.z;
            float dy = closest.y - center.y;
            if (dx * dx + dz * dz <= e.radius * e.radius * 1.6f &&
                std::abs(dy) <= e.height * 0.58f) {
                bestT = proj;
                hitEnemy = &e;
            }
        }

        for (auto& cr : creatures) {
            if (cr.harvested || cr.state == RatState::InsideBurrow) continue;
            float tHit = 0.0f;
            if (rayIntersectAABB(origin, dir, cr.worldBounds(), bestT, tHit)) {
                bestT = tHit;
                hitEnemy = nullptr;
                hitRat = &cr;
            }
        }

        Vec3 hitPos = origin + dir * bestT;
        for (int s = 0; s < 3; ++s) {
            particles.push_back({
                hitPos,
                {(rng.nextFloat() - 0.5f) * 4.0f, rng.nextFloat() * 3.0f, (rng.nextFloat() - 0.5f) * 4.0f},
                0.22f,
                (hitEnemy || hitRat) ? Vec3{1.0f, 0.25f, 0.2f} : Vec3{1.0f, 0.85f, 0.3f}
            });
        }

        if (hitEnemy) {
            hitEnemy->hp -= damage;
            hitEnemy->hurtFlash = 0.12f;
            hitEnemy->alerted = true;
            audio.play(SoundId::HitEnemy);
            if (hitEnemy->hp <= 0.0f) {
                hitEnemy->alive = false;
                kills++;
            }
        } else if (hitRat) {
            if (hitRat->state == RatState::Dead && hitRat->ragdoll.active) {
                // Shooting a dead rat ragdoll knocks it around physically
                hitRat->ragdoll.settled = false;
                hitRat->ragdoll.settleTimer = 0.0f;
                for (auto& n : hitRat->ragdoll.nodes) {
                    n.vel += dir * 3.2f + Vec3{0.0f, 1.4f, 0.0f};
                }
                hitRat->ragdoll.rollVel += 4.5f;
            } else if (hitRat->state != RatState::Dead) {
                hitRat->hp -= damage;
                audio.play3D(SoundId::RatSqueal, hitRat->pos, 0.85f, 0.6f, 0.5f);
                if (hitRat->hp <= 0.0f) {
                    hitRat->hp = 0.0f;
                    if (!hitRat->markersInitialized) hitRat->initMarkersFromPose();
                    hitRat->state = RatState::Dead;
                    hitRat->ragdoll.active = true;
                    hitRat->ragdoll.settled = false;
                    hitRat->ragdoll.settleTimer = 0.0f;
                    Vec3 fwd{std::sin(hitRat->yaw), 0.0f, std::cos(hitRat->yaw)};
                    static constexpr float IMP_WEIGHT[RAT_MARKER_COUNT] = {1.15f, 1.05f, 0.85f, 0.65f, 0.50f};
                    for (int mi = 0; mi < RAT_MARKER_COUNT; ++mi) {
                        hitRat->ragdoll.nodes[mi].pos = hitRat->markers[mi].pos;
                        hitRat->ragdoll.nodes[mi].radius = RAT_MARKER_RADII[mi];
                        hitRat->ragdoll.nodes[mi].vel = hitRat->markers[mi].vel + dir * (4.6f * IMP_WEIGHT[mi]) + Vec3{0.0f, 2.2f * IMP_WEIGHT[mi], 0.0f};
                    }
                    hitRat->ragdoll.rollAngle = hitRat->bodyRoll;
                    hitRat->ragdoll.rollVel = (dir.x * fwd.z - dir.z * fwd.x >= 0.0f) ? 7.5f : -7.5f;
                    if (hitRat->hasHomePos) {
                        burrowRespawns.push_back({hitRat->burrowIdx, settings.ratRespawnTime,
                                                  hitRat->homeBurrowPos, true, hitRat->regX, hitRat->regZ});
                    } else if (hitRat->burrowIdx >= 0 && hitRat->burrowIdx < static_cast<int>(map.ratBurrows.size())) {
                        const auto& br = map.ratBurrows[hitRat->burrowIdx];
                        burrowRespawns.push_back({hitRat->burrowIdx, settings.ratRespawnTime,
                                                  br.pos, true, br.regX, br.regZ});
                    } else if (hitRat->burrowIdx >= 0) {
                        burrowRespawns.push_back({hitRat->burrowIdx, settings.ratRespawnTime});
                    }
                    hudNoticeText = "KILLED HORNED RAT";
                    hudNoticeTimer = 1.6f;
                } else {
                    hitRat->state = RatState::Fleeing;
                    hitRat->stateTimer = 0.0f;
                }
            }
        }
    }
}

BiomeType GameWorld::currentBiome() const {
    return (player.position.y < -1.5f) ? BiomeType::CorrosionSewers : BiomeType::UtilityComplex;
}

const char* GameWorld::currentBiomeName() const {
    return getBiomePalette(currentBiome()).name;
}

void GameWorld::update(const PlayerInput& input, bool firePressed, float dt, AudioEngine& audio) {
    if (gameOver) return;

    if (fireCooldown > 0.0f) fireCooldown -= dt;
    if (meleeSwingTimer > 0.0f) meleeSwingTimer = std::max(0.0f, meleeSwingTimer - dt);
    if (meleeCooldown > 0.0f) meleeCooldown = std::max(0.0f, meleeCooldown - dt);
    if (damageFlash > 0.0f) damageFlash = std::max(0.0f, damageFlash - dt * 2.5f);
    if (hudNoticeTimer > 0.0f) hudNoticeTimer = std::max(0.0f, hudNoticeTimer - dt);

    // Collect closed/partially closed door colliders near player (for player physics) and within sound range
    std::vector<AABB> playerDoorColliders;
    std::vector<AABB> audioDoorColliders;
    float maxAudioDistSq = settings.soundMaxDist * settings.soundMaxDist;
    for (const auto& d : doors) {
        if (d.angle < 0.85f) {
            float distSq = lengthSq(d.hingePos - player.position);
            if (distSq <= 16.0f) {
                playerDoorColliders.push_back(d.worldBounds());
            }
            if (distSq <= maxAudioDistSq) {
                audioDoorColliders.push_back(d.worldBounds());
            }
        }
    }

    // Update 3D acoustic listener & obstacle snapshot for spatial audio + echo
    audio.setListener(player.eyePosition(), player.forwardDir(), player.rightDir(),
                      &map.world, audioDoorColliders);

    // Stamina/Energy & Thirst gating for sprint & jump (bypassed in God Mode / Noclip)
    PlayerInput modInput = input;
    if (godNoclip) modInput.noclip = true;
    if (modInput.crouch || player.crouched) modInput.sprint = false;
    bool tryingSprint = modInput.sprint && (std::abs(modInput.moveForward) > 0.1f || std::abs(modInput.moveRight) > 0.1f);
    if (!godMode && !modInput.noclip) {
        if (thirst <= 1.0f || energy <= 2.0f) {
            modInput.sprint = false;
            tryingSprint = false;
        }
        if (modInput.jump && energy < settings.energyJumpCost * 0.8f) {
            modInput.jump = false;
        }
    }
    bool didJump = modInput.jump && player.grounded && !modInput.noclip;

    // Build active ladder volumes (only active if floor hatch is open OR player is already inside shaft below!)
    std::vector<AABB> activeLadderVolumes;
    activeLadderVolumes.reserve(map.ladders.size());
    for (const auto& lad : map.ladders) {
        bool blockedByClosedHatch = false;
        if (player.position.y >= lad.topY - 0.18f) {
            for (const auto& d : doors) {
                if (d.isHatch && d.angle < 0.85f) {
                    AABB hb = d.worldBounds();
                    if (hb.intersects(lad.climbBox)) {
                        blockedByClosedHatch = true;
                        break;
                    }
                }
            }
        }
        if (!blockedByClosedHatch) {
            activeLadderVolumes.push_back(lad.climbBox);
        }
    }

    Vec3 prevPlayerPos = player.position;
    prevPlayerVelY = player.velocity.y;
    player.update(modInput, map.world, dt, playerDoorColliders,
                  settings.moveSpeed * godSpeedMult, settings.sprintMult, settings.jumpSpeed,
                  activeLadderVolumes);

    // Realistic player footsteps on floor, landing & metallic ladder rungs (muted while flying in Noclip)
    if (playerNoiseTimer > 0.0f) {
        playerNoiseTimer = std::max(0.0f, playerNoiseTimer - dt);
        if (playerNoiseTimer <= 0.0f) playerNoiseRadius = 0.0f;
    }
    if (player.onLadder && !modInput.noclip) {
        float climbDelta = std::abs(player.position.y - prevPlayerPos.y);
        playerStepDist += climbDelta;
        if (playerStepDist >= 0.42f) {
            playerStepDist -= 0.42f;
            float jitter = std::fmod(std::abs(player.position.y * 11.3f), 1.0f);
            audio.play(SoundId::PlayerStep, 0.55f, jitter, 0.65f);
        }
    } else if (player.grounded && !modInput.noclip) {
        if (!playerWasGrounded && prevPlayerVelY < -2.4f) {
            float landVol = clampf((-prevPlayerVelY - 2.0f) / 7.5f, 0.35f, 1.0f);
            audio.play(SoundId::PlayerStep, landVol, 0.25f, 0.9f);
            playerStepDist = 0.0f;
            if (!player.crouched) {
                playerNoisePos = player.position;
                playerNoiseRadius = 15.0f;
                playerNoiseTimer = 0.45f;
            }
        } else {
            float stepDelta = std::hypot(player.position.x - prevPlayerPos.x,
                                         player.position.z - prevPlayerPos.z);
            // Uncrouched walking/sprinting produces audible sound for rats; crouching is silent!
            if (stepDelta > 0.004f && !player.crouched) {
                playerNoisePos = player.position;
                playerNoiseRadius = std::max(playerNoiseRadius, tryingSprint ? 20.0f : 13.0f);
                playerNoiseTimer = 0.35f;
            }
            playerStepDist += stepDelta;
            float strideLen = tryingSprint ? 2.15f : (player.crouched ? 1.35f : 1.72f);
            if (playerStepDist >= strideLen) {
                playerStepDist -= strideLen;
                float jitter = std::fmod(std::abs(player.position.x * 13.7f + player.position.z * 7.3f), 1.0f);
                float stepVol = tryingSprint ? 0.95f : (player.crouched ? 0.30f : 0.65f);
                audio.play(SoundId::PlayerStep, stepVol, jitter, tryingSprint ? 1.0f : 0.25f);
            }
        }
    }
    bool playerLandedHard = (!playerWasGrounded && player.grounded && prevPlayerVelY < -1.8f && !modInput.noclip);
    playerWasGrounded = player.grounded;

    // Update Hunger, Thirst, Energy (Stamina) & Flashlight Battery from GameSettings
    if (godMode) {
        health = settings.maxHealth;
        hunger = settings.maxHunger;
        thirst = settings.maxThirst;
        energy = settings.maxEnergy;
    } else {
        hunger = std::max(0.0f, hunger - settings.hungerDrainRate * dt);
        thirst = std::max(0.0f, thirst - (tryingSprint ? settings.thirstSprintDrainRate : settings.thirstDrainRate) * dt);

        if (tryingSprint) {
            energy = std::max(0.0f, energy - settings.energySprintDrainRate * dt);
        } else {
            float regenScale = (hunger > settings.maxHunger * 0.15f ? 1.0f : 0.45f) *
                               (thirst > settings.maxThirst * 0.15f ? 1.0f : 0.45f);
            energy = std::min(settings.maxEnergy, energy + settings.energyRegenRate * regenScale * dt);
        }
        if (didJump) {
            energy = std::max(0.0f, energy - settings.energyJumpCost);
        }

        if (hunger <= 0.0f) health -= settings.starvationDamageRate * dt;
        if (thirst <= 0.0f) health -= settings.dehydrationDamageRate * dt;

        if (flashlightOn) {
            if (!inventory.hasFlashlight || inventory.flashlightBattery <= 0.0f) {
                flashlightOn = false;
            } else {
                inventory.flashlightBattery = std::max(0.0f, inventory.flashlightBattery - settings.batteryDrainRate * dt);
                if (inventory.flashlightBattery <= 0.0f) flashlightOn = false;
            }
        }
    }

    // Update hinged door physics (Amnesia-style inertia, friction creaking & realistic collision sounds!)
    for (auto& d : doors) {
        if (std::abs(d.angularVel) < 1e-4f) continue;
        float prevAngle = d.angle;
        float prevVel = d.angularVel;
        float nextAngle = clampf(d.angle + d.angularVel * dt, 0.0f, d.maxAngle);
        d.angle = nextAngle;

        // Check if swinging vertical door leaf collides with any solid WorldGrid wall block (skip for floor hatches)
        bool hitWall = false;
        Vec3 impactPos = d.hingePos + Vec3{0.0f, 0.25f, 0.0f};
        if (!d.isHatch) {
            float y = d.currentYaw();
            Vec3 dir{std::cos(y), 0.0f, -std::sin(y)};
            impactPos = d.hingePos + dir * (d.width * 0.85f) + Vec3{0.0f, d.height * 0.5f, 0.0f};
            for (float frac : {0.42f, 0.70f, 0.94f}) {
                Vec3 p = d.hingePos + dir * (d.width * frac);
                int ix = static_cast<int>(std::floor(p.x));
                int iz = static_cast<int>(std::floor(p.z));
                int iyLow = static_cast<int>(std::floor(d.hingePos.y + 0.35f));
                int iyHigh = static_cast<int>(std::floor(d.hingePos.y + d.height - 0.25f));
                if (map.world.getCell(ix, iyLow, iz).isSolid() ||
                    map.world.getCell(ix, iyHigh, iz).isSolid()) {
                    hitWall = true;
                    impactPos = p + Vec3{0.0f, d.height * 0.5f, 0.0f};
                    break;
                }
            }
        }

        // Physical hinge friction creaking proportional to angular movement
        float speedAbs = std::abs(prevVel);
        if (!hitWall && speedAbs > 0.14f) {
            d.creakAccum += speedAbs * dt;
            float creakThresh = d.isCabinet ? 0.34f : 0.25f;
            if (d.creakAccum >= creakThresh) {
                d.creakAccum -= creakThresh;
                Vec3 hingeMid = d.hingePos + Vec3{0.0f, d.height * 0.5f, 0.0f};
                float cVol = clampf(speedAbs * 0.26f, 0.16f, 0.92f);
                float speedParam = clampf(speedAbs / 4.2f, 0.1f, 1.0f);
                float doorMassParam = d.isCabinet ? 0.0f : 1.0f;
                audio.play3D(SoundId::DoorCreak, hingeMid, cVol, speedParam, doorMassParam);
            }
        }

        if (hitWall) {
            d.angle = prevAngle;
            d.angularVel = 0.0f;
            if (speedAbs > 0.30f) {
                float impVol = clampf(speedAbs / 3.8f, 0.22f, 1.0f);
                audio.play3D(SoundId::DoorImpact, impactPos, impVol, d.isCabinet ? 0.0f : 1.0f, 1.0f);
            }
        } else {
            bool slammedClosed = (prevAngle > 0.02f && d.angle <= 0.0f);
            bool hitHingeStop  = (prevAngle < d.maxAngle - 0.02f && d.angle >= d.maxAngle);
            if (slammedClosed || hitHingeStop) {
                if (speedAbs > 0.35f) {
                    float impVol = clampf(speedAbs / 4.0f, 0.20f, 0.95f);
                    audio.play3D(SoundId::DoorImpact, impactPos, impVol, d.isCabinet ? 0.0f : 1.0f,
                                 slammedClosed ? 0.75f : 0.45f);
                }
                d.angularVel = 0.0f;
            }
            d.angularVel *= std::exp(-6.5f * dt);
        }
    }

    // Update lockpick minigame physics in real time
    if (lockpick.active) {
        lockpick.update(dt, audio);
        if (lockpick.targetDoorIdx >= 0 && lockpick.targetDoorIdx < static_cast<int>(doors.size())) {
            auto& d = doors[lockpick.targetDoorIdx];
            if (d.locked && d.lockBreakSeed != lockpick.breakRngState) {
                d.lockBreakSeed = lockpick.breakRngState;
                if (d.linkedDoorIdx >= 0 && d.linkedDoorIdx < static_cast<int>(doors.size())) {
                    doors[d.linkedDoorIdx].lockBreakSeed = d.lockBreakSeed;
                }
            }
        }
        if (lockpick.pickSnappedJustNow) {
            lockpick.pickSnappedJustNow = false;
            if (lockpick.targetDoorIdx >= 0 && lockpick.targetDoorIdx < static_cast<int>(doors.size())) {
                auto& d = doors[lockpick.targetDoorIdx];
                d.lockBreakSeed = lockpick.breakRngState;
                if (d.linkedDoorIdx >= 0 && d.linkedDoorIdx < static_cast<int>(doors.size())) {
                    doors[d.linkedDoorIdx].lockBreakSeed = d.lockBreakSeed;
                }
            }
            if (hasHeldItem && heldItemType == ItemType::Lockpick) {
                hasHeldItem = false;
            } else {
                int lpId = backpack.findFirstAccessible(ItemType::Lockpick);
                if (lpId < 0) {
                    // Fallback: consume any lockpick in backpack if one was used
                    for (const auto& it : backpack.items) {
                        if (it.type == ItemType::Lockpick) { lpId = it.id; break; }
                    }
                }
                if (lpId >= 0) backpack.removeById(lpId);
                else inventory.lockpicks = std::max(0, inventory.lockpicks - 1);
            }
            syncInventoryCounts();
            if (inventory.lockpicks <= 0) {
                hudNoticeText = "OUT OF LOCKPICKS";
                hudNoticeTimer = 2.2f;
                lockpick.close();
            } else {
                hudNoticeText = "LOCKPICK SNAPPED - REPLACING";
                hudNoticeTimer = 1.5f;
            }
        } else if (lockpick.unlockedJustNow) {
            if (lockpick.targetDoorIdx >= 0 && lockpick.targetDoorIdx < static_cast<int>(doors.size())) {
                auto& d = doors[lockpick.targetDoorIdx];
                d.locked = false; // Stays unlocked permanently
                d.angularVel = 2.4f;
                // Double-door cabinets share 1 lock: unlocking one leaf unlocks both!
                if (d.linkedDoorIdx >= 0 && d.linkedDoorIdx < static_cast<int>(doors.size())) {
                    doors[d.linkedDoorIdx].locked = false;
                    doors[d.linkedDoorIdx].angularVel = 2.1f;
                }
            }
            lockpick.unlockedJustNow = false;
            lockpick.close();
        }
    }

    // Update sewer wall moss-scraping minigame in real time + emit 3D falling moss particles!
    if (mossMinigame.active) {
        mossMinigame.update(dt, audio);
        if (mossMinigame.cellsScrapedThisTick > 0 && mossMinigame.hasWorldPos) {
            Rng pRng(baseSeed ^ static_cast<uint64_t>(mossMinigame.remainingMossCells * 2654435761ULL + particles.size() * 97ULL));
            int count = std::min(5, (mossMinigame.cellsScrapedThisTick + 1) / 2);
            for (int k = 0; k < count; ++k) {
                Vec3 n = mossMinigame.patchNormal;
                Vec3 tang{-n.z, 0.0f, n.x};
                Vec3 spawnP = mossMinigame.patchWorldPos
                            + n * 0.06f
                            + tang * ((pRng.nextFloat() - 0.5f) * 0.42f)
                            + Vec3{0.0f, (pRng.nextFloat() - 0.5f) * 0.35f, 0.0f};
                Particle pt;
                pt.pos = spawnP;
                pt.vel = n * (0.25f + pRng.nextFloat() * 0.45f)
                       + tang * ((pRng.nextFloat() - 0.5f) * 0.6f)
                       + Vec3{0.0f, -0.35f, 0.0f};
                pt.life = 0.75f + pRng.nextFloat() * 0.45f;
                pt.color = {0.28f + pRng.nextFloat() * 0.14f, 0.62f + pRng.nextFloat() * 0.22f, 0.22f};
                pt.size = 0.045f + pRng.nextFloat() * 0.035f;
                pt.gravity = 6.8f;
                pt.sprite = SpriteType::WaterDrop; // Crisp solid square pixel particle!
                particles.push_back(pt);
            }
        }
        if (mossMinigame.completedJustNow) {
            if (mossMinigame.mode == ScrapeMode::ButcherRat) {
                if (mossMinigame.targetCreatureIdx >= 0 &&
                    mossMinigame.targetCreatureIdx < static_cast<int>(creatures.size())) {
                    creatures[mossMinigame.targetCreatureIdx].harvested = true;
                }
                if (mossMinigame.targetWorldItemIdx >= 0 &&
                    mossMinigame.targetWorldItemIdx < static_cast<int>(worldItems.size())) {
                    worldItems[mossMinigame.targetWorldItemIdx].pickedUp = true;
                }
                // Yield 3 pieces of 3x2x2 RatMeat!
                int packedMeat = 0;
                for (int m = 0; m < 3; ++m) {
                    if (backpack.tryAutoAdd(ItemType::RatMeat, 100) >= 0) {
                        packedMeat++;
                    } else {
                        worldItems.push_back({player.position, ItemType::RatMeat, false,
                                              map.currentRegX, map.currentRegZ, {}, 100});
                    }
                }
                hudNoticeText = (packedMeat == 3) ? "BUTCHERED: 3X RAT MEAT (3X2X2)"
                                                  : "BUTCHERED: 3X MEAT (PACK FULL -> DROPPED)";
                hudNoticeTimer = 2.4f;
            } else {
                if (mossMinigame.targetMossIdx >= 0 && mossMinigame.targetMossIdx < static_cast<int>(mossPatches.size())) {
                    mossPatches[mossMinigame.targetMossIdx].scraped = true;
                }
                // Add harvested 2x1x2 Moss into 3D backpack (or hand / floor if full)
                if (backpack.tryAutoAdd(ItemType::Moss, 0) >= 0) {
                    hudNoticeText = "HARVESTED MOSS (2X1X2)";
                    hudNoticeTimer = 2.0f;
                } else if (!hasHeldItem) {
                    hasHeldItem = true;
                    heldPlaceMode = false;
                    heldItemType = ItemType::Moss;
                    heldItemOrient = {};
                    heldItemDurability = 0;
                    resetHeldConsumableState(false);
                    hudNoticeText = "BACKPACK FULL - MOSS IN HAND";
                    hudNoticeTimer = 2.0f;
                } else {
                    worldItems.push_back({player.position, ItemType::Moss, false,
                                          map.currentRegX, map.currentRegZ, {}, 0});
                    hudNoticeText = "BACKPACK FULL - MOSS DROPPED";
                    hudNoticeTimer = 2.0f;
                }
            }
            syncInventoryCounts();
            audio.play(SoundId::Pickup, 0.9f);
            mossMinigame.completedJustNow = false;
            mossMinigame.close();
        }
    }

    // Update hovered interactable object & realistic held food/water consumption
    updateHover();
    updateHeldConsumption(dt, audio);
    if (grabbedDoorIdx >= 0 && grabbedDoorIdx < static_cast<int>(doors.size())) {
        if (length(doors[grabbedDoorIdx].hingePos - player.eyePosition()) > 3.2f) {
            grabbedDoorIdx = -1;
        }
    }

    // Infinite map streaming check as player moves across regions
    int rx = WorldGrid::floorDiv(static_cast<int>(std::floor(player.position.x)), cfg::REGION_SIZE);
    int rz = WorldGrid::floorDiv(static_cast<int>(std::floor(player.position.z)), cfg::REGION_SIZE);
    if (rx != map.currentRegX || rz != map.currentRegZ) {
        if (MegaGenerator::updateInfiniteStream(map, player.position, settings)) {
            worldStreamChanged = true;
            syncLockersFromMap();
            spawnRobotsInLoadedRegions();
        }
    }

    if (firePressed) {
        fireWeapon(audio);
    }

    // Survival resource drain handled above (hunger, thirst, stamina, flashlight battery)

    // Pickups
    for (auto& p : pickups) {
        if (p.collected) continue;
        if (lengthSq(p.pos - player.position) < 1.35f * 1.35f) {
            p.collected = true;
            audio.play(SoundId::Pickup);
            switch (p.kind) {
                case SpriteType::PickupMedkit: health = std::min(100.0f, health + 28.0f); break;
                case SpriteType::PickupOxygen: oxygen = std::min(100.0f, oxygen + 38.0f); break;
                case SpriteType::PickupAmmo:   ammo += 16; break;
                case SpriteType::PickupEnergy: energy = std::min(100.0f, energy + 45.0f); break;
                default: break;
            }
        }
    }

    // Exit beacon check -> descend deeper into megastructure
    if (lengthSq(map.exitPos - player.position) < 1.8f * 1.8f) {
        depth++;
        audio.play(SoundId::LevelDescend);
        generateLevel(baseSeed + static_cast<uint64_t>(depth) * 7919ULL);
        return;
    }

    // Robot Enemies AI (uses UN-LEANED detectionEyePosition() so Q/E corner peeking NEVER triggers enemies!)
    Vec3 target = player.detectionEyePosition();
    auto isWalkable = [&](float x, float z) -> bool {
        int ix = static_cast<int>(std::floor(x));
        int iz = static_cast<int>(std::floor(z));
        return map.world.getCell(ix, 0, iz).isSolid() &&
               map.world.getBlock(ix, 1, iz) == BlockType::Air &&
               map.world.getBlock(ix, 2, iz) == BlockType::Air;
    };

    // Checks robot body footprint against both WorldGrid walls and nearby prop colliders
    auto isFootprintClear = [&](float x, float z, float rad, const std::vector<AABB>& props) -> bool {
        if (!isWalkable(x - rad, z - rad) || !isWalkable(x + rad, z - rad) ||
            !isWalkable(x - rad, z + rad) || !isWalkable(x + rad, z + rad)) {
            return false;
        }
        AABB body{{x - rad, 1.05f, z - rad}, {x + rad, 2.35f, z + rad}};
        for (const auto& pc : props) {
            if (body.intersects(pc)) return false;
        }
        return true;
    };

    // Measure exact corridor centerline & half-width along perpendicular axis (exact integer voxel walls, zero jitter)
    auto measureCorridorCenter = [&](float x, float z, int axisX, int axisZ,
                                     float& outCenter, float& outHalfWidth) -> bool {
        (void)axisX;
        bool scanX = (axisZ != 0); // Moving along Z -> corridor width is along X
        int ix = static_cast<int>(std::floor(x));
        int iz = static_cast<int>(std::floor(z));
        int base = scanX ? ix : iz;
        int minC = base;
        int maxC = base;
        while (minC > base - 4) {
            int cx = scanX ? (minC - 1) : ix;
            int cz = scanX ? iz : (minC - 1);
            if (!isWalkable(cx + 0.5f, cz + 0.5f)) break;
            minC--;
        }
        while (maxC < base + 4) {
            int cx = scanX ? (maxC + 1) : ix;
            int cz = scanX ? iz : (maxC + 1);
            if (!isWalkable(cx + 0.5f, cz + 0.5f)) break;
            maxC++;
        }
        int span = maxC - minC + 1;
        if (span > 5) return false; // Wide open intersection/hall, not a bounded corridor
        outCenter = 0.5f * static_cast<float>(minC + maxC + 1);
        outHalfWidth = 0.5f * static_cast<float>(span);
        return true;
    };

    // Center-seeking 8-neighbor weighted A* (flat local 81x81 grid, zero heap hash maps, no corner cutting)
    auto findNextStepAStar = [&](const Vec3& fromPos, const Vec3& toPos) -> Vec3 {
        int sx = static_cast<int>(std::floor(fromPos.x));
        int sz = static_cast<int>(std::floor(fromPos.z));
        int gx = static_cast<int>(std::floor(toPos.x));
        int gz = static_cast<int>(std::floor(toPos.z));
        if (sx == gx && sz == gz) return toPos;

        constexpr int R = 40;
        constexpr int W = R * 2 + 1; // 81
        constexpr int N = W * W;     // 6561

        if (std::abs(gx - sx) > R || std::abs(gz - sz) > R) {
            gx = std::clamp(gx, sx - R, sx + R);
            gz = std::clamp(gz, sz - R, sz + R);
        }

        AABB searchBounds{{fromPos.x - 42.0f, 0.5f, fromPos.z - 42.0f},
                          {fromPos.x + 42.0f, 3.0f, fromPos.z + 42.0f}};
        std::vector<AABB> localProps;
        localProps.reserve(64);
        for (const auto& pc : map.world.propColliders()) {
            if (searchBounds.intersects(pc)) localProps.push_back(pc);
        }

        // Lazy walkability cache: -1 = unknown, 0 = blocked, 1 = open
        std::array<int8_t, N> walkCache{};
        walkCache.fill(-1);

        auto isCellClear = [&](int ix, int iz) -> bool {
            int lx = ix - sx + R;
            int lz = iz - sz + R;
            if (lx < 0 || lx >= W || lz < 0 || lz >= W) return false;
            int idx = lz * W + lx;
            if (walkCache[idx] >= 0) return walkCache[idx] == 1;
            bool ok = (map.world.getBlock(ix, 1, iz) == BlockType::Air &&
                       map.world.getBlock(ix, 2, iz) == BlockType::Air);
            if (ok) {
                AABB cellBox{{ix + 0.22f, 1.0f, iz + 0.22f}, {ix + 0.78f, 2.5f, iz + 0.78f}};
                for (const auto& pc : localProps) {
                    if (cellBox.intersects(pc)) { ok = false; break; }
                }
            }
            walkCache[idx] = ok ? 1 : 0;
            return ok;
        };

        // Corridor-center preference: cells adjacent to walls/props get a higher cost so A* stays on centerline!
        auto cellCenterPenalty = [&](int ix, int iz) -> float {
            int blockedAdj = 0;
            if (!isCellClear(ix + 1, iz)) blockedAdj++;
            if (!isCellClear(ix - 1, iz)) blockedAdj++;
            if (!isCellClear(ix, iz + 1)) blockedAdj++;
            if (!isCellClear(ix, iz - 1)) blockedAdj++;
            return (blockedAdj > 0) ? (0.75f * static_cast<float>(blockedAdj)) : 0.0f;
        };

        std::array<float, N> gScore{};
        gScore.fill(1e30f);
        std::array<int16_t, N> parent{};
        parent.fill(-1);

        struct Node {
            float f;
            int16_t idx;
            bool operator>(const Node& o) const { return f > o.f; }
        };
        std::priority_queue<Node, std::vector<Node>, std::greater<Node>> pq;

        int startIdx = R * W + R;
        int goalIdx = (gz - sz + R) * W + (gx - sx + R);
        gScore[startIdx] = 0.0f;
        parent[startIdx] = static_cast<int16_t>(startIdx);
        pq.push({static_cast<float>(std::hypot(gx - sx, gz - sz)), static_cast<int16_t>(startIdx)});

        static constexpr int DX[8] = {1, -1, 0, 0,  1,  1, -1, -1};
        static constexpr int DZ[8] = {0, 0, 1, -1,  1, -1,  1, -1};
        static constexpr float STEP_COST[8] = {1.0f, 1.0f, 1.0f, 1.0f, 1.4142f, 1.4142f, 1.4142f, 1.4142f};

        bool found = false;
        int explored = 0;
        while (!pq.empty() && explored < 2200) {
            auto [curF, curIdx] = pq.top();
            pq.pop();
            if (curIdx == goalIdx) {
                found = true;
                break;
            }
            int cx = (curIdx % W) - R + sx;
            int cz = (curIdx / W) - R + sz;
            explored++;

            for (int d = 0; d < 8; ++d) {
                int nx = cx + DX[d];
                int nz = cz + DZ[d];
                int nlx = nx - sx + R;
                int nlz = nz - sz + R;
                if (nlx < 0 || nlx >= W || nlz < 0 || nlz >= W) continue;
                int nIdx = nlz * W + nlx;

                bool isGoal = (nIdx == goalIdx);
                if (!isGoal && !isCellClear(nx, nz)) continue;
                // Strict no-corner-cutting for diagonal steps: BOTH adjacent cardinal cells must be open!
                if (d >= 4) {
                    if (!isCellClear(cx + DX[d], cz) || !isCellClear(cx, cz + DZ[d])) continue;
                }

                float ng = gScore[curIdx] + STEP_COST[d] + (isGoal ? 0.0f : cellCenterPenalty(nx, nz));
                if (ng < gScore[nIdx]) {
                    gScore[nIdx] = ng;
                    parent[nIdx] = curIdx;
                    float h = static_cast<float>(std::hypot(gx - nx, gz - nz));
                    pq.push({ng + h, static_cast<int16_t>(nIdx)});
                }
            }
        }

        if (!found) return toPos;

        int cur = goalIdx;
        while (parent[cur] >= 0 && parent[cur] != startIdx) {
            cur = parent[cur];
        }
        int nextX = (cur % W) - R + sx;
        int nextZ = (cur / W) - R + sz;

        // Snap waypoint cleanly to the exact corridor centerline when walking straight along a corridor
        float wx = nextX + 0.5f;
        float wz = nextZ + 0.5f;
        int stepDx = nextX - sx;
        int stepDz = nextZ - sz;
        if (stepDx == 0 || stepDz == 0) {
            float cLat = 0.0f, hW = 0.0f;
            if (measureCorridorCenter(wx, wz, stepDx, stepDz, cLat, hW)) {
                if (stepDx == 0 && isCellClear(static_cast<int>(std::floor(cLat)), nextZ)) wx = cLat;
                else if (stepDz == 0 && isCellClear(nextX, static_cast<int>(std::floor(cLat)))) wz = cLat;
            }
        }
        return {wx, 1.0f, wz};
    };

    // =========================================================================
    // COOPERATIVE ROBOT-VS-ROBOT PASSING NEGOTIATION ("Домовленість про розходження")
    // When two robots approach within 5.5m, they mutually commit to opposite sides
    // of the corridor so they smoothly pass diagonally without deadlocking or rubbing!
    // =========================================================================
    for (auto& e : enemies) {
        if (e.yieldTimer > 0.0f) {
            e.yieldTimer = std::max(0.0f, e.yieldTimer - dt);
            if (e.yieldTimer <= 0.0f) {
                e.yieldPartnerIdx = -1;
                e.yieldLateralDirX = 0.0f;
                e.yieldLateralDirZ = 0.0f;
            }
        }
    }
    for (size_t i = 0; i < enemies.size(); ++i) {
        if (!enemies[i].alive) continue;
        for (size_t j = i + 1; j < enemies.size(); ++j) {
            if (!enemies[j].alive) continue;
            float dx = enemies[j].pos.x - enemies[i].pos.x;
            float dz = enemies[j].pos.z - enemies[i].pos.z;
            float distSq = dx * dx + dz * dz;
            if (distSq > 5.5f * 5.5f || distSq < 1e-4f) continue;

            float dist = std::sqrt(distSq);
            Vec3 axis{dx / dist, 0.0f, dz / dist};
            Vec3 fwdI{std::sin(enemies[i].yaw), 0.0f, std::cos(enemies[i].yaw)};
            Vec3 fwdJ{std::sin(enemies[j].yaw), 0.0f, std::cos(enemies[j].yaw)};

            // Check if they are heading toward each other or overlapping in the same corridor
            bool approaching = (dot(fwdI, axis) > 0.15f || dot(fwdJ, Vec3{-axis.x, 0.0f, -axis.z}) > 0.15f || dist < 1.8f);
            if (!approaching) continue;

            // Keep existing negotiated sides while still passing the same partner
            if (enemies[i].yieldPartnerIdx == static_cast<int>(j) &&
                enemies[j].yieldPartnerIdx == static_cast<int>(i) &&
                enemies[i].yieldTimer > 0.0f && enemies[j].yieldTimer > 0.0f) {
                enemies[i].yieldTimer = 0.85f;
                enemies[j].yieldTimer = 0.85f;
                continue;
            }

            // Compute mutually opposite passing directions (right-hand rule, flipped if wall blocks)
            Vec3 rightOfAxis{-axis.z, 0.0f, axis.x};
            Vec3 mid = (enemies[i].pos + enemies[j].pos) * 0.5f;
            float posClear = 0.0f, negClear = 0.0f;
            for (float s = 0.3f; s <= 1.2f; s += 0.3f) {
                if (isWalkable(mid.x + rightOfAxis.x * s, mid.z + rightOfAxis.z * s)) posClear = s;
                if (isWalkable(mid.x - rightOfAxis.x * s, mid.z - rightOfAxis.z * s)) negClear = s;
            }
            float signI = (posClear >= negClear) ? 1.0f : -1.0f;

            enemies[i].yieldPartnerIdx = static_cast<int>(j);
            enemies[i].yieldLateralDirX = rightOfAxis.x * signI;
            enemies[i].yieldLateralDirZ = rightOfAxis.z * signI;
            enemies[i].yieldTimer = 1.2f;

            enemies[j].yieldPartnerIdx = static_cast<int>(i);
            enemies[j].yieldLateralDirX = -rightOfAxis.x * signI;
            enemies[j].yieldLateralDirZ = -rightOfAxis.z * signI;
            enemies[j].yieldTimer = 1.2f;
        }
    }

    // Helper lambdas for exact locker door geometry (handle, outward corridor normal, walkable stand point)
    auto doorHandlePos = [](const HingeDoor& d) -> Vec3 {
        float y = d.currentYaw();
        Vec3 leafDir{std::cos(y), 0.0f, -std::sin(y)};
        float handleX = std::max(0.07f, d.width - 0.08f);
        return d.hingePos + leafDir * handleX + Vec3{0.0f, d.height * 0.48f, 0.0f};
    };
    auto lockerDoorClosedMid = [](const HingeDoor& d) -> Vec3 {
        Vec3 closedDir{std::cos(d.closedYaw), 0.0f, -std::sin(d.closedYaw)};
        return d.hingePos + closedDir * (d.width * 0.5f);
    };
    auto lockerOutwardNormal = [&](const HingeDoor& d) -> Vec3 {
        Vec3 lc{
            0.5f * (d.lockerInterior.min.x + d.lockerInterior.max.x),
            1.0f,
            0.5f * (d.lockerInterior.min.z + d.lockerInterior.max.z)
        };
        Vec3 dMid = lockerDoorClosedMid(d);
        Vec3 n{dMid.x - lc.x, 0.0f, dMid.z - lc.z};
        float len = length(n);
        return (len > 1e-4f) ? (n / len) : Vec3{0.0f, 0.0f, 1.0f};
    };
    auto lockerStandPos = [&](const HingeDoor& d) -> Vec3 {
        Vec3 dMid = lockerDoorClosedMid(d);
        Vec3 outN = lockerOutwardNormal(d);
        for (float distOut : {0.92f, 0.78f, 1.10f, 0.65f}) {
            Vec3 cand{dMid.x + outN.x * distOut, 1.0f, dMid.z + outN.z * distOut};
            if (isWalkable(cand.x, cand.z)) return cand;
        }
        return Vec3{dMid.x + outN.x * 0.90f, 1.0f, dMid.z + outN.z * 0.90f};
    };

    // Detect if player is physically inside ANY locker interior (even while door is still closing!)
    int playerInAnyLockerIdx = -1;
    {
        AABB pBox = player.boundingBox();
        for (size_t di = 0; di < doors.size(); ++di) {
            if (doors[di].isLocker && doors[di].lockerInterior.intersects(pBox)) {
                playerInAnyLockerIdx = static_cast<int>(di);
                break;
            }
        }
    }

    Rng aiRng(static_cast<uint64_t>(player.position.x * 100.0f + player.position.z * 37.0f + enemies.size()));

    for (size_t eIdx = 0; eIdx < enemies.size(); ++eIdx) {
        auto& e = enemies[eIdx];
        if (!e.alive) continue;
        e.handIkActive[0] = false;
        e.handIkActive[1] = false;
        if (e.attackCooldown > 0.0f) e.attackCooldown -= dt;
        if (e.hurtFlash > 0.0f) e.hurtFlash -= dt;
        if (e.decisionCooldown > 0.0f) e.decisionCooldown -= dt;

        // Pre-filter nearby props for this robot's local obstacle avoidance
        AABB robotPropBounds{{e.pos.x - 4.5f, 0.5f, e.pos.z - 4.5f},
                             {e.pos.x + 4.5f, 3.0f, e.pos.z + 4.5f}};
        std::vector<AABB> nearProps;
        nearProps.reserve(16);
        for (const auto& pc : map.world.propColliders()) {
            if (robotPropBounds.intersects(pc)) nearProps.push_back(pc);
        }

        Vec3 eEye = {e.pos.x, e.pos.y + 2.12f, e.pos.z};
        Vec3 toPlayer = target - eEye;
        float dist = length(toPlayer);

        // Check line-of-sight to player (disabled when God Mode Invisibility is ON!)
        bool canSeePlayer = false;
        if (!godInvisible && dist <= 30.0f && dist > 0.1f) {
            Vec3 forward{std::sin(e.yaw), 0.0f, std::cos(e.yaw)};
            Vec3 toPlayerHoriz = normalize({toPlayer.x, 0.0f, toPlayer.z});
            bool inCone = (e.aiState == EnemyAIState::Chase || e.aiState == EnemyAIState::InvestigateLastSeen)
                              ? (dot(forward, toPlayerHoriz) > -0.2f)
                              : (dot(forward, toPlayerHoriz) > 0.35f);
            if (inCone) {
                Vec3 dir = toPlayer / dist;
                float wall = raycastWorld(eEye, dir, dist);
                bool blockedByDoor = false;
                for (const auto& d : doors) {
                    if (d.angle < 0.65f) {
                        float dtHit = 0.0f;
                        if (rayIntersectAABB(eEye, dir, d.worldBounds(), dist, dtHit)) {
                            blockedByDoor = true;
                            break;
                        }
                    }
                }
                if (wall >= dist - 0.08f && !blockedByDoor) {
                    canSeePlayer = true;
                }
            }
        }

        // If God Mode invisibility was toggled on during a chase, drop aggro immediately
        if (godInvisible && (e.aiState == EnemyAIState::Chase || e.aiState == EnemyAIState::InvestigateLastSeen)) {
            e.aiState = EnemyAIState::ReturnToAggro;
            e.alerted = false;
            e.sawPlayerEnterLockerIdx = -1;
            e.openingDoorIdx = -1;
            e.doorInteractTimer = 0.0f;
            e.pathTimer = 0.0f;
        }

        // If robot was actively chasing/seeing the player and the player enters or closes a locker in front of it,
        // check unobstructed LOS to the FRONT OUTSIDE of the locker door (so locker's own walls don't occlude it!)
        if (!godInvisible && playerInAnyLockerIdx >= 0 &&
            (e.aiState == EnemyAIState::Chase || e.aiState == EnemyAIState::InvestigateLastSeen)) {
            const auto& ld = doors[playerInAnyLockerIdx];
            Vec3 dMid = lockerDoorClosedMid(ld);
            Vec3 outN = lockerOutwardNormal(ld);
            Vec3 doorFrontEye = dMid + outN * 0.55f + Vec3{0.0f, 0.85f, 0.0f};
            float dFront = length(doorFrontEye - eEye);
            bool nearLastSeen = length({e.lastSeenPos.x - dMid.x, 0.0f, e.lastSeenPos.z - dMid.z}) < 3.5f;
            if ((e.aiState == EnemyAIState::Chase || nearLastSeen || e.sawPlayerEnterLockerIdx == playerInAnyLockerIdx) &&
                dFront <= 28.0f &&
                (dFront < 0.8f || raycastWorld(eEye, normalize(doorFrontEye - eEye), dFront) >= dFront - 0.35f)) {
                e.sawPlayerEnterLockerIdx = playerInAnyLockerIdx;
                e.lastSeenPos = lockerStandPos(ld);
            }
        }
        if (playerInAnyLockerIdx < 0 && e.openingDoorIdx < 0 && e.sawPlayerEnterLockerIdx >= 0 && canSeePlayer) {
            e.sawPlayerEnterLockerIdx = -1;
        }

        if (canSeePlayer && e.openingDoorIdx < 0) {
            if (e.aiState == EnemyAIState::Patrol || e.aiState == EnemyAIState::ReturnToAggro) {
                e.aggroOrigin = e.pos;
                e.alertPulseTimer = 0.0f;
            }
            e.aiState = EnemyAIState::Chase;
            e.alerted = true;
            e.lastSeenPos = (e.sawPlayerEnterLockerIdx >= 0 && e.sawPlayerEnterLockerIdx < static_cast<int>(doors.size()))
                                ? lockerStandPos(doors[e.sawPlayerEnterLockerIdx])
                                : player.position;
        } else if (e.aiState == EnemyAIState::Chase && !canSeePlayer) {
            e.aiState = EnemyAIState::InvestigateLastSeen;
            e.pathTimer = 0.0f;
            if (e.sawPlayerEnterLockerIdx >= 0 && e.sawPlayerEnterLockerIdx < static_cast<int>(doors.size())) {
                e.lastSeenPos = lockerStandPos(doors[e.sawPlayerEnterLockerIdx]);
            }
        }

        Vec3 prevPos = e.pos;

        if (e.aiState == EnemyAIState::Patrol) {
            e.alerted = false;
            if (e.turnPauseTimer > 0.0f) {
                e.turnPauseTimer -= dt;
                e.movePulseTimer = 0.0f;
                float targetYaw = std::atan2(static_cast<float>(e.pendingDirX),
                                             static_cast<float>(e.pendingDirZ));
                float diff = targetYaw - e.yaw;
                while (diff > PI) diff -= 2.0f * PI;
                while (diff < -PI) diff += 2.0f * PI;
                e.yaw += diff * std::min(1.0f, dt * 6.0f);
                if (e.turnPauseTimer <= 0.0f) {
                    e.dirX = e.pendingDirX;
                    e.dirZ = e.pendingDirZ;
                    e.yaw = targetYaw;
                }
            } else {
                // Steady patrol velocity from GameSettings (default 0.44 m/s -> 1 step per 1.50s)
                const float PATROL_SPEED = settings.enemyPatrolSpeed;
                int perpX = -e.dirZ, perpZ = e.dirX;

                // Measure corridor centerline & half-width
                float centerLat = (perpX != 0) ? e.pos.x : e.pos.z;
                float halfW = 1.2f;
                bool inBoundedCorridor = measureCorridorCenter(e.pos.x, e.pos.z, e.dirX, e.dirZ, centerLat, halfW);
                float maxSafeOffset = std::max(0.0f, halfW - 0.48f);

                // Compute desired lateral offset:
                // 1) Default = 0.0 (walk strictly down corridor centerline)
                // 2) If cooperative robot-vs-robot yield is active -> shift to agreed passing lane
                // 3) If an obstacle (prop/crate/locker) blocks centerline ahead -> sidestep diagonally around it!
                float desiredOffset = 0.0f;
                if (e.yieldTimer > 0.0f) {
                    float worldYieldDir = (perpX != 0) ? e.yieldLateralDirX : e.yieldLateralDirZ;
                    float ySign = (worldYieldDir >= 0.0f) ? 1.0f : -1.0f;
                    desiredOffset = clampf(ySign * 0.62f, -maxSafeOffset, maxSafeOffset);
                } else if (inBoundedCorridor) {
                    float fwdCenterX = (perpX != 0) ? centerLat : (e.pos.x + e.dirX * 1.15f);
                    float fwdCenterZ = (perpZ != 0) ? centerLat : (e.pos.z + e.dirZ * 1.15f);
                    float farCenterX = (perpX != 0) ? centerLat : (e.pos.x + e.dirX * 2.15f);
                    float farCenterZ = (perpZ != 0) ? centerLat : (e.pos.z + e.dirZ * 2.15f);

                    bool centerBlocked = !isFootprintClear(fwdCenterX, fwdCenterZ, 0.36f, nearProps) ||
                                         !isFootprintClear(farCenterX, farCenterZ, 0.36f, nearProps);
                    if (centerBlocked && maxSafeOffset > 0.25f) {
                        const float cands[] = {0.55f, -0.55f, 0.85f, -0.85f, 1.15f, -1.15f};
                        for (float c : cands) {
                            float off = clampf(c, -maxSafeOffset, maxSafeOffset);
                            float tx1 = fwdCenterX + ((perpX != 0) ? off : 0.0f);
                            float tz1 = fwdCenterZ + ((perpZ != 0) ? off : 0.0f);
                            float tx2 = farCenterX + ((perpX != 0) ? off : 0.0f);
                            float tz2 = farCenterZ + ((perpZ != 0) ? off : 0.0f);
                            if (isFootprintClear(tx1, tz1, 0.34f, nearProps) &&
                                isFootprintClear(tx2, tz2, 0.34f, nearProps)) {
                                desiredOffset = off;
                                break;
                            }
                        }
                    }
                }

                // Smoothly move diagonally toward target lateral lane (centerline or bypass lane)
                float curLat = (perpX != 0) ? e.pos.x : e.pos.z;
                float targetLat = centerLat + desiredOffset;
                float latErr = targetLat - curLat;
                float maxLatStep = PATROL_SPEED * 0.78f * dt; // ~38-degree smooth diagonal shift!
                float latDelta = inBoundedCorridor ? clampf(latErr, -maxLatStep, maxLatStep) : 0.0f;

                float stepX = e.dirX * PATROL_SPEED * dt + ((perpX != 0) ? latDelta : 0.0f);
                float stepZ = e.dirZ * PATROL_SPEED * dt + ((perpZ != 0) ? latDelta : 0.0f);
                float stepLen = std::hypot(stepX, stepZ);
                float maxStep = PATROL_SPEED * dt;
                if (stepLen > maxStep && stepLen > 1e-6f) {
                    stepX *= (maxStep / stepLen);
                    stepZ *= (maxStep / stepLen);
                }
                float nx = e.pos.x + stepX;
                float nz = e.pos.z + stepZ;

                if (isFootprintClear(nx, nz, 0.34f, nearProps)) {
                    e.pos.x = nx;
                    e.pos.z = nz;
                } else if (isFootprintClear(nx, e.pos.z, 0.32f, nearProps)) {
                    e.pos.x = nx;
                } else if (isFootprintClear(e.pos.x, nz, 0.32f, nearProps)) {
                    e.pos.z = nz;
                }

                // Smoothly face diagonal travel direction when sidestepping or returning to center
                float moveLen = std::hypot(e.pos.x - prevPos.x, e.pos.z - prevPos.z);
                if (moveLen > 1e-4f) {
                    float desiredYaw = std::atan2(e.pos.x - prevPos.x, e.pos.z - prevPos.z);
                    float yDiff = desiredYaw - e.yaw;
                    while (yDiff > PI) yDiff -= 2.0f * PI;
                    while (yDiff < -PI) yDiff += 2.0f * PI;
                    e.yaw += yDiff * std::min(1.0f, dt * 6.0f);
                }

                // Exact centerline intersection turn check:
                // NEVER turn into a perpendicular tunnel until aligned with its centerline!
                bool blockedAhead = !isWalkable(e.pos.x + e.dirX * 1.05f, e.pos.z + e.dirZ * 1.05f) ||
                                    !isFootprintClear(e.pos.x + e.dirX * 0.85f, e.pos.z + e.dirZ * 0.85f, 0.32f, nearProps);

                if (e.decisionCooldown <= 0.0f || blockedAhead) {
                    int leftX = -e.dirZ, leftZ = e.dirX;
                    int rightX = e.dirZ, rightZ = -e.dirX;

                    auto canTurnIntoBranch = [&](int bx, int bz) -> bool {
                        float probeX = e.pos.x + bx * 2.4f;
                        float probeZ = e.pos.z + bz * 2.4f;
                        if (!isWalkable(e.pos.x + bx * 1.3f, e.pos.z + bz * 1.3f) ||
                            !isWalkable(probeX, probeZ)) {
                            return false;
                        }
                        if (blockedAhead) return true; // Must turn if dead-end ahead
                        // Measure the perpendicular branch's centerline along our current forward axis
                        float branchCenter = 0.0f, branchHalfW = 0.0f;
                        if (measureCorridorCenter(probeX, probeZ, bx, bz, branchCenter, branchHalfW)) {
                            float myFwdCoord = (e.dirX != 0) ? e.pos.x : e.pos.z;
                            // Wait until robot reaches the exact centerline of the perpendicular tunnel!
                            return std::abs(myFwdCoord - branchCenter) <= 0.36f;
                        }
                        return true;
                    };

                    bool openFwd = !blockedAhead && isWalkable(e.pos.x + e.dirX * 2.0f, e.pos.z + e.dirZ * 2.0f);
                    bool openLeft = canTurnIntoBranch(leftX, leftZ);
                    bool openRight = canTurnIntoBranch(rightX, rightZ);

                    if (openLeft || openRight || blockedAhead) {
                        struct DirOpt { int dx, dz; };
                        std::vector<DirOpt> opts;
                        if (openFwd) opts.push_back({e.dirX, e.dirZ});
                        if (openLeft) opts.push_back({leftX, leftZ});
                        if (openRight) opts.push_back({rightX, rightZ});

                        DirOpt chosen{e.dirX, e.dirZ};
                        if (!opts.empty()) chosen = opts[aiRng.rangeInt(0, static_cast<int>(opts.size()) - 1)];
                        else if (blockedAhead) chosen = {-e.dirX, -e.dirZ};

                        if (chosen.dx != e.dirX || chosen.dz != e.dirZ) {
                            e.pendingDirX = chosen.dx;
                            e.pendingDirZ = chosen.dz;
                            e.turnPauseTimer = 0.9f;
                        }
                        e.decisionCooldown = 4.5f;
                    }
                }
            }
        } else if (e.aiState == EnemyAIState::Chase || e.aiState == EnemyAIState::InvestigateLastSeen) {
            float chaseSpeed = settings.enemyChaseSpeed;
            e.alerted = true;
            e.alertPulseTimer -= dt;
            if (e.alertPulseTimer <= 0.0f) {
                e.alertPulseTimer = 0.62f;
                audio.play3D(SoundId::RobotAlertPulse, eEye, 0.95f);
            }

            Vec3 goalPos = (e.aiState == EnemyAIState::Chase) ? player.position : e.lastSeenPos;

            // If robot saw player enter a locker, walk up to the walkable spot in front of it,
            // reach out with its right hand via 2-bone IK to grab the handle, and physically pull the door open!
            bool handlingLockerDoor = false;
            if (e.sawPlayerEnterLockerIdx >= 0 && e.sawPlayerEnterLockerIdx < static_cast<int>(doors.size())) {
                auto& ld = doors[e.sawPlayerEnterLockerIdx];
                Vec3 dMid = lockerDoorClosedMid(ld);
                Vec3 outN = lockerOutwardNormal(ld);
                Vec3 standPos = lockerStandPos(ld);
                if (e.aiState == EnemyAIState::InvestigateLastSeen) {
                    goalPos = standPos;
                }

                float dToDoor = length({dMid.x - e.pos.x, 0.0f, dMid.z - e.pos.z});
                float dToStand = length({standPos.x - e.pos.x, 0.0f, standPos.z - e.pos.z});
                bool closeEnoughToGrab = (e.openingDoorIdx == e.sawPlayerEnterLockerIdx) ||
                                         (e.aiState == EnemyAIState::InvestigateLastSeen &&
                                          (dToDoor < 1.50f || dToStand < 0.72f));

                if (closeEnoughToGrab) {
                    handlingLockerDoor = true;
                    e.openingDoorIdx = e.sawPlayerEnterLockerIdx;
                    e.doorInteractTimer += dt;

                    // Turn smoothly to face the locker door
                    Vec3 toDoor{dMid.x - e.pos.x, 0.0f, dMid.z - e.pos.z};
                    if (lengthSq(toDoor) > 1e-4f) {
                        float desiredYaw = std::atan2(toDoor.x, toDoor.z);
                        float yDiff = desiredYaw - e.yaw;
                        while (yDiff > PI) yDiff -= 2.0f * PI;
                        while (yDiff < -PI) yDiff += 2.0f * PI;
                        e.yaw += yDiff * std::min(1.0f, dt * 11.0f);
                    }

                    constexpr float REACH_TIME = 0.28f;
                    // Position body comfortably in front of handle, stepping slightly back as door swings open
                    if (e.doorInteractTimer < REACH_TIME && dToDoor > 1.05f) {
                        Vec3 stepDir = normalize({standPos.x - e.pos.x, 0.0f, standPos.z - e.pos.z});
                        float nx = e.pos.x + stepDir.x * std::min(chaseSpeed, 1.8f) * dt;
                        float nz = e.pos.z + stepDir.z * std::min(chaseSpeed, 1.8f) * dt;
                        if (isFootprintClear(nx, nz, 0.32f, nearProps)) {
                            e.pos.x = nx;
                            e.pos.z = nz;
                        }
                    } else if (e.doorInteractTimer >= REACH_TIME && dToDoor < 1.28f) {
                        float nx = e.pos.x + outN.x * 0.55f * dt;
                        float nz = e.pos.z + outN.z * 0.55f * dt;
                        if (isFootprintClear(nx, nz, 0.32f, nearProps)) {
                            e.pos.x = nx;
                            e.pos.z = nz;
                        }
                    }

                    // Procedural right-hand 2-bone IK target: reach smoothly to handle, then track swinging handle!
                    Vec3 handlePos = doorHandlePos(ld);
                    Vec3 fwd{std::sin(e.yaw), 0.0f, std::cos(e.yaw)};
                    Vec3 left{std::cos(e.yaw), 0.0f, -std::sin(e.yaw)};
                    Vec3 rightHandRest = Vec3{e.pos.x, e.pos.y + 1.95f, e.pos.z} + fwd * 0.26f - left * 0.38f;
                    float reachT = clampf(e.doorInteractTimer / REACH_TIME, 0.0f, 1.0f);
                    float smoothT = reachT * reachT * (3.0f - 2.0f * reachT);
                    e.handIkActive[1] = true;
                    e.handWorldPos[1] = rightHandRest + (handlePos - rightHandRest) * smoothT;

                    // Phase 2: physically drag/pull the hinged door open via angular velocity!
                    if (e.doorInteractTimer >= REACH_TIME) {
                        e.handWorldPos[1] = handlePos;
                        ld.angularVel = clampf(ld.angularVel + 16.0f * dt, -5.0f, 4.4f);
                    }

                    // Done once door is swung wide open (or safety timeout)
                    if (ld.angle >= 1.25f || e.doorInteractTimer >= 1.85f) {
                        e.handIkActive[1] = false;
                        e.openingDoorIdx = -1;
                        e.sawPlayerEnterLockerIdx = -1;
                        e.doorInteractTimer = 0.0f;
                        e.aiState = EnemyAIState::Chase;
                        e.lastSeenPos = player.position;
                    }
                }
            }

            if (handlingLockerDoor) {
                // Robot is actively grabbing and pulling the locker door open
            } else if (e.aiState == EnemyAIState::InvestigateLastSeen &&
                       e.sawPlayerEnterLockerIdx < 0 &&
                       lengthSq({goalPos.x - e.pos.x, 0.0f, goalPos.z - e.pos.z}) < 1.25f * 1.25f) {
                e.aiState = EnemyAIState::ReturnToAggro;
                e.alerted = false;
                e.pathTimer = 0.0f;
                e.movePulseTimer = 0.0f;
            } else {
                e.pathTimer -= dt;
                float wpDistSq = lengthSq({e.nextWaypoint.x - e.pos.x, 0.0f, e.nextWaypoint.z - e.pos.z});
                if (e.pathTimer <= 0.0f || !e.hasWaypoint || wpDistSq < 0.25f) {
                    e.pathTimer = 0.25f;
                    e.nextWaypoint = findNextStepAStar(e.pos, goalPos);
                    e.hasWaypoint = true;
                }

                Vec3 moveTarget = (e.aiState == EnemyAIState::Chase && canSeePlayer && dist < 3.5f)
                                      ? player.position
                                      : e.nextWaypoint;
                if (e.yieldTimer > 0.0f) {
                    moveTarget.x += e.yieldLateralDirX * 0.55f;
                    moveTarget.z += e.yieldLateralDirZ * 0.55f;
                }
                Vec3 horiz = {moveTarget.x - e.pos.x, 0.0f, moveTarget.z - e.pos.z};
                float hDist = length(horiz);
                if (hDist > 0.05f) {
                    Vec3 moveDir = horiz / hDist;
                    float desiredYaw = std::atan2(moveDir.x, moveDir.z);
                    float yDiff = desiredYaw - e.yaw;
                    while (yDiff > PI) yDiff -= 2.0f * PI;
                    while (yDiff < -PI) yDiff += 2.0f * PI;
                    e.yaw += yDiff * std::min(1.0f, dt * 10.0f);

                    if (e.aiState != EnemyAIState::Chase || dist > 1.15f) {
                        float nx = e.pos.x + moveDir.x * chaseSpeed * dt;
                        float nz = e.pos.z + moveDir.z * chaseSpeed * dt;
                        if (isFootprintClear(nx, nz, 0.34f, nearProps)) {
                            e.pos.x = nx;
                            e.pos.z = nz;
                        } else {
                            if (isFootprintClear(nx, e.pos.z, 0.32f, nearProps)) e.pos.x = nx;
                            if (isFootprintClear(e.pos.x, nz, 0.32f, nearProps)) e.pos.z = nz;
                        }
                    }
                }

                if (!godMode && !godInvisible && e.aiState == EnemyAIState::Chase && dist < 1.45f && e.attackCooldown <= 0.0f) {
                    health -= 15.0f;
                    damageFlash = 0.6f;
                    e.attackCooldown = 1.0f;
                    audio.play(SoundId::PlayerHurt);
                }
            }
        } else {
            // RETURN TO AGGRO POINT (via center-seeking weighted A*)
            e.alerted = false;
            float distAggroSq = lengthSq({e.aggroOrigin.x - e.pos.x, 0.0f, e.aggroOrigin.z - e.pos.z});
            if (distAggroSq < 1.3f * 1.3f) {
                e.aiState = EnemyAIState::Patrol;
                e.decisionCooldown = 0.5f;
            } else {
                e.pathTimer -= dt;
                float wpDistSq = lengthSq({e.nextWaypoint.x - e.pos.x, 0.0f, e.nextWaypoint.z - e.pos.z});
                if (e.pathTimer <= 0.0f || !e.hasWaypoint || wpDistSq < 0.25f) {
                    e.pathTimer = 0.35f;
                    e.nextWaypoint = findNextStepAStar(e.pos, e.aggroOrigin);
                    e.hasWaypoint = true;
                }
                const float RETURN_SPEED = settings.enemyPatrolSpeed;
                Vec3 moveTarget = e.nextWaypoint;
                if (e.yieldTimer > 0.0f) {
                    moveTarget.x += e.yieldLateralDirX * 0.55f;
                    moveTarget.z += e.yieldLateralDirZ * 0.55f;
                }
                Vec3 horiz = {moveTarget.x - e.pos.x, 0.0f, moveTarget.z - e.pos.z};
                float hDist = length(horiz);
                if (hDist > 0.05f) {
                    Vec3 moveDir = horiz / hDist;
                    float desiredYaw = std::atan2(moveDir.x, moveDir.z);
                    float yDiff = desiredYaw - e.yaw;
                    while (yDiff > PI) yDiff -= 2.0f * PI;
                    while (yDiff < -PI) yDiff += 2.0f * PI;
                    e.yaw += yDiff * std::min(1.0f, dt * 6.0f);

                    float nx = e.pos.x + moveDir.x * RETURN_SPEED * dt;
                    float nz = e.pos.z + moveDir.z * RETURN_SPEED * dt;
                    if (isFootprintClear(nx, nz, 0.34f, nearProps)) {
                        e.pos.x = nx;
                        e.pos.z = nz;
                    } else {
                        if (isFootprintClear(nx, e.pos.z, 0.32f, nearProps)) e.pos.x = nx;
                        if (isFootprintClear(e.pos.x, nz, 0.32f, nearProps)) e.pos.z = nz;
                    }
                }
            }
        }

        // Gentle cooperative physical separation so two passing robots never clip through each other
        for (size_t j = 0; j < enemies.size(); ++j) {
            if (j == eIdx || !enemies[j].alive) continue;
            float sdx = e.pos.x - enemies[j].pos.x;
            float sdz = e.pos.z - enemies[j].pos.z;
            float sdSq = sdx * sdx + sdz * sdz;
            constexpr float MIN_SEP = 0.82f;
            if (sdSq < MIN_SEP * MIN_SEP && sdSq > 1e-5f) {
                float sd = std::sqrt(sdSq);
                float push = (MIN_SEP - sd) * 0.5f;
                float px = e.pos.x + (sdx / sd) * push;
                float pz = e.pos.z + (sdz / sd) * push;
                if (isFootprintClear(px, pz, 0.32f, nearProps)) {
                    e.pos.x = px;
                    e.pos.z = pz;
                }
            }
        }

        // =========================================================================
        // RAIN WORLD-STYLE PROCEDURAL FOOT STEPPING & SPRING-DAMPER BODY DYNAMICS
        // idx 0 = Left (+X local), idx 1 = Right (-X local)
        // =========================================================================
        e.vel = (e.pos - prevPos) / std::max(dt, 1e-4f);
        float speedXZ = std::hypot(e.vel.x, e.vel.z);
        Vec3 fwdVec{std::sin(e.yaw), 0.0f, std::cos(e.yaw)};
        Vec3 leftVec{std::cos(e.yaw), 0.0f, -std::sin(e.yaw)}; // +X in robot local space

        // Initialize feet in an exact half-cycle staggered stance so Right foot (idx 1) steps forward first
        // and Left/Right alternate with symmetric ~1.50s intervals!
        if (!e.feet[0].initialized || !e.feet[1].initialized) {
            e.feet[0].worldPos = e.pos + leftVec * (0.182f) + fwdVec * (0.11f);
            e.feet[0].worldPos.y = 1.0f;
            e.feet[0].targetPos = e.feet[0].worldPos;
            e.feet[0].initialized = true;

            e.feet[1].worldPos = e.pos + leftVec * (-0.182f) - fwdVec * (0.52f); // Right trailing -> steps FIRST!
            e.feet[1].worldPos.y = 1.0f;
            e.feet[1].targetPos = e.feet[1].worldPos;
            e.feet[1].initialized = true;
        }

        for (int pass = 0; pass < 2; ++pass) {
            int i = (pass == 0) ? 1 : 0; // Right foot (1) checked first
            int localSide = (i == 0) ? 1 : -1;
            Vec3 ideal = e.pos + leftVec * (localSide * 0.182f);
            ideal.y = 1.0f;

            if (e.feet[i].stepping) {
                e.feet[i].stepT += dt / e.feet[i].stepDuration;
                if (e.feet[i].stepT >= 1.0f) {
                    e.feet[i].worldPos = e.feet[i].targetPos;
                    e.feet[i].worldPos.y = 1.0f;
                    e.feet[i].stepping = false;
                    e.feet[i].stepT = 0.0f;

                    e.pelvisVelY -= e.alerted ? 1.85f : 1.15f;
                    audio.play3D(SoundId::RobotStep, e.feet[i].worldPos, e.alerted ? 0.72f : 1.0f);
                } else {
                    float t = e.feet[i].stepT;
                    float horizT = std::pow(t, 0.65f);
                    float liftH = e.alerted ? 0.40f : 0.34f;
                    e.feet[i].worldPos.x = e.feet[i].startPos.x + (e.feet[i].targetPos.x - e.feet[i].startPos.x) * horizT;
                    e.feet[i].worldPos.z = e.feet[i].startPos.z + (e.feet[i].targetPos.z - e.feet[i].startPos.z) * horizT;
                    e.feet[i].worldPos.y = 1.0f + std::sin(t * PI) * liftH;
                }
            } else {
                bool otherBusy = e.alerted
                                     ? (e.feet[1 - i].stepping && e.feet[1 - i].stepT < 0.65f)
                                     : e.feet[1 - i].stepping;
                if (!otherBusy) {
                    Vec3 offset = e.feet[i].worldPos - ideal;
                    Vec3 moveDir = (speedXZ > 0.15f)
                                       ? Vec3{e.vel.x / speedXZ, 0.0f, e.vel.z / speedXZ}
                                       : fwdVec;
                    // Signed distance BEHIND the hip along travel direction (+ = trailing behind, - = ahead!)
                    float behindDist = -dot(offset, moveDir);
                    float lateralDist = std::abs(dot(offset, Vec3{-moveDir.z, 0.0f, moveDir.x}));

                    // Patrol: foot triggers ONLY when trailing >= 0.54m behind hip (or >0.35m sideways on turn)
                    // At v=0.44 m/s and landing at +0.56m ahead, full 1.10m stance = ~2.50s + 0.44s swing = 2.94s cycle -> 1 step / 1.47s!
                    float triggerBehind = e.alerted ? 0.34f : 0.54f;
                    bool shouldStep = (behindDist > triggerBehind) || (lateralDist > 0.52f);
                    if (shouldStep) {
                        e.feet[i].stepping = true;
                        e.feet[i].stepT = 0.0f;
                        e.feet[i].stepDuration = e.alerted ? 0.14f : 0.44f;
                        e.feet[i].startPos = e.feet[i].worldPos;

                        if (speedXZ > 0.15f) {
                            float leadAmt = e.alerted
                                                ? clampf(speedXZ * e.feet[i].stepDuration * 1.05f, 0.40f, 0.64f)
                                                : (0.56f + speedXZ * e.feet[i].stepDuration);
                            e.feet[i].targetPos = ideal + moveDir * leadAmt;
                        } else {
                            e.feet[i].targetPos = ideal;
                        }
                        e.feet[i].targetPos.y = 1.0f;
                    }
                }
            }

            // Reachability clamp (max horizontal reach = 0.68m for 1.288m leg at 1.092m hip height)
            float hdx = e.feet[i].worldPos.x - ideal.x;
            float hdz = e.feet[i].worldPos.z - ideal.z;
            float hDist = std::hypot(hdx, hdz);
            constexpr float MAX_HORIZ_REACH = 0.68f;
            if (hDist > MAX_HORIZ_REACH) {
                float scale = MAX_HORIZ_REACH / hDist;
                e.feet[i].worldPos.x = ideal.x + hdx * scale;
                e.feet[i].worldPos.z = ideal.z + hdz * scale;
            }
        }

        // Spring-damper pelvis bounce & torso lean from real velocity (or forward hunch when pulling a locker door!)
        float pelvisTarget = (e.openingDoorIdx >= 0) ? -0.11f : 0.0f;
        e.pelvisVelY += (-150.0f * (e.pelvisOffsetY - pelvisTarget) - 14.0f * e.pelvisVelY) * dt;
        e.pelvisOffsetY = clampf(e.pelvisOffsetY + e.pelvisVelY * dt, -0.15f, 0.10f);
        float targetLean = (e.openingDoorIdx >= 0)
                               ? 0.46f
                               : clampf(dot(e.vel, fwdVec) * 0.055f, -0.08f, 0.28f);
        e.torsoLeanX += (targetLean - e.torsoLeanX) * std::min(1.0f, dt * 10.0f);

        // Spring-damper arms counter-balancing actual foot positions
        for (int i = 0; i < 2; ++i) {
            int otherSide = ((1 - i) == 0) ? 1 : -1;
            Vec3 otherIdeal = e.pos + leftVec * (otherSide * 0.182f);
            float legFwd = dot(e.feet[1 - i].worldPos - otherIdeal, fwdVec);
            float targetArm = clampf(-legFwd * 1.35f, -0.85f, 0.85f);
            e.armVel[i] += (110.0f * (targetArm - e.armAngle[i]) - 11.0f * e.armVel[i]) * dt;
            e.armAngle[i] += e.armVel[i] * dt;
        }
    }

    // Projectiles
    for (auto& pr : projectiles) {
        pr.life -= dt;
        pr.pos += pr.vel * dt;
        int ix = static_cast<int>(std::floor(pr.pos.x));
        int iy = static_cast<int>(std::floor(pr.pos.y));
        int iz = static_cast<int>(std::floor(pr.pos.z));
        if (map.world.getCell(ix, iy, iz).isOpaque()) {
            pr.life = 0.0f;
            continue;
        }
        if (!pr.fromPlayer && lengthSq(pr.pos - player.detectionEyePosition()) < 0.55f * 0.55f) {
            health -= pr.damage;
            damageFlash = 0.6f;
            pr.life = 0.0f;
            audio.play(SoundId::PlayerHurt);
        }
    }
    projectiles.erase(
        std::remove_if(projectiles.begin(), projectiles.end(),
                       [](const Projectile& p) { return p.life <= 0.0f; }),
        projectiles.end());

    // Particles
    for (auto& pt : particles) {
        pt.life -= dt;
        pt.vel.y -= pt.gravity * dt;
        pt.pos += pt.vel * dt;
    }
    particles.erase(
        std::remove_if(particles.begin(), particles.end(),
                       [](const Particle& p) { return p.life <= 0.0f; }),
        particles.end());

    // Process burrow respawn timers for killed rats
    for (size_t ri = 0; ri < burrowRespawns.size();) {
        burrowRespawns[ri].timer -= dt;
        if (burrowRespawns[ri].timer <= 0.0f) {
            int bIdx = burrowRespawns[ri].burrowIdx;
            if (burrowRespawns[ri].hasPos) {
                bIdx = -1;
                for (size_t bi = 0; bi < map.ratBurrows.size(); ++bi) {
                    if (lengthSq(map.ratBurrows[bi].pos - burrowRespawns[ri].burrowPos) < 0.04f) {
                        bIdx = static_cast<int>(bi);
                        break;
                    }
                }
            }
            if (bIdx >= 0 && bIdx < static_cast<int>(map.ratBurrows.size())) {
                const auto& br = map.ratBurrows[bIdx];
                WorldCreature rat;
                rat.pos = {br.pos.x + br.normalX * 0.50f, br.floorY, br.pos.z + br.normalZ * 0.50f};
                rat.yaw = std::atan2(static_cast<float>(br.normalX), static_cast<float>(br.normalZ));
                rat.hp = 20.0f;
                rat.state = RatState::Roaming;
                rat.burrowIdx = bIdx;
                rat.homeBurrowPos = br.pos;
                rat.hasHomePos = true;
                rat.floorY = br.floorY;
                rat.wanderDirX = static_cast<float>(br.normalX);
                rat.wanderDirZ = static_cast<float>(br.normalZ);
                rat.wanderTimer = 1.5f;
                rat.regX = br.regX;
                rat.regZ = br.regZ;
                creatures.push_back(rat);
            }
            burrowRespawns.erase(burrowRespawns.begin() + static_cast<ptrdiff_t>(ri));
        } else {
            ++ri;
        }
    }

    // =========================================================================
    // HORNED RAT ECOLOGY: RAIN WORLD MARKER KINEMATICS, 4-PAW IK STEPPING,
    // FURNITURE & FLOOR-ITEM OBSTACLE SENSING, UNIFIED RAGDOLL & VOCALIZATIONS
    // =========================================================================
    constexpr float RAT_AI_SLEEP_DIST_SQ = 100.0f * 100.0f;
    constexpr float RAT_SIGHT_DIST = 12.0f;
    constexpr float RAT_SIGHT_DIST_SQ = RAT_SIGHT_DIST * RAT_SIGHT_DIST;
    constexpr float RAT_AUDIO_DIST_SQ = 38.0f * 38.0f;

    auto initRatRagdoll = [&](WorldCreature& cr, const Vec3& impulseDir, float impulseSpeed) {
        if (!cr.markersInitialized) cr.initMarkersFromPose();
        cr.state = RatState::Dead;
        cr.ragdoll.active = true;
        cr.ragdoll.settled = false;
        cr.ragdoll.settleTimer = 0.0f;
        Vec3 fwd{std::sin(cr.yaw), 0.0f, std::cos(cr.yaw)};
        Vec3 baseImp = impulseDir * impulseSpeed;
        static constexpr float IMP_WEIGHT[RAT_MARKER_COUNT] = {1.15f, 1.05f, 0.85f, 0.65f, 0.50f};
        for (int mi = 0; mi < RAT_MARKER_COUNT; ++mi) {
            cr.ragdoll.nodes[mi].pos = cr.markers[mi].pos;
            cr.ragdoll.nodes[mi].radius = RAT_MARKER_RADII[mi];
            cr.ragdoll.nodes[mi].vel = cr.markers[mi].vel + baseImp * IMP_WEIGHT[mi]
                                     + Vec3{0.0f, (1.2f + 0.8f * IMP_WEIGHT[mi]) * (impulseSpeed > 0.05f ? 1.0f : 0.2f), 0.0f};
        }
        cr.ragdoll.rollAngle = cr.bodyRoll;
        float sideSign = (impulseDir.x * fwd.z - impulseDir.z * fwd.x >= 0.0f) ? 1.0f : -1.0f;
        cr.ragdoll.rollVel = sideSign * (5.5f + impulseSpeed * 0.7f);
    };

    auto pushOutAABB3D = [&](Vec3& p, Vec3& v, float r, const AABB& box,
                             float restitution, float friction, bool& outOnGround) -> bool {
        Vec3 closest{
            std::clamp(p.x, box.min.x, box.max.x),
            std::clamp(p.y, box.min.y, box.max.y),
            std::clamp(p.z, box.min.z, box.max.z)
        };
        Vec3 diff = p - closest;
        float d2 = lengthSq(diff);
        if (d2 >= r * r) return false;
        if (d2 > 1e-8f) {
            float d = std::sqrt(d2);
            Vec3 n = diff / d;
            p += n * (r - d);
            float vn = dot(v, n);
            if (vn < 0.0f) {
                v -= n * ((1.0f + restitution) * vn);
                Vec3 vt = v - n * dot(v, n);
                v -= vt * (1.0f - friction);
            }
            if (n.y > 0.55f) outOnGround = true;
        } else {
            float topPen = (box.max.y + r) - p.y;
            if (topPen > 0.0f && topPen < 0.35f) {
                p.y = box.max.y + r;
                if (v.y < 0.0f) v.y = -v.y * restitution;
                v.x *= friction;
                v.z *= friction;
                outOnGround = true;
            } else {
                float dxMin = std::abs(p.x - box.min.x), dxMax = std::abs(box.max.x - p.x);
                float dzMin = std::abs(p.z - box.min.z), dzMax = std::abs(box.max.z - p.z);
                float m = std::min({dxMin, dxMax, dzMin, dzMax});
                if (m == dxMin)      { p.x = box.min.x - r; v.x = std::min(0.0f, v.x); }
                else if (m == dxMax) { p.x = box.max.x + r; v.x = std::max(0.0f, v.x); }
                else if (m == dzMin) { p.z = box.min.z - r; v.z = std::min(0.0f, v.z); }
                else                 { p.z = box.max.z + r; v.z = std::max(0.0f, v.z); }
            }
        }
        return true;
    };

    auto resolveNodeWorldCollisions = [&](Vec3& p, Vec3& v, float r, float restitution,
                                          float friction, bool& outOnGround, float& outDoorHitSpeed,
                                          bool collideFloorItems) {
        int minX = static_cast<int>(std::floor(p.x - r));
        int maxX = static_cast<int>(std::floor(p.x + r));
        int minY = static_cast<int>(std::floor(p.y - r));
        int maxY = static_cast<int>(std::floor(p.y + r));
        int minZ = static_cast<int>(std::floor(p.z - r));
        int maxZ = static_cast<int>(std::floor(p.z + r));
        for (int ix = minX; ix <= maxX; ++ix) {
            for (int iy = minY; iy <= maxY; ++iy) {
                for (int iz = minZ; iz <= maxZ; ++iz) {
                    Cell c = map.world.getCell(ix, iy, iz);
                    if (!c.isSolid()) continue;
                    AABB cellBox{
                        {static_cast<float>(ix), static_cast<float>(iy), static_cast<float>(iz)},
                        {static_cast<float>(ix + 1), static_cast<float>(iy) + c.topHeight(), static_cast<float>(iz + 1)}
                    };
                    pushOutAABB3D(p, v, r, cellBox, restitution, friction, outOnGround);
                }
            }
        }
        for (const auto& prop : map.world.props()) {
            if (!prop.collidable) continue;
            if (p.x + r < prop.box.min.x || p.x - r > prop.box.max.x ||
                p.z + r < prop.box.min.z || p.z - r > prop.box.max.z ||
                p.y + r < prop.box.min.y || p.y - r > prop.box.max.y) continue;
            pushOutAABB3D(p, v, r, prop.box, restitution, friction, outOnGround);
        }
        for (const auto& d : doors) {
            if (d.isHatch) continue;
            if (std::abs(d.hingePos.x - p.x) > 2.2f || std::abs(d.hingePos.z - p.z) > 2.2f) continue;
            AABB db = d.worldBounds();
            if (p.x + r < db.min.x || p.x - r > db.max.x ||
                p.z + r < db.min.z || p.z - r > db.max.z ||
                p.y + r < db.min.y || p.y - r > db.max.y) continue;
            if (pushOutAABB3D(p, v, r, db, restitution, friction, outOnGround)) {
                float dVel = std::abs(d.angularVel);
                if (dVel > 0.25f) {
                    float yawNow = d.currentYaw();
                    Vec3 doorNormal{-std::sin(yawNow) * d.openSign, 0.0f, std::cos(yawNow) * d.openSign};
                    if (d.angularVel < 0.0f) doorNormal = -doorNormal;
                    v += doorNormal * (dVel * 1.4f);
                    outDoorHitSpeed = std::max(outDoorHitSpeed, dVel);
                }
            }
        }
        if (collideFloorItems) {
            for (const auto& wi : worldItems) {
                if (wi.pickedUp) continue;
                if (std::abs(wi.pos.x - p.x) > 1.4f || std::abs(wi.pos.z - p.z) > 1.4f) continue;
                AABB ib = wi.worldBounds();
                if (p.x + r < ib.min.x || p.x - r > ib.max.x ||
                    p.z + r < ib.min.z || p.z - r > ib.max.z ||
                    p.y + r < ib.min.y || p.y - r > ib.max.y) continue;
                pushOutAABB3D(p, v, r, ib, restitution, friction, outOnGround);
            }
            if (backpackMode == BackpackMode::OnGround) {
                AABB bpb{{backpackGroundPos.x - 0.22f, backpackGroundPos.y, backpackGroundPos.z - 0.16f},
                         {backpackGroundPos.x + 0.22f, backpackGroundPos.y + 0.55f, backpackGroundPos.z + 0.16f}};
                pushOutAABB3D(p, v, r, bpb, restitution, friction, outOnGround);
            }
        }
    };

    auto gatherLocalRatObstacles = [&](const Vec3& center, float floorY, float range,
                                       std::vector<AABB>& outObs) {
        outObs.clear();
        AABB query{{center.x - range, floorY + 0.02f, center.z - range},
                   {center.x + range, floorY + 0.42f, center.z + range}};
        for (const auto& prop : map.world.props()) {
            if (!prop.collidable) continue;
            if (query.intersects(prop.box)) outObs.push_back(prop.box);
        }
        for (const auto& d : doors) {
            if (d.isHatch) continue;
            if (std::abs(d.hingePos.x - center.x) > range + 1.5f ||
                std::abs(d.hingePos.z - center.z) > range + 1.5f) continue;
            AABB db = d.worldBounds();
            if (query.intersects(db)) outObs.push_back(db);
        }
        for (const auto& wi : worldItems) {
            if (wi.pickedUp) continue;
            if (std::abs(wi.pos.x - center.x) > range + 1.0f ||
                std::abs(wi.pos.z - center.z) > range + 1.0f) continue;
            AABB ib = wi.worldBounds();
            if (query.intersects(ib)) outObs.push_back(ib);
        }
        if (backpackMode == BackpackMode::OnGround) {
            AABB bpb{{backpackGroundPos.x - 0.22f, backpackGroundPos.y, backpackGroundPos.z - 0.16f},
                     {backpackGroundPos.x + 0.22f, backpackGroundPos.y + 0.55f, backpackGroundPos.z + 0.16f}};
            if (query.intersects(bpb)) outObs.push_back(bpb);
        }
    };

    auto isRatVoxelWalkable = [&](float x, float z, float floorY) -> bool {
        int ix = static_cast<int>(std::floor(x));
        int iz = static_cast<int>(std::floor(z));
        int iy = static_cast<int>(std::floor(floorY + 0.1f));
        return map.world.getBlock(ix, iy, iz) == BlockType::Air &&
               map.world.getCell(ix, iy - 1, iz).isSolid();
    };

    auto isRatSpotClear = [&](float x, float z, float floorY, float rad,
                              const std::vector<AABB>& obs, const Vec3* ignoreNearBurrow = nullptr) -> bool {
        if (!isRatVoxelWalkable(x, z, floorY) ||
            !isRatVoxelWalkable(x - rad, z - rad, floorY) ||
            !isRatVoxelWalkable(x + rad, z - rad, floorY) ||
            !isRatVoxelWalkable(x - rad, z + rad, floorY) ||
            !isRatVoxelWalkable(x + rad, z + rad, floorY)) {
            if (!ignoreNearBurrow || lengthSq({x - ignoreNearBurrow->x, 0.0f, z - ignoreNearBurrow->z}) > 0.42f * 0.42f) {
                return false;
            }
        }
        AABB body{{x - rad, floorY + 0.03f, z - rad}, {x + rad, floorY + 0.38f, z + rad}};
        for (const auto& ob : obs) {
            if (body.intersects(ob)) return false;
        }
        return true;
    };

    auto steerRatWhiskers = [&](WorldCreature& cr, const Vec3& wantDir, float lookAhead,
                                const std::vector<AABB>& obs, const Vec3* goalBurrow) -> Vec3 {
        float baseAng = std::atan2(wantDir.x, wantDir.z);
        auto rayClearDist = [&](float ang) -> float {
            float dx = std::sin(ang), dz = std::cos(ang);
            const float probes[3] = {0.26f, 0.54f, lookAhead};
            float reached = 0.0f;
            for (float pd : probes) {
                if (!isRatSpotClear(cr.pos.x + dx * pd, cr.pos.z + dz * pd, cr.floorY, 0.17f, obs, goalBurrow)) {
                    return reached;
                }
                reached = pd;
            }
            return lookAhead;
        };

        if (rayClearDist(baseAng) >= lookAhead - 0.01f) {
            return wantDir;
        }

        const float s = (cr.avoidSideSign >= 0.0f) ? 1.0f : -1.0f;
        const float offsets[10] = {
             0.38f * s, -0.38f * s,
             0.78f * s, -0.78f * s,
             1.22f * s, -1.22f * s,
             1.68f * s, -1.68f * s,
             2.35f * s, -2.35f * s
        };

        float bestScore = -1e9f;
        float bestAng = baseAng + PI;
        float bestSide = s;
        for (float off : offsets) {
            float candAng = baseAng + off;
            float clr = rayClearDist(candAng);
            if (clr <= 0.01f) continue;
            float align = std::cos(off);
            float sideBonus = (off * s > 0.0f) ? 0.12f : 0.0f;
            float score = (clr / lookAhead) * 2.2f + align * 0.65f + sideBonus;
            if (score > bestScore) {
                bestScore = score;
                bestAng = candAng;
                bestSide = (off >= 0.0f) ? 1.0f : -1.0f;
            }
        }
        cr.avoidSideSign = bestSide;
        return {std::sin(bestAng), 0.0f, std::cos(bestAng)};
    };

    auto findRatSubcellStep = [&](const Vec3& fromPos, const Vec3& toPos, float floorY,
                                  const std::vector<AABB>& obs) -> Vec3 {
        constexpr float CELL = 0.5f;
        constexpr int R = 16;
        constexpr int W = R * 2 + 1; // 33
        constexpr int N = W * W;     // 1089

        int sx = static_cast<int>(std::floor(fromPos.x / CELL));
        int sz = static_cast<int>(std::floor(fromPos.z / CELL));
        int gx = std::clamp(static_cast<int>(std::floor(toPos.x / CELL)), sx - R, sx + R);
        int gz = std::clamp(static_cast<int>(std::floor(toPos.z / CELL)), sz - R, sz + R);
        if (sx == gx && sz == gz) return toPos;

        std::array<int8_t, N> clearCache{};
        clearCache.fill(-1);
        auto subClear = [&](int cx, int cz) -> bool {
            int lx = cx - sx + R;
            int lz = cz - sz + R;
            if (lx < 0 || lx >= W || lz < 0 || lz >= W) return false;
            int idx = lz * W + lx;
            if (clearCache[idx] >= 0) return clearCache[idx] == 1;
            float wx = (cx + 0.5f) * CELL;
            float wz = (cz + 0.5f) * CELL;
            bool ok = isRatSpotClear(wx, wz, floorY, 0.16f, obs, &toPos);
            clearCache[idx] = ok ? 1 : 0;
            return ok;
        };

        std::array<float, N> gScore{};
        gScore.fill(1e30f);
        std::array<int16_t, N> parent{};
        parent.fill(-1);
        struct ANode {
            float f;
            int16_t idx;
            bool operator>(const ANode& o) const { return f > o.f; }
        };
        std::priority_queue<ANode, std::vector<ANode>, std::greater<ANode>> pq;

        int startIdx = R * W + R;
        int goalIdx = (gz - sz + R) * W + (gx - sx + R);
        gScore[startIdx] = 0.0f;
        parent[startIdx] = static_cast<int16_t>(startIdx);
        pq.push({static_cast<float>(std::hypot(gx - sx, gz - sz)), static_cast<int16_t>(startIdx)});

        static constexpr int DX[8] = {1, -1, 0, 0,  1,  1, -1, -1};
        static constexpr int DZ[8] = {0, 0, 1, -1,  1, -1,  1, -1};
        static constexpr float COST[8] = {1.0f, 1.0f, 1.0f, 1.0f, 1.4142f, 1.4142f, 1.4142f, 1.4142f};

        bool found = false;
        int explored = 0;
        while (!pq.empty() && explored < 650) {
            auto [curF, curIdx] = pq.top();
            pq.pop();
            (void)curF;
            if (curIdx == goalIdx) { found = true; break; }
            int cx = (curIdx % W) - R + sx;
            int cz = (curIdx / W) - R + sz;
            explored++;

            for (int d = 0; d < 8; ++d) {
                int nx = cx + DX[d];
                int nz = cz + DZ[d];
                int nlx = nx - sx + R;
                int nlz = nz - sz + R;
                if (nlx < 0 || nlx >= W || nlz < 0 || nlz >= W) continue;
                int nIdx = nlz * W + nlx;
                bool isGoal = (nIdx == goalIdx);
                if (!isGoal && !subClear(nx, nz)) continue;
                if (d >= 4 && (!subClear(cx + DX[d], cz) || !subClear(cx, cz + DZ[d]))) continue;

                float ng = gScore[curIdx] + COST[d];
                if (ng < gScore[nIdx]) {
                    gScore[nIdx] = ng;
                    parent[nIdx] = curIdx;
                    pq.push({ng + static_cast<float>(std::hypot(gx - nx, gz - nz)), static_cast<int16_t>(nIdx)});
                }
            }
        }
        if (!found) return toPos;
        int cur = goalIdx;
        int prev = goalIdx;
        while (parent[cur] >= 0 && parent[cur] != startIdx) {
            prev = cur;
            cur = parent[cur];
        }
        int pick = (parent[prev] == cur && prev != goalIdx) ? prev : cur;
        float wx = ((pick % W) - R + sx + 0.5f) * CELL;
        float wz = ((pick / W) - R + sz + 0.5f) * CELL;
        return {wx, floorY, wz};
    };

    auto resolveLiveRatCollisions = [&](WorldCreature& cr, float prevY, float& outDoorHit) {
        constexpr float R = 0.17f;
        Vec3 p{cr.pos.x, cr.pos.y + R, cr.pos.z};
        Vec3 dummyV{};
        bool onGround = false;
        resolveNodeWorldCollisions(p, dummyV, R, 0.0f, 1.0f, onGround, outDoorHit, true);
        cr.pos.x = p.x;
        cr.pos.z = p.z;
        int ix = static_cast<int>(std::floor(cr.pos.x));
        int iz = static_cast<int>(std::floor(cr.pos.z));
        int iy = static_cast<int>(std::floor(cr.floorY + 0.1f));
        Cell below = map.world.getCell(ix, iy - 1, iz);
        if (below.isSolid()) {
            float targetY = static_cast<float>(iy - 1) + below.topHeight();
            cr.pos.y = prevY + (targetY - prevY) * std::min(1.0f, dt * 14.0f);
        }
    };

    auto updateRatMarkersAndPaws = [&](WorldCreature& cr, const Vec3& prevPos, const std::vector<AABB>& localObs) {
        if (!cr.markersInitialized) {
            cr.initMarkersFromPose();
        }

        cr.vel = (cr.pos - prevPos) / std::max(dt, 1e-4f);
        float speedXZ = std::hypot(cr.vel.x, cr.vel.z);
        Vec3 fwd{std::sin(cr.yaw), 0.0f, std::cos(cr.yaw)};
        Vec3 left{std::cos(cr.yaw), 0.0f, -std::sin(cr.yaw)};

        if (cr.state == RatState::Emerging || cr.state == RatState::EnteringBurrow) {
            bool emerging = (cr.state == RatState::Emerging);
            float t = std::clamp(cr.stateTimer / 0.24f, 0.0f, 1.0f);
            int bIdx = (cr.targetBurrowIdx >= 0) ? cr.targetBurrowIdx : cr.burrowIdx;
            Vec3 bPos = cr.pos;
            Vec3 bOut = emerging ? fwd : (-fwd);
            if (bIdx >= 0 && bIdx < static_cast<int>(map.ratBurrows.size())) {
                const auto& br = map.ratBurrows[bIdx];
                bPos = {br.pos.x, br.floorY, br.pos.z};
                bOut = {static_cast<float>(br.normalX), 0.0f, static_cast<float>(br.normalZ)};
            }
            Vec3 bLeft{bOut.z, 0.0f, -bOut.x};

            if (emerging) {
                float scan = std::sin(t * PI * 2.4f) * (1.0f - t);
                auto segD = [&](float lag) {
                    float st = std::clamp((t - lag) / (1.0f - lag * 0.6f), 0.0f, 1.0f);
                    float sSmooth = st * st * (3.0f - 2.0f * st);
                    return -0.34f + 0.86f * sSmooth;
                };
                float dChest  = segD(0.08f) + 0.07f;
                float dHead   = segD(0.00f) + 0.18f;
                float dPelvis = segD(0.22f) - 0.11f;
                float dTailM  = segD(0.36f) - 0.34f;
                float dTailT  = segD(0.48f) - 0.52f;

                float lowSqueeze = (1.0f - t) * 0.045f;
                cr.markers[0].pos = bPos + bOut * dHead   + bLeft * (0.055f * scan) + Vec3{0.0f, 0.22f - lowSqueeze * 0.6f, 0.0f};
                cr.markers[1].pos = bPos + bOut * dChest  + bLeft * (0.020f * scan) + Vec3{0.0f, 0.17f - lowSqueeze, 0.0f};
                cr.markers[2].pos = bPos + bOut * dPelvis + Vec3{0.0f, 0.17f - lowSqueeze, 0.0f};
                cr.markers[3].pos = bPos + bOut * dTailM  + Vec3{0.0f, 0.08f, 0.0f};
                cr.markers[4].pos = bPos + bOut * dTailT  + Vec3{0.0f, 0.16f + 0.20f * t, 0.0f};
                cr.headLookDir = normalize(bOut + bLeft * (0.55f * scan) + Vec3{0.0f, 0.10f * (1.0f - t), 0.0f});

                for (int k = 0; k < 4; ++k) {
                    float side = (k % 2 == 0) ? 0.052f : -0.052f;
                    float phase = t * 18.0f + k * 1.57f;
                    float lift = std::max(0.0f, std::sin(phase)) * 0.032f;
                    float pd = (k < 2) ? (dChest + 0.05f + 0.04f * std::cos(phase))
                                       : (dPelvis + 0.02f + 0.04f * std::cos(phase));
                    cr.paws[k].worldPos = bPos + bOut * pd + bLeft * side + Vec3{0.0f, lift, 0.0f};
                    cr.paws[k].stepping = false;
                }
            } else {
                Vec3 bIn = -bOut;
                auto diveD = [&](float lag, float startOut) {
                    float st = std::clamp((t - lag) / (1.0f - lag * 0.5f), 0.0f, 1.0f);
                    return startOut - 0.90f * st;
                };
                float dHead   = diveD(0.00f, 0.28f);
                float dChest  = diveD(0.08f, 0.39f);
                float dPelvis = diveD(0.20f, 0.57f);
                float dTailM  = diveD(0.32f, 0.80f);
                float dTailT  = diveD(0.42f, 0.98f);
                float arch = std::sin(t * PI);

                cr.markers[0].pos = bPos + bOut * dHead   + Vec3{0.0f, 0.16f - 0.05f * arch, 0.0f};
                cr.markers[1].pos = bPos + bOut * dChest  + Vec3{0.0f, 0.15f - 0.03f * arch, 0.0f};
                cr.markers[2].pos = bPos + bOut * dPelvis + Vec3{0.0f, 0.18f + 0.03f * arch, 0.0f};
                cr.markers[3].pos = bPos + bOut * dTailM  + bLeft * (0.04f * std::sin(t * 22.0f)) + Vec3{0.0f, 0.10f, 0.0f};
                cr.markers[4].pos = bPos + bOut * dTailT  + bLeft * (0.07f * std::sin(t * 22.0f - 0.8f)) + Vec3{0.0f, 0.20f * (1.0f - t) + 0.08f, 0.0f};
                cr.headLookDir = normalize(bIn - Vec3{0.0f, 0.35f * arch, 0.0f});

                for (int k = 0; k < 4; ++k) {
                    float side = (k % 2 == 0) ? 0.052f : -0.052f;
                    float phase = t * 24.0f + k * 1.57f;
                    float lift = std::max(0.0f, std::sin(phase)) * 0.038f;
                    float pd = (k < 2) ? (dChest - 0.05f - 0.04f * std::cos(phase))
                                       : (dPelvis - 0.02f - 0.05f * std::cos(phase));
                    cr.paws[k].worldPos = bPos + bOut * pd + bLeft * side + Vec3{0.0f, lift, 0.0f};
                    cr.paws[k].stepping = false;
                }
            }
            return;
        }

        bool fleeing = (cr.state == RatState::Fleeing);

        float targetChestOff  = fleeing ? 0.010f : 0.0f;
        float targetPelvisOff = fleeing ? 0.008f : 0.0f;
        cr.chestVelY  += (-220.0f * (cr.chestOffsetY  - targetChestOff)  - 18.0f * cr.chestVelY)  * dt;
        cr.pelvisVelY += (-220.0f * (cr.pelvisOffsetY - targetPelvisOff) - 18.0f * cr.pelvisVelY) * dt;
        cr.chestOffsetY  = std::clamp(cr.chestOffsetY  + cr.chestVelY  * dt, -0.055f, 0.065f);
        cr.pelvisOffsetY = std::clamp(cr.pelvisOffsetY + cr.pelvisVelY * dt, -0.055f, 0.065f);

        float wantRoll = std::clamp(cr.turnRate * (fleeing ? 0.045f : 0.025f), -0.26f, 0.26f);
        cr.bodyRoll += (wantRoll - cr.bodyRoll) * std::min(1.0f, dt * 12.0f);

        Vec3 prevChest  = cr.markers[1].pos;
        Vec3 prevPelvis = cr.markers[2].pos;
        Vec3 prevHead   = cr.markers[0].pos;

        cr.markers[1].pos = {
            cr.pos.x + fwd.x * 0.070f,
            cr.pos.y + 0.170f + cr.chestOffsetY,
            cr.pos.z + fwd.z * 0.070f
        };

        Vec3 chestToPelvis{cr.markers[2].pos.x - cr.markers[1].pos.x, 0.0f, cr.markers[2].pos.z - cr.markers[1].pos.z};
        chestToPelvis -= fwd * (0.35f * dt);
        float cpLen = length(chestToPelvis);
        Vec3 cpDir = (cpLen > 1e-4f) ? (chestToPelvis / cpLen) : (-fwd);
        float frontFootFwd = 0.5f * dot((cr.paws[0].worldPos + cr.paws[1].worldPos) * 0.5f - cr.markers[1].pos, fwd);
        float hindFootFwd  = 0.5f * dot((cr.paws[2].worldPos + cr.paws[3].worldPos) * 0.5f - cr.markers[2].pos, fwd);
        float spineSpan = std::clamp(0.180f + (frontFootFwd - hindFootFwd) * 0.22f, 0.145f, 0.215f);

        cr.markers[2].pos = {
            cr.markers[1].pos.x + cpDir.x * spineSpan,
            cr.pos.y + 0.170f + cr.pelvisOffsetY,
            cr.markers[1].pos.z + cpDir.z * spineSpan
        };

        Vec3 desiredLook = fwd;
        Vec3 headTarget = cr.markers[1].pos + fwd * 0.110f + Vec3{0.0f, 0.060f, 0.0f};
        if (!fleeing && cr.wanderPauseTimer > 0.0f) {
            float sniffYaw = 0.42f * std::sin(cr.animTime * 4.2f);
            float sniffBob = -0.035f + 0.025f * std::sin(cr.animTime * 11.5f);
            Vec3 sniffDir = normalize(fwd * std::cos(sniffYaw) + left * std::sin(sniffYaw));
            headTarget = cr.markers[1].pos + sniffDir * 0.115f + Vec3{0.0f, 0.055f + sniffBob, 0.0f};
            desiredLook = normalize(sniffDir + Vec3{0.0f, sniffBob * 2.2f, 0.0f});
        } else if (!fleeing) {
            float probe = 0.14f * std::sin(cr.animTime * 3.1f);
            desiredLook = normalize(fwd + left * probe);
            headTarget = cr.markers[1].pos + desiredLook * 0.110f + Vec3{0.0f, 0.058f, 0.0f};
        } else {
            headTarget = cr.markers[1].pos + fwd * 0.122f + Vec3{0.0f, 0.042f, 0.0f};
            desiredLook = normalize(fwd - Vec3{0.0f, 0.08f, 0.0f});
        }
        cr.markers[0].pos += (headTarget - cr.markers[0].pos) * std::min(1.0f, dt * 22.0f);
        cr.headLookDir = normalize(cr.headLookDir + (desiredLook - cr.headLookDir) * std::min(1.0f, dt * 16.0f));

        cr.markers[0].vel = (cr.markers[0].pos - prevHead)   / std::max(dt, 1e-4f);
        cr.markers[1].vel = (cr.markers[1].pos - prevChest)  / std::max(dt, 1e-4f);
        cr.markers[2].vel = (cr.markers[2].pos - prevPelvis) / std::max(dt, 1e-4f);

        Vec3 spineBack = normalize(Vec3{cr.markers[2].pos.x - cr.markers[1].pos.x, 0.0f, cr.markers[2].pos.z - cr.markers[1].pos.z});
        if (lengthSq(spineBack) < 1e-5f) spineBack = -fwd;

        float sprintBlend = std::clamp(speedXZ / 3.2f, 0.0f, 1.0f);
        Vec3 restTailMid = cr.markers[2].pos + spineBack * 0.230f + Vec3{0.0f, -0.085f + 0.035f * sprintBlend, 0.0f};
        Vec3 restTailTip = cr.markers[3].pos + spineBack * (0.180f + 0.060f * sprintBlend)
                         + Vec3{0.0f, 0.260f * (1.0f - 0.65f * sprintBlend), 0.0f};

        for (int ti = 3; ti <= 4; ++ti) {
            const Vec3& targetRest = (ti == 3) ? restTailMid : restTailTip;
            cr.markers[ti].vel += (targetRest - cr.markers[ti].pos) * (58.0f * dt);
            cr.markers[ti].vel *= std::max(0.0f, 1.0f - 9.5f * dt);
            cr.markers[ti].pos += cr.markers[ti].vel * dt;

            const Vec3& parentP = cr.markers[ti - 1].pos;
            float segLen = (ti == 3) ? 0.245f : 0.310f;
            Vec3 d = cr.markers[ti].pos - parentP;
            float l = length(d);
            if (l > 1e-4f) {
                cr.markers[ti].pos = parentP + d * (segLen / l);
            }
            cr.markers[ti].pos.y = std::max(cr.pos.y + 0.035f, cr.markers[ti].pos.y);
            for (const auto& ob : localObs) {
                bool g = false;
                pushOutAABB3D(cr.markers[ti].pos, cr.markers[ti].vel, 0.035f, ob, 0.0f, 0.9f, g);
            }
        }

        Vec3 pelvisFwd = normalize(Vec3{cr.markers[1].pos.x - cr.markers[2].pos.x, 0.0f, cr.markers[1].pos.z - cr.markers[2].pos.z});
        if (lengthSq(pelvisFwd) < 1e-5f) pelvisFwd = fwd;
        Vec3 pelvisLeft{pelvisFwd.z, 0.0f, -pelvisFwd.x};
        Vec3 moveDir = (speedXZ > 0.08f) ? Vec3{cr.vel.x / speedXZ, 0.0f, cr.vel.z / speedXZ} : fwd;

        static constexpr float PAW_SIDE[4] = {0.050f, -0.050f, 0.062f, -0.062f};
        static constexpr float PAW_FWD[4]  = {0.058f,  0.058f, 0.015f,  0.015f};
        static constexpr int ORDER[4] = {1, 2, 0, 3};

        for (int pass = 0; pass < 4; ++pass) {
            int k = ORDER[pass];
            bool isFront = (k < 2);
            const Vec3& bodyM = isFront ? cr.markers[1].pos : cr.markers[2].pos;
            const Vec3& bodyF = isFront ? fwd               : pelvisFwd;
            const Vec3& bodyL = isFront ? left              : pelvisLeft;

            Vec3 ideal{
                bodyM.x + bodyL.x * PAW_SIDE[k] + bodyF.x * PAW_FWD[k],
                cr.pos.y,
                bodyM.z + bodyL.z * PAW_SIDE[k] + bodyF.z * PAW_FWD[k]
            };

            if (cr.paws[k].stepping) {
                cr.paws[k].stepT += dt / std::max(cr.paws[k].stepDuration, 0.03f);
                if (cr.paws[k].stepT >= 1.0f) {
                    cr.paws[k].worldPos = cr.paws[k].targetPos;
                    cr.paws[k].worldPos.y = cr.pos.y;
                    cr.paws[k].stepping = false;
                    cr.paws[k].stepT = 0.0f;
                    if (isFront) cr.chestVelY  -= (fleeing ? 0.85f : 0.36f);
                    else         cr.pelvisVelY -= (fleeing ? 0.95f : 0.38f);
                } else {
                    float t = cr.paws[k].stepT;
                    float horizT = std::pow(t, 0.68f);
                    float liftH = fleeing ? 0.072f : 0.040f;
                    cr.paws[k].worldPos.x = cr.paws[k].startPos.x + (cr.paws[k].targetPos.x - cr.paws[k].startPos.x) * horizT;
                    cr.paws[k].worldPos.z = cr.paws[k].startPos.z + (cr.paws[k].targetPos.z - cr.paws[k].startPos.z) * horizT;
                    cr.paws[k].worldPos.y = cr.pos.y + std::sin(t * PI) * liftH;
                }
            } else {
                bool gaitBlocked = false;
                if (fleeing) {
                    int otherGirdle0 = isFront ? 2 : 0;
                    int otherGirdle1 = isFront ? 3 : 1;
                    gaitBlocked = (cr.paws[otherGirdle0].stepping && cr.paws[otherGirdle0].stepT < 0.55f) ||
                                  (cr.paws[otherGirdle1].stepping && cr.paws[otherGirdle1].stepT < 0.55f);
                } else {
                    bool isPairA = (k == 0 || k == 3);
                    int opp0 = isPairA ? 1 : 0;
                    int opp1 = isPairA ? 2 : 3;
                    gaitBlocked = (cr.paws[opp0].stepping && cr.paws[opp0].stepT < 0.80f) ||
                                  (cr.paws[opp1].stepping && cr.paws[opp1].stepT < 0.80f);
                }

                if (!gaitBlocked) {
                    Vec3 offset = cr.paws[k].worldPos - ideal;
                    float behindDist = -dot(offset, moveDir);
                    float latDist = std::abs(dot(offset, Vec3{-moveDir.z, 0.0f, moveDir.x}));
                    float restDist = std::hypot(offset.x, offset.z);

                    float triggerBehind = fleeing ? 0.095f : 0.072f;
                    bool shouldStep = (speedXZ > 0.06f)
                                          ? (behindDist > triggerBehind || latDist > 0.068f)
                                          : (restDist > 0.048f);
                    if (shouldStep) {
                        cr.paws[k].stepping = true;
                        cr.paws[k].stepT = 0.0f;
                        float asym = (fleeing && (k == 1 || k == 3)) ? 0.015f : 0.0f;
                        cr.paws[k].stepDuration = (fleeing ? 0.085f : 0.155f) + asym;
                        cr.paws[k].startPos = cr.paws[k].worldPos;

                        if (speedXZ > 0.06f) {
                            float leadAmt = fleeing
                                                ? std::clamp(speedXZ * cr.paws[k].stepDuration * 0.95f, 0.11f, 0.19f)
                                                : (0.078f + speedXZ * cr.paws[k].stepDuration * 0.85f);
                            cr.paws[k].targetPos = ideal + moveDir * leadAmt;
                        } else {
                            cr.paws[k].targetPos = ideal;
                        }
                        cr.paws[k].targetPos.y = cr.pos.y;
                    }
                }
            }

            float hdx = cr.paws[k].worldPos.x - ideal.x;
            float hdz = cr.paws[k].worldPos.z - ideal.z;
            float hDist = std::hypot(hdx, hdz);
            constexpr float MAX_PAW_REACH = 0.21f;
            if (hDist > MAX_PAW_REACH) {
                float sc = MAX_PAW_REACH / hDist;
                cr.paws[k].worldPos.x = ideal.x + hdx * sc;
                cr.paws[k].worldPos.z = ideal.z + hdz * sc;
            }
            cr.paws[k].worldPos.y = std::max(cr.pos.y, cr.paws[k].worldPos.y);
        }
    };

    std::vector<AABB> localRatObs;
    localRatObs.reserve(32);

    for (size_t ci = 0; ci < creatures.size(); ++ci) {
        auto& cr = creatures[ci];
        if (cr.harvested) continue;

        float dxPlayer = cr.pos.x - player.position.x;
        float dyPlayer = cr.pos.y - player.position.y;
        float dzPlayer = cr.pos.z - player.position.z;
        float distPlayerSq = dxPlayer * dxPlayer + dyPlayer * dyPlayer + dzPlayer * dzPlayer;

        if (cr.state == RatState::Dead) {
            if (!cr.ragdoll.active) {
                initRatRagdoll(cr, {0.0f, 0.0f, 0.0f}, 0.0f);
            }
            if (distPlayerSq > RAT_AI_SLEEP_DIST_SQ) continue;

            if (cr.ragdoll.settled && std::abs(player.position.y - cr.pos.y) < 1.0f && distPlayerSq < 0.65f * 0.65f) {
                float pSpd = std::hypot(player.velocity.x, player.velocity.z);
                if (pSpd > 0.35f) {
                    cr.ragdoll.settled = false;
                    cr.ragdoll.settleTimer = 0.0f;
                    Vec3 push = normalize(Vec3{dxPlayer, 0.0f, dzPlayer} + Vec3{0.001f, 0.0f, 0.0f});
                    for (auto& n : cr.ragdoll.nodes) n.vel += push * (pSpd * 0.55f) + Vec3{0.0f, 0.6f, 0.0f};
                }
            }

            if (!cr.ragdoll.settled) {
                constexpr int SUBSTEPS = 2;
                float subDt = dt / static_cast<float>(SUBSTEPS);
                bool anyGround = false;
                for (int step = 0; step < SUBSTEPS; ++step) {
                    for (auto& n : cr.ragdoll.nodes) {
                        n.vel.y -= 18.0f * subDt;
                        n.vel *= std::max(0.0f, 1.0f - 1.6f * subDt);
                        n.pos += n.vel * subDt;
                    }
                    auto solveLink = [](RatRagdollNode& a, RatRagdollNode& b, float restLen, float stiffness) {
                        Vec3 d = b.pos - a.pos;
                        float len = length(d);
                        if (len < 1e-5f) return;
                        float err = (len - restLen) / len * stiffness;
                        Vec3 corr = d * (err * 0.5f);
                        a.pos += corr;
                        b.pos -= corr;
                        a.vel += corr * 8.0f;
                        b.vel -= corr * 8.0f;
                    };
                    for (int iter = 0; iter < 3; ++iter) {
                        solveLink(cr.ragdoll.nodes[0], cr.ragdoll.nodes[1], 0.125f, 0.90f);
                        solveLink(cr.ragdoll.nodes[1], cr.ragdoll.nodes[2], 0.180f, 0.92f);
                        solveLink(cr.ragdoll.nodes[2], cr.ragdoll.nodes[3], 0.245f, 0.85f);
                        solveLink(cr.ragdoll.nodes[3], cr.ragdoll.nodes[4], 0.310f, 0.80f);
                        Vec3 hp = cr.ragdoll.nodes[0].pos - cr.ragdoll.nodes[2].pos;
                        float hpLen = length(hp);
                        if (hpLen < 0.22f && hpLen > 1e-5f) {
                            Vec3 push = hp * ((0.22f - hpLen) / hpLen * 0.35f);
                            cr.ragdoll.nodes[0].pos += push;
                            cr.ragdoll.nodes[2].pos -= push;
                        }
                    }
                    for (auto& n : cr.ragdoll.nodes) {
                        bool g = false;
                        float doorHit = 0.0f;
                        resolveNodeWorldCollisions(n.pos, n.vel, n.radius, 0.22f, 0.76f, g, doorHit, true);
                        if (g) anyGround = true;
                    }
                }
                cr.ragdoll.rollAngle += cr.ragdoll.rollVel * dt;
                if (anyGround) {
                    cr.ragdoll.rollVel *= std::max(0.0f, 1.0f - 8.5f * dt);
                    float targetSide = (cr.ragdoll.rollAngle >= 0.0f) ? (PI * 0.5f) : (-PI * 0.5f);
                    cr.ragdoll.rollAngle += (targetSide - cr.ragdoll.rollAngle) * std::min(1.0f, dt * 6.0f);
                }
                for (int mi = 0; mi < RAT_MARKER_COUNT; ++mi) cr.markers[mi] = cr.ragdoll.nodes[mi];
                Vec3 mid = (cr.ragdoll.nodes[1].pos + cr.ragdoll.nodes[2].pos) * 0.5f;
                float minY = std::min(cr.ragdoll.nodes[1].pos.y - cr.ragdoll.nodes[1].radius,
                                      cr.ragdoll.nodes[2].pos.y - cr.ragdoll.nodes[2].radius);
                cr.pos = {mid.x, minY, mid.z};
                Vec3 sp = cr.ragdoll.nodes[1].pos - cr.ragdoll.nodes[2].pos;
                if (sp.x * sp.x + sp.z * sp.z > 1e-4f) {
                    cr.yaw = std::atan2(sp.x, sp.z);
                }

                float ke = 0.0f;
                for (const auto& n : cr.ragdoll.nodes) ke += lengthSq(n.vel);
                if (anyGround && ke < 0.008f && std::abs(cr.ragdoll.rollVel) < 0.08f) {
                    cr.ragdoll.settleTimer += dt;
                    if (cr.ragdoll.settleTimer >= 0.45f) cr.ragdoll.settled = true;
                } else {
                    cr.ragdoll.settleTimer = 0.0f;
                }
            }
            continue;
        }

        if (cr.state == RatState::InsideBurrow) {
            cr.hideTimer -= dt;
            if (cr.hideTimer <= 0.0f) {
                int bIdx = (cr.targetBurrowIdx >= 0) ? cr.targetBurrowIdx : cr.burrowIdx;
                if (bIdx >= 0 && bIdx < static_cast<int>(map.ratBurrows.size())) {
                    const auto& br = map.ratBurrows[bIdx];
                    cr.pos = {br.pos.x - br.normalX * 0.30f, br.floorY, br.pos.z - br.normalZ * 0.30f};
                    cr.yaw = std::atan2(static_cast<float>(br.normalX), static_cast<float>(br.normalZ));
                    cr.wanderDirX = static_cast<float>(br.normalX);
                    cr.wanderDirZ = static_cast<float>(br.normalZ);
                    cr.lastWalkCellX = -999999;
                    cr.burrowIdx = bIdx;
                }
                cr.state = RatState::Emerging;
                cr.stateTimer = 0.0f;
                cr.targetBurrowIdx = -1;
                cr.initMarkersFromPose();
                if (distPlayerSq < RAT_AUDIO_DIST_SQ) {
                    audio.play3D(SoundId::RatChirp, cr.pos, 0.55f, 0.45f + 0.1f * static_cast<float>(ci & 3), 0.5f);
                }
            }
            continue;
        }

        if (cr.state == RatState::Emerging) {
            Vec3 prevPos = cr.pos;
            cr.stateTimer += dt;
            float t = std::clamp(cr.stateTimer / 0.24f, 0.0f, 1.0f);
            int bIdx = cr.burrowIdx;
            if (bIdx >= 0 && bIdx < static_cast<int>(map.ratBurrows.size())) {
                const auto& br = map.ratBurrows[bIdx];
                float dOut = -0.30f + 0.82f * (t * t * (3.0f - 2.0f * t));
                cr.pos = {br.pos.x + br.normalX * dOut, br.floorY, br.pos.z + br.normalZ * dOut};
                cr.yaw = std::atan2(static_cast<float>(br.normalX), static_cast<float>(br.normalZ));
            }
            cr.speed = 1.6f;
            cr.gaitPhase += dt * 16.0f;
            localRatObs.clear();
            updateRatMarkersAndPaws(cr, prevPos, localRatObs);
            if (cr.stateTimer >= 0.24f) {
                cr.state = RatState::Roaming;
                cr.stateTimer = 0.0f;
                cr.speed = 0.65f;
                cr.initMarkersFromPose();
            }
            continue;
        }

        constexpr float MAX_ROAM_TURN_RATE   = 4.2f;  // rad/s (~240 deg/s)
        constexpr float MAX_FLEE_TURN_RATE   = 8.5f;  // rad/s (~487 deg/s)
        constexpr float MAX_BURROW_TURN_RATE = 10.0f; // rad/s
        auto turnRatToward = [](float& yaw, float wantYaw, float stepDt, float gain, float maxRate) -> float {
            float diff = wantYaw - yaw;
            while (diff > PI) diff -= 2.0f * PI;
            while (diff < -PI) diff += 2.0f * PI;
            float maxStep = maxRate * stepDt;
            float delta = std::clamp(diff * std::min(1.0f, stepDt * gain), -maxStep, maxStep);
            yaw += delta;
            while (yaw > PI) yaw -= 2.0f * PI;
            while (yaw < -PI) yaw += 2.0f * PI;
            return diff;
        };

        if (cr.state == RatState::EnteringBurrow) {
            Vec3 prevPos = cr.pos;
            cr.stateTimer += dt;
            float t = std::clamp(cr.stateTimer / 0.24f, 0.0f, 1.0f);
            int bIdx = (cr.targetBurrowIdx >= 0) ? cr.targetBurrowIdx : cr.burrowIdx;
            if (bIdx >= 0 && bIdx < static_cast<int>(map.ratBurrows.size())) {
                const auto& br = map.ratBurrows[bIdx];
                float dOut = 0.46f - 0.88f * t;
                cr.pos = {br.pos.x + br.normalX * dOut, br.floorY, br.pos.z + br.normalZ * dOut};
                float wantYaw = std::atan2(-static_cast<float>(br.normalX), -static_cast<float>(br.normalZ));
                turnRatToward(cr.yaw, wantYaw, dt, 22.0f, MAX_BURROW_TURN_RATE);
            }
            cr.speed = 3.2f;
            cr.gaitPhase += dt * 26.0f;
            localRatObs.clear();
            updateRatMarkersAndPaws(cr, prevPos, localRatObs);
            if (cr.stateTimer >= 0.24f) {
                cr.state = RatState::InsideBurrow;
                cr.stateTimer = 0.0f;
                cr.hideTimer = settings.ratHideDuration;
            }
            continue;
        }

        if (distPlayerSq > RAT_AI_SLEEP_DIST_SQ) {
            continue;
        }

        cr.animTime += dt;
        Vec3 prevPos = cr.pos;

        bool alertedByPlayer = false;
        if (!godInvisible && cr.state != RatState::Fleeing) {
            cr.aiCheckTimer -= dt;
            if (cr.aiCheckTimer <= 0.0f) {
                cr.aiCheckTimer = 0.08f + static_cast<float>(ci & 7) * 0.005f;
                if (std::abs(player.position.y - cr.floorY) < 2.2f) {
                    Vec3 ratEye{cr.pos.x, cr.pos.y + 0.28f, cr.pos.z};
                    Vec3 toP = target - ratEye;
                    float distSq = lengthSq(toP);
                    if (distSq < RAT_SIGHT_DIST_SQ && distSq > 0.0025f) {
                        float dist = std::sqrt(distSq);
                        float wallT = raycastWorld(ratEye, toP / dist, dist);
                        if (wallT >= dist - 0.18f) {
                            alertedByPlayer = true;
                        }
                    }
                }
            }
            if (!alertedByPlayer && playerNoiseTimer > 0.0f && playerNoiseRadius > 0.0f &&
                std::abs(playerNoisePos.y - cr.floorY) < 2.5f) {
                float sx = playerNoisePos.x - cr.pos.x;
                float sz = playerNoisePos.z - cr.pos.z;
                if (sx * sx + sz * sz <= playerNoiseRadius * playerNoiseRadius) {
                    alertedByPlayer = true;
                }
            }
        }

        auto triggerFlee = [&](bool playWheek) {
            cr.state = RatState::Fleeing;
            cr.stateTimer = 0.0f;
            cr.pathTimer = 0.0f;
            cr.hasWaypoint = false;
            int bestB = -1;
            float bestD2 = 22.0f * 22.0f;
            for (size_t bi = 0; bi < map.ratBurrows.size(); ++bi) {
                const auto& br = map.ratBurrows[bi];
                if (std::abs(br.floorY - cr.floorY) > 1.2f) continue;
                float d2 = lengthSq({br.pos.x - cr.pos.x, 0.0f, br.pos.z - cr.pos.z});
                if (d2 < bestD2) {
                    bestD2 = d2;
                    bestB = static_cast<int>(bi);
                }
            }
            cr.targetBurrowIdx = bestB;
            if (playWheek && distPlayerSq < RAT_AUDIO_DIST_SQ) {
                audio.play3D(SoundId::RatWheek, cr.pos, 0.72f, 0.35f + 0.15f * static_cast<float>(ci & 3), 0.5f);
                cr.soundTimer = 1.2f;
            }
        };

        if (alertedByPlayer && cr.state != RatState::Fleeing) {
            triggerFlee(true);
        }

        gatherLocalRatObstacles(cr.pos, cr.floorY, (cr.state == RatState::Fleeing) ? 8.5f : 2.5f, localRatObs);

        if (!godInvisible && std::abs(player.position.y - cr.pos.y) < 1.1f) {
            float pDistSq = dxPlayer * dxPlayer + dzPlayer * dzPlayer;
            if (pDistSq < 0.52f * 0.52f && pDistSq > 1e-6f) {
                float pDist = std::sqrt(pDistSq);
                float push = (0.52f - pDist);
                cr.pos.x += (dxPlayer / pDist) * push;
                cr.pos.z += (dzPlayer / pDist) * push;
                if (cr.state != RatState::Fleeing) triggerFlee(true);
            }
        }
        for (const auto& e : enemies) {
            if (!e.alive || std::abs(e.pos.y - cr.pos.y) > 1.2f) continue;
            float ex = cr.pos.x - e.pos.x;
            float ez = cr.pos.z - e.pos.z;
            float minR = e.radius + 0.24f;
            float eD2 = ex * ex + ez * ez;
            if (eD2 < minR * minR && eD2 > 1e-6f) {
                float eD = std::sqrt(eD2);
                cr.pos.x += (ex / eD) * (minR - eD);
                cr.pos.z += (ez / eD) * (minR - eD);
                if (cr.state != RatState::Fleeing) triggerFlee(true);
            } else if (eD2 < 2.2f * 2.2f && cr.state != RatState::Fleeing) {
                triggerFlee(true);
            }
        }
        for (size_t oj = 0; oj < creatures.size(); ++oj) {
            if (oj == ci) continue;
            const auto& other = creatures[oj];
            if (other.harvested || other.state == RatState::Dead || other.state == RatState::InsideBurrow) continue;
            if (std::abs(other.pos.y - cr.pos.y) > 0.6f) continue;
            float rx = cr.pos.x - other.pos.x;
            float rz = cr.pos.z - other.pos.z;
            float rD2 = rx * rx + rz * rz;
            if (rD2 < 0.32f * 0.32f && rD2 > 1e-6f) {
                float rD = std::sqrt(rD2);
                float sep = (0.32f - rD) * 0.5f;
                cr.pos.x += (rx / rD) * sep;
                cr.pos.z += (rz / rD) * sep;
            }
        }

        float prevY = cr.pos.y;
        float prevYaw = cr.yaw;
        float doorHitSpeed = 0.0f;
        float intendedStep = 0.0f;

        if (cr.state == RatState::Fleeing) {
            Vec3 moveDir{};
            const Vec3* goalBurrowPtr = nullptr;
            Vec3 goalBurrowVec{};
            bool hasBurrowGoal = (cr.targetBurrowIdx >= 0 && cr.targetBurrowIdx < static_cast<int>(map.ratBurrows.size()));
            if (hasBurrowGoal) {
                const auto& br = map.ratBurrows[cr.targetBurrowIdx];
                goalBurrowVec = {br.pos.x + br.normalX * 0.38f, cr.floorY, br.pos.z + br.normalZ * 0.38f};
                goalBurrowPtr = &goalBurrowVec;
                Vec3 toB{goalBurrowVec.x - cr.pos.x, 0.0f, goalBurrowVec.z - cr.pos.z};
                float distBSq = lengthSq(toB);
                if (distBSq < 0.52f * 0.52f) {
                    cr.state = RatState::EnteringBurrow;
                    cr.stateTimer = 0.0f;
                    cr.burrowIdx = cr.targetBurrowIdx;
                    if (distPlayerSq < RAT_AUDIO_DIST_SQ) {
                        audio.play3D(SoundId::RatChirp, cr.pos, 0.50f, 0.7f, 0.5f);
                    }
                    continue;
                }

                cr.pathTimer -= dt;
                if (cr.pathTimer <= 0.0f || !cr.hasWaypoint ||
                    lengthSq({cr.nextWaypoint.x - cr.pos.x, 0.0f, cr.nextWaypoint.z - cr.pos.z}) < 0.25f * 0.25f) {
                    cr.nextWaypoint = findRatSubcellStep(cr.pos, goalBurrowVec, cr.floorY, localRatObs);
                    cr.hasWaypoint = true;
                    cr.pathTimer = 0.20f;
                }
                Vec3 toWp{cr.nextWaypoint.x - cr.pos.x, 0.0f, cr.nextWaypoint.z - cr.pos.z};
                float wpD2 = lengthSq(toWp);
                moveDir = (wpD2 > 1e-5f) ? (toWp / std::sqrt(wpD2)) : (toB / std::max(std::sqrt(distBSq), 0.001f));
            } else {
                Vec3 away{cr.pos.x - player.position.x, 0.0f, cr.pos.z - player.position.z};
                float dSq = lengthSq(away);
                moveDir = (dSq > 0.0001f) ? (away / std::sqrt(dSq)) : Vec3{cr.wanderDirX, 0.0f, cr.wanderDirZ};
            }

            moveDir = steerRatWhiskers(cr, moveDir, 0.85f, localRatObs, goalBurrowPtr);

            float wantYaw = std::atan2(moveDir.x, moveDir.z);
            float yawDiff = wantYaw - cr.yaw;
            while (yawDiff > PI) yawDiff -= 2.0f * PI;
            while (yawDiff < -PI) yawDiff += 2.0f * PI;
            float maxStep = 8.5f * dt;
            cr.yaw += std::clamp(yawDiff * std::min(1.0f, dt * 14.0f), -maxStep, maxStep);
            while (cr.yaw > PI) cr.yaw -= 2.0f * PI;
            while (cr.yaw < -PI) cr.yaw += 2.0f * PI;

            float turnArcScale = std::clamp(std::cos(yawDiff) * 0.65f + 0.35f, 0.28f, 1.0f);
            float fleeSpeed = 3.65f * turnArcScale;
            intendedStep = fleeSpeed * dt;
            float nx = cr.pos.x + moveDir.x * intendedStep;
            float nz = cr.pos.z + moveDir.z * intendedStep;
            if (isRatSpotClear(nx, nz, cr.floorY, 0.16f, localRatObs, goalBurrowPtr)) {
                cr.pos.x = nx;
                cr.pos.z = nz;
            } else if (isRatSpotClear(nx, cr.pos.z, cr.floorY, 0.16f, localRatObs, goalBurrowPtr)) {
                cr.pos.x = nx;
            } else if (isRatSpotClear(cr.pos.x, nz, cr.floorY, 0.16f, localRatObs, goalBurrowPtr)) {
                cr.pos.z = nz;
            }
            resolveLiveRatCollisions(cr, prevY, doorHitSpeed);
            cr.speed = fleeSpeed;
            cr.gaitPhase += dt * 24.0f * turnArcScale;

            cr.soundTimer -= dt;
            if (cr.soundTimer <= 0.0f) {
                cr.soundTimer = 0.9f + static_cast<float>(ci & 3) * 0.25f;
                if (distPlayerSq < RAT_AUDIO_DIST_SQ) {
                    audio.play3D(SoundId::RatWheek, cr.pos, 0.62f, 0.4f + 0.15f * static_cast<float>(ci & 3), 0.5f);
                }
            }
        } else {
            if (cr.wanderPauseTimer > 0.0f) {
                cr.wanderPauseTimer -= dt;
                cr.speed = 0.0f;
            } else {
                cr.wanderTimer -= dt;
                if (cr.wanderTimer <= 0.0f) {
                    Rng wRng(static_cast<uint64_t>(ci * 7919ULL + static_cast<int>(cr.animTime * 100.0f)));
                    if (wRng.chance(0.26f)) {
                        cr.wanderPauseTimer = 0.50f + wRng.nextFloat() * 0.70f;
                    }
                    float ang = wRng.nextFloat() * 6.28318f;
                    cr.wanderDirX = std::sin(ang);
                    cr.wanderDirZ = std::cos(ang);
                    cr.wanderTimer = 1.6f + wRng.nextFloat() * 2.4f;
                }

                Vec3 steered = steerRatWhiskers(cr, {cr.wanderDirX, 0.0f, cr.wanderDirZ}, 0.75f, localRatObs, nullptr);
                cr.wanderDirX = steered.x;
                cr.wanderDirZ = steered.z;

                float wantYaw = std::atan2(cr.wanderDirX, cr.wanderDirZ);
                float diff = wantYaw - cr.yaw;
                while (diff > PI) diff -= 2.0f * PI;
                while (diff < -PI) diff += 2.0f * PI;
                float maxStep = 4.2f * dt;
                cr.yaw += std::clamp(diff * std::min(1.0f, dt * 6.5f), -maxStep, maxStep);
                while (cr.yaw > PI) cr.yaw -= 2.0f * PI;
                while (cr.yaw < -PI) cr.yaw += 2.0f * PI;

                float turnArcScale = std::clamp(std::cos(diff) * 0.65f + 0.35f, 0.28f, 1.0f);
                float roamSpeed = 0.65f * turnArcScale;
                intendedStep = roamSpeed * dt;
                float nx = cr.pos.x + cr.wanderDirX * intendedStep;
                float nz = cr.pos.z + cr.wanderDirZ * intendedStep;
                if (isRatSpotClear(nx, nz, cr.floorY, 0.16f, localRatObs)) {
                    cr.pos.x = nx;
                    cr.pos.z = nz;
                } else if (isRatSpotClear(nx, cr.pos.z, cr.floorY, 0.16f, localRatObs)) {
                    cr.pos.x = nx;
                } else if (isRatSpotClear(cr.pos.x, nz, cr.floorY, 0.16f, localRatObs)) {
                    cr.pos.z = nz;
                } else {
                    cr.wanderDirX = -cr.wanderDirX;
                    cr.wanderDirZ = -cr.wanderDirZ;
                    cr.wanderTimer = 1.1f;
                }
                cr.speed = roamSpeed;
                cr.gaitPhase += dt * 9.5f * turnArcScale;
            }
            resolveLiveRatCollisions(cr, prevY, doorHitSpeed);

            cr.soundTimer -= dt;
            if (cr.soundTimer <= 0.0f) {
                Rng sRng(static_cast<uint64_t>(ci * 3571ULL + static_cast<int>(cr.animTime * 60.0f)));
                cr.soundTimer = 1.8f + sRng.nextFloat() * 2.8f;
                if (distPlayerSq < RAT_AUDIO_DIST_SQ) {
                    SoundId sid = sRng.chance(0.60f) ? SoundId::RatChirp : SoundId::RatPurr;
                    audio.play3D(sid, cr.pos, 0.45f, sRng.nextFloat(), 0.5f);
                }
            }
        }

        if (intendedStep > 1e-4f) {
            float actualMove = std::hypot(cr.pos.x - prevPos.x, cr.pos.z - prevPos.z);
            if (actualMove < intendedStep * 0.28f) {
                cr.stuckTimer += dt;
                if (cr.stuckTimer >= 0.14f) {
                    cr.stuckTimer = 0.0f;
                    cr.avoidSideSign = -cr.avoidSideSign;
                    cr.hasWaypoint = false;
                    float bestClear = -1.0f;
                    float bestEscapeAng = cr.yaw + PI;
                    for (int k = 0; k < 12; ++k) {
                        float a = cr.yaw + static_cast<float>(k) * (2.0f * PI / 12.0f);
                        float dx = std::sin(a), dz = std::cos(a);
                        float reach = 0.0f;
                        for (float d = 0.25f; d <= 1.0f; d += 0.25f) {
                            if (!isRatSpotClear(cr.pos.x + dx * d, cr.pos.z + dz * d, cr.floorY, 0.16f, localRatObs)) break;
                            reach = d;
                        }
                        if (reach > bestClear) {
                            bestClear = reach;
                            bestEscapeAng = a;
                        }
                    }
                    cr.wanderDirX = std::sin(bestEscapeAng);
                    cr.wanderDirZ = std::cos(bestEscapeAng);
                    cr.wanderTimer = 1.2f;
                    if (cr.state == RatState::Fleeing && bestClear < 0.25f) {
                        cr.targetBurrowIdx = -1;
                    }
                }
            } else {
                cr.stuckTimer = 0.0f;
            }
        }

        if (doorHitSpeed > 0.35f) {
            if (cr.state != RatState::Fleeing) triggerFlee(true);
            if (doorHitSpeed > 3.5f) {
                initRatRagdoll(cr, {cr.pos.x - player.position.x, 0.2f, cr.pos.z - player.position.z}, 2.8f);
                if (distPlayerSq < RAT_AUDIO_DIST_SQ) {
                    audio.play3D(SoundId::RatSqueal, cr.pos, 0.85f, 0.5f, 0.5f);
                }
                continue;
            }
        }

        float dYaw = cr.yaw - prevYaw;
        while (dYaw > PI) dYaw -= 2.0f * PI;
        while (dYaw < -PI) dYaw += 2.0f * PI;
        cr.turnRate = std::clamp(dYaw / std::max(dt, 1e-4f), -8.5f, 8.5f);

        updateRatMarkersAndPaws(cr, prevPos, localRatObs);
    }

    updatePlayerAnimation(dt, prevPlayerPos, playerLandedHard);

    if (health <= 0.0f) {
        health = 0.0f;
        gameOver = true;
    }
}

bool GameWorld::canSeeAcrossBiomeSlab() const {
    if (player.position.y >= -2.2f && player.position.y <= 0.65f) {
        return true; // Inside vertical shaft between biomes
    }
    for (const auto& d : doors) {
        if (d.isHatch && d.angle > 0.04f) {
            float dx = d.hingePos.x - player.position.x;
            float dz = d.hingePos.z - player.position.z;
            if (dx * dx + dz * dz < 32.0f * 32.0f) {
                return true;
            }
        }
    }
    return false;
}

bool GameWorld::hasVoxelSight(const Vec3& from, const Vec3& to) const {
    Vec3 delta = to - from;
    float distSq = lengthSq(delta);
    if (distSq < 4.5f * 4.5f) return true; // Keep everything immediately next to player
    float dist = std::sqrt(distSq);
    Vec3 dir = delta / dist;

    int x = static_cast<int>(std::floor(from.x));
    int y = static_cast<int>(std::floor(from.y));
    int z = static_cast<int>(std::floor(from.z));

    int stepX = (dir.x > 0.0f) ? 1 : (dir.x < 0.0f ? -1 : 0);
    int stepY = (dir.y > 0.0f) ? 1 : (dir.y < 0.0f ? -1 : 0);
    int stepZ = (dir.z > 0.0f) ? 1 : (dir.z < 0.0f ? -1 : 0);

    float tDeltaX = (stepX != 0) ? std::abs(1.0f / dir.x) : 1e30f;
    float tDeltaY = (stepY != 0) ? std::abs(1.0f / dir.y) : 1e30f;
    float tDeltaZ = (stepZ != 0) ? std::abs(1.0f / dir.z) : 1e30f;

    float tMaxX = (stepX > 0) ? (std::floor(from.x) + 1.0f - from.x) * tDeltaX
                              : (from.x - std::floor(from.x)) * tDeltaX;
    float tMaxY = (stepY > 0) ? (std::floor(from.y) + 1.0f - from.y) * tDeltaY
                              : (from.y - std::floor(from.y)) * tDeltaY;
    float tMaxZ = (stepZ > 0) ? (std::floor(from.z) + 1.0f - from.z) * tDeltaZ
                              : (from.z - std::floor(from.z)) * tDeltaZ;
    if (stepX == 0) tMaxX = 1e30f;
    if (stepY == 0) tMaxY = 1e30f;
    if (stepZ == 0) tMaxZ = 1e30f;

    float stopDist = std::max(0.0f, dist - 0.85f);
    float t = 0.0f;
    for (int i = 0; i < 128 && t < stopDist; ++i) {
        if (map.world.getCell(x, y, z).isOpaque()) {
            return false;
        }
        if (tMaxX < tMaxY && tMaxX < tMaxZ) {
            t = tMaxX;
            tMaxX += tDeltaX;
            x += stepX;
        } else if (tMaxY < tMaxZ) {
            t = tMaxY;
            tMaxY += tDeltaY;
            y += stepY;
        } else {
            t = tMaxZ;
            tMaxZ += tDeltaZ;
            z += stepZ;
        }
    }
    return true;
}

bool GameWorld::isEntityVisibleToPlayer(const Vec3& center, float halfWidth, float halfHeight) const {
    Vec3 eye = player.eyePosition();
    if (hasVoxelSight(eye, center)) return true;
    Vec3 r = player.rightDir() * halfWidth;
    Vec3 u{0.0f, halfHeight, 0.0f};
    if (hasVoxelSight(eye, center + r + u)) return true;
    if (hasVoxelSight(eye, center - r + u)) return true;
    return false;
}

void GameWorld::gatherBillboards(std::vector<BillboardInstance>& out, float timeSec,
                                 const Frustum* frustum, bool occludeWalls) const {
    out.clear();
    Vec3 eye = player.eyePosition();
    for (const auto& pt : particles) {
        if (frustum && !frustum->intersectsSphere(pt.pos, pt.size + 0.12f)) continue;
        if (occludeWalls && !hasVoxelSight(eye, pt.pos)) continue;
        out.push_back({pt.pos, pt.size, pt.size, pt.sprite, pt.color});
    }
    (void)timeSec;
}

void GameWorld::gatherRobots(std::vector<RobotRenderState>& out,
                             const Frustum* frustum,
                             bool occludeWalls) const {
    out.clear();
    bool crossSlab = !occludeWalls || canSeeAcrossBiomeSlab();
    bool camUpper = (player.eyePosition().y > 0.25f);
    for (const auto& e : enemies) {
        if (!e.alive) continue;
        if (!crossSlab && ((e.pos.y > 0.25f) != camUpper)) continue;
        if (frustum) {
            AABB eb{
                {e.pos.x - 0.85f, e.pos.y - 0.15f, e.pos.z - 0.85f},
                {e.pos.x + 0.85f, e.pos.y + 2.65f, e.pos.z + 0.85f}
            };
            if (!frustum->intersectsAABB(eb)) continue;
        }
        if (occludeWalls && !isEntityVisibleToPlayer({e.pos.x, e.pos.y + 1.35f, e.pos.z}, 0.65f, 0.90f)) {
            continue;
        }
        RobotRenderState rs;
        rs.pos = e.pos;
        rs.yaw = e.yaw;
        rs.footWorldPos[0] = e.feet[0].initialized ? e.feet[0].worldPos : e.pos;
        rs.footWorldPos[1] = e.feet[1].initialized ? e.feet[1].worldPos : e.pos;
        rs.pelvisOffsetY = e.pelvisOffsetY;
        rs.armAngle[0] = e.armAngle[0];
        rs.armAngle[1] = e.armAngle[1];
        rs.handIkActive[0] = e.handIkActive[0];
        rs.handIkActive[1] = e.handIkActive[1];
        rs.handWorldPos[0] = e.handWorldPos[0];
        rs.handWorldPos[1] = e.handWorldPos[1];
        rs.torsoLeanX = e.torsoLeanX;
        rs.alerted = e.alerted;
        rs.hurt = e.hurtFlash > 0.0f;
        out.push_back(rs);
    }
}

void GameWorld::syncInventoryCounts() {
    int nFlash = backpack.countType(ItemType::Flashlight);
    int nBatt  = backpack.countType(ItemType::Battery);
    int nFood  = backpack.countType(ItemType::Food);
    int nWater = backpack.countType(ItemType::Water);
    int nPick  = backpack.countType(ItemType::Lockpick);

    auto countExtra = [&](ItemType t) {
        switch (t) {
            case ItemType::Flashlight: nFlash++; break;
            case ItemType::Battery:    nBatt++; break;
            case ItemType::Food:       nFood++; break;
            case ItemType::Water:      nWater++; break;
            case ItemType::Lockpick:   nPick++; break;
            default: break;
        }
    };
    if (hasHeldItem) countExtra(heldItemType);
    if (draggingItem) countExtra(dragItemType);

    inventory.hasFlashlight = (nFlash > 0);
    inventory.batteries = nBatt;
    inventory.food = nFood;
    inventory.water = nWater;
    inventory.lockpicks = nPick;
    if (!inventory.hasFlashlight) flashlightOn = false;
}

Mat4 GameWorld::backpackWorldMatrix() const {
    constexpr float W = Backpack3D::DIM_X * Backpack3D::CELL_SIZE;
    constexpr float H = Backpack3D::DIM_Y * Backpack3D::CELL_SIZE;
    constexpr float D = Backpack3D::DIM_Z * Backpack3D::CELL_SIZE;

    if (backpackMode == BackpackMode::OnBack) {
        std::array<Mat4, PLAYER_BONE_COUNT> pBones;
        computePlayerBones(pBones, false);
        return pBones[1] * Mat4::translate({-W * 0.5f, 1.02f, -0.118f - D});
    }

    Mat4 M = Mat4::identity();
    Vec3 bX, bY, bZ, origin;

    if (backpackMode == BackpackMode::OnGround) {
        float c = std::cos(backpackGroundYaw);
        float s = std::sin(backpackGroundYaw);
        bX = {c, 0.0f, s};
        bY = {0.0f, 1.0f, 0.0f};
        bZ = cross(bX, bY);
        origin = backpackGroundPos - bX * (W * 0.5f) - bZ * (D * 0.5f);
    } else {
        // Held in front of player's hands and tilted ~46 degrees so player looks into cavity (and can RMB-spin 360 to rear slot!)
        Vec3 eye = player.eyePosition();
        Vec3 fwd = player.forwardDir();
        Vec3 right = player.rightDir();
        Vec3 up = normalize(cross(right, fwd));

        float tilt = radians(46.0f);
        float ct = std::cos(tilt), st = std::sin(tilt);
        bX = right;
        bY = normalize(up * ct - fwd * st);
        bZ = cross(bX, bY); // Exact right-handed orthonormal frame

        Vec3 center = eye + fwd * 0.68f - up * 0.10f;
        origin = center - bX * (W * 0.5f) - bY * (H * 0.5f) - bZ * (D * 0.5f);
    }

    M.m[0] = bX.x; M.m[1] = bX.y; M.m[2]  = bX.z; M.m[3]  = 0.0f;
    M.m[4] = bY.x; M.m[5] = bY.y; M.m[6]  = bY.z; M.m[7]  = 0.0f;
    M.m[8] = bZ.x; M.m[9] = bZ.y; M.m[10] = bZ.z; M.m[11] = 0.0f;
    M.m[12] = origin.x; M.m[13] = origin.y; M.m[14] = origin.z; M.m[15] = 1.0f;

    if (backpackMode == BackpackMode::InHands &&
        (std::abs(backpackViewYaw) > 1e-4f || std::abs(backpackViewPitch) > 1e-4f)) {
        Vec3 lc{W * 0.5f, H * 0.5f, D * 0.5f};
        M = M * Mat4::translate(lc)
              * Mat4::rotateY(backpackViewYaw)
              * Mat4::rotateX(backpackViewPitch)
              * Mat4::translate({-lc.x, -lc.y, -lc.z});
    }
    return M;
}

Mat4 GameWorld::heldItemWorldMatrix() const {
    Vec3 eye = player.eyePosition();
    Vec3 fwd = player.forwardDir();
    Vec3 right = player.rightDir();
    Vec3 up = normalize(cross(right, fwd));

    // Exact right-handed camera-aligned basis: +X = right, +Y = up, +Z = -fwd (toward player)
    Mat4 camRot = Mat4::identity();
    camRot.m[0] = right.x; camRot.m[1] = right.y; camRot.m[2]  = right.z;
    camRot.m[4] = up.x;    camRot.m[5] = up.y;    camRot.m[6]  = up.z;
    camRot.m[8] = -fwd.x;  camRot.m[9] = -fwd.y;  camRot.m[10] = -fwd.z;

    // Organic fixed first-person pose per ItemType (NEVER affected by placement orientation!)
    Vec3 localOff{0.20f, -0.15f, -0.37f}; // (-Z = forward away from camera)
    Mat4 poseRot = Mat4::identity();
    float swingS = (meleeSwingTimer > 0.0f) ? std::sin((meleeSwingTimer / 0.28f) * PI) : 0.0f;

    switch (heldItemType) {
        case ItemType::Flashlight:
            // Lens (+Z in model) points cleanly forward (-Z in camera)
            localOff = {0.21f, -0.15f, -0.38f};
            poseRot = Mat4::rotateY(PI - 0.10f) * Mat4::rotateX(0.06f);
            break;
        case ItemType::Battery:
            localOff = {0.19f, -0.14f, -0.35f};
            poseRot = Mat4::rotateY(-0.35f) * Mat4::rotateZ(0.14f) * Mat4::rotateX(-0.15f);
            break;
        case ItemType::Food: {
            // Ration bar angled sideways so player clearly sees the wrapper peeling back & bites shortening the bar!
            float lift = clampf(consumeTilt, 0.0f, 1.0f);
            float openL = clampf(consumeOpenProgress, 0.0f, 1.0f);
            float biteDip = std::sin(consumeBiteImpulse * PI);
            float chewBob = (lift > 0.6f) ? std::sin(consumeBiteTimer * 18.0f) * 0.006f : 0.0f;
            float bring = std::max(openL * 0.35f, lift);
            localOff = {
                0.18f * (1.0f - bring) + 0.065f * bring,
                -0.14f * (1.0f - bring) + (-0.070f + biteDip * 0.018f + chewBob) * bring,
                -0.35f * (1.0f - bring) + (-0.25f + biteDip * 0.032f) * bring
            };
            // Sideways profile (~55 deg yaw + slight roll) makes length reduction & wrapper flaps clearly visible!
            float rx = -0.18f * (1.0f - bring) + (0.22f + biteDip * 0.18f) * bring;
            float ry = -0.96f * (1.0f - bring) + (-0.78f) * bring;
            float rz = 0.24f * (1.0f - bring) + (0.18f) * bring;
            poseRot = Mat4::rotateY(ry) * Mat4::rotateX(rx) * Mat4::rotateZ(rz);
            break;
        }
        case ItemType::Water: {
            // Bottle sits upright in right hand; lifts when unscrewing, then tilts toward mouth to pour!
            float openL = clampf(consumeOpenProgress, 0.0f, 1.0f);
            float tiltT = clampf(consumeTilt / 1.35f, 0.0f, 1.0f);
            float glugBob = consumePouring ? std::sin(consumeSoundTimer * 15.0f) * 0.008f : 0.0f;
            float lift = std::max(openL * 0.40f, tiltT);
            localOff = {
                0.20f * (1.0f - lift) + 0.035f * lift,
                -0.15f * (1.0f - lift) + (-0.065f + tiltT * 0.025f + glugBob) * lift,
                -0.37f * (1.0f - lift) + (-0.26f + tiltT * 0.03f) * lift
            };
            // Positive rotateX tilts bottle top (+Y) toward camera/mouth (+Z)!
            float rx = -0.06f * (1.0f - tiltT) + consumeTilt;
            float ry = -0.22f * (1.0f - lift) - 0.06f * lift;
            float rz = 0.08f * (1.0f - lift) + 0.05f * tiltT;
            poseRot = Mat4::rotateY(ry) * Mat4::rotateX(rx) * Mat4::rotateZ(rz);
            break;
        }
        case ItemType::Lockpick:
            localOff = {0.17f, -0.13f, -0.35f};
            poseRot = Mat4::rotateY(PI - 0.22f) * Mat4::rotateX(-0.12f) * Mat4::rotateZ(-0.18f);
            break;
        case ItemType::Broom:
        case ItemType::Mop:
        case ItemType::Stick:
        case ItemType::Spear:
            localOff = {
                0.24f - swingS * 0.14f,
                -0.28f - swingS * 0.08f,
                -(0.56f + swingS * 0.28f)
            };
            poseRot = Mat4::rotateX(-0.24f - swingS * 0.95f) * Mat4::rotateZ(0.10f + swingS * 0.35f);
            break;
        case ItemType::Tape:
            localOff = {0.19f, -0.14f, -0.36f};
            poseRot = Mat4::rotateX(0.45f) * Mat4::rotateY(-0.25f) * Mat4::rotateZ(0.15f);
            break;
        case ItemType::Knife:
            localOff = {
                0.21f - swingS * 0.12f,
                -0.14f + swingS * 0.04f,
                -(0.38f + swingS * 0.24f)
            };
            poseRot = Mat4::rotateY(-0.35f) * Mat4::rotateX(-0.30f - swingS * 1.05f) * Mat4::rotateZ(0.12f + swingS * 0.42f);
            break;
        case ItemType::Moss:
            localOff = {0.19f, -0.14f, -0.36f};
            poseRot = Mat4::rotateX(0.32f) * Mat4::rotateY(-0.28f) * Mat4::rotateZ(0.10f);
            break;
        case ItemType::RatCarcass:
            localOff = {0.22f, -0.18f, -0.44f};
            poseRot = Mat4::rotateY(-0.35f) * Mat4::rotateZ(0.25f);
            break;
        case ItemType::RatMeat:
            localOff = {0.19f, -0.14f, -0.36f};
            poseRot = Mat4::rotateX(0.25f) * Mat4::rotateY(-0.30f);
            break;
    }

    Vec3 worldPos = eye + right * localOff.x + up * localOff.y - fwd * localOff.z;
    return Mat4::translate(worldPos) * camRot * poseRot;
}

void GameWorld::resetHeldConsumableState(bool initializeFromDurability) {
    consumeCapSpin = 0.0f;
    consumeTilt = 0.0f;
    consumeBiteTimer = 0.0f;
    consumeBiteImpulse = 0.0f;
    consumeDropletTimer = 0.0f;
    consumeSoundTimer = 0.0f;
    consumePouring = false;
    consumePlayedOpenSfx = false;
    if (initializeFromDurability && hasHeldItem &&
        (heldItemType == ItemType::Water || heldItemType == ItemType::Food)) {
        if (heldItemDurability <= 0) heldItemDurability = 100;
        consumeRemaining = clampf(static_cast<float>(heldItemDurability) / 100.0f, 0.02f, 1.0f);
        consumeOpenProgress = (heldItemType == ItemType::Food && consumeRemaining < 0.99f) ? 0.75f : 0.0f;
    } else {
        consumeRemaining = 1.0f;
        consumeOpenProgress = 0.0f;
    }
}

ConsumableVisualState GameWorld::gatherHeldConsumableState() const {
    ConsumableVisualState st;
    if (hasHeldItem && (heldItemType == ItemType::Water || heldItemType == ItemType::Food)) {
        st.fill = consumeRemaining;
        st.openProgress = consumeOpenProgress;
        st.capSpin = consumeCapSpin;
        st.tiltRad = consumeTilt;
        st.biteImpulse = consumeBiteImpulse;
        st.pouring = consumePouring;
    }
    return st;
}

void GameWorld::updateHeldConsumption(float dt, AudioEngine& audio) {
    // Always flush gradual pending hunger recovery smoothly even after swallowing the final bite
    if (consumePendingRestore > 0.0f) {
        float rate = std::max(8.0f, settings.foodRestore * 0.38f);
        float delta = std::min(consumePendingRestore, rate * dt);
        hunger = std::min(settings.maxHunger, hunger + delta);
        consumePendingRestore -= delta;
    }

    if (!hasHeldItem || (heldItemType != ItemType::Water && heldItemType != ItemType::Food)) {
        consumePouring = false;
        return;
    }

    bool canConsume = !heldPlaceMode && backpackMode != BackpackMode::InHands &&
                      !draggingItem && !lockpick.active && grabbedDoorIdx < 0 &&
                      hoveredDoorIdx < 0 && hoveredItemIdx < 0;
    bool active = canConsume && consumeLmbHeld;

    if (heldItemType == ItemType::Water) {
        if (active) {
            if (consumeOpenProgress < 1.0f) {
                if (!consumePlayedOpenSfx) {
                    audio.play(SoundId::BottleCapTwist, 0.85f);
                    consumePlayedOpenSfx = true;
                }
                consumeOpenProgress = std::min(1.0f, consumeOpenProgress + dt * 1.85f);
                consumeCapSpin += dt * 24.0f;
            }
            if (consumeOpenProgress >= 0.90f) {
                // Fuller bottle pours at moderate tilt (~68 deg); emptier bottle tilts steeper (~115 deg)!
                float targetTilt = 1.18f + (1.0f - consumeRemaining) * 0.82f;
                consumeTilt += (targetTilt - consumeTilt) * std::min(1.0f, dt * 6.5f);
                float pourThresh = 0.72f + (1.0f - consumeRemaining) * 0.36f;
                consumePouring = (consumeTilt >= pourThresh && consumeRemaining > 0.001f);

                if (consumePouring) {
                    float drain = std::min(consumeRemaining, dt * 0.30f);
                    consumeRemaining -= drain;
                    heldItemDurability = std::max(1, static_cast<int>(std::round(consumeRemaining * 100.0f)));
                    thirst = std::min(settings.maxThirst, thirst + settings.waterRestore * drain);
                    energy = std::min(settings.maxEnergy, energy + 6.0f * drain);

                    // Emit blue square water droplets streaming downward from the bottle mouth!
                    consumeDropletTimer -= dt;
                    if (consumeDropletTimer <= 0.0f) {
                        consumeDropletTimer = 0.022f;
                        Mat4 hm = heldItemWorldMatrix();
                        Vec3 mouthPos = hm.transformPoint({0.0f, 0.072f, 0.010f});
                        Vec3 fwdHoriz = normalize({player.forwardDir().x, 0.0f, player.forwardDir().z});
                        Rng pRng(baseSeed ^ static_cast<uint64_t>(particles.size() * 7919 + static_cast<int>(consumeRemaining * 10000.0f)));
                        for (int k = 0; k < 2; ++k) {
                            Vec3 vel{
                                -fwdHoriz.x * (0.08f + pRng.nextFloat() * 0.08f) + (pRng.nextFloat() - 0.5f) * 0.10f,
                                -(0.55f + pRng.nextFloat() * 0.35f),
                                -fwdHoriz.z * (0.08f + pRng.nextFloat() * 0.08f) + (pRng.nextFloat() - 0.5f) * 0.10f
                            };
                            particles.push_back({
                                mouthPos,
                                vel,
                                0.24f + pRng.nextFloat() * 0.12f,
                                {0.20f, 0.66f, 1.0f},
                                0.022f,
                                9.8f,
                                SpriteType::WaterDrop
                            });
                        }
                    }

                    // Rhythmic bubbling water sip sound
                    consumeSoundTimer -= dt;
                    if (consumeSoundTimer <= 0.0f) {
                        consumeSoundTimer = 0.40f;
                        audio.play(SoundId::WaterSip, 0.85f);
                    }

                    if (consumeRemaining <= 0.001f) {
                        hasHeldItem = false;
                        heldPlaceMode = false;
                        heldItemDurability = 0;
                        consumeLmbHeld = false;
                        resetHeldConsumableState(false);
                        hudNoticeText = "BOTTLE EMPTY";
                        hudNoticeTimer = 1.6f;
                        syncInventoryCounts();
                    }
                }
            }
        } else {
            consumePouring = false;
            consumeTilt = std::max(0.0f, consumeTilt - dt * 5.2f);
            if (consumeTilt < 0.18f && consumeOpenProgress > 0.0f) {
                consumeOpenProgress = std::max(0.0f, consumeOpenProgress - dt * 2.2f);
                consumeCapSpin -= dt * 24.0f;
                if (consumeOpenProgress <= 0.0f && consumePlayedOpenSfx) {
                    audio.play(SoundId::BottleCapTwist, 0.55f);
                    consumePlayedOpenSfx = false;
                }
            }
        }
    } else if (heldItemType == ItemType::Food) {
        consumeBiteImpulse = std::max(0.0f, consumeBiteImpulse - dt * 3.4f);
        if (active) {
            if (consumeOpenProgress < 1.0f) {
                if (!consumePlayedOpenSfx) {
                    audio.play(SoundId::WrapperOpen, 0.85f);
                    consumePlayedOpenSfx = true;
                }
                consumeOpenProgress = std::min(1.0f, consumeOpenProgress + dt * 2.1f);
                consumeTilt = std::min(1.0f, consumeTilt + dt * 2.8f);
            } else {
                consumeTilt = std::min(1.0f, consumeTilt + dt * 4.5f);
                consumeBiteTimer -= dt;
                if (consumeBiteTimer <= 0.0f && consumeRemaining > 0.001f) {
                    float biteAmt = std::min(consumeRemaining, 0.20f);
                    consumeRemaining -= biteAmt;
                    heldItemDurability = std::max(1, static_cast<int>(std::round(consumeRemaining * 100.0f)));
                    consumePendingRestore += settings.foodRestore * biteAmt;
                    consumeBiteImpulse = 1.0f;
                    consumeBiteTimer = 0.62f;
                    audio.play(SoundId::FoodBite, 0.90f);

                    // Burst fine ration bar crumbs from the bitten front tip!
                    Mat4 hm = heldItemWorldMatrix();
                    float barL = itemBaseGridSize(ItemType::Food).z * Backpack3D::CELL_SIZE * 0.88f;
                    float tipZ = -barL * 0.48f + barL * (0.18f + 0.80f * consumeRemaining);
                    Vec3 bitePos = hm.transformPoint({0.0f, 0.0f, tipZ});
                    Rng pRng(baseSeed ^ static_cast<uint64_t>(particles.size() * 6151 + static_cast<int>(consumeRemaining * 10000.0f)));
                    for (int k = 0; k < 6; ++k) {
                        Vec3 vel{(pRng.nextFloat() - 0.5f) * 0.55f,
                                 0.15f + pRng.nextFloat() * 0.35f,
                                 (pRng.nextFloat() - 0.5f) * 0.55f};
                        particles.push_back({
                            bitePos,
                            vel,
                            0.32f + pRng.nextFloat() * 0.20f,
                            {0.88f, 0.65f, 0.34f},
                            0.020f,
                            7.5f
                        });
                    }

                    if (consumeRemaining <= 0.001f) {
                        hasHeldItem = false;
                        heldPlaceMode = false;
                        heldItemDurability = 0;
                        consumeLmbHeld = false;
                        resetHeldConsumableState(false);
                        hudNoticeText = "RATION FINISHED";
                        hudNoticeTimer = 1.6f;
                        syncInventoryCounts();
                    }
                }
            }
        } else {
            consumeTilt = std::max(0.0f, consumeTilt - dt * 4.5f);
            consumeBiteTimer = std::min(consumeBiteTimer, 0.14f);
            if (consumeRemaining >= 0.999f && consumeOpenProgress > 0.0f) {
                consumeOpenProgress = std::max(0.0f, consumeOpenProgress - dt * 2.0f);
                if (consumeOpenProgress <= 0.0f) consumePlayedOpenSfx = false;
            }
        }
    }
}

void GameWorld::rotateBackpackView(float dx, float dy) {
    backpackViewYaw += dx * 0.0085f;
    // Wrap yaw cleanly to [-PI, PI]
    while (backpackViewYaw > PI) backpackViewYaw -= 2.0f * PI;
    while (backpackViewYaw < -PI) backpackViewYaw += 2.0f * PI;
    backpackViewPitch = clampf(backpackViewPitch + dy * 0.0075f, -1.25f, 1.25f);
}

void GameWorld::toggleBackpackInHands() {
    if (lockpick.active) lockpick.close();
    endInteract();

    if (backpackMode == BackpackMode::OnGround) {
        if (length(backpackGroundPos - player.position) <= 3.4f) {
            backpackMode = BackpackMode::InHands;
            backpackViewYaw = 0.0f;
            backpackViewPitch = 0.0f;
            inventoryOpen = true;
            draggingItem = false;
        } else {
            hudNoticeText = "TOO FAR FROM BACKPACK";
            hudNoticeTimer = 1.6f;
        }
        return;
    }

    if (backpackMode == BackpackMode::OnBack) {
        backpackMode = BackpackMode::InHands;
        heldPlaceMode = false;
        backpackViewYaw = 0.0f;
        backpackViewPitch = 0.0f;
        inventoryOpen = true;
    } else {
        // Returning backpack to back: if currently dragging an item, put it back in backpack or hand
        if (draggingItem) {
            if (backpack.tryAutoAdd(dragItemType, dragItemDurability) < 0 && !hasHeldItem) {
                hasHeldItem = true;
                heldItemType = dragItemType;
                heldItemOrient = dragItemOrient;
                heldItemDurability = dragItemDurability;
            }
            draggingItem = false;
            dragItemDurability = 0;
            syncInventoryCounts();
        }
        backpackMode = BackpackMode::OnBack;
        backpackViewYaw = 0.0f;
        backpackViewPitch = 0.0f;
        inventoryOpen = false;
        hoveredBackpackItemId = -1;
        placementPreview = GhostPreviewState{};
    }
}

bool GameWorld::togglePlaceBackpackOnGround(AudioEngine& audio) {
    if (lockpick.active) return false;
    endInteract();

    if (backpackMode == BackpackMode::OnGround) {
        if (length(backpackGroundPos - player.position) <= 3.4f) {
            backpackMode = BackpackMode::OnBack;
            backpackViewYaw = 0.0f;
            backpackViewPitch = 0.0f;
            inventoryOpen = false;
            draggingItem = false;
            hoveredBackpackItemId = -1;
            audio.play(SoundId::Pickup, 0.85f);
            hudNoticeText = "BACKPACK EQUIPPED";
            hudNoticeTimer = 1.4f;
            return true;
        }
        hudNoticeText = "WALK CLOSER TO BACKPACK";
        hudNoticeTimer = 1.6f;
        return false;
    }

    // Place backpack on the floor / table in front of the player (snapped to 3D grid)
    Vec3 eye = player.eyePosition();
    Vec3 dir = player.forwardDir();
    Vec3 hitN{0.0f, 1.0f, 0.0f};
    float hitT = raycastWorld(eye, dir, 2.6f, &hitN);
    Vec3 placePos;
    if (hitT < 2.55f && hitN.y > 0.5f) {
        placePos = eye + dir * hitT;
    } else {
        // Fallback: directly on the floor 0.85m in front of player
        Vec3 fwdXZ = normalize({std::sin(player.yaw), 0.0f, -std::cos(player.yaw)});
        Vec3 probe = {player.position.x + fwdXZ.x * 0.85f, player.position.y + 0.6f, player.position.z + fwdXZ.z * 0.85f};
        float downT = raycastWorld(probe, {0.0f, -1.0f, 0.0f}, 2.0f);
        placePos = {probe.x, probe.y - std::min(downT, 0.6f), probe.z};
    }

    constexpr float G = Backpack3D::CELL_SIZE;
    placePos.x = std::round(placePos.x / G) * G;
    placePos.z = std::round(placePos.z / G) * G;

    if (draggingItem) {
        backpack.tryAutoAdd(dragItemType, dragItemDurability);
        draggingItem = false;
        dragItemDurability = 0;
        syncInventoryCounts();
    }

    backpackGroundPos = placePos;
    backpackGroundYaw = player.yaw;
    backpackViewYaw = 0.0f;
    backpackViewPitch = 0.0f;
    backpackMode = BackpackMode::OnGround;
    inventoryOpen = false;
    audio.play3D(SoundId::DoorImpact, placePos, 0.32f, 0.0f, 0.35f);
    hudNoticeText = "BACKPACK PLACED  [B PICK UP]";
    hudNoticeTimer = 1.8f;
    return true;
}

bool GameWorld::computeWorldGridSnap(const Vec3& rayOrig, const Vec3& rayDir,
                                     ItemType type, const ItemOrientation& orient,
                                     Vec3& outSnappedPos) const {
    constexpr float MAX_PLACE_DIST = 3.2f;
    Vec3 hitN{0.0f, 1.0f, 0.0f};
    float bestT = raycastWorld(rayOrig, rayDir, MAX_PLACE_DIST, &hitN);
    bool hitAny = (bestT < MAX_PLACE_DIST - 0.01f);

    // Also allow stacking on top of existing world items on the 3D grid!
    for (const auto& wi : worldItems) {
        if (wi.pickedUp) continue;
        float itT = 0.0f;
        Vec3 itN{};
        if (rayIntersectAABB(rayOrig, rayDir, wi.worldBounds(), bestT, itT, &itN)) {
            if (itT < bestT) {
                bestT = itT;
                hitN = itN;
                hitAny = true;
            }
        }
    }
    if (!hitAny || hitN.y < -0.3f) return false; // Cannot hang from ceiling

    Vec3 hitPt = rayOrig + rayDir * bestT;
    Int3 sz = orient.applyToSize(itemBaseGridSize(type));
    constexpr float G = Backpack3D::CELL_SIZE;
    float halfX = sz.x * G * 0.5f;
    float halfZ = sz.z * G * 0.5f;

    Vec3 pos = hitPt;
    if (hitN.y <= 0.5f) {
        // Side face hit: offset outward along wall normal so it doesn't clip into wall
        pos.x += hitN.x * (halfX + 0.01f);
        pos.z += hitN.z * (halfZ + 0.01f);
        // Drop down to floor/surface below
        float dropT = raycastWorld({pos.x, pos.y + 0.05f, pos.z}, {0.0f, -1.0f, 0.0f}, 2.2f);
        if (dropT >= 2.15f) return false;
        pos.y = pos.y + 0.05f - dropT;
    }

    // Snap X/Z cleanly to the 3D world grid (0.06m cell size)
    pos.x = std::round(pos.x / G) * G;
    pos.z = std::round(pos.z / G) * G;

    // Validate no overlap with solid WorldGrid voxels or existing items
    WorldItem probe{pos, type, false, 0, 0, orient};
    AABB box = probe.worldBounds();
    int minX = static_cast<int>(std::floor(box.min.x + 0.005f));
    int maxX = static_cast<int>(std::floor(box.max.x - 0.005f));
    int minY = static_cast<int>(std::floor(box.min.y + 0.005f));
    int maxY = static_cast<int>(std::floor(box.max.y - 0.005f));
    int minZ = static_cast<int>(std::floor(box.min.z + 0.005f));
    int maxZ = static_cast<int>(std::floor(box.max.z - 0.005f));
    for (int y = minY; y <= maxY; ++y)
        for (int z = minZ; z <= maxZ; ++z)
            for (int x = minX; x <= maxX; ++x)
                if (map.world.getCell(x, y, z).isSolid()) return false;

    for (const auto& wi : worldItems) {
        if (wi.pickedUp) continue;
        AABB wb = wi.worldBounds();
        // Allow resting directly on top (min.y == wb.max.y) without false overlap
        AABB shrunk{{box.min.x + 0.005f, box.min.y + 0.005f, box.min.z + 0.005f},
                    {box.max.x - 0.005f, box.max.y - 0.005f, box.max.z - 0.005f}};
        if (shrunk.intersects(wb)) return false;
    }

    outSnappedPos = pos;
    return true;
}

void GameWorld::updateCursorHover(const Vec3& rayOrig, const Vec3& rayDir) {
    hoveredBackpackItemId = -1;
    hoveredBackpackBlocked = false;
    hoveredGroundedBackpack = false;
    placementPreview = GhostPreviewState{};

    bool backpackVisible = (backpackMode == BackpackMode::InHands) ||
                           (backpackMode == BackpackMode::OnGround &&
                            length(backpackGroundPos - player.position) <= 3.5f);

    bool placingActive = draggingItem || hasHeldItem;
    ItemType activeType = draggingItem ? dragItemType : heldItemType;
    ItemOrientation activeOri = draggingItem ? dragItemOrient : heldItemOrient;

    // 1) Raycast into the 3D backpack (if held in hands OR placed on the ground nearby)
    if (backpackVisible) {
        Mat4 invBp = backpackWorldMatrix().inverseRigid();
        Vec3 localOrig = invBp.transformPoint(rayOrig);
        Vec3 localDir = normalize(invBp.transformDir(rayDir));

        constexpr float W = Backpack3D::DIM_X * Backpack3D::CELL_SIZE;
        constexpr float H = Backpack3D::DIM_Y * Backpack3D::CELL_SIZE;
        constexpr float D = Backpack3D::DIM_Z * Backpack3D::CELL_SIZE;
        AABB backOuter = Backpack3D::backSlotOuterBounds();
        AABB outerLocal{
            {std::min(-0.03f, backOuter.min.x - 0.03f),
             std::min(-0.03f, backOuter.min.y - 0.03f),
             std::min(-0.03f, backOuter.min.z - 0.03f)},
            {std::max(W + 0.03f, backOuter.max.x + 0.03f),
             std::max(H + 0.03f, backOuter.max.y + 0.03f),
             std::max(D + 0.03f, backOuter.max.z + 0.03f)}
        };
        float outerT = 0.0f;
        if (rayIntersectAABB(localOrig, localDir, outerLocal, 3.5f, outerT)) {
            if (backpackMode == BackpackMode::OnGround) hoveredGroundedBackpack = true;

            if (placingActive) {
                int gx = 0, gy = 0, gz = 0;
                bool inBack = false;
                if (backpack.raycastPlacementLocal(localOrig, localDir, 3.5f, activeType, activeOri, gx, gy, gz, inBack)) {
                    placementPreview.active = true;
                    placementPreview.valid = true;
                    placementPreview.inBackpack = true;
                    placementPreview.inBackSlot = inBack;
                    placementPreview.type = activeType;
                    placementPreview.orient = activeOri;
                    placementPreview.gx = gx;
                    placementPreview.gy = gy;
                    placementPreview.gz = gz;
                    return;
                }
            } else {
                int hitId = backpack.raycastItemsLocal(localOrig, localDir, 3.5f);
                if (hitId >= 0) {
                    hoveredBackpackItemId = hitId;
                    hoveredBackpackBlocked = backpack.isBlockedFromAbove(hitId);
                    return;
                }
            }
        }
    }

    // 2) Show 3D world-grid placement preview when RMB-dragging from backpack OR when RMB placement mode is active for held item!
    if (draggingItem || (hasHeldItem && heldPlaceMode && backpackMode != BackpackMode::InHands && hoveredDoorIdx < 0 && hoveredItemIdx < 0)) {
        Vec3 snapped{};
        bool ok = computeWorldGridSnap(rayOrig, rayDir, activeType, activeOri, snapped);
        placementPreview.active = ok;
        placementPreview.valid = ok;
        placementPreview.inBackpack = false;
        placementPreview.inBackSlot = false;
        placementPreview.type = activeType;
        placementPreview.orient = activeOri;
        placementPreview.worldPos = snapped;
    }
}

void GameWorld::rotateActiveItem(int axis) {
    ItemOrientation* targetOri = nullptr;
    if (draggingItem) targetOri = &dragItemOrient;
    else if (hasHeldItem && heldPlaceMode) targetOri = &heldItemOrient; // Only rotate placement ghost, NEVER casual held item!
    if (!targetOri) return;
    if (axis == 0) targetOri->rotateX();
    else if (axis == 1) targetOri->rotateY();
    else targetOri->rotateZ();
}

bool GameWorld::performMeleeAttack(AudioEngine& audio) {
    if (gameOver || !hasHeldItem || !isMeleeWeapon(heldItemType) || meleeCooldown > 0.0f) return false;

    meleeSwingTimer = 0.28f;
    meleeCooldown = 0.42f;

    float reach = 2.5f;
    float damage = 14.0f;
    switch (heldItemType) {
        case ItemType::Spear: reach = 3.0f; damage = 42.0f; break;
        case ItemType::Knife: reach = 2.0f; damage = 22.0f; break;
        case ItemType::Broom:
        case ItemType::Mop:   reach = 2.6f; damage = 16.0f; break;
        case ItemType::Stick: reach = 2.5f; damage = 14.0f; break;
        default: break;
    }

    Vec3 origin = player.eyePosition();
    Vec3 fwd = player.forwardDir();
    float wallT = raycastWorld(origin, fwd, reach);

    Enemy* hitEnemy = nullptr;
    float bestDist = std::min(wallT, reach);
    for (auto& e : enemies) {
        if (!e.alive) continue;
        Vec3 eCenter{e.pos.x, e.pos.y + e.height * 0.55f, e.pos.z};
        Vec3 toE = eCenter - origin;
        float dist = length(toE);
        if (dist > reach + e.radius || dist < 0.05f) continue;
        Vec3 dirE = toE / dist;
        if (dot(fwd, dirE) < 0.55f) continue;
        float losT = raycastWorld(origin, dirE, dist);
        if (losT >= dist - e.radius - 0.15f && dist < bestDist + e.radius) {
            bestDist = dist;
            hitEnemy = &e;
        }
    }

    bool landedHit = false;
    Rng rng(baseSeed ^ static_cast<uint64_t>(kills * 997 + worldItems.size() * 131 + static_cast<int>(origin.x * 100.0f)));
    if (hitEnemy) {
        landedHit = true;
        hitEnemy->hp -= damage;
        hitEnemy->hurtFlash = 0.18f;
        hitEnemy->alerted = true;
        hitEnemy->aiState = EnemyAIState::Chase;
        hitEnemy->lastSeenPos = player.position;
        audio.play(SoundId::HitEnemy, 1.0f);

        Vec3 hitPos = origin + fwd * std::min(bestDist, reach);
        for (int s = 0; s < 6; ++s) {
            particles.push_back({
                hitPos,
                {(rng.nextFloat() - 0.5f) * 4.5f, rng.nextFloat() * 3.2f, (rng.nextFloat() - 0.5f) * 4.5f},
                0.24f,
                {1.0f, 0.35f, 0.25f}
            });
        }
        if (hitEnemy->hp <= 0.0f) {
            hitEnemy->alive = false;
            kills++;
        }
    } else {
        // Check if melee strike hits a live Horned Rat!
        WorldCreature* hitRat = nullptr;
        float ratBest = std::min(wallT, reach);
        for (auto& cr : creatures) {
            if (cr.harvested || cr.state == RatState::Dead || cr.state == RatState::InsideBurrow) continue;
            Vec3 rCenter{cr.pos.x, cr.pos.y + 0.24f, cr.pos.z};
            Vec3 toR = rCenter - origin;
            float dist = length(toR);
            if (dist > reach + 0.35f || dist < 0.05f) continue;
            Vec3 dirR = toR / dist;
            if (dot(fwd, dirR) < 0.50f) continue;
            if (dist < ratBest + 0.35f) {
                ratBest = dist;
                hitRat = &cr;
            }
        }
        if (hitRat) {
            landedHit = true;
            if (hitRat->state == RatState::Dead && hitRat->ragdoll.active) {
                hitRat->ragdoll.settled = false;
                hitRat->ragdoll.settleTimer = 0.0f;
                for (auto& n : hitRat->ragdoll.nodes) {
                    n.vel += fwd * 3.8f + Vec3{0.0f, 1.8f, 0.0f};
                }
                hitRat->ragdoll.rollVel += 6.0f;
                audio.play(SoundId::HitEnemy, 0.70f);
            } else {
                hitRat->hp -= damage;
                audio.play(SoundId::HitEnemy, 0.85f);
                audio.play3D(SoundId::RatSqueal, hitRat->pos, 0.85f, 0.5f, 0.5f);
                Vec3 hitPos = origin + fwd * std::min(ratBest, reach);
                for (int s = 0; s < 5; ++s) {
                    particles.push_back({
                        hitPos,
                        {(rng.nextFloat() - 0.5f) * 3.5f, rng.nextFloat() * 2.5f, (rng.nextFloat() - 0.5f) * 3.5f},
                        0.22f,
                        {0.85f, 0.20f, 0.18f}
                    });
                }
                if (hitRat->hp <= 0.0f) {
                    hitRat->hp = 0.0f;
                    if (!hitRat->markersInitialized) hitRat->initMarkersFromPose();
                    hitRat->state = RatState::Dead;
                    hitRat->ragdoll.active = true;
                    hitRat->ragdoll.settled = false;
                    hitRat->ragdoll.settleTimer = 0.0f;
                    Vec3 rFwd{std::sin(hitRat->yaw), 0.0f, std::cos(hitRat->yaw)};
                    static constexpr float IMP_WEIGHT[RAT_MARKER_COUNT] = {1.15f, 1.05f, 0.85f, 0.65f, 0.50f};
                    for (int mi = 0; mi < RAT_MARKER_COUNT; ++mi) {
                        hitRat->ragdoll.nodes[mi].pos = hitRat->markers[mi].pos;
                        hitRat->ragdoll.nodes[mi].radius = RAT_MARKER_RADII[mi];
                        hitRat->ragdoll.nodes[mi].vel = hitRat->markers[mi].vel + fwd * (4.0f * IMP_WEIGHT[mi]) + Vec3{0.0f, 2.1f * IMP_WEIGHT[mi], 0.0f};
                    }
                    hitRat->ragdoll.rollAngle = hitRat->bodyRoll;
                    hitRat->ragdoll.rollVel = (fwd.x * rFwd.z - fwd.z * rFwd.x >= 0.0f) ? 7.0f : -7.0f;
                    if (hitRat->hasHomePos) {
                        burrowRespawns.push_back({hitRat->burrowIdx, settings.ratRespawnTime,
                                                  hitRat->homeBurrowPos, true, hitRat->regX, hitRat->regZ});
                    } else if (hitRat->burrowIdx >= 0 && hitRat->burrowIdx < static_cast<int>(map.ratBurrows.size())) {
                        const auto& br = map.ratBurrows[hitRat->burrowIdx];
                        burrowRespawns.push_back({hitRat->burrowIdx, settings.ratRespawnTime,
                                                  br.pos, true, br.regX, br.regZ});
                    } else if (hitRat->burrowIdx >= 0) {
                        burrowRespawns.push_back({hitRat->burrowIdx, settings.ratRespawnTime});
                    }
                    hudNoticeText = "KILLED HORNED RAT";
                    hudNoticeTimer = 1.6f;
                } else {
                    hitRat->state = RatState::Fleeing;
                    hitRat->stateTimer = 0.0f;
                }
            }
        } else if (wallT < reach * 0.88f) {
            landedHit = true;
            Vec3 hitPos = origin + fwd * wallT;
            audio.play3D(SoundId::DoorImpact, hitPos, 0.45f, 0.0f, 0.55f);
            for (int s = 0; s < 4; ++s) {
                particles.push_back({
                    hitPos,
                    {(rng.nextFloat() - 0.5f) * 3.0f, rng.nextFloat() * 2.2f, (rng.nextFloat() - 0.5f) * 3.0f},
                    0.18f,
                    {0.95f, 0.85f, 0.45f}
                });
            }
        } else {
            // Air swing swoosh
            audio.play(SoundId::PlayerStep, 0.28f, 0.8f, 0.6f);
        }
    }

    // Broom / Mop head breaks after 1..3 hits and transforms into a Stick!
    if (landedHit && (heldItemType == ItemType::Broom || heldItemType == ItemType::Mop)) {
        if (heldItemDurability <= 0) {
            heldItemDurability = defaultItemDurability(heldItemType, baseSeed ^ static_cast<uint64_t>(kills * 31 + 7));
        }
        heldItemDurability--;
        if (heldItemDurability <= 0) {
            heldItemType = ItemType::Stick;
            heldItemDurability = 0;
            audio.play(SoundId::LockBreak, 0.95f);
            hudNoticeText = "HEAD BROKE -> STICK";
            hudNoticeTimer = 2.0f;
            syncInventoryCounts();
        }
    }
    return true;
}

void GameWorld::updateSurfaceCrafting() {
    availableCrafts.clear();
    if (lockpick.active || mossMinigame.active || backpackMode == BackpackMode::InHands || draggingItem) return;
    if (hoveredItemIdx < 0 || hoveredItemIdx >= static_cast<int>(worldItems.size())) return;

    const auto& anchor = worldItems[hoveredItemIdx];
    if (anchor.pickedUp) return;

    // Scan items placed nearby on the same 3D grid surface (within 0.65m XZ and 0.18m height)
    int stickIdx = -1, tapeIdx = -1, knifeIdx = -1;
    float bestStickD = 1e9f, bestTapeD = 1e9f, bestKnifeD = 1e9f;
    for (size_t i = 0; i < worldItems.size(); ++i) {
        const auto& wi = worldItems[i];
        if (wi.pickedUp) continue;
        if (std::abs(wi.pos.y - anchor.pos.y) > 0.18f) continue;
        float dx = wi.pos.x - anchor.pos.x;
        float dz = wi.pos.z - anchor.pos.z;
        float dSq = dx * dx + dz * dz;
        if (dSq > 0.65f * 0.65f) continue;

        if (wi.type == ItemType::Stick && dSq < bestStickD) {
            bestStickD = dSq;
            stickIdx = static_cast<int>(i);
        } else if (wi.type == ItemType::Tape && dSq < bestTapeD) {
            bestTapeD = dSq;
            tapeIdx = static_cast<int>(i);
        } else if (wi.type == ItemType::Knife && dSq < bestKnifeD) {
            bestKnifeD = dSq;
            knifeIdx = static_cast<int>(i);
        }
    }

    if (stickIdx >= 0 && tapeIdx >= 0 && knifeIdx >= 0) {
        constexpr float G = Backpack3D::CELL_SIZE;
        Vec3 outPos = worldItems[stickIdx].pos;
        outPos.x = std::round(outPos.x / G) * G;
        outPos.z = std::round(outPos.z / G) * G;
        CraftOption opt;
        opt.recipeId = 1;
        opt.result = ItemType::Spear;
        opt.label = "[1] SPEAR (STICK + TAPE + KNIFE)";
        opt.ingredientWorldIdx = {stickIdx, tapeIdx, knifeIdx};
        opt.outputPos = outPos;
        availableCrafts.push_back(opt);
    }
}

bool GameWorld::performCraft(int optionIdx, AudioEngine& audio) {
    if (optionIdx < 0 || optionIdx >= static_cast<int>(availableCrafts.size())) return false;
    CraftOption opt = availableCrafts[optionIdx];

    for (int idx : opt.ingredientWorldIdx) {
        if (idx < 0 || idx >= static_cast<int>(worldItems.size()) || worldItems[idx].pickedUp) {
            availableCrafts.clear();
            return false;
        }
    }

    // Preserve stick orientation if lying flat, else place crafted Spear neatly lying flat on the surface
    ItemOrientation outOri{};
    outOri.rotX = 1; // Lie horizontally on the table/floor surface (1x1x30)
    for (int idx : opt.ingredientWorldIdx) {
        if (worldItems[idx].type == ItemType::Stick) {
            outOri = worldItems[idx].orient;
        }
        worldItems[idx].pickedUp = true;
    }

    int rx = WorldGrid::floorDiv(static_cast<int>(std::floor(opt.outputPos.x)), cfg::REGION_SIZE);
    int rz = WorldGrid::floorDiv(static_cast<int>(std::floor(opt.outputPos.z)), cfg::REGION_SIZE);
    worldItems.push_back({opt.outputPos, opt.result, false, rx, rz, outOri, 0});

    audio.play3D(SoundId::Pickup, opt.outputPos, 1.0f);
    hudNoticeText = "CRAFTED IMPROVISED SPEAR";
    hudNoticeTimer = 2.2f;
    availableCrafts.clear();
    hoveredItemIdx = static_cast<int>(worldItems.size()) - 1;
    return true;
}

bool GameWorld::useHeldItem(AudioEngine& audio) {
    if (!hasHeldItem) return false;
    switch (heldItemType) {
        case ItemType::Battery:
            if (inventory.hasFlashlight && inventory.flashlightBattery < settings.maxBattery - 0.5f) {
                inventory.flashlightBattery = std::min(settings.maxBattery,
                                                       inventory.flashlightBattery + settings.batteryRestore);
                hasHeldItem = false;
                heldPlaceMode = false;
                syncInventoryCounts();
                audio.play(SoundId::Pickup, 0.75f);
                return true;
            }
            return false;
        case ItemType::Food:
            if (hunger < settings.maxHunger - 0.5f) {
                hunger = std::min(settings.maxHunger, hunger + settings.foodRestore);
                hasHeldItem = false;
                heldPlaceMode = false;
                syncInventoryCounts();
                audio.play(SoundId::Pickup, 0.75f);
                return true;
            }
            return false;
        case ItemType::Water:
            if (thirst < settings.maxThirst - 0.5f) {
                thirst = std::min(settings.maxThirst, thirst + settings.waterRestore);
                hasHeldItem = false;
                heldPlaceMode = false;
                syncInventoryCounts();
                audio.play(SoundId::Pickup, 0.75f);
                return true;
            }
            return false;
        case ItemType::Flashlight:
            if (inventory.flashlightBattery > 0.0f) {
                flashlightOn = !flashlightOn;
                audio.play(SoundId::FlashlightClick, 0.95f);
                return true;
            }
            return false;
        default:
            return false;
    }
}

bool GameWorld::handlePrimaryClick(const Vec3& rayOrig, const Vec3& rayDir, AudioEngine& audio) {
    updateCursorHover(rayOrig, rayDir);

    // 1) If RMB-dragging an item, LMB places it into backpack cell/rear strap slot or onto 3D world grid
    if (draggingItem) {
        if (placementPreview.active && placementPreview.valid) {
            if (placementPreview.inBackpack) {
                if (placementPreview.inBackSlot) {
                    backpack.placeInBackSlot(placementPreview.gx, placementPreview.gy, placementPreview.gz,
                                             dragItemType, dragItemOrient, dragItemDurability);
                } else {
                    backpack.placeAt(placementPreview.gx, placementPreview.gy, placementPreview.gz,
                                     dragItemType, dragItemOrient, dragItemDurability);
                }
                audio.play(SoundId::Pickup, 0.75f);
            } else {
                int rx = WorldGrid::floorDiv(static_cast<int>(std::floor(placementPreview.worldPos.x)), cfg::REGION_SIZE);
                int rz = WorldGrid::floorDiv(static_cast<int>(std::floor(placementPreview.worldPos.z)), cfg::REGION_SIZE);
                worldItems.push_back({placementPreview.worldPos, dragItemType, false, rx, rz, dragItemOrient, dragItemDurability});
                audio.play3D(SoundId::Pickup, placementPreview.worldPos, 0.8f);
            }
            draggingItem = false;
            dragItemDurability = 0;
            dragOriginBackpackId = -1;
            dragFromWorld = false;
            placementPreview = GhostPreviewState{};
            syncInventoryCounts();
            return true;
        }
        hudNoticeText = "INVALID PLACEMENT";
        hudNoticeTimer = 1.2f;
        return true;
    }

    // 2) Clicking LMB on an item inside the 3D backpack -> take into hand & return backpack to back!
    if (hoveredBackpackItemId >= 0) {
        if (hoveredBackpackBlocked) {
            hudNoticeText = "BLOCKED ABOVE - MOVE TOP ITEMS";
            hudNoticeTimer = 1.8f;
            audio.play(SoundId::DoorImpact, 0.25f, 0.0f, 0.3f);
            return true;
        }
        PackedItem removed;
        if (backpack.removeById(hoveredBackpackItemId, &removed)) {
            if (hasHeldItem) {
                // Auto-pack previously held item if possible, otherwise drop at feet
                if (backpack.tryAutoAdd(heldItemType, heldItemDurability) < 0) {
                    worldItems.push_back({player.position, heldItemType, false, map.currentRegX, map.currentRegZ, heldItemOrient, heldItemDurability});
                }
            }
            hasHeldItem = true;
            heldPlaceMode = false;
            heldItemType = removed.type;
            heldItemOrient = removed.orient;
            heldItemDurability = removed.durability;
            resetHeldConsumableState(true);
            hoveredBackpackItemId = -1;
            // Automatically put backpack back on back when taking an item into hand!
            if (backpackMode == BackpackMode::InHands) {
                backpackMode = BackpackMode::OnBack;
                backpackViewYaw = 0.0f;
                backpackViewPitch = 0.0f;
                inventoryOpen = false;
            }
            syncInventoryCounts();
            audio.play(SoundId::Pickup, 0.85f);
            return true;
        }
    }

    // 3) If holding an item and clicking a valid slot inside the backpack or rear strap slot -> pack it!
    if (hasHeldItem && placementPreview.active && placementPreview.valid && placementPreview.inBackpack) {
        if (placementPreview.inBackSlot) {
            backpack.placeInBackSlot(placementPreview.gx, placementPreview.gy, placementPreview.gz,
                                     heldItemType, heldItemOrient, heldItemDurability);
        } else {
            backpack.placeAt(placementPreview.gx, placementPreview.gy, placementPreview.gz,
                             heldItemType, heldItemOrient, heldItemDurability);
        }
        hasHeldItem = false;
        heldPlaceMode = false;
        heldItemDurability = 0;
        consumeLmbHeld = false;
        resetHeldConsumableState(false);
        placementPreview = GhostPreviewState{};
        syncInventoryCounts();
        audio.play(SoundId::Pickup, 0.8f);
        return true;
    }

    // 4) Normal world interaction when backpack is NOT in hands
    if (backpackMode != BackpackMode::InHands) {
        // If RMB placement mode is active for the held item -> LMB confirms placement on the 3D grid!
        if (hasHeldItem && heldPlaceMode) {
            if (placementPreview.active && placementPreview.valid && !placementPreview.inBackpack) {
                int rx = WorldGrid::floorDiv(static_cast<int>(std::floor(placementPreview.worldPos.x)), cfg::REGION_SIZE);
                int rz = WorldGrid::floorDiv(static_cast<int>(std::floor(placementPreview.worldPos.z)), cfg::REGION_SIZE);
                worldItems.push_back({placementPreview.worldPos, heldItemType, false, rx, rz, heldItemOrient, heldItemDurability});
                hasHeldItem = false;
                heldPlaceMode = false;
                heldItemDurability = 0;
                consumeLmbHeld = false;
                resetHeldConsumableState(false);
                placementPreview = GhostPreviewState{};
                syncInventoryCounts();
                audio.play3D(SoundId::Pickup, worldItems.back().pos, 0.8f);
                return true;
            }
            hudNoticeText = "INVALID PLACEMENT";
            hudNoticeTimer = 1.0f;
            return true;
        }
        if (beginInteract(audio)) return true;
        // If holding a melee weapon (Broom/Mop/Stick/Knife/Spear), LMB swings it as a weapon!
        if (hasHeldItem && isMeleeWeapon(heldItemType)) {
            performMeleeAttack(audio);
            return true;
        }
        // If holding a Battery in hand, LMB recharges the flashlight (just like other held items!)
        if (hasHeldItem && heldItemType == ItemType::Battery) {
            if (!useHeldItem(audio)) {
                hudNoticeText = inventory.hasFlashlight ? "FLASHLIGHT BATTERY FULL" : "NEED FLASHLIGHT";
                hudNoticeTimer = 1.4f;
            }
            return true;
        }
    }
    return false;
}

bool GameWorld::handleSecondaryClick(const Vec3& rayOrig, const Vec3& rayDir, AudioEngine& audio) {
    updateCursorHover(rayOrig, rayDir);

    // 1) If already RMB-dragging an item -> drop/place it (or cancel back to its origin if invalid)
    if (draggingItem) {
        if (placementPreview.active && placementPreview.valid) {
            return handlePrimaryClick(rayOrig, rayDir, audio);
        }
        // Cancel drag: restore grounded world item back to its original spot, or backpack item into backpack/hand
        if (dragFromWorld) {
            worldItems.push_back({dragOriginWorldPos, dragItemType, false,
                                  dragOriginRegX, dragOriginRegZ, dragOriginWorldOrient, dragItemDurability});
        } else if (backpack.tryAutoAdd(dragItemType, dragItemDurability) < 0 && !hasHeldItem) {
            hasHeldItem = true;
            heldPlaceMode = false;
            heldItemType = dragItemType;
            heldItemOrient = dragItemOrient;
            heldItemDurability = dragItemDurability;
            resetHeldConsumableState(true);
        }
        draggingItem = false;
        dragItemDurability = 0;
        dragOriginBackpackId = -1;
        dragFromWorld = false;
        placementPreview = GhostPreviewState{};
        syncInventoryCounts();
        return true;
    }

    // 2) Pressing RMB on an unblocked item in the backpack -> stop camera & drag to floor / surface / slot!
    if (hoveredBackpackItemId >= 0) {
        if (hoveredBackpackBlocked) {
            hudNoticeText = "BLOCKED ABOVE - MOVE TOP ITEMS";
            hudNoticeTimer = 1.8f;
            audio.play(SoundId::DoorImpact, 0.25f, 0.0f, 0.3f);
            return true;
        }
        PackedItem removed;
        if (backpack.removeById(hoveredBackpackItemId, &removed)) {
            draggingItem = true;
            dragFromWorld = false;
            dragItemType = removed.type;
            dragItemOrient = removed.orient;
            dragItemDurability = removed.durability;
            dragOriginBackpackId = removed.id;
            hoveredBackpackItemId = -1;
            syncInventoryCounts();
            audio.play(SoundId::Pickup, 0.7f);
            return true;
        }
    }

    // 3) Pressing RMB while looking at a grounded world item -> drag it directly across the 3D world grid!
    if (backpackMode != BackpackMode::InHands && !heldPlaceMode) {
        updateHover();
        if (hoveredItemIdx >= 0 && hoveredItemIdx < static_cast<int>(worldItems.size()) &&
            !worldItems[hoveredItemIdx].pickedUp) {
            auto& wi = worldItems[hoveredItemIdx];
            wi.pickedUp = true;
            draggingItem = true;
            dragFromWorld = true;
            dragItemType = wi.type;
            dragItemOrient = wi.orient;
            dragItemDurability = wi.durability;
            dragOriginBackpackId = -1;
            dragOriginWorldPos = wi.pos;
            dragOriginWorldOrient = wi.orient;
            dragOriginRegX = wi.regX;
            dragOriginRegZ = wi.regZ;
            hoveredItemIdx = -1;
            updateCursorHover(rayOrig, rayDir);
            audio.play3D(SoundId::Pickup, wi.pos, 0.65f);
            return true;
        }
    }

    // 4) If holding an item in hand -> RMB toggles 3D ground placement preview mode!
    if (hasHeldItem && backpackMode != BackpackMode::InHands) {
        heldPlaceMode = !heldPlaceMode;
        if (heldPlaceMode) {
            updateCursorHover(rayOrig, rayDir);
        } else {
            placementPreview = GhostPreviewState{};
        }
        return true;
    }
    return false;
}

std::vector<ItemType> GameWorld::getAccessibleWeaponSlots() const {
    static constexpr ItemType WEAPON_ORDER[5] = {
        ItemType::Spear, ItemType::Knife, ItemType::Broom, ItemType::Mop, ItemType::Stick
    };
    std::vector<ItemType> slots;
    for (ItemType wt : WEAPON_ORDER) {
        bool held = (hasHeldItem && heldItemType == wt);
        bool inPackAccessible = (backpack.findFirstAccessible(wt) >= 0);
        if (held || inPackAccessible) {
            slots.push_back(wt);
        }
    }
    return slots;
}

bool GameWorld::equipWeaponHotkey(int slotIdx, AudioEngine& audio) {
    if (gameOver || lockpick.active || mossMinigame.active || draggingItem || settingsMenuOpen) return false;
    auto slots = getAccessibleWeaponSlots();
    if (slotIdx < 0 || slotIdx >= static_cast<int>(slots.size())) return false;
    ItemType want = slots[slotIdx];

    // Pressing the hotkey of the weapon already in hand stows it back into the backpack
    if (hasHeldItem && heldItemType == want) {
        if (backpack.tryAutoAdd(heldItemType, heldItemDurability) >= 0) {
            hasHeldItem = false;
            heldPlaceMode = false;
            heldItemDurability = 0;
            consumeLmbHeld = false;
            resetHeldConsumableState(false);
            placementPreview = GhostPreviewState{};
            syncInventoryCounts();
            audio.play(SoundId::Pickup, 0.7f);
            return true;
        }
        hudNoticeText = "BACKPACK FULL";
        hudNoticeTimer = 1.4f;
        return false;
    }

    int packId = backpack.findFirstAccessible(want);
    if (packId < 0) {
        hudNoticeText = "WEAPON BLOCKED IN BACKPACK";
        hudNoticeTimer = 1.6f;
        return false;
    }

    PackedItem removed;
    if (!backpack.removeById(packId, &removed)) return false;

    if (hasHeldItem) {
        if (backpack.tryAutoAdd(heldItemType, heldItemDurability) < 0) {
            worldItems.push_back({player.position, heldItemType, false,
                                  map.currentRegX, map.currentRegZ, heldItemOrient, heldItemDurability});
        }
    }
    hasHeldItem = true;
    heldPlaceMode = false;
    heldItemType = removed.type;
    heldItemOrient = removed.orient;
    heldItemDurability = removed.durability;
    consumeLmbHeld = false;
    resetHeldConsumableState(true);
    placementPreview = GhostPreviewState{};
    if (backpackMode == BackpackMode::InHands) {
        backpackMode = BackpackMode::OnBack;
        backpackViewYaw = 0.0f;
        backpackViewPitch = 0.0f;
        inventoryOpen = false;
    }
    syncInventoryCounts();
    audio.play(SoundId::Pickup, 0.85f);
    return true;
}

uint64_t GameWorld::nextRunSeed() const {
    if (!settings.useRandomSeed) {
        return settings.fixedSeed;
    }
    std::random_device rd;
    uint64_t now = static_cast<uint64_t>(std::chrono::high_resolution_clock::now().time_since_epoch().count());
    uint64_t s = (static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd()) ^ now ^ (baseSeed * 6364136223846793005ULL + 1442695040888963407ULL);
    return (s == 0) ? 0x4D4547410001ULL : s;
}

bool GameWorld::playerHasKnifeForMoss() const {
    if (hasHeldItem && heldItemType == ItemType::Knife) return true;
    return backpack.findFirstAccessible(ItemType::Knife) >= 0;
}

void GameWorld::updateHover() {
    hoveredDoorIdx = -1;
    hoveredItemIdx = -1;
    hoveredMossIdx = -1;
    hoveredCreatureIdx = -1;
    Vec3 orig = player.eyePosition();
    Vec3 dir = player.forwardDir();
    float wallT = raycastWorld(orig, dir, 2.7f);
    // Allow ray to reach flush wall-mounted moss patches right on the wall surface (+0.08m margin)
    float bestT = wallT;

    // Check doors first so closed cabinet door blocks grabbing items behind it
    for (size_t i = 0; i < doors.size(); ++i) {
        float t = 0.0f;
        if (rayIntersectAABB(orig, dir, doors[i].worldBounds(), bestT, t)) {
            bestT = t;
            hoveredDoorIdx = static_cast<int>(i);
            hoveredItemIdx = -1;
            hoveredMossIdx = -1;
            hoveredCreatureIdx = -1;
        }
    }

    for (size_t i = 0; i < worldItems.size(); ++i) {
        if (worldItems[i].pickedUp) continue;
        AABB itemBox = worldItems[i].worldBounds();
        // Slight generous pad so tiny lockpicks/batteries are comfortable to target
        itemBox.min -= Vec3{0.04f, 0.02f, 0.04f};
        itemBox.max += Vec3{0.04f, 0.04f, 0.04f};
        float t = 0.0f;
        if (rayIntersectAABB(orig, dir, itemBox, bestT, t)) {
            bestT = t;
            hoveredItemIdx = static_cast<int>(i);
            hoveredDoorIdx = -1;
            hoveredMossIdx = -1;
            hoveredCreatureIdx = -1;
        }
    }

    for (size_t i = 0; i < creatures.size(); ++i) {
        if (creatures[i].harvested || creatures[i].state == RatState::InsideBurrow) continue;
        float t = 0.0f;
        if (rayIntersectAABB(orig, dir, creatures[i].worldBounds(), bestT, t)) {
            bestT = t;
            hoveredCreatureIdx = static_cast<int>(i);
            hoveredItemIdx = -1;
            hoveredDoorIdx = -1;
            hoveredMossIdx = -1;
        }
    }

    float mossLimitT = std::min(2.7f, bestT + 0.08f);
    for (size_t i = 0; i < mossPatches.size(); ++i) {
        if (mossPatches[i].scraped) continue;
        float t = 0.0f;
        if (rayIntersectAABB(orig, dir, mossPatches[i].worldBounds(), mossLimitT, t)) {
            if (hoveredDoorIdx < 0 && hoveredItemIdx < 0 && hoveredCreatureIdx < 0) {
                mossLimitT = t;
                hoveredMossIdx = static_cast<int>(i);
            }
        }
    }

    updateSurfaceCrafting();
}

bool GameWorld::beginInteract(AudioEngine& audio, bool quickToggle) {
    updateHover();
    if (hoveredItemIdx >= 0 && hoveredItemIdx < static_cast<int>(worldItems.size())) {
        auto& it = worldItems[hoveredItemIdx];
        // If holding Knife and LMB-clicking a RatCarcass on the ground -> open Butcher Rat minigame!
        if (!quickToggle && it.type == ItemType::RatCarcass && hasHeldItem && heldItemType == ItemType::Knife) {
            Vec3 norm{0.0f, 1.0f, 0.0f};
            uint64_t seed = baseSeed ^ static_cast<uint64_t>(hoveredItemIdx * 997 + 17);
            mossMinigame.open(-1, seed, &it.pos, &norm, ScrapeMode::ButcherRat);
            mossMinigame.targetWorldItemIdx = hoveredItemIdx;
            return true;
        }
        // Auto-place picked up item into the 6x8x4 3D backpack or rear 2x30x6 strap slot!
        int placedId = backpack.tryAutoAdd(it.type, it.durability);
        if (placedId >= 0) {
            it.pickedUp = true;
            if (it.type == ItemType::Flashlight && !inventory.hasFlashlight) {
                inventory.flashlightBattery = settings.maxBattery;
            }
            syncInventoryCounts();
            audio.play3D(SoundId::Pickup, it.pos, 0.9f);
            hoveredItemIdx = -1;
            return true;
        }
        // Backpack is full: take into hand if hands are free!
        if (!hasHeldItem) {
            it.pickedUp = true;
            hasHeldItem = true;
            heldPlaceMode = false;
            heldItemType = it.type;
            heldItemOrient = it.orient;
            heldItemDurability = it.durability;
            resetHeldConsumableState(true);
            if (it.type == ItemType::Flashlight && !inventory.hasFlashlight) {
                inventory.flashlightBattery = settings.maxBattery;
            }
            syncInventoryCounts();
            audio.play3D(SoundId::Pickup, it.pos, 0.9f);
            hudNoticeText = "BACKPACK FULL - IN HAND";
            hudNoticeTimer = 1.8f;
            hoveredItemIdx = -1;
            return true;
        }
        hudNoticeText = "BACKPACK AND HANDS FULL";
        hudNoticeTimer = 1.8f;
        return true;
    }
    if (hoveredDoorIdx >= 0 && hoveredDoorIdx < static_cast<int>(doors.size())) {
        auto& d = doors[hoveredDoorIdx];
        Vec3 lockPos = d.hingePos + Vec3{0.0f, d.isHatch ? 0.05f : d.height * 0.5f, 0.0f};
        if (d.locked) {
            if (inventory.lockpicks <= 0) {
                audio.play3D(SoundId::DoorImpact, lockPos, 0.35f, d.isCabinet ? 0.0f : 1.0f, 0.35f);
                hudNoticeText = "NEED LOCKPICK";
                hudNoticeTimer = 1.8f;
                return true;
            }
            float bChance = d.isExitDoor ? 0.0f : settings.lockpickBreakChance;
            if (d.lockBreakSeed == 0ULL) {
                d.lockBreakSeed = d.lockSeed ^ 0xB7E151628AED2A6BULL;
            }
            lockpick.open(hoveredDoorIdx, d.lockSeed, bChance, &lockPos, d.lockBreakSeed);
            return true;
        }
        if (d.isHatch && quickToggle) {
            // Press E on a floor hatch -> smoothly swing all the way open or closed!
            d.angularVel = (d.angle < 0.75f) ? 6.5f : -6.5f;
            return true;
        }
        grabbedDoorIdx = hoveredDoorIdx;
        return true;
    }
    if (hoveredCreatureIdx >= 0 && hoveredCreatureIdx < static_cast<int>(creatures.size())) {
        auto& cr = creatures[hoveredCreatureIdx];
        if (cr.state == RatState::Dead && !cr.harvested) {
            // Holding Knife + LMB -> open Butcher Rat minigame (yields 3x 3x2x2 RatMeat)!
            if (!quickToggle && hasHeldItem && heldItemType == ItemType::Knife) {
                Vec3 norm{0.0f, 1.0f, 0.0f};
                uint64_t seed = baseSeed ^ static_cast<uint64_t>(hoveredCreatureIdx * 1337 + 42);
                mossMinigame.open(-1, seed, &cr.pos, &norm, ScrapeMode::ButcherRat);
                mossMinigame.targetCreatureIdx = hoveredCreatureIdx;
                return true;
            }
            // Otherwise attach RatCarcass (4x20x2) to the rear 2x30x6 backpack strap slot!
            if (backpack.tryAutoAdd(ItemType::RatCarcass, 0) >= 0) {
                cr.harvested = true;
                syncInventoryCounts();
                audio.play3D(SoundId::Pickup, cr.pos, 0.9f);
                hudNoticeText = "STRAPPED RAT TO BACKPACK REAR";
                hudNoticeTimer = 2.0f;
                hoveredCreatureIdx = -1;
                return true;
            }
            if (!hasHeldItem) {
                cr.harvested = true;
                hasHeldItem = true;
                heldPlaceMode = false;
                heldItemType = ItemType::RatCarcass;
                heldItemOrient = {};
                heldItemDurability = 0;
                resetHeldConsumableState(false);
                syncInventoryCounts();
                audio.play3D(SoundId::Pickup, cr.pos, 0.9f);
                hoveredCreatureIdx = -1;
                return true;
            }
            hudNoticeText = "BACKPACK REAR SLOT FULL";
            hudNoticeTimer = 1.8f;
            return true;
        }
        return false;
    }
    if (hoveredMossIdx >= 0 && hoveredMossIdx < static_cast<int>(mossPatches.size()) &&
        !mossPatches[hoveredMossIdx].scraped) {
        if (!playerHasKnifeForMoss()) {
            hudNoticeText = "NEED KNIFE TO SCRAPE MOSS";
            hudNoticeTimer = 1.8f;
            audio.play(SoundId::DoorImpact, 0.25f, 0.0f, 0.3f);
            return true;
        }
        const auto& mp = mossPatches[hoveredMossIdx];
        Vec3 norm{static_cast<float>(mp.normalX), 0.0f, static_cast<float>(mp.normalZ)};
        mossMinigame.open(hoveredMossIdx, mp.seed, &mp.pos, &norm);
        return true;
    }
    return false;
}

void GameWorld::dragGrabbedDoor(float mouseDx, float mouseDy) {
    if (grabbedDoorIdx < 0 || grabbedDoorIdx >= static_cast<int>(doors.size())) return;
    auto& d = doors[grabbedDoorIdx];
    if (d.isHatch) {
        // Pulling mouse up opens floor hatch upward; pushing down closes it
        float pull = (-mouseDy) * 0.025f;
        d.angularVel = clampf(d.angularVel + pull * 8.5f, -5.8f, 5.8f);
        return;
    }
    float y = d.currentYaw();
    Vec3 swingDir = Vec3{-std::sin(y), 0.0f, -std::cos(y)} * d.openSign;
    Vec3 mouseWorldMove = player.rightDir() * mouseDx + player.forwardDir() * (-mouseDy);
    float pull = dot(mouseWorldMove, swingDir) * 0.018f;
    d.angularVel = clampf(d.angularVel + pull * 8.5f, -5.5f, 5.5f);
}

void GameWorld::endInteract() {
    grabbedDoorIdx = -1;
}

bool GameWorld::useInventoryItem(ItemType type, AudioEngine& audio) {
    // Allow consuming from hand first, else from an UNBLOCKED slot in the 3D backpack!
    auto consumeOne = [&]() -> bool {
        if (hasHeldItem && heldItemType == type) {
            hasHeldItem = false;
            syncInventoryCounts();
            return true;
        }
        int id = backpack.findFirstAccessible(type);
        if (id >= 0) {
            backpack.removeById(id);
            syncInventoryCounts();
            return true;
        }
        if (backpack.countType(type) > 0) {
            hudNoticeText = "BLOCKED ABOVE - MOVE TOP ITEMS";
            hudNoticeTimer = 1.8f;
            return false;
        }
        // Fallback for tests that manipulate legacy inventory counts directly without backpack
        if (type == ItemType::Battery && inventory.batteries > 0) { inventory.batteries--; return true; }
        if (type == ItemType::Food && inventory.food > 0) { inventory.food--; return true; }
        if (type == ItemType::Water && inventory.water > 0) { inventory.water--; return true; }
        return false;
    };

    switch (type) {
        case ItemType::Battery:
            if (inventory.hasFlashlight && inventory.flashlightBattery < settings.maxBattery - 0.5f && consumeOne()) {
                inventory.flashlightBattery = std::min(settings.maxBattery,
                                                       inventory.flashlightBattery + settings.batteryRestore);
                audio.play(SoundId::Pickup, 0.7f);
                return true;
            }
            return false;
        case ItemType::Food:
            if (hunger < settings.maxHunger - 0.5f && consumeOne()) {
                hunger = std::min(settings.maxHunger, hunger + settings.foodRestore);
                audio.play(SoundId::Pickup, 0.7f);
                return true;
            }
            return false;
        case ItemType::Water:
            if (thirst < settings.maxThirst - 0.5f && consumeOne()) {
                thirst = std::min(settings.maxThirst, thirst + settings.waterRestore);
                audio.play(SoundId::Pickup, 0.7f);
                return true;
            }
            return false;
        default:
            return false;
    }
}

void GameWorld::gatherInteractables(std::vector<DoorRenderState>& outDoors,
                                    std::vector<ItemRenderState>& outItems,
                                    std::vector<MossRenderState>* outMoss,
                                    const Frustum* frustum,
                                    bool occludeWalls) const {
    bool crossSlab = !occludeWalls || canSeeAcrossBiomeSlab();
    bool camUpper = (player.eyePosition().y > 0.25f);

    outDoors.clear();
    for (size_t i = 0; i < doors.size(); ++i) {
        const auto& d = doors[i];
        bool hl = (static_cast<int>(i) == hoveredDoorIdx || static_cast<int>(i) == grabbedDoorIdx);
        if (!hl) {
            if (!crossSlab && !d.isHatch && ((d.hingePos.y > 0.25f) != camUpper)) continue;
            AABB db = d.worldBounds();
            if (frustum && !frustum->intersectsAABB(db)) continue;
            if (occludeWalls) {
                Vec3 dc = (db.min + db.max) * 0.5f;
                float span = std::max(d.width, d.height) * 0.55f;
                if (!isEntityVisibleToPlayer(dc, span, d.isHatch ? 0.25f : d.height * 0.40f)) continue;
            }
        }
        outDoors.push_back({d.hingePos, d.width, d.height, d.thickness,
                            d.isHatch ? d.closedYaw : d.currentYaw(),
                            d.isCabinet, d.isRareCabinet, hl, d.isHatch, d.angle});
    }

    outItems.clear();
    for (size_t i = 0; i < worldItems.size(); ++i) {
        if (worldItems[i].pickedUp) continue;
        bool hl = (static_cast<int>(i) == hoveredItemIdx);
        if (!hl) {
            if (!crossSlab && ((worldItems[i].pos.y > 0.25f) != camUpper)) continue;
            Vec3 itemCenter{worldItems[i].pos.x, worldItems[i].pos.y + 0.35f, worldItems[i].pos.z};
            if (frustum && !frustum->intersectsSphere(itemCenter, 0.95f)) continue;
            if (occludeWalls && !isEntityVisibleToPlayer(itemCenter, 0.30f, 0.35f)) continue;
        }
        float fill = 1.0f;
        if ((worldItems[i].type == ItemType::Water || worldItems[i].type == ItemType::Food) &&
            worldItems[i].durability > 0) {
            fill = clampf(static_cast<float>(worldItems[i].durability) / 100.0f, 0.02f, 1.0f);
        }
        outItems.push_back({worldItems[i].pos, static_cast<int>(worldItems[i].type), worldItems[i].orient, hl, fill});
    }

    if (outMoss) {
        outMoss->clear();
        for (size_t i = 0; i < mossPatches.size(); ++i) {
            if (mossPatches[i].scraped) continue;
            bool hl = (static_cast<int>(i) == hoveredMossIdx);
            if (!hl) {
                if (!crossSlab && ((mossPatches[i].pos.y > 0.25f) != camUpper)) continue;
                float rad = std::max(mossPatches[i].width, mossPatches[i].height) * 0.75f + 0.15f;
                if (frustum && !frustum->intersectsSphere(mossPatches[i].pos, rad)) continue;
                Vec3 mossSample = mossPatches[i].pos + Vec3{mossPatches[i].normalX * 0.12f, 0.0f, mossPatches[i].normalZ * 0.12f};
                if (occludeWalls && !isEntityVisibleToPlayer(mossSample, 0.35f, 0.30f)) continue;
            }
            outMoss->push_back({mossPatches[i].pos, mossPatches[i].normalX, mossPatches[i].normalZ,
                                mossPatches[i].width, mossPatches[i].height, mossPatches[i].seed, hl});
        }
    }
}

void GameWorld::gatherCreatureTransforms(std::vector<Mat4>& outTransforms,
                                         const Frustum* frustum,
                                         bool occludeWalls) const {
    outTransforms.clear();
    outTransforms.reserve(creatures.size());
    bool crossSlab = !occludeWalls || canSeeAcrossBiomeSlab();
    bool camUpper = (player.eyePosition().y > 0.25f);

    for (const auto& cr : creatures) {
        if (cr.harvested || cr.state == RatState::InsideBurrow) continue;
        if (!crossSlab && ((cr.pos.y > 0.25f) != camUpper)) continue;
        Vec3 sphereCenter{cr.pos.x, cr.pos.y + 0.24f, cr.pos.z};
        if (frustum && !frustum->intersectsSphere(sphereCenter, 0.80f)) continue;
        if (occludeWalls && !isEntityVisibleToPlayer(sphereCenter, 0.45f, 0.22f)) continue;
        outTransforms.push_back(cr.rootTransform());
    }
}

void GameWorld::gatherCreatureSkinnedTransforms(std::vector<CreatureRenderInstance>& outInstances,
                                                const Frustum* frustum,
                                                bool occludeWalls) const {
    outInstances.clear();
    outInstances.reserve(creatures.size());
    bool crossSlab = !occludeWalls || canSeeAcrossBiomeSlab();
    bool camUpper = (player.eyePosition().y > 0.25f);

    for (const auto& cr : creatures) {
        if (cr.harvested || cr.state == RatState::InsideBurrow) continue;
        if (!crossSlab && ((cr.pos.y > 0.25f) != camUpper)) continue;
        Vec3 sphereCenter{cr.pos.x, cr.pos.y + 0.24f, cr.pos.z};
        if (frustum && !frustum->intersectsSphere(sphereCenter, 0.80f)) continue;
        if (occludeWalls && !isEntityVisibleToPlayer(sphereCenter, 0.45f, 0.22f)) continue;
        CreatureRenderInstance inst;
        cr.computeBoneMatrices(inst.bones, &map.ratBurrows);
        inst.tint = {1.0f, 1.0f, 1.0f};
        outInstances.push_back(inst);
    }
}

BackpackRenderState GameWorld::gatherBackpackState() const {
    BackpackRenderState bs;
    bs.visible = (backpackMode == BackpackMode::InHands ||
                  backpackMode == BackpackMode::OnGround ||
                  (backpackMode == BackpackMode::OnBack && isThirdPersonViewActive()));
    if (bs.visible) {
        bs.worldMatrix = backpackWorldMatrix();
        bs.hoveredItemId = hoveredBackpackItemId;
        bs.hoveredBlocked = hoveredBackpackBlocked;
        bs.backpack = &backpack;
    }
    return bs;
}

namespace {

float wrapAnglePi(float a) {
    while (a > PI) a -= 2.0f * PI;
    while (a < -PI) a += 2.0f * PI;
    return a;
}

// Rest-pose joint pivots of assets/models/player_explorer.obj (+X left, +Y up, +Z forward)
static const Vec3 PLAYER_REST_PELVIS{0.0f, 0.920f, 0.0f};
static const Vec3 PLAYER_REST_WAIST {0.0f, 1.000f, 0.0f};
static const Vec3 PLAYER_REST_NECK  {0.0f, 1.470f, 0.0f};
static const Vec3 PLAYER_REST_SHOULDER[2] = {{ 0.200f, 1.380f, 0.0f}, {-0.200f, 1.380f, 0.0f}};
static const Vec3 PLAYER_REST_ELBOW[2]    = {{ 0.215f, 1.100f, 0.0f}, {-0.215f, 1.100f, 0.0f}};
static const Vec3 PLAYER_REST_WRIST[2]    = {{ 0.215f, 0.815f, 0.008f}, {-0.215f, 0.815f, 0.008f}};
static const Vec3 PLAYER_REST_HIP[2]      = {{ 0.095f, 0.880f, 0.0f}, {-0.095f, 0.880f, 0.0f}};
static const Vec3 PLAYER_REST_KNEE[2]     = {{ 0.095f, 0.480f, 0.005f}, {-0.095f, 0.480f, 0.005f}};
static const Vec3 PLAYER_REST_ANKLE[2]    = {{ 0.095f, 0.120f, 0.0f}, {-0.095f, 0.120f, 0.0f}};

// Exact 3D Pole-Vector 2-Bone Analytical IK producing orthonormal SO(3) skinning matrices
void solveTwoBoneLimbIK(const Vec3& r0, const Vec3& r1, const Vec3& r2,
                        const Vec3& w0, const Vec3& w2Target,
                        const Vec3& poleDirWorld, const Vec3& twistLeftWorld,
                        Mat4& outUpper, Mat4& outLower, Vec3* outSolvedEnd = nullptr) {
    const float l1 = std::max(length(r1 - r0), 1e-4f);
    const float l2 = std::max(length(r2 - r1), 1e-4f);

    Vec3 toTarget = w2Target - w0;
    float rawDist = length(toTarget);
    float minReach = std::abs(l1 - l2) + 0.02f;
    float maxReach = (l1 + l2) * 0.996f;
    float d = clampf(rawDist, minReach, maxReach);
    Vec3 dir = (rawDist > 1e-5f) ? (toTarget / rawDist) : Vec3{0.0f, -1.0f, 0.0f};
    Vec3 w2 = w0 + dir * d;
    if (outSolvedEnd) *outSolvedEnd = w2;

    Vec3 bendAxis = poleDirWorld - dir * dot(poleDirWorld, dir);
    if (lengthSq(bendAxis) < 1e-6f) {
        Vec3 alt = (std::abs(dir.y) < 0.9f) ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
        bendAxis = normalize(cross(dir, alt));
    } else {
        bendAxis = normalize(bendAxis);
    }

    float cosA = clampf((l1 * l1 + d * d - l2 * l2) / (2.0f * l1 * d), -1.0f, 1.0f);
    float sinA = std::sqrt(std::max(0.0f, 1.0f - cosA * cosA));
    Vec3 w1 = w0 + dir * (l1 * cosA) + bendAxis * (l1 * sinA);

    auto buildSegmentSkin = [&](const Vec3& ra, const Vec3& rb,
                                const Vec3& wa, const Vec3& wb) -> Mat4 {
        Vec3 yRest = normalize(rb - ra);
        Vec3 xRest = Vec3{1.0f, 0.0f, 0.0f} - yRest * yRest.x;
        xRest = (lengthSq(xRest) > 1e-6f) ? normalize(xRest) : Vec3{1.0f, 0.0f, 0.0f};
        Vec3 zRest = cross(xRest, yRest);

        Mat4 rRestT = Mat4::identity();
        rRestT.m[0] = xRest.x; rRestT.m[4] = xRest.y; rRestT.m[8]  = xRest.z;
        rRestT.m[1] = yRest.x; rRestT.m[5] = yRest.y; rRestT.m[9]  = yRest.z;
        rRestT.m[2] = zRest.x; rRestT.m[6] = zRest.y; rRestT.m[10] = zRest.z;

        Vec3 yWorld = normalize(wb - wa);
        Vec3 xWorld = twistLeftWorld - yWorld * dot(twistLeftWorld, yWorld);
        if (lengthSq(xWorld) < 1e-5f) {
            xWorld = cross(yWorld, bendAxis);
        }
        xWorld = (lengthSq(xWorld) > 1e-6f) ? normalize(xWorld) : Vec3{1.0f, 0.0f, 0.0f};
        Vec3 zWorld = cross(xWorld, yWorld);

        Mat4 rWorld = makeBasisMat4(xWorld, yWorld, zWorld, wa);
        return rWorld * rRestT * Mat4::translate(-ra);
    };

    outUpper = buildSegmentSkin(r0, r1, w0, w1);
    outLower = buildSegmentSkin(r1, r2, w1, w2);
}

Vec3 computeDoorHandleWorld(const HingeDoor& d) {
    if (d.isHatch) {
        Mat4 pivot = Mat4::translate(d.hingePos) * Mat4::rotateY(d.closedYaw) * Mat4::rotateX(-d.angle);
        return pivot.transformPoint({d.width * 0.5f, 0.02f, d.height - 0.14f});
    }
    float y = d.currentYaw();
    Vec3 leafDir{std::cos(y), 0.0f, -std::sin(y)};
    float handleX = std::max(0.07f, d.width - 0.08f);
    return d.hingePos + leafDir * handleX + Vec3{0.0f, d.height * 0.48f, 0.0f};
}

} // namespace

void GameWorld::updatePlayerAnimation(float dt, const Vec3& prevPlayerPos, bool landedHard) {
    auto yawToFwd = [](float y) -> Vec3 { return {std::sin(y), 0.0f, -std::cos(y)}; };
    auto yawToLeft = [](float y) -> Vec3 { return {-std::cos(y), 0.0f, -std::sin(y)}; };

    if (!playerAnim.initialized ||
        lengthSq(playerAnim.feet[0].worldPos - player.position) > 4.5f) {
        playerAnim.bodyYaw = player.yaw;
        Vec3 left0 = yawToLeft(playerAnim.bodyYaw);
        for (int i = 0; i < 2; ++i) {
            float side = (i == 0) ? 1.0f : -1.0f;
            playerAnim.feet[i].worldPos = player.position + left0 * (side * 0.095f);
            playerAnim.feet[i].startPos = playerAnim.feet[i].worldPos;
            playerAnim.feet[i].targetPos = playerAnim.feet[i].worldPos;
            playerAnim.feet[i].stepping = false;
            playerAnim.feet[i].stepT = 0.0f;
            playerAnim.feet[i].initialized = true;
        }
        playerAnim.crouchBlend = clampf((cfg::PLAYER_EYE_Y - player.currentEyeY) /
                                        std::max(0.01f, cfg::PLAYER_EYE_Y - cfg::PLAYER_CROUCH_EYE_Y),
                                        0.0f, 1.0f);
        playerAnim.initialized = true;
    }

    playerAnim.animTime += dt;
    Vec3 disp = player.position - prevPlayerPos;
    float speedXZ = (dt > 1e-5f) ? (std::hypot(disp.x, disp.z) / dt) : std::hypot(player.velocity.x, player.velocity.z);
    playerAnim.speedXZ = speedXZ;

    // 1. Classify locomotion state
    if (player.onLadder && !godNoclip) {
        playerAnim.mode = PlayerAnimLocomotion::ClimbLadder;
    } else if (!player.grounded && !godNoclip) {
        playerAnim.mode = PlayerAnimLocomotion::Airborne;
    } else if (player.crouched) {
        playerAnim.mode = (speedXZ > 0.22f) ? PlayerAnimLocomotion::CrouchWalk : PlayerAnimLocomotion::Crouch;
    } else if (speedXZ > settings.moveSpeed * 1.14f) {
        playerAnim.mode = PlayerAnimLocomotion::Sprint;
    } else if (speedXZ > 0.22f) {
        playerAnim.mode = PlayerAnimLocomotion::Walk;
    } else {
        playerAnim.mode = PlayerAnimLocomotion::Idle;
    }

    // 2. Smooth bodyYaw tracking + turn-in-place threshold
    float yawErr = wrapAnglePi(player.yaw - playerAnim.bodyYaw);
    bool upperAction = (speedXZ > 0.18f || player.onLadder || hasHeldItem ||
                        grabbedDoorIdx >= 0 || backpackMode == BackpackMode::InHands ||
                        std::abs(player.leanAmount) > 0.05f);
    bool turningInPlace = false;
    if (upperAction) {
        playerAnim.bodyYaw = wrapAnglePi(playerAnim.bodyYaw + yawErr * std::min(1.0f, dt * 14.0f));
    } else if (std::abs(yawErr) > 0.46f) {
        turningInPlace = true;
        float targetBodyYaw = wrapAnglePi(player.yaw - (yawErr > 0.0f ? 0.20f : -0.20f));
        float stepDiff = wrapAnglePi(targetBodyYaw - playerAnim.bodyYaw);
        playerAnim.bodyYaw = wrapAnglePi(playerAnim.bodyYaw + stepDiff * std::min(1.0f, dt * 9.0f));
    }

    Vec3 bodyFwd = yawToFwd(playerAnim.bodyYaw);
    Vec3 bodyLeft = yawToLeft(playerAnim.bodyYaw);

    // 3. Smooth crouch blend & directional athletic lean
    playerAnim.crouchBlend = clampf((cfg::PLAYER_EYE_Y - player.currentEyeY) /
                                    std::max(0.01f, cfg::PLAYER_EYE_Y - cfg::PLAYER_CROUCH_EYE_Y),
                                    0.0f, 1.0f);

    Vec3 velXZ = (dt > 1e-5f) ? Vec3{disp.x / dt, 0.0f, disp.z / dt} : Vec3{player.velocity.x, 0.0f, player.velocity.z};
    float fwdSpeed = dot(velXZ, bodyFwd);
    float leftSpeed = dot(velXZ, bodyLeft);
    float targetMovePitch = clampf(fwdSpeed * 0.032f, -0.14f, 0.24f);
    float targetMoveRoll = clampf(-leftSpeed * 0.022f, -0.11f, 0.11f);
    if (!player.grounded || player.onLadder) {
        targetMovePitch *= 0.35f;
        targetMoveRoll = 0.0f;
    }
    playerAnim.movePitch += (targetMovePitch - playerAnim.movePitch) * std::min(1.0f, dt * 10.0f);
    playerAnim.moveRoll  += (targetMoveRoll - playerAnim.moveRoll) * std::min(1.0f, dt * 10.0f);

    // 4. Rain World-style world-space foot stepping / airborne tuck / ladder rungs
    if (player.onLadder && !godNoclip) {
        playerAnim.climbPhase += disp.y * 5.2f;
        for (int i = 0; i < 2; ++i) {
            float side = (i == 0) ? 1.0f : -1.0f;
            float ph = playerAnim.climbPhase + (i == 0 ? 0.0f : PI);
            float rungY = 0.10f + 0.14f * std::sin(ph);
            float rungZ = 0.16f + 0.04f * std::max(0.0f, std::cos(ph));
            playerAnim.feet[i].stepping = false;
            playerAnim.feet[i].worldPos = player.position + bodyLeft * (side * 0.10f)
                                        + bodyFwd * rungZ + Vec3{0.0f, rungY, 0.0f};
        }
    } else if (!player.grounded || godNoclip) {
        float vyFactor = clampf(player.velocity.y / 6.8f, -1.0f, 1.0f);
        for (int i = 0; i < 2; ++i) {
            float side = (i == 0) ? 1.0f : -1.0f;
            float liftY = (i == 0) ? (0.10f + 0.04f * std::max(0.0f, vyFactor))
                                   : (0.04f + 0.05f * std::max(0.0f, -vyFactor));
            float fwdOff = (i == 0) ? 0.08f : -0.07f;
            Vec3 airFoot = player.position + bodyLeft * (side * 0.10f)
                         + bodyFwd * fwdOff + Vec3{0.0f, liftY, 0.0f};
            playerAnim.feet[i].stepping = false;
            playerAnim.feet[i].stepT = 0.0f;
            playerAnim.feet[i].worldPos += (airFoot - playerAnim.feet[i].worldPos) * std::min(1.0f, dt * 14.0f);
        }
    } else {
        float cadence = (playerAnim.mode == PlayerAnimLocomotion::Sprint) ? 13.5f
                      : (player.crouched ? 7.2f : 9.6f);
        if (speedXZ > 0.15f) {
            playerAnim.gaitPhase += dt * cadence * clampf(speedXZ / std::max(1.0f, settings.moveSpeed), 0.45f, 1.65f);
        }

        const float stepDur = player.crouched
                                  ? 0.22f
                                  : clampf(0.27f / std::max(1.0f, speedXZ * 0.42f), 0.10f, 0.22f);
        const float liftH   = (playerAnim.mode == PlayerAnimLocomotion::Sprint) ? 0.15f
                            : (player.crouched ? 0.055f : 0.095f);
        const float trigDist = (playerAnim.mode == PlayerAnimLocomotion::Sprint) ? 0.42f
                             : (player.crouched ? 0.24f : (speedXZ > 0.18f ? 0.30f : (turningInPlace ? 0.11f : 0.18f)));
        const float leadT   = (playerAnim.mode == PlayerAnimLocomotion::Sprint) ? 0.12f : 0.14f;

        for (int pass = 0; pass < 2; ++pass) {
            int i = (pass == 0) ? 1 : 0; // Right foot checked first for immediate responsive start
            float side = (i == 0) ? 1.0f : -1.0f;
            Vec3 ideal = player.position + bodyLeft * (side * 0.098f);
            ideal.y = player.position.y;

            if (playerAnim.feet[i].stepping) {
                playerAnim.feet[i].stepT += dt / std::max(0.05f, playerAnim.feet[i].stepDuration);
                // Keep target tracking current floor height on stairs/steps
                playerAnim.feet[i].targetPos.y = player.position.y;
                if (playerAnim.feet[i].stepT >= 1.0f) {
                    playerAnim.feet[i].stepT = 0.0f;
                    playerAnim.feet[i].stepping = false;
                    playerAnim.feet[i].worldPos = playerAnim.feet[i].targetPos;
                } else {
                    float t = playerAnim.feet[i].stepT;
                    float s = t * t * (3.0f - 2.0f * t);
                    Vec3 cur = playerAnim.feet[i].startPos + (playerAnim.feet[i].targetPos - playerAnim.feet[i].startPos) * s;
                    cur.y += std::sin(t * PI) * liftH;
                    playerAnim.feet[i].worldPos = cur;
                }
            } else {
                // Keep planted boot glued to current floor elevation when stepping onto stairs
                playerAnim.feet[i].worldPos.y += (player.position.y - playerAnim.feet[i].worldPos.y) * std::min(1.0f, dt * 22.0f);
                float dx = ideal.x - playerAnim.feet[i].worldPos.x;
                float dz = ideal.z - playerAnim.feet[i].worldPos.z;
                float errDist = std::hypot(dx, dz);
                bool otherStepping = playerAnim.feet[1 - i].stepping;
                if (errDist > trigDist && (!otherStepping || errDist > 1.15f)) {
                    Vec3 lead = velXZ * leadT;
                    float leadLen = length(lead);
                    if (leadLen > 0.44f) lead = lead * (0.44f / leadLen);
                    playerAnim.feet[i].startPos = playerAnim.feet[i].worldPos;
                    playerAnim.feet[i].targetPos = ideal + lead;
                    playerAnim.feet[i].targetPos.y = player.position.y;
                    playerAnim.feet[i].stepDuration = stepDur;
                    playerAnim.feet[i].stepT = 0.0f;
                    playerAnim.feet[i].stepping = true;
                }
            }
        }
    }

    // 5. Pelvis spring-damper vertical bounce & landing absorption
    if (landedHard) {
        playerAnim.pelvisVelY -= clampf((-prevPlayerVelY) * 0.22f, 0.45f, 2.25f);
    }
    float targetBob = 0.0f;
    if (player.grounded && !player.onLadder && speedXZ > 0.20f) {
        float amp = (playerAnim.mode == PlayerAnimLocomotion::Sprint) ? 0.032f
                  : (player.crouched ? 0.012f : 0.020f);
        targetBob = -amp * std::cos(playerAnim.gaitPhase * 2.0f);
    } else if (player.grounded) {
        targetBob = 0.005f * std::sin(playerAnim.animTime * 1.9f);
    }
    playerAnim.pelvisVelY += ((targetBob - playerAnim.pelvisOffsetY) * 95.0f - playerAnim.pelvisVelY * 14.0f) * dt;
    playerAnim.pelvisOffsetY = clampf(playerAnim.pelvisOffsetY + playerAnim.pelvisVelY * dt, -0.22f, 0.12f);

    // 6. Upper-body & Hand 2-Bone IK targets (held items, backpack, ladder rungs, door handles, minigames)
    playerAnim.handIkActive[0] = false;
    playerAnim.handIkActive[1] = false;

    if (player.onLadder && !godNoclip) {
        for (int i = 0; i < 2; ++i) {
            float side = (i == 0) ? 1.0f : -1.0f;
            float ph = playerAnim.climbPhase + (i == 0 ? PI : 0.0f); // Contra-lateral to feet!
            playerAnim.handIkActive[i] = true;
            playerAnim.handWorldPos[i] = player.position
                                       + bodyLeft * (side * 0.15f)
                                       + bodyFwd * (0.28f - 0.04f * std::max(0.0f, std::sin(ph)))
                                       + Vec3{0.0f, 1.30f + 0.17f * std::sin(ph), 0.0f};
        }
    } else if (backpackMode == BackpackMode::InHands) {
        Mat4 bpM = backpackWorldMatrix();
        constexpr float W = Backpack3D::DIM_X * Backpack3D::CELL_SIZE;
        constexpr float H = Backpack3D::DIM_Y * Backpack3D::CELL_SIZE;
        constexpr float D = Backpack3D::DIM_Z * Backpack3D::CELL_SIZE;
        playerAnim.handIkActive[0] = true;
        playerAnim.handWorldPos[0] = bpM.transformPoint({0.0f, H * 0.42f, D * 0.55f});
        playerAnim.handIkActive[1] = true;
        playerAnim.handWorldPos[1] = bpM.transformPoint({W, H * 0.42f, D * 0.55f});
    } else if (lockpick.active && lockpick.hasWorldPos) {
        Vec3 lp = lockpick.lockWorldPos;
        playerAnim.handIkActive[0] = true;
        playerAnim.handWorldPos[0] = lp + bodyLeft * 0.07f - Vec3{0.0f, 0.04f, 0.0f};
        playerAnim.handIkActive[1] = true;
        playerAnim.handWorldPos[1] = lp - bodyLeft * 0.07f - Vec3{0.0f, 0.02f, 0.0f};
    } else if (mossMinigame.active && mossMinigame.hasWorldPos) {
        playerAnim.handIkActive[1] = true;
        float scrapeOsc = mossMinigame.scrapingHeld ? std::sin(playerAnim.animTime * 22.0f) * 0.05f : 0.0f;
        playerAnim.handWorldPos[1] = mossMinigame.patchWorldPos + mossMinigame.patchNormal * 0.10f
                                   + Vec3{0.0f, scrapeOsc, 0.0f};
    } else {
        if (hasHeldItem) {
            Mat4 hm = heldItemWorldMatrix();
            Vec3 gripLocal{0.0f, -0.02f, 0.0f};
            switch (heldItemType) {
                case ItemType::Flashlight:
                    gripLocal = {0.0f, -0.015f, -0.035f};
                    break;
                case ItemType::Water:
                    gripLocal = {0.032f, -0.020f, 0.0f};
                    if (consumeLmbHeld && consumeOpenProgress > 0.02f && consumeOpenProgress < 0.82f) {
                        playerAnim.handIkActive[0] = true;
                        playerAnim.handWorldPos[0] = hm.transformPoint({-0.02f, 0.075f, 0.0f});
                    }
                    break;
                case ItemType::Food:
                    gripLocal = {0.018f, -0.015f, -0.028f};
                    if (consumeLmbHeld && consumeOpenProgress > 0.02f && consumeOpenProgress < 0.82f) {
                        playerAnim.handIkActive[0] = true;
                        playerAnim.handWorldPos[0] = hm.transformPoint({-0.025f, 0.01f, 0.02f});
                    }
                    break;
                case ItemType::Knife:
                    gripLocal = {0.0f, -0.085f, 0.0f};
                    break;
                case ItemType::Broom:
                case ItemType::Mop:
                case ItemType::Stick:
                case ItemType::Spear:
                    gripLocal = {0.0f, -0.08f, 0.0f};
                    if (grabbedDoorIdx < 0) {
                        playerAnim.handIkActive[0] = true;
                        playerAnim.handWorldPos[0] = hm.transformPoint({0.0f, -0.28f, 0.0f});
                    }
                    break;
                default:
                    gripLocal = {0.0f, -0.02f, 0.0f};
                    break;
            }
            playerAnim.handIkActive[1] = true;
            playerAnim.handWorldPos[1] = hm.transformPoint(gripLocal);
        }

        if (grabbedDoorIdx >= 0 && grabbedDoorIdx < static_cast<int>(doors.size())) {
            Vec3 handleW = computeDoorHandleWorld(doors[grabbedDoorIdx]);
            int doorHand = hasHeldItem ? 0 : 1;
            playerAnim.handIkActive[doorHand] = true;
            playerAnim.handWorldPos[doorHand] = handleW;
        }
    }
}

void GameWorld::computePlayerBones(std::array<Mat4, PLAYER_BONE_COUNT>& outBones,
                                   bool firstPersonView) const {
    float bYaw = playerAnim.initialized ? playerAnim.bodyYaw : player.yaw;
    Vec3 bodyFwd{std::sin(bYaw), 0.0f, -std::cos(bYaw)};
    Vec3 bodyLeft{-std::cos(bYaw), 0.0f, -std::sin(bYaw)};
    Vec3 bodyRight = -bodyLeft;
    Vec3 worldUp{0.0f, 1.0f, 0.0f};

    float crouchB = playerAnim.initialized
                        ? playerAnim.crouchBlend
                        : clampf((cfg::PLAYER_EYE_Y - player.currentEyeY) /
                                 std::max(0.01f, cfg::PLAYER_EYE_Y - cfg::PLAYER_CROUCH_EYE_Y),
                                 0.0f, 1.0f);

    float crouchDrop = crouchB * 0.42f;
    float pelvisBob  = playerAnim.pelvisOffsetY;
    float hipSwayRoll = (player.grounded && !player.onLadder && playerAnim.speedXZ > 0.25f)
                            ? (std::sin(playerAnim.gaitPhase) * 0.045f)
                            : 0.0f;

    // Retract trunk slightly backward in 1st-person view so looking straight down (-89 deg)
    // shows jacket, harness, belt, knees & boots clearly without ever clipping near-plane!
    float fpBackShift = firstPersonView ? (0.14f + crouchB * 0.04f) : 0.0f;
    // Gentle pelvis hip-lean from planted ankles (<= 11cm) while Spine rotates cleanly at R_WAIST (0mm waist tear!)
    Vec3 hipPeekShift = player.rightDir() * (player.currentLeanOffset * 0.22f);
    Vec3 rootPos = player.position - bodyFwd * fpBackShift + hipPeekShift + Vec3{0.0f, pelvisBob - crouchDrop, 0.0f};

    float effectiveLean = clampf(player.currentLeanOffset / std::max(0.05f, cfg::PLAYER_LEAN_MAX_OFFSET), -1.0f, 1.0f);
    float hipPeekRoll = effectiveLean * 0.18f;

    // 0: Pelvis
    Mat4 rootM = Mat4::translate(rootPos) * Mat4::rotateY(PI - bYaw);
    outBones[0] = rootM
                * Mat4::translate(PLAYER_REST_PELVIS)
                * Mat4::rotateZ(hipSwayRoll + hipPeekRoll)
                * Mat4::translate(-PLAYER_REST_PELVIS);

    // 1: Torso (crouch counter-lean + sprint lean + Q/E corner peek spine bend + breathing + melee twist)
    float breathePitch = 0.012f * std::sin(playerAnim.animTime * 1.9f);
    float aimTorsoPitch = (!firstPersonView && (hasHeldItem || backpackMode == BackpackMode::InHands))
                              ? clampf(-player.pitch * 0.28f, -0.25f, 0.30f)
                              : 0.0f;
    float torsoPitch = crouchB * (firstPersonView ? 0.14f : 0.28f)
                     + playerAnim.movePitch * (firstPersonView ? 0.45f : 1.0f)
                     + breathePitch + aimTorsoPitch;
    float meleeTwist = (meleeSwingTimer > 0.0f)
                           ? (std::sin((meleeSwingTimer / 0.28f) * PI) * 0.34f)
                           : 0.0f;
    float spinePeekRoll = effectiveLean * 0.24f + playerAnim.moveRoll;

    outBones[1] = outBones[0]
                * Mat4::translate(PLAYER_REST_WAIST)
                * Mat4::rotateZ(spinePeekRoll - hipSwayRoll)
                * Mat4::rotateY(meleeTwist - wrapAnglePi(player.yaw - bYaw) * 0.32f)
                * Mat4::rotateX(torsoPitch)
                * Mat4::translate(-PLAYER_REST_WAIST);

    // 2: Head (hidden via zero-scale degenerate triangles in 1st-person; full look tracking in 3rd-person!)
    if (firstPersonView) {
        outBones[2] = outBones[1]
                    * Mat4::translate(PLAYER_REST_NECK)
                    * Mat4::scale({0.0f, 0.0f, 0.0f})
                    * Mat4::translate(-PLAYER_REST_NECK);
    } else {
        float relHeadYaw = clampf(wrapAnglePi(player.yaw - bYaw) * 0.68f, -1.05f, 1.05f);
        float relHeadPitch = clampf(-player.pitch - torsoPitch * 0.65f, -0.78f, 0.78f);
        outBones[2] = outBones[1]
                    * Mat4::translate(PLAYER_REST_NECK)
                    * Mat4::rotateY(-relHeadYaw)
                    * Mat4::rotateX(relHeadPitch)
                    * Mat4::translate(-PLAYER_REST_NECK);
    }

    // 3..6: Left (3,4) & Right (5,6) Arms via 3D Pole-Vector 2-Bone IK
    Vec3 camEye = player.eyePosition();
    Vec3 camFwd = player.forwardDir();
    Vec3 camRight = player.rightDir();
    Vec3 camUp = normalize(cross(camRight, camFwd));

    for (int s = 0; s < 2; ++s) {
        float side = (s == 0) ? 1.0f : -1.0f; // +1 = Left, -1 = Right
        Vec3 wShoulder = outBones[1].transformPoint(PLAYER_REST_SHOULDER[s]);
        Vec3 wWristTarget{};
        Vec3 elbowPole = normalize(-bodyFwd * 0.78f - worldUp * 0.55f + bodyLeft * (side * 0.48f));
        Vec3 twistLeft = bodyLeft;

        if (playerAnim.handIkActive[s]) {
            wWristTarget = playerAnim.handWorldPos[s];
            if (firstPersonView) {
                // Keep 1st-person active shoulder coupled to gaze pitch so hands stay locked onto held items
                // across the entire [-89, +89] pitch range without over-stretching!
                Vec3 fpShoulder = camEye - camUp * 0.21f - camFwd * 0.07f - camRight * (side * 0.21f);
                wShoulder = fpShoulder;
                elbowPole = normalize(-camFwd * 0.72f - camUp * 0.62f - camRight * (side * 0.45f));
                twistLeft = -camRight;
            }
        } else {
            // Procedural locomotion arm swing / sprint pump / crouch stealth guard / airborne balance
            float swing = 0.0f;
            float liftY = 0.015f * std::sin(playerAnim.animTime * 1.9f + side);
            float outX  = side * (0.225f + crouchB * 0.025f);
            float fwdZ  = 0.045f + crouchB * 0.095f;

            if (playerAnim.mode == PlayerAnimLocomotion::Sprint) {
                swing = std::sin(playerAnim.gaitPhase + (s == 0 ? PI : 0.0f));
                fwdZ  = 0.13f + 0.22f * swing;
                liftY = 0.15f + 0.09f * std::abs(swing);
                outX  = side * 0.235f;
            } else if (playerAnim.mode == PlayerAnimLocomotion::Walk ||
                       playerAnim.mode == PlayerAnimLocomotion::CrouchWalk) {
                swing = std::sin(playerAnim.gaitPhase + (s == 0 ? PI : 0.0f));
                float amp = player.crouched ? 0.10f : 0.16f;
                fwdZ  = (player.crouched ? 0.11f : 0.05f) + amp * swing;
                liftY = (player.crouched ? 0.09f : 0.03f) + 0.04f * std::abs(swing);
            } else if (playerAnim.mode == PlayerAnimLocomotion::Airborne) {
                fwdZ  = 0.12f;
                liftY = 0.18f;
                outX  = side * 0.285f;
            } else if (player.crouched) {
                fwdZ  = 0.12f;
                liftY = 0.08f;
            }
            wWristTarget = outBones[1].transformPoint({outX, 0.815f + liftY, fwdZ});
        }

        solveTwoBoneLimbIK(PLAYER_REST_SHOULDER[s], PLAYER_REST_ELBOW[s], PLAYER_REST_WRIST[s],
                           wShoulder, wWristTarget, elbowPole, twistLeft,
                           outBones[3 + s * 2], outBones[4 + s * 2]);
    }

    // 7..12: Left (7,8,9) & Right (10,11,12) Legs & Heavy Boots via 3D Pole-Vector 2-Bone IK
    for (int s = 0; s < 2; ++s) {
        float side = (s == 0) ? 1.0f : -1.0f;
        Vec3 wHip = outBones[0].transformPoint(PLAYER_REST_HIP[s]);
        Vec3 footGround = playerAnim.initialized
                              ? playerAnim.feet[s].worldPos
                              : (player.position + bodyLeft * (side * 0.095f));
        Vec3 wAnkleTarget = footGround + Vec3{0.0f, PLAYER_REST_ANKLE[s].y, 0.0f};
        Vec3 kneePole = normalize(bodyFwd + bodyLeft * (side * 0.08f));

        Vec3 solvedAnkle{};
        solveTwoBoneLimbIK(PLAYER_REST_HIP[s], PLAYER_REST_KNEE[s], PLAYER_REST_ANKLE[s],
                           wHip, wAnkleTarget, kneePole, bodyLeft,
                           outBones[7 + s * 3], outBones[8 + s * 3], &solvedAnkle);

        // 9 / 12: Boot stays flat on the floor when planted; pitches heel-to-toe during swing arc!
        float footPitch = 0.0f;
        if (playerAnim.initialized && playerAnim.feet[s].stepping) {
            footPitch = -0.26f * std::sin(playerAnim.feet[s].stepT * PI);
        } else if (!player.grounded && !player.onLadder) {
            footPitch = 0.22f;
        }
        Mat4 footWorld = Mat4::translate(solvedAnkle)
                       * Mat4::rotateY(PI - bYaw)
                       * Mat4::rotateX(footPitch)
                       * Mat4::translate(-PLAYER_REST_ANKLE[s]);
        outBones[9 + s * 3] = footWorld;
    }

    (void)bodyRight;
}

bool GameWorld::gatherPlayerSkinnedTransform(PlayerRenderInstance& outInstance,
                                             bool firstPersonView) const {
    computePlayerBones(outInstance.bones, firstPersonView);
    if (damageFlash > 0.15f) {
        float f = clampf(damageFlash, 0.0f, 1.0f);
        outInstance.tint = {1.0f + 0.45f * f, 1.0f - 0.30f * f, 1.0f - 0.30f * f};
    } else {
        outInstance.tint = {1.0f, 1.0f, 1.0f};
    }
    return true;
}

bool GameWorld::isThirdPersonViewActive() const {
    return settings.thirdPersonCamera &&
           backpackMode != BackpackMode::InHands &&
           !draggingItem &&
           !lockpick.active &&
           !mossMinigame.active;
}

Vec3 GameWorld::renderCameraPos() const {
    Vec3 eye = player.eyePosition();
    if (!isThirdPersonViewActive()) return eye;

    Vec3 fwd = player.forwardDir();
    Vec3 right = player.rightDir();
    Vec3 anchor = eye + Vec3{0.0f, 0.14f, 0.0f} + right * 0.24f;

    // Clamp anchor against walls first so shoulder offset never pokes into side walls
    float anchorRay = raycastWorld(eye, normalize(anchor - eye), length(anchor - eye) + 0.16f);
    float anchorLen = length(anchor - eye);
    if (anchorRay < anchorLen + 0.14f) {
        float safeA = std::max(0.0f, anchorRay - 0.15f);
        anchor = eye + normalize(anchor - eye) * safeA;
    }

    Vec3 backDir = -fwd;
    float desiredDist = clampf(settings.thirdPersonDistance, 0.8f, 6.0f);
    float hitT = raycastWorld(anchor, backDir, desiredDist + 0.24f);

    // Also clamp against closed non-hatch doors so camera never slips behind a closed steel door
    for (const auto& d : doors) {
        if (d.isHatch || d.isCabinet || d.angle > 0.35f) continue;
        float dtHit = 0.0f;
        if (rayIntersectAABB(anchor, backDir, d.worldBounds(), desiredDist + 0.24f, dtHit)) {
            hitT = std::min(hitT, dtHit);
        }
    }

    float safeDist = std::clamp(hitT - 0.22f, 0.28f, desiredDist);
    return anchor + backDir * safeDist;
}

Mat4 GameWorld::renderViewMatrix() const {
    if (!isThirdPersonViewActive()) {
        return player.viewMatrix();
    }
    Vec3 camPos = renderCameraPos();
    Vec3 eye = player.eyePosition();
    Vec3 fwd = player.forwardDir();
    float aimHit = raycastWorld(eye, fwd, 18.0f);
    float focusDist = std::max(2.2f, aimHit);
    Vec3 target = eye + fwd * focusDist;
    return Mat4::lookAt(camPos, target, {0.0f, 1.0f, 0.0f});
}

Vec3 GameWorld::flashlightWorldOrigin() const {
    if (hasHeldItem && heldItemType == ItemType::Flashlight) {
        return heldItemWorldMatrix().transformPoint({0.0f, 0.0f, 0.08f});
    }
    return player.eyePosition();
}

void GameWorld::gatherRobotLights(std::vector<PointLight3D>& out) const {
    for (const auto& e : enemies) {
        if (!e.alive) continue;
        PointLight3D pl;
        pl.pos = {
            e.pos.x + std::sin(e.yaw) * 0.30f,
            e.pos.y + 2.28f,
            e.pos.z + std::cos(e.yaw) * 0.30f
        };
        pl.color = e.alerted
                       ? Vec3{settings.robotAlertLedColorR, settings.robotAlertLedColorG, settings.robotAlertLedColorB}
                       : Vec3{settings.robotLedColorR, settings.robotLedColorG, settings.robotLedColorB};
        pl.radius = e.alerted ? settings.robotAlertLedRadius : settings.robotLedRadius;
        pl.intensity = e.alerted ? settings.robotAlertLedIntensity : settings.robotLedIntensity;
        out.push_back(pl);
    }
}

} // namespace mega
