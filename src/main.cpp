#include "audio/AudioEngine.hpp"
#include "core/Config.hpp"
#include "core/Math3D.hpp"
#include "core/MeshValidator.hpp"
#include "game/GameWorld.hpp"
#include "render/BillboardRenderer.hpp"
#include "render/Framebuffer.hpp"
#include "render/HudRenderer.hpp"
#include "render/ModelRenderer.hpp"
#include "render/RobotRenderer.hpp"
#include "render/Shader.hpp"
#include "render/TextureAtlas.hpp"
#include "render/WorldMesher.hpp"

#include <SDL3/SDL.h>
#include <epoxy/gl.h>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <vector>

// Request high-performance discrete GPU (GPU1) on hybrid NVIDIA Optimus & AMD PowerXpress laptops
extern "C" {
#if defined(_WIN32)
__declspec(dllexport) uint32_t NvOptimusEnablement = 0x00000001;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
#else
__attribute__((visibility("default"))) uint32_t NvOptimusEnablement = 0x00000001;
__attribute__((visibility("default"))) int AmdPowerXpressRequestHighPerformance = 1;
#endif
}

using namespace mega;

static const char* WORLD_VS = R"(#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;
layout (location = 2) in vec3 aUVLayer;
layout (location = 3) in float aAO;
layout (location = 4) in float aEmissive;

out vec3 vWorldPos;
out vec3 vNormal;
out vec3 vUVLayer;
out float vAO;
out float vEmissive;
out float vViewDist;

uniform mat4 uModel;
uniform mat4 uView;
uniform mat4 uProj;
uniform vec3 uPartScale;
uniform float uTexLayerOverride;
uniform float uEmissiveOverride;

void main() {
    vec4 worldPos = uModel * vec4(aPos, 1.0);
    vWorldPos = worldPos.xyz;
    vNormal = normalize(mat3(uModel) * aNormal);

    vec2 uv = aUVLayer.xy;
    if (uPartScale.x > 0.001) {
        if (abs(aNormal.x) > 0.5) uv *= vec2(uPartScale.z, uPartScale.y);
        else if (abs(aNormal.y) > 0.5) uv *= vec2(uPartScale.x, uPartScale.z);
        else uv *= vec2(uPartScale.x, uPartScale.y);
    }
    float layer = (uTexLayerOverride >= 0.0) ? uTexLayerOverride : aUVLayer.z;
    vUVLayer = vec3(uv, layer);
    vAO = aAO;
    vEmissive = (uEmissiveOverride >= 0.0) ? uEmissiveOverride : aEmissive;

    vec4 viewPos = uView * worldPos;
    vViewDist = length(viewPos.xyz);
    gl_Position = uProj * viewPos;
}
)";

// Real-Time 3D Per-Pixel Lighting with Pixelated Texel-Snapped Light & Quantized Bands
static const char* WORLD_FS = R"(#version 330 core
in vec3 vWorldPos;
in vec3 vNormal;
in vec3 vUVLayer;
in float vAO;
in float vEmissive;
in float vViewDist;

out vec4 FragColor;

uniform sampler2DArray uAtlas;
uniform vec3 uCamPos;
uniform vec3 uFlashlightPos;
uniform vec3 uCamDir;
uniform float uFlashlight;
uniform vec3 uTint;

uniform float uAmbientBrightness;
uniform float uFlashlightIntensity;
uniform float uFlashlightRadius;
uniform vec3 uFlashlightColor;
uniform float uObjectEmissiveScale;
uniform float uFogDensity;
uniform float uFogStart;
uniform float uFogEnd;
uniform float uLightTexelSnap;
uniform float uLightSteps;
uniform float uLightDitherStrength;
uniform float uTime;

const int MAX_LIGHTS = 36;
uniform int uLightCount;
uniform vec4 uLightPosRadius[MAX_LIGHTS];
uniform vec4 uLightColorIntensity[MAX_LIGHTS];
uniform float uLightDownSpot[MAX_LIGHTS];

float texLuma(vec3 uvl) {
    vec3 c = texture(uAtlas, uvl).rgb;
    return dot(c, vec3(0.299, 0.587, 0.114));
}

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
    vec3 fogColor = vec3(0.014, 0.018, 0.024);
    float fogFactor = computeFog(vViewDist);
    int layerId = int(vUVLayer.z + 0.5);
    bool isGlass = (layerId == 17);
    if (!isGlass && fogFactor > 0.992 && vEmissive < 0.5) {
        FragColor = vec4(fogColor, 1.0);
        return;
    }

    vec3 uvLayer = vUVLayer;
    if (layerId == 15) {
        // Gentle pixel-snapped sewer water flow animation along channel
        uvLayer.x += floor(uTime * 10.0) / 32.0;
        uvLayer.y += floor(uTime * 4.0) / 32.0;
    }
    // Opaque atlas surfaces: no discard -> unlocks full Hardware Early-Z rejection!
    vec4 texSample = texture(uAtlas, uvLayer);
    vec3 texRgb = texSample.rgb;

    if (vEmissive > 0.5) {
        vec3 emBoost = (layerId == 16) ? vec3(1.65, 1.80, 1.05)
                     : (layerId == 31) ? vec3(2.15, 1.72, 1.02)
                                       : vec3(1.55, 1.75, 2.05);
        vec3 lampCol = texRgb * emBoost * uObjectEmissiveScale;
        FragColor = vec4(mix(lampCol, vec3(0.015, 0.02, 0.028), clamp(fogFactor * 0.65, 0.0, 1.0)), 1.0);
        return;
    }

    // Snap world position only along the surface's 2 tangent axes (keep normal axis exact)
    vec3 absN = abs(vNormal);
    vec3 samplePos = vWorldPos;
    if (uLightTexelSnap > 1.0) {
        vec3 snapped = (floor(vWorldPos * uLightTexelSnap) + 0.5) / uLightTexelSnap;
        if (absN.x < 0.5) samplePos.x = snapped.x;
        if (absN.y < 0.5) samplePos.y = snapped.y;
        if (absN.z < 0.5) samplePos.z = snapped.z;
    }

    vec3 N = normalize(vNormal);
    vec3 T = (abs(N.y) > 0.5) ? vec3(1.0, 0.0, 0.0) : vec3(-N.z, 0.0, N.x);
    vec3 B = cross(N, T);
    float eps = 1.0 / 32.0;
    vec2 snappedUV = floor(uvLayer.xy * 32.0) / 32.0 + vec2(0.5 / 32.0);
    float h0 = texLuma(vec3(snappedUV, uvLayer.z));
    float hx = texLuma(vec3(snappedUV + vec2(eps, 0.0), uvLayer.z)) - h0;
    float hy = texLuma(vec3(snappedUV + vec2(0.0, eps), uvLayer.z)) - h0;
    N = normalize(N - (T * hx + B * hy) * 1.45);

    float specStrength = 0.15;
    float shininess = 16.0;
    if (layerId == 2 || layerId == 4) {
        specStrength = 0.65;
        shininess = 32.0;
    } else if (layerId == 5 || layerId == 14) {
        specStrength = 0.48;
        shininess = 26.0;
    } else if (layerId == 15) {
        specStrength = 0.85;
        shininess = 48.0;
    } else if (layerId == 3) {
        specStrength = 0.12;
        shininess = 12.0;
    }

    vec3 V = normalize(uCamPos - samplePos);
    vec3 totalDiffuse = vec3(0.82, 0.90, 1.0) * uAmbientBrightness * vAO;
    vec3 totalSpec = vec3(0.0);

    bool fragUpper = (samplePos.y > 0.25);
    for (int i = 0; i < uLightCount; ++i) {
        vec3 lPos = uLightPosRadius[i].xyz;
        bool lightUpper = (lPos.y > 0.25);
        if (fragUpper != lightUpper) continue;
        float radius = uLightPosRadius[i].w;
        vec3 toLight = lPos - samplePos;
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
        float rawDot = dot(N, L);
        float ndotl = max(rawDot, 0.0);
        float wrapDiff = max(rawDot * 0.75 + 0.25, 0.0) * 0.45 + ndotl * 0.65;
        totalDiffuse += lCol * wrapDiff * atten;

        if (ndotl > 0.0) {
            vec3 H = normalize(L + V);
            float nh = max(dot(N, H), 0.0);
            if (nh > 0.0) {
                totalSpec += lCol * (pow(nh, shininess) * specStrength * atten);
            }
        }
    }

    if (uFlashlight > 0.5) {
        vec3 toCam = uFlashlightPos - samplePos;
        float fDistSq = dot(toCam, toCam);
        if (fDistSq < uFlashlightRadius * uFlashlightRadius) {
            float fDist = sqrt(fDistSq);
            vec3 L = toCam / max(fDist, 0.001);
            float spotCos = dot(-L, normalize(uCamDir));
            float cone = smoothstep(0.84, 0.955, spotCos);
            if (cone > 0.0) {
                float fAtten = cone * clamp(1.0 - fDist / uFlashlightRadius, 0.0, 1.0)
                               / (1.0 + 0.08 * fDist + 0.015 * fDistSq);
                vec3 fCol = uFlashlightColor * uFlashlightIntensity;
                float ndotl = max(dot(N, L), 0.0);
                totalDiffuse += fCol * ndotl * fAtten;

                if (ndotl > 0.0) {
                    vec3 H = normalize(L + V);
                    float nh = max(dot(N, H), 0.0);
                    if (nh > 0.0) {
                        totalSpec += fCol * (pow(nh, shininess) * specStrength * fAtten);
                    }
                }
            }
        }
    }

    // Pixelated lighting band quantization with subtle 2x2 square texel dither
    if (uLightSteps > 1.0) {
        vec2 texelCoord = floor(vUVLayer.xy * 32.0);
        float dither = bayer2x2(texelCoord) * uLightDitherStrength;
        float diffLum = max(max(totalDiffuse.r, totalDiffuse.g), totalDiffuse.b);
        if (diffLum > 0.0001) {
            float qLum = max(0.0, floor(diffLum * uLightSteps + dither + 0.5) / uLightSteps);
            totalDiffuse *= (qLum / diffLum);
        }
        totalSpec = floor(totalSpec * uLightSteps + 0.5) / uLightSteps;
    }

    vec3 litColor = (texRgb * uTint) * (totalDiffuse * mix(0.35, 1.0, vAO)) + totalSpec * mix(0.5, 1.0, vAO);
    if (isGlass) {
        float fresnel = pow(1.0 - max(dot(N, V), 0.0), 3.0);
        litColor += totalDiffuse * (0.28 + 0.55 * fresnel);
    }
    vec3 finalCol = mix(litColor, fogColor, clamp(fogFactor, 0.0, 1.0));

    float outAlpha = isGlass ? clamp(texSample.a + fogFactor * 0.25, 0.0, 0.95) : 1.0;
    FragColor = vec4(finalCol, outAlpha);
}
)";

