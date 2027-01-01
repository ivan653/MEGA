#include "render/ModelRenderer.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <png.h>
#include <queue>
#include <unordered_map>

namespace mega {

namespace {

GLuint loadPngTexture2D(const std::string& path) {
    if (path.empty()) return 0;
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) return 0;

    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    if (!png) { std::fclose(fp); return 0; }
    png_infop info = png_create_info_struct(png);
    if (!info) { png_destroy_read_struct(&png, nullptr, nullptr); std::fclose(fp); return 0; }
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_read_struct(&png, &info, nullptr);
        std::fclose(fp);
        return 0;
    }

    png_init_io(png, fp);
    png_read_info(png, info);

    png_uint_32 w = png_get_image_width(png, info);
    png_uint_32 h = png_get_image_height(png, info);
    int colorType = png_get_color_type(png, info);
    int bitDepth = png_get_bit_depth(png, info);

    if (bitDepth == 16) png_set_strip_16(png);
    if (colorType == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png);
    if (colorType == PNG_COLOR_TYPE_GRAY && bitDepth < 8) png_set_expand_gray_1_2_4_to_8(png);
    if (png_get_valid(png, info, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(png);
    if (colorType == PNG_COLOR_TYPE_RGB || colorType == PNG_COLOR_TYPE_GRAY || colorType == PNG_COLOR_TYPE_PALETTE) {
        png_set_filler(png, 0xFF, PNG_FILLER_AFTER);
    }
    if (colorType == PNG_COLOR_TYPE_GRAY || colorType == PNG_COLOR_TYPE_GRAY_ALPHA) {
        png_set_gray_to_rgb(png);
    }
    png_read_update_info(png, info);

    std::vector<uint8_t> pixels(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
    std::vector<png_bytep> rowPtrs(h);
    // Flip vertically so OBJ UV (v=0 bottom) matches OpenGL texture coordinates
    for (png_uint_32 y = 0; y < h; ++y) {
        rowPtrs[y] = pixels.data() + static_cast<size_t>(h - 1 - y) * static_cast<size_t>(w) * 4;
    }
    png_read_image(png, rowPtrs.data());
    png_destroy_read_struct(&png, &info, nullptr);
    std::fclose(fp);

    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(w), static_cast<GLsizei>(h),
                 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    glBindTexture(GL_TEXTURE_2D, 0);
    return tex;
}

static const char* MODEL_VS = R"(#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;
layout (location = 2) in vec2 aUV;
layout (location = 3) in vec3 aColor;
layout (location = 4) in float aSpec;
layout (location = 5) in float aEmissive;
layout (location = 6) in vec4 aInstCol0;
layout (location = 7) in vec4 aInstCol1;
layout (location = 8) in vec4 aInstCol2;
layout (location = 9) in vec4 aInstCol3;
layout (location = 10) in vec3 aInstTint;
layout (location = 11) in vec2 aBoneIdx;
layout (location = 12) in vec2 aBoneWeight;

out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vUV;
out vec3 vColor;
out vec3 vTint;
out float vSpec;
out float vEmissive;
out float vViewDist;

uniform mat4 uView;
uniform mat4 uProj;
uniform int uSkinned;

const int MAX_SKIN_BATCH = 12;
layout (std140) uniform BoneBlock {
    mat4 uBones[MAX_SKIN_BATCH * 16];
    vec4 uSkinTints[MAX_SKIN_BATCH];
};

void main() {
    mat4 modelMat;
    vec3 tintCol;
    if (uSkinned != 0) {
        int base = gl_InstanceID * 16;
        int b0 = int(aBoneIdx.x + 0.5);
        int b1 = int(aBoneIdx.y + 0.5);
        modelMat = uBones[base + b0] * aBoneWeight.x + uBones[base + b1] * aBoneWeight.y;
        tintCol = uSkinTints[gl_InstanceID].rgb;
    } else {
        modelMat = mat4(aInstCol0, aInstCol1, aInstCol2, aInstCol3);
        tintCol = aInstTint;
    }

    vec4 worldPos = modelMat * vec4(aPos, 1.0);
    vWorldPos = worldPos.xyz;
    vNormal = normalize(mat3(modelMat) * aNormal);
    vUV = aUV;
    vColor = aColor;
    vTint = tintCol;
    vSpec = aSpec;
    vEmissive = aEmissive;

    vec4 viewPos = uView * worldPos;
    vViewDist = length(viewPos.xyz);
    gl_Position = uProj * viewPos;
}
)";

static const char* MODEL_FS = R"(#version 330 core
in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vUV;
in vec3 vColor;
in vec3 vTint;
in float vSpec;
in float vEmissive;
in float vViewDist;

out vec4 FragColor;

uniform vec3 uCamPos;
uniform vec3 uFlashlightPos;
uniform vec3 uCamDir;
uniform float uFlashlight;

uniform float uAmbientBrightness;
uniform float uFlashlightIntensity;
uniform float uFlashlightRadius;
uniform vec3 uFlashlightColor;
uniform float uObjectEmissiveScale;
uniform float uFogDensity;
uniform float uFogStart;
uniform float uFogEnd;
uniform float uLightSteps;
uniform float uLightDitherStrength;
uniform sampler2D uDiffuseTex;
uniform int uHasTex;
uniform float uAlphaCutoff;

const int MAX_LIGHTS = 48;
uniform int uLightCount;
uniform vec4 uLightPosRadius[MAX_LIGHTS];
uniform vec4 uLightColorIntensity[MAX_LIGHTS];
uniform float uLightDownSpot[MAX_LIGHTS];

float bayer2x2(vec2 p) {
    int x = int(mod(p.x, 2.0));
    int y = int(mod(p.y, 2.0));
    int idx = y * 2 + x;
    float m[4] = float[4](-0.375, 0.125, 0.375, -0.125);
    return m[idx];
}

float computeFog(float dist) {
    if (dist <= uFogStart) return 0.0;
    float range = max(1.0, uFogEnd - uFogStart);
    return clamp((dist - uFogStart) / range, 0.0, 1.0);
}

void main() {
    vec4 texSample = (uHasTex != 0) ? texture(uDiffuseTex, vUV) : vec4(1.0);
    if (uAlphaCutoff > 0.0 && texSample.a < uAlphaCutoff) {
        discard;
    }

    if (vEmissive > 0.5) {
        vec3 emCol = vColor * texSample.rgb * vTint * 1.35 * uObjectEmissiveScale;
        float fog = computeFog(vViewDist);
        FragColor = vec4(mix(emCol, vec3(0.014, 0.018, 0.024), clamp(fog, 0.0, 1.0)), 1.0);
        return;
    }

    vec3 N = normalize(vNormal);
    if (!gl_FrontFacing) N = -N;
    vec3 V = normalize(uCamPos - vWorldPos);

    vec3 baseAlbedo;
    if (uHasTex != 0) {
        baseAlbedo = texSample.rgb * vColor * vTint;
    } else {
        // Subtle procedural micro-fur grain at 64px/m so untextured organic surfaces match MEGA's crisp pixel aesthetic
        vec3 gridCell = floor(vWorldPos * 128.0);
        float grain = fract(sin(dot(gridCell, vec3(12.9898, 78.233, 37.719))) * 43758.5453);
        baseAlbedo = vColor * vTint * (0.94 + 0.12 * grain);
    }

    vec3 totalDiffuse = vec3(0.85, 0.92, 1.0) * max(uAmbientBrightness * 1.45, 0.045);
    vec3 totalSpec = vec3(0.0);

    bool fragUpper = (vWorldPos.y > 0.25);
    for (int i = 0; i < uLightCount; ++i) {
        vec3 lPos = uLightPosRadius[i].xyz;
        bool lightUpper = (lPos.y > 0.25);
        if (fragUpper != lightUpper) continue;

        float radius = uLightPosRadius[i].w;
        vec3 toLight = lPos - vWorldPos;
        float distSq = dot(toLight, toLight);
        if (distSq > radius * radius) continue;

        float dist = sqrt(distSq);
        vec3 L = toLight / max(dist, 0.001);
        float normDist = dist / radius;
        float window = clamp(1.0 - normDist * normDist, 0.0, 1.0);
        float atten = (window * window) / (1.0 + 0.20 * dist + 0.08 * distSq);
        if (uLightDownSpot[i] > 0.5) {
            atten *= smoothstep(0.35, 0.78, L.y);
        }

        vec3 lCol = uLightColorIntensity[i].rgb * uLightColorIntensity[i].w;
        float ndotl = max(dot(N, L), 0.0);
        float wrapDiff = max(dot(N, L) * 0.65 + 0.35, 0.0) * 0.45 + ndotl * 0.65;
        totalDiffuse += lCol * wrapDiff * atten;

        if (ndotl > 0.0) {
            vec3 H = normalize(L + V);
            float spec = pow(max(dot(N, H), 0.0), 28.0) * vSpec;
            totalSpec += lCol * spec * atten;
        }
    }

    if (uFlashlight > 0.5) {
        vec3 toCam = uFlashlightPos - vWorldPos;
        float fDist = length(toCam);
        if (fDist < uFlashlightRadius) {
            vec3 L = toCam / max(fDist, 0.001);
            float spotCos = dot(-L, normalize(uCamDir));
            float cone = smoothstep(0.84, 0.955, spotCos);
            if (cone > 0.0) {
                float fAtten = cone * clamp(1.0 - fDist / uFlashlightRadius, 0.0, 1.0)
                               / (1.0 + 0.08 * fDist + 0.015 * fDist * fDist);
                vec3 fCol = uFlashlightColor * uFlashlightIntensity;
                float ndotl = max(dot(N, L), 0.0);
                float wrapF = max(dot(N, L) * 0.55 + 0.45, 0.0) * 0.30 + ndotl * 0.75;
                totalDiffuse += fCol * wrapF * fAtten;

                vec3 H = normalize(L + V);
                float spec = pow(max(dot(N, H), 0.0), 32.0) * vSpec;
                totalSpec += fCol * spec * fAtten;
            }
        }
    }

    if (uLightSteps > 1.0) {
        float dither = bayer2x2(floor(gl_FragCoord.xy * 0.5)) * uLightDitherStrength;
        float diffLum = max(max(totalDiffuse.r, totalDiffuse.g), totalDiffuse.b);
        if (diffLum > 0.0001) {
            float qLum = max(0.0, floor(diffLum * uLightSteps + dither + 0.5) / uLightSteps);
            totalDiffuse *= (qLum / diffLum);
        }
    }

    vec3 litColor = baseAlbedo * totalDiffuse + totalSpec;
    float fogFactor = computeFog(vViewDist);
    vec3 finalCol = mix(litColor, vec3(0.014, 0.018, 0.024), clamp(fogFactor, 0.0, 1.0));
    FragColor = vec4(finalCol, 1.0);
}
)";

} // namespace

