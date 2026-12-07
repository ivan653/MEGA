#pragma once

#include "world/WorldGrid.hpp"
#include <epoxy/gl.h>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace mega {

struct WorldVertex {
    float x, y, z;
    float nx, ny, nz;
    float u, v;
    float texLayer;
    float ao;
    float emissive;
};

struct ChunkMesh {
    GLuint vao = 0;
    GLuint vbo = 0;
    GLuint ebo = 0;
    GLsizei indexCount = 0;
    AABB bounds{};

    void destroy();
    void upload(const std::vector<WorldVertex>& verts, const std::vector<uint32_t>& indices);
};

class WorldMesher {
public:
    WorldMesher() = default;
    ~WorldMesher();

    void syncWorld(WorldGrid& world);
    void render(const Frustum* frustum = nullptr,
                const Vec3* camPos = nullptr,
                bool allowUpper = true,
                bool allowLower = true) const;
    void renderTranslucent(const Frustum* frustum = nullptr,
                           const Vec3* camPos = nullptr,
                           bool allowUpper = true,
                           bool allowLower = true) const;

private:
    std::unordered_map<ChunkCoord, ChunkMesh, ChunkCoordHash> meshes_;
    std::unordered_map<ChunkCoord, ChunkMesh, ChunkCoordHash> translucentMeshes_;
    std::unordered_map<ChunkCoord, ChunkMesh, ChunkCoordHash> propMeshes_;
    std::unordered_map<ChunkCoord, ChunkMesh, ChunkCoordHash> translucentPropMeshes_;
    void buildChunkMesh(const WorldGrid& world, const Chunk& chunk,
                        ChunkMesh& outOpaqueMesh, ChunkMesh& outTranslucentMesh);
    void buildPropMeshes(const WorldGrid& world);
};

} // namespace mega
