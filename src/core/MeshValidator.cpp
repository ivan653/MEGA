#include "core/MeshValidator.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <queue>
#include <sstream>
#include <unordered_map>

namespace mega {

namespace {

struct PosKey {
    int x, y, z;
    bool operator==(const PosKey& o) const { return x == o.x && y == o.y && z == o.z; }
};

struct PosKeyHash {
    size_t operator()(const PosKey& k) const {
        return (static_cast<size_t>(k.x) * 73856093u) ^
               (static_cast<size_t>(k.y) * 19349663u) ^
               (static_cast<size_t>(k.z) * 83492791u);
    }
};

struct DirectedEdgeKey {
    int u, v;
    bool operator==(const DirectedEdgeKey& o) const { return u == o.u && v == o.v; }
};

struct DirectedEdgeKeyHash {
    size_t operator()(const DirectedEdgeKey& k) const {
        return (static_cast<size_t>(k.u) * 1000003u) ^ static_cast<size_t>(k.v);
    }
};

bool isFiniteVec3(const Vec3& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

float mat4Determinant3x3(const Mat4& m) {
    Vec3 c0{m.m[0], m.m[1], m.m[2]};
    Vec3 c1{m.m[4], m.m[5], m.m[6]};
    Vec3 c2{m.m[8], m.m[9], m.m[10]};
    return dot(c0, cross(c1, c2));
}

Mat4 blendMat4(const Mat4& a, float wa, const Mat4& b, float wb) {
    Mat4 r{};
    for (int i = 0; i < 16; ++i) {
        r.m[i] = a.m[i] * wa + b.m[i] * wb;
    }
    return r;
}

// Minimum Euclidean distance squared between two AABBs (0 if overlapping)
float aabbDistSq(const AABB& a, const AABB& b) {
    float dx = std::max({0.0f, a.min.x - b.max.x, b.min.x - a.max.x});
    float dy = std::max({0.0f, a.min.y - b.max.y, b.min.y - a.max.y});
    float dz = std::max({0.0f, a.min.z - b.max.z, b.min.z - a.max.z});
    return dx * dx + dy * dy + dz * dz;
}

// Exact closest-point squared distance from point p to triangle (a, b, c) (Ericson, Real-Time Collision Detection)
float pointTriangleDistSq(const Vec3& p, const Vec3& a, const Vec3& b, const Vec3& c) {
    Vec3 ab = b - a;
    Vec3 ac = c - a;
    Vec3 ap = p - a;
    float d1 = dot(ab, ap);
    float d2 = dot(ac, ap);
    if (d1 <= 0.0f && d2 <= 0.0f) return lengthSq(ap);

    Vec3 bp = p - b;
    float d3 = dot(ab, bp);
    float d4 = dot(ac, bp);
    if (d3 >= 0.0f && d4 <= d3) return lengthSq(bp);

    float vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) {
        float v = d1 / (d1 - d3);
        return lengthSq(p - (a + ab * v));
    }

    Vec3 cp = p - c;
    float d5 = dot(ab, cp);
    float d6 = dot(ac, cp);
    if (d6 >= 0.0f && d5 <= d6) return lengthSq(cp);

    float vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) {
        float w = d2 / (d2 - d6);
        return lengthSq(p - (a + ac * w));
    }

    float va = d3 * d6 - d5 * d4;
    if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f) {
        float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        return lengthSq(p - (b + (c - b) * w));
    }

    float denom = 1.0f / (va + vb + vc);
    float v = vb * denom;
    float w = vc * denom;
    return lengthSq(p - (a + ab * v + ac * w));
}

// Segment [p0, p1] vs triangle (a, b, c) intersection (Moller-Trumbore)
bool segmentIntersectsTriangle(const Vec3& p0, const Vec3& p1,
                               const Vec3& a, const Vec3& b, const Vec3& c) {
    Vec3 dir = p1 - p0;
    Vec3 e1 = b - a;
    Vec3 e2 = c - a;
    Vec3 h = cross(dir, e2);
    float det = dot(e1, h);
    if (std::abs(det) < 1e-10f) return false;
    float invDet = 1.0f / det;
    Vec3 s = p0 - a;
    float u = invDet * dot(s, h);
    if (u < 0.0f || u > 1.0f) return false;
    Vec3 q = cross(s, e1);
    float v = invDet * dot(dir, q);
    if (v < 0.0f || u + v > 1.0f) return false;
    float t = invDet * dot(e2, q);
    return (t >= 0.0f && t <= 1.0f);
}

// Ray-cast parity test for point inside a closed watertight triangle list
bool pointInsideClosedTris(const Vec3& p, const std::vector<std::array<Vec3, 3>>& tris, const AABB& bounds) {
    if (p.x < bounds.min.x || p.x > bounds.max.x ||
        p.y < bounds.min.y || p.y > bounds.max.y ||
        p.z < bounds.min.z || p.z > bounds.max.z) {
        return false;
    }
    const Vec3 rayDir = normalize(Vec3{0.9137f, 0.3419f, 0.2193f});
    int hits = 0;
    for (const auto& tri : tris) {
        Vec3 e1 = tri[1] - tri[0];
        Vec3 e2 = tri[2] - tri[0];
        Vec3 h = cross(rayDir, e2);
        float det = dot(e1, h);
        if (std::abs(det) < 1e-10f) continue;
        float invDet = 1.0f / det;
        Vec3 s = p - tri[0];
        float u = invDet * dot(s, h);
        if (u < 0.0f || u > 1.0f) continue;
        Vec3 q = cross(s, e1);
        float v = invDet * dot(rayDir, q);
        if (v < 0.0f || u + v > 1.0f) continue;
        float t = invDet * dot(e2, q);
        if (t > 1e-6f) hits++;
    }
    return (hits & 1) != 0;
}

std::string fmtFloat(float v, const char* fmt = "%.2f") {
    char buf[64];
    std::snprintf(buf, sizeof(buf), fmt, v);
    return std::string(buf);
}

} // namespace

size_t ValidationReport::errorCount() const {
    size_t n = 0;
    for (const auto& iss : issues) {
        if (iss.severity == ValidationSeverity::Error) n++;
    }
    return n;
}

size_t ValidationReport::warningCount() const {
    size_t n = 0;
    for (const auto& iss : issues) {
        if (iss.severity == ValidationSeverity::Warning) n++;
    }
    return n;
}

std::string ValidationReport::formatSummary(bool includeDetails) const {
    std::ostringstream oss;
    oss << "[" << (ok() ? (hasWarnings() ? "WARN" : "PASS") : "FAIL") << "] " << subjectName
        << " | tris=" << triangleCount
        << " weldedVerts=" << weldedVertexCount
        << " islands=" << islandCount
        << " errors=" << errorCount()
        << " warnings=" << warningCount();
    if (maxIslandGapMeters > 0.0f) {
        oss << " maxGap=" << fmtFloat(maxIslandGapMeters * 1000.0f, "%.2f") << "mm";
    }
    if (maxObservedEdgeStretch != 1.0f || minObservedEdgeStretch != 1.0f) {
        oss << " stretch=[" << fmtFloat(minObservedEdgeStretch, "%.3f")
            << ".." << fmtFloat(maxObservedEdgeStretch, "%.3f") << "]";
    }
    if (maxObservedJointError > 0.0f) {
        oss << " maxJointErr=" << fmtFloat(maxObservedJointError * 1000.0f, "%.2f") << "mm";
    }
    oss << "\n";
    if (includeDetails) {
        for (const auto& iss : issues) {
            oss << "  - [" << (iss.severity == ValidationSeverity::Error ? "ERROR" : "WARN")
                << "][" << iss.code << "] " << iss.message << "\n";
        }
    }
    return oss.str();
}

