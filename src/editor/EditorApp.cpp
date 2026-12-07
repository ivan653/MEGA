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

void EditorApp::applyUnrealTheme() {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 5.0f;
    s.FrameRounding = 4.0f;
    s.GrabRounding = 4.0f;
    s.TabRounding = 4.0f;
    s.PopupRounding = 5.0f;
    s.WindowBorderSize = 1.0f;
    s.FrameBorderSize = 1.0f;
    s.FramePadding = ImVec2(7.0f, 4.0f);
    s.ItemSpacing = ImVec2(7.0f, 5.0f);

    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg]        = ImVec4(0.10f, 0.11f, 0.13f, 1.00f);
    c[ImGuiCol_ChildBg]         = ImVec4(0.12f, 0.13f, 0.16f, 1.00f);
    c[ImGuiCol_PopupBg]         = ImVec4(0.11f, 0.12f, 0.15f, 0.98f);
    c[ImGuiCol_Border]          = ImVec4(0.24f, 0.27f, 0.33f, 0.85f);
    c[ImGuiCol_FrameBg]         = ImVec4(0.16f, 0.18f, 0.22f, 1.00f);
    c[ImGuiCol_FrameBgHovered]  = ImVec4(0.22f, 0.26f, 0.33f, 1.00f);
    c[ImGuiCol_FrameBgActive]   = ImVec4(0.26f, 0.34f, 0.46f, 1.00f);
    c[ImGuiCol_TitleBg]         = ImVec4(0.08f, 0.09f, 0.11f, 1.00f);
    c[ImGuiCol_TitleBgActive]   = ImVec4(0.12f, 0.15f, 0.20f, 1.00f);
    c[ImGuiCol_MenuBarBg]       = ImVec4(0.09f, 0.10f, 0.12f, 1.00f);
    c[ImGuiCol_Header]          = ImVec4(0.20f, 0.32f, 0.48f, 0.80f);
    c[ImGuiCol_HeaderHovered]   = ImVec4(0.25f, 0.42f, 0.64f, 0.90f);
    c[ImGuiCol_HeaderActive]    = ImVec4(0.28f, 0.48f, 0.74f, 1.00f);
    c[ImGuiCol_Button]          = ImVec4(0.19f, 0.23f, 0.29f, 1.00f);
    c[ImGuiCol_ButtonHovered]   = ImVec4(0.26f, 0.38f, 0.56f, 1.00f);
    c[ImGuiCol_ButtonActive]    = ImVec4(0.22f, 0.46f, 0.76f, 1.00f);
    c[ImGuiCol_Tab]             = ImVec4(0.13f, 0.15f, 0.19f, 1.00f);
    c[ImGuiCol_TabHovered]      = ImVec4(0.24f, 0.38f, 0.58f, 1.00f);
    c[ImGuiCol_TabSelected]     = ImVec4(0.20f, 0.40f, 0.68f, 1.00f);
    c[ImGuiCol_SliderGrab]      = ImVec4(0.32f, 0.60f, 0.94f, 1.00f);
    c[ImGuiCol_SliderGrabActive]= ImVec4(0.42f, 0.70f, 1.00f, 1.00f);
    c[ImGuiCol_CheckMark]       = ImVec4(0.36f, 0.74f, 1.00f, 1.00f);
}

void EditorApp::refreshTilesetList() {
    discoveredJsonFiles_.clear();
    std::error_code ec;
    std::filesystem::create_directories(tilesetDir_, ec);
    if (!std::filesystem::exists(tilesetDir_, ec)) return;
    for (const auto& entry : std::filesystem::directory_iterator(tilesetDir_, ec)) {
        if (entry.is_regular_file() && entry.path().extension() == ".json") {
            discoveredJsonFiles_.push_back(entry.path().string());
        }
    }
    std::sort(discoveredJsonFiles_.begin(), discoveredJsonFiles_.end());
}

