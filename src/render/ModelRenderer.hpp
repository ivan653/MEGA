#pragma once

#include "core/Config.hpp"
#include "core/Math3D.hpp"
#include "core/MeshValidator.hpp"
#include "core/ObjLoader.hpp"
#include "render/Shader.hpp"
#include "world/gen/MegaGenerator.hpp"
#include <array>
#include <epoxy/gl.h>
#include <string>
#include <unordered_map>
#include <vector>

namespace mega {

struct ModelRenderInstance {
    Mat4 modelMatrix = Mat4::identity();
    Vec3 tint{1.0f, 1.0f, 1.0f};
};

static constexpr int MODEL_SKIN_BONES = 16;

struct ModelSkinnedInstance {
    std::array<Mat4, MODEL_SKIN_BONES> bones;
    Vec3 tint{1.0f, 1.0f, 1.0f};

    ModelSkinnedInstance() {
        for (int i = 0; i < MODEL_SKIN_BONES; ++i) bones[i] = Mat4::identity();
    }
};

// Loads Wavefront .obj + .mtl 3D models onto GPU and renders them with MEGA's pixelated 3D lighting
class ModelRenderer {
public:
    ModelRenderer() = default;
    ~ModelRenderer();

    bool init();
    bool loadModel(const std::string& objPath, ModelSkinProfile profile = ModelSkinProfile::HornedRat);
    const ObjModelData& data() const { return cpuData_; }

    void renderInstances(const Mat4& view, const Mat4& proj,
                         const Vec3& camPos, const Vec3& camDir,
                         bool flashlightOn,
                         const GameSettings& settings,
                         const std::vector<PointLight3D>& sortedLights,
                         const std::vector<ModelRenderInstance>& instances,
                         const Vec3* flashlightOrigin = nullptr,
                         const BiomeFogConfig* fogOverride = nullptr) const;

    void renderSkinnedInstances(const Mat4& view, const Mat4& proj,
                                const Vec3& camPos, const Vec3& camDir,
                                bool flashlightOn,
                                const GameSettings& settings,
                                const std::vector<PointLight3D>& sortedLights,
                                const std::vector<ModelSkinnedInstance>& instances,
                                const Vec3* flashlightOrigin = nullptr,
                                const BiomeFogConfig* fogOverride = nullptr) const;

private:
    struct GpuSubmesh {
        GLsizei indexOffset = 0;
        GLsizei indexCount = 0;
        GLuint textureId = 0;
        bool alphaCutout = false;
        bool doubleSided = false;
    };

    GLuint vao_ = 0;
    GLuint vbo_ = 0;
    GLuint skinVbo_ = 0;
    GLuint ebo_ = 0;
    GLuint instanceVbo_ = 0;
    GLuint boneUbo_ = 0;
    mutable size_t instanceCapacity_ = 0;
    GLsizei indexCount_ = 0;
    Shader shader_;
    ObjModelData cpuData_;
    std::vector<GpuSubmesh> gpuSubmeshes_;
    std::unordered_map<std::string, GLuint> textureCache_;

    void destroyGpuMesh();
    void drawSubmeshesInstanced(GLsizei instCount) const;
    void bindCommonUniforms(const Mat4& view, const Mat4& proj,
                            const Vec3& camPos, const Vec3& camDir,
                            bool flashlightOn,
                            const GameSettings& settings,
                            const std::vector<PointLight3D>& sortedLights,
                            const Vec3* flashlightOrigin = nullptr,
                            const BiomeFogConfig* fogOverride = nullptr) const;
};

} // namespace mega
