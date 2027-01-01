#include "editor/render/ThumbnailRenderer.hpp"
#include "core/ObjLoader.hpp"
#include "editor/core/RoomBrushTool.hpp"
#include "world/WorldGrid.hpp"
#include <algorithm>
#include <cmath>

namespace mega::editor {

namespace {

const char* kThumbMeshVert = R"GLSL(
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

void main() {
    vNormal = aNormal;
    vUvLayer = aUvLayer;
    vAo = aAo;
    vEmissive = aEmissive;
    gl_Position = uViewProj * vec4(aPos, 1.0);
}
)GLSL";

const char* kThumbMeshFrag = R"GLSL(
#version 330 core
in vec3 vNormal;
in vec3 vUvLayer;
in float vAo;
in float vEmissive;

uniform sampler2DArray uAtlas;
uniform float uAlpha;

out vec4 FragColor;

void main() {
    vec3 n = normalize(vNormal);
    vec3 key = normalize(vec3(0.55, 0.82, 0.42));
    vec3 fill = normalize(vec3(-0.6, 0.3, -0.4));
    float lit = 0.36 + 0.56 * max(dot(n, key), 0.0) + 0.16 * max(dot(n, fill), 0.0);
    vec4 tex = texture(uAtlas, vUvLayer);
    vec3 col = tex.rgb * lit * mix(0.68, 1.0, vAo);
    col += tex.rgb * vEmissive * 1.1;
    FragColor = vec4(col, tex.a * uAlpha);
}
)GLSL";

const char* kThumbObjVert = R"GLSL(
#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;
layout (location = 2) in vec3 aColor;

uniform mat4 uMVP;

out vec3 vNormal;
out vec3 vColor;

void main() {
    vNormal = aNormal;
    vColor = aColor;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)GLSL";

const char* kThumbObjFrag = R"GLSL(
#version 330 core
in vec3 vNormal;
in vec3 vColor;
out vec4 FragColor;

void main() {
    vec3 n = normalize(vNormal);
    vec3 key = normalize(vec3(0.55, 0.82, 0.42));
    float lit = 0.38 + 0.62 * max(dot(n, key), 0.0);
    FragColor = vec4(vColor * lit, 1.0);
}
)GLSL";

void expandAABB(AABB& dst, const AABB& src) {
    dst.min.x = std::min(dst.min.x, src.min.x);
    dst.min.y = std::min(dst.min.y, src.min.y);
    dst.min.z = std::min(dst.min.z, src.min.z);
    dst.max.x = std::max(dst.max.x, src.max.x);
    dst.max.y = std::max(dst.max.y, src.max.y);
    dst.max.z = std::max(dst.max.z, src.max.z);
}

} // namespace

ThumbnailRenderer::~ThumbnailRenderer() {
    clearCache();
    if (depthRbo_) { glDeleteRenderbuffers(1, &depthRbo_); depthRbo_ = 0; }
    if (fbo_) { glDeleteFramebuffers(1, &fbo_); fbo_ = 0; }
}

void ThumbnailRenderer::clearCache() {
    for (auto& [k, tex] : cache_) {
        if (tex) glDeleteTextures(1, &tex);
    }
    cache_.clear();
}

bool ThumbnailRenderer::init() {
    if (initialized_) return true;
    if (!atlas_.init()) return false;
    if (!meshShader_.compile(kThumbMeshVert, kThumbMeshFrag)) return false;
    if (!objShader_.compile(kThumbObjVert, kThumbObjFrag)) return false;

    glGenFramebuffers(1, &fbo_);
    glGenRenderbuffers(1, &depthRbo_);
    glBindRenderbuffer(GL_RENDERBUFFER, depthRbo_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, THUMB_SIZE, THUMB_SIZE);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);

    initialized_ = true;
    return true;
}

GLuint ThumbnailRenderer::getOrRenderThumbnail(const PlaceCatalogItem& item) {
    if (!initialized_) return 0;
    auto it = cache_.find(item.id);
    if (it != cache_.end()) return it->second;
    if (renderedThisFrame_ >= MAX_PER_FRAME) return 0;
    renderedThisFrame_++;
    GLuint tex = renderItemToTexture(item);
    cache_[item.id] = tex;
    return tex;
}

