#include "game/SaberStag.hpp"
#include "game/GameWorld.hpp"
#include <algorithm>
#include <cmath>

namespace mega {

namespace {

// Rest-pose anatomical landmarks of assets/models/saber_stag.obj (+Z forward, +X left, +Y up)
const Vec3 STAG_REST_CHEST  = { 0.000f, 0.450f,  0.105f};
const Vec3 STAG_REST_PELVIS = { 0.000f, 0.415f, -0.115f};
const Vec3 STAG_REST_NECK   = { 0.000f, 0.560f,  0.190f};
const Vec3 STAG_REST_TAIL   = { 0.000f, 0.390f, -0.250f};

// 0=FL (+X), 1=FR (-X), 2=HL (+X), 3=HR (-X)
const Vec3 STAG_REST_ROOT[4] = {
    { 0.082f, 0.440f,  0.129f},
    {-0.082f, 0.440f,  0.129f},
    { 0.086f, 0.425f, -0.161f},
    {-0.086f, 0.425f, -0.161f}
};

const Vec3 STAG_REST_MID[4] = {
    { 0.092f, 0.196f,  0.106f},
    {-0.092f, 0.196f,  0.106f},
    { 0.091f, 0.205f, -0.227f},
    {-0.091f, 0.205f, -0.227f}
};

const Vec3 STAG_REST_END[4] = {
    { 0.092f, 0.020f,  0.140f},
    {-0.092f, 0.020f,  0.140f},
    { 0.092f, 0.020f, -0.175f},
    {-0.092f, 0.020f, -0.175f}
};

const Vec3 STAG_RAGDOLL_REST[STAG_RAGDOLL_NODES] = {
    {0.0f, 0.560f,  0.220f}, // 0: Head
    {0.0f, 0.450f,  0.105f}, // 1: Chest
    {0.0f, 0.415f, -0.115f}, // 2: Pelvis
    {0.0f, 0.380f, -0.280f}  // 3: Tail
};

constexpr float STAG_RAGDOLL_RADII[STAG_RAGDOLL_NODES] = {
    0.15f, 0.17f, 0.16f, 0.10f
};

// Pure rigid orthonormal basis mapping rest segment (restA -> restB) onto world segment (worldA -> worldB).
// Guarantees det == +1, zero shear, scale == 1.0, and exact socket continuity at restA -> worldA!
Mat4 buildRigidSegmentBone(const Vec3& restA, const Vec3& restB,
                           const Vec3& worldA, const Vec3& worldB,
                           const Vec3& restPoleDir, const Vec3& worldPoleDir) {
    Vec3 uRest = normalize(restB - restA);
    Vec3 pRest = restPoleDir - uRest * dot(restPoleDir, uRest);
    if (lengthSq(pRest) < 1e-6f) pRest = Vec3{0.0f, 0.0f, -1.0f} - uRest * (-uRest.z);
    Vec3 zRest = normalize(pRest);
    Vec3 xRest = cross(uRest, zRest);

    Mat4 rRestT = Mat4::identity();
    rRestT.m[0] = xRest.x; rRestT.m[4] = xRest.y; rRestT.m[8]  = xRest.z;
    rRestT.m[1] = uRest.x; rRestT.m[5] = uRest.y; rRestT.m[9]  = uRest.z;
    rRestT.m[2] = zRest.x; rRestT.m[6] = zRest.y; rRestT.m[10] = zRest.z;

    Vec3 vWorld = worldB - worldA;
    Vec3 uWorld = (lengthSq(vWorld) > 1e-8f) ? normalize(vWorld) : uRest;
    Vec3 pWorld = worldPoleDir - uWorld * dot(worldPoleDir, uWorld);
    if (lengthSq(pWorld) < 1e-6f) {
        Vec3 fallback = (std::abs(uWorld.x) < 0.9f) ? Vec3{1.0f, 0.0f, 0.0f} : Vec3{0.0f, 1.0f, 0.0f};
        pWorld = fallback - uWorld * dot(fallback, uWorld);
    }
    Vec3 zWorld = normalize(pWorld);
    Vec3 xWorld = cross(uWorld, zWorld);

    Mat4 rWorld = Mat4::fromColumns(xWorld, uWorld, zWorld, worldA);
    return rWorld * rRestT * Mat4::translate(-restA);
}

// Analytical 2-bone law-of-cosines IK solver for a single leg
void solveTwoBoneLegIK(const Vec3& rootPos, const Vec3& targetPos,
                       float len1, float len2, const Vec3& poleHint,
                       Vec3& outMidPos, Vec3& outClampedEndPos) {
    Vec3 toTarget = targetPos - rootPos;
    float rawDist = length(toTarget);
    float minDist = std::max(0.08f, std::abs(len1 - len2) + 0.04f);
    float maxDist = (len1 + len2) * 0.992f;
    float d = clampf(rawDist, minDist, maxDist);
    Vec3 dir = (rawDist > 1e-5f) ? (toTarget / rawDist) : Vec3{0.0f, -1.0f, 0.0f};
    outClampedEndPos = rootPos + dir * d;

    float cosA = clampf((len1 * len1 + d * d - len2 * len2) / (2.0f * len1 * d), -1.0f, 1.0f);
    float sinA = std::sqrt(std::max(0.0f, 1.0f - cosA * cosA));

    Vec3 bendDir = poleHint - dir * dot(poleHint, dir);
    if (lengthSq(bendDir) < 1e-6f) {
        Vec3 fallback = (std::abs(dir.z) < 0.9f) ? Vec3{0.0f, 0.0f, -1.0f} : Vec3{1.0f, 0.0f, 0.0f};
        bendDir = fallback - dir * dot(fallback, dir);
    }
    bendDir = normalize(bendDir);
    outMidPos = rootPos + dir * (len1 * cosA) + bendDir * (len1 * sinA);
}

} // namespace

void SaberStag::initRigFromPose() {
    Vec3 fwd{std::sin(yaw), 0.0f, std::cos(yaw)};
    Vec3 left{std::cos(yaw), 0.0f, -std::sin(yaw)};
    static constexpr float STAGGER_Z[4] = {0.03f, -0.04f, -0.04f, 0.03f};
    for (int k = 0; k < 4; ++k) {
        const Vec3& re = STAG_REST_END[k];
        hooves[k].worldPos = {
            pos.x + left.x * re.x + fwd.x * (re.z + STAGGER_Z[k]),
            pos.y,
            pos.z + left.z * re.x + fwd.z * (re.z + STAGGER_Z[k])
        };
        hooves[k].startPos = hooves[k].worldPos;
        hooves[k].targetPos = hooves[k].worldPos;
        hooves[k].stepping = false;
        hooves[k].stepT = 0.0f;
        hooves[k].initialized = true;
    }
    sleepBlend = (state == StagState::Sleeping) ? 1.0f : 0.0f;
    threatBlend = (state == StagState::ThreatDisplay || state == StagState::FightingStag) ? 1.0f : 0.0f;
    lastProgressPos = pos;
    rigInitialized = true;
}

AABB SaberStag::worldBounds() const {
    if (state == StagState::Dead && ragdoll.active) {
        Vec3 mn{1e9f, 1e9f, 1e9f};
        Vec3 mx{-1e9f, -1e9f, -1e9f};
        for (const auto& n : ragdoll.nodes) {
            float r = n.radius + 0.14f;
            mn.x = std::min(mn.x, n.pos.x - r);
            mn.y = std::min(mn.y, n.pos.y - r);
            mn.z = std::min(mn.z, n.pos.z - r);
            mx.x = std::max(mx.x, n.pos.x + r);
            mx.y = std::max(mx.y, n.pos.y + r);
            mx.z = std::max(mx.z, n.pos.z + r);
        }
        return {mn, mx};
    }
    float h = (state == StagState::Sleeping) ? 0.72f : 0.98f;
    return {
        {pos.x - 0.38f, pos.y, pos.z - 0.38f},
        {pos.x + 0.38f, pos.y + h, pos.z + 0.38f}
    };
}

void SaberStag::computeBoneMatrices(std::array<Mat4, STAG_BONE_COUNT>& outBones) const {
    Mat4 chestMat = Mat4::identity();
    Mat4 pelvisMat = Mat4::identity();
    Mat4 headMat = Mat4::identity();
    Mat4 tailMat = Mat4::identity();

    Vec3 fwd{std::sin(yaw), 0.0f, std::cos(yaw)};
    Vec3 left{std::cos(yaw), 0.0f, -std::sin(yaw)};
    Vec3 up{0.0f, 1.0f, 0.0f};
    Vec3 hoofTargets[4];

    if (state == StagState::Dead && ragdoll.active) {
        const Vec3& rHead = ragdoll.nodes[0].pos;
        const Vec3& rChest = ragdoll.nodes[1].pos;
        const Vec3& rPelvis = ragdoll.nodes[2].pos;
        const Vec3& rTail = ragdoll.nodes[3].pos;

        Vec3 sp = rChest - rPelvis;
        fwd = (lengthSq(sp) > 1e-5f) ? normalize(sp) : fwd;
        float roll = ragdoll.rollAngle;
        Vec3 upHint{-std::sin(roll) * fwd.z, std::cos(roll), std::sin(roll) * fwd.x};
        if (std::abs(dot(upHint, fwd)) > 0.94f) upHint = {0.0f, 1.0f, 0.0f};
        left = normalize(cross(upHint, fwd));
        up = cross(fwd, left);

        Vec3 bodyMid = (rChest + rPelvis) * 0.5f;
        Vec3 restMid = (STAG_REST_CHEST + STAG_REST_PELVIS) * 0.5f;
        Mat4 bodyFrame = Mat4::fromColumns(left, up, fwd, bodyMid) * Mat4::translate(-restMid);
        chestMat = bodyFrame;
        pelvisMat = bodyFrame;

        // Head anchored strictly at Neck socket
        Vec3 wNeck = chestMat.transformPoint(STAG_REST_NECK);
        Vec3 headDir = (lengthSq(rHead - wNeck) > 1e-5f) ? normalize(rHead - wNeck) : fwd;
        // Blend gently toward body fwd so neck seam never over-twists
        Vec3 hFwd = normalize(fwd * 0.65f + headDir * 0.35f);
        Vec3 hLeft = normalize(cross(up, hFwd));
        Vec3 hUp = cross(hFwd, hLeft);
        headMat = Mat4::fromColumns(hLeft, hUp, hFwd, wNeck) * Mat4::translate(-STAG_REST_NECK);

        // Tail anchored strictly at TailBase socket
        Vec3 wTail = pelvisMat.transformPoint(STAG_REST_TAIL);
        Vec3 tDir = (lengthSq(wTail - rTail) > 1e-5f) ? normalize(wTail - rTail) : fwd;
        Vec3 tFwd = normalize(fwd * 0.70f + tDir * 0.30f);
        Vec3 tLeft = normalize(cross(up, tFwd));
        Vec3 tUp = cross(tFwd, tLeft);
        tailMat = Mat4::fromColumns(tLeft, tUp, tFwd, wTail) * Mat4::translate(-STAG_REST_TAIL);

        // Relaxed folded legs in body space
        for (int k = 0; k < 4; ++k) {
            const Vec3& re = STAG_REST_END[k];
            Vec3 localRelax{re.x * 1.06f, re.y + 0.07f, re.z + (k < 2 ? 0.03f : -0.03f)};
            hoofTargets[k] = bodyFrame.transformPoint(localRelax);
        }
    } else {
        // Live procedural rig (Patrol, Sleeping, ThreatDisplay, Fighting, Hunting, Eating, Chasing, Lunging, Fleeing)
        float dropY = -0.13f * sleepBlend + bodyBobY;
        float pitch = bodyPitch + 0.08f * threatBlend;
        float roll = bodyRoll + 0.05f * sleepBlend;

        Mat4 rootM = Mat4::translate({pos.x, pos.y + dropY, pos.z})
                   * Mat4::rotateY(yaw)
                   * Mat4::rotateX(pitch)
                   * Mat4::rotateZ(roll);

        // Subtle spine flex between Chest and Pelvis (keep small so trunk blend never pinches)
        float spineFlex = std::sin(gaitPhase) * 0.04f * clampf(speed / 4.8f, 0.0f, 1.0f);
        chestMat = rootM * Mat4::translate(STAG_REST_CHEST)
                 * Mat4::rotateX(spineFlex)
                 * Mat4::translate(-STAG_REST_CHEST);
        pelvisMat = rootM * Mat4::translate(STAG_REST_PELVIS)
                  * Mat4::rotateX(-spineFlex)
                  * Mat4::translate(-STAG_REST_PELVIS);

        // Extract chest basis for pole vectors
        left = {chestMat.m[0], chestMat.m[1], chestMat.m[2]};
        up   = {chestMat.m[4], chestMat.m[5], chestMat.m[6]};
        fwd  = {chestMat.m[8], chestMat.m[9], chestMat.m[10]};

        // Head bone anchored strictly at Neck socket
        float hPitch = clampf(headPitch + 0.24f * threatBlend + 0.16f * sleepBlend, -0.32f, 0.38f);
        float hYaw   = clampf(headYaw + 0.18f * sleepBlend, -0.38f, 0.38f);
        float hRoll  = 0.08f * sleepBlend;
        headMat = chestMat * Mat4::translate(STAG_REST_NECK)
                * Mat4::rotateY(hYaw)
                * Mat4::rotateX(hPitch)
                * Mat4::rotateZ(hRoll)
                * Mat4::translate(-STAG_REST_NECK);

        // Tail bone anchored strictly at TailBase socket
        float tYaw = clampf(tailWag, -0.35f, 0.35f);
        float tPitch = -0.10f * threatBlend + 0.15f * sleepBlend;
        tailMat = pelvisMat * Mat4::translate(STAG_REST_TAIL)
                * Mat4::rotateY(tYaw)
                * Mat4::rotateX(tPitch)
                * Mat4::translate(-STAG_REST_TAIL);

        for (int k = 0; k < 4; ++k) {
            const Mat4& pMat = (k < 2) ? chestMat : pelvisMat;
            Vec3 restHoofWorld = rootM.transformPoint(STAG_REST_END[k]);
            Vec3 desiredWorld = rigInitialized
                                    ? Vec3{hooves[k].worldPos.x, hooves[k].worldPos.y + 0.020f, hooves[k].worldPos.z}
                                    : restHoofWorld;
            // In sleep pose, smoothly tuck hooves beneath the lowered body
            if (sleepBlend > 0.001f) {
                const Vec3& re = STAG_REST_END[k];
                Vec3 sleepLocal{re.x * 0.96f, 0.11f, re.z + (k < 2 ? 0.04f : -0.02f)};
                Vec3 sleepWorld = pMat.transformPoint(sleepLocal);
                desiredWorld = desiredWorld * (1.0f - sleepBlend) + sleepWorld * sleepBlend;
            }
            hoofTargets[k] = desiredWorld;
        }
    }

    outBones[0] = headMat;
    outBones[1] = chestMat;
    outBones[2] = pelvisMat;
    outBones[3] = tailMat;

    // 2-bone analytical IK for all 4 legs (bones 4..11)
    const Vec3 restPole{0.0f, 0.0f, -1.0f}; // Both front knee and hind hock sit behind (-Z) in rest pose
    const Vec3 worldPole = -fwd;

    for (int k = 0; k < 4; ++k) {
        const Mat4& parentMat = (k < 2) ? chestMat : pelvisMat;
        Vec3 wRoot = parentMat.transformPoint(STAG_REST_ROOT[k]);
        float len1 = length(STAG_REST_MID[k] - STAG_REST_ROOT[k]);
        float len2 = length(STAG_REST_END[k] - STAG_REST_MID[k]);

        Vec3 wMid{}, wEnd{};
        solveTwoBoneLegIK(wRoot, hoofTargets[k], len1, len2, worldPole, wMid, wEnd);

        int upperIdx = 4 + k * 2;
        int lowerIdx = upperIdx + 1;
        outBones[upperIdx] = buildRigidSegmentBone(STAG_REST_ROOT[k], STAG_REST_MID[k],
                                                   wRoot, wMid, restPole, worldPole);
        outBones[lowerIdx] = buildRigidSegmentBone(STAG_REST_MID[k], STAG_REST_END[k],
                                                   wMid, wEnd, restPole, worldPole);
    }
}

void GameWorld::initSaberStagRagdoll(SaberStag& stag, const Vec3& impulseDir, float impulseSpeed) {
    stag.ragdoll = StagRagdoll{};
    stag.ragdoll.active = true;
    stag.ragdoll.settled = false;
    stag.ragdoll.settleTimer = 0.0f;

    Vec3 fwd{std::sin(stag.yaw), 0.0f, std::cos(stag.yaw)};
    Vec3 left{std::cos(stag.yaw), 0.0f, -std::sin(stag.yaw)};
    Vec3 imp = (lengthSq(impulseDir) > 1e-5f) ? normalize(impulseDir) : fwd;
    float sideSign = (dot(imp, left) >= 0.0f) ? 1.0f : -1.0f;
    stag.ragdoll.rollAngle = 0.0f;
    stag.ragdoll.rollVel = sideSign * 4.2f;

    for (int i = 0; i < STAG_RAGDOLL_NODES; ++i) {
        const Vec3& rm = STAG_RAGDOLL_REST[i];
        stag.ragdoll.nodes[i].pos = stag.pos + left * rm.x + Vec3{0.0f, rm.y, 0.0f} + fwd * rm.z;
        stag.ragdoll.nodes[i].vel = imp * (impulseSpeed * (i == 0 ? 1.15f : 0.90f)) + Vec3{0.0f, 1.3f, 0.0f};
        stag.ragdoll.nodes[i].radius = STAG_RAGDOLL_RADII[i];
    }
}

void GameWorld::killSaberStagWithRagdoll(SaberStag& stag, const Vec3& impulseDir,
                                         float horizSpeed, AudioEngine& audio) {
    if (stag.state == StagState::Dead) return;
    stag.hp = 0.0f;
    stag.state = StagState::Dead;
    stag.stateTimer = 0.0f;
    stag.speed = 0.0f;
    stag.vel = {};
    stag.sleepBlend = 0.0f;
    stag.threatBlend = 0.0f;
    initSaberStagRagdoll(stag, impulseDir, horizSpeed);
    audio.play3D(SoundId::StagDeath, stag.pos + Vec3{0.0f, 0.5f, 0.0f}, 0.95f, stag.dominance, 0.7f);
}

void GameWorld::updateSaberStagRagdoll(SaberStag& stag, float dt) {
    if (!stag.ragdoll.active || stag.ragdoll.settled) return;

    float targetRoll = (stag.ragdoll.rollVel >= 0.0f) ? (PI * 0.48f) : (-PI * 0.48f);
    float rollDiff = targetRoll - stag.ragdoll.rollAngle;
    stag.ragdoll.rollVel += rollDiff * 14.0f * dt;
    stag.ragdoll.rollVel *= std::exp(-5.0f * dt);
    stag.ragdoll.rollAngle = clampf(stag.ragdoll.rollAngle + stag.ragdoll.rollVel * dt, -PI * 0.52f, PI * 0.52f);

    float maxNodeSpeedSq = 0.0f;
    for (int i = 0; i < STAG_RAGDOLL_NODES; ++i) {
        auto& n = stag.ragdoll.nodes[i];
        n.vel.y -= 18.0f * dt;
        n.vel *= std::exp(-2.8f * dt);
        n.pos += n.vel * dt;

        bool onGround = false;
        float doorHit = 0.0f;
        resolveNodeWorldCollisions(n.pos, n.vel, n.radius, 0.10f, 0.72f, onGround, doorHit, false);
        if (onGround) {
            n.vel.x *= std::exp(-8.5f * dt);
            n.vel.z *= std::exp(-8.5f * dt);
        }
        maxNodeSpeedSq = std::max(maxNodeSpeedSq, lengthSq(n.vel));
    }

    // Distance constraints along spine (0-1, 1-2, 2-3)
    for (int iter = 0; iter < 4; ++iter) {
        for (int i = 0; i + 1 < STAG_RAGDOLL_NODES; ++i) {
            float restLen = length(STAG_RAGDOLL_REST[i] - STAG_RAGDOLL_REST[i + 1]);
            Vec3 d = stag.ragdoll.nodes[i + 1].pos - stag.ragdoll.nodes[i].pos;
            float len = length(d);
            if (len > 1e-5f) {
                Vec3 corr = (d / len) * ((len - restLen) * 0.5f);
                stag.ragdoll.nodes[i].pos += corr;
                stag.ragdoll.nodes[i + 1].pos -= corr;
            }
        }
    }

    Vec3 mid = (stag.ragdoll.nodes[1].pos + stag.ragdoll.nodes[2].pos) * 0.5f;
    stag.pos.x = mid.x;
    stag.pos.z = mid.z;
    stag.pos.y = std::min(stag.ragdoll.nodes[1].pos.y, stag.ragdoll.nodes[2].pos.y) - 0.14f;

    if (maxNodeSpeedSq < 0.015f) {
        stag.ragdoll.settleTimer += dt;
        if (stag.ragdoll.settleTimer > 0.65f) {
            stag.ragdoll.settled = true;
        }
    } else {
        stag.ragdoll.settleTimer = 0.0f;
    }
}

void GameWorld::updateSaberStagHooves(SaberStag& stag, float dt, AudioEngine& audio) {
    if (!stag.rigInitialized) {
        stag.initRigFromPose();
    }

    // Smooth blend parameters
    float targetSleep = (stag.state == StagState::Sleeping) ? 1.0f : 0.0f;
    stag.sleepBlend += (targetSleep - stag.sleepBlend) * std::min(1.0f, dt * 3.5f);

    float targetThreat = (stag.state == StagState::ThreatDisplay ||
                          stag.state == StagState::FightingStag ||
                          stag.state == StagState::Lunging) ? 1.0f : 0.0f;
    stag.threatBlend += (targetThreat - stag.threatBlend) * std::min(1.0f, dt * 7.5f);

    float speedNorm = clampf(stag.speed / 4.8f, 0.0f, 1.25f);
    stag.gaitPhase += dt * (2.6f + 10.5f * speedNorm);
    stag.tailWag = std::sin(stag.animTime * (2.4f + 5.5f * speedNorm)) * (0.08f + 0.18f * speedNorm);

    if (stag.state == StagState::Sleeping) {
        stag.bodyBobY = std::sin(stag.animTime * 1.4f) * 0.012f;
        stag.bodyPitch *= std::exp(-6.0f * dt);
        stag.bodyRoll *= std::exp(-6.0f * dt);
        return;
    }

    Vec3 fwd{std::sin(stag.yaw), 0.0f, std::cos(stag.yaw)};
    Vec3 left{std::cos(stag.yaw), 0.0f, -std::sin(stag.yaw)};

    // Gallop / lunge pitch & bob
    if (stag.airborne || stag.state == StagState::Lunging) {
        stag.bodyPitch = clampf(-stag.jumpVelY * 0.06f, -0.26f, 0.24f);
        stag.bodyBobY = 0.0f;
        // Tuck hooves cleanly while airborne
        for (int k = 0; k < 4; ++k) {
            const Vec3& re = STAG_REST_END[k];
            float reachZ = (k < 2) ? (re.z + 0.09f) : (re.z - 0.08f);
            Vec3 airTarget{
                stag.pos.x + left.x * re.x + fwd.x * reachZ,
                stag.pos.y + 0.09f,
                stag.pos.z + left.z * re.x + fwd.z * reachZ
            };
            stag.hooves[k].worldPos += (airTarget - stag.hooves[k].worldPos) * std::min(1.0f, dt * 16.0f);
            stag.hooves[k].stepping = false;
        }
        return;
    }

    stag.bodyPitch += (0.05f * speedNorm * std::sin(stag.gaitPhase) - stag.bodyPitch) * std::min(1.0f, dt * 10.0f);
    stag.bodyBobY = std::abs(std::sin(stag.gaitPhase)) * 0.032f * speedNorm;

    // 4-hoof stepping with diagonal gait coordination (FL+HR vs FR+HL)
    float strideLead = 0.06f + 0.14f * speedNorm;
    float triggerDist = 0.13f + 0.08f * speedNorm;
    float stepDur = clampf(0.24f - 0.11f * speedNorm, 0.11f, 0.26f);
    float liftH = 0.08f + 0.08f * speedNorm;

    for (int k = 0; k < 4; ++k) {
        auto& h = stag.hooves[k];
        const Vec3& re = STAG_REST_END[k];
        Vec3 ideal{
            stag.pos.x + left.x * re.x + fwd.x * (re.z + strideLead),
            stag.pos.y,
            stag.pos.z + left.z * re.x + fwd.z * (re.z + strideLead)
        };

        if (h.stepping) {
            h.stepT += dt / std::max(0.06f, h.stepDuration);
            if (h.stepT >= 1.0f) {
                h.stepT = 1.0f;
                h.stepping = false;
                h.worldPos = h.targetPos;
                // Emit subtle 3D hoofstep audio on touchdown (alternate front hooves to avoid spam)
                if (k < 2 && stag.speed > 0.35f) {
                    float pitch = 0.35f + 0.35f * static_cast<float>(k) +
                                  0.2f * std::sin(stag.animTime * 7.3f);
                    audio.play3D(SoundId::StagHoof, h.worldPos, 0.32f + 0.42f * speedNorm, pitch, speedNorm);
                }
            } else {
                float s = h.stepT * h.stepT * (3.0f - 2.0f * h.stepT);
                h.worldPos.x = h.startPos.x + (h.targetPos.x - h.startPos.x) * s;
                h.worldPos.z = h.startPos.z + (h.targetPos.z - h.startPos.z) * s;
                h.worldPos.y = h.startPos.y + (h.targetPos.y - h.startPos.y) * s +
                               std::sin(h.stepT * PI) * h.liftHeight;
            }
        } else {
            // Keep planted hoof snapped to floor height if terrain changes gently
            float dx = ideal.x - h.worldPos.x;
            float dz = ideal.z - h.worldPos.z;
            float distSq = dx * dx + dz * dz;
            int pairOpp = (k == 0) ? 1 : (k == 1 ? 0 : (k == 2 ? 3 : 2));
            bool oppStepping = stag.hooves[pairOpp].stepping && stag.hooves[pairOpp].stepT < 0.65f;

            if (distSq > triggerDist * triggerDist && (!oppStepping || distSq > (triggerDist * 2.1f) * (triggerDist * 2.1f))) {
                h.stepping = true;
                h.stepT = 0.0f;
                h.stepDuration = stepDur;
                h.liftHeight = liftH;
                h.startPos = h.worldPos;
                h.targetPos = ideal;
            } else if (distSq > 0.45f * 0.45f) {
                // Hard teleport clamp if stag moved rapidly (e.g., knockback or spawn)
                h.worldPos = ideal;
            }
        }
    }
}

} // namespace mega
