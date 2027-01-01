#pragma once

#include "editor/panels/PlacePalettePanel.hpp"
#include "render/Shader.hpp"
#include "render/TextureAtlas.hpp"
#include "render/WorldMesher.hpp"
#include <epoxy/gl.h>
#include <string>
#include <unordered_map>

namespace mega::editor {

// Real-time offscreen OpenGL FBO 3D Thumbnail Renderer for PlacePalettePanel.
// Renders actual 3D WorldMesher + TextureAtlas + .obj geometry from a 3/4 isometric
// studio camera into cached 96x96 GL_TEXTURE_2D icons (zero hand-drawn 2D icons!).
class ThumbnailRenderer {
public:
    ThumbnailRenderer() = default;
    ~ThumbnailRenderer();

    bool init();

    // Returns a valid GLuint texture ID (or 0 if deferred to next frame budget).
    // Renders lazily (up to maxPerFrame_ thumbnails per frame for 0ms startup stutter).
    GLuint getOrRenderThumbnail(const PlaceCatalogItem& item);

    void beginFrame() { renderedThisFrame_ = 0; }
    void clearCache();

private:
    static constexpr int THUMB_SIZE = 96;
    static constexpr int MAX_PER_FRAME = 6;

    Shader meshShader_;
    Shader objShader_;
    TextureAtlas atlas_;
    GLuint fbo_ = 0;
    GLuint depthRbo_ = 0;
    bool initialized_ = false;
    int renderedThisFrame_ = 0;
    std::unordered_map<std::string, GLuint> cache_;

    GLuint renderItemToTexture(const PlaceCatalogItem& item);
};

} // namespace mega::editor
