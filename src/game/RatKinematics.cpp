#include "game/GameWorld.hpp"
#include <algorithm>
#include <cmath>

namespace mega {

namespace {

// Rest-pose anatomical landmarks of assets/models/horned_rat.obj (+Z forward, +X left, +Y up)
const Vec3 RAT_REST_MARKERS[RAT_MARKER_COUNT] = {
    {0.0f, 0.230f,  0.180f}, // 0: Head
    {0.0f, 0.170f,  0.070f}, // 1: Chest
    {0.0f, 0.170f, -0.110f}, // 2: Pelvis
    {0.0f, 0.080f, -0.340f}, // 3: TailMid
    {0.0f, 0.360f, -0.520f}  // 4: TailTip
};

constexpr float RAT_MARKER_RADII[RAT_MARKER_COUNT] = {
    0.075f, 0.095f, 0.095f, 0.050f, 0.040f
};

// Rest-pose shoulder/hip roots and paw soles for 0=FL, 1=FR, 2=HL, 3=HR
const Vec3 RAT_REST_LIMB_ROOT[4] = {
    { 0.050f, 0.175f,  0.088f}, // FL shoulder
    {-0.050f, 0.175f,  0.088f}, // FR shoulder (exact mirror of FL)
    { 0.066f, 0.172f, -0.115f}, // HL hip
    {-0.066f, 0.172f, -0.105f}  // HR hip
};

const Vec3 RAT_REST_PAW[4] = {
    { 0.042f, 0.005f,  0.138f}, // FL paw
    {-0.042f, 0.005f,  0.138f}, // FR paw (exact mirror of FL, flat on floor)
    { 0.056f, 0.006f, -0.095f}, // HL paw
    {-0.056f, 0.006f, -0.080f}  // HR paw
};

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
    Mat4 R = Mat4::fromColumns(L * uniformScale, U * uniformScale, F * uniformScale, worldPivot);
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

    Mat4 rWorldScaled = Mat4::fromColumns(xWorld * sRadial, uWorld * sAxial, zWorld * sRadial, worldA);
    return rWorldScaled * rRestT * Mat4::translate(-restA);
}

bool pushOutAABB3D(Vec3& p, Vec3& v, float r, const AABB& box,
                   float restitution, float friction, bool& outOnGround) {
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
    float tailYaw0   = std::clamp(std::atan2(lat0, back0), -0.55f, 0.55f);
    float tailPitch0 = std::clamp(-(std::atan2(up0, back0) - 0.02f) * 0.75f, -0.42f, 0.48f);

    Vec3 dTail1 = mPos[4] - mPos[3];
    float back1 = std::max(0.06f, dot(dTail1, -pelvisFwd));
    float lat1  = dot(dTail1, pelvisLeft);
    float up1   = dot(dTail1, pelvisUp);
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
        Mat4 rWorld = Mat4::fromColumns(xWorld * tuckScale, uWorld * sAxial, zWorld * tuckScale, shoulderWorld);
        outBones[5 + k] = rWorld * rRestT * Mat4::translate(-RAT_REST_LIMB_ROOT[k]);
    }

    // 7..10: Articulated 2-part Hind Legs (7=HL_Thigh, 8=HL_Foot, 9=HR_Thigh, 10=HR_Foot)
    static const Vec3 REST_HIND_HIP[2]   = {{ 0.066f, 0.168f, -0.115f}, {-0.066f, 0.168f, -0.105f}};
    static const Vec3 REST_HIND_ANKLE[2] = {{ 0.060f, 0.020f, -0.148f}, {-0.060f, 0.020f, -0.132f}};
    for (int h = 0; h < 2; ++h) {
        int pawIdx = 2 + h;
        Vec3 hipWorld = outBones[2].transformPoint(REST_HIND_HIP[h]);
        Vec3 pWorld = pawPos[pawIdx];
        Vec3 ankleWorld = pWorld - pelvisFwd * 0.052f + Vec3{0.0f, 0.018f, 0.0f};

        outBones[7 + h * 2] = buildSegmentChainBone(REST_HIND_HIP[h], REST_HIND_ANKLE[h],
                                                    hipWorld, ankleWorld,
                                                    pelvisLeft, 0.78f * tuckScale, 1.22f * tuckScale);

        float airLift = std::clamp((pWorld.y - pos.y) / 0.06f, 0.0f, 1.0f);
        Vec3 footFwd = normalize(pelvisFwd - pelvisUp * (0.32f * airLift));
        outBones[8 + h * 2] = buildOrientedChunkBone(REST_HIND_ANKLE[h], ankleWorld,
                                                     footFwd, pelvisUp, tuckScale);
    }
}

void GameWorld::initRatRagdoll(WorldCreature& cr, const Vec3& impulseDir, float impulseSpeed) {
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
}

void GameWorld::killRatWithRagdoll(WorldCreature& cr, const Vec3& impulseDir,
                                   float horizSpeed, float upLift, float rollMag) {
    cr.hp = 0.0f;
    if (!cr.markersInitialized) cr.initMarkersFromPose();
    cr.state = RatState::Dead;
    cr.ragdoll.active = true;
    cr.ragdoll.settled = false;
    cr.ragdoll.settleTimer = 0.0f;
    Vec3 fwd{std::sin(cr.yaw), 0.0f, std::cos(cr.yaw)};
    static constexpr float IMP_WEIGHT[RAT_MARKER_COUNT] = {1.15f, 1.05f, 0.85f, 0.65f, 0.50f};
    for (int mi = 0; mi < RAT_MARKER_COUNT; ++mi) {
        cr.ragdoll.nodes[mi].pos = cr.markers[mi].pos;
        cr.ragdoll.nodes[mi].radius = RAT_MARKER_RADII[mi];
        cr.ragdoll.nodes[mi].vel = cr.markers[mi].vel
                                 + impulseDir * (horizSpeed * IMP_WEIGHT[mi])
                                 + Vec3{0.0f, upLift * IMP_WEIGHT[mi], 0.0f};
    }
    cr.ragdoll.rollAngle = cr.bodyRoll;
    cr.ragdoll.rollVel = (impulseDir.x * fwd.z - impulseDir.z * fwd.x >= 0.0f) ? rollMag : -rollMag;

    if (cr.hasHomePos) {
        burrowRespawns.push_back({cr.burrowIdx, settings.ratRespawnTime,
                                  cr.homeBurrowPos, true, cr.regX, cr.regZ});
    } else if (cr.burrowIdx >= 0 && cr.burrowIdx < static_cast<int>(map.ratBurrows.size())) {
        const auto& br = map.ratBurrows[cr.burrowIdx];
        burrowRespawns.push_back({cr.burrowIdx, settings.ratRespawnTime,
                                  br.pos, true, br.regX, br.regZ});
    } else if (cr.burrowIdx >= 0) {
        burrowRespawns.push_back({cr.burrowIdx, settings.ratRespawnTime});
    }
    hudNoticeText = "KILLED HORNED RAT";
    hudNoticeTimer = 1.6f;
}

void GameWorld::resolveNodeWorldCollisions(Vec3& p, Vec3& v, float r, float restitution,
                                           float friction, bool& outOnGround, float& outDoorHitSpeed,
                                           bool collideFloorItems) const {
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
}

void GameWorld::updateDeadRatRagdoll(WorldCreature& cr, float dt,
                                     float dxPlayer, float dzPlayer, float distPlayerSq) {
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
}

void GameWorld::updateRatMarkersAndPaws(WorldCreature& cr, float dt,
                                        const Vec3& prevPos, const std::vector<AABB>& localObs) {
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
}

} // namespace mega