void MeshValidator::computeSkinWeights(const ObjModelData& model,
                                       ModelSkinProfile profile,
                                       std::vector<SkinVertexWeight>& outWeights) {
    const size_t vertCount = model.vertices.size();
    outWeights.assign(vertCount, SkinVertexWeight{0.0f, 0.0f, 1.0f, 0.0f});
    if (vertCount == 0 || profile == ModelSkinProfile::RigidSingleBone) {
        return;
    }

    std::vector<int> ufParent(vertCount);
    for (size_t i = 0; i < vertCount; ++i) ufParent[i] = static_cast<int>(i);
    auto ufFind = [&](int x) {
        while (ufParent[x] != x) {
            ufParent[x] = ufParent[ufParent[x]];
            x = ufParent[x];
        }
        return x;
    };
    auto ufUnion = [&](int a, int b) {
        int ra = ufFind(a), rb = ufFind(b);
        if (ra != rb) ufParent[ra] = rb;
    };

    std::unordered_map<PosKey, int, PosKeyHash> posRep;
    posRep.reserve(vertCount);
    std::vector<int> weldedId(vertCount);
    int numWelded = 0;
    for (size_t i = 0; i < vertCount; ++i) {
        const auto& v = model.vertices[i];
        PosKey pk{static_cast<int>(std::lround(v.x * 10000.0f)),
                  static_cast<int>(std::lround(v.y * 10000.0f)),
                  static_cast<int>(std::lround(v.z * 10000.0f))};
        auto [it, inserted] = posRep.emplace(pk, numWelded);
        if (inserted) {
            weldedId[i] = numWelded++;
        } else {
            weldedId[i] = it->second;
        }
    }

    std::vector<std::vector<int>> weldedAdj(static_cast<size_t>(numWelded));
    std::vector<Vec3> weldedPos(static_cast<size_t>(numWelded));
    for (size_t i = 0; i < vertCount; ++i) {
        weldedPos[static_cast<size_t>(weldedId[i])] = {model.vertices[i].x, model.vertices[i].y, model.vertices[i].z};
    }
    std::unordered_map<int, int> firstVertForWeld;
    for (size_t i = 0; i < vertCount; ++i) {
        auto [it, ins] = firstVertForWeld.emplace(weldedId[i], static_cast<int>(i));
        if (!ins) ufUnion(static_cast<int>(i), it->second);
    }
    for (size_t i = 0; i + 2 < model.indices.size(); i += 3) {
        int i0 = static_cast<int>(model.indices[i]);
        int i1 = static_cast<int>(model.indices[i + 1]);
        int i2 = static_cast<int>(model.indices[i + 2]);
        ufUnion(i0, i1);
        ufUnion(i0, i2);
        int w0 = weldedId[static_cast<size_t>(i0)];
        int w1 = weldedId[static_cast<size_t>(i1)];
        int w2 = weldedId[static_cast<size_t>(i2)];
        weldedAdj[static_cast<size_t>(w0)].push_back(w1);
        weldedAdj[static_cast<size_t>(w0)].push_back(w2);
        weldedAdj[static_cast<size_t>(w1)].push_back(w0);
        weldedAdj[static_cast<size_t>(w1)].push_back(w2);
        weldedAdj[static_cast<size_t>(w2)].push_back(w0);
        weldedAdj[static_cast<size_t>(w2)].push_back(w1);
    }

    std::unordered_map<int, AABB> islandBounds;
    for (size_t i = 0; i < vertCount; ++i) {
        int r = ufFind(static_cast<int>(i));
        const auto& v = model.vertices[i];
        auto it = islandBounds.find(r);
        if (it == islandBounds.end()) {
            islandBounds[r] = {{v.x, v.y, v.z}, {v.x, v.y, v.z}};
        } else {
            it->second.min.x = std::min(it->second.min.x, v.x);
            it->second.min.y = std::min(it->second.min.y, v.y);
            it->second.min.z = std::min(it->second.min.z, v.z);
            it->second.max.x = std::max(it->second.max.x, v.x);
            it->second.max.y = std::max(it->second.max.y, v.y);
            it->second.max.z = std::max(it->second.max.z, v.z);
        }
    }

    std::vector<int> tailHop(static_cast<size_t>(numWelded), -1);
    if (profile == ModelSkinProfile::HornedRat) {
        std::queue<int> bfsQ;
        for (size_t i = 0; i < vertCount; ++i) {
            const AABB& ib = islandBounds[ufFind(static_cast<int>(i))];
            if (ib.max.z <= -0.22f) {
                int w = weldedId[i];
                if (tailHop[static_cast<size_t>(w)] < 0 &&
                    std::abs(weldedPos[static_cast<size_t>(w)].z - (-0.260f)) < 0.025f &&
                    weldedPos[static_cast<size_t>(w)].y < 0.12f) {
                    tailHop[static_cast<size_t>(w)] = 0;
                    bfsQ.push(w);
                }
            }
        }
        while (!bfsQ.empty()) {
            int u = bfsQ.front();
            bfsQ.pop();
            for (int nb : weldedAdj[static_cast<size_t>(u)]) {
                if (tailHop[static_cast<size_t>(nb)] < 0) {
                    tailHop[static_cast<size_t>(nb)] = tailHop[static_cast<size_t>(u)] + 1;
                    bfsQ.push(nb);
                }
            }
        }
    }

    for (size_t i = 0; i < vertCount; ++i) {
        const auto& v = model.vertices[i];
        const AABB& ib = islandBounds[ufFind(static_cast<int>(i))];
        SkinVertexWeight sv{1.0f, 1.0f, 1.0f, 0.0f};

        if (profile == ModelSkinProfile::HumanoidExplorer) {
            float midX = 0.5f * (ib.min.x + ib.max.x);
            if (ib.min.y >= 1.460f) {
                sv = {2.0f, 2.0f, 1.0f, 0.0f};
            } else if (std::abs(midX) >= 0.175f) {
                if (ib.min.y >= 1.080f) {
                    float b = (midX > 0.0f) ? 3.0f : 5.0f;
                    sv = {b, b, 1.0f, 0.0f};
                } else {
                    float b = (midX > 0.0f) ? 4.0f : 6.0f;
                    sv = {b, b, 1.0f, 0.0f};
                }
            } else if (ib.max.y <= 0.920f) {
                if (ib.min.y >= 0.460f) {
                    float b = (midX > 0.0f) ? 7.0f : 10.0f;
                    sv = {b, b, 1.0f, 0.0f};
                } else if (ib.min.y >= 0.100f && ib.max.y <= 0.515f) {
                    float b = (midX > 0.0f) ? 8.0f : 11.0f;
                    sv = {b, b, 1.0f, 0.0f};
                } else {
                    float b = (midX > 0.0f) ? 9.0f : 12.0f;
                    sv = {b, b, 1.0f, 0.0f};
                }
            } else {
                float tTorso = std::clamp((v.y - 0.910f) / 0.240f, 0.0f, 1.0f);
                sv = {1.0f, 0.0f, tTorso, 1.0f - tTorso};
            }
            outWeights[i] = sv;
            continue;
        }

        if (profile == ModelSkinProfile::RatStalker) {
            // 16-bone RatStalker quadrupedal profile (rebuilt assets/models/rat_stalker.obj):
            // 0=Head, 1=Chest, 2=Pelvis, 3=Tail,
            // 4/5=FL Upper/Lower, 6/7=FR Upper/Lower, 8/9=HL Upper/Lower, 10/11=HR Upper/Lower,
            // 12=FL Paw+Claws, 13=FR Paw+Claws, 14=HL Paw+Claws, 15=HR Paw+Claws
            // Each limb segment is now an independent watertight capsule with overlapping joint caps!
            float midX = 0.5f * (ib.min.x + ib.max.x);
            float midZ = 0.5f * (ib.min.z + ib.max.z);
            bool isTail = (v.z < -0.595f && ib.max.x < 0.12f && ib.min.x > -0.12f);
            bool isPawOrClaw = (ib.max.y < 0.080f && std::abs(midX) > 0.12f && midZ > -0.58f && midZ < 0.65f);
            bool isUpperLimb = (ib.min.y > 0.25f && ib.max.y > 0.60f && ib.max.y < 0.85f && std::abs(midX) > 0.14f && std::abs(ib.max.x - ib.min.x) < 0.26f && midZ > -0.58f && midZ < 0.50f);
            bool isLowerLimb = (ib.min.y < 0.10f && ib.max.y > 0.25f && ib.max.y < 0.55f && std::abs(midX) > 0.14f && std::abs(ib.max.x - ib.min.x) < 0.26f && midZ > -0.58f && midZ < 0.50f);
            if (isTail) {
                float tTail = std::clamp((-0.595f - v.z) / 0.14f, 0.0f, 1.0f);
                sv = {3.0f, 2.0f, tTail, 1.0f - tTail};
            } else if (isPawOrClaw) {
                bool isFront = (midZ > 0.0f);
                float pBone = isFront ? ((midX > 0.0f) ? 12.0f : 13.0f)
                                      : ((midX > 0.0f) ? 14.0f : 15.0f);
                sv = {pBone, pBone, 1.0f, 0.0f};
            } else if (isUpperLimb) {
                bool isFront = (midZ > 0.0f);
                float uBone = isFront ? ((midX > 0.0f) ? 4.0f : 6.0f)
                                      : ((midX > 0.0f) ? 8.0f : 10.0f);
                float torsoBone = isFront ? 1.0f : 2.0f;
                // Soft organic blend at the shoulder/hip socket so upper limbs merge seamlessly into the torso!
                if (v.y >= 0.60f) {
                    float tTorso = std::clamp((v.y - 0.60f) / 0.16f, 0.0f, 0.85f);
                    sv = {torsoBone, uBone, tTorso, 1.0f - tTorso};
                } else {
                    sv = {uBone, uBone, 1.0f, 0.0f};
                }
            } else if (isLowerLimb) {
                bool isFront = (midZ > 0.0f);
                float lBone = isFront ? ((midX > 0.0f) ? 5.0f : 7.0f)
                                      : ((midX > 0.0f) ? 9.0f : 11.0f);
                sv = {lBone, lBone, 1.0f, 0.0f};
            } else if (v.z >= 0.48f && v.y >= 0.74f) {
                // Skull, snout, nose, ears, eyes, whiskers, teeth
                float tHead = std::clamp((v.z - 0.48f) / 0.14f, 0.0f, 1.0f);
                sv = {0.0f, 1.0f, tHead, 1.0f - tHead};
            } else {
                // Torso spine (FurBase + Shell1..4 + FurCard): smooth blend Chest(1) <-> Pelvis(2)
                float tPelvis = std::clamp((0.08f - v.z) / 0.38f, 0.0f, 1.0f);
                sv = {2.0f, 1.0f, tPelvis, 1.0f - tPelvis};
            }
            outWeights[i] = sv;
            continue;
        }

        if (profile == ModelSkinProfile::SaberStag) {
            // 12-bone SaberStag profile:
            // 0=Head, 1=Chest, 2=Pelvis, 3=Tail,
            // 4/5=FL Upper/Lower, 6/7=FR Upper/Lower, 8/9=HL Upper/Lower, 10/11=HR Upper/Lower
            float midX = 0.5f * (ib.min.x + ib.max.x);
            float midZ = 0.5f * (ib.min.z + ib.max.z);
            if (ib.max.z <= -0.200f) {
                sv = {3.0f, 3.0f, 1.0f, 0.0f};
            } else if (ib.min.y >= 0.355f && ib.max.z > -0.200f) {
                // Antlers, antler tines, ears, eyes, brows, fangs, teeth, jaw, nose, whiskers
                sv = {0.0f, 0.0f, 1.0f, 0.0f};
            } else if (ib.max.y <= 0.470f && ib.max.z > -0.250f && std::abs(midX) >= 0.030f) {
                if (midZ > 0.0f) {
                    float uBone = (midX > 0.0f) ? 4.0f : 6.0f;
                    float lBone = uBone + 1.0f;
                    if (ib.max.y <= 0.080f) {
                        sv = {lBone, lBone, 1.0f, 0.0f};
                    } else {
                        float tUpper = std::clamp((v.y - 0.130f) / 0.140f, 0.0f, 1.0f);
                        sv = {uBone, lBone, tUpper, 1.0f - tUpper};
                    }
                } else {
                    float uBone = (midX > 0.0f) ? 8.0f : 10.0f;
                    float lBone = uBone + 1.0f;
                    if (ib.max.y <= 0.080f) {
                        sv = {lBone, lBone, 1.0f, 0.0f};
                    } else {
                        float tUpper = std::clamp((v.y - 0.135f) / 0.140f, 0.0f, 1.0f);
                        sv = {uBone, lBone, tUpper, 1.0f - tUpper};
                    }
                }
            } else {
                // Lofted trunk / neck / skull spine
                if (v.z >= 0.105f) {
                    float tHead = std::clamp((v.z - 0.105f) / 0.125f, 0.0f, 1.0f);
                    sv = {0.0f, 1.0f, tHead, 1.0f - tHead};
                } else {
                    float tPelvis = std::clamp((0.105f - v.z) / 0.220f, 0.0f, 1.0f);
                    sv = {2.0f, 1.0f, tPelvis, 1.0f - tPelvis};
                }
            }
            outWeights[i] = sv;
            continue;
        }

        // HornedRat 11-bone profile
        if (ib.max.z <= -0.22f) {
            int hop = tailHop[static_cast<size_t>(weldedId[i])];
            if (hop < 0) {
                sv = {4.0f, 4.0f, 1.0f, 0.0f};
            } else if (hop == 0) {
                sv = {2.0f, 3.0f, 0.70f, 0.30f};
            } else if (hop <= 3) {
                sv = {3.0f, 3.0f, 1.0f, 0.0f};
            } else if (hop <= 5) {
                float tCurl = static_cast<float>(hop - 3) / 3.0f;
                sv = {4.0f, 3.0f, tCurl, 1.0f - tCurl};
            } else {
                sv = {4.0f, 4.0f, 1.0f, 0.0f};
            }
        } else if (ib.min.y >= 0.155f && ib.min.z >= 0.005f) {
            sv = {0.0f, 0.0f, 1.0f, 0.0f};
        } else if (ib.max.y <= 0.215f && ib.max.z > -0.20f) {
            float midX = 0.5f * (ib.min.x + ib.max.x);
            float midZ = 0.5f * (ib.min.z + ib.max.z);
            if (midZ > 0.02f) {
                int legBone = (midX > 0.0f) ? 5 : 6;
                float wLeg = std::clamp((0.192f - v.y) / 0.028f, 0.45f, 1.0f);
                sv = {static_cast<float>(legBone), 1.0f, wLeg, 1.0f - wLeg};
            } else if (ib.max.y <= 0.045f) {
                int footBone = (midX > 0.0f) ? 8 : 10;
                sv = {static_cast<float>(footBone), static_cast<float>(footBone), 1.0f, 0.0f};
            } else {
                int thighBone = (midX > 0.0f) ? 7 : 9;
                float wThigh = std::clamp((0.188f - v.y) / 0.028f, 0.45f, 1.0f);
                sv = {static_cast<float>(thighBone), 2.0f, wThigh, 1.0f - wThigh};
            }
        } else {
            if (v.z >= 0.07f) {
                float tHead = std::clamp((v.z - 0.07f) / 0.09f, 0.0f, 1.0f);
                sv = {0.0f, 1.0f, tHead, 1.0f - tHead};
            } else {
                float tPelvis = std::clamp((0.07f - v.z) / 0.16f, 0.0f, 1.0f);
                sv = {2.0f, 1.0f, tPelvis, 1.0f - tPelvis};
            }
        }
        outWeights[i] = sv;
    }
}