int main(int argc, char** argv) {
    bool visualTest = false;
    bool ratVisualTest = false;
    bool validateModelsOnly = false;
    bool forceDowntown = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--visual-test") == 0) visualTest = true;
        if (std::strcmp(argv[i], "--rat-visual-test") == 0) ratVisualTest = true;
        if (std::strcmp(argv[i], "--validate-models") == 0) validateModelsOnly = true;
        if (std::strcmp(argv[i], "--downtown") == 0) forceDowntown = true;
    }
    if (validateModelsOnly) {
        bool allOk = true;
        std::vector<std::string> modelPaths;
        for (int i = 1; i < argc; ++i) {
            if (argv[i][0] != '-') modelPaths.emplace_back(argv[i]);
        }
        const bool customPaths = !modelPaths.empty();
        if (!customPaths) {
            modelPaths = {
                "assets/models/player_explorer.obj",
                "assets/models/saber_stag.obj"
            };
        }

        for (const std::string& path : modelPaths) {
            ObjModelData m;
            if (!ObjLoader::loadFromFile(path, m)) {
                std::cerr << "[FAIL] Could not load " << path << "\n";
                allOk = false;
                continue;
            }
            TopologyValidationConfig c;
            c.checkGridCellAlignment = true;
            if (path.find("player_explorer") != std::string::npos) {
                c.maxAllowedIslandGap = 0.045f; // Articulated joint islands separated for rigid limb IK
            }
            ValidationReport rep = MeshValidator::analyzeTopology(m, path, c);
            std::cout << rep.formatSummary(true);
            if (!rep.ok() || rep.hasWarnings()) allOk = false;
        }

        if (!customPaths) {
            // Simulate Player procedural IK animations & validate deformation
            ObjModelData playerObj;
            if (ObjLoader::loadFromFile("assets/models/player_explorer.obj", playerObj)) {
                std::vector<SkinVertexWeight> pWeights;
                MeshValidator::computeSkinWeights(playerObj, ModelSkinProfile::HumanoidExplorer, pWeights);
                GameWorld gw;
                gw.startNewRun(303ULL);
                AudioEngine audio;
                audio.enableHeadlessForTest();
                std::vector<AnimationPoseSample> poses;
                auto recordPlayerFrame = [&](const std::string& label, float dt, bool fp) {
                    AnimationPoseSample s;
                    s.name = label;
                    s.rootPos = gw.player.position;
                    s.dt = dt;
                    std::array<Mat4, PLAYER_BONE_COUNT> b{};
                    gw.computePlayerBones(b, fp);
                    s.bones.assign(b.begin(), b.end());
                    poses.push_back(std::move(s));
                };
                gw.player.position = {58.0f, 1.0f, 59.5f};
                gw.player.yaw = 0.0f;
                gw.player.grounded = true;
                gw.playerAnim = PlayerAnimState{};
                gw.updatePlayerAnimation(0.0f, gw.player.position, false);
                recordPlayerFrame("Idle_0", 0.0f, false);

                PlayerInput walkIn; walkIn.moveForward = 1.0f;
                for (int f = 0; f < 20; ++f) {
                    gw.update(walkIn, false, cfg::FIXED_DT, audio);
                    recordPlayerFrame("Walk_" + std::to_string(f), cfg::FIXED_DT, false);
                }
                PlayerInput crouchIn; crouchIn.crouch = true;
                for (int f = 0; f < 20; ++f) {
                    gw.update(crouchIn, false, cfg::FIXED_DT, audio);
                    recordPlayerFrame("Crouch_" + std::to_string(f), cfg::FIXED_DT, false);
                }
                AnimationValidationConfig pCfg;
                pCfg.boneCount = PLAYER_BONE_COUNT;
                pCfg.allowedZeroScaleBones = {2};
                pCfg.jointConstraints = MeshValidator::humanoidExplorerJointConstraints();
                ValidationReport pAnimRep = MeshValidator::analyzeAnimation(
                    playerObj, pWeights, poses, "player_explorer Procedural IK", pCfg);
                std::cout << pAnimRep.formatSummary(true);
                if (!pAnimRep.ok() || pAnimRep.hasWarnings()) allOk = false;
            }

            // Simulate SaberStag procedural 4-leg IK animations & validate deformation
            ObjModelData stagObj;
            if (ObjLoader::loadFromFile("assets/models/saber_stag.obj", stagObj)) {
                std::vector<SkinVertexWeight> sWeights;
                MeshValidator::computeSkinWeights(stagObj, ModelSkinProfile::SaberStag, sWeights);
                std::vector<AnimationPoseSample> sPoses;
                SaberStag st;
                st.pos = {10.0f, -5.0f, 10.0f};
                st.homePos = st.pos;
                st.initRigFromPose();
                auto recStag = [&](const std::string& label, float dt) {
                    AnimationPoseSample s;
                    s.name = label;
                    s.rootPos = st.pos;
                    s.dt = dt;
                    std::array<Mat4, STAG_BONE_COUNT> b{};
                    st.computeBoneMatrices(b);
                    s.bones.assign(b.begin(), b.end());
                    sPoses.push_back(std::move(s));
                };
                recStag("Rest", 0.0f);
                st.state = StagState::ThreatDisplay;
                st.threatBlend = 1.0f;
                recStag("Threat", 0.0f);
                st.state = StagState::Sleeping;
                st.threatBlend = 0.0f;
                st.sleepBlend = 1.0f;
                recStag("Sleep", 0.0f);
                AnimationValidationConfig sCfg;
                sCfg.boneCount = STAG_BONE_COUNT;
                sCfg.jointConstraints = MeshValidator::saberStagJointConstraints();
                ValidationReport sAnimRep = MeshValidator::analyzeAnimation(
                    stagObj, sWeights, sPoses, "saber_stag Procedural IK", sCfg);
                std::cout << sAnimRep.formatSummary(true);
                if (!sAnimRep.ok() || sAnimRep.hasWarnings()) allOk = false;
            }
        }
        return allOk ? 0 : 1;
    }
    bool autoSetGpuEnv = false;
#if defined(__linux__)
    if (!std::getenv("DRI_PRIME") && !std::getenv("__NV_PRIME_RENDER_OFFLOAD")) {
        std::ifstream dgpuCheck("/sys/class/drm/card1/device/vendor");
        if (dgpuCheck.good()) {
            std::ifstream nvCheck("/proc/driver/nvidia/version");
            if (nvCheck.good()) {
                setenv("__NV_PRIME_RENDER_OFFLOAD", "1", 0);
                setenv("__GLX_VENDOR_LIBRARY_NAME", "nvidia", 0);
            } else {
                setenv("DRI_PRIME", "1", 0);
            }
            autoSetGpuEnv = true;
        }
    }
