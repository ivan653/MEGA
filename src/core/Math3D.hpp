#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace mega {

inline constexpr float PI = 3.14159265358979323846f;

inline float radians(float deg) { return deg * (PI / 180.0f); }
inline float clampf(float v, float lo, float hi) { return std::max(lo, std::min(hi, v)); }
inline float wrapAnglePi(float a) {
    while (a > PI) a -= 2.0f * PI;
    while (a < -PI) a += 2.0f * PI;
    return a;
}

struct Vec2 {
    float x = 0.0f, y = 0.0f;
    Vec2() = default;
    Vec2(float x, float y) : x(x), y(y) {}
    Vec2 operator+(const Vec2& o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(const Vec2& o) const { return {x - o.x, y - o.y}; }
    Vec2 operator*(float s) const { return {x * s, y * s}; }
};

struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    Vec3() = default;
    Vec3(float x, float y, float z) : x(x), y(y), z(z) {}

    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator-() const { return {-x, -y, -z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3 operator/(float s) const { return {x / s, y / s, z / s}; }
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3& operator-=(const Vec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    Vec3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }
};

inline float dot(const Vec3& a, const Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline Vec3 cross(const Vec3& a, const Vec3& b) {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

inline float lengthSq(const Vec3& v) { return dot(v, v); }
inline float length(const Vec3& v) { return std::sqrt(lengthSq(v)); }

inline Vec3 normalize(const Vec3& v) {
    float len = length(v);
    if (len < 1e-6f) return {0.0f, 0.0f, 0.0f};
    return v / len;
}

struct Mat4 {
    // Column-major 4x4 matrix (OpenGL convention)
    float m[16] = {0};

    static Mat4 identity() {
        Mat4 r;
        r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
        return r;
    }

    static Mat4 perspective(float fovRad, float aspect, float nearZ, float farZ) {
        Mat4 r;
        float tanHalf = std::tan(fovRad * 0.5f);
        r.m[0]  = 1.0f / (aspect * tanHalf);
        r.m[5]  = 1.0f / tanHalf;
        r.m[10] = -(farZ + nearZ) / (farZ - nearZ);
        r.m[11] = -1.0f;
        r.m[14] = -(2.0f * farZ * nearZ) / (farZ - nearZ);
        return r;
    }

    static Mat4 lookAt(const Vec3& eye, const Vec3& center, const Vec3& up) {
        Vec3 f = normalize(center - eye);
        Vec3 s = normalize(cross(f, up));
        Vec3 u = cross(s, f);

        Mat4 r = identity();
        r.m[0] = s.x;  r.m[4] = s.y;  r.m[8]  = s.z;
        r.m[1] = u.x;  r.m[5] = u.y;  r.m[9]  = u.z;
        r.m[2] = -f.x; r.m[6] = -f.y; r.m[10] = -f.z;
        r.m[12] = -dot(s, eye);
        r.m[13] = -dot(u, eye);
        r.m[14] =  dot(f, eye);
        return r;
    }

    static Mat4 translate(const Vec3& t) {
        Mat4 r = identity();
        r.m[12] = t.x;
        r.m[13] = t.y;
        r.m[14] = t.z;
        return r;
    }

    static Mat4 scale(const Vec3& s) {
        Mat4 r = identity();
        r.m[0] = s.x;
        r.m[5] = s.y;
        r.m[10] = s.z;
        return r;
    }

    static Mat4 rotateX(float rad) {
        Mat4 r = identity();
        float c = std::cos(rad), s = std::sin(rad);
        r.m[5] = c;  r.m[9]  = -s;
        r.m[6] = s;  r.m[10] = c;
        return r;
    }

    static Mat4 rotateY(float rad) {
        Mat4 r = identity();
        float c = std::cos(rad), s = std::sin(rad);
        r.m[0] = c;  r.m[8]  = s;
        r.m[2] = -s; r.m[10] = c;
        return r;
    }

    static Mat4 rotateZ(float rad) {
        Mat4 r = identity();
        float c = std::cos(rad), s = std::sin(rad);
        r.m[0] = c;  r.m[4] = -s;
        r.m[1] = s;  r.m[5] = c;
        return r;
    }

    Mat4 operator*(const Mat4& o) const {
        Mat4 r;
        for (int col = 0; col < 4; ++col) {
            for (int row = 0; row < 4; ++row) {
                float sum = 0.0f;
                for (int k = 0; k < 4; ++k) {
                    sum += m[k * 4 + row] * o.m[col * 4 + k];
                }
                r.m[col * 4 + row] = sum;
            }
        }
        return r;
    }

    Vec3 transformPoint(const Vec3& p) const {
        return {
            m[0] * p.x + m[4] * p.y + m[8]  * p.z + m[12],
            m[1] * p.x + m[5] * p.y + m[9]  * p.z + m[13],
            m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14]
        };
    }

    Vec3 transformDir(const Vec3& v) const {
        return {
            m[0] * v.x + m[4] * v.y + m[8]  * v.z,
            m[1] * v.x + m[5] * v.y + m[9]  * v.z,
            m[2] * v.x + m[6] * v.y + m[10] * v.z
        };
    }

    static Mat4 fromColumns(const Vec3& colX, const Vec3& colY, const Vec3& colZ, const Vec3& trans = {}) {
        Mat4 r = identity();
        r.m[0] = colX.x; r.m[1] = colX.y; r.m[2]  = colX.z; r.m[3]  = 0.0f;
        r.m[4] = colY.x; r.m[5] = colY.y; r.m[6]  = colY.z; r.m[7]  = 0.0f;
        r.m[8] = colZ.x; r.m[9] = colZ.y; r.m[10] = colZ.z; r.m[11] = 0.0f;
        r.m[12] = trans.x; r.m[13] = trans.y; r.m[14] = trans.z; r.m[15] = 1.0f;
        return r;
    }

    // Exact inverse for rigid body transforms (orthonormal rotation + translation)
    Mat4 inverseRigid() const {
        Mat4 r = identity();
        // Transpose 3x3 rotation
        r.m[0] = m[0]; r.m[4] = m[1]; r.m[8]  = m[2];
        r.m[1] = m[4]; r.m[5] = m[5]; r.m[9]  = m[6];
        r.m[2] = m[8]; r.m[6] = m[9]; r.m[10] = m[10];
        // -R^T * t
        Vec3 t{m[12], m[13], m[14]};
        Vec3 invT = r.transformDir(-t);
        r.m[12] = invT.x;
        r.m[13] = invT.y;
        r.m[14] = invT.z;
        return r;
    }
};

struct AABB {
    Vec3 min;
    Vec3 max;

    bool intersects(const AABB& o) const {
        return (min.x < o.max.x && max.x > o.min.x) &&
               (min.y < o.max.y && max.y > o.min.y) &&
               (min.z < o.max.z && max.z > o.min.z);
    }
};

inline bool rayIntersectAABB(const Vec3& orig, const Vec3& dir, const AABB& b, float maxDist,
                             float& outT, Vec3* outNormal = nullptr) {
    float tmin = 0.0f;
    float tmax = maxDist;
    float o[3] = {orig.x, orig.y, orig.z};
    float d[3] = {dir.x, dir.y, dir.z};
    float mn[3] = {b.min.x, b.min.y, b.min.z};
    float mx[3] = {b.max.x, b.max.y, b.max.z};
    int hitAxis = -1;
    float hitSign = 1.0f;

    for (int i = 0; i < 3; ++i) {
        if (std::abs(d[i]) < 1e-6f) {
            if (o[i] < mn[i] || o[i] > mx[i]) return false;
        } else {
            float inv = 1.0f / d[i];
            float t1 = (mn[i] - o[i]) * inv;
            float t2 = (mx[i] - o[i]) * inv;
            float s = -1.0f;
            if (t1 > t2) {
                std::swap(t1, t2);
                s = 1.0f;
            }
            if (t1 > tmin) {
                tmin = t1;
                hitAxis = i;
                hitSign = s;
            }
            tmax = std::min(tmax, t2);
            if (tmin > tmax) return false;
        }
    }
    if (tmax < 0.0f) return false;
    outT = tmin;
    if (outNormal) {
        *outNormal = {0.0f, 1.0f, 0.0f};
        if (hitAxis == 0) *outNormal = {hitSign, 0.0f, 0.0f};
        else if (hitAxis == 1) *outNormal = {0.0f, hitSign, 0.0f};
        else if (hitAxis == 2) *outNormal = {0.0f, 0.0f, hitSign};
    }
    return outT <= maxDist;
}

struct FrustumPlane {
    float nx = 0.0f;
    float ny = 0.0f;
    float nz = 1.0f;
    float d  = 0.0f;

    void normalizePlane() {
        float invLen = 1.0f / std::max(1e-8f, std::sqrt(nx * nx + ny * ny + nz * nz));
        nx *= invLen;
        ny *= invLen;
        nz *= invLen;
        d  *= invLen;
    }
};

// Camera view frustum (6 inward-facing clip planes extracted via Gribb-Hartmann from proj * view)
struct Frustum {
    FrustumPlane planes[6]; // 0=Left, 1=Right, 2=Bottom, 3=Top, 4=Near, 5=Far

    static Frustum fromMatrix(const Mat4& vp) {
        Frustum f;
        // Left:   row3 + row0
        f.planes[0] = {vp.m[3] + vp.m[0], vp.m[7] + vp.m[4], vp.m[11] + vp.m[8],  vp.m[15] + vp.m[12]};
        // Right:  row3 - row0
        f.planes[1] = {vp.m[3] - vp.m[0], vp.m[7] - vp.m[4], vp.m[11] - vp.m[8],  vp.m[15] - vp.m[12]};
        // Bottom: row3 + row1
        f.planes[2] = {vp.m[3] + vp.m[1], vp.m[7] + vp.m[5], vp.m[11] + vp.m[9],  vp.m[15] + vp.m[13]};
        // Top:    row3 - row1
        f.planes[3] = {vp.m[3] - vp.m[1], vp.m[7] - vp.m[5], vp.m[11] - vp.m[9],  vp.m[15] - vp.m[13]};
        // Near:   row3 + row2
        f.planes[4] = {vp.m[3] + vp.m[2], vp.m[7] + vp.m[6], vp.m[11] + vp.m[10], vp.m[15] + vp.m[14]};
        // Far:    row3 - row2
        f.planes[5] = {vp.m[3] - vp.m[2], vp.m[7] - vp.m[6], vp.m[11] - vp.m[10], vp.m[15] - vp.m[14]};

        for (int i = 0; i < 6; ++i) {
            f.planes[i].normalizePlane();
        }
        return f;
    }

    bool intersectsSphere(const Vec3& center, float radius) const {
        for (int i = 0; i < 6; ++i) {
            const auto& p = planes[i];
            if (p.nx * center.x + p.ny * center.y + p.nz * center.z + p.d < -radius) {
                return false;
            }
        }
        return true;
    }

    bool intersectsAABB(const AABB& box) const {
        for (int i = 0; i < 6; ++i) {
            const auto& p = planes[i];
            float px = (p.nx >= 0.0f) ? box.max.x : box.min.x;
            float py = (p.ny >= 0.0f) ? box.max.y : box.min.y;
            float pz = (p.nz >= 0.0f) ? box.max.z : box.min.z;
            if (p.nx * px + p.ny * py + p.nz * pz + p.d < 0.0f) {
                return false;
            }
        }
        return true;
    }
};

} // namespace mega