ValidationReport MeshValidator::analyzeTopology(const ObjModelData& model,
                                                const std::string& modelName,
                                                const TopologyValidationConfig& cfg) {
    ValidationReport rep;
    rep.subjectName = modelName;
    rep.triangleCount = model.triangleCount();

    auto addIssue = [&](ValidationSeverity sev, const char* code, const std::string& msg) {
        rep.issues.push_back({sev, code, msg});
    };

    if (model.empty() || model.indices.size() % 3 != 0) {
        addIssue(ValidationSeverity::Error, "EMPTY_OR_CORRUPT_MESH",
                 "Mesh is empty or index buffer size is not a multiple of 3.");
        return rep;
    }

    // 1. Weld vertices at 0.1 mm resolution & check finite coordinates / normals
    const size_t vertCount = model.vertices.size();
    std::unordered_map<PosKey, int, PosKeyHash> posMap;
    posMap.reserve(vertCount);
    std::vector<int> weldedOf(vertCount, 0);
    std::vector<Vec3> weldedPos;
    weldedPos.reserve(vertCount / 3 + 16);

    size_t nonFiniteCount = 0;
    for (size_t i = 0; i < vertCount; ++i) {
        const auto& v = model.vertices[i];
        Vec3 p{v.x, v.y, v.z};
        Vec3 n{v.nx, v.ny, v.nz};
        if (!isFiniteVec3(p) || !isFiniteVec3(n)) {
            nonFiniteCount++;
            continue;
        }
        PosKey pk{static_cast<int>(std::lround(p.x * 10000.0f)),
                  static_cast<int>(std::lround(p.y * 10000.0f)),
                  static_cast<int>(std::lround(p.z * 10000.0f))};
        auto [it, ins] = posMap.emplace(pk, static_cast<int>(weldedPos.size()));
        if (ins) {
            weldedOf[i] = static_cast<int>(weldedPos.size());
            weldedPos.push_back(p);
        } else {
            weldedOf[i] = it->second;
        }
    }
    rep.weldedVertexCount = weldedPos.size();
    if (nonFiniteCount > 0) {
        addIssue(ValidationSeverity::Error, "NON_FINITE_VERTEX",
                 "Found " + std::to_string(nonFiniteCount) + " vertices with NaN/Inf positions or normals.");
        return rep;
    }

    // 2. Per-triangle degeneracy, sliver aspect ratio & winding-vs-vn check
    std::vector<int> uf(weldedPos.size());
    for (size_t i = 0; i < weldedPos.size(); ++i) uf[i] = static_cast<int>(i);
    auto ufFind = [&](int x) {
        while (uf[x] != x) {
            uf[x] = uf[uf[x]];
            x = uf[x];
        }
        return x;
    };
    auto ufUnion = [&](int a, int b) {
        int ra = ufFind(a), rb = ufFind(b);
        if (ra != rb) uf[ra] = rb;
    };

    size_t degenerateTris = 0;
    size_t flippedNormalTris = 0;
    size_t misalignedNormalTris = 0;
    size_t sliverTris = 0;
    float worstAspect = 1.0f;

    const size_t triCount = model.indices.size() / 3;
    for (size_t t = 0; t < triCount; ++t) {
        uint32_t i0 = model.indices[t * 3 + 0];
        uint32_t i1 = model.indices[t * 3 + 1];
        uint32_t i2 = model.indices[t * 3 + 2];
        if (i0 >= vertCount || i1 >= vertCount || i2 >= vertCount) {
            addIssue(ValidationSeverity::Error, "INDEX_OUT_OF_RANGE",
                     "Triangle #" + std::to_string(t) + " references out-of-bounds vertex index.");
            return rep;
        }
        int w0 = weldedOf[i0], w1 = weldedOf[i1], w2 = weldedOf[i2];
        ufUnion(w0, w1);
        ufUnion(w0, w2);

        const Vec3& p0 = weldedPos[static_cast<size_t>(w0)];
        const Vec3& p1 = weldedPos[static_cast<size_t>(w1)];
        const Vec3& p2 = weldedPos[static_cast<size_t>(w2)];
        Vec3 crossN = cross(p1 - p0, p2 - p0);
        float doubleArea = length(crossN);
        if (w0 == w1 || w1 == w2 || w2 == w0 || doubleArea < 1e-9f) {
            degenerateTris++;
            continue;
        }

        float e01 = length(p1 - p0);
        float e12 = length(p2 - p1);
        float e20 = length(p0 - p2);
        float maxEdge = std::max({e01, e12, e20});
        float altitude = doubleArea / std::max(maxEdge, 1e-8f);
        float aspect = maxEdge / std::max(altitude, 1e-8f);
        worstAspect = std::max(worstAspect, aspect);
        if (aspect > cfg.maxAspectRatio) {
            sliverTris++;
        }

        Vec3 geoN = crossN / doubleArea;
        for (uint32_t idx : {i0, i1, i2}) {
            const auto& ov = model.vertices[idx];
            Vec3 vn = normalize(Vec3{ov.nx, ov.ny, ov.nz});
            float d = dot(geoN, vn);
            if (d <= 0.0f) {
                flippedNormalTris++;
                break;
            } else if (d < cfg.normalDotThreshold) {
                misalignedNormalTris++;
                break;
            }
        }
    }

    if (degenerateTris > 0) {
        addIssue(ValidationSeverity::Error, "DEGENERATE_TRIANGLES",
                 "Found " + std::to_string(degenerateTris) + " zero-area or collapsed triangles.");
    }
    if (flippedNormalTris > 0) {
        addIssue(ValidationSeverity::Error, "INVERTED_FACE_NORMALS",
                 "Found " + std::to_string(flippedNormalTris) +
                 " triangles whose CCW geometric normal opposes vn (causes backface-culling holes!).");
    }
    if (misalignedNormalTris > 0) {
        addIssue(ValidationSeverity::Warning, "SKEWED_VERTEX_NORMALS",
                 "Found " + std::to_string(misalignedNormalTris) +
                 " triangles with vn deviating significantly from flat face normal.");
    }
    if (sliverTris > 0) {
        addIssue(ValidationSeverity::Warning, "SLIVER_TRIANGLES",
                 "Found " + std::to_string(sliverTris) + " needle/sliver triangles (worst aspect=" +
                 fmtFloat(worstAspect, "%.1f") + ").");
    }

    // 3. Connected Islands, Directed Half-Edge Manifoldness & Signed Volume (Inside-Out Detection!)
    std::unordered_map<int, int> rootToIsland;
    for (size_t w = 0; w < weldedPos.size(); ++w) {
        int r = ufFind(static_cast<int>(w));
        auto [it, ins] = rootToIsland.emplace(r, static_cast<int>(rep.islands.size()));
        if (ins) {
            IslandTopologyInfo info;
            info.islandId = it->second;
            info.bounds = {weldedPos[w], weldedPos[w]};
            rep.islands.push_back(info);
        }
        auto& isl = rep.islands[static_cast<size_t>(it->second)];
        isl.vertexCount++;
        const Vec3& p = weldedPos[w];
        isl.bounds.min.x = std::min(isl.bounds.min.x, p.x);
        isl.bounds.min.y = std::min(isl.bounds.min.y, p.y);
        isl.bounds.min.z = std::min(isl.bounds.min.z, p.z);
        isl.bounds.max.x = std::max(isl.bounds.max.x, p.x);
        isl.bounds.max.y = std::max(isl.bounds.max.y, p.y);
        isl.bounds.max.z = std::max(isl.bounds.max.z, p.z);
    }
    rep.islandCount = rep.islands.size();

    std::vector<std::unordered_map<DirectedEdgeKey, int, DirectedEdgeKeyHash>> islandHalfEdges(rep.islandCount);
    std::vector<std::vector<std::array<Vec3, 3>>> islandTris(rep.islandCount);
    std::vector<std::vector<Vec3>> islandVerts(rep.islandCount);
    for (size_t w = 0; w < weldedPos.size(); ++w) {
        int islId = rootToIsland[ufFind(static_cast<int>(w))];
        islandVerts[static_cast<size_t>(islId)].push_back(weldedPos[w]);
    }

    for (size_t t = 0; t < triCount; ++t) {
        int w0 = weldedOf[model.indices[t * 3 + 0]];
        int w1 = weldedOf[model.indices[t * 3 + 1]];
        int w2 = weldedOf[model.indices[t * 3 + 2]];
        if (w0 == w1 || w1 == w2 || w2 == w0) continue;

        int islId = rootToIsland[ufFind(w0)];
        auto& isl = rep.islands[static_cast<size_t>(islId)];
        isl.triangleCount++;

        const Vec3& p0 = weldedPos[static_cast<size_t>(w0)];
        const Vec3& p1 = weldedPos[static_cast<size_t>(w1)];
        const Vec3& p2 = weldedPos[static_cast<size_t>(w2)];
        isl.signedVolume += dot(p0, cross(p1, p2)) / 6.0f;

        islandTris[static_cast<size_t>(islId)].push_back({p0, p1, p2});
        auto& he = islandHalfEdges[static_cast<size_t>(islId)];
        he[{w0, w1}]++;
        he[{w1, w2}]++;
        he[{w2, w0}]++;
    }

    size_t totalOpenEdges = 0;
    size_t totalNonManifoldEdges = 0;
    for (size_t k = 0; k < rep.islandCount; ++k) {
        auto& isl = rep.islands[k];
        const auto& he = islandHalfEdges[k];
        for (const auto& [ek, cnt] : he) {
            auto revIt = he.find({ek.v, ek.u});
            int revCnt = (revIt != he.end()) ? revIt->second : 0;
            if (cnt == 1 && revCnt == 0) {
                isl.openBoundaryEdges++;
            } else if (cnt > 1 || (cnt + revCnt) != 2) {
                isl.nonManifoldEdges++;
            }
        }
        totalOpenEdges += isl.openBoundaryEdges;
        totalNonManifoldEdges += isl.nonManifoldEdges;

        // Closed manifold island with negative signed volume is completely inside-out!
        if (isl.openBoundaryEdges == 0 && isl.nonManifoldEdges == 0 && isl.signedVolume < -1e-9f) {
            addIssue(ValidationSeverity::Error, "INSIDE_OUT_ISLAND",
                     "Island #" + std::to_string(k) + " has negative signed volume (" +
                     fmtFloat(isl.signedVolume * 1e6f, "%.2f") + " cm^3) -> all faces are inside-out!");
        }
    }

    if (cfg.requireWatertightIslands && totalOpenEdges > 0) {
        addIssue(ValidationSeverity::Warning, "OPEN_BOUNDARY_EDGES",
                 "Mesh has " + std::to_string(totalOpenEdges) +
                 " open boundary half-edges (unclosed cap or seam hole).");
    }
    if (totalNonManifoldEdges > 0) {
        addIssue(ValidationSeverity::Warning, "NON_MANIFOLD_EDGES",
                 "Mesh has " + std::to_string(totalNonManifoldEdges) +
                 " non-manifold or opposing-winding shared half-edges.");
    }

    // 4. Inter-Island Gap / Floating Element Detection via Surface-Distance Prim's MST!
    if (cfg.checkIslandGaps && rep.islandCount > 1) {
        const size_t nIsl = rep.islandCount;
        // Root trunk = island with largest |signedVolume| (fallback: largest vertex count)
        size_t rootIsl = 0;
        float bestVol = -1.0f;
        for (size_t k = 0; k < nIsl; ++k) {
            float score = std::abs(rep.islands[k].signedVolume) + static_cast<float>(rep.islands[k].vertexCount) * 1e-8f;
            if (score > bestVol) {
                bestVol = score;
                rootIsl = k;
            }
        }

        auto computePairGapSq = [&](size_t a, size_t b, float upperBoundSq) -> float {
            float boxDSq = aabbDistSq(rep.islands[a].bounds, rep.islands[b].bounds);
            if (boxDSq >= upperBoundSq) return boxDSq;

            // Check if any vertex of the smaller island lies inside the larger closed island
            size_t smallIdx = (islandVerts[a].size() <= islandVerts[b].size()) ? a : b;
            size_t largeIdx = (smallIdx == a) ? b : a;
            if (rep.islands[largeIdx].openBoundaryEdges == 0 && !islandVerts[smallIdx].empty()) {
                for (const Vec3& p : islandVerts[smallIdx]) {
                    if (pointInsideClosedTris(p, islandTris[largeIdx], rep.islands[largeIdx].bounds)) {
                        return 0.0f;
                    }
                }
            }

            // Check triangle-edge piercing (surface intersection -> exact 0 gap!)
            if (boxDSq == 0.0f) {
                for (const auto& tSmall : islandTris[smallIdx]) {
                    AABB tb{
                        {std::min({tSmall[0].x, tSmall[1].x, tSmall[2].x}),
                         std::min({tSmall[0].y, tSmall[1].y, tSmall[2].y}),
                         std::min({tSmall[0].z, tSmall[1].z, tSmall[2].z})},
                        {std::max({tSmall[0].x, tSmall[1].x, tSmall[2].x}),
                         std::max({tSmall[0].y, tSmall[1].y, tSmall[2].y}),
                         std::max({tSmall[0].z, tSmall[1].z, tSmall[2].z})}
                    };
                    if (aabbDistSq(tb, rep.islands[largeIdx].bounds) > 0.0f) continue;
                    for (const auto& tLarge : islandTris[largeIdx]) {
                        if (segmentIntersectsTriangle(tSmall[0], tSmall[1], tLarge[0], tLarge[1], tLarge[2]) ||
                            segmentIntersectsTriangle(tSmall[1], tSmall[2], tLarge[0], tLarge[1], tLarge[2]) ||
                            segmentIntersectsTriangle(tSmall[2], tSmall[0], tLarge[0], tLarge[1], tLarge[2])) {
                            return 0.0f;
                        }
                    }
                }
            }

            // Compute minimum point-to-triangle distance in both directions
            float minSq = upperBoundSq;
            auto dirMinSq = [&](size_t src, size_t dst) {
                for (const Vec3& p : islandVerts[src]) {
                    AABB pb{p, p};
                    if (aabbDistSq(pb, rep.islands[dst].bounds) >= minSq) continue;
                    for (const auto& tri : islandTris[dst]) {
                        float dSq = pointTriangleDistSq(p, tri[0], tri[1], tri[2]);
                        if (dSq < minSq) {
                            minSq = dSq;
                            if (minSq < 1e-10f) return;
                        }
                    }
                }
            };
            dirMinSq(smallIdx, largeIdx);
            if (minSq > 1e-10f) dirMinSq(largeIdx, smallIdx);
            return minSq;
        };

        // Prim's MST starting from rootIsl
        std::vector<bool> inTree(nIsl, false);
        std::vector<float> bestDistSq(nIsl, std::numeric_limits<float>::infinity());
        std::vector<int> bestParent(nIsl, -1);

        inTree[rootIsl] = true;
        rep.islands[rootIsl].nearestOtherIslandGap = 0.0f;
        rep.islands[rootIsl].nearestOtherIslandId = static_cast<int>(rootIsl);

        for (size_t k = 0; k < nIsl; ++k) {
            if (k == rootIsl) continue;
            bestDistSq[k] = computePairGapSq(rootIsl, k, bestDistSq[k]);
            bestParent[k] = static_cast<int>(rootIsl);
        }

        for (size_t step = 1; step < nIsl; ++step) {
            size_t nextIsl = nIsl;
            float bestD2 = std::numeric_limits<float>::infinity();
            for (size_t k = 0; k < nIsl; ++k) {
                if (!inTree[k] && bestDistSq[k] < bestD2) {
                    bestD2 = bestDistSq[k];
                    nextIsl = k;
                }
            }
            if (nextIsl >= nIsl) break;
            inTree[nextIsl] = true;
            float gap = std::sqrt(std::max(0.0f, bestD2));
            rep.islands[nextIsl].nearestOtherIslandGap = gap;
            rep.islands[nextIsl].nearestOtherIslandId = bestParent[nextIsl];
            rep.maxIslandGapMeters = std::max(rep.maxIslandGapMeters, gap);

            if (gap > cfg.maxAllowedIslandGap) {
                const AABB& b = rep.islands[nextIsl].bounds;
                Vec3 c = (b.min + b.max) * 0.5f;
                addIssue(ValidationSeverity::Warning, "ISLAND_AIR_GAP",
                         "Island #" + std::to_string(nextIsl) + " (center " +
                         fmtFloat(c.x, "%.3f") + ", " + fmtFloat(c.y, "%.3f") + ", " + fmtFloat(c.z, "%.3f") +
                         ") floats with a " + fmtFloat(gap * 1000.0f, "%.2f") +
                         " mm gap from body island #" + std::to_string(bestParent[nextIsl]) + "!");
            }

            for (size_t k = 0; k < nIsl; ++k) {
                if (inTree[k]) continue;
                float candSq = computePairGapSq(nextIsl, k, bestDistSq[k]);
                if (candSq < bestDistSq[k]) {
                    bestDistSq[k] = candSq;
                    bestParent[k] = static_cast<int>(nextIsl);
                }
            }
        }
    }

    // 5. Ground Contact (bounds.min.y ~ 0.0) & Grid Cell Alignment
    if (cfg.requireGrounded && std::abs(model.bounds.min.y) > cfg.groundTolerance) {
        addIssue(ValidationSeverity::Warning, "UNGROUNDED_REST_POSE",
                 "Model bounds.min.y = " + fmtFloat(model.bounds.min.y, "%.4f") +
                 " m (expected 0.0000 m grounded sole/paw contact).");
    }

    if (cfg.checkGridCellAlignment && cfg.gridCellSize > 1e-4f) {
        Vec3 sz = model.size();
        auto checkAxis = [&](const char* axis, float v) {
            float cells = std::round(v / cfg.gridCellSize);
            float err = std::abs(v - cells * cfg.gridCellSize);
            if (err > cfg.gridCellTolerance) {
                addIssue(ValidationSeverity::Warning, "GRID_SIZE_MISALIGNED",
                         std::string("Axis ") + axis + " size " + fmtFloat(v, "%.4f") +
                         " m deviates by " + fmtFloat(err * 1000.0f, "%.1f") + " mm from 0.05m grid multiple.");
            }
        };
        checkAxis("X", sz.x);
        checkAxis("Y", sz.y);
        checkAxis("Z", sz.z);
    }

    // 6. Bilateral (-X, Y, Z) Symmetry Check
    if (cfg.checkBilateralSymmetry && !weldedPos.empty()) {
        size_t offCenterCount = 0;
        size_t unmatchedMirror = 0;
        const float tolSq = cfg.symmetryTolerance * cfg.symmetryTolerance;
        for (const Vec3& p : weldedPos) {
            if (std::abs(p.x) <= cfg.symmetryTolerance) continue;
            offCenterCount++;
            Vec3 mirror{-p.x, p.y, p.z};
            bool found = false;
            for (const Vec3& q : weldedPos) {
                if (lengthSq(q - mirror) <= tolSq) {
                    found = true;
                    break;
                }
            }
            if (!found) unmatchedMirror++;
        }
        if (offCenterCount > 0) {
            float asymRatio = static_cast<float>(unmatchedMirror) / static_cast<float>(offCenterCount);
            if (asymRatio > cfg.maxAllowedAsymmetryRatio) {
                addIssue(ValidationSeverity::Warning, "BILATERAL_ASYMMETRY",
                         std::to_string(unmatchedMirror) + " / " + std::to_string(offCenterCount) +
                         " lateral vertices (" + fmtFloat(asymRatio * 100.0f, "%.1f") +
                         "%) lack a symmetric (-x, y, z) mirror within " +
                         fmtFloat(cfg.symmetryTolerance * 1000.0f, "%.1f") + " mm.");
            }
        }
    }

    return rep;
}