bool EditorApp::saveCurrentTileset(const std::string& path) {
    cfg_.defaultSeed = seed_;
    std::filesystem::path p(path);
    if (p.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(p.parent_path(), ec);
    }
    std::string err;
    if (saveTileSetToJson(path, cfg_, &err)) {
        configPath_ = path;
        unsavedChanges_ = false;
        statusMsg_ = "Saved tileset: " + path;
        refreshTilesetList();
        return true;
    }
    statusMsg_ = "Save failed: " + err;
    return false;
}

bool EditorApp::loadTileset(const std::string& path) {
    std::string err;
    if (loadTileSetFromJson(path, cfg_, &err)) {
        configPath_ = path;
        seed_ = cfg_.defaultSeed;
        unsavedChanges_ = false;
        panels_.setSelectedTileIndex(0);
        statusMsg_ = "Loaded tileset: " + path;
        regenerate();
        return true;
    }
    statusMsg_ = "Load failed: " + err;
    return false;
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

    window_ = SDL_CreateWindow("MEGA // World Generation Engine & Tile Editor",
                               1560, 940,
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
    applyUnrealTheme();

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

    std::error_code ec;
    std::filesystem::create_directories(tilesetDir_, ec);
    if (std::filesystem::exists(configPath_, ec)) {
        loadTileset(configPath_);
    } else {
        cfg_ = createDefaultTileSetConfig();
        seed_ = cfg_.defaultSeed;
        saveCurrentTileset(configPath_);
        regenerate();
    }

    refreshTilesetList();
    view3D_.resetCamera(genOutput_.result.spawnPos);
    return true;
}

void EditorApp::regenerate() {
    genOutput_ = ModularTileGenerator::generate(
        cfg_, seed_, settings_, heightMap_.empty() ? nullptr : &heightMap_);
    view3D_.syncMesh(genOutput_.result.world);
}

void EditorApp::renderMenuBar(bool& needRegen) {
    if (!ImGui::BeginMenuBar()) return;

    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("New Default Tileset")) {
            cfg_ = createDefaultTileSetConfig();
            seed_ = cfg_.defaultSeed;
            unsavedChanges_ = true;
            panels_.setSelectedTileIndex(0);
            needRegen = true;
            statusMsg_ = "Created new default tileset (unsaved).";
        }
        if (ImGui::MenuItem("Open Tileset Browser...", "Ctrl+O")) {
            refreshTilesetList();
            showOpenModal_ = true;
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Save", "Ctrl+S")) {
            saveCurrentTileset(configPath_);
        }
        if (ImGui::MenuItem("Save As...")) {
            saveAsName_ = std::filesystem::path(configPath_).filename().string();
            showSaveAsModal_ = true;
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Export Code-First C++")) {
            cfg_.defaultSeed = seed_;
            std::filesystem::path p(cppExportPath_);
            if (p.has_parent_path()) std::filesystem::create_directories(p.parent_path());
            std::string err;
            if (exportTileSetToCpp(cppExportPath_, cfg_, &err)) {
                statusMsg_ = "Exported C++: " + cppExportPath_;
            } else {
                statusMsg_ = "Export C++ failed: " + err;
            }
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Quit", "Alt+F4")) {
            running_ = false;
        }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Workspace")) {
        if (ImGui::MenuItem("Tile Blueprint Editor", "F1", previewMode_ == PreviewMode::TileEditor)) {
            previewMode_ = PreviewMode::TileEditor;
        }
        if (ImGui::MenuItem("2D World Map & Height Editor", "F2", previewMode_ == PreviewMode::Map2D)) {
            previewMode_ = PreviewMode::Map2D;
        }
        if (ImGui::MenuItem("Fast 3D Preview", "F3", previewMode_ == PreviewMode::Fast3D)) {
            previewMode_ = PreviewMode::Fast3D;
        }
        if (ImGui::MenuItem("Split 2D + 3D View", "F4", previewMode_ == PreviewMode::Split)) {
            previewMode_ = PreviewMode::Split;
        }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Generate")) {
        if (ImGui::MenuItem("Regenerate Preview", "Ctrl+R")) {
            needRegen = true;
        }
        if (ImGui::MenuItem("Randomize Seed")) {
            seed_ = seed_ * 6364136223846793005ULL + 1442695040888963407ULL;
            needRegen = true;
        }
        ImGui::MenuItem("Auto-Regenerate on Edit", nullptr, &autoRegenerate_);
        ImGui::EndMenu();
    }

    // Right-aligned current file badge
    std::string badge = std::filesystem::path(configPath_).filename().string();
    if (unsavedChanges_) badge += " *";
    float bw = ImGui::CalcTextSize(badge.c_str()).x + 18.0f;
    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowWidth() - bw));
    ImGui::TextColored(unsavedChanges_ ? ImVec4(1.0f, 0.78f, 0.35f, 1.0f) : ImVec4(0.65f, 0.78f, 0.92f, 1.0f),
                       "%s", badge.c_str());

    ImGui::EndMenuBar();
}

