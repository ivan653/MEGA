#pragma once

#include "core/Math3D.hpp"
#include "render/Shader.hpp"
#include "render/TextureAtlas.hpp"
#include "render/WorldMesher.hpp"
#include "world/gen/ModularTileGenerator.hpp"
#include <epoxy/gl.h>

namespace mega {

// Fast, stripped-down OpenGL 3.3 Core 3D preview (no HDR, no bloom, no AI/entities/particles)
class Preview3DView {
public:
    Preview3DView() = default;
    ~Preview3DView();

    bool init();
    void syncMesh(WorldGrid& world);
    void render(const ModularGenOutput& gen, float dt);
    void resetCamera(const Vec3& focusPos);

private:
    Shader shader_;
    TextureAtlas atlas_;
    WorldMesher mesher_;

    GLuint fbo_ = 0;
    GLuint colorTex_ = 0;
    GLuint depthRbo_ = 0;
    int fboW_ = 0;
    int fboH_ = 0;

    Vec3 camPos_{12.0f, 18.0f, 22.0f};
    float camYaw_ = -2.1f;
    float camPitch_ = -0.55f;
    float moveSpeed_ = 16.0f;
    bool wireframe_ = false;
    bool useTextures_ = true;
    bool frustumCull_ = true;
    bool cutawayEnabled_ = true;
    float cutawayY_ = 3.8f;

    void ensureFboSize(int w, int h);
    void destroyFbo();
};

} // namespace mega