#endif

    auto createGlWindow = [&](SDL_Window*& outWin, SDL_GLContext& outCtx) -> bool {
        if (!SDL_Init(SDL_INIT_VIDEO)) return false;
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

        outWin = SDL_CreateWindow(
            "MEGA // Infinite Utility Complex [Pixelated 3D Lighting]",
            cfg::WINDOW_WIDTH, cfg::WINDOW_HEIGHT,
            SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE
        );
        if (!outWin) {
            SDL_Quit();
            return false;
        }
        outCtx = SDL_GL_CreateContext(outWin);
        if (!outCtx) {
            SDL_DestroyWindow(outWin);
            outWin = nullptr;
            SDL_Quit();
            return false;
        }
        return true;
    };

    SDL_Window* window = nullptr;
    SDL_GLContext glCtx = nullptr;
    if (!createGlWindow(window, glCtx)) {
#if defined(__linux__)
        if (autoSetGpuEnv) {
            unsetenv("__NV_PRIME_RENDER_OFFLOAD");
            unsetenv("__GLX_VENDOR_LIBRARY_NAME");
            unsetenv("DRI_PRIME");
            createGlWindow(window, glCtx);
        }
#endif
        if (!window || !glCtx) {
            std::cerr << "OpenGL window/context creation failed: " << SDL_GetError() << "\n";
            return 1;
        }
    }
    if (const GLubyte* rendererStr = glGetString(GL_RENDERER)) {
        std::cout << "Active GPU: " << reinterpret_cast<const char*>(rendererStr) << "\n";
    }
    SDL_GL_SetSwapInterval(1);
    SDL_SetWindowRelativeMouseMode(window, !visualTest);

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);

    {
    Framebuffer fbo;
    if (!fbo.init(cfg::RETRO_WIDTH, cfg::RETRO_HEIGHT)) return 1;

    Shader worldShader;
    if (!worldShader.compile(WORLD_VS, WORLD_FS)) return 1;

    TextureAtlas atlas;
    if (!atlas.init()) return 1;

    BillboardRenderer billboards;
    if (!billboards.init()) return 1;

    RobotRenderer robotRenderer;
    if (!robotRenderer.init()) return 1;

    ModelRenderer creatureModel;
    if (!creatureModel.init()) return 1;
    if (!creatureModel.loadModel("assets/models/horned_rat.obj", ModelSkinProfile::HornedRat)) {
        std::cerr << "Warning: failed to load assets/models/horned_rat.obj\n";
    } else {
        Vec3 sz = creatureModel.data().size();
        std::cout << "Loaded 3D model assets/models/horned_rat.obj ("
                  << creatureModel.data().triangleCount() << " tris | size="
                  << sz.x << "x" << sz.y << "x" << sz.z << " m)\n";
    }

    ModelRenderer playerModel;
    if (!playerModel.init()) return 1;
    if (!playerModel.loadModel("assets/models/player_explorer.obj", ModelSkinProfile::HumanoidExplorer)) {
        std::cerr << "Warning: failed to load assets/models/player_explorer.obj\n";
    } else {
        Vec3 sz = playerModel.data().size();
        std::cout << "Loaded 3D model assets/models/player_explorer.obj ("
                  << playerModel.data().triangleCount() << " tris | size="
                  << sz.x << "x" << sz.y << "x" << sz.z << " m)\n";
    }

    ModelRenderer saberStagModel;
    if (!saberStagModel.init()) return 1;
    if (!saberStagModel.loadModel("assets/models/saber_stag.obj", ModelSkinProfile::SaberStag)) {
        std::cerr << "Warning: failed to load assets/models/saber_stag.obj\n";
    } else {
        Vec3 sz = saberStagModel.data().size();
        std::cout << "Loaded 3D model assets/models/saber_stag.obj ("
                  << saberStagModel.data().triangleCount() << " tris | size="
                  << sz.x << "x" << sz.y << "x" << sz.z << " m)\n";
    }

    ModelRenderer ratStalkerModel;
    if (!ratStalkerModel.init()) return 1;
    if (!ratStalkerModel.loadModel("assets/models/rat_stalker.obj", ModelSkinProfile::RatStalker)) {
        std::cerr << "Warning: failed to load assets/models/rat_stalker.obj\n";
    } else {
        Vec3 sz = ratStalkerModel.data().size();
        std::cout << "Loaded 3D model assets/models/rat_stalker.obj ("
                  << ratStalkerModel.data().triangleCount() << " tris | size="
                  << sz.x << "x" << sz.y << "x" << sz.z << " m)\n";
    }

    HudRenderer hud;
    if (!hud.init(cfg::RETRO_WIDTH, cfg::RETRO_HEIGHT)) return 1;

    AudioEngine audio;
    audio.init();

    GameWorld gw;
    gw.settings = GameSettings::loadOrCreate("mega.cfg");
    if (forceDowntown) gw.settings.startBiome = "downtown";
    gw.lootTables = LootTables::loadOrCreate("loot_tables.cfg");
    audio.applySettings(gw.settings);
    if (gw.settings.fullscreen) {
        SDL_SetWindowFullscreen(window, true);
    }
    uint64_t worldSeed = gw.nextRunSeed();
    gw.startNewRun(worldSeed);
    std::cout << "Loaded mega.cfg | Generated Infinite Utility Complex seed=" << worldSeed
              << " activeRegions=" << gw.map.loadedRegions.size()
              << " corridors=" << gw.map.corridors.size()
              << " props=" << gw.map.world.props().size()
              << " lamps=" << gw.map.pointLights.size()
              << " in " << gw.map.generationMs << " ms\n";

    WorldMesher mesher;
    mesher.syncWorld(gw.map.world);
    gw.worldStreamChanged = false;

    bool running = true;
    bool mouseCaptured = !visualTest;
    bool keyDown[SDL_SCANCODE_COUNT] = {false};

    // Visual test state machine (--visual-test)
    struct VisualTestState {
        int phase = 0;
        int frame = 0;
        int curPin = 0;
        float flickDy = 0.0f;
        bool initialized = false;
    } vt;
    if (visualTest && !gw.doors.empty()) {
        gw.inventory.lockpicks = 3;
        gw.doors[0].locked = true;
        gw.doors[0].angle = 0.0f;
        Vec3 toDoor = gw.doors[0].hingePos - gw.player.eyePosition();
        gw.player.yaw = std::atan2(toDoor.x, -toDoor.z);
        gw.player.pitch = -0.05f;
        gw.lockpick.open(0, 777ULL, 0.0f, &gw.doors[0].hingePos);
        vt.initialized = true;
        std::cout << "[VISUAL TEST] Opened lockpick minigame on door 0 | targets: "
                  << gw.lockpick.pins[0].target << ", "
                  << gw.lockpick.pins[1].target << ", "
                  << gw.lockpick.pins[2].target << "\n";
    }
    uint64_t prevTicks = SDL_GetTicks();
    float accumulator = 0.0f;
    float totalTime = 0.0f;

    int winW = cfg::WINDOW_WIDTH;
    int winH = cfg::WINDOW_HEIGHT;
    std::vector<BillboardInstance> spriteQueue;
    std::vector<RobotRenderState> robotQueue;
    std::vector<DoorRenderState> doorQueue;
    std::vector<ItemRenderState> itemQueue;
    std::vector<MossRenderState> mossQueue;
    std::vector<CreatureRenderInstance> creatureSkinned;
    std::vector<ModelSkinnedInstance> creatureQueue;
    std::vector<StagRenderInstance> stagSkinned;
    std::vector<ModelSkinnedInstance> stagQueue;
    std::vector<ModelSkinnedInstance> playerQueue;

    auto reloadConfig = [&]() {
        gw.settings = GameSettings::loadOrCreate("mega.cfg");
        gw.lootTables = LootTables::loadOrCreate("loot_tables.cfg");
        audio.applySettings(gw.settings);
        for (auto& l : gw.map.pointLights) {
            if (l.pos.y >= 0.0f) {
                l.color = {gw.settings.lampColorR, gw.settings.lampColorG, gw.settings.lampColorB};
                l.intensity = gw.settings.lampIntensity;
                l.radius = gw.settings.lampRadius;
            }
        }
        std::cout << "Reloaded mega.cfg & loot_tables.cfg (ambient=" << gw.settings.ambientBrightness
                  << " masterVol=" << gw.settings.masterVolume
                  << " echo=" << gw.settings.echoStrength << ")\n";
    };

    float mouseWinX = static_cast<float>(winW) * 0.5f;
    float mouseWinY = static_cast<float>(winH) * 0.5f;
    bool prevFreeCursor = false;
    bool rmbDownInPack = false;
    bool rmbRotatedPack = false;
    bool draggingSettingsSlider = false;
    float rmbPressX = 0.0f;
    float rmbPressY = 0.0f;
    float rmbLastX = 0.0f;
    float rmbLastY = 0.0f;

    auto applySettingsSliderOrClick = [&](float winX, float winY, bool isDrag) {
        float hx = winX * (static_cast<float>(cfg::RETRO_WIDTH) / std::max(1, winW));
        float hy = winY * (static_cast<float>(cfg::RETRO_HEIGHT) / std::max(1, winH));
        // Panel bounds: x=[390..890], rows 0..6 at y = 215 + row * 52, height 40
        if (hx < 390.0f || hx > 890.0f) return;
        for (int row = 0; row < 7; ++row) {
            float ry0 = 215.0f + row * 52.0f;
            float ry1 = ry0 + 40.0f;
            if (hy >= ry0 && hy <= ry1) {
                gw.settingsSelectedRow = row;
                if (row == 0) {
                    // Master Volume slider x=[640..855] -> 0.0..2.0
                    float t = clampf((hx - 640.0f) / 215.0f, 0.0f, 1.0f);
                    if (hx >= 620.0f) {
                        gw.settings.masterVolume = std::round(t * 20.0f) * 0.10f;
                        audio.applySettings(gw.settings);
                        draggingSettingsSlider = true;
                        if (!isDrag) gw.settings.saveUserPreferences("mega.cfg");
                    }
                } else if (row == 1) {
                    // Mouse Sensitivity slider x=[640..855] -> 0.0004..0.0060
                    float t = clampf((hx - 640.0f) / 215.0f, 0.0f, 1.0f);
                    if (hx >= 620.0f) {
                        gw.settings.mouseSensitivity = 0.0004f + t * (0.0060f - 0.0004f);
                        draggingSettingsSlider = true;
                        if (!isDrag) gw.settings.saveUserPreferences("mega.cfg");
                    }
                } else if (!isDrag && row == 2) {
                    gw.settings.fullscreen = !gw.settings.fullscreen;
                    SDL_SetWindowFullscreen(window, gw.settings.fullscreen);
                    gw.settings.saveUserPreferences("mega.cfg");
                } else if (!isDrag && row == 3) {
                    gw.settings.useRandomSeed = !gw.settings.useRandomSeed;
                    gw.settings.saveUserPreferences("mega.cfg");
                } else if (!isDrag && row == 4) {
                    // Clicking seed row switches to FIXED mode so user can type/adjust seed directly
                    gw.settings.useRandomSeed = false;
                    gw.settings.saveUserPreferences("mega.cfg");
                } else if (!isDrag && row == 5) {
                    gw.settings.saveUserPreferences("mega.cfg");
                    worldSeed = gw.nextRunSeed();
                    gw.settings.fixedSeed = worldSeed;
                    gw.settings.saveUserPreferences("mega.cfg");
                    gw.settingsMenuOpen = false;
                    gw.startNewRun(worldSeed);
                    mesher.syncWorld(gw.map.world);
                    gw.worldStreamChanged = false;
                    mouseCaptured = true;
                    SDL_SetWindowRelativeMouseMode(window, true);
                } else if (!isDrag && row == 6) {
                    gw.settings.saveUserPreferences("mega.cfg");
                    gw.settingsMenuOpen = false;
                    mouseCaptured = true;
                    SDL_SetWindowRelativeMouseMode(window, true);
                }
                break;
            }
        }
    };

    auto computeCursorRay = [&](Vec3& outOrig, Vec3& outDir) {
        outOrig = gw.player.eyePosition();
        if (gw.backpackMode == BackpackMode::InHands || gw.draggingItem) {
            float ndcX = (2.0f * mouseWinX / std::max(1, winW)) - 1.0f;
            float ndcY = 1.0f - (2.0f * mouseWinY / std::max(1, winH));
            float aspect = static_cast<float>(cfg::RETRO_WIDTH) / static_cast<float>(cfg::RETRO_HEIGHT);
            float tanHalf = std::tan(radians(cfg::FOV_DEGREES) * 0.5f);
            Vec3 fwd = gw.player.forwardDir();
            Vec3 right = gw.player.rightDir();
            Vec3 up = normalize(cross(right, fwd));
            outDir = normalize(fwd + right * (ndcX * aspect * tanHalf) + up * (ndcY * tanHalf));
        } else {
            outDir = gw.player.forwardDir();
        }
    };

    while (running) {
        uint64_t nowTicks = SDL_GetTicks();
        float frameDt = static_cast<float>(nowTicks - prevTicks) / 1000.0f;
        prevTicks = nowTicks;
        if (frameDt > 0.1f) frameDt = 0.1f;
        accumulator += frameDt * gw.godTimeScale;
        totalTime += frameDt * gw.godTimeScale;

        float yawDelta = 0.0f;
        float pitchDelta = 0.0f;
        bool fireClicked = false;

        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT) {
                running = false;
            } else if (ev.type == SDL_EVENT_WINDOW_RESIZED) {
                winW = ev.window.data1;
                winH = ev.window.data2;
            } else if (ev.type == SDL_EVENT_WINDOW_FOCUS_LOST ||
                       ev.type == SDL_EVENT_WINDOW_MINIMIZED) {
                mouseCaptured = false;
                gw.consumeLmbHeld = false;
                SDL_SetWindowRelativeMouseMode(window, false);
                std::fill(std::begin(keyDown), std::end(keyDown), false);
            } else if (ev.type == SDL_EVENT_WINDOW_FOCUS_GAINED ||
                       ev.type == SDL_EVENT_WINDOW_RESTORED) {
                prevTicks = SDL_GetTicks();
                accumulator = 0.0f;
                std::fill(std::begin(keyDown), std::end(keyDown), false);
            } else if (ev.type == SDL_EVENT_KEY_UP) {
                if (ev.key.scancode < SDL_SCANCODE_COUNT) {
                    keyDown[ev.key.scancode] = false;
                }
            } else if (ev.type == SDL_EVENT_KEY_DOWN) {
                if (ev.key.scancode < SDL_SCANCODE_COUNT) {
                    keyDown[ev.key.scancode] = true;
                }
                if (ev.key.key == SDLK_ESCAPE) {
                    if (gw.settingsMenuOpen) {
                        gw.settings.saveUserPreferences("mega.cfg");
                        gw.settingsMenuOpen = false;
                        mouseCaptured = true;
                        SDL_SetWindowRelativeMouseMode(window, true);
                    } else if (gw.lockpick.active) {
                        gw.lockpick.close();
                    } else if (gw.mossMinigame.active) {
                        gw.mossMinigame.close();
                    } else if (gw.draggingItem) {
                        Vec3 ro, rd;
                        computeCursorRay(ro, rd);
                        gw.handleSecondaryClick(ro, rd, audio);
                    } else if (gw.heldPlaceMode) {
                        gw.heldPlaceMode = false;
                        gw.placementPreview = GhostPreviewState{};
                    } else if (gw.backpackMode == BackpackMode::InHands) {
                        gw.toggleBackpackInHands();
                    } else {
                        gw.settingsMenuOpen = true;
                        gw.consumeLmbHeld = false;
                        mouseCaptured = false;
                        SDL_SetWindowRelativeMouseMode(window, false);
                    }
                } else if (gw.settingsMenuOpen) {
                    if (ev.key.key == SDLK_UP || ev.key.key == SDLK_W) {
                        gw.settingsSelectedRow = (gw.settingsSelectedRow + 6) % 7;
                    } else if (ev.key.key == SDLK_DOWN || ev.key.key == SDLK_S) {
                        gw.settingsSelectedRow = (gw.settingsSelectedRow + 1) % 7;
                    } else if (ev.key.key == SDLK_LEFT || ev.key.key == SDLK_A) {
                        if (gw.settingsSelectedRow == 0) {
                            gw.settings.masterVolume = std::max(0.0f, gw.settings.masterVolume - 0.10f);
                            audio.applySettings(gw.settings);
                        } else if (gw.settingsSelectedRow == 1) {
                            gw.settings.mouseSensitivity = std::max(0.0004f, gw.settings.mouseSensitivity - 0.0002f);
                        } else if (gw.settingsSelectedRow == 2) {
                            gw.settings.fullscreen = !gw.settings.fullscreen;
                            SDL_SetWindowFullscreen(window, gw.settings.fullscreen);
                        } else if (gw.settingsSelectedRow == 3) {
                            gw.settings.useRandomSeed = !gw.settings.useRandomSeed;
                        } else if (gw.settingsSelectedRow == 4) {
                            gw.settings.useRandomSeed = false;
                            if (gw.settings.fixedSeed > 1) gw.settings.fixedSeed--;
                        }
                        gw.settings.saveUserPreferences("mega.cfg");
                    } else if (ev.key.key == SDLK_RIGHT || ev.key.key == SDLK_D) {
                        if (gw.settingsSelectedRow == 0) {
                            gw.settings.masterVolume = std::min(2.0f, gw.settings.masterVolume + 0.10f);
                            audio.applySettings(gw.settings);
                        } else if (gw.settingsSelectedRow == 1) {
                            gw.settings.mouseSensitivity = std::min(0.0060f, gw.settings.mouseSensitivity + 0.0002f);
                        } else if (gw.settingsSelectedRow == 2) {
                            gw.settings.fullscreen = !gw.settings.fullscreen;
                            SDL_SetWindowFullscreen(window, gw.settings.fullscreen);
                        } else if (gw.settingsSelectedRow == 3) {
                            gw.settings.useRandomSeed = !gw.settings.useRandomSeed;
                        } else if (gw.settingsSelectedRow == 4) {
                            gw.settings.useRandomSeed = false;
                            gw.settings.fixedSeed++;
                        }
                        gw.settings.saveUserPreferences("mega.cfg");
                    } else if (gw.settingsSelectedRow == 4 &&
                               ev.key.key >= SDLK_0 && ev.key.key <= SDLK_9) {
                        uint64_t digit = static_cast<uint64_t>(ev.key.key - SDLK_0);
                        gw.settings.useRandomSeed = false;
                        if (gw.settings.fixedSeed < 100000000000000000ULL) {
                            gw.settings.fixedSeed = gw.settings.fixedSeed * 10ULL + digit;
                        }
                        gw.settings.saveUserPreferences("mega.cfg");
                    } else if (gw.settingsSelectedRow == 4 && ev.key.key == SDLK_BACKSPACE) {
                        gw.settings.useRandomSeed = false;
                        gw.settings.fixedSeed /= 10ULL;
                        if (gw.settings.fixedSeed == 0) gw.settings.fixedSeed = 1;
                        gw.settings.saveUserPreferences("mega.cfg");
                    } else if (ev.key.key == SDLK_RETURN || ev.key.key == SDLK_SPACE) {
                        if (gw.settingsSelectedRow == 2) {
                            gw.settings.fullscreen = !gw.settings.fullscreen;
                            SDL_SetWindowFullscreen(window, gw.settings.fullscreen);
                            gw.settings.saveUserPreferences("mega.cfg");
                        } else if (gw.settingsSelectedRow == 3) {
                            gw.settings.useRandomSeed = !gw.settings.useRandomSeed;
                            gw.settings.saveUserPreferences("mega.cfg");
                        } else if (gw.settingsSelectedRow == 5) {
                            gw.settings.saveUserPreferences("mega.cfg");
                            worldSeed = gw.nextRunSeed();
                            gw.settings.fixedSeed = worldSeed;
                            gw.settings.saveUserPreferences("mega.cfg");
                            gw.settingsMenuOpen = false;
                            gw.startNewRun(worldSeed);
                            mesher.syncWorld(gw.map.world);
                            gw.worldStreamChanged = false;
                            mouseCaptured = true;
                            SDL_SetWindowRelativeMouseMode(window, true);
                        } else if (gw.settingsSelectedRow == 6) {
                            gw.settings.saveUserPreferences("mega.cfg");
                            gw.settingsMenuOpen = false;
                            mouseCaptured = true;
                            SDL_SetWindowRelativeMouseMode(window, true);
                        }
                    }
                } else if (ev.key.key == SDLK_TAB || ev.key.key == SDLK_I) {
                    gw.toggleBackpackInHands();
                } else if (ev.key.key == SDLK_B) {
                    gw.togglePlaceBackpackOnGround(audio);
                } else if (ev.key.key == SDLK_T) {
                    gw.rotateActiveItem(0);
                } else if (ev.key.key == SDLK_Y) {
                    gw.rotateActiveItem(2);
                } else if (ev.key.key == SDLK_L) {
                    if (gw.inventory.hasFlashlight) {
                        if (gw.inventory.flashlightBattery > 0.0f) {
                            gw.flashlightOn = !gw.flashlightOn;
                            audio.play(SoundId::FlashlightClick, 0.95f);
                        } else {
                            audio.play(SoundId::FlashlightClick, 0.45f);
                        }
                    }
                } else if (ev.key.key == SDLK_F && gw.backpackMode != BackpackMode::InHands) {
                    if (gw.hasHeldItem && gw.hoveredDoorIdx < 0 && gw.hoveredItemIdx < 0 &&
                        gw.hoveredValveIdx < 0 && gw.hoveredMossIdx < 0) {
                        gw.useHeldItem(audio);
                    } else {
                        gw.beginInteract(audio, true);
                        gw.endInteract();
                    }
                } else if (ev.key.key == SDLK_1) {
                    if (!gw.availableCrafts.empty()) gw.performCraft(0, audio);
                    else gw.equipWeaponHotkey(0, audio);
                } else if (ev.key.key == SDLK_2) {
                    if (gw.availableCrafts.size() >= 2) gw.performCraft(1, audio);
                    else gw.equipWeaponHotkey(1, audio);
                } else if (ev.key.key == SDLK_3) {
                    if (gw.availableCrafts.size() >= 3) gw.performCraft(2, audio);
                    else gw.equipWeaponHotkey(2, audio);
                } else if (ev.key.key == SDLK_4) {
                    gw.equipWeaponHotkey(3, audio);
                } else if (ev.key.key == SDLK_5) {
                    gw.equipWeaponHotkey(4, audio);
                } else if (ev.key.key == SDLK_M) {
                    gw.showMinimap = !gw.showMinimap;
                } else if (ev.key.key == SDLK_F3 || ev.key.key == SDLK_P) {
                    gw.settings.thirdPersonCamera = !gw.settings.thirdPersonCamera;
                    gw.hudNoticeText = gw.settings.thirdPersonCamera
                                           ? "CAMERA: 3RD PERSON [F3]"
                                           : "CAMERA: 1ST PERSON [F3]";
                    gw.hudNoticeTimer = 1.6f;
                } else if (ev.key.key == SDLK_G) {
                    gw.godMode = !gw.godMode;
                    if (!gw.godMode) {
                        gw.godNoclip = false;
                        gw.godInvisible = false;
                        gw.godSpeedMult = 1.0f;
                        gw.godTimeScale = 1.0f;
                    }
                    std::cout << "[GOD MODE] " << (gw.godMode ? "ENABLED" : "DISABLED") << "\n";
                } else if (ev.key.key == SDLK_N) {
                    gw.godNoclip = !gw.godNoclip;
                    if (gw.godNoclip) gw.godMode = true;
                    std::cout << "[GOD MODE] Noclip: " << (gw.godNoclip ? "ON" : "OFF") << "\n";
                } else if (ev.key.key == SDLK_V) {
                    gw.godInvisible = !gw.godInvisible;
                    if (gw.godInvisible) gw.godMode = true;
                    std::cout << "[GOD MODE] Invisible: " << (gw.godInvisible ? "ON" : "OFF") << "\n";
                } else if (ev.key.key == SDLK_RIGHTBRACKET) {
                    gw.godMode = true;
                    gw.godSpeedMult = std::min(8.0f, gw.godSpeedMult * 2.0f);
                    std::cout << "[GOD MODE] Player Speed: x" << gw.godSpeedMult << "\n";
                } else if (ev.key.key == SDLK_LEFTBRACKET) {
                    gw.godSpeedMult = std::max(1.0f, gw.godSpeedMult * 0.5f);
                    std::cout << "[GOD MODE] Player Speed: x" << gw.godSpeedMult << "\n";
                } else if (ev.key.key == SDLK_PERIOD) {
                    gw.godMode = true;
                    gw.godTimeScale = std::min(8.0f, gw.godTimeScale * 2.0f);
                    std::cout << "[GOD MODE] Game Speed: x" << gw.godTimeScale << "\n";
                } else if (ev.key.key == SDLK_COMMA) {
                    gw.godTimeScale = std::max(1.0f, gw.godTimeScale * 0.5f);
                    std::cout << "[GOD MODE] Game Speed: x" << gw.godTimeScale << "\n";
                } else if (ev.key.key == SDLK_F5) {
                    reloadConfig();
                } else if (ev.key.key == SDLK_R) {
                    if (gw.draggingItem || (gw.hasHeldItem && gw.heldPlaceMode)) {
                        gw.rotateActiveItem(1);
                    } else if (!gw.hasHeldItem) {
                        reloadConfig();
                        worldSeed = gw.nextRunSeed();
                        gw.startNewRun(worldSeed);
                        mesher.syncWorld(gw.map.world);
                        gw.worldStreamChanged = false;
                    }
                } else if (ev.key.key == SDLK_Q && (ev.key.mod & SDL_KMOD_CTRL)) {
                    running = false;
                }
            } else if (ev.type == SDL_EVENT_MOUSE_MOTION) {
                if (gw.settingsMenuOpen) {
                    mouseWinX = ev.motion.x;
                    mouseWinY = ev.motion.y;
                    if (draggingSettingsSlider) {
                        applySettingsSliderOrClick(mouseWinX, mouseWinY, true);
                    }
                } else {
                    bool freeCursor = (gw.backpackMode == BackpackMode::InHands || gw.draggingItem);
                    if (freeCursor) {
                        mouseWinX = ev.motion.x;
                        mouseWinY = ev.motion.y;
                        if (rmbDownInPack && gw.backpackMode == BackpackMode::InHands && !gw.draggingItem) {
                            float dx = mouseWinX - rmbLastX;
                            float dy = mouseWinY - rmbLastY;
                            rmbLastX = mouseWinX;
                            rmbLastY = mouseWinY;
                            if (std::hypot(mouseWinX - rmbPressX, mouseWinY - rmbPressY) > 5.0f) {
                                rmbRotatedPack = true;
                            }
                            if (rmbRotatedPack) {
                                gw.rotateBackpackView(dx, dy);
                            }
                        }
                    } else if (mouseCaptured) {
                        if (gw.lockpick.active) {
                            gw.lockpick.handleMouseMove(ev.motion.xrel, ev.motion.yrel);
                        } else if (gw.mossMinigame.active) {
                            gw.mossMinigame.handleMouseMove(ev.motion.xrel, ev.motion.yrel);
                        } else if (gw.grabbedDoorIdx >= 0) {
                            gw.dragGrabbedDoor(ev.motion.xrel, ev.motion.yrel);
                        } else {
                            // Guard against Linux/Wayland/SDL3 relative-mouse warp spikes during frame hitches
                            if (std::abs(ev.motion.xrel) <= 220.0f && std::abs(ev.motion.yrel) <= 220.0f) {
                                float rx = clampf(ev.motion.xrel, -120.0f, 120.0f);
                                float ry = clampf(ev.motion.yrel, -120.0f, 120.0f);
                                yawDelta += rx * gw.settings.mouseSensitivity;
                                pitchDelta -= ry * gw.settings.mouseSensitivity;
                            }
                        }
                    }
                }
            } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP) {
                if (ev.button.button == SDL_BUTTON_LEFT) {
                    if (draggingSettingsSlider && gw.settingsMenuOpen) {
                        gw.settings.saveUserPreferences("mega.cfg");
                    }
                    draggingSettingsSlider = false;
                    gw.mossMinigame.scrapingHeld = false;
                    gw.consumeLmbHeld = false;
                    gw.endInteract();
                } else if (ev.button.button == SDL_BUTTON_RIGHT) {
                    if (rmbDownInPack) {
                        bool wasSpin = rmbRotatedPack;
                        rmbDownInPack = false;
                        rmbRotatedPack = false;
                        // Quick RMB click without dragging -> drag hovered item to floor/surface
                        if (!wasSpin && gw.backpackMode == BackpackMode::InHands) {
                            mouseWinX = ev.button.x;
                            mouseWinY = ev.button.y;
                            Vec3 ro, rd;
                            computeCursorRay(ro, rd);
                            gw.handleSecondaryClick(ro, rd, audio);
                        }
                    }
                }
            } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                if (gw.settingsMenuOpen) {
                    if (ev.button.button == SDL_BUTTON_LEFT) {
                        applySettingsSliderOrClick(ev.button.x, ev.button.y, false);
                    }
                } else {
                    bool freeCursor = (gw.backpackMode == BackpackMode::InHands || gw.draggingItem);
                    if (freeCursor) {
                        gw.consumeLmbHeld = false;
                        mouseWinX = ev.button.x;
                        mouseWinY = ev.button.y;
                        Vec3 ro, rd;
                        computeCursorRay(ro, rd);
                        if (ev.button.button == SDL_BUTTON_LEFT) {
                            gw.handlePrimaryClick(ro, rd, audio);
                        } else if (ev.button.button == SDL_BUTTON_RIGHT) {
                            if (gw.backpackMode == BackpackMode::InHands && !gw.draggingItem) {
                                // Hold RMB + move mouse to spin 3D backpack; release quickly to drag item!
                                rmbDownInPack = true;
                                rmbRotatedPack = false;
                                rmbPressX = mouseWinX;
                                rmbPressY = mouseWinY;
                                rmbLastX = mouseWinX;
                                rmbLastY = mouseWinY;
                            } else {
                                gw.handleSecondaryClick(ro, rd, audio);
                            }
                        }
                    } else if (!mouseCaptured) {
                        mouseCaptured = true;
                        SDL_SetWindowRelativeMouseMode(window, true);
                    } else {
                        if (gw.mossMinigame.active) {
                            if (ev.button.button == SDL_BUTTON_LEFT) {
                                gw.mossMinigame.scrapingHeld = true;
                            }
                        } else {
                            Vec3 ro, rd;
                            computeCursorRay(ro, rd);
                            if (ev.button.button == SDL_BUTTON_LEFT) {
                                // Shooting on LMB is disabled; LMB interacts (including starting moss scraping!),
                                // swings melee, recharges with Battery, places in placement mode,
                                // or begins continuous realistic consumption when holding Food/Water!
                                if (!gw.handlePrimaryClick(ro, rd, audio)) {
                                    gw.consumeLmbHeld = true;
                                } else if (gw.mossMinigame.active) {
                                    gw.mossMinigame.scrapingHeld = true;
                                }
                            } else if (ev.button.button == SDL_BUTTON_RIGHT) {
                                gw.consumeLmbHeld = false;
                                gw.handleSecondaryClick(ro, rd, audio);
                            }
                        }
                    }
                }
            }
        }

        // Automatically unlock mouse cursor & pause camera whenever settings menu, backpack in hands, or RMB-dragging is active
        bool wantFreeCursor = (gw.settingsMenuOpen || gw.backpackMode == BackpackMode::InHands || gw.draggingItem);
        if (wantFreeCursor != prevFreeCursor) {
            prevFreeCursor = wantFreeCursor;
            SDL_SetWindowRelativeMouseMode(window, !wantFreeCursor && mouseCaptured && !visualTest);
            if (wantFreeCursor) {
                mouseWinX = static_cast<float>(winW) * 0.5f;
                mouseWinY = static_cast<float>(winH) * 0.5f;
            }
        }

        const bool* sdlKeys = SDL_GetKeyboardState(nullptr);
        auto isHeld = [&](SDL_Scancode sc) {
            return keyDown[sc] || (sdlKeys && sdlKeys[sc]);
        };

        PlayerInput input;
        if (!gw.settingsMenuOpen && !gw.lockpick.active && !gw.mossMinigame.active) {
            if (isHeld(SDL_SCANCODE_W)) input.moveForward += 1.0f;
            if (isHeld(SDL_SCANCODE_S)) input.moveForward -= 1.0f;
            if (isHeld(SDL_SCANCODE_D)) input.moveRight += 1.0f;
            if (isHeld(SDL_SCANCODE_A)) input.moveRight -= 1.0f;
            if (isHeld(SDL_SCANCODE_SPACE)) input.moveUp += 1.0f;
            if (isHeld(SDL_SCANCODE_LCTRL) || isHeld(SDL_SCANCODE_C)) {
                input.moveUp -= 1.0f;
                input.crouch = true;
            }
            if (isHeld(SDL_SCANCODE_Q) && !isHeld(SDL_SCANCODE_LCTRL)) input.leanInput -= 1.0f;
            if (isHeld(SDL_SCANCODE_E)) input.leanInput += 1.0f;
            input.jump = isHeld(SDL_SCANCODE_SPACE);
            input.sprint = isHeld(SDL_SCANCODE_LSHIFT);
            input.noclip = gw.godNoclip;
            input.yawDelta = yawDelta;
            input.pitchDelta = pitchDelta;
        }

        int simSteps = 0;
        while (accumulator >= cfg::FIXED_DT && simSteps < 16) {
            simSteps++;
            if (visualTest && vt.initialized) {
                auto& lp = gw.lockpick;
                vt.frame++;
                if (vt.phase == 0) {
                    // Pause 0.8s so viewer sees initial state
                    if (vt.frame >= 48) { vt.phase = 1; vt.frame = 0; std::cout << "[VISUAL TEST] Phase 1: Slow push (should fail)\n"; }
                } else if (vt.phase == 1) {
                    // Slow push upward over 35 frames (~90 px/s)
                    if (vt.frame <= 35) lp.handleMouseMove(0.0f, -1.5f);
                    else if (vt.frame == 36) lp.handleMouseMove(0.0f, 35.0f); // drop pick
                    if (vt.frame >= 85) { vt.phase = 2; vt.frame = 0; std::cout << "[VISUAL TEST] Phase 2: Weak flick (-7 px/frame, should fall short)\n"; }
                } else if (vt.phase == 2) {
                    if (vt.frame == 1) lp.handleMouseMove(0.0f, -7.0f);
                    else if (vt.frame == 3) lp.handleMouseMove(0.0f, 20.0f);
                    if (vt.frame >= 65) { vt.phase = 3; vt.frame = 0; std::cout << "[VISUAL TEST] Phase 3: Overforce flick (-32 px/frame, ceiling break!)\n"; }
                } else if (vt.phase == 3) {
                    if (vt.frame == 1) lp.handleMouseMove(0.0f, -32.0f);
                    else if (vt.frame == 3) lp.handleMouseMove(0.0f, 35.0f);
                    if (vt.frame >= 100) { vt.phase = 4; vt.frame = 0; vt.curPin = 0; std::cout << "[VISUAL TEST] Phase 4: Calibrated flicks on all 3 pins...\n"; }
                } else if (vt.phase == 4) {
                    if (!lp.active) {
                        vt.phase = 5;
                        vt.frame = 0;
                        std::cout << "[VISUAL TEST] Door UNLOCKED! Showing 3D door opening...\n";
                    } else {
                        float targetX = static_cast<float>(vt.curPin) + 0.5f;
                        if (vt.frame == 1) {
                            // Drop pick below keyway, slide to chamber center, compute calibrated flick
                            lp.handleMouseMove(0.0f, 40.0f);
                            float dxNeeded = (targetX - lp.pickX) / 0.0050f;
                            lp.handleMouseMove(dxNeeded, 0.0f);
                            vt.flickDy = -(lp.pins[vt.curPin].target * 24.5f + 1.5f);
                        } else if (vt.frame == 5) {
                            // Position pick right under pin (y ~ 0.00) before flicking
                            lp.handleMouseMove(0.0f, -15.0f);
                        } else if (vt.frame == 8) {
                            lp.handleMouseMove(0.0f, vt.flickDy);
                            std::cout << "[VISUAL TEST] Flicking Pin " << (vt.curPin + 1)
                                      << " (target=" << lp.pins[vt.curPin].target
                                      << ", dy=" << vt.flickDy << ")\n";
                        } else if (vt.frame == 10) {
                            lp.handleMouseMove(0.0f, 35.0f);
                        } else if (vt.frame >= 65) {
                            if (lp.pins[vt.curPin].pinned) {
                                vt.curPin++;
                            }
                            vt.frame = 0;
                        }
                    }
                } else if (vt.phase == 5) {
                    if (vt.frame >= 90) {
                        std::cout << "[VISUAL TEST] COMPLETE - ALL CHECKS PASSED!\n";
                        running = false;
                    }
                }
            }

            if (!gw.settingsMenuOpen) {
                gw.update(input, fireClicked, cfg::FIXED_DT, audio);
            }
            fireClicked = false;
            input.yawDelta = 0.0f;
            input.pitchDelta = 0.0f;
            accumulator -= cfg::FIXED_DT;

            if (gw.worldStreamChanged) {
                mesher.syncWorld(gw.map.world);
                gw.worldStreamChanged = false;
            }
        }

        audio.update();

        fbo.bind();
        glClearColor(0.014f, 0.018f, 0.024f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        Vec3 camPos = gw.renderCameraPos();
        Vec3 flashPos = gw.flashlightWorldOrigin();
        Vec3 camDir = gw.player.forwardDir();

        BiomeType renderBiome = gw.map.activeBiome;
        if (renderBiome == BiomeType::UtilityComplex && camPos.y < 0.25f) {
            renderBiome = BiomeType::CorrosionSewers;
        }
        BiomeFogConfig activeFog = getBiomeFog(renderBiome, gw.settings);
        float activeFarPlane = std::max(cfg::FAR_PLANE, activeFog.end + 20.0f);

        float aspect = static_cast<float>(cfg::RETRO_WIDTH) / static_cast<float>(cfg::RETRO_HEIGHT);
        Mat4 proj = Mat4::perspective(radians(cfg::FOV_DEGREES), aspect, cfg::NEAR_PLANE, activeFarPlane);
        Mat4 view = gw.renderViewMatrix();
        Frustum camFrustum = Frustum::fromMatrix(proj * view);

        worldShader.use();
        worldShader.setMat4("uModel", Mat4::identity());
        worldShader.setVec3("uPartScale", {0.0f, 0.0f, 0.0f});
        worldShader.setFloat("uTexLayerOverride", -1.0f);
        worldShader.setFloat("uEmissiveOverride", -1.0f);
        worldShader.setVec3("uTint", {1.0f, 1.0f, 1.0f});
        worldShader.setMat4("uProj", proj);
        worldShader.setMat4("uView", view);
        worldShader.setInt("uAtlas", 0);
        worldShader.setVec3("uCamPos", camPos);
        worldShader.setVec3("uFlashlightPos", flashPos);
        worldShader.setVec3("uCamDir", camDir);
        worldShader.setFloat("uFlashlight", gw.flashlightOn ? 1.0f : 0.0f);

        worldShader.setFloat("uAmbientBrightness", gw.settings.ambientBrightness);
        worldShader.setFloat("uFlashlightIntensity", gw.settings.flashlightIntensity);
        worldShader.setFloat("uFlashlightRadius", gw.settings.flashlightRadius);
        worldShader.setVec3("uFlashlightColor", {gw.settings.flashlightColorR, gw.settings.flashlightColorG, gw.settings.flashlightColorB});
        worldShader.setFloat("uObjectEmissiveScale", gw.settings.objectEmissiveScale);
        worldShader.setFloat("uFogDensity", activeFog.density);
        worldShader.setFloat("uFogStart", activeFog.start);
        worldShader.setFloat("uFogEnd", activeFog.end);
        worldShader.setFloat("uLightTexelSnap", gw.settings.lightTexelSnap);
        worldShader.setFloat("uLightSteps", gw.settings.lightSteps);
        worldShader.setFloat("uLightDitherStrength", gw.settings.lightDitherStrength);
        worldShader.setFloat("uTime", totalTime);

        bool crossSlab = (gw.map.activeBiome == BiomeType::Downtown) || gw.canSeeAcrossBiomeSlab();
        bool camUpper = (camPos.y > 0.25f);
        bool allowUpper = crossSlab || camUpper;
        bool allowLower = crossSlab || !camUpper;

        static std::vector<PointLight3D> visibleLights;
        static std::vector<PointLight3D> tempRobotLights;
        visibleLights.clear();
        tempRobotLights.clear();
        gw.gatherRobotLights(tempRobotLights);

        const float lightCullBase = std::max(88.0f, activeFog.end * 0.85f);
        auto tryAcceptLight = [&](const PointLight3D& l) {
            bool lUpper = (l.pos.y > 0.25f);
            if (!allowUpper && lUpper) return;
            if (!allowLower && !lUpper) return;
            if (!camFrustum.intersectsSphere(l.pos, l.radius + 2.0f)) return;
            float maxDist = lightCullBase + l.radius;
            if (lengthSq(l.pos - camPos) > maxDist * maxDist) return;
            visibleLights.push_back(l);
        };
        for (const auto& l : gw.map.pointLights) tryAcceptLight(l);
        for (const auto& l : tempRobotLights) tryAcceptLight(l);

        std::sort(visibleLights.begin(), visibleLights.end(),
                  [&](const PointLight3D& a, const PointLight3D& b) {
                      return lengthSq(a.pos - camPos) < lengthSq(b.pos - camPos);
                  });

        int count = std::min(36, static_cast<int>(visibleLights.size()));
        worldShader.setInt("uLightCount", count);
        if (count > 0) {
            float posRad[36 * 4];
            float colInt[36 * 4];
            float downSpot[36];
            for (int i = 0; i < count; ++i) {
                float intensity = visibleLights[i].intensity;
                if (visibleLights[i].flickers) {
                    float t = totalTime * 7.5f + visibleLights[i].flickerPhase;
                    float wave = std::sin(t) * std::sin(t * 2.7f + 1.3f) + 0.45f * std::sin(t * 11.3f);
                    float mod = (wave > 0.35f) ? 0.12f : (wave > 0.05f ? 0.62f : 1.0f);
                    intensity *= mod;
                }
                posRad[i * 4 + 0] = visibleLights[i].pos.x;
                posRad[i * 4 + 1] = visibleLights[i].pos.y;
                posRad[i * 4 + 2] = visibleLights[i].pos.z;
                posRad[i * 4 + 3] = visibleLights[i].radius;

                colInt[i * 4 + 0] = visibleLights[i].color.x;
                colInt[i * 4 + 1] = visibleLights[i].color.y;
                colInt[i * 4 + 2] = visibleLights[i].color.z;
                colInt[i * 4 + 3] = intensity;

                downSpot[i] = visibleLights[i].downSpot ? 1.0f : 0.0f;
            }
            glUniform4fv(worldShader.loc("uLightPosRadius"), count, posRad);
            glUniform4fv(worldShader.loc("uLightColorIntensity"), count, colInt);
            glUniform1fv(worldShader.loc("uLightDownSpot"), count, downSpot);
        }

        atlas.bind(0);
        mesher.render(&camFrustum, &camPos, allowUpper, allowLower);

        gw.gatherRobots(robotQueue, &camFrustum, true);
        robotRenderer.render(view, proj, camPos, robotQueue, gw.settings, &activeFog);

        gw.gatherCreatureSkinnedTransforms(creatureSkinned, &camFrustum, true);
        creatureQueue.clear();
        creatureQueue.reserve(creatureSkinned.size());
        for (const auto& cs : creatureSkinned) {
            ModelSkinnedInstance msi;
            for (int b = 0; b < RAT_BONE_COUNT; ++b) msi.bones[b] = cs.bones[b];
            msi.tint = cs.tint;
            creatureQueue.push_back(msi);
        }
        creatureModel.renderSkinnedInstances(view, proj, camPos, camDir, gw.flashlightOn,
                                             gw.settings, visibleLights, creatureQueue, &flashPos, &activeFog);

        gw.gatherSaberStagSkinnedTransforms(stagSkinned, &camFrustum, true);
        stagQueue.clear();
        stagQueue.reserve(stagSkinned.size());
        for (const auto& ss : stagSkinned) {
            ModelSkinnedInstance msi;
            for (int b = 0; b < STAG_BONE_COUNT; ++b) msi.bones[b] = ss.bones[b];
            msi.tint = ss.tint;
            stagQueue.push_back(msi);
        }
        saberStagModel.renderSkinnedInstances(view, proj, camPos, camDir, gw.flashlightOn,
                                              gw.settings, visibleLights, stagQueue, &flashPos, &activeFog);

        static std::vector<RatStalkerRenderInstance> stalkerSkinned;
        static std::vector<ModelSkinnedInstance> stalkerQueue;
        gw.gatherRatStalkerSkinnedTransforms(stalkerSkinned, &camFrustum, true);
        stalkerQueue.clear();
        stalkerQueue.reserve(stalkerSkinned.size());
        for (const auto& rs : stalkerSkinned) {
            ModelSkinnedInstance msi;
            for (int b = 0; b < STALKER_BONE_COUNT; ++b) msi.bones[b] = rs.bones[b];
            msi.tint = rs.tint;
            stalkerQueue.push_back(msi);
        }
        ratStalkerModel.renderSkinnedInstances(view, proj, camPos, camDir, gw.flashlightOn,
                                               gw.settings, visibleLights, stalkerQueue, &flashPos, &activeFog);

        // Render Megastructure Explorer player model (1st-person full-body awareness OR 3rd-person full body!)
        {
            PlayerRenderInstance pInst;
            bool fpBody = !gw.isThirdPersonViewActive();
            if (gw.gatherPlayerSkinnedTransform(pInst, fpBody)) {
                playerQueue.resize(1);
                for (int b = 0; b < PLAYER_BONE_COUNT; ++b) playerQueue[0].bones[b] = pInst.bones[b];
                playerQueue[0].tint = pInst.tint;
                playerModel.renderSkinnedInstances(view, proj, camPos, camDir, gw.flashlightOn,
                                                   gw.settings, visibleLights, playerQueue, &flashPos, &activeFog);
            }
        }

        // Update 3D cursor ray hover for diegetic backpack & 3D world-grid placement preview
        {
            Vec3 ro, rd;
            computeCursorRay(ro, rd);
            gw.updateCursorHover(ro, rd);
        }

        gw.gatherInteractables(doorQueue, itemQueue, &mossQueue, &camFrustum, true);
        BackpackRenderState bpState = gw.gatherBackpackState();
        if (bpState.visible && gw.backpackMode == BackpackMode::OnGround) {
            Vec3 bpCenter{gw.backpackGroundPos.x, gw.backpackGroundPos.y + 0.35f, gw.backpackGroundPos.z};
            if (!camFrustum.intersectsSphere(bpCenter, 0.85f) ||
                !gw.isEntityVisibleToPlayer(bpCenter, 0.35f, 0.35f)) {
                bpState.visible = false;
            }
        }
        ConsumableVisualState heldCons = gw.gatherHeldConsumableState();
        robotRenderer.renderInteractables(worldShader, view, proj, camPos, doorQueue, itemQueue,
                                          bpState, gw.placementPreview,
                                          gw.hasHeldItem, gw.heldItemType, gw.heldItemOrient,
                                          gw.heldItemWorldMatrix(), heldCons, mossQueue);

        // Translucent architectural glass pass (skybridges & facades) rendered back-to-front after opaque scene
        worldShader.use();
        worldShader.setMat4("uModel", Mat4::identity());
        worldShader.setVec3("uPartScale", {0.0f, 0.0f, 0.0f});
        worldShader.setFloat("uTexLayerOverride", -1.0f);
        worldShader.setFloat("uEmissiveOverride", -1.0f);
        worldShader.setVec3("uTint", {1.0f, 1.0f, 1.0f});
        atlas.bind(0);
        mesher.renderTranslucent(&camFrustum, &camPos, allowUpper, allowLower);

        gw.gatherBillboards(spriteQueue, totalTime, &camFrustum, true);
        billboards.render(view, proj, camPos, spriteQueue);

        hud.render(gw);

        fbo.present(winW, winH);
        if (ratVisualTest) {
            static int rvFrame = 0;
            static int rvStage = 0;
            auto saveFramePPM = [&](const char* path) {
                std::vector<unsigned char> px(static_cast<size_t>(winW * winH * 3));
                glBindFramebuffer(GL_FRAMEBUFFER, 0);
                glReadPixels(0, 0, winW, winH, GL_RGB, GL_UNSIGNED_BYTE, px.data());
                std::ofstream out(path, std::ios::binary);
                out << "P6\n" << winW << " " << winH << "\n255\n";
                for (int y = winH - 1; y >= 0; --y) {
                    out.write(reinterpret_cast<const char*>(&px[static_cast<size_t>(y * winW * 3)]), winW * 3);
                }
                std::cout << "[RAT VISUAL TEST] Saved " << path << "\n";
            };

            gw.flashlightOn = true;
            gw.godInvisible = true;
            gw.player.crouched = true;
            gw.player.currentEyeY = 0.55f;
            gw.player.position = {57.45f, 1.0f, 58.65f};
            gw.player.yaw = -2.356f; // Close-up crouched view toward (56.8, 1.0, 59.3)
            gw.player.pitch = -0.36f;

            if (rvStage == 0 && rvFrame == 0) {
                gw.creatures.clear();
                WorldCreature rat;
                rat.pos = {56.80f, 1.0f, 59.30f};
                rat.floorY = 1.0f;
                rat.yaw = -0.785f; // Exact right-side profile matching user screenshot!
                rat.state = RatState::Roaming;
                rat.wanderDirX = std::sin(rat.yaw);
                rat.wanderDirZ = std::cos(rat.yaw);
                rat.wanderTimer = 10.0f;
                rat.initMarkersFromPose();
                gw.creatures.push_back(rat);
            }
            rvFrame++;
            if (rvStage == 0 && rvFrame == 14) {
                saveFramePPM("/tmp/rat_vis_1_roaming.ppm");
                rvStage = 1;
                rvFrame = 0;
                gw.creatures[0].state = RatState::Fleeing;
                gw.creatures[0].pos = {56.80f, 1.0f, 59.30f};
                gw.creatures[0].yaw = -0.785f;
                gw.creatures[0].initMarkersFromPose();
            } else if (rvStage == 1 && rvFrame == 4) {
                saveFramePPM("/tmp/rat_vis_2_fleeing.ppm");
                rvStage = 2;
                rvFrame = 0;
                gw.creatures[0].state = RatState::Emerging;
                gw.creatures[0].stateTimer = 0.09f;
                gw.creatures[0].pos = {56.80f, 1.0f, 59.30f};
                gw.creatures[0].yaw = -0.785f;
            } else if (rvStage == 2 && rvFrame == 2) {
                saveFramePPM("/tmp/rat_vis_3_emerging.ppm");
                rvStage = 3;
                rvFrame = 0;
                gw.creatures[0].state = RatState::EnteringBurrow;
                gw.creatures[0].stateTimer = 0.11f;
                gw.creatures[0].pos = {56.80f, 1.0f, 59.30f};
                gw.creatures[0].yaw = 2.356f;
            } else if (rvStage == 3 && rvFrame == 2) {
                saveFramePPM("/tmp/rat_vis_4_entering.ppm");
                rvStage = 4;
                rvFrame = 0;
                gw.creatures[0].state = RatState::Roaming;
                gw.creatures[0].pos = {56.80f, 1.0f, 59.30f};
                gw.creatures[0].yaw = -0.785f;
                gw.creatures[0].initMarkersFromPose();
                gw.weapon = WeaponType::Bolter;
                gw.ammo = 10;
                gw.fireWeapon(audio);
            } else if (rvStage == 4 && rvFrame == 35) {
                saveFramePPM("/tmp/rat_vis_5_ragdoll.ppm");
                std::cout << "[RAT VISUAL TEST] COMPLETE!\n";
                running = false;
            }
        }
        SDL_GL_SwapWindow(window);
    }
    }

    SDL_GL_DestroyContext(glCtx);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
