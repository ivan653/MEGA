#include "game/GameWorld.hpp"
#include <algorithm>
#include <cmath>

namespace mega {

namespace {

// Rest-pose joint pivots of assets/models/player_explorer.obj (+X left, +Y up, +Z forward)
const Vec3 PLAYER_REST_PELVIS{0.0f, 0.920f, 0.0f};
const Vec3 PLAYER_REST_WAIST {0.0f, 1.000f, 0.0f};
const Vec3 PLAYER_REST_NECK  {0.0f, 1.470f, 0.0f};
const Vec3 PLAYER_REST_SHOULDER[2] = {{ 0.200f, 1.380f, 0.0f}, {-0.200f, 1.380f, 0.0f}};
const Vec3 PLAYER_REST_ELBOW[2]    = {{ 0.215f, 1.100f, 0.0f}, {-0.215f, 1.100f, 0.0f}};
const Vec3 PLAYER_REST_WRIST[2]    = {{ 0.215f, 0.815f, 0.008f}, {-0.215f, 0.815f, 0.008f}};
const Vec3 PLAYER_REST_HIP[2]      = {{ 0.095f, 0.880f, 0.0f}, {-0.095f, 0.880f, 0.0f}};
const Vec3 PLAYER_REST_KNEE[2]     = {{ 0.095f, 0.480f, 0.005f}, {-0.095f, 0.480f, 0.005f}};
const Vec3 PLAYER_REST_ANKLE[2]    = {{ 0.095f, 0.120f, 0.0f}, {-0.095f, 0.120f, 0.0f}};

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

        Mat4 rWorld = Mat4::fromColumns(xWorld, yWorld, zWorld, wa);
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
                Vec3 fpShoulder = camEye - camUp * 0.21f - camFwd * 0.07f - camRight * (side * 0.21f);
                wShoulder = fpShoulder;
                elbowPole = normalize(-camFwd * 0.72f - camUp * 0.62f - camRight * (side * 0.45f));
                twistLeft = -camRight;
            }
        } else {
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

} // namespace mega
