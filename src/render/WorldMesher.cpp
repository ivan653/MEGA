#include "render/WorldMesher.hpp"
#include <algorithm>
#include <cstddef>

namespace mega {

void ChunkMesh::destroy() {
    if (vao) { glDeleteVertexArrays(1, &vao); vao = 0; }
    if (vbo) { glDeleteBuffers(1, &vbo); vbo = 0; }
    if (ebo) { glDeleteBuffers(1, &ebo); ebo = 0; }
    indexCount = 0;
}

void ChunkMesh::upload(const std::vector<WorldVertex>& verts, const std::vector<uint32_t>& indices) {
    indexCount = static_cast<GLsizei>(indices.size());
    if (indexCount == 0 || verts.empty()) {
        destroy();
        return;
    }

    bounds.min = {verts[0].x, verts[0].y, verts[0].z};
    bounds.max = bounds.min;
    for (const auto& v : verts) {
        bounds.min.x = std::min(bounds.min.x, v.x);
        bounds.min.y = std::min(bounds.min.y, v.y);
        bounds.min.z = std::min(bounds.min.z, v.z);
        bounds.max.x = std::max(bounds.max.x, v.x);
        bounds.max.y = std::max(bounds.max.y, v.y);
        bounds.max.z = std::max(bounds.max.z, v.z);
    }

    if (vao == 0) {
        glGenVertexArrays(1, &vao);
        glGenBuffers(1, &vbo);
        glGenBuffers(1, &ebo);
    }

    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(verts.size() * sizeof(WorldVertex)),
                 verts.data(), GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(indices.size() * sizeof(uint32_t)),
                 indices.data(), GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                          (void*)offsetof(WorldVertex, x));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                          (void*)offsetof(WorldVertex, nx));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                          (void*)offsetof(WorldVertex, u));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                          (void*)offsetof(WorldVertex, ao));
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                          (void*)offsetof(WorldVertex, emissive));

    glBindVertexArray(0);
}

WorldMesher::~WorldMesher() {
    for (auto& [_, m] : meshes_) {
        m.destroy();
    }
    for (auto& [_, tm] : translucentMeshes_) {
        tm.destroy();
    }
    for (auto& [_, pm] : propMeshes_) {
        pm.destroy();
    }
    for (auto& [_, tpm] : translucentPropMeshes_) {
        tpm.destroy();
    }
}

