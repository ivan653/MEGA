#pragma once

#include "core/Math3D.hpp"
#include <array>
#include <cstdint>
#include <vector>

namespace mega {

static constexpr int STAG_BONE_COUNT = 12;
static constexpr int STAG_RAGDOLL_NODES = 4; // 0=Head, 1=Chest, 2=Pelvis, 3=Tail

enum class StagState : uint8_t {
    Patrol = 0,
    Sleeping,
    ThreatDisplay,
    FightingStag,
    RetreatingFromStag,
    HuntingRat,
    EatingRat,
    ChasingPlayer,
    Lunging,
    Fleeing,
    Dead
};

struct StagFootState {
    Vec3 worldPos{};
    Vec3 startPos{};
    Vec3 targetPos{};
    bool stepping = false;
    float stepT = 0.0f;
    float stepDuration = 0.24f;
    float liftHeight = 0.14f;
    bool initialized = false;
};

struct StagRagdollNode {
    Vec3 pos{};
    Vec3 vel{};
    float radius = 0.14f;
};

struct StagRagdoll {
    bool active = false;
    bool settled = false;
    float settleTimer = 0.0f;
    float rollAngle = 0.0f;
    float rollVel = 0.0f;
    std::array<StagRagdollNode, STAG_RAGDOLL_NODES> nodes{};
};

struct StagRenderInstance {
    std::array<Mat4, STAG_BONE_COUNT> bones;
    Vec3 tint{1.0f, 1.0f, 1.0f};
};

struct SaberStag {
    Vec3 pos{0.0f, -5.0f, 0.0f};
    Vec3 vel{};
    Vec3 homePos{0.0f, -5.0f, 0.0f};
    float territoryRadius = 150.0f;

    float yaw = 0.0f;
    float speed = 0.0f;
    float hp = 85.0f;
    float maxHp = 85.0f;
    float dominance = 0.5f; // [0..1] intraspecies dominance score
    uint64_t rngState = 0x5A8E57A6ULL;

    StagState state = StagState::Patrol;
    float stateTimer = 0.0f;
    float animTime = 0.0f;
    float gaitPhase = 0.0f;
    float fatigueTimer = 0.0f;
    float sleepDuration = 32.0f;
    float attackCooldown = 0.0f;
    float soundTimer = 2.0f;
    float hurtFlash = 0.0f;

    // Jumping across drainage channels / lunging
    float jumpVelY = 0.0f;
    bool airborne = false;
    float groundY = -5.0f;

    // Combat, ecology & flight flags
    int targetStagId = -1; // Unique stable entity ID (never raw vector index across streaming!)
    int entityId = 0;
    Vec3 targetRatPos{};
    bool hasTargetRat = false;
    Vec3 threatOrigin{};
    bool hasThreatOrigin = false;
    bool fleeRollDone = false;
    bool lungeHitDealt = false;
    bool harvested = false;

    // Navigation & waypoint memory
    int regX = 0;
    int regZ = 0;
    Vec3 patrolGoal{};
    bool hasPatrolGoal = false;
    Vec3 nextWaypoint{};
    bool hasWaypoint = false;
    float pathTimer = 0.0f;
    float stuckTimer = 0.0f;
    Vec3 lastProgressPos{};

    // Procedural 4-leg IK & spine pose state
    bool rigInitialized = false;
    StagFootState hooves[4]{}; // 0=FL, 1=FR, 2=HL, 3=HR
    float sleepBlend = 0.0f;   // 0=standing, 1=curled asleep
    float threatBlend = 0.0f;  // 0=normal, 1=antlers lowered / threat stance
    float headPitch = 0.0f;
    float headYaw = 0.0f;
    float bodyPitch = 0.0f;
    float bodyRoll = 0.0f;
    float bodyBobY = 0.0f;
    float tailWag = 0.0f;
    StagRagdoll ragdoll{};

    void initRigFromPose();
    AABB worldBounds() const;
    void computeBoneMatrices(std::array<Mat4, STAG_BONE_COUNT>& outBones) const;
};

} // namespace mega