void EditorApp::renderAssetModals(bool& needRegen) {
    if (showOpenModal_) {
        ImGui::OpenPopup("Tileset Asset Browser");
        showOpenModal_ = false;
    }
    if (ImGui::BeginPopupModal("Tileset Asset Browser", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Directory: %s/", tilesetDir_.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Refresh")) refreshTilesetList();
        ImGui::Separator();

        if (discoveredJsonFiles_.empty()) {
            ImGui::TextDisabled("No .json tilesets found in %s/", tilesetDir_.c_str());
        } else if (ImGui::BeginListBox("##BrowserFiles", ImVec2(440.0f, 220.0f))) {
            for (const auto& f : discoveredJsonFiles_) {
                std::string fname = std::filesystem::path(f).filename().string();
                bool isCur = (f == configPath_);
                if (ImGui::Selectable(fname.c_str(), isCur)) {
                    loadTileset(f);
                    needRegen = true;
                    ImGui::CloseCurrentPopup();
                }
            }
            ImGui::EndListBox();
        }
        if (ImGui::Button("Close", ImVec2(110.0f, 0.0f))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    if (showSaveAsModal_) {
        ImGui::OpenPopup("Save Tileset As");
        showSaveAsModal_ = false;
    }
    if (ImGui::BeginPopupModal("Save Tileset As", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Save inside %s/:", tilesetDir_.c_str());
        char buf[128];
        std::strncpy(buf, saveAsName_.c_str(), sizeof(buf) - 1);
        buf[sizeof(buf) - 1] = '\0';
        ImGui::SetNextItemWidth(320.0f);
        if (ImGui::InputText("##SaveAsFile", buf, sizeof(buf))) {
            saveAsName_ = buf;
        }
        if (ImGui::Button("Save", ImVec2(110.0f, 0.0f))) {
            std::string fn = saveAsName_;
            if (fn.empty()) fn = "custom_tileset.json";
            if (fn.size() < 5 || fn.substr(fn.size() - 5) != ".json") fn += ".json";
            saveCurrentTileset(tilesetDir_ + "/" + fn);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(110.0f, 0.0f))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void EditorApp::renderFrame(float dt) {
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();

    bool needRegen = false;
    ImGuiIO& io = ImGui::GetIO();

    // Global Unreal/Unity keyboard shortcuts
    if (!io.WantTextInput) {
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S)) saveCurrentTileset(configPath_);
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_O)) { refreshTilesetList(); showOpenModal_ = true; }
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_R)) needRegen = true;
        if (ImGui::IsKeyPressed(ImGuiKey_F1)) previewMode_ = PreviewMode::TileEditor;
        if (ImGui::IsKeyPressed(ImGuiKey_F2)) previewMode_ = PreviewMode::Map2D;
        if (ImGui::IsKeyPressed(ImGuiKey_F3)) previewMode_ = PreviewMode::Fast3D;
        if (ImGui::IsKeyPressed(ImGuiKey_F4)) previewMode_ = PreviewMode::Split;
    }

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    ImGuiWindowFlags rootFlags = ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoTitleBar |
                                 ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                 ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::Begin("MEGA WorldGen Root", nullptr, rootFlags);

    renderMenuBar(needRegen);
    renderAssetModals(needRegen);

    // Quick Unreal-style Viewport Mode & Generation Ribbon
    auto modeBtn = [&](const char* label, PreviewMode m) {
        bool active = (previewMode_ == m);
        if (active) ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(42, 108, 192, 255));
        if (ImGui::Button(label)) previewMode_ = m;
        if (active) ImGui::PopStyleColor();
    };
    modeBtn("Tile Editor (F1)", PreviewMode::TileEditor);
    ImGui::SameLine();
    modeBtn("2D Map + Height (F2)", PreviewMode::Map2D);
    ImGui::SameLine();
    modeBtn("Fast 3D (F3)", PreviewMode::Fast3D);
    ImGui::SameLine();
    modeBtn("Split 2D+3D (F4)", PreviewMode::Split);

    ImGui::SameLine(0.0f, 18.0f);
    if (ImGui::Button("Open...")) { refreshTilesetList(); showOpenModal_ = true; }
    ImGui::SameLine();
    if (ImGui::Button(unsavedChanges_ ? "Save *" : "Save")) saveCurrentTileset(configPath_);
    ImGui::SameLine();
    if (ImGui::Button("Save As...")) {
        saveAsName_ = std::filesystem::path(configPath_).filename().string();
        showSaveAsModal_ = true;
    }

    ImGui::SameLine(0.0f, 18.0f);
    ImGui::SetNextItemWidth(120.0f);
    ImGui::InputScalar("Seed", ImGuiDataType_U64, &seed_);
    ImGui::SameLine();
    if (ImGui::Button("Rand")) {
        seed_ = seed_ * 6364136223846793005ULL + 1442695040888963407ULL;
        needRegen = true;
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(95.0f);
    if (ImGui::SliderInt("Tiles", &cfg_.targetTileCount, 4, 128)) {
        unsavedChanges_ = true;
        needRegen = autoRegenerate_;
    }
    ImGui::SameLine();
    if (ImGui::Button("Regenerate")) needRegen = true;
    ImGui::SameLine();
    ImGui::TextDisabled("| %zu tiles | %zu doors | %zu loot | %.2f ms",
                        genOutput_.placedTiles.size(),
                        genOutput_.result.roomDoors.size(),
                        genOutput_.result.lootSurfaces.size(),
                        genOutput_.generationMs);

    ImGui::Separator();

    // Main split: Left Inspector Sidebar + Right Interactive Viewport
    float footerH = 26.0f;
    float contentH = std::max(120.0f, ImGui::GetContentRegionAvail().y - footerH);
    float sidebarW = std::clamp(vp->Size.x * 0.31f, 340.0f, 500.0f);

    ImGui::BeginChild("AuthoringSidebar", ImVec2(sidebarW, contentH), ImGuiChildFlags_Borders);
    if (panels_.renderSidebar(cfg_)) {
        unsavedChanges_ = true;
        if (autoRegenerate_) needRegen = true;
    }
    ImGui::EndChild();

    ImGui::SameLine();

    ImGui::BeginChild("PreviewPane", ImVec2(0.0f, contentH), ImGuiChildFlags_Borders);
    if (previewMode_ == PreviewMode::TileEditor) {
        if (!cfg_.tiles.empty()) {
            int idx = std::clamp(panels_.selectedTileIndex(), 0, static_cast<int>(cfg_.tiles.size()) - 1);
            if (tileEditor_.render(cfg_.tiles[idx], cfg_)) {
                unsavedChanges_ = true;
                if (autoRegenerate_) needRegen = true;
            }
        } else {
            ImGui::TextDisabled("No tiles in tileset. Add a tile in the left Inspector.");
        }
    } else if (previewMode_ == PreviewMode::Map2D) {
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
    running_ = true;
    uint64_t lastTicks = SDL_GetTicksNS();

    while (running_) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            ImGui_ImplSDL3_ProcessEvent(&ev);
            if (ev.type == SDL_EVENT_QUIT) {
                running_ = false;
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