ValidationReport MeshValidator::analyzeAnimation(const ObjModelData& model,
                                                 const std::vector<SkinVertexWeight>& weights,
                                                 const std::vector<AnimationPoseSample>& poses,
                                                 const std::string& animName,
                                                 const AnimationValidationConfig& cfg) {
    ValidationReport rep;
    rep.subjectName = animName;
    rep.triangleCount = model.triangleCount();

    auto addIssue = [&](ValidationSeverity sev, const char* code, const std::string& msg) {
        rep.issues.push_back({sev, code, msg});
    };

    const size_t vertCount = model.vertices.size();
    if (model.empty() || weights.size() != vertCount) {
        addIssue(ValidationSeverity::Error, "SKIN_WEIGHT_SIZE_MISMATCH",
                 "Skin weights size (" + std::to_string(weights.size()) +
                 ") does not match model vertex count (" + std::to_string(vertCount) + ").");
        return rep;
    }

    // 1. Validate skinning weight invariants (sum = 1, valid bone indices)
    size_t badWeightVerts = 0;
    for (size_t i = 0; i < vertCount; ++i) {
        const auto& sw = weights[i];
        int b0 = static_cast<int>(std::lround(sw.b0));
        int b1 = static_cast<int>(std::lround(sw.b1));
        float wSum = sw.w0 + sw.w1;
        if (b0 < 0 || b0 >= cfg.boneCount || b1 < 0 || b1 >= cfg.boneCount ||
            sw.w0 < -1e-4f || sw.w1 < -1e-4f || std::abs(wSum - 1.0f) > 1e-3f) {
            badWeightVerts++;
        }
    }
    if (badWeightVerts > 0) {
        addIssue(ValidationSeverity::Error, "INVALID_SKIN_WEIGHTS",
                 "Found " + std::to_string(badWeightVerts) +
                 " vertices with unnormalized weights or out-of-range bone indices.");
        return rep;
    }

    // Precompute unique welded rest edges & rest triangle areas for fast multi-pose evaluation
    std::unordered_map<PosKey, int, PosKeyHash> posMap;
    std::vector<int> weldedOf(vertCount, 0);
    std::vector<size_t> repVertOfWeld;
    for (size_t i = 0; i < vertCount; ++i) {
        const auto& v = model.vertices[i];
        PosKey pk{static_cast<int>(std::lround(v.x * 10000.0f)),
                  static_cast<int>(std::lround(v.y * 10000.0f)),
                  static_cast<int>(std::lround(v.z * 10000.0f))};
        auto [it, ins] = posMap.emplace(pk, static_cast<int>(repVertOfWeld.size()));
        if (ins) {
            weldedOf[i] = static_cast<int>(repVertOfWeld.size());
            repVertOfWeld.push_back(i);
        } else {
            weldedOf[i] = it->second;
        }
    }
    rep.weldedVertexCount = repVertOfWeld.size();

    struct RestEdge {
        size_t va, vb;
        float restLen;
        bool isRigid; // Both endpoints have identical bone assignment
    };
    std::unordered_map<DirectedEdgeKey, bool, DirectedEdgeKeyHash> seenEdge;
    std::vector<RestEdge> restEdges;
    restEdges.reserve(model.indices.size());

    auto isBoneAllowedZero = [&](int b) {
        return std::find(cfg.allowedZeroScaleBones.begin(), cfg.allowedZeroScaleBones.end(), b) !=
               cfg.allowedZeroScaleBones.end();
    };
    auto usesZeroAllowedBone = [&](size_t vi) {
        const auto& sw = weights[vi];
        int b0 = static_cast<int>(std::lround(sw.b0));
        int b1 = static_cast<int>(std::lround(sw.b1));
        return (sw.w0 > 1e-3f && isBoneAllowedZero(b0)) ||
               (sw.w1 > 1e-3f && isBoneAllowedZero(b1));
    };

    const size_t triCount = model.indices.size() / 3;
    std::vector<float> restTriArea(triCount, 0.0f);
    for (size_t t = 0; t < triCount; ++t) {
        uint32_t i0 = model.indices[t * 3 + 0];
        uint32_t i1 = model.indices[t * 3 + 1];
        uint32_t i2 = model.indices[t * 3 + 2];
        Vec3 p0{model.vertices[i0].x, model.vertices[i0].y, model.vertices[i0].z};
        Vec3 p1{model.vertices[i1].x, model.vertices[i1].y, model.vertices[i1].z};
        Vec3 p2{model.vertices[i2].x, model.vertices[i2].y, model.vertices[i2].z};
        restTriArea[t] = 0.5f * length(cross(p1 - p0, p2 - p0));

        uint32_t triIdx[3] = {i0, i1, i2};
        for (int e = 0; e < 3; ++e) {
            uint32_t ia = triIdx[e];
            uint32_t ib = triIdx[(e + 1) % 3];
            int wa = weldedOf[ia], wb = weldedOf[ib];
            if (wa == wb) continue;
            DirectedEdgeKey ek{std::min(wa, wb), std::max(wa, wb)};
            if (seenEdge.emplace(ek, true).second) {
                Vec3 pa{model.vertices[ia].x, model.vertices[ia].y, model.vertices[ia].z};
                Vec3 pb{model.vertices[ib].x, model.vertices[ib].y, model.vertices[ib].z};
                float len = length(pb - pa);
                if (len > 1e-4f) {
                    const auto& sa = weights[ia];
                    const auto& sb = weights[ib];
                    bool sameWeights = (std::abs(sa.b0 - sb.b0) < 0.01f &&
                                        std::abs(sa.b1 - sb.b1) < 0.01f &&
                                        std::abs(sa.w0 - sb.w0) < 1e-3f &&
                                        std::abs(sa.w1 - sb.w1) < 1e-3f &&
                                        (sa.w0 > 0.999f || std::abs(sa.b0 - sa.b1) < 0.01f));
                    restEdges.push_back({ia, ib, len, sameWeights});
                }
            }
        }
    }

    // 2. Evaluate every pose frame in the sequence
    std::vector<Vec3> prevLocalWelded;
    bool hasPrevFrame = false;

    size_t reflectedBoneEvents = 0;
    size_t nonUniformBoneEvents = 0;
    size_t shearedBoneEvents = 0;
    size_t rigidStretchEvents = 0;
    size_t blendedStretchEvents = 0;
    size_t candyWrapperCollapseEvents = 0;
    size_t areaDistortionEvents = 0;
    size_t jointDislocationEvents = 0;
    size_t velocitySpikeEvents = 0;

    std::string worstStretchPose;
    std::string worstCompressPose;
    std::string worstJointPose;
    std::string worstJointName;
    std::string worstSpeedPose;

    std::vector<Vec3> deformedPos(vertCount);
    std::vector<Vec3> deformedSkinNrm(vertCount);

    for (size_t f = 0; f < poses.size(); ++f) {
        const auto& pose = poses[f];
        if (static_cast<int>(pose.bones.size()) < cfg.boneCount) {
            addIssue(ValidationSeverity::Error, "POSE_BONE_COUNT_TOO_SMALL",
                     "Pose '" + pose.name + "' provides only " + std::to_string(pose.bones.size()) +
                     " bones (expected >= " + std::to_string(cfg.boneCount) + ").");
            return rep;
        }

        const float uniS = std::max(0.05f, pose.expectedUniformScale);

        // 2a. Bone matrix determinant, axial scale & shear checks
        std::vector<bool> boneCollapsedZero(static_cast<size_t>(cfg.boneCount), false);
        for (int b = 0; b < cfg.boneCount; ++b) {
            const Mat4& m = pose.bones[static_cast<size_t>(b)];
            Vec3 c0{m.m[0], m.m[1], m.m[2]};
            Vec3 c1{m.m[4], m.m[5], m.m[6]};
            Vec3 c2{m.m[8], m.m[9], m.m[10]};
            float s0 = length(c0), s1 = length(c1), s2 = length(c2);

            if (s0 < 1e-4f && s1 < 1e-4f && s2 < 1e-4f && isBoneAllowedZero(b)) {
                boneCollapsedZero[static_cast<size_t>(b)] = true;
                continue;
            }

            float det = mat4Determinant3x3(m);
            if (!std::isfinite(det) || det <= 1e-6f) {
                reflectedBoneEvents++;
            } else {
                float ns0 = s0 / uniS, ns1 = s1 / uniS, ns2 = s2 / uniS;
                if (ns0 > cfg.maxBoneScale || ns1 > cfg.maxBoneScale || ns2 > cfg.maxBoneScale ||
                    ns0 < cfg.minBoneScale || ns1 < cfg.minBoneScale || ns2 < cfg.minBoneScale) {
                    nonUniformBoneEvents++;
                }
                float cos01 = std::abs(dot(c0, c1)) / std::max(s0 * s1, 1e-6f);
                float cos12 = std::abs(dot(c1, c2)) / std::max(s1 * s2, 1e-6f);
                float cos20 = std::abs(dot(c2, c0)) / std::max(s2 * s0, 1e-6f);
                if (std::max({cos01, cos12, cos20}) > cfg.maxBoneShearCos) {
                    shearedBoneEvents++;
                }
            }
        }

        // 2b. Joint socket pivot continuity constraints
        for (const auto& jc : cfg.jointConstraints) {
            if (jc.parentBone < 0 || jc.parentBone >= cfg.boneCount ||
                jc.childBone < 0 || jc.childBone >= cfg.boneCount) {
                continue;
            }
            if (boneCollapsedZero[static_cast<size_t>(jc.parentBone)] ||
                boneCollapsedZero[static_cast<size_t>(jc.childBone)]) {
                continue;
            }
            Vec3 wp = pose.bones[static_cast<size_t>(jc.parentBone)].transformPoint(jc.restPivot);
            Vec3 wc = pose.bones[static_cast<size_t>(jc.childBone)].transformPoint(jc.restPivot);
            float err = length(wp - wc);
            if (err > rep.maxObservedJointError) {
                rep.maxObservedJointError = err;
                worstJointPose = pose.name;
                worstJointName = jc.name;
            }
            if (err > jc.maxDislocation) {
                jointDislocationEvents++;
            }
        }

        // 2c. Exact GPU Linear Blend Skinning (LBS) vertex & normal deformation
        for (size_t i = 0; i < vertCount; ++i) {
            const auto& v = model.vertices[i];
            const auto& sw = weights[i];
            int b0 = static_cast<int>(std::lround(sw.b0));
            int b1 = static_cast<int>(std::lround(sw.b1));
            Mat4 skinM = blendMat4(pose.bones[static_cast<size_t>(b0)], sw.w0,
                                   pose.bones[static_cast<size_t>(b1)], sw.w1);
            deformedPos[i] = skinM.transformPoint({v.x, v.y, v.z});
            Vec3 sn = skinM.transformDir({v.nx, v.ny, v.nz});
            deformedSkinNrm[i] = (lengthSq(sn) > 1e-12f) ? normalize(sn) : Vec3{0.0f, 1.0f, 0.0f};
        }

        auto vertCollapsedByZeroBone = [&](size_t vi) {
            if (!usesZeroAllowedBone(vi)) return false;
            const auto& sw = weights[vi];
            int b0 = static_cast<int>(std::lround(sw.b0));
            int b1 = static_cast<int>(std::lround(sw.b1));
            return (sw.w0 > 1e-3f && boneCollapsedZero[static_cast<size_t>(b0)]) ||
                   (sw.w1 > 1e-3f && boneCollapsedZero[static_cast<size_t>(b1)]);
        };

        // 2d. Edge stretch & candy-wrapper compression check
        for (const auto& re : restEdges) {
            if (vertCollapsedByZeroBone(re.va) || vertCollapsedByZeroBone(re.vb)) continue;
            float defLen = length(deformedPos[re.vb] - deformedPos[re.va]);
            float ratio = (defLen / re.restLen) / uniS;

            if (ratio > rep.maxObservedEdgeStretch) {
                rep.maxObservedEdgeStretch = ratio;
                worstStretchPose = pose.name;
            }
            if (ratio < rep.minObservedEdgeStretch) {
                rep.minObservedEdgeStretch = ratio;
                worstCompressPose = pose.name;
            }

            if (re.isRigid) {
                if (ratio > cfg.maxRigidEdgeStretch || ratio < cfg.minRigidEdgeCompress) {
                    rigidStretchEvents++;
                }
            } else {
                if (ratio > cfg.maxBlendedEdgeStretch) {
                    blendedStretchEvents++;
                } else if (ratio < cfg.minBlendedEdgeCompress) {
                    candyWrapperCollapseEvents++;
                }
            }
        }

        // 2e. Triangle area distortion & folded/inverted triangle normal check
        const float uniArea = uniS * uniS;
        for (size_t t = 0; t < triCount; ++t) {
            uint32_t i0 = model.indices[t * 3 + 0];
            uint32_t i1 = model.indices[t * 3 + 1];
            uint32_t i2 = model.indices[t * 3 + 2];
            if (restTriArea[t] < 1e-9f) continue;
            if (vertCollapsedByZeroBone(i0) || vertCollapsedByZeroBone(i1) || vertCollapsedByZeroBone(i2)) continue;

            Vec3 crossDef = cross(deformedPos[i1] - deformedPos[i0], deformedPos[i2] - deformedPos[i0]);
            float defDoubleArea = length(crossDef);
            float defArea = 0.5f * defDoubleArea;
            float areaRatio = (defArea / restTriArea[t]) / uniArea;

            if (areaRatio > cfg.maxAreaStretch || areaRatio < cfg.minAreaCompress) {
                areaDistortionEvents++;
            }
            if (defDoubleArea > 1e-10f) {
                Vec3 defGeoN = crossDef / defDoubleArea;
                Vec3 avgSkinN = normalize(deformedSkinNrm[i0] + deformedSkinNrm[i1] + deformedSkinNrm[i2]);
                if (dot(defGeoN, avgSkinN) < cfg.minNormalConsistencyDot) {
                    rep.invertedAnimTriangles++;
                }
            } else {
                rep.invertedAnimTriangles++;
            }
        }

        // 2f. Temporal frame-to-frame local limb velocity check (catches 1-frame IK elbow/knee pole flips!)
        std::vector<Vec3> curLocal(repVertOfWeld.size());
        for (size_t w = 0; w < repVertOfWeld.size(); ++w) {
            curLocal[w] = deformedPos[repVertOfWeld[w]] - pose.rootPos;
        }
        if (pose.dt > 1e-5f && hasPrevFrame && prevLocalWelded.size() == curLocal.size()) {
            for (size_t w = 0; w < curLocal.size(); ++w) {
                if (vertCollapsedByZeroBone(repVertOfWeld[w])) continue;
                float spd = length(curLocal[w] - prevLocalWelded[w]) / pose.dt;
                if (spd > rep.maxObservedLocalSpeed) {
                    rep.maxObservedLocalSpeed = spd;
                    worstSpeedPose = pose.name;
                }
                if (spd > cfg.maxLocalVertexSpeed) {
                    velocitySpikeEvents++;
                }
            }
        }
        prevLocalWelded = std::move(curLocal);
        hasPrevFrame = true;
    }

    if (reflectedBoneEvents > 0) {
        addIssue(ValidationSeverity::Error, "NEGATIVE_BONE_DETERMINANT",
                 "Detected " + std::to_string(reflectedBoneEvents) +
                 " bone matrices with det <= 0 (mirror reflection turns CCW faces inside-out!).");
    }
    if (nonUniformBoneEvents > 0) {
        addIssue(ValidationSeverity::Warning, "EXTREME_BONE_SCALE",
                 "Detected " + std::to_string(nonUniformBoneEvents) +
                 " bone matrices exceeding scale bounds [" + fmtFloat(cfg.minBoneScale) +
                 ".." + fmtFloat(cfg.maxBoneScale) + "].");
    }
    if (shearedBoneEvents > 0) {
        addIssue(ValidationSeverity::Warning, "BONE_MATRIX_SHEAR",
                 "Detected " + std::to_string(shearedBoneEvents) +
                 " non-orthogonal sheared bone matrices.");
    }
    if (jointDislocationEvents > 0) {
        addIssue(ValidationSeverity::Error, "JOINT_SOCKET_DISLOCATION",
                 "Detected " + std::to_string(jointDislocationEvents) +
                 " joint socket dislocations (worst: '" + worstJointName + "' in pose '" +
                 worstJointPose + "' = " + fmtFloat(rep.maxObservedJointError * 1000.0f, "%.2f") + " mm).");
    }
    if (rigidStretchEvents > 0) {
        addIssue(ValidationSeverity::Error, "RIGID_PART_DEFORMATION",
                 "Detected " + std::to_string(rigidStretchEvents) +
                 " stretched/squashed edges inside rigid islands (maxStretch=" +
                 fmtFloat(rep.maxObservedEdgeStretch, "%.3f") + " in '" + worstStretchPose + "').");
    }
    if (blendedStretchEvents > 0) {
        addIssue(ValidationSeverity::Warning, "RUBBER_HOSE_STRETCHING",
                 "Detected " + std::to_string(blendedStretchEvents) +
                 " over-stretched blended seam edges (maxStretch=" +
                 fmtFloat(rep.maxObservedEdgeStretch, "%.3f") + " in '" + worstStretchPose + "').");
    }
    if (candyWrapperCollapseEvents > 0) {
        addIssue(ValidationSeverity::Error, "CANDY_WRAPPER_PINCH",
                 "Detected " + std::to_string(candyWrapperCollapseEvents) +
                 " crushed/collapsed blended edges (minStretch=" +
                 fmtFloat(rep.minObservedEdgeStretch, "%.3f") + " in '" + worstCompressPose + "').");
    }
    if (areaDistortionEvents > 0) {
        addIssue(ValidationSeverity::Warning, "TRIANGLE_AREA_DISTORTION",
                 "Detected " + std::to_string(areaDistortionEvents) +
                 " triangle-frame area distortions outside [" + fmtFloat(cfg.minAreaCompress) +
                 ".." + fmtFloat(cfg.maxAreaStretch) + "].");
    }
    if (rep.invertedAnimTriangles > 0) {
        addIssue(ValidationSeverity::Error, "ANIM_TRIANGLE_INVERSION",
                 "Detected " + std::to_string(rep.invertedAnimTriangles) +
                 " self-folding / inside-out inverted triangles during animation playback!");
    }
    if (velocitySpikeEvents > 0) {
        addIssue(ValidationSeverity::Warning, "IK_POLE_FLIP_SPIKE",
                 "Detected " + std::to_string(velocitySpikeEvents) +
                 " sudden vertex velocity spikes (peak " + fmtFloat(rep.maxObservedLocalSpeed, "%.1f") +
                 " m/s in '" + worstSpeedPose + "', likely 1-frame IK elbow/knee flip!).");
    }

    return rep;
}

