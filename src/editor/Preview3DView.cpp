#include "editor/Preview3DView.hpp"
#include "imgui.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace mega {

namespace {

const char* kPreviewVert = R"GLSL(
#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;
layout (location = 2) in vec3 aUvLayer;
layout (location = 3) in float aAo;
layout (location = 4) in float aEmissive;

uniform mat4 uViewProj;

out vec3 vNormal;
out vec3 vUvLayer;
out float vAo;
out float vEmissive;
out float vWorldY;

void main() {
    vNormal = aNormal;
    vUvLayer = aUvLayer;
    vAo = aAo;
    vEmissive = aEmissive;
    vWorldY = aPos.y;
    gl_Position = uViewProj * vec4(aPos, 1.0);
}
)GLSL";

const char* kPreviewFrag = R"GLSL(
#version 330 core
in vec3 vNormal;
in vec3 vUvLayer;
in float vAo;
in float vEmissive;
in float vWorldY;

uniform sampler2DArray uAtlas;
uniform int uUseTextures;
uniform int uCutawayEnabled;
uniform float uCutawayY;

out vec4 FragColor;

void main() {
    if (uCutawayEnabled != 0 && vWorldY > uCutawayY) {
        discard;
    }
    vec3 n = normalize(vNormal);
    vec3 lightDir = normalize(vec3(0.45, 0.85, 0.35));
    float ndl = max(dot(n, lightDir), 0.0);
    float hemi = 0.42 + 0.58 * ndl;

    vec3 baseCol;
    if (uUseTextures != 0) {
        baseCol = texture(uAtlas, vUvLayer).rgb;
    } else {
        float h = clamp((vWorldY + 8.0) / 18.0, 0.0, 1.0);
        baseCol = mix(vec3(0.28, 0.48, 0.72), vec3(0.78, 0.62, 0.38), h);
    }

    vec3 col = baseCol * hemi * mix(0.55, 1.0, vAo);
    col += baseCol * vEmissive * 0.9;
    FragColor = vec4(col, 1.0);
}
)GLSL";

} // namespace

Preview3DView::~Preview3DView() {
    destroyFbo();
}

bool Preview3DView::init() {
    if (!atlas_.init()) return false;
    if (!shader_.compile(kPreviewVert, kPreviewFrag)) return false;
    return true;
}

void Preview3DView::destroyFbo() {
    if (depthRbo_) { glDeleteRenderbuffers(1, &depthRbo_); depthRbo_ = 0; }
    if (colorTex_) { glDeleteTextures(1, &colorTex_); colorTex_ = 0; }
    if (fbo_) { glDeleteFramebuffers(1, &fbo_); fbo_ = 0; }
    fboW_ = 0;
    fboH_ = 0;
}

void Preview3DView::ensureFboSize(int w, int h) {
    w = std::max(64, w);
    h = std::max(64, h);
    if (w == fboW_ && h == fboH_ && fbo_ != 0) return;

    destroyFbo();
    fboW_ = w;
    fboH_ = h;

    glGenFramebuffers(1, &fbo_);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);

    glGenTextures(1, &colorTex_);
    glBindTexture(GL_TEXTURE_2D, colorTex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorTex_, 0);

    glGenRenderbuffers(1, &depthRbo_);
    glBindRenderbuffer(GL_RENDERBUFFER, depthRbo_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depthRbo_);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Preview3DView::syncMesh(WorldGrid& world) {
    mesher_.syncWorld(world);
}

void Preview3DView::resetCamera(const Vec3& focusPos) {
    camPos_ = focusPos + Vec3{14.0f, 18.0f, 18.0f};
    camYaw_ = -2.25f;
    camPitch_ = -0.60f;
    cutawayY_ = (focusPos.y < -1.0f) ? -2.2f : 3.8f;
}