ModelRenderer::~ModelRenderer() {
    destroyGpuMesh();
}

void ModelRenderer::destroyGpuMesh() {
    for (auto& kv : textureCache_) {
        if (kv.second) glDeleteTextures(1, &kv.second);
    }
    textureCache_.clear();
    gpuSubmeshes_.clear();
    if (vao_) { glDeleteVertexArrays(1, &vao_); vao_ = 0; }
    if (vbo_) { glDeleteBuffers(1, &vbo_); vbo_ = 0; }
    if (skinVbo_) { glDeleteBuffers(1, &skinVbo_); skinVbo_ = 0; }
    if (ebo_) { glDeleteBuffers(1, &ebo_); ebo_ = 0; }
    if (instanceVbo_) { glDeleteBuffers(1, &instanceVbo_); instanceVbo_ = 0; }
    if (boneUbo_) { glDeleteBuffers(1, &boneUbo_); boneUbo_ = 0; }
    instanceCapacity_ = 0;
    indexCount_ = 0;
}

bool ModelRenderer::init() {
    if (!shader_.compile(MODEL_VS, MODEL_FS)) return false;
    GLuint blkIdx = glGetUniformBlockIndex(shader_.id(), "BoneBlock");
    if (blkIdx != GL_INVALID_INDEX) {
        glUniformBlockBinding(shader_.id(), blkIdx, 0);
    }
    return true;
}

