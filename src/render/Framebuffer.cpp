#include "render/Framebuffer.hpp"
#include <algorithm>
#include <iostream>

namespace mega {

Framebuffer::~Framebuffer() {
    if (fbo_) glDeleteFramebuffers(1, &fbo_);
    if (colorTex_) glDeleteTextures(1, &colorTex_);
    if (depthRbo_) glDeleteRenderbuffers(1, &depthRbo_);
    if (bloomFbo_[0] || bloomFbo_[1]) glDeleteFramebuffers(2, bloomFbo_);
    if (bloomTex_[0] || bloomTex_[1]) glDeleteTextures(2, bloomTex_);
    if (quadVao_) glDeleteVertexArrays(1, &quadVao_);
    if (quadVbo_) glDeleteBuffers(1, &quadVbo_);
}

bool Framebuffer::init(int width, int height) {
    width_ = width;
    height_ = height;
    bloomW_ = std::max(1, width_ / 4);
    bloomH_ = std::max(1, height_ / 4);

    glGenFramebuffers(1, &fbo_);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);

    glGenTextures(1, &colorTex_);
    glBindTexture(GL_TEXTURE_2D, colorTex_);
    // Full 16-bit float HDR precision prevents dark-corridor quantization/banding artifacts
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width_, height_, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorTex_, 0);

    glGenRenderbuffers(1, &depthRbo_);
    glBindRenderbuffer(GL_RENDERBUFFER, depthRbo_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width_, height_);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depthRbo_);

    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        std::cerr << "Framebuffer is incomplete!\n";
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return false;
    }

    // Quarter-resolution (320x180) ping-pong FBOs for separable 2-pass HDR bloom
    glGenFramebuffers(2, bloomFbo_);
    glGenTextures(2, bloomTex_);
    for (int i = 0; i < 2; ++i) {
        glBindFramebuffer(GL_FRAMEBUFFER, bloomFbo_[i]);
        glBindTexture(GL_TEXTURE_2D, bloomTex_[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, bloomW_, bloomH_, 0, GL_RGBA, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, bloomTex_[i], 0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            std::cerr << "Bloom Framebuffer is incomplete!\n";
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            return false;
        }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    const float quadVerts[] = {
        -1.0f, -1.0f, 0.0f, 0.0f,
         1.0f, -1.0f, 1.0f, 0.0f,
         1.0f,  1.0f, 1.0f, 1.0f,
        -1.0f, -1.0f, 0.0f, 0.0f,
         1.0f,  1.0f, 1.0f, 1.0f,
        -1.0f,  1.0f, 0.0f, 1.0f
    };

    glGenVertexArrays(1, &quadVao_);
    glGenBuffers(1, &quadVbo_);
    glBindVertexArray(quadVao_);
    glBindBuffer(GL_ARRAY_BUFFER, quadVbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quadVerts), quadVerts, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
    glBindVertexArray(0);

    const std::string vs = R"(#version 330 core
layout (location = 0) in vec2 aPos;
layout (location = 1) in vec2 aUV;
out vec2 vUV;
void main() {
    vUV = aUV;
    gl_Position = vec4(aPos, 0.0, 1.0);
})";

    // Fast quarter-res separable 5-tap Gaussian bloom (replaces 40-tap per-pixel fullscreen loop!)
    const std::string bloomFs = R"(#version 330 core
in vec2 vUV;
out vec3 FragColor;
uniform sampler2D uSrcTex;
uniform vec2 uStep;
uniform int uHorizontal;

vec3 fetchTap(vec2 uv) {
    vec3 c = texture(uSrcTex, uv).rgb;
    return (uHorizontal != 0) ? max(c - vec3(0.75), vec3(0.0)) : c;
}

void main() {
    vec3 sum = fetchTap(vUV) * 0.28;
    sum += fetchTap(vUV + uStep * 1.45) * 0.23;
    sum += fetchTap(vUV - uStep * 1.45) * 0.23;
    sum += fetchTap(vUV + uStep * 3.35) * 0.13;
    sum += fetchTap(vUV - uStep * 3.35) * 0.13;
    FragColor = sum;
})";

    // PS3-era final composite: only 2 texture fetches per fullscreen pixel!
    const std::string postFs = R"(#version 330 core
in vec2 vUV;
out vec4 FragColor;
uniform sampler2D uScreenTex;
uniform sampler2D uBloomTex;
uniform vec2 uRetroSize;

void main() {
    vec3 hdr = texture(uScreenTex, vUV).rgb;
    vec3 bloom = texture(uBloomTex, vUV).rgb;
    hdr += bloom * vec3(0.75, 0.90, 1.10);

    // ACES-inspired filmic tonemapping
    vec3 x = max(vec3(0.0), hdr - 0.004);
    vec3 col = (x * (6.2 * x + 0.5)) / (x * (6.2 * x + 1.7) + 0.06);

    // PS3-era slight desaturation & cold shadow tint
    float luma = dot(col, vec3(0.299, 0.587, 0.114));
    col = mix(vec3(luma), col, 0.84);
    col = pow(clamp(col, 0.0, 1.0), vec3(0.96, 0.95, 0.92));

    // Vignette
    vec2 d = vUV - vec2(0.5);
    float vig = clamp(1.0 - dot(d, d) * 0.75, 0.35, 1.0);
    col *= vig;

    // Fast ALU hash grain (avoids transcendental sin() on every fullscreen pixel)
    vec2 p = floor(vUV * uRetroSize);
    float grain = fract(dot(p, vec2(0.06711056, 0.00583715)) * 52.9829189);
    col += (grain - 0.5) * (1.5 / 255.0);

    FragColor = vec4(clamp(col, 0.0, 1.0), 1.0);
})";

    return bloomShader_.compile(vs, bloomFs) && postShader_.compile(vs, postFs);
}

void Framebuffer::bind() const {
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glViewport(0, 0, width_, height_);
}

void Framebuffer::unbind(int windowWidth, int windowHeight) const {
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, windowWidth, windowHeight);
}

void Framebuffer::present(int windowWidth, int windowHeight) const {
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glBindVertexArray(quadVao_);

    // Pass 1: Downsample bright highlights + horizontal blur at 320x180
    glBindFramebuffer(GL_FRAMEBUFFER, bloomFbo_[0]);
    glViewport(0, 0, bloomW_, bloomH_);
    bloomShader_.use();
    bloomShader_.setInt("uSrcTex", 0);
    bloomShader_.setInt("uHorizontal", 1);
    glUniform2f(bloomShader_.loc("uStep"), 1.0f / static_cast<float>(bloomW_), 0.0f);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, colorTex_);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    // Pass 2: Vertical blur at 320x180
    glBindFramebuffer(GL_FRAMEBUFFER, bloomFbo_[1]);
    bloomShader_.setInt("uHorizontal", 0);
    glUniform2f(bloomShader_.loc("uStep"), 0.0f, 1.0f / static_cast<float>(bloomH_));
    glBindTexture(GL_TEXTURE_2D, bloomTex_[0]);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    // Pass 3: Composite scene + bloom onto window backbuffer (2 fetches/pixel!)
    unbind(windowWidth, windowHeight);
    postShader_.use();
    postShader_.setInt("uScreenTex", 0);
    postShader_.setInt("uBloomTex", 1);
    glUniform2f(postShader_.loc("uRetroSize"),
                static_cast<float>(width_), static_cast<float>(height_));

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, colorTex_);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, bloomTex_[1]);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(0);
    glEnable(GL_DEPTH_TEST);
}

} // namespace mega
