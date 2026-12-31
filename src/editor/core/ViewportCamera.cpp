#include "editor/core/ViewportCamera.hpp"
#include <algorithm>
#include <cmath>

namespace mega::editor {

void ViewportCamera::clampPitch() {
    const float limit = radians(89.0f);
    pitch = clampf(pitch, -limit, limit);
}

Vec3 ViewportCamera::forward() const {
    float cp = std::cos(pitch);
    return normalize(Vec3{std::cos(yaw) * cp, std::sin(pitch), std::sin(yaw) * cp});
}

Vec3 ViewportCamera::right() const {
    Vec3 r = cross(forward(), Vec3{0.0f, 1.0f, 0.0f});
    float len = length(r);
    if (len < 1e-5f) return Vec3{1.0f, 0.0f, 0.0f};
    return r / len;
}

Vec3 ViewportCamera::up() const {
    return normalize(cross(right(), forward()));
}

Mat4 ViewportCamera::viewMatrix() const {
    return Mat4::lookAt(pos, pos + forward(), Vec3{0.0f, 1.0f, 0.0f});
}

Mat4 ViewportCamera::projMatrix(float aspect) const {
    float safeAspect = std::max(0.05f, aspect);
    return Mat4::perspective(radians(fovDeg), safeAspect, nearPlane, farPlane);
}

Mat4 ViewportCamera::viewProjMatrix(float aspect) const {
    return projMatrix(aspect) * viewMatrix();
}

void ViewportCamera::syncOrbitFromPos() {
    Vec3 fwd = forward();
    orbitTarget = pos + fwd * std::max(1.0f, orbitDist);
}

void ViewportCamera::flyMove(float fwdInput, float rightInput, float upInput, float dt, float speedMult) {
    framing_ = false;
    Vec3 delta = forward() * fwdInput + right() * rightInput + Vec3{0.0f, 1.0f, 0.0f} * upInput;
    if (lengthSq(delta) > 1e-8f) {
        pos += delta * (moveSpeed * speedMult * dt);
        syncOrbitFromPos();
    }
}

void ViewportCamera::flyLook(float dxPixels, float dyPixels, float sensitivity) {
    framing_ = false;
    yaw += dxPixels * sensitivity;
    pitch -= dyPixels * sensitivity;
    clampPitch();
    syncOrbitFromPos();
}

void ViewportCamera::orbit(float dxPixels, float dyPixels, float sensitivity) {
    framing_ = false;
    orbitDist = std::max(0.8f, length(pos - orbitTarget));
    yaw += dxPixels * sensitivity;
    pitch -= dyPixels * sensitivity;
    clampPitch();
    pos = orbitTarget - forward() * orbitDist;
}

void ViewportCamera::pan(float dxPixels, float dyPixels, float sensitivity) {
    framing_ = false;
    float scale = std::max(0.25f, orbitDist * 0.12f) * sensitivity;
    Vec3 delta = right() * (-dxPixels * scale) + up() * (dyPixels * scale);
    pos += delta;
    orbitTarget += delta;
}

void ViewportCamera::zoom(float wheelDelta) {
    framing_ = false;
    float step = std::max(0.4f, orbitDist * 0.12f) * wheelDelta;
    Vec3 fwd = forward();
    pos += fwd * step;
    orbitDist = std::max(0.6f, orbitDist - step);
}

void ViewportCamera::lookAtPoint(const Vec3& eye, const Vec3& target) {
    framing_ = false;
    pos = eye;
    orbitTarget = target;
    Vec3 d = target - eye;
    orbitDist = std::max(0.6f, length(d));
    Vec3 n = normalize(d);
    if (lengthSq(n) > 1e-6f) {
        yaw = std::atan2(n.z, n.x);
        pitch = std::asin(clampf(n.y, -0.999f, 0.999f));
        clampPitch();
    }
}

void ViewportCamera::frameAABB(const AABB& bounds, bool smooth) {
    Vec3 center = (bounds.min + bounds.max) * 0.5f;
    Vec3 ext = (bounds.max - bounds.min) * 0.5f;
    float radius = std::max(0.75f, length(ext));
    float halfFov = radians(fovDeg * 0.5f);
    float dist = std::clamp((radius / std::max(0.1f, std::sin(halfFov))) * 1.15f, 2.2f, 80.0f);

    Vec3 dir = forward();
    if (lengthSq(dir) < 1e-6f) dir = normalize(Vec3{-0.6f, -0.5f, -0.6f});
    Vec3 goalPos = center - dir * dist;

    if (!smooth) {
        lookAtPoint(goalPos, center);
        return;
    }

    framing_ = true;
    frameGoalPos_ = goalPos;
    frameGoalTarget_ = center;
    Vec3 n = normalize(center - goalPos);
    frameGoalYaw_ = std::atan2(n.z, n.x);
    frameGoalPitch_ = std::asin(clampf(n.y, -0.999f, 0.999f));
}

void ViewportCamera::update(float dt) {
    if (!framing_) return;
    float t = 1.0f - std::exp(-12.0f * std::max(0.0f, dt));
    pos = pos + (frameGoalPos_ - pos) * t;
    orbitTarget = orbitTarget + (frameGoalTarget_ - orbitTarget) * t;
    yaw += wrapAnglePi(frameGoalYaw_ - yaw) * t;
    pitch += (frameGoalPitch_ - pitch) * t;
    clampPitch();
    orbitDist = std::max(0.6f, length(pos - orbitTarget));

    if (lengthSq(frameGoalPos_ - pos) < 1e-4f && lengthSq(frameGoalTarget_ - orbitTarget) < 1e-4f) {
        pos = frameGoalPos_;
        orbitTarget = frameGoalTarget_;
        yaw = frameGoalYaw_;
        pitch = frameGoalPitch_;
        framing_ = false;
    }
}

void ViewportCamera::screenToWorldRay(float u, float v, float aspect, Vec3& outOrigin, Vec3& outDir) const {
    float ndcX = u * 2.0f - 1.0f;
    float ndcY = 1.0f - v * 2.0f;
    float tanHalf = std::tan(radians(fovDeg) * 0.5f);
    float safeAspect = std::max(0.05f, aspect);

    Vec3 fwd = forward();
    Vec3 rgt = right();
    Vec3 uDir = up();

    outOrigin = pos;
    outDir = normalize(fwd + rgt * (ndcX * safeAspect * tanHalf) + uDir * (ndcY * tanHalf));
}

} // namespace mega::editor
