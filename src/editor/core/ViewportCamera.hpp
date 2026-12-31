#pragma once

#include "core/Math3D.hpp"

namespace mega::editor {

// Headless 3D editor camera supporting Flycam (RMB+WASD/QE), Orbit (Alt+LMB),
// Pan (MMB), Zoom (Scroll), smooth Frame-AABB focusing, and screen-to-world raycasting.
class ViewportCamera {
public:
    Vec3 pos{8.0f, 8.5f, 10.0f};
    float yaw = -2.3f;
    float pitch = -0.58f;
    float fovDeg = 58.0f;
    float nearPlane = 0.08f;
    float farPlane = 400.0f;
    float moveSpeed = 10.0f;

    Vec3 orbitTarget{2.0f, 1.5f, 2.0f};
    float orbitDist = 11.0f;

    Vec3 forward() const;
    Vec3 right() const;
    Vec3 up() const;

    Mat4 viewMatrix() const;
    Mat4 projMatrix(float aspect) const;
    Mat4 viewProjMatrix(float aspect) const;

    void flyMove(float fwdInput, float rightInput, float upInput, float dt, float speedMult = 1.0f);
    void flyLook(float dxPixels, float dyPixels, float sensitivity = 0.0055f);
    void orbit(float dxPixels, float dyPixels, float sensitivity = 0.0065f);
    void pan(float dxPixels, float dyPixels, float sensitivity = 0.012f);
    void zoom(float wheelDelta);

    // Smoothly frames the given AABB (or immediately when smooth=false).
    void frameAABB(const AABB& bounds, bool smooth = true);
    void lookAtPoint(const Vec3& eye, const Vec3& target);
    void update(float dt);

    // Converts normalized viewport UV in [0,1]x[0,1] (top-left origin) to a world-space ray.
    void screenToWorldRay(float u, float v, float aspect, Vec3& outOrigin, Vec3& outDir) const;

private:
    bool framing_ = false;
    Vec3 frameGoalPos_{};
    Vec3 frameGoalTarget_{};
    float frameGoalYaw_ = 0.0f;
    float frameGoalPitch_ = 0.0f;

    void clampPitch();
    void syncOrbitFromPos();
};

} // namespace mega::editor
