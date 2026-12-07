#include "editor/EditorApp.hpp"
#include "backends/imgui_impl_opengl3.h"
#include "backends/imgui_impl_sdl3.h"
#include "imgui.h"
#include <epoxy/gl.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>

namespace mega {

EditorApp::~EditorApp() {
    if (imguiInit_) {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
        imguiInit_ = false;
    }
    if (glCtx_) {
        SDL_GL_DestroyContext(glCtx_);
        glCtx_ = nullptr;
    }
    if (window_) {
        SDL_DestroyWindow(window_);
        window_ = nullptr;
    }
    SDL_Quit();
}

bool EditorApp::init(const std::string& initialJsonPath) {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return false;
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);

    window_ = SDL_CreateWindow("MEGA // Code-First World Generation Engine",
                               1520, 920,
                               SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE);
    if (!window_) {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        return false;
    }

    glCtx_ = SDL_GL_CreateContext(window_);
    if (!glCtx_) {
        std::fprintf(stderr, "SDL_GL_CreateContext failed: %s\n", SDL_GetError());
        return false;
    }
    SDL_GL_MakeCurrent(window_, glCtx_);
    SDL_GL_SetSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui::StyleColorsDark();

    ImGui_ImplSDL3_InitForOpenGL(window_, glCtx_);
    ImGui_ImplOpenGL3_Init("#version 330 core");
    imguiInit_ = true;

    if (!view3D_.init()) {
        std::fprintf(stderr, "Preview3DView::init failed\n");
        return false;
    }

    if (!initialJsonPath.empty()) {
        configPath_ = initialJsonPath;
    }

    std::string err;
    if (std::filesystem::exists(configPath_) && loadTileSetFromJson(configPath_, cfg_, &err)) {
        seed_ = cfg_.defaultSeed;
        statusMsg_ = "Loaded " + configPath_;
    } else {
        cfg_ = createDefaultTileSetConfig();
        seed_ = cfg_.defaultSeed;
        statusMsg_ = "Loaded built-in code-first default tileset.";
    }

    regenerate();
    view3D_.resetCamera(genOutput_.result.spawnPos);
    return true;
}

void EditorApp::regenerate() {
    genOutput_ = ModularTileGenerator::generate(
        cfg_, seed_, settings_, heightMap_.empty() ? nullptr : &heightMap_);
    view3D_.syncMesh(genOutput_.result.world);
}

