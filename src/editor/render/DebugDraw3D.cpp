#include "editor/render/DebugDraw3D.hpp"
#include <cmath>

namespace mega::editor {

namespace {

const char* kDebugLineVert = R"GLSL(
#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aCol;
uniform mat4 uViewProj;
out vec3 vCol;
void main() {
    vCol = aCol;
    gl_Position = uViewProj * vec4(aPos, 1.0);
}
)GLSL";

const char* kDebugLineFrag = R"GLSL(
#version 330 core
in vec3 vCol;
out vec4 FragColor;
void main() {
    FragColor = vec4(vCol, 1.0);
}
)GLSL";

} // namespace

DebugDraw3D::~DebugDraw3D() {
    if (vbo_) { glDeleteBuffers(1, &vbo_); vbo_ = 0; }
    if (vao_) { glDeleteVertexArrays(1, &vao_); vao_ = 0; }
}

bool DebugDraw3D::init() {
    if (!shader_.compile(kDebugLineVert, kDebugLineFrag)) return false;
    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)(3 * sizeof(float)));
    glBindVertexArray(0);
    return true;
}

void DebugDraw3D::clear() {
    depthVerts_.clear();
    xrayVerts_.clear();
}

void DebugDraw3D::line(const Vec3& a, const Vec3& b, const Vec3& color, bool xray) {
    auto& dst = xray ? xrayVerts_ : depthVerts_;
    dst.push_back({a.x, a.y, a.z, color.x, color.y, color.z});
    dst.push_back({b.x, b.y, b.z, color.x, color.y, color.z});
}

void DebugDraw3D::aabb(const AABB& b, const Vec3& c, bool xray) {
    Vec3 p000{b.min.x, b.min.y, b.min.z}, p100{b.max.x, b.min.y, b.min.z};
    Vec3 p010{b.min.x, b.max.y, b.min.z}, p110{b.max.x, b.max.y, b.min.z};
    Vec3 p001{b.min.x, b.min.y, b.max.z}, p101{b.max.x, b.min.y, b.max.z};
    Vec3 p011{b.min.x, b.max.y, b.max.z}, p111{b.max.x, b.max.y, b.max.z};
    line(p000, p100, c, xray); line(p100, p101, c, xray); line(p101, p001, c, xray); line(p001, p000, c, xray);
    line(p010, p110, c, xray); line(p110, p111, c, xray); line(p111, p011, c, xray); line(p011, p010, c, xray);
    line(p000, p010, c, xray); line(p100, p110, c, xray); line(p101, p111, c, xray); line(p001, p011, c, xray);
}

void DebugDraw3D::gridXZ(float minX, float maxX, float minZ, float maxZ, float y,
                         float step, const Vec3& minorCol, const Vec3& majorCol, int majorEvery) {
    if (step <= 1e-4f) return;
    int ix = 0;
    for (float x = minX; x <= maxX + 1e-4f; x += step, ++ix) {
        bool major = (majorEvery > 0 && (ix % majorEvery == 0));
        line({x, y, minZ}, {x, y, maxZ}, major ? majorCol : minorCol, false);
    }
    int iz = 0;
    for (float z = minZ; z <= maxZ + 1e-4f; z += step, ++iz) {
        bool major = (majorEvery > 0 && (iz % majorEvery == 0));
        line({minX, y, z}, {maxX, y, z}, major ? majorCol : minorCol, false);
    }
}

void DebugDraw3D::circle(const Vec3& center, const Vec3& normal, float radius,
                         const Vec3& color, int segments, bool xray) {
    Vec3 n = normalize(normal);
    Vec3 ref = (std::abs(n.y) < 0.9f) ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
    Vec3 u = normalize(cross(n, ref));
    Vec3 v = cross(n, u);
    Vec3 prev = center + u * radius;
    for (int i = 1; i <= segments; ++i) {
        float a = (2.0f * PI * static_cast<float>(i)) / static_cast<float>(segments);
        Vec3 cur = center + (u * std::cos(a) + v * std::sin(a)) * radius;
        line(prev, cur, color, xray);
        prev = cur;
    }
}

void DebugDraw3D::sphere(const Vec3& center, float radius, const Vec3& color, int segments, bool xray) {
    circle(center, {1.0f, 0.0f, 0.0f}, radius, color, segments, xray);
    circle(center, {0.0f, 1.0f, 0.0f}, radius, color, segments, xray);
    circle(center, {0.0f, 0.0f, 1.0f}, radius, color, segments, xray);
}

