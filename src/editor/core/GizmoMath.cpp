#include "editor/core/GizmoMath.hpp"
#include <algorithm>
#include <cmath>

namespace mega::editor {

float snapStepMeters(GridSnapMode mode) {
    switch (mode) {
        case GridSnapMode::Snap5cm:  return 0.05f;
        case GridSnapMode::Snap25cm: return 0.25f;
        case GridSnapMode::Snap1m:   return 1.00f;
        case GridSnapMode::Free:     return 0.0f;
    }
    return 0.05f;
}

const char* gridSnapLabel(GridSnapMode mode) {
    switch (mode) {
        case GridSnapMode::Snap5cm:  return "5 cm";
        case GridSnapMode::Snap25cm: return "25 cm";
        case GridSnapMode::Snap1m:   return "1.0 m";
        case GridSnapMode::Free:     return "Free";
    }
    return "5 cm";
}

float snapValue(float v, GridSnapMode mode) {
    float step = snapStepMeters(mode);
    if (step <= 0.0f) return v;
    return std::round(v / step) * step;
}

Vec3 snapVec3(const Vec3& v, GridSnapMode mode) {
    return {snapValue(v.x, mode), snapValue(v.y, mode), snapValue(v.z, mode)};
}

float snapAngleDeg(float deg, float stepDeg) {
    if (stepDeg <= 0.0f) return deg;
    return std::round(deg / stepDeg) * stepDeg;
}

bool rayPlaneIntersect(const Vec3& rayOrigin, const Vec3& rayDir,
                       const Vec3& planeOrigin, const Vec3& planeNormal,
                       Vec3& outHit) {
    float denom = dot(rayDir, planeNormal);
    if (std::abs(denom) < 1e-6f) return false;
    float t = dot(planeOrigin - rayOrigin, planeNormal) / denom;
    if (t < 0.0f) return false;
    outHit = rayOrigin + rayDir * t;
    return true;
}

float rayClosestAxisParam(const Vec3& rayOrigin, const Vec3& rayDir,
                          const Vec3& axisOrigin, const Vec3& axisDir) {
    Vec3 d1 = normalize(rayDir);
    Vec3 d2 = normalize(axisDir);
    Vec3 r = rayOrigin - axisOrigin;
    float a = dot(d1, d1);
    float b = dot(d1, d2);
    float c = dot(d2, d2);
    float d = dot(d1, r);
    float e = dot(d2, r);
    float denom = a * c - b * b;
    if (std::abs(denom) < 1e-6f) return 0.0f;
    return (a * e - b * d) / denom;
}

float raySegmentDistance(const Vec3& rayOrigin, const Vec3& rayDir,
                         const Vec3& segA, const Vec3& segB,
                         float* outRayT, float* outSegU) {
    Vec3 u = normalize(rayDir);
    Vec3 v = segB - segA;
    Vec3 w = rayOrigin - segA;
    float a = dot(u, u);
    float b = dot(u, v);
    float c = dot(v, v);
    float d = dot(u, w);
    float e = dot(v, w);
    float denom = a * c - b * b;

    float sc = 0.0f;
    float tc = 0.0f;
    if (denom < 1e-7f) {
        tc = (c > 1e-7f) ? clampf(e / c, 0.0f, 1.0f) : 0.0f;
        sc = std::max(0.0f, b * tc - d);
    } else {
        sc = (b * e - c * d) / denom;
        tc = (a * e - b * d) / denom;
        if (sc < 0.0f) {
            sc = 0.0f;
            tc = (c > 1e-7f) ? clampf(e / c, 0.0f, 1.0f) : 0.0f;
        }
        if (tc < 0.0f) {
            tc = 0.0f;
            sc = std::max(0.0f, -d / a);
        } else if (tc > 1.0f) {
            tc = 1.0f;
            sc = std::max(0.0f, (b - d) / a);
        }
    }

    if (outRayT) *outRayT = sc;
    if (outSegU) *outSegU = tc;
    Vec3 p1 = rayOrigin + u * sc;
    Vec3 p2 = segA + v * tc;
    return length(p1 - p2);
}

Vec3 gizmoAxisDirection(GizmoAxis axis) {
    switch (axis) {
        case GizmoAxis::X: return {1.0f, 0.0f, 0.0f};
        case GizmoAxis::Y: return {0.0f, 1.0f, 0.0f};
        case GizmoAxis::Z: return {0.0f, 0.0f, 1.0f};
        default:           return {0.0f, 1.0f, 0.0f};
    }
}

GizmoAxis pickGizmoAxis(const Vec3& rayOrigin, const Vec3& rayDir,
                        const Vec3& gizmoOrigin, GizmoMode mode,
                        float gizmoScale) {
    if (mode == GizmoMode::Select) return GizmoAxis::None;
    float s = std::max(0.25f, gizmoScale);

    if (mode == GizmoMode::Rotate) {
        // Test intersection with the 3 rotation rings of radius s
        const float ringTol = s * 0.18f;
        float bestErr = ringTol;
        GizmoAxis best = GizmoAxis::None;
        const GizmoAxis axes[3] = {GizmoAxis::X, GizmoAxis::Y, GizmoAxis::Z};
        for (GizmoAxis ax : axes) {
            Vec3 n = gizmoAxisDirection(ax);
            Vec3 hit;
            if (rayPlaneIntersect(rayOrigin, rayDir, gizmoOrigin, n, hit)) {
                float r = length(hit - gizmoOrigin);
                float err = std::abs(r - s);
                if (err < bestErr) {
                    bestErr = err;
                    best = ax;
                }
            }
        }
        return best;
    }

    // Translate / Scale: check planar handles first (for Translate)
    if (mode == GizmoMode::Translate) {
        const float pMin = s * 0.22f;
        const float pMax = s * 0.52f;
        struct PlaneCheck { GizmoAxis axis; Vec3 normal; int a; int b; };
        const PlaneCheck checks[3] = {
            {GizmoAxis::XZ, {0.0f, 1.0f, 0.0f}, 0, 2},
            {GizmoAxis::XY, {0.0f, 0.0f, 1.0f}, 0, 1},
            {GizmoAxis::YZ, {1.0f, 0.0f, 0.0f}, 1, 2},
        };
        float bestT = 1e9f;
        GizmoAxis bestPlane = GizmoAxis::None;
        for (const auto& pc : checks) {
            Vec3 hit;
            if (rayPlaneIntersect(rayOrigin, rayDir, gizmoOrigin, pc.normal, hit)) {
                Vec3 rel = hit - gizmoOrigin;
                float coords[3] = {rel.x, rel.y, rel.z};
                if (coords[pc.a] >= pMin && coords[pc.a] <= pMax &&
                    coords[pc.b] >= pMin && coords[pc.b] <= pMax) {
                    float t = length(hit - rayOrigin);
                    if (t < bestT) {
                        bestT = t;
                        bestPlane = pc.axis;
                    }
                }
            }
        }
        if (bestPlane != GizmoAxis::None) return bestPlane;
    }

    // Check 1D X, Y, Z shafts
    const float hitRadius = s * 0.15f;
    float bestDist = hitRadius;
    GizmoAxis best = GizmoAxis::None;
    const GizmoAxis axes[3] = {GizmoAxis::X, GizmoAxis::Y, GizmoAxis::Z};
    for (GizmoAxis ax : axes) {
        Vec3 dir = gizmoAxisDirection(ax);
        float d = raySegmentDistance(rayOrigin, rayDir, gizmoOrigin + dir * (s * 0.10f), gizmoOrigin + dir * s);
        if (d < bestDist) {
            bestDist = d;
            best = ax;
        }
    }
    return best;
}

Vec3 computeAxisTranslateDelta(const Vec3& startRayOrigin, const Vec3& startRayDir,
                               const Vec3& curRayOrigin, const Vec3& curRayDir,
                               const Vec3& gizmoOrigin, GizmoAxis axis) {
    if (axis == GizmoAxis::X || axis == GizmoAxis::Y || axis == GizmoAxis::Z) {
        Vec3 dir = gizmoAxisDirection(axis);
        float s0 = rayClosestAxisParam(startRayOrigin, startRayDir, gizmoOrigin, dir);
        float s1 = rayClosestAxisParam(curRayOrigin, curRayDir, gizmoOrigin, dir);
        return dir * (s1 - s0);
    }

    Vec3 normal{0.0f, 1.0f, 0.0f};
    if (axis == GizmoAxis::XY) normal = {0.0f, 0.0f, 1.0f};
    else if (axis == GizmoAxis::YZ) normal = {1.0f, 0.0f, 0.0f};

    Vec3 h0, h1;
    if (rayPlaneIntersect(startRayOrigin, startRayDir, gizmoOrigin, normal, h0) &&
        rayPlaneIntersect(curRayOrigin, curRayDir, gizmoOrigin, normal, h1)) {
        return h1 - h0;
    }
    return {};
}

float computeAxisRotateDeltaDeg(const Vec3& startRayOrigin, const Vec3& startRayDir,
                                const Vec3& curRayOrigin, const Vec3& curRayDir,
                                const Vec3& gizmoOrigin, GizmoAxis axis) {
    Vec3 normal = gizmoAxisDirection(axis);
    Vec3 h0, h1;
    if (!rayPlaneIntersect(startRayOrigin, startRayDir, gizmoOrigin, normal, h0) ||
        !rayPlaneIntersect(curRayOrigin, curRayDir, gizmoOrigin, normal, h1)) {
        return 0.0f;
    }
    Vec3 v0 = normalize(h0 - gizmoOrigin);
    Vec3 v1 = normalize(h1 - gizmoOrigin);
    if (lengthSq(v0) < 1e-6f || lengthSq(v1) < 1e-6f) return 0.0f;

    float cosA = clampf(dot(v0, v1), -1.0f, 1.0f);
    float sinA = dot(normal, cross(v0, v1));
    return std::atan2(sinA, cosA) * (180.0f / PI);
}

} // namespace mega::editor