GLuint ThumbnailRenderer::renderItemToTexture(const PlaceCatalogItem& item) {
    GLint prevFbo = 0;
    GLint prevViewport[4] = {0, 0, 0, 0};
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
    glGetIntegerv(GL_VIEWPORT, prevViewport);

    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, THUMB_SIZE, THUMB_SIZE, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depthRbo_);

    glViewport(0, 0, THUMB_SIZE, THUMB_SIZE);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glClearColor(0.09f, 0.11f, 0.14f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    if (item.kind == PlaceItemKind::ObjModel && !item.modelPath.empty()) {
        ObjModelData data;
        if (ObjLoader::loadFromFile(ObjLoader::resolveAssetPath(item.modelPath), data) && !data.empty()) {
            GLuint vao = 0, vbo = 0, ebo = 0;
            glGenVertexArrays(1, &vao);
            glGenBuffers(1, &vbo);
            glGenBuffers(1, &ebo);
            glBindVertexArray(vao);
            glBindBuffer(GL_ARRAY_BUFFER, vbo);
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(data.vertices.size() * sizeof(ObjVertex)), data.vertices.data(), GL_STATIC_DRAW);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(data.indices.size() * sizeof(uint32_t)), data.indices.data(), GL_STATIC_DRAW);
            glEnableVertexAttribArray(0);
            glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(ObjVertex), (void*)offsetof(ObjVertex, x));
            glEnableVertexAttribArray(1);
            glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(ObjVertex), (void*)offsetof(ObjVertex, nx));
            glEnableVertexAttribArray(2);
            glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(ObjVertex), (void*)offsetof(ObjVertex, r));

            Vec3 center = (data.bounds.min + data.bounds.max) * 0.5f;
            float radius = std::max(0.25f, length(data.bounds.max - data.bounds.min) * 0.55f);
            Vec3 eye = center + normalize(Vec3{1.15f, 0.85f, 1.25f}) * (radius * 2.75f);
            Mat4 vp = Mat4::perspective(0.75f, 1.0f, 0.05f, 100.0f) * Mat4::lookAt(eye, center, {0.0f, 1.0f, 0.0f});
            objShader_.use();
            objShader_.setMat4("uMVP", vp);
            glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(data.indices.size()), GL_UNSIGNED_INT, nullptr);
            glBindVertexArray(0);
            glDeleteBuffers(1, &ebo);
            glDeleteBuffers(1, &vbo);
            glDeleteVertexArrays(1, &vao);
        }
    } else {
        // Build real engine PropBoxes inside a mini WorldGrid and render with real TextureAtlas!
        WorldGrid w;
        AABB bb{{1e9f, 1e9f, 1e9f}, {-1e9f, -1e9f, -1e9f}};
        auto addB = [&](const AABB& b, BlockType mat, bool emissive = false) {
            w.addProp(b, mat, false, emissive, true, 0, 0);
            expandAABB(bb, b);
        };

        if (item.kind == PlaceItemKind::PrefabAssembly) {
            for (const auto& part : buildPrimitivePrefabBoxes(item.id, {0.0f, 0.0f, 0.0f}, "Thumb")) {
                addB({part.pos, part.pos + part.size}, part.block, part.emissive);
            }
        } else if (item.kind == PlaceItemKind::CarPrefab) {
            addB({{0.0f, 0.25f, 0.0f}, {3.8f, 0.90f, 1.75f}}, BlockType::RustPlate);
            addB({{0.8f, 0.90f, 0.10f}, {2.8f, 1.50f, 1.65f}}, BlockType::Glass);
            addB({{0.35f, 0.0f, -0.10f}, {0.90f, 0.55f, 0.15f}}, BlockType::DarkSteel);
            addB({{0.35f, 0.0f, 1.60f},  {0.90f, 0.55f, 1.85f}}, BlockType::DarkSteel);
            addB({{2.85f, 0.0f, -0.10f}, {3.40f, 0.55f, 0.15f}}, BlockType::DarkSteel);
            addB({{2.85f, 0.0f, 1.60f},  {3.40f, 0.55f, 1.85f}}, BlockType::DarkSteel);
        } else if (item.kind == PlaceItemKind::Box) {
            Vec3 s = item.boxSize;
            BlockType mat = (item.boxKind == TileBoxKind::Cutout) ? BlockType::HazardStripe : item.block;
            if (item.boxShape == TileBoxShape::Arch) {
                addB({{0.0f, 0.0f, 0.0f}, {s.x * 0.25f, s.y, s.z}}, mat);
                addB({{s.x * 0.75f, 0.0f, 0.0f}, {s.x, s.y, s.z}}, mat);
                addB({{0.0f, s.y * 0.72f, 0.0f}, {s.x, s.y, s.z}}, mat);
            } else {
                addB({{0.0f, 0.0f, 0.0f}, s}, mat);
            }
        } else if (item.kind == PlaceItemKind::Prop) {
            switch (item.propKind) {
                case TilePropKind::Crate:
                    addB({{0, 0, 0}, {0.85f, 0.85f, 0.85f}}, BlockType::WoodWarm);
                    addB({{0.05f, 0.78f, 0.05f}, {0.80f, 0.88f, 0.80f}}, BlockType::HazardStripe);
                    break;
                case TilePropKind::Cabinet:
                case TilePropKind::RareCabinet: {
                    BlockType cm = (item.propKind == TilePropKind::RareCabinet) ? BlockType::HazardStripe : BlockType::RustPlate;
                    addB({{0, 0, 0}, {1.15f, 1.96f, 0.56f}}, cm);
                    addB({{0.54f, 0.05f, 0.55f}, {0.61f, 1.91f, 0.60f}}, BlockType::DarkSteel);
                    break;
                }
                case TilePropKind::ShelvingRack:
                    addB({{0, 0, 0}, {0.08f, 1.85f, 0.56f}}, BlockType::DarkSteel);
                    addB({{1.22f, 0, 0}, {1.30f, 1.85f, 0.56f}}, BlockType::DarkSteel);
                    for (float sy : {0.15f, 0.72f, 1.28f, 1.80f})
                        addB({{0.04f, sy, 0.02f}, {1.26f, sy + 0.06f, 0.54f}}, BlockType::Grate);
                    break;
                case TilePropKind::Locker:
                    addB({{0, 0, 0}, {0.90f, 2.05f, 0.85f}}, BlockType::TechPanel);
                    addB({{0.72f, 0.90f, 0.84f}, {0.80f, 1.15f, 0.90f}}, BlockType::DarkSteel);
                    break;
                case TilePropKind::RoomDoor:
                    addB({{0, 0, 0}, {1.0f, 2.0f, 0.14f}}, BlockType::WoodWarm);
                    addB({{0.78f, 0.95f, 0.13f}, {0.88f, 1.05f, 0.22f}}, BlockType::HazardStripe);
                    break;
                case TilePropKind::Lamp:
                    addB({{0, 0, 0}, {0.7f, 0.18f, 0.35f}}, BlockType::ReactorGlow, true);
                    break;
                case TilePropKind::Ladder:
                    addB({{0, 0, 0}, {0.08f, 2.4f, 0.10f}}, BlockType::RustPlate);
                    addB({{0.62f, 0, 0}, {0.70f, 2.4f, 0.10f}}, BlockType::RustPlate);
                    for (int r = 0; r < 6; ++r)
                        addB({{0.08f, 0.25f + r * 0.38f, 0.02f}, {0.62f, 0.31f + r * 0.38f, 0.08f}}, BlockType::DarkSteel);
                    break;
                default:
                    addB({{0, 0, 0}, item.boxSize}, item.block);
                    break;
            }
        }

        if (bb.min.x < bb.max.x) {
            WorldMesher mesher;
            mesher.syncWorld(w);

            Vec3 center = (bb.min + bb.max) * 0.5f;
            float radius = std::max(0.25f, length(bb.max - bb.min) * 0.55f);
            Vec3 eye = center + normalize(Vec3{1.15f, 0.85f, 1.25f}) * (radius * 2.65f);
            Mat4 vp = Mat4::perspective(0.75f, 1.0f, 0.05f, 100.0f) * Mat4::lookAt(eye, center, {0.0f, 1.0f, 0.0f});

            meshShader_.use();
            meshShader_.setMat4("uViewProj", vp);
            meshShader_.setInt("uAtlas", 0);
            meshShader_.setFloat("uAlpha", 1.0f);
            atlas_.bind(0);
            mesher.render();

            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            meshShader_.setFloat("uAlpha", 0.45f);
            mesher.renderTranslucent();
            glDisable(GL_BLEND);
        }
    }

    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prevFbo));
    glViewport(prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3]);
    return tex;
}

} // namespace mega::editor
