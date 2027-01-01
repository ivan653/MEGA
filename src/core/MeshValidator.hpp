#pragma once

#include "core/Math3D.hpp"
#include "core/ObjLoader.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace mega {

enum class ModelSkinProfile : uint8_t {
    HornedRat = 0,
    HumanoidExplorer = 1,
    RigidSingleBone = 2,
    SaberStag = 3,
    RatStalker = 4
};

struct SkinVertexWeight {
    float b0 = 0.0f;
    float b1 = 0.0f;
    float w0 = 1.0f;
    float w1 = 0.0f;
};

enum class ValidationSeverity : uint8_t {
    Warning = 0,
    Error = 1
};

struct ValidationIssue {
    ValidationSeverity severity = ValidationSeverity::Warning;
    std::string code;
    std::string message;
};

struct IslandTopologyInfo {
    int islandId = 0;
    size_t vertexCount = 0;
    size_t triangleCount = 0;
    size_t openBoundaryEdges = 0;
    size_t nonManifoldEdges = 0;
    float signedVolume = 0.0f;
    float nearestOtherIslandGap = 0.0f; // 0 if intersecting/embedded, >0 if separated by air gap (meters)
    int nearestOtherIslandId = -1;
    AABB bounds{{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
};

struct TopologyValidationConfig {
    bool requireGrounded = true;           // bounds.min.y ~ 0.0
    float groundTolerance = 0.002f;        // 2 mm
    bool requireWatertightIslands = true;  // Warn on open boundary holes
    bool checkIslandGaps = true;           // Warn when a sub-part floats away from parent body
    float maxAllowedIslandGap = 0.004f;    // 4 mm air gap threshold between adjacent parts
    bool checkBilateralSymmetry = true;    // Check (-x, y, z) mirror vertices
    float symmetryTolerance = 0.003f;      // 3 mm tolerance for mirrored vertices
    float maxAllowedAsymmetryRatio = 0.02f;// Allow up to 2% unmatched welded verts unless strict
    float normalDotThreshold = 0.92f;      // dot(geometricNormal, vn) minimum
    float maxAspectRatio = 85.0f;          // Warn on extreme sliver triangles
    bool checkGridCellAlignment = false;   // Optional check that AABB size is multiple of 0.05m
    float gridCellSize = 0.05f;
    float gridCellTolerance = 0.006f;
};

struct JointSocketConstraint {
    std::string name;
    int parentBone = 0;
    int childBone = 1;
    Vec3 restPivot{};
    float maxDislocation = 0.006f; // 6 mm max separation between parent & child joint pivots
};

struct AnimationPoseSample {
    std::string name;
    std::vector<Mat4> bones;
    Vec3 rootPos{0.0f, 0.0f, 0.0f}; // World root for temporal limb-velocity check
    float dt = 0.0f;                // >0 if consecutive frame in a continuous clip
    float expectedUniformScale = 1.0f; // e.g. <1 during burrow tuck, 1.0 normally
};

struct AnimationValidationConfig {
    int boneCount = 13;
    std::vector<int> allowedZeroScaleBones; // e.g. bone 2 (Head) in 1st-person view
    float maxBoneScale = 1.38f;
    float minBoneScale = 0.62f;
    float maxBoneShearCos = 0.10f;          // Max |dot(col_i, col_j)| / (|col_i| |col_j|)
    float maxRigidEdgeStretch = 1.08f;      // Edges whose endpoints have identical bone weights
    float minRigidEdgeCompress = 0.92f;
    float maxBlendedEdgeStretch = 1.55f;    // Edges across smooth blended joints (waist/spine/tail)
    float minBlendedEdgeCompress = 0.45f;   // Catches candy-wrapper pinch collapse
    float maxAreaStretch = 2.35f;
    float minAreaCompress = 0.20f;
    float minNormalConsistencyDot = -0.10f; // Catches folded/inverted skinning triangles
    float maxLocalVertexSpeed = 24.0f;      // m/s in root-local space -> catches 1-frame IK pole flips!
    std::vector<JointSocketConstraint> jointConstraints;
};

struct ValidationReport {
    std::string subjectName;
    size_t triangleCount = 0;
    size_t weldedVertexCount = 0;
    size_t islandCount = 0;
    float maxIslandGapMeters = 0.0f;
    float maxObservedEdgeStretch = 1.0f;
    float minObservedEdgeStretch = 1.0f;
    float maxObservedJointError = 0.0f;
    float maxObservedLocalSpeed = 0.0f;
    size_t invertedAnimTriangles = 0;
    std::vector<IslandTopologyInfo> islands;
    std::vector<ValidationIssue> issues;

    size_t errorCount() const;
    size_t warningCount() const;
    bool hasErrors() const { return errorCount() > 0; }
    bool hasWarnings() const { return warningCount() > 0; }
    bool ok() const { return !hasErrors(); }
    std::string formatSummary(bool includeDetails = true) const;
};

class MeshValidator {
public:
    // Shared CPU vertex island clustering & bone-weight generator (used by both GPU ModelRenderer & CPU tests!)
    static void computeSkinWeights(const ObjModelData& model,
                                   ModelSkinProfile profile,
                                   std::vector<SkinVertexWeight>& outWeights);

    // Stage A: Static 3D Mesh Topology, Watertightness, Inter-Island Air Gaps, Symmetry & Normals
    static ValidationReport analyzeTopology(const ObjModelData& model,
                                            const std::string& modelName,
                                            const TopologyValidationConfig& cfg = {});

    // Stage B: Procedural Animation LBS Deformation, Stretching, Pinching, Joint Dislocation & IK Popping
    static ValidationReport analyzeAnimation(const ObjModelData& model,
                                             const std::vector<SkinVertexWeight>& weights,
                                             const std::vector<AnimationPoseSample>& poses,
                                             const std::string& animName,
                                             const AnimationValidationConfig& cfg = {});

    // Standard joint constraints for the 13-bone HumanoidExplorer rig
    static std::vector<JointSocketConstraint> humanoidExplorerJointConstraints();

    // Standard joint constraints for the 12-bone SaberStag rig
    static std::vector<JointSocketConstraint> saberStagJointConstraints();
};

} // namespace mega
