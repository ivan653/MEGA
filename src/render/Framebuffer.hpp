#pragma once

#include "render/Shader.hpp"
#include <epoxy/gl.h>

namespace mega {

class Framebuffer {
public:
    Framebuffer() = default;
    ~Framebuffer();

    bool init(int width, int height);
    void bind() const;
    void unbind(int windowWidth, int windowHeight) const;
    void present(int windowWidth, int windowHeight) const;

    int width() const { return width_; }
    int height() const { return height_; }

private:
    int width_ = 0;
    int height_ = 0;
    int bloomW_ = 0;
    int bloomH_ = 0;
    GLuint fbo_ = 0;
    GLuint colorTex_ = 0;
    GLuint depthRbo_ = 0;
    GLuint bloomFbo_[2] = {0, 0};
    GLuint bloomTex_[2] = {0, 0};
    GLuint quadVao_ = 0;
    GLuint quadVbo_ = 0;
    Shader bloomShader_;
    Shader postShader_;
};

} // namespace mega