void Preview3DView::render(const ModularGenOutput& gen, float dt) {
    // Fast 3D toolbar with real-time Cutaway Roofs / Y-Slice diorama mode!
    ImGui::Checkbox("Cutaway Roofs", &cutawayEnabled_);
    if (cutawayEnabled_) {
        ImGui::SameLine(0.0f, 4.0f);
        ImGui::SetNextItemWidth(78.0f);
        ImGui::DragFloat("Cut Y", &cutawayY_, 0.15f, -8.0f, 32.0f, "%.1fm");
        ImGui::SameLine(0.0f, 3.0f);
        if (ImGui::SmallButton("Util")) cutawayY_ = 3.8f;
        ImGui::SameLine(0.0f, 2.0f);
        if (ImGui::SmallButton("Sewers")) cutawayY_ = -2.2f;
    }
    ImGui::SameLine(0.0f, 8.0f);
    ImGui::Checkbox("Tex", &useTextures_);
    ImGui::SameLine(0.0f, 4.0f);
    ImGui::Checkbox("Wire", &wireframe_);
    ImGui::SameLine(0.0f, 4.0f);
    ImGui::Checkbox("Cull", &frustumCull_);
    ImGui::SameLine(0.0f, 6.0f);
    ImGui::SetNextItemWidth(72.0f);
    ImGui::DragFloat("Spd", &moveSpeed_, 0.5f, 2.0f, 80.0f, "%.0f m/s");
    ImGui::SameLine(0.0f, 6.0f);
    if (ImGui::SmallButton("Reset Cam")) {
        resetCamera(gen.result.spawnPos);
    }
    ImGui::SameLine();
    ImGui::TextDisabled("RMB+WASD Fly");

    ImVec2 avail = ImGui::GetContentRegionAvail();
    int vw = std::max(64, static_cast<int>(avail.x));
    int vh = std::max(64, static_cast<int>(avail.y));
    ensureFboSize(vw, vh);

    // Compute camera basis
    Vec3 forward{
        std::cos(camPitch_) * std::cos(camYaw_),
        std::sin(camPitch_),
        std::cos(camPitch_) * std::sin(camYaw_)
    };
    forward = normalize(forward);
    Vec3 right = normalize(cross(forward, {0.0f, 1.0f, 0.0f}));
    Vec3 up = normalize(cross(right, forward));

    // Render offscreen FBO (stripped-down single-pass)
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glViewport(0, 0, fboW_, fboH_);
    glEnable(GL_DEPTH_TEST);
    if (cutawayEnabled_) glDisable(GL_CULL_FACE);
    else { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); }
    glClearColor(0.08f, 0.10f, 0.13f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    if (wireframe_) glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);

    float aspect = static_cast<float>(fboW_) / static_cast<float>(fboH_);
    Mat4 proj = Mat4::perspective(1.15f, aspect, 0.15f, 350.0f);
    Mat4 view = Mat4::lookAt(camPos_, camPos_ + forward, up);
    Mat4 viewProj = proj * view;

    Frustum frustum;
    if (frustumCull_) frustum = Frustum::fromMatrix(viewProj);

    shader_.use();
    shader_.setMat4("uViewProj", viewProj);
    shader_.setInt("uAtlas", 0);
    shader_.setInt("uUseTextures", useTextures_ ? 1 : 0);
    shader_.setInt("uCutawayEnabled", cutawayEnabled_ ? 1 : 0);
    shader_.setFloat("uCutawayY", cutawayY_);
    atlas_.bind(0);

    mesher_.render(frustumCull_ ? &frustum : nullptr, &camPos_, true, true);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    mesher_.renderTranslucent(frustumCull_ ? &frustum : nullptr, &camPos_, true, true);
    glDisable(GL_BLEND);

    if (wireframe_) glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    // Display inside ImGui (flip V for OpenGL texture origin)
    ImTextureID texId = static_cast<ImTextureID>(static_cast<uintptr_t>(colorTex_));
    ImGui::Image(texId, ImVec2(static_cast<float>(vw), static_cast<float>(vh)),
                 ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));

    // Free-fly controls when hovering image and holding RMB
    if (ImGui::IsItemHovered() && ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        ImGuiIO& io = ImGui::GetIO();
        camYaw_ += io.MouseDelta.x * 0.0055f;
        camPitch_ = std::clamp(camPitch_ - io.MouseDelta.y * 0.0055f, -1.52f, 1.52f);

        float spd = moveSpeed_ * (io.KeyShift ? 2.2f : 1.0f) * dt;
        if (ImGui::IsKeyDown(ImGuiKey_W)) camPos_ += forward * spd;
        if (ImGui::IsKeyDown(ImGuiKey_S)) camPos_ -= forward * spd;
        if (ImGui::IsKeyDown(ImGuiKey_D)) camPos_ += right * spd;
        if (ImGui::IsKeyDown(ImGuiKey_A)) camPos_ -= right * spd;
        if (ImGui::IsKeyDown(ImGuiKey_Space) || ImGui::IsKeyDown(ImGuiKey_E)) camPos_.y += spd;
        if (ImGui::IsKeyDown(ImGuiKey_LeftCtrl) || ImGui::IsKeyDown(ImGuiKey_Q)) camPos_.y -= spd;
    }
}

} // namespace mega
