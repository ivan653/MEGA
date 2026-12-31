#pragma once

#include "core/Math3D.hpp"
#include "editor/core/GizmoMath.hpp"
#include "render/Shader.hpp"
#include <epoxy/gl.h>
#include <vector>

namespace mega::editor {

// Batched OpenGL 3.3 Core 3D debug line & gizmo renderer with depth-tested and X-ray passes.
class DebugDraw3D {
public:
    DebugDraw3D() = default;
    ~DebugDraw3D();

    DebugDraw3D(const DebugDraw3D&) = delete;
    DebugDraw3D& operator=(const DebugDraw3D&) = delete;

    bool init();
    void clear();

    void line(const Vec3& a, const Vec3& b, const Vec3& color, bool xray = false);
    void aabb(const AABB& box, const Vec3& color, bool xray = false);
    void gridXZ(float minX, float maxX, float minZ, float maxZ, float y,
                float step, const Vec3& minorCol, const Vec3& majorCol, int majorEvery = 4);
    void circle(const Vec3& center, const Vec3& normal, float radius,
                const Vec3& color, int segments = 32, bool xray = false);
    void sphere(const Vec3& center, float radius, const Vec3& color, int segments = 20, bool xray = false);
    void arrow(const Vec3& from, const Vec3& to, const Vec3& color, float headLen = 0.18f, bool xray = false);
    void gizmo(const Vec3& origin, GizmoMode mode, float scale,
               GizmoAxis hovered, GizmoAxis active);

    void flush(const Mat4& viewProj);

private:
    struct Vertex {
        float x, y, z;
        float r, g, b;
    };

    Shader shader_;
    GLuint vao_ = 0;
    GLuint vbo_ = 0;
    std::vector<Vertex> depthVerts_;
    std::vector<Vertex> xrayVerts_;

    void drawBatch(const std::vector<Vertex>& verts, const Mat4& viewProj, bool depthTest);
};

} // namespace mega::editor