bool ModelRenderer::loadModel(const std::string& objPath, ModelSkinProfile profile) {
    if (!ObjLoader::loadFromFile(objPath, cpuData_)) {
        return false;
    }

    if (vao_ == 0) {
        glGenVertexArrays(1, &vao_);
        glGenBuffers(1, &vbo_);
        glGenBuffers(1, &skinVbo_);
        glGenBuffers(1, &ebo_);
        glGenBuffers(1, &instanceVbo_);
        glGenBuffers(1, &boneUbo_);
    }

    // Compute connected islands & exact vertex bone weights via shared CPU MeshValidator
    std::vector<SkinVertexWeight> skinData;
    MeshValidator::computeSkinWeights(cpuData_, profile, skinData);

    indexCount_ = static_cast<GLsizei>(cpuData_.indices.size());
    glBindVertexArray(vao_);

    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(cpuData_.vertices.size() * sizeof(ObjVertex)),
                 cpuData_.vertices.data(), GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo_);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(cpuData_.indices.size() * sizeof(uint32_t)),
                 cpuData_.indices.data(), GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(ObjVertex), (void*)offsetof(ObjVertex, x));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(ObjVertex), (void*)offsetof(ObjVertex, nx));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(ObjVertex), (void*)offsetof(ObjVertex, u));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, sizeof(ObjVertex), (void*)offsetof(ObjVertex, r));
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, sizeof(ObjVertex), (void*)offsetof(ObjVertex, spec));
    glEnableVertexAttribArray(5);
    glVertexAttribPointer(5, 1, GL_FLOAT, GL_FALSE, sizeof(ObjVertex), (void*)offsetof(ObjVertex, emissive));

    // Hardware instanced attributes (locations 6..9 = mat4 columns, location 10 = vec3 tint)
    glBindBuffer(GL_ARRAY_BUFFER, instanceVbo_);
    instanceCapacity_ = 16;
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(instanceCapacity_ * sizeof(ModelRenderInstance)),
                 nullptr, GL_DYNAMIC_DRAW);
    constexpr GLsizei instStride = static_cast<GLsizei>(sizeof(ModelRenderInstance));
    for (int col = 0; col < 4; ++col) {
        GLuint loc = static_cast<GLuint>(6 + col);
        glEnableVertexAttribArray(loc);
        glVertexAttribPointer(loc, 4, GL_FLOAT, GL_FALSE, instStride,
                              reinterpret_cast<const void*>(offsetof(ModelRenderInstance, modelMatrix) + col * 4 * sizeof(float)));
        glVertexAttribDivisor(loc, 1);
    }
    glEnableVertexAttribArray(10);
    glVertexAttribPointer(10, 3, GL_FLOAT, GL_FALSE, instStride,
                          reinterpret_cast<const void*>(offsetof(ModelRenderInstance, tint)));
    glVertexAttribDivisor(10, 1);

    glBindBuffer(GL_ARRAY_BUFFER, skinVbo_);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(skinData.size() * sizeof(SkinVertexWeight)),
                 skinData.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(11);
    glVertexAttribPointer(11, 2, GL_FLOAT, GL_FALSE, sizeof(SkinVertexWeight), (void*)0);
    glEnableVertexAttribArray(12);
    glVertexAttribPointer(12, 2, GL_FLOAT, GL_FALSE, sizeof(SkinVertexWeight), (void*)(2 * sizeof(float)));

    glBindBuffer(GL_UNIFORM_BUFFER, boneUbo_);
    glBufferData(GL_UNIFORM_BUFFER,
                 static_cast<GLsizeiptr>(12 * (MODEL_SKIN_BONES * sizeof(Mat4) + sizeof(float) * 4)),
                 nullptr, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);

    glBindVertexArray(0);

    // Build GPU submesh table & load any referenced PNG diffuse/alpha textures
    for (auto& kv : textureCache_) {
        if (kv.second) glDeleteTextures(1, &kv.second);
    }
    textureCache_.clear();
    gpuSubmeshes_.clear();

    for (const auto& sm : cpuData_.submeshes) {
        GpuSubmesh gs;
        gs.indexOffset = static_cast<GLsizei>(sm.indexOffset);
        gs.indexCount = static_cast<GLsizei>(sm.indexCount);
        gs.alphaCutout = sm.alphaCutout;
        gs.doubleSided = sm.doubleSided;
        if (!sm.diffuseTexPath.empty()) {
            auto it = textureCache_.find(sm.diffuseTexPath);
            if (it != textureCache_.end()) {
                gs.textureId = it->second;
            } else {
                GLuint tid = loadPngTexture2D(sm.diffuseTexPath);
                textureCache_[sm.diffuseTexPath] = tid;
                gs.textureId = tid;
            }
        }
        gpuSubmeshes_.push_back(gs);
    }
    return true;
}