void EditorApp::renderFrame(float dt) {
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    ImGuiWindowFlags rootFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                                 ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::Begin("MEGA WorldGen Root", nullptr, rootFlags);

    // Top control bar
    bool needRegen = false;
    int modeInt = static_cast<int>(previewMode_);
    ImGui::Text("View:");
    ImGui::SameLine();
    ImGui::RadioButton("2D Map (Height Edit)", &modeInt, 0);
    ImGui::SameLine();
    ImGui::RadioButton("Fast 3D", &modeInt, 1);
    ImGui::SameLine();
    ImGui::RadioButton("Split 2D+3D", &modeInt, 2);
    previewMode_ = static_cast<PreviewMode>(modeInt);

    ImGui::SameLine(0.0f, 18.0f);
    ImGui::SetNextItemWidth(130.0f);
    ImGui::InputScalar("Seed", ImGuiDataType_U64, &seed_);
    ImGui::SameLine();
    if (ImGui::Button("Rand Seed")) {
        seed_ = seed_ * 6364136223846793005ULL + 1442695040888963407ULL;
        needRegen = true;
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(100.0f);
    if (ImGui::SliderInt("Tiles", &cfg_.targetTileCount, 4, 128)) {
        needRegen = autoRegenerate_;
    }
    ImGui::SameLine();
    if (ImGui::Button("Regenerate")) {
        needRegen = true;
    }
    ImGui::SameLine();
    ImGui::Checkbox("Auto-Regen", &autoRegenerate_);

    // File & Code-First Export bar
    char pathBuf[256];
    std::strncpy(pathBuf, configPath_.c_str(), sizeof(pathBuf) - 1);
    pathBuf[sizeof(pathBuf) - 1] = '\0';
    ImGui::SetNextItemWidth(340.0f);
    if (ImGui::InputText("JSON Path", pathBuf, sizeof(pathBuf))) {
        configPath_ = pathBuf;
    }
    ImGui::SameLine();
    if (ImGui::Button("Load JSON")) {
        std::string err;
        if (loadTileSetFromJson(configPath_, cfg_, &err)) {
            seed_ = cfg_.defaultSeed;
            statusMsg_ = "Loaded JSON: " + configPath_;
            needRegen = true;
        } else {
            statusMsg_ = "Load failed: " + err;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Save JSON")) {
        cfg_.defaultSeed = seed_;
        std::filesystem::path p(configPath_);
        if (p.has_parent_path()) std::filesystem::create_directories(p.parent_path());
        std::string err;
        if (saveTileSetToJson(configPath_, cfg_, &err)) {
            statusMsg_ = "Saved JSON: " + configPath_;
        } else {
            statusMsg_ = "Save failed: " + err;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Export C++")) {
        cfg_.defaultSeed = seed_;
        std::filesystem::path p(cppExportPath_);
        if (p.has_parent_path()) std::filesystem::create_directories(p.parent_path());
        std::string err;
        if (exportTileSetToCpp(cppExportPath_, cfg_, &err)) {
            statusMsg_ = "Exported Code-First C++: " + cppExportPath_;
        } else {
            statusMsg_ = "Export C++ failed: " + err;
        }
    }
    ImGui::SameLine();
    ImGui::TextDisabled("| Placed: %zu | Doors: %zu | Loot: %zu | %.2f ms",
                        genOutput_.placedTiles.size(),
                        genOutput_.result.roomDoors.size(),
                        genOutput_.result.lootSurfaces.size(),
                        genOutput_.generationMs);

    ImGui::Separator();

    // Main split: Left authoring sidebar + Right visual preview
    float footerH = 26.0f;
    float contentH = std::max(120.0f, ImGui::GetContentRegionAvail().y - footerH);
    float sidebarW = std::clamp(vp->Size.x * 0.34f, 360.0f, 540.0f);

    ImGui::BeginChild("AuthoringSidebar", ImVec2(sidebarW, contentH), ImGuiChildFlags_Borders);
    if (panels_.renderSidebar(cfg_) && autoRegenerate_) {
        needRegen = true;
    }
    ImGui::EndChild();

    ImGui::SameLine();

    ImGui::BeginChild("PreviewPane", ImVec2(0.0f, contentH), ImGuiChildFlags_Borders);
    if (previewMode_ == PreviewMode::Map2D) {
        if (view2D_.render(genOutput_, heightMap_, selectedTileInstance_)) {
            needRegen = true;
        }
    } else if (previewMode_ == PreviewMode::Fast3D) {
        view3D_.render(genOutput_, dt);
    } else {
        float halfH = std::max(80.0f, ImGui::GetContentRegionAvail().y * 0.5f - 4.0f);
        ImGui::BeginChild("Split2D", ImVec2(0.0f, halfH), ImGuiChildFlags_None);
        if (view2D_.render(genOutput_, heightMap_, selectedTileInstance_)) {
            needRegen = true;
        }
        ImGui::EndChild();
        ImGui::Separator();
        ImGui::BeginChild("Split3D", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
        view3D_.render(genOutput_, dt);
        ImGui::EndChild();
    }
    ImGui::EndChild();

    if (needRegen) {
        regenerate();
    }

    // Bottom status & validation bar
    auto errs = validateTileSetConfig(cfg_);
    if (!errs.empty()) {
        ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.35f, 1.0f), "Validation (%zu): %s",
                           errs.size(), errs.front().c_str());
    } else {
        ImGui::TextColored(ImVec4(0.55f, 0.90f, 0.65f, 1.0f), "OK | %s", statusMsg_.c_str());
    }

    ImGui::End();

    ImGui::Render();
    int dw = 0, dh = 0;
    SDL_GetWindowSizeInPixels(window_, &dw, &dh);
    glViewport(0, 0, dw, dh);
    glClearColor(0.06f, 0.07f, 0.09f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    SDL_GL_SwapWindow(window_);
}

int EditorApp::run() {
    bool running = true;
    uint64_t lastTicks = SDL_GetTicksNS();

    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            ImGui_ImplSDL3_ProcessEvent(&ev);
            if (ev.type == SDL_EVENT_QUIT) {
                running = false;
            }
        }

        uint64_t now = SDL_GetTicksNS();
        float dt = std::clamp(static_cast<float>(now - lastTicks) * 1e-9f, 0.0001f, 0.1f);
        lastTicks = now;

        renderFrame(dt);
    }
    return 0;
}

} // namespace mega