std::vector<JointSocketConstraint> MeshValidator::humanoidExplorerJointConstraints() {
    return {
        {"Waist",        0,  1, { 0.000f, 1.000f, 0.000f}, 0.003f},
        {"Neck",         1,  2, { 0.000f, 1.470f, 0.000f}, 0.003f},
        {"LeftElbow",    3,  4, { 0.215f, 1.100f, 0.000f}, 0.003f},
        {"RightElbow",   5,  6, {-0.215f, 1.100f, 0.000f}, 0.003f},
        {"LeftHip",      0,  7, { 0.095f, 0.880f, 0.000f}, 0.003f},
        {"LeftKnee",     7,  8, { 0.095f, 0.480f, 0.005f}, 0.003f},
        {"LeftAnkle",    8,  9, { 0.095f, 0.120f, 0.000f}, 0.003f},
        {"RightHip",     0, 10, {-0.095f, 0.880f, 0.000f}, 0.003f},
        {"RightKnee",   10, 11, {-0.095f, 0.480f, 0.005f}, 0.003f},
        {"RightAnkle",  11, 12, {-0.095f, 0.120f, 0.000f}, 0.003f}
    };
}

std::vector<JointSocketConstraint> MeshValidator::saberStagJointConstraints() {
    return {
        {"Neck",         1,  0, { 0.000f, 0.560f,  0.190f}, 0.006f},
        {"TailBase",     2,  3, { 0.000f, 0.390f, -0.250f}, 0.006f},
        {"FL_Shoulder",  1,  4, { 0.082f, 0.440f,  0.129f}, 0.006f},
        {"FL_Knee",      4,  5, { 0.092f, 0.196f,  0.106f}, 0.006f},
        {"FR_Shoulder",  1,  6, {-0.082f, 0.440f,  0.129f}, 0.006f},
        {"FR_Knee",      6,  7, {-0.092f, 0.196f,  0.106f}, 0.006f},
        {"HL_Hip",       2,  8, { 0.086f, 0.425f, -0.161f}, 0.006f},
        {"HL_Hock",      8,  9, { 0.091f, 0.205f, -0.227f}, 0.006f},
        {"HR_Hip",       2, 10, {-0.086f, 0.425f, -0.161f}, 0.006f},
        {"HR_Hock",     10, 11, {-0.091f, 0.205f, -0.227f}, 0.006f}
    };
}

} // namespace mega