void WorldMesher::syncWorld(WorldGrid& world) {
    auto& chunkMap = world.chunkMap();

    // Free GPU meshes for chunks that were unloaded
    for (auto it = meshes_.begin(); it != meshes_.end();) {
        if (chunkMap.find(it->first) == chunkMap.end()) {
            it->second.destroy();
            it = meshes_.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = translucentMeshes_.begin(); it != translucentMeshes_.end();) {
        if (chunkMap.find(it->first) == chunkMap.end()) {
            it->second.destroy();
            it = translucentMeshes_.erase(it);
        } else {
            ++it;
        }
    }

    // Build or update dirty chunks
    for (auto& [coord, chunk] : chunkMap) {
        if (chunk.dirty || meshes_.find(coord) == meshes_.end()) {
            buildChunkMesh(world, chunk, meshes_[coord], translucentMeshes_[coord]);
            chunk.dirty = false;
        }
    }

    if (world.propsDirty()) {
        buildPropMeshes(world);
        world.clearPropsDirty();
    }
}

void WorldMesher::render(const Frustum* frustum,
                         const Vec3* camPos,
                         bool allowUpper,
                         bool allowLower) const {
    struct DrawItem {
        float distSq;
        GLuint vao;
        GLsizei indexCount;
    };
    static std::vector<DrawItem> drawList;
    drawList.clear();

    auto aabbDistSq = [](const AABB& b, const Vec3& p) -> float {
        float dx = std::max({b.min.x - p.x, 0.0f, p.x - b.max.x});
        float dy = std::max({b.min.y - p.y, 0.0f, p.y - b.max.y});
        float dz = std::max({b.min.z - p.z, 0.0f, p.z - b.max.z});
        return dx * dx + dy * dy + dz * dz;
    };

    for (const auto& [coord, m] : meshes_) {
        if (m.indexCount == 0 || m.vao == 0) continue;
        if (!allowLower && coord.cy < 0) continue;
        if (!allowUpper && coord.cy >= 0) continue;
        if (frustum && !frustum->intersectsAABB(m.bounds)) continue;
        float d2 = camPos ? aabbDistSq(m.bounds, *camPos) : 0.0f;
        drawList.push_back({d2, m.vao, m.indexCount});
    }
    for (const auto& [coord, pm] : propMeshes_) {
        if (pm.indexCount == 0 || pm.vao == 0) continue;
        if (!allowLower && coord.cy < 0) continue;
        if (!allowUpper && coord.cy >= 0) continue;
        if (frustum && !frustum->intersectsAABB(pm.bounds)) continue;
        float d2 = camPos ? (aabbDistSq(pm.bounds, *camPos) + 0.05f) : 0.0f;
        drawList.push_back({d2, pm.vao, pm.indexCount});
    }

    if (camPos && drawList.size() > 1) {
        // Front-to-back sort maximizes Hardware Early-Z occlusion behind corridor walls!
        std::sort(drawList.begin(), drawList.end(),
                  [](const DrawItem& a, const DrawItem& b) { return a.distSq < b.distSq; });
    }

    for (const auto& cmd : drawList) {
        glBindVertexArray(cmd.vao);
        glDrawElements(GL_TRIANGLES, cmd.indexCount, GL_UNSIGNED_INT, nullptr);
    }
    glBindVertexArray(0);
}

void WorldMesher::renderTranslucent(const Frustum* frustum,
                                    const Vec3* camPos,
                                    bool allowUpper,
                                    bool allowLower) const {
    struct DrawItem {
        float distSq;
        GLuint vao;
        GLsizei indexCount;
    };
    static std::vector<DrawItem> drawList;
    drawList.clear();

    auto aabbDistSq = [](const AABB& b, const Vec3& p) -> float {
        float dx = std::max({b.min.x - p.x, 0.0f, p.x - b.max.x});
        float dy = std::max({b.min.y - p.y, 0.0f, p.y - b.max.y});
        float dz = std::max({b.min.z - p.z, 0.0f, p.z - b.max.z});
        return dx * dx + dy * dy + dz * dz;
    };

    for (const auto& [coord, m] : translucentMeshes_) {
        if (m.indexCount == 0 || m.vao == 0) continue;
        if (!allowLower && coord.cy < 0) continue;
        if (!allowUpper && coord.cy >= 0) continue;
        if (frustum && !frustum->intersectsAABB(m.bounds)) continue;
        float d2 = camPos ? aabbDistSq(m.bounds, *camPos) : 0.0f;
        drawList.push_back({d2, m.vao, m.indexCount});
    }
    for (const auto& [coord, pm] : translucentPropMeshes_) {
        if (pm.indexCount == 0 || pm.vao == 0) continue;
        if (!allowLower && coord.cy < 0) continue;
        if (!allowUpper && coord.cy >= 0) continue;
        if (frustum && !frustum->intersectsAABB(pm.bounds)) continue;
        float d2 = camPos ? aabbDistSq(pm.bounds, *camPos) : 0.0f;
        drawList.push_back({d2, pm.vao, pm.indexCount});
    }
    if (drawList.empty()) return;

    if (camPos && drawList.size() > 1) {
        // Back-to-front sort for proper alpha blending
        std::sort(drawList.begin(), drawList.end(),
                  [](const DrawItem& a, const DrawItem& b) { return a.distSq > b.distSq; });
    }

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    for (const auto& cmd : drawList) {
        glBindVertexArray(cmd.vao);
        glDrawElements(GL_TRIANGLES, cmd.indexCount, GL_UNSIGNED_INT, nullptr);
    }
    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

namespace {

struct FaceDef {
    int nx, ny, nz;
    float corners[4][3];
    float uvs[4][2];
};

constexpr FaceDef FACES[6] = {
    { 1, 0, 0,
      {{1,0,1}, {1,0,0}, {1,1,0}, {1,1,1}},
      {{0,1}, {1,1}, {1,0}, {0,0}} },
    {-1, 0, 0,
      {{0,0,0}, {0,0,1}, {0,1,1}, {0,1,0}},
      {{0,1}, {1,1}, {1,0}, {0,0}} },
    { 0, 1, 0,
      {{0,1,1}, {1,1,1}, {1,1,0}, {0,1,0}},
      {{0,1}, {1,1}, {1,0}, {0,0}} },
    { 0,-1, 0,
      {{0,0,0}, {1,0,0}, {1,0,1}, {0,0,1}},
      {{0,1}, {1,1}, {1,0}, {0,0}} },
    { 0, 0, 1,
      {{0,0,1}, {1,0,1}, {1,1,1}, {0,1,1}},
      {{0,1}, {1,1}, {1,0}, {0,0}} },
    { 0, 0,-1,
      {{1,0,0}, {0,0,0}, {0,1,0}, {1,1,0}},
      {{0,1}, {1,1}, {1,0}, {0,0}} }
};

inline float vertexAO(const WorldGrid& world, int x, int y, int z,
                      int nx, int ny, int nz, float cx, float cy, float cz) {
    int sx = (cx > 0.5f) ? 1 : -1;
    int sy = (cy > 0.5f) ? 1 : -1;
    int sz = (cz > 0.5f) ? 1 : -1;

    int ax = x + nx, ay = y + ny, az = z + nz;
    int side1 = 0, side2 = 0, corner = 0;

    if (nx != 0) {
        side1  = world.getCell(ax, ay + sy, az).isOpaque() ? 1 : 0;
        side2  = world.getCell(ax, ay, az + sz).isOpaque() ? 1 : 0;
        corner = world.getCell(ax, ay + sy, az + sz).isOpaque() ? 1 : 0;
    } else if (ny != 0) {
        side1  = world.getCell(ax + sx, ay, az).isOpaque() ? 1 : 0;
        side2  = world.getCell(ax, ay, az + sz).isOpaque() ? 1 : 0;
        corner = world.getCell(ax + sx, ay, az + sz).isOpaque() ? 1 : 0;
    } else {
        side1  = world.getCell(ax + sx, ay, az).isOpaque() ? 1 : 0;
        side2  = world.getCell(ax, ay + sy, az).isOpaque() ? 1 : 0;
        corner = world.getCell(ax + sx, ay + sy, az).isOpaque() ? 1 : 0;
    }

    int occ = (side1 && side2) ? 3 : (side1 + side2 + corner);
    static constexpr float AO_CURVE[4] = {1.0f, 0.72f, 0.48f, 0.28f};
    return AO_CURVE[occ];
}

} // namespace

void WorldMesher::buildChunkMesh(const WorldGrid& world, const Chunk& chunk,
                                 ChunkMesh& outOpaqueMesh, ChunkMesh& outTranslucentMesh) {
    std::vector<WorldVertex> verts;
    std::vector<uint32_t> indices;
    std::vector<WorldVertex> tVerts;
    std::vector<uint32_t> tIndices;
    verts.reserve(1024);
    indices.reserve(1536);

    const int baseX = chunk.cx * Chunk::SIZE;
    const int baseY = chunk.cy * Chunk::SIZE;
    const int baseZ = chunk.cz * Chunk::SIZE;

    for (int ly = 0; ly < Chunk::SIZE; ++ly) {
        for (int lz = 0; lz < Chunk::SIZE; ++lz) {
            for (int lx = 0; lx < Chunk::SIZE; ++lx) {
                const Cell& cell = chunk.at(lx, ly, lz);
                if (!cell.isSolid()) continue;

                const bool isGlass = cell.isTranslucent();
                auto& dstVerts = isGlass ? tVerts : verts;
                auto& dstIndices = isGlass ? tIndices : indices;

                int wx = baseX + lx;
                int wy = baseY + ly;
                int wz = baseZ + lz;
                float layer = static_cast<float>(static_cast<uint8_t>(cell.type));
                float emissive = cell.isEmissive() ? 1.0f : 0.0f;

                for (int f = 0; f < 6; ++f) {
                    const FaceDef& fd = FACES[f];
                    int nx = wx + fd.nx;
                    int ny = wy + fd.ny;
                    int nz = wz + fd.nz;

                    Cell neighbor = world.getCell(nx, ny, nz);
                    if (neighbor.isOpaque()) continue;
                    if (isGlass && neighbor.type == cell.type) continue;

                    uint32_t baseIdx = static_cast<uint32_t>(dstVerts.size());
                    float ao[4];
                    float topY = cell.topHeight();
                    for (int c = 0; c < 4; ++c) {
                        ao[c] = (cell.isEmissive() || isGlass)
                                    ? 1.0f
                                    : vertexAO(world, wx, wy, wz,
                                               fd.nx, fd.ny, fd.nz,
                                               fd.corners[c][0], fd.corners[c][1], fd.corners[c][2]);
                        WorldVertex v{};
                        v.x = static_cast<float>(wx) + fd.corners[c][0];
                        v.y = static_cast<float>(wy) + fd.corners[c][1] * topY;
                        v.z = static_cast<float>(wz) + fd.corners[c][2];
                        v.nx = static_cast<float>(fd.nx);
                        v.ny = static_cast<float>(fd.ny);
                        v.nz = static_cast<float>(fd.nz);
                        v.u = fd.uvs[c][0];
                        v.v = fd.uvs[c][1];
                        v.texLayer = layer;
                        v.ao = ao[c];
                        v.emissive = emissive;
                        dstVerts.push_back(v);
                    }

                    if (ao[0] + ao[2] > ao[1] + ao[3]) {
                        dstIndices.push_back(baseIdx + 0);
                        dstIndices.push_back(baseIdx + 1);
                        dstIndices.push_back(baseIdx + 2);
                        dstIndices.push_back(baseIdx + 0);
                        dstIndices.push_back(baseIdx + 2);
                        dstIndices.push_back(baseIdx + 3);
                    } else {
                        dstIndices.push_back(baseIdx + 1);
                        dstIndices.push_back(baseIdx + 2);
                        dstIndices.push_back(baseIdx + 3);
                        dstIndices.push_back(baseIdx + 1);
                        dstIndices.push_back(baseIdx + 3);
                        dstIndices.push_back(baseIdx + 0);
                    }
                }
            }
        }
    }

    outOpaqueMesh.upload(verts, indices);
    outTranslucentMesh.upload(tVerts, tIndices);
}

void WorldMesher::buildPropMeshes(const WorldGrid& world) {
    struct PropBucket {
        std::vector<WorldVertex> verts;
        std::vector<uint32_t> indices;
    };
    std::unordered_map<ChunkCoord, PropBucket, ChunkCoordHash> buckets;
    std::unordered_map<ChunkCoord, PropBucket, ChunkCoordHash> tBuckets;

    const auto& props = world.props();
    for (const auto& p : props) {
        float cxWorld = 0.5f * (p.box.min.x + p.box.max.x);
        float cyWorld = 0.5f * (p.box.min.y + p.box.max.y);
        float czWorld = 0.5f * (p.box.min.z + p.box.max.z);
        ChunkCoord key{
            WorldGrid::floorDiv(static_cast<int>(std::floor(cxWorld)), cfg::CHUNK_SIZE),
            WorldGrid::floorDiv(static_cast<int>(std::floor(cyWorld)), cfg::CHUNK_SIZE),
            WorldGrid::floorDiv(static_cast<int>(std::floor(czWorld)), cfg::CHUNK_SIZE)
        };
        auto& b = (p.material == BlockType::Glass) ? tBuckets[key] : buckets[key];

        float sx = p.box.max.x - p.box.min.x;
        float sy = p.box.max.y - p.box.min.y;
        float sz = p.box.max.z - p.box.min.z;
        float layer = static_cast<float>(static_cast<uint8_t>(p.material));
        float emissive = p.emissive ? 1.0f : 0.0f;

        for (int f = 0; f < 6; ++f) {
            const FaceDef& fd = FACES[f];
            uint32_t baseIdx = static_cast<uint32_t>(b.verts.size());

            // Enforce unified 1 meter = 32 pixels texel density on all props
            float faceW = (fd.nx != 0) ? sz : sx;
            float faceH = (fd.ny != 0) ? sz : sy;

            for (int c = 0; c < 4; ++c) {
                WorldVertex v{};
                v.x = p.box.min.x + fd.corners[c][0] * sx;
                v.y = p.box.min.y + fd.corners[c][1] * sy;
                v.z = p.box.min.z + fd.corners[c][2] * sz;
                v.nx = static_cast<float>(fd.nx);
                v.ny = static_cast<float>(fd.ny);
                v.nz = static_cast<float>(fd.nz);
                if (p.stretchUV) {
                    // 1:1 full-texture mapping for clocks, portraits, and menu boards
                    v.u = fd.uvs[c][0];
                    v.v = fd.uvs[c][1];
                } else if (p.emissive) {
                    // Keep lamp tube centered while preserving 1m = 32px scale
                    v.u = 0.5f + (fd.uvs[c][0] - 0.5f) * faceW;
                    v.v = 0.5f + (fd.uvs[c][1] - 0.5f) * faceH;
                } else {
                    v.u = fd.uvs[c][0] * faceW;
                    v.v = fd.uvs[c][1] * faceH;
                }
                v.texLayer = layer;
                bool nearFloor = (!p.emissive && fd.ny == 0 &&
                                  (std::abs(v.y - 1.0f) <= 0.06f || std::abs(v.y + 5.0f) <= 0.06f));
                v.ao = (p.material == BlockType::Glass) ? 1.0f : (nearFloor ? 0.62f : 0.94f);
                v.emissive = emissive;
                b.verts.push_back(v);
            }

            b.indices.push_back(baseIdx + 0);
            b.indices.push_back(baseIdx + 1);
            b.indices.push_back(baseIdx + 2);
            b.indices.push_back(baseIdx + 0);
            b.indices.push_back(baseIdx + 2);
            b.indices.push_back(baseIdx + 3);
        }
    }

    // Free unloaded prop chunk buffers
    for (auto it = propMeshes_.begin(); it != propMeshes_.end();) {
        if (buckets.find(it->first) == buckets.end()) {
            it->second.destroy();
            it = propMeshes_.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = translucentPropMeshes_.begin(); it != translucentPropMeshes_.end();) {
        if (tBuckets.find(it->first) == tBuckets.end()) {
            it->second.destroy();
            it = translucentPropMeshes_.erase(it);
        } else {
            ++it;
        }
    }

    // Upload active prop chunk buffers
    for (const auto& [coord, bucket] : buckets) {
        propMeshes_[coord].upload(bucket.verts, bucket.indices);
    }
    for (const auto& [coord, bucket] : tBuckets) {
        translucentPropMeshes_[coord].upload(bucket.verts, bucket.indices);
    }
}

} // namespace mega
