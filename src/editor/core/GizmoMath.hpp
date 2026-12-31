#pragma once

#include "core/Math3D.hpp"
#include <cstdint>

namespace mega::editor {

enum class GridSnapMode : uint8_t {
    Snap5cm  = 0, // 0.05 m (MEGA PropBox spatial grid)
    Snap25cm = 1, // 0.25 m
    Snap1m   = 2, // 1.00 m (MEGA voxel grid)
    Free     = 3
};

enum class GizmoMode : uint8_t {
    Select    = 0,
    Translate = 1,
    Rotate    = 2,
    Scale     = 3
};

enum class GizmoSpace : uint8_t {
    World = 0,
    Local = 1
};

enum class GizmoAxis : uint8_t {
    None = 0,
    X,
    Y,
    Z,
    XY,
    XZ,
    YZ
};

float snapStepMeters(GridSnapMode mode);
const char* gridSnapLabel(GridSnapMode mode);
float snapValue(float v, GridSnapMode mode);
Vec3 snapVec3(const Vec3& v, GridSnapMode mode);
float snapAngleDeg(float deg, float stepDeg = 15.0f);

// Intersects ray (origin + t * dir) with infinite plane (planeOrigin, planeNormal).
bool rayPlaneIntersect(const Vec3& rayOrigin, const Vec3& rayDir,
                       const Vec3& planeOrigin, const Vec3& planeNormal,
                       Vec3& outHit);

// Returns closest scalar parameter s along axis (axisOrigin + s * axisDir) to ray.
float rayClosestAxisParam(const Vec3& rayOrigin, const Vec3& rayDir,
                          const Vec3& axisOrigin, const Vec3& axisDir);

// Distance from a ray to a 3D line segment [segA, segB], plus closest ray t and segment u in [0,1].
float raySegmentDistance(const Vec3& rayOrigin, const Vec3& rayDir,
                         const Vec3& segA, const Vec3& segB,
                         float* outRayT = nullptr, float* outSegU = nullptr);

// Picks which 3D gizmo axis/plane handle the ray hits, scaled by camera distance.
GizmoAxis pickGizmoAxis(const Vec3& rayOrigin, const Vec3& rayDir,
                        const Vec3& gizmoOrigin, GizmoMode mode,
                        float gizmoScale);

// Computes axis direction for X/Y/Z.
Vec3 gizmoAxisDirection(GizmoAxis axis);

// Computes translation delta along an active GizmoAxis between start and current ray.
Vec3 computeAxisTranslateDelta(const Vec3& startRayOrigin, const Vec3& startRayDir,
                               const Vec3& curRayOrigin, const Vec3& curRayDir,
                               const Vec3& gizmoOrigin, GizmoAxis axis);

// Computes signed rotation delta (degrees) around Y/X/Z axis from two rays projected onto the rotation plane.
float computeAxisRotateDeltaDeg(const Vec3& startRayOrigin, const Vec3& startRayDir,
                                const Vec3& curRayOrigin, const Vec3& curRayDir,
                                const Vec3& gizmoOrigin, GizmoAxis axis);

} // namespace mega::editor