void DebugDraw3D::arrow(const Vec3& from, const Vec3& to, const Vec3& color, float headLen, bool xray) {
    line(from, to, color, xray);
    Vec3 d = to - from;
    float len = length(d);
    if (len < 1e-4f) return;
    Vec3 dir = d / len;
    Vec3 ref = (std::abs(dir.y) < 0.9f) ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
    Vec3 side = normalize(cross(dir, ref));
    Vec3 up = cross(side, dir);
    float hl = std::min(headLen, len * 0.4f);
    Vec3 base = to - dir * hl;
    line(to, base + side * (hl * 0.45f), color, xray);
    line(to, base - side * (hl * 0.45f), color, xray);
    line(to, base + up * (hl * 0.45f), color, xray);
    line(to, base - up * (hl * 0.45f), color, xray);
}

void DebugDraw3D::gizmo(const Vec3& origin, GizmoMode mode, float scale,
                        GizmoAxis hovered, GizmoAxis active) {
    if (mode == GizmoMode::Select) return;
    const Vec3 colX{0.88f, 0.32f, 0.32f};
    const Vec3 colY{0.32f, 0.77f, 0.42f};
    const Vec3 colZ{0.29f, 0.56f, 0.89f};
    const Vec3 colHi{1.00f, 0.90f, 0.28f};

    auto axisCol = [&](GizmoAxis ax, const Vec3& base) {
        return (active == ax || hovered == ax) ? colHi : base;
    };

    if (mode == GizmoMode::Rotate) {
        circle(origin, {1.0f, 0.0f, 0.0f}, scale, axisCol(GizmoAxis::X, colX), 36, true);
        circle(origin, {0.0f, 1.0f, 0.0f}, scale, axisCol(GizmoAxis::Y, colY), 36, true);
        circle(origin, {0.0f, 0.0f, 1.0f}, scale, axisCol(GizmoAxis::Z, colZ), 36, true);
        return;
    }

    if (mode == GizmoMode::Translate) {
        arrow(origin, origin + Vec3{scale, 0.0f, 0.0f}, axisCol(GizmoAxis::X, colX), scale * 0.16f, true);
        arrow(origin, origin + Vec3{0.0f, scale, 0.0f}, axisCol(GizmoAxis::Y, colY), scale * 0.16f, true);
        arrow(origin, origin + Vec3{0.0f, 0.0f, scale}, axisCol(GizmoAxis::Z, colZ), scale * 0.16f, true);

        // Planar handles (XZ, XY, YZ)
        float p0 = scale * 0.24f;
        float p1 = scale * 0.48f;
        auto quad = [&](const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d, const Vec3& col) {
            line(a, b, col, true); line(b, c, col, true); line(c, d, col, true); line(d, a, col, true);
        };
        quad(origin + Vec3{p0, 0, p0}, origin + Vec3{p1, 0, p0}, origin + Vec3{p1, 0, p1}, origin + Vec3{p0, 0, p1},
             axisCol(GizmoAxis::XZ, colY));
        quad(origin + Vec3{p0, p0, 0}, origin + Vec3{p1, p0, 0}, origin + Vec3{p1, p1, 0}, origin + Vec3{p0, p1, 0},
             axisCol(GizmoAxis::XY, colZ));
        quad(origin + Vec3{0, p0, p0}, origin + Vec3{0, p1, p0}, origin + Vec3{0, p1, p1}, origin + Vec3{0, p0, p1},
             axisCol(GizmoAxis::YZ, colX));
        return;
    }

    if (mode == GizmoMode::Scale) {
        float tip = scale * 0.07f;
        auto axisBox = [&](const Vec3& dir, const Vec3& col) {
            Vec3 end = origin + dir * scale;
            line(origin, end, col, true);
            aabb({end - Vec3{tip, tip, tip}, end + Vec3{tip, tip, tip}}, col, true);
        };
        axisBox({1.0f, 0.0f, 0.0f}, axisCol(GizmoAxis::X, colX));
        axisBox({0.0f, 1.0f, 0.0f}, axisCol(GizmoAxis::Y, colY));
        axisBox({0.0f, 0.0f, 1.0f}, axisCol(GizmoAxis::Z, colZ));
    }
}

void DebugDraw3D::drawBatch(const std::vector<Vertex>& verts, const Mat4& viewProj, bool depthTest) {
    if (verts.empty()) return;
    if (depthTest) glEnable(GL_DEPTH_TEST);
    else glDisable(GL_DEPTH_TEST);

    shader_.use();
    shader_.setMat4("uViewProj", viewProj);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * sizeof(Vertex)),
                 verts.data(), GL_DYNAMIC_DRAW);
    glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(verts.size()));
    glBindVertexArray(0);
}

void DebugDraw3D::flush(const Mat4& viewProj) {
    drawBatch(depthVerts_, viewProj, true);
    drawBatch(xrayVerts_, viewProj, false);
    glEnable(GL_DEPTH_TEST);
}

} // namespace mega::editor
