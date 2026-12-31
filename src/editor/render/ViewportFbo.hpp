#pragma once

#include <epoxy/gl.h>

namespace mega::editor {

// Reusable offscreen RGBA8 + Depth24 OpenGL framebuffer for editor viewports.
class ViewportFbo {
public:
    ViewportFbo() = default;
    ~ViewportFbo();

    ViewportFbo(const ViewportFbo&) = delete;
    ViewportFbo& operator=(const ViewportFbo&) = delete;

    bool ensureSize(int width, int height);
    void bind() const;
    void unbind() const;
    void destroy();

    GLuint colorTexture() const { return colorTex_; }
    int width() const { return width_; }
    int height() const { return height_; }
    bool valid() const { return fbo_ != 0 && colorTex_ != 0; }

private:
    GLuint fbo_ = 0;
    GLuint colorTex_ = 0;
    GLuint depthRbo_ = 0;
    int width_ = 0;
    int height_ = 0;
};

} // namespace mega::editor
