#pragma once

#include "audio/AudioEngine.hpp"
#include "core/Config.hpp"
#include "core/LootTable.hpp"
#include "core/Math3D.hpp"
#include "game/Inventory3D.hpp"
#include "game/LockpickMinigame.hpp"
#include "game/MossMinigame.hpp"
#include "game/Player.hpp"
#include "game/RenderStates.hpp"
#include "game/SaberStag.hpp"
#include "game/RatStalker.hpp"
#include "world/gen/MegaGenerator.hpp"
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace mega {

enum class WeaponType : int {
    Bolter = 0,
    Scattergun = 1
};

enum class EnemyAIState : uint8_t {
    Patrol = 0,
    Chase,
    InvestigateLastSeen,
    ReturnToAggro
};

struct FootState {
    Vec3 worldPos{};
    Vec3 startPos{};
    Vec3 targetPos{};
    bool stepping = false;
    float stepT = 0.0f;
    float stepDuration = 0.35f;
    bool initialized = false;
};

struct Enemy {
    Vec3 pos;
    Vec3 vel;
    SpriteType kind = SpriteType::EnemyStalker;
    EnemyAIState aiState = EnemyAIState::Patrol;
    Vec3 aggroOrigin{};
    Vec3 lastSeenPos{};
    FootState feet[2];
    float pelvisOffsetY = 0.0f;
    float pelvisVelY = 0.0f;
    float armAngle[2] = {0.0f, 0.0f};
    float armVel[2] = {0.0f, 0.0f};
    bool handIkActive[2] = {false, false};
    Vec3 handWorldPos[2]{};
    float torsoLeanX = 0.0f;
    float hp = 60.0f;
    float maxHp = 60.0f;
    float radius = 0.38f;
    float height = 2.5f;
    float yaw = 0.0f;
    int dirX = 0;
    int dirZ = 1;
    int pendingDirX = 0;
    int pendingDirZ = 1;
    float turnPauseTimer = 0.0f;
    float movePulseTimer = 0.0f;
    float alertPulseTimer = 0.0f;
    float decisionCooldown = 0.0f;
    float pathTimer = 0.0f;
    Vec3 nextWaypoint{};
    bool hasWaypoint = false;
    float attackCooldown = 0.0f;
    float hurtFlash = 0.0f;
    int regX = 0;
    int regZ = 0;
    int sawPlayerEnterLockerIdx = -1;
    int openingDoorIdx = -1;
    float doorInteractTimer = 0.0f;
    // Cooperative robot-vs-robot passing & obstacle bypass state
    int yieldPartnerIdx = -1;
    float yieldLateralDirX = 0.0f;
    float yieldLateralDirZ = 0.0f;
    float yieldTimer = 0.0f;
    float lateralOffset = 0.0f;
    bool alerted = false;
    bool alive = true;
};

struct Pickup {
    Vec3 pos;
    SpriteType kind = SpriteType::PickupMedkit;
    bool collected = false;
};

struct Projectile {
    Vec3 pos;
    Vec3 vel;
    float life = 3.0f;
    float damage = 12.0f;
    bool fromPlayer = false;
};

struct Particle {
    Vec3 pos;
    Vec3 vel;
    float life = 0.3f;
    Vec3 color{1.0f, 0.8f, 0.3f};
    float size = 0.12f;
    float gravity = 10.0f;
    SpriteType sprite = SpriteType::Spark;
};

struct WorldItem {
    Vec3 pos; // World bottom-center on 3D grid
    ItemType type = ItemType::Battery;
    bool pickedUp = false;
    int regX = 0;
    int regZ = 0;
    ItemOrientation orient{};
    int durability = 0; // 1..3 hits for Broom/Mop before head breaks into Stick

    AABB worldBounds() const;
};

enum class AcousticStimulusKind : uint8_t {
    Footstep = 0,
    Cough = 1,
    ValveCreak = 2,
    DoorCreak = 3,
    Impact = 4,
    Gunshot = 5
};

// Systemic acoustic event bus (consumed by rats and future Blind Predator AI)
struct AcousticStimulus {
    Vec3 pos{};
    float baseRadius = 8.0f;
    float loudness = 1.0f;
    float age = 0.0f;
    float maxAge = 2.0f;
    AcousticStimulusKind kind = AcousticStimulusKind::Footstep;
};

struct WorldPipeHazard {
    PipeHazardKind kind = PipeHazardKind::SteamLeak;
    uint64_t circuitId = 0;
    bool isMasterValve = false;
    Vec3 leakPos{};
    Vec3 leakDir{0.0f, -1.0f, 0.0f};
    float hazardRadius = 2.4f;
    float soundMaskRadius = 9.0f;
    bool active = true;
    bool hasValve = false;
    Vec3 valvePos{};
    int valveNormalX = 0;
    int valveNormalZ = 1;
    float valveAngle = 0.0f;
    float particleTimer = 0.0f;
    float audioTimer = 0.0f;
    int regX = 0;
    int regZ = 0;

    AABB valveBounds() const;
};

struct WorldMossPatch {
    Vec3 pos;
    int normalX = 0;
    int normalZ = 1;
    float width = 0.64f;
    float height = 0.64f;
    uint64_t seed = 0;
    bool scraped = false;
    int regX = 0;
    int regZ = 0;

    AABB worldBounds() const;
};

enum class RatState : uint8_t {
    Roaming = 0,
    Fleeing,
    InsideBurrow,
    Emerging,
    EnteringBurrow,
    Dead
};

static constexpr int RAT_BONE_COUNT = 11;
static constexpr int RAT_MARKER_COUNT = 5;
static constexpr int PLAYER_BONE_COUNT = 13;

enum class PlayerAnimLocomotion : uint8_t {
    Idle = 0,
    Walk,
    Sprint,
    Crouch,
    CrouchWalk,
    Airborne,
    ClimbLadder
};

struct PlayerAnimState {
    bool initialized = false;
    float animTime = 0.0f;
    float gaitPhase = 0.0f;
    float bodyYaw = 0.0f;       // Follows player.yaw with turn-in-place foot stepping
    float pelvisOffsetY = 0.0f; // Spring-damper vertical bounce & landing compression
    float pelvisVelY = 0.0f;
    float crouchBlend = 0.0f;   // 0 = standing (1.75m), 1 = crouched (1.05m)
    float movePitch = 0.0f;     // Smoothed athletic forward/backward lean
    float moveRoll = 0.0f;      // Smoothed lateral strafe roll
    float speedXZ = 0.0f;
    float climbPhase = 0.0f;
    PlayerAnimLocomotion mode = PlayerAnimLocomotion::Idle;
    FootState feet[2]{};        // 0 = Left (+X model), 1 = Right (-X model)
    bool handIkActive[2] = {false, false};
    Vec3 handWorldPos[2]{};     // 0 = Left hand target, 1 = Right hand target
};

struct PlayerRenderInstance {
    std::array<Mat4, PLAYER_BONE_COUNT> bones;
    Vec3 tint{1.0f, 1.0f, 1.0f};
};

struct CreatureRenderInstance {
    std::array<Mat4, RAT_BONE_COUNT> bones;
    Vec3 tint{1.0f, 1.0f, 1.0f};
};

struct RatRagdollNode {
    Vec3 pos{};
    Vec3 vel{};
    float radius = 0.08f;
};

struct RatRagdoll {
    bool active = false;
    bool settled = false;
    float settleTimer = 0.0f;
    float rollAngle = 0.0f;
    float rollVel = 0.0f;
    // 0: head, 1: chest, 2: pelvis, 3: tailMid, 4: tailTip
    std::array<RatRagdollNode, RAT_MARKER_COUNT> nodes{};
};

struct WorldCreature {
    Vec3 pos;
    Vec3 vel{};
    float yaw = 0.0f;
    float animTime = 0.0f;
    float gaitPhase = 0.0f;
    float stateTimer = 0.0f;
    float speed = 0.0f;
    float turnRate = 0.0f;
    float soundTimer = 1.5f;
    float wanderPauseTimer = 0.0f;
    float hp = 20.0f;
    RatState state = RatState::Roaming;
    int burrowIdx = -1;
    int targetBurrowIdx = -1;
    float hideTimer = 0.0f;
    float wanderTimer = 0.0f;
    float wanderDirX = 0.0f;
    float wanderDirZ = 1.0f;
    float floorY = 1.0f;
    bool harvested = false;
    int regX = 0;
    int regZ = 0;
    float aiCheckTimer = 0.0f;
    int lastWalkCellX = -999999;
    int lastWalkCellZ = -999999;
    bool lastWalkOk = true;
    Vec3 homeBurrowPos{};
    bool hasHomePos = false;

    // Obstacle bypass, local sub-cell pathfinding & anti-stuck state
    float avoidSideSign = 1.0f;
    float stuckTimer = 0.0f;
    float pathTimer = 0.0f;
    Vec3 nextWaypoint{};
    bool hasWaypoint = false;

    // Rain World-style world-space body-chunk markers & 4 anchored/stepping paws
    // markers: 0=Head, 1=Chest, 2=Pelvis, 3=TailMid, 4=TailTip
    // paws:    0=FrontLeft (+X), 1=FrontRight (-X), 2=HindLeft (+X), 3=HindRight (-X)
    bool markersInitialized = false;
    std::array<RatRagdollNode, RAT_MARKER_COUNT> markers{};
    FootState paws[4]{};
    float chestOffsetY = 0.0f;
    float chestVelY = 0.0f;
    float pelvisOffsetY = 0.0f;
    float pelvisVelY = 0.0f;
    float bodyRoll = 0.0f;
    Vec3 headLookDir{0.0f, 0.0f, 1.0f};
    RatRagdoll ragdoll{};

    void initMarkersFromPose();
    AABB worldBounds() const;
    Mat4 rootTransform() const;
    void computeBoneMatrices(std::array<Mat4, RAT_BONE_COUNT>& outBones,
                             const std::vector<RatBurrowPlacement>* burrows = nullptr) const;
};

struct BurrowRespawn {
    int burrowIdx = -1;
    float timer = 0.0f;
    Vec3 burrowPos{};
    bool hasPos = false;
    int regX = 0;
    int regZ = 0;
};

struct CraftOption {
    int recipeId = 0;
    ItemType result = ItemType::Spear;
    std::string label;
    std::vector<int> ingredientWorldIdx;
    Vec3 outputPos{};
};

struct HingeDoor {
    Vec3 hingePos;
    float width = 1.0f;
    float height = 2.8f;
    float thickness = 0.08f;
    float closedYaw = 0.0f;
    float angle = 0.0f;      // 0..maxAngle
    float maxAngle = 1.85f;  // ~106 degrees
    float angularVel = 0.0f;
    float openSign = 1.0f;
    float creakAccum = 0.0f; // Physical friction travel accumulator for creak synthesis
    bool isCabinet = false;
    bool isRareCabinet = false;
    bool isLocker = false;
    bool isExitDoor = false; // Starter 2m heavy steel exit door (0% lockpick break chance)
    bool isHatch = false;    // Floor hatch swinging upward around horizontal hinge axis
    bool isSewerDoor = false;// Heavy metal door separating parallel sewer tunnels
    bool locked = false;
    uint64_t lockSeed = 0;
    uint64_t lockBreakSeed = 0;
    int linkedDoorIdx = -1;  // Paired leaf index for double-door cabinets sharing 1 lock
    AABB lockerInterior{};
    int regX = 0;
    int regZ = 0;

    float currentYaw() const { return closedYaw + openSign * angle; }
    AABB worldBounds() const;
};

enum class BackpackMode : uint8_t {
    OnBack = 0,
    InHands = 1,   // Tilted in front of player's hands so you can view & pick items inside
    OnGround = 2   // Placed upright on floor/table for easy 3D sorting
};

struct Inventory {
    bool hasFlashlight = false;
    float flashlightBattery = 100.0f;
    int batteries = 0;
    int food = 0;
    int water = 0;
    int lockpicks = 0;
};

class GameWorld {
public:
    GameSettings settings;
    LootTables lootTables;
    MegaResult map;
    Player player;
    Inventory inventory;
    Backpack3D backpack;
    LockpickMinigame lockpick;
    MossMinigame mossMinigame;
    std::vector<Enemy> enemies;
    std::vector<HingeDoor> doors;
    std::vector<WorldItem> worldItems;
    std::vector<WorldMossPatch> mossPatches;
    std::vector<WorldPipeHazard> pipeHazards;
    std::vector<AcousticStimulus> acousticStimuli;
    std::vector<WorldCreature> creatures;
    std::vector<SaberStag> saberStags;
    std::vector<RatStalker> ratStalkers;
    std::set<std::pair<int, int>> spawnedStagRegions;
    int nextStagEntityId = 1;
    std::vector<BurrowRespawn> burrowRespawns;
    std::vector<Pickup> pickups;
    std::vector<Projectile> projectiles;
    std::vector<Particle> particles;

    int depth = 1;
    uint64_t baseSeed = 0x4D4547410001ULL;
    float health = 100.0f;
    float hunger = 100.0f;
    float thirst = 100.0f;
    float energy = 100.0f;
    float oxygen = 100.0f;
    int ammo = 48;
    int kills = 0;
    WeaponType weapon = WeaponType::Bolter;
    float fireCooldown = 0.0f;
    float damageFlash = 0.0f;
    bool flashlightOn = false;
    bool showMinimap = true;
    bool inventoryOpen = false;
    bool gameOver = false;
    bool worldStreamChanged = false;

    // 3D Diegetic Backpack & Hand / Dragging / Melee / Surface Crafting state
    BackpackMode backpackMode = BackpackMode::OnBack;
    Vec3 backpackGroundPos{};
    float backpackGroundYaw = 0.0f;
    float backpackViewYaw = 0.0f;     // RMB-hold rotation around backpack vertical axis
    float backpackViewPitch = 0.0f;   // RMB-hold tilt around backpack horizontal axis
    bool hasHeldItem = false;
    bool heldPlaceMode = false; // True ONLY after pressing RMB with an item in hand to preview/place on 3D grid
    ItemType heldItemType = ItemType::Food;
    ItemOrientation heldItemOrient{};
    int heldItemDurability = 0;
    float meleeSwingTimer = 0.0f;
    float meleeCooldown = 0.0f;
    // Procedural realistic consumption state (Hold LMB with Water or Food in hand)
    bool consumeLmbHeld = false;
    float consumeOpenProgress = 0.0f;  // 0..1 cap unscrewed / wrapper peeled back
    float consumeCapSpin = 0.0f;       // radians of bottle cap twist
    float consumeTilt = 0.0f;          // bottle tilt angle (Water) or mouth lift progress (Food)
    float consumeRemaining = 1.0f;     // 0..1 remaining water/bar while held
    float consumeBiteTimer = 0.0f;     // time until next discrete bite (Food)
    float consumeBiteImpulse = 0.0f;   // 0..1 bite chew feedback pulse
    float consumePendingRestore = 0.0f;// smooth gradual hunger recovery spread across chew cycle
    float consumeDropletTimer = 0.0f;  // water droplet particle spawn cadence
    float consumeSoundTimer = 0.0f;    // gulp/sip audio cadence
    bool consumePouring = false;       // true while water stream exits bottle neck
    bool consumePlayedOpenSfx = false;
    bool draggingItem = false;        // True when RMB-dragging an item with paused camera + free mouse cursor
    ItemType dragItemType = ItemType::Food;
    ItemOrientation dragItemOrient{};
    int dragItemDurability = 0;
    int dragOriginBackpackId = -1;
    bool dragFromWorld = false;       // True when RMB-dragging a grounded world item across the 3D grid
    Vec3 dragOriginWorldPos{};
    ItemOrientation dragOriginWorldOrient{};
    int dragOriginRegX = 0;
    int dragOriginRegZ = 0;
    int hoveredBackpackItemId = -1;
    bool hoveredBackpackBlocked = false;
    bool hoveredGroundedBackpack = false;
    GhostPreviewState placementPreview{};
    std::vector<CraftOption> availableCrafts;

    // In-game Pause / Settings Menu state
    bool settingsMenuOpen = false;
    int settingsSelectedRow = 0;

    // God Mode debug/testing controls
    bool godMode = false;
    bool godNoclip = false;
    bool godInvisible = false;
    float godSpeedMult = 1.0f;
    float godTimeScale = 1.0f;

    // Amnesia-style interaction state
    int hoveredDoorIdx = -1;
    int hoveredItemIdx = -1;
    int hoveredMossIdx = -1;
    int hoveredValveIdx = -1;
    int hoveredCreatureIdx = -1;
    int hoveredStagIdx = -1;
    int grabbedDoorIdx = -1;

    // Pipe hazard survival & acoustic masking state
    float playerCoughTimer = 0.0f;
    float playerSteamBurnTimer = 0.0f;
    bool playerInGasCloud = false;
    bool playerInSteamMaskZone = false;
    bool playerBleeding = false;
    float playerBleedFlashTimer = 0.0f;

    // Player footstep, noise, procedural 13-bone IK animation & HUD feedback state
    PlayerAnimState playerAnim{};
    float playerStepDist = 0.0f;
    bool playerWasGrounded = true;
    float prevPlayerVelY = 0.0f;
    float playerNoiseTimer = 0.0f;
    float playerNoiseRadius = 0.0f;
    Vec3 playerNoisePos{};
    float hudNoticeTimer = 0.0f;
    std::string hudNoticeText;

    void startNewRun(uint64_t seed);
    void generateLevel(uint64_t seed);
    void update(const PlayerInput& input, bool firePressed, float dt, AudioEngine& audio);
    void fireWeapon(AudioEngine& audio);

    // 3D Backpack & World-Grid Placement API
    void syncInventoryCounts();
    Mat4 backpackWorldMatrix() const;
    Mat4 heldItemWorldMatrix() const;
    bool isCameraPausedForInventory() const {
        return settingsMenuOpen || backpackMode == BackpackMode::InHands ||
               draggingItem || lockpick.active || mossMinigame.active;
    }
    bool playerHasKnifeForMoss() const;
    std::vector<ItemType> getAccessibleWeaponSlots() const;
    bool equipWeaponHotkey(int slotIdx, AudioEngine& audio);
    uint64_t nextRunSeed() const;
    void toggleBackpackInHands();
    bool togglePlaceBackpackOnGround(AudioEngine& audio);
    void updateCursorHover(const Vec3& rayOrig, const Vec3& rayDir);
    bool handlePrimaryClick(const Vec3& rayOrig, const Vec3& rayDir, AudioEngine& audio);
    bool handleSecondaryClick(const Vec3& rayOrig, const Vec3& rayDir, AudioEngine& audio);
    void rotateActiveItem(int axis); // 0=X, 1=Y, 2=Z
    void rotateBackpackView(float dx, float dy);
    bool useHeldItem(AudioEngine& audio);
    void resetHeldConsumableState(bool initializeFromDurability = false);
    void updateHeldConsumption(float dt, AudioEngine& audio);
    ConsumableVisualState gatherHeldConsumableState() const;
    bool performMeleeAttack(AudioEngine& audio);
    void updateSurfaceCrafting();
    bool performCraft(int optionIdx, AudioEngine& audio);
    bool computeWorldGridSnap(const Vec3& rayOrig, const Vec3& rayDir,
                              ItemType type, const ItemOrientation& orient,
                              Vec3& outSnappedPos) const;

    // Amnesia-style grab & drag interaction
    void updateHover();
    bool beginInteract(AudioEngine& audio, bool quickToggle = false);
    void dragGrabbedDoor(float mouseDx, float mouseDy);
    void endInteract();
    bool useInventoryItem(ItemType type, AudioEngine& audio);

    bool canSeeAcrossBiomeSlab() const;
    bool hasVoxelSight(const Vec3& from, const Vec3& to) const;
    bool isEntityVisibleToPlayer(const Vec3& center, float halfWidth, float halfHeight) const;

    void gatherBillboards(std::vector<BillboardInstance>& out, float timeSec,
                          const Frustum* frustum = nullptr,
                          bool occludeWalls = false) const;
    void gatherRobots(std::vector<RobotRenderState>& out,
                      const Frustum* frustum = nullptr,
                      bool occludeWalls = false) const;
    void gatherRobotLights(std::vector<PointLight3D>& out) const;
    void gatherInteractables(std::vector<DoorRenderState>& outDoors,
                             std::vector<ItemRenderState>& outItems,
                             std::vector<MossRenderState>* outMoss = nullptr,
                             const Frustum* frustum = nullptr,
                             bool occludeWalls = false) const;
    void gatherCreatureTransforms(std::vector<Mat4>& outTransforms,
                                  const Frustum* frustum = nullptr,
                                  bool occludeWalls = false) const;
    void gatherCreatureSkinnedTransforms(std::vector<CreatureRenderInstance>& outInstances,
                                         const Frustum* frustum = nullptr,
                                         bool occludeWalls = false) const;
    void gatherSaberStagSkinnedTransforms(std::vector<StagRenderInstance>& outInstances,
                                          const Frustum* frustum = nullptr,
                                          bool occludeWalls = false) const;
    void gatherRatStalkerSkinnedTransforms(std::vector<RatStalkerRenderInstance>& outInstances,
                                           const Frustum* frustum = nullptr,
                                           bool occludeWalls = false) const;
    void spawnSaberStagsInLoadedRegions();
    void spawnRatStalkersInLoadedRegions();
    void updateRatStalkers(float dt, AudioEngine& audio);
    void damageRatStalker(RatStalker& st, float damage, const Vec3& hitDir,
                          const Vec3& attackerPos, AudioEngine& audio);
    void damageSaberStag(SaberStag& stag, float damage, const Vec3& hitDir,
                         const Vec3& attackerPos, AudioEngine& audio);
    void killSaberStagWithRagdoll(SaberStag& stag, const Vec3& impulseDir,
                                  float horizSpeed, AudioEngine& audio);
    void updatePlayerAnimation(float dt, const Vec3& prevPlayerPos, bool landedHard);
    void computePlayerBones(std::array<Mat4, PLAYER_BONE_COUNT>& outBones,
                            bool firstPersonView = false) const;
    bool gatherPlayerSkinnedTransform(PlayerRenderInstance& outInstance,
                                      bool firstPersonView) const;
    bool isThirdPersonViewActive() const;
    Vec3 renderCameraPos() const;
    Mat4 renderViewMatrix() const;
    Vec3 flashlightWorldOrigin() const;
    BackpackRenderState gatherBackpackState() const;
    void spawnRobotsInLoadedRegions();
    void syncLockersFromMap();
    int playerHiddenLockerIdx() const;

    // Pipe hazards & Blind Predator acoustic stimulus interface
    void emitAcousticStimulus(const Vec3& pos, float baseRadius, float loudness, AcousticStimulusKind kind);
    float querySteamAcousticMasking(const Vec3& pos) const;
    float effectiveAcousticRadius(const AcousticStimulus& ev, const Vec3& listenerPos) const;
    bool togglePipeValve(int hazardIdx, AudioEngine& audio);
    void updatePipeHazards(float dt, AudioEngine& audio);

    const char* currentBiomeName() const;
    BiomeType currentBiome() const;

    float raycastWorld(const Vec3& origin, const Vec3& dir, float maxDist,
                       Vec3* outNormal = nullptr, bool sightOnly = false) const;

private:
    void updateDoorsAndMinigames(float dt, AudioEngine& audio);
    void updateRobots(float dt, AudioEngine& audio);
    void updateRatEcology(float dt, AudioEngine& audio);
    void updateSaberStags(float dt, AudioEngine& audio);
    void initSaberStagRagdoll(SaberStag& stag, const Vec3& impulseDir, float impulseSpeed);
    void updateSaberStagRagdoll(SaberStag& stag, float dt);
    void updateSaberStagHooves(SaberStag& stag, float dt, AudioEngine& audio);
    void initRatRagdoll(WorldCreature& cr, const Vec3& impulseDir, float impulseSpeed);
    void killRatWithRagdoll(WorldCreature& cr, const Vec3& impulseDir,
                            float horizSpeed, float upLift, float rollMag);
    void updateDeadRatRagdoll(WorldCreature& cr, float dt,
                              float dxPlayer, float dzPlayer, float distPlayerSq);
    void updateRatMarkersAndPaws(WorldCreature& cr, float dt,
                                 const Vec3& prevPos, const std::vector<AABB>& localObs);
    void resolveNodeWorldCollisions(Vec3& p, Vec3& v, float r, float restitution,
                                    float friction, bool& outOnGround, float& outDoorHitSpeed,
                                    bool collideFloorItems) const;
};

} // namespace mega
