#pragma once

#include "core/Math3D.hpp"
#include <array>
#include <cstdint>
#include <vector>

namespace mega {

static constexpr int STALKER_BONE_COUNT = 16;

enum class RatStalkerState : uint8_t {
    Patrol = 0,
    Investigate,
    Chase,
    Attack,
    RetreatWounded,
    Dead
};

struct StalkerFootState {
    Vec3 worldPos{};
    Vec3 startPos{};
    Vec3 targetPos{};
    Vec3 lockedPos{};
    bool stepping = false;
    float stepT = 0.0f;
    float stepDuration = 0.24f;
    float liftHeight = 0.14f;
    bool initialized = false;
};

struct RatStalkerRenderInstance {
    std::array<Mat4, STALKER_BONE_COUNT> bones;
    Vec3 tint{1.0f, 1.0f, 1.0f};
};

// Solitary blind/weak-sighted apex predator of UtilityComplex (Amnesia: The Bunker x Rain World)
struct RatStalker {
    Vec3 pos{0.0f, 1.0f, 0.0f};
    Vec3 homePos{0.0f, 1.0f, 0.0f};
    Vec3 patrolDir{0.0f, 0.0f, 1.0f};
    float patrolSpan = 22.0f;
    int checkpointIdx = 0;

    float yaw = 0.0f;
    float speed = 0.0f;
    float hp = 95.0f;
    float maxHp = 95.0f;
    float radius = 0.45f;
    uint64_t rngState = 0x57A1CE40ULL;

    RatStalkerState state = RatStalkerState::Patrol;
    float stateTimer = 0.0f;
    float animTime = 0.0f;
    float gaitPhase = 0.0f;
    float attackCooldown = 0.0f;
    float soundTimer = 2.5f;
    float hurtFlash = 0.0f;
    float investigateTimer = 0.0f;
    float retreatCooldown = 0.0f;
    bool attackHitDealt = false;
    bool retreatedOnce = false;

    Vec3 investigatePos{};
    bool hasInvestigatePos = false;
    Vec3 patrolGoal{};
    bool hasPatrolGoal = false;
    int patrolDirSign = 1;
    float stuckTimer = 0.0f;
    Vec3 lastProgressPos{};

    int regX = 0;
    int regZ = 0;

    // Procedural 12-bone LBS + 4-paw soft-knee IK pose state
    bool rigInitialized = false;
    StalkerFootState paws[4]{}; // 0=FL, 1=FR, 2=HL, 3=HR
    float crouchBlend = 0.0f;
    float headPitch = 0.0f;
    float headYaw = 0.0f;
    float turnRate = 0.0f;
    float bodyPitch = 0.0f;
    float bodyRoll = 0.0f;
    float bodyBobY = 0.0f;
    float gallopBlend = 0.0f;
    float tailSway = 0.0f;
    float deathBlend = 0.0f;

    void initRigFromPose();
    AABB worldBounds() const;
    void computeBoneMatrices(std::array<Mat4, STALKER_BONE_COUNT>& outBones) const;
};

} // namespace mega