void ModelRenderer::drawSubmeshesInstanced(GLsizei instCount) const {
    if (gpuSubmeshes_.empty()) {
        shader_.setInt("uHasTex", 0);
        shader_.setFloat("uAlphaCutoff", 0.0f);
        glDrawElementsInstanced(GL_TRIANGLES, indexCount_, GL_UNSIGNED_INT, nullptr, instCount);
        return;
    }

    glActiveTexture(GL_TEXTURE0);
    shader_.setInt("uDiffuseTex", 0);

    // Pass 1: Opaque submeshes (standard back-face culling)
    shader_.setFloat("uAlphaCutoff", 0.0f);
    for (const auto& sm : gpuSubmeshes_) {
        if (sm.alphaCutout) continue;
        if (sm.textureId != 0) {
            glBindTexture(GL_TEXTURE_2D, sm.textureId);
            shader_.setInt("uHasTex", 1);
        } else {
            shader_.setInt("uHasTex", 0);
        }
        const void* offsetPtr = reinterpret_cast<const void*>(static_cast<uintptr_t>(sm.indexOffset) * sizeof(uint32_t));
        glDrawElementsInstanced(GL_TRIANGLES, sm.indexCount, GL_UNSIGNED_INT, offsetPtr, instCount);
    }

    // Pass 2: Alpha-cutout / double-sided fur shells & fur cards
    bool disabledCull = false;
    for (const auto& sm : gpuSubmeshes_) {
        if (!sm.alphaCutout) continue;
        if (sm.doubleSided && !disabledCull) {
            glDisable(GL_CULL_FACE);
            disabledCull = true;
        }
        if (sm.textureId != 0) {
            glBindTexture(GL_TEXTURE_2D, sm.textureId);
            shader_.setInt("uHasTex", 1);
            shader_.setFloat("uAlphaCutoff", 0.45f);
        } else {
            shader_.setInt("uHasTex", 0);
            shader_.setFloat("uAlphaCutoff", 0.0f);
        }
        const void* offsetPtr = reinterpret_cast<const void*>(static_cast<uintptr_t>(sm.indexOffset) * sizeof(uint32_t));
        glDrawElementsInstanced(GL_TRIANGLES, sm.indexCount, GL_UNSIGNED_INT, offsetPtr, instCount);
    }
    if (disabledCull) {
        glEnable(GL_CULL_FACE);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
}

void ModelRenderer::bindCommonUniforms(const Mat4& view, const Mat4& proj,
                                       const Vec3& camPos, const Vec3& camDir,
                                       bool flashlightOn,
                                       const GameSettings& settings,
                                       const std::vector<PointLight3D>& sortedLights,
                                       const Vec3* flashlightOrigin,
                                       const BiomeFogConfig* fogOverride) const {
    const float fogStart = fogOverride ? fogOverride->start : settings.fogStart;
    const float fogEnd = fogOverride ? fogOverride->end : settings.fogEnd;
    const float fogDensity = fogOverride ? fogOverride->density : settings.fogDensity;

    shader_.use();
    shader_.setMat4("uView", view);
    shader_.setMat4("uProj", proj);
    shader_.setVec3("uCamPos", camPos);
    shader_.setVec3("uFlashlightPos", flashlightOrigin ? *flashlightOrigin : camPos);
    shader_.setVec3("uCamDir", camDir);
    shader_.setFloat("uFlashlight", flashlightOn ? 1.0f : 0.0f);
    shader_.setFloat("uAmbientBrightness", settings.ambientBrightness);
    shader_.setFloat("uFlashlightIntensity", settings.flashlightIntensity);
    shader_.setFloat("uFlashlightRadius", settings.flashlightRadius);
    shader_.setVec3("uFlashlightColor", {settings.flashlightColorR, settings.flashlightColorG, settings.flashlightColorB});
    shader_.setFloat("uObjectEmissiveScale", settings.objectEmissiveScale);
    shader_.setFloat("uFogDensity", fogDensity);
    shader_.setFloat("uFogStart", fogStart);
    shader_.setFloat("uFogEnd", fogEnd);
    shader_.setFloat("uLightSteps", settings.lightSteps);
    shader_.setFloat("uLightDitherStrength", settings.lightDitherStrength);

    int count = std::min(24, static_cast<int>(sortedLights.size()));
    shader_.setInt("uLightCount", count);
    if (count > 0) {
        float posRad[24 * 4];
        float colInt[24 * 4];
        float downSpot[24];
        for (int i = 0; i < count; ++i) {
            posRad[i * 4 + 0] = sortedLights[i].pos.x;
            posRad[i * 4 + 1] = sortedLights[i].pos.y;
            posRad[i * 4 + 2] = sortedLights[i].pos.z;
            posRad[i * 4 + 3] = sortedLights[i].radius;

            colInt[i * 4 + 0] = sortedLights[i].color.x;
            colInt[i * 4 + 1] = sortedLights[i].color.y;
            colInt[i * 4 + 2] = sortedLights[i].color.z;
            colInt[i * 4 + 3] = sortedLights[i].intensity;

            downSpot[i] = sortedLights[i].downSpot ? 1.0f : 0.0f;
        }
        glUniform4fv(shader_.loc("uLightPosRadius"), count, posRad);
        glUniform4fv(shader_.loc("uLightColorIntensity"), count, colInt);
        glUniform1fv(shader_.loc("uLightDownSpot"), count, downSpot);
    }
}

void ModelRenderer::renderInstances(const Mat4& view, const Mat4& proj,
                                    const Vec3& camPos, const Vec3& camDir,
                                    bool flashlightOn,
                                    const GameSettings& settings,
                                    const std::vector<PointLight3D>& sortedLights,
                                    const std::vector<ModelRenderInstance>& instances,
                                    const Vec3* flashlightOrigin,
                                    const BiomeFogConfig* fogOverride) const {
    if (vao_ == 0 || instanceVbo_ == 0 || indexCount_ <= 0 || instances.empty()) return;

    bindCommonUniforms(view, proj, camPos, camDir, flashlightOn, settings, sortedLights, flashlightOrigin, fogOverride);
    shader_.setInt("uSkinned", 0);

    glBindBuffer(GL_ARRAY_BUFFER, instanceVbo_);
    const size_t instCount = instances.size();
    const GLsizeiptr byteSize = static_cast<GLsizeiptr>(instCount * sizeof(ModelRenderInstance));
    if (instCount > instanceCapacity_) {
        instanceCapacity_ = std::max(instCount, instanceCapacity_ * 2 + 16);
        glBufferData(GL_ARRAY_BUFFER,
                     static_cast<GLsizeiptr>(instanceCapacity_ * sizeof(ModelRenderInstance)),
                     nullptr, GL_DYNAMIC_DRAW);
    }
    glBufferSubData(GL_ARRAY_BUFFER, 0, byteSize, instances.data());

    glBindVertexArray(vao_);
    drawSubmeshesInstanced(static_cast<GLsizei>(instCount));
    glBindVertexArray(0);
}

void ModelRenderer::renderSkinnedInstances(const Mat4& view, const Mat4& proj,
                                           const Vec3& camPos, const Vec3& camDir,
                                           bool flashlightOn,
                                           const GameSettings& settings,
                                           const std::vector<PointLight3D>& sortedLights,
                                           const std::vector<ModelSkinnedInstance>& instances,
                                           const Vec3* flashlightOrigin,
                                           const BiomeFogConfig* fogOverride) const {
    if (vao_ == 0 || boneUbo_ == 0 || indexCount_ <= 0 || instances.empty()) return;

    bindCommonUniforms(view, proj, camPos, camDir, flashlightOn, settings, sortedLights, flashlightOrigin, fogOverride);
    shader_.setInt("uSkinned", 1);

    struct SkinUboData {
        Mat4 bones[12 * MODEL_SKIN_BONES];
        float tints[12 * 4];
    };
    SkinUboData uboData{};

    glBindVertexArray(vao_);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, boneUbo_);

    for (size_t offset = 0; offset < instances.size(); offset += 12) {
        size_t batchCount = std::min<size_t>(12, instances.size() - offset);
        for (size_t i = 0; i < batchCount; ++i) {
            const auto& inst = instances[offset + i];
            for (int b = 0; b < MODEL_SKIN_BONES; ++b) {
                uboData.bones[i * MODEL_SKIN_BONES + b] = inst.bones[b];
            }
            uboData.tints[i * 4 + 0] = inst.tint.x;
            uboData.tints[i * 4 + 1] = inst.tint.y;
            uboData.tints[i * 4 + 2] = inst.tint.z;
            uboData.tints[i * 4 + 3] = 1.0f;
        }
        glBindBuffer(GL_UNIFORM_BUFFER, boneUbo_);
        glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(SkinUboData), &uboData);
        drawSubmeshesInstanced(static_cast<GLsizei>(batchCount));
    }

    glBindVertexArray(0);
}

} // namespace mega
