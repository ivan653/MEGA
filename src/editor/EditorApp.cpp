#include "editor/EditorApp.hpp"
#include "backends/imgui_impl_opengl3.h"
#include "backends/imgui_impl_sdl3.h"
#include "imgui.h"
#include <epoxy/gl.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <sstream>

namespace mega {

using namespace editor;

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

void EditorApp::setupEventSubscriptions() {
    bus_.subscribe<ToastEvent>([this](const ToastEvent& ev) {
        toasts_.push(ev.kind, ev.message, ev.durationSec);
    });
    bus_.subscribe<LogMessageEvent>([this](const LogMessageEvent& ev) {
        console_.addLog(ev.severity, ev.category, ev.message);
    });
    bus_.subscribe<FocusObjectEvent>([this](const FocusObjectEvent& ev) {
        if (ev.hasBounds) {
            tileViewport_.focusBounds(ev.bounds);
        }
    });
    bus_.subscribe<TileMutatedEvent>([this](const TileMutatedEvent& ev) {
        tileViewport_.markTileDirty();
        refreshDiagnostics();
        if (ev.requestRegenerate && autoRegenerate_) {
            pendingRegen_ = true;
        }
    });

    console_.setCommandHandler([this](const std::string& line) {
        handleConsoleCommand(line);
    });
}

void EditorApp::handleConsoleCommand(const std::string& cmdLine) {
    std::istringstream iss(cmdLine);
    std::string cmd;
    iss >> cmd;
    if (cmd == "help") {
        console_.addLog(LogSeverity::Info, "Cmd", "Commands: help, save, regen, seed <u64>, scan, undo, redo, clear");
    } else if (cmd == "save") {
        saveCurrentTileset(configPath_);
    } else if (cmd == "regen") {
        regenerate();
        console_.addLog(LogSeverity::Info, "Gen", "Regenerated world preview.");
    } else if (cmd == "seed") {
        uint64_t s = 0;
        if (iss >> s) {
            seed_ = s;
            regenerate();
            console_.addLog(LogSeverity::Info, "Gen", "Seed set to " + std::to_string(seed_));
        } else {
            console_.addLog(LogSeverity::Warn, "Cmd", "Usage: seed <u64>");
        }
    } else if (cmd == "scan") {
        assetDb_.scan();
        console_.addLog(LogSeverity::Info, "Assets", "Indexed " + std::to_string(assetDb_.entries().size()) + " asset entries.");
    } else if (cmd == "undo") {
        if (!commands_.undo()) console_.addLog(LogSeverity::Warn, "Edit", "Nothing to undo.");
    } else if (cmd == "redo") {
        if (!commands_.redo()) console_.addLog(LogSeverity::Warn, "Edit", "Nothing to redo.");
    } else {
        console_.addLog(LogSeverity::Warn, "Cmd", "Unknown command: " + cmd + " (type 'help')");
    }
}

bool EditorApp::saveCurrentTileset(const std::string& path) {
    cfg_.defaultSeed = seed_;
    std::filesystem::path p(path);
    std::string err;
    if (saveTileSetAtomically(path, cfg_, &err)) {
        configPath_ = path;
        commands_.markSaved();
        assetDb_.scan();
        bus_.publish(ToastEvent{ToastKind::Success, "Saved: " + p.filename().string(), 2.2f});
        bus_.publish(LogMessageEvent{LogSeverity::Info, "IO", "Saved tileset to " + path});
        return true;
    }
    bus_.publish(ToastEvent{ToastKind::Error, "Save failed: " + err, 3.0f});
    bus_.publish(LogMessageEvent{LogSeverity::Error, "IO", "Save failed: " + err});
    return false;
}

bool EditorApp::applyCurrentTilesetToGame() {
    cfg_.defaultSeed = seed_;
    auto cfgPaths = discoverGameConfigPaths(projectRoot_);
    auto res = applyTilesetToGame(cfg_, configPath_, cfgPaths);
    if (!res.ok) {
        bus_.publish(ToastEvent{ToastKind::Error, "Apply failed: " + res.error, 3.5f});
        bus_.publish(LogMessageEvent{LogSeverity::Error, "GameSync", "Apply to Game failed: " + res.error});
        return false;
    }
    configPath_ = res.canonicalTilesetPath;
    commands_.markSaved();
    assetDb_.scan();

    std::string modeLabel = res.isInfiniteMacro
        ? ("Infinite " + cfg_.regionGeneratorId)
        : "Finite FlowGraph";
    std::string msg = "Applied (" + modeLabel + ") -> " +
                      std::to_string(res.updatedConfigs.size()) + " mega.cfg";
    bus_.publish(ToastEvent{ToastKind::Success, msg, 2.8f});
    for (const auto& c : res.updatedConfigs) {
        bus_.publish(LogMessageEvent{LogSeverity::Info, "GameSync",
            "Synced world_gen_config = " + res.canonicalTilesetPath + " in " + c + " [" + modeLabel + "]"});
    }
    return true;
}

void EditorApp::resetGameToBuiltIn() {
    auto cfgPaths = discoverGameConfigPaths(projectRoot_);
    auto res = resetGameToBuiltInBiomes(cfgPaths);
    if (res.ok) {
        bus_.publish(ToastEvent{ToastKind::Info,
            "Reset " + std::to_string(res.updatedConfigs.size()) + " mega.cfg to built-in biomes.", 2.4f});
        for (const auto& c : res.updatedConfigs) {
            bus_.publish(LogMessageEvent{LogSeverity::Info, "GameSync",
                "Cleared world_gen_config in " + c});
        }
    } else {
        bus_.publish(ToastEvent{ToastKind::Error, "Reset failed: " + res.error, 3.0f});
    }
}

bool EditorApp::loadTileset(const std::string& path) {
    std::string err;
    if (loadTileSetFromJson(path, cfg_, &err)) {
        configPath_ = path;
        seed_ = cfg_.defaultSeed;
        selectedTileIndex_ = 0;
        selection_.clear();
        commands_.clear();
        commands_.markSaved();
        tileViewport_.markTileDirty();
        regenerate();
        refreshDiagnostics();
        bus_.publish(ToastEvent{ToastKind::Success, "Loaded: " + std::filesystem::path(path).filename().string(), 2.2f});
        bus_.publish(LogMessageEvent{LogSeverity::Info, "IO", "Loaded tileset from " + path});
        return true;
    }
    bus_.publish(ToastEvent{ToastKind::Error, "Load failed: " + err, 3.0f});
    bus_.publish(LogMessageEvent{LogSeverity::Error, "IO", "Load failed: " + err});
    return false;
}

void EditorApp::importBlueprintIntoTile(const std::string& path) {
    TileTypeDef imported;
    std::string err;
    if (!importBlueprintJsonToTile(path, imported, &err)) {
        bus_.publish(ToastEvent{ToastKind::Error, "Blueprint import failed: " + err, 3.0f});
        return;
    }
    TileSetConfig before = cfg_;
    cfg_.tiles.push_back(imported);
    int newIdx = static_cast<int>(cfg_.tiles.size()) - 1;
    TileSetConfig after = cfg_;
    commands_.pushApplied(std::make_unique<SnapshotCommand<TileSetConfig>>(
        "Import Blueprint " + imported.id, &cfg_, std::move(before), std::move(after),
        [this]() { bus_.publish(TileMutatedEvent{true}); }));
    selectedTileIndex_ = newIdx;
    selection_.clear();
    tileViewport_.markTileDirty();
    refreshDiagnostics();
    bus_.publish(ToastEvent{ToastKind::Success, "Imported blueprint as tile '" + imported.id + "'", 2.5f});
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

    window_ = SDL_CreateWindow("MEGA Editor // Engine Tooling & World Authoring",
                               1600, 960,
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
    applyEditorTheme(window_);

    ImGui_ImplSDL3_InitForOpenGL(window_, glCtx_);
    ImGui_ImplOpenGL3_Init("#version 330 core");
    imguiInit_ = true;

    setupEventSubscriptions();

    if (!view3D_.init() || !tileViewport_.init()) {
        std::fprintf(stderr, "3D Viewport init failed\n");
        return false;
    }
    thumbnails_.init();

    projectRoot_ = resolveProjectRoot();
    tilesetDir_ = resolveCanonicalTilesetDir(projectRoot_);
    cppExportPath_ = (projectRoot_ / "assets" / "world_gen" / "exported_tileset.cpp").lexically_normal().string();

    assetDb_.setRoots({
        (projectRoot_ / "assets").lexically_normal().string(),
        (projectRoot_ / "docs" / "blueprints").lexically_normal().string()
    });
    assetDb_.scan();
    placePalette_.syncModels(assetDb_);
    console_.addLog(LogSeverity::Info, "Editor",
                    "Initialized MEGA Editor (" + std::to_string(assetDb_.entries().size()) +
                    " indexed assets, root=" + projectRoot_.string() + ").");

    std::error_code ec;
    std::filesystem::create_directories(tilesetDir_, ec);

    // Create starter presets ONLY if they don't already exist on disk (never overwrite user files!)
    std::string utilMacroPath = tilesetDir_ + "/utility_complex_macro.json";
    if (!std::filesystem::exists(utilMacroPath, ec)) {
        TileSetConfig macroCfg = createUtilityComplexTileSetConfig();
        macroCfg.name = "MEGA Utility Complex (Infinite In-Game)";
        macroCfg.regionGeneratorId = "utility_macro";
        macroCfg.flowGraph.enabled = false;
        saveTileSetAtomically(utilMacroPath, macroCfg);
    }
    std::string utilStarterPath = tilesetDir_ + "/utility_complex_tileset.json";
    if (!std::filesystem::exists(utilStarterPath, ec)) {
        saveTileSetAtomically(utilStarterPath, createUtilityComplexTileSetConfig());
    }
    std::string sewerPath = tilesetDir_ + "/sewer_tileset.json";
    if (!std::filesystem::exists(sewerPath, ec)) {
        saveTileSetAtomically(sewerPath, createSewerTileSetConfig());
    }
    assetDb_.scan();

    if (!initialJsonPath.empty()) {
        configPath_ = initialJsonPath;
    } else if (std::string activeGameCfg = findActiveWorldGenConfig(projectRoot_); !activeGameCfg.empty()) {
        configPath_ = activeGameCfg;
        console_.addLog(LogSeverity::Info, "GameSync",
                        "Loaded active world_gen_config from mega.cfg: " + configPath_);
    } else {
        configPath_ = utilMacroPath;
    }

    if (std::filesystem::exists(configPath_, ec)) {
        loadTileset(configPath_);
    } else {
        cfg_ = createUtilityComplexTileSetConfig();
        cfg_.name = "MEGA Utility Complex (Infinite In-Game)";
        cfg_.regionGeneratorId = "utility_macro";
        cfg_.flowGraph.enabled = false;
        seed_ = cfg_.defaultSeed;
        saveCurrentTileset(configPath_);
        regenerate();
        refreshDiagnostics();
    }

    view3D_.resetCamera(genOutput_.result.spawnPos);
    return true;
}

void EditorApp::regenerate() {
    genOutput_ = ModularTileGenerator::generate(
        cfg_, seed_, settings_, heightMap_.empty() ? nullptr : &heightMap_);
    view3D_.syncMesh(genOutput_.result.world);
    pendingRegen_ = false;
}

void EditorApp::refreshDiagnostics() {
    diagnostics_ = validateTileSetDiagnostics(cfg_);
    if (!cfg_.tiles.empty()) {
        int idx = std::clamp(selectedTileIndex_, 0, static_cast<int>(cfg_.tiles.size()) - 1);
        auto tileDiags = validateTileArchitecture(cfg_.tiles[idx]);
        diagnostics_.insert(diagnostics_.end(), tileDiags.begin(), tileDiags.end());
    }
}

std::vector<PaletteCommand> EditorApp::buildPaletteCommands() {
    std::vector<PaletteCommand> cmds;
    cmds.push_back({"Save Tileset", "File", "Ctrl+S", [this]() { saveCurrentTileset(configPath_); }});
    cmds.push_back({"Apply Tileset to Game (mega.cfg)", "File", "", [this]() { applyCurrentTilesetToGame(); }});
    cmds.push_back({"Reset Game to Built-in Biomes", "File", "", [this]() { resetGameToBuiltIn(); }});
    cmds.push_back({"Save Tileset As...", "File", "", [this]() {
        saveAsName_ = std::filesystem::path(configPath_).filename().string();
        showSaveAsModal_ = true;
    }});
    cmds.push_back({"Undo", "Edit", "Ctrl+Z", [this]() { commands_.undo(); }});
    cmds.push_back({"Redo", "Edit", "Ctrl+Shift+Z", [this]() { commands_.redo(); }});
    cmds.push_back({"Mirror Selection X", "Tile", "Shift+X", [this]() {
        if (cfg_.tiles.empty() || selection_.empty()) return;
        int idx = std::clamp(selectedTileIndex_, 0, static_cast<int>(cfg_.tiles.size()) - 1);
        if (tileViewport_.mirrorSelected(cfg_.tiles[idx], selection_, editor::MirrorAxis::X, commands_, bus_)) {
            refreshDiagnostics();
            if (autoRegenerate_) pendingRegen_ = true;
        }
    }});
    cmds.push_back({"Mirror Selection Z", "Tile", "Shift+Z", [this]() {
        if (cfg_.tiles.empty() || selection_.empty()) return;
        int idx = std::clamp(selectedTileIndex_, 0, static_cast<int>(cfg_.tiles.size()) - 1);
        if (tileViewport_.mirrorSelected(cfg_.tiles[idx], selection_, editor::MirrorAxis::Z, commands_, bus_)) {
            refreshDiagnostics();
            if (autoRegenerate_) pendingRegen_ = true;
        }
    }});
    cmds.push_back({"Drop Selection to Support", "Tile", "End", [this]() {
        if (cfg_.tiles.empty() || selection_.empty()) return;
        int idx = std::clamp(selectedTileIndex_, 0, static_cast<int>(cfg_.tiles.size()) - 1);
        if (tileViewport_.dropSelectedToSupport(cfg_.tiles[idx], selection_, commands_, bus_)) {
            refreshDiagnostics();
            if (autoRegenerate_) pendingRegen_ = true;
        }
    }});
    cmds.push_back({"Snap Selection to Nearest Wall", "Tile", "Shift+W", [this]() {
        if (cfg_.tiles.empty() || selection_.empty()) return;
        int idx = std::clamp(selectedTileIndex_, 0, static_cast<int>(cfg_.tiles.size()) - 1);
        if (tileViewport_.alignSelectedToNearestWall(cfg_.tiles[idx], selection_, commands_, bus_)) {
            refreshDiagnostics();
            if (autoRegenerate_) pendingRegen_ = true;
        }
    }});
    cmds.push_back({"Toggle Clearance & Scale Overlay", "View", "", [this]() {
        tileViewport_.toggleClearanceAndScale();
        bus_.publish(editor::ToastEvent{editor::ToastKind::Info,
            tileViewport_.showClearanceAndScale() ? "Clearance & Scale Overlay: ON" : "Clearance & Scale Overlay: OFF", 1.5f});
    }});
    cmds.push_back({"Regenerate World Preview", "Generate", "Ctrl+R", [this]() { regenerate(); }});
    cmds.push_back({"Workspace: Tile Editor", "Workspace", "F1", [this]() { layout_.applyPreset(WorkspaceMode::TileEditor); }});
    cmds.push_back({"Workspace: 2D Map + Height", "Workspace", "F2", [this]() { layout_.applyPreset(WorkspaceMode::Map2D); }});
    cmds.push_back({"Workspace: 3D World Preview", "Workspace", "F3", [this]() { layout_.applyPreset(WorkspaceMode::World3D); }});
    cmds.push_back({"Workspace: Split 2D+3D", "Workspace", "F4", [this]() { layout_.applyPreset(WorkspaceMode::Split2D3D); }});
    cmds.push_back({"Refresh Asset Database", "Assets", "", [this]() { assetDb_.scan(); }});

    for (const auto& e : assetDb_.entries()) {
        if (e.isDirectory) continue;
        if (e.type == AssetType::TilesetJson) {
            std::string full = e.fullPath;
            cmds.push_back({"Open " + e.relPath, "Tileset", "", [this, full]() { loadTileset(full); }});
        } else if (e.type == AssetType::BlueprintJson) {
            std::string full = e.fullPath;
            cmds.push_back({"Import " + e.relPath, "Blueprint", "", [this, full]() { importBlueprintIntoTile(full); }});
        }
    }
    return cmds;
}

void EditorApp::handleGlobalShortcuts(bool& needRegen) {
    ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput) return;

    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_P)) {
        commandPalette_.open();
    }
    if (io.KeyCtrl && !io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z)) {
        if (commands_.undo()) {
            bus_.publish(ToastEvent{ToastKind::Info, "Undo", 1.2f});
        }
    }
    if ((io.KeyCtrl && io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z)) ||
        (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Y))) {
        if (commands_.redo()) {
            bus_.publish(ToastEvent{ToastKind::Info, "Redo", 1.2f});
        }
    }
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D) && !cfg_.tiles.empty() && !selection_.empty()) {
        int idx = std::clamp(selectedTileIndex_, 0, static_cast<int>(cfg_.tiles.size()) - 1);
        if (tileViewport_.duplicateSelection(cfg_.tiles[idx], selection_, commands_, bus_)) {
            refreshDiagnostics();
            if (autoRegenerate_) needRegen = true;
        }
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Delete) && !cfg_.tiles.empty() && !selection_.empty()) {
        int idx = std::clamp(selectedTileIndex_, 0, static_cast<int>(cfg_.tiles.size()) - 1);
        if (tileViewport_.deleteSelection(cfg_.tiles[idx], selection_, commands_, bus_)) {
            refreshDiagnostics();
            if (autoRegenerate_) needRegen = true;
        }
    }
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S)) {
        saveCurrentTileset(configPath_);
    }
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_R)) {
        needRegen = true;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_F1)) layout_.mode = WorkspaceMode::TileEditor;
    if (ImGui::IsKeyPressed(ImGuiKey_F2)) layout_.mode = WorkspaceMode::Biome;
    if (ImGui::IsKeyPressed(ImGuiKey_F3)) layout_.mode = WorkspaceMode::Map2D;
    if (ImGui::IsKeyPressed(ImGuiKey_F4)) layout_.mode = WorkspaceMode::World3D;
    if (ImGui::IsKeyPressed(ImGuiKey_F5)) layout_.mode = WorkspaceMode::Split2D3D;
}

void EditorApp::renderMenuBar(bool& needRegen) {
    if (!ImGui::BeginMenuBar()) return;

    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("Edit In-Game UtilityComplex (utility_macro)")) {
            TileSetConfig before = cfg_;
            cfg_ = createUtilityComplexTileSetConfig();
            cfg_.name = "MEGA Utility Complex (In-Game Generator)";
            cfg_.regionGeneratorId = "utility_macro";
            cfg_.flowGraph.enabled = false;
            configPath_ = tilesetDir_ + "/utility_complex_macro.json";
            seed_ = cfg_.defaultSeed;
            commands_.pushApplied(std::make_unique<SnapshotCommand<TileSetConfig>>(
                "Edit In-Game UtilityComplex", &cfg_, std::move(before), cfg_,
                [this]() { bus_.publish(TileMutatedEvent{true}); }));
            selectedTileIndex_ = 0;
            selection_.clear();
            tileViewport_.markTileDirty();
            needRegen = true;
            bus_.publish(ToastEvent{ToastKind::Success, "Attached to In-Game UtilityComplex (edits apply to real rooms!).", 2.6f});
        }
        ImGui::Separator();
        if (ImGui::MenuItem("New Utility Complex (Flow Graph)")) {
            TileSetConfig before = cfg_;
            cfg_ = createUtilityComplexTileSetConfig();
            configPath_ = tilesetDir_ + "/utility_complex_tileset.json";
            seed_ = cfg_.defaultSeed;
            commands_.pushApplied(std::make_unique<SnapshotCommand<TileSetConfig>>(
                "Load UtilityComplex FlowGraph", &cfg_, std::move(before), cfg_,
                [this]() { bus_.publish(TileMutatedEvent{true}); }));
            selectedTileIndex_ = 0;
            selection_.clear();
            tileViewport_.markTileDirty();
            needRegen = true;
            bus_.publish(ToastEvent{ToastKind::Success, "Loaded UtilityComplex Flow Graph.", 2.2f});
        }
        if (ImGui::MenuItem("New Corrosion Sewers (Flow Graph)")) {
            TileSetConfig before = cfg_;
            cfg_ = createSewerTileSetConfig();
            configPath_ = tilesetDir_ + "/sewer_tileset.json";
            seed_ = cfg_.defaultSeed;
            commands_.pushApplied(std::make_unique<SnapshotCommand<TileSetConfig>>(
                "Load CorrosionSewers FlowGraph", &cfg_, std::move(before), cfg_,
                [this]() { bus_.publish(TileMutatedEvent{true}); }));
            selectedTileIndex_ = 0;
            selection_.clear();
            tileViewport_.markTileDirty();
            needRegen = true;
            bus_.publish(ToastEvent{ToastKind::Success, "Loaded CorrosionSewers Flow Graph.", 2.2f});
        }
        if (ImGui::MenuItem("New Blank Flow Graph Biome")) {
            TileSetConfig before = cfg_;
            cfg_ = TileSetConfig{};
            cfg_.name = "Custom Biome";
            cfg_.flowGraph.enabled = true;
            cfg_.flowGraph.spineLength = 8;
            TileTypeDef starter;
            starter.id = "starter_room"; starter.name = "Starter Room";
            starter.category = TileCategory::Junction;
            starter.width = 6; starter.depth = 6;
            starter.baseFloorY = 1; starter.baseCeilingY = 5;
            starter.ports.push_back({PortSide::East, 2, 0, 0, 2, 3, "corridor_3m", false});
            starter.variants.push_back(TileVariantDef{});
            cfg_.tiles.push_back(std::move(starter));
            cfg_.rootTileId = "starter_room";
            configPath_ = tilesetDir_ + "/custom_biome.json";
            commands_.pushApplied(std::make_unique<SnapshotCommand<TileSetConfig>>(
                "New Blank Biome", &cfg_, std::move(before), cfg_,
                [this]() { bus_.publish(TileMutatedEvent{true}); }));
            selectedTileIndex_ = 0;
            selection_.clear();
            tileViewport_.markTileDirty();
            needRegen = true;
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Save", "Ctrl+S")) saveCurrentTileset(configPath_);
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
                bus_.publish(ToastEvent{ToastKind::Success, "Exported C++: " + cppExportPath_, 2.5f});
            } else {
                bus_.publish(ToastEvent{ToastKind::Error, "Export failed: " + err, 3.0f});
            }
        }
        if (ImGui::MenuItem("Apply Tileset to Game (mega.cfg)")) {
            applyCurrentTilesetToGame();
        }
        if (ImGui::MenuItem("Reset Game to Built-in Biomes")) {
            resetGameToBuiltIn();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Quit", "Alt+F4")) {
            if (commands_.isDirty()) showQuitConfirm_ = true;
            else running_ = false;
        }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Edit")) {
        std::string undoTxt = commands_.canUndo() ? (std::string("Undo ") + commands_.undoLabel()) : "Undo";
        std::string redoTxt = commands_.canRedo() ? (std::string("Redo ") + commands_.redoLabel()) : "Redo";
        if (ImGui::MenuItem(undoTxt.c_str(), "Ctrl+Z", false, commands_.canUndo())) commands_.undo();
        if (ImGui::MenuItem(redoTxt.c_str(), "Ctrl+Shift+Z", false, commands_.canRedo())) commands_.redo();
        ImGui::Separator();
        bool hasTileAndSel = (!cfg_.tiles.empty() && !selection_.empty());
        if (ImGui::MenuItem("Duplicate Selection", "Ctrl+D", false, hasTileAndSel)) {
            int idx = std::clamp(selectedTileIndex_, 0, static_cast<int>(cfg_.tiles.size()) - 1);
            if (tileViewport_.duplicateSelection(cfg_.tiles[idx], selection_, commands_, bus_)) {
                refreshDiagnostics();
                if (autoRegenerate_) needRegen = true;
            }
        }
        if (ImGui::MenuItem("Delete Selection", "Del", false, hasTileAndSel)) {
            int idx = std::clamp(selectedTileIndex_, 0, static_cast<int>(cfg_.tiles.size()) - 1);
            if (tileViewport_.deleteSelection(cfg_.tiles[idx], selection_, commands_, bus_)) {
                refreshDiagnostics();
                if (autoRegenerate_) needRegen = true;
            }
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Command Palette...", "Ctrl+P")) commandPalette_.open();
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Workspace")) {
        if (ImGui::MenuItem("Tile Editor", "F1", layout_.mode == WorkspaceMode::TileEditor)) layout_.applyPreset(WorkspaceMode::TileEditor);
        if (ImGui::MenuItem("2D World Map", "F2", layout_.mode == WorkspaceMode::Map2D)) layout_.applyPreset(WorkspaceMode::Map2D);
        if (ImGui::MenuItem("3D World Preview", "F3", layout_.mode == WorkspaceMode::World3D)) layout_.applyPreset(WorkspaceMode::World3D);
        if (ImGui::MenuItem("Split 2D + 3D", "F4", layout_.mode == WorkspaceMode::Split2D3D)) layout_.applyPreset(WorkspaceMode::Split2D3D);
        ImGui::Separator();
        ImGui::MenuItem("Outliner Panel", nullptr, &layout_.showLeft);
        ImGui::MenuItem("Inspector Panel", nullptr, &layout_.showRight);
        ImGui::MenuItem("Bottom Drawer", nullptr, &layout_.showBottom);
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Generate")) {
        if (ImGui::MenuItem("Regenerate Preview", "Ctrl+R")) needRegen = true;
        if (ImGui::MenuItem("Randomize Seed")) {
            seed_ = seed_ * 6364136223846793005ULL + 1442695040888963407ULL;
            needRegen = true;
        }
        ImGui::MenuItem("Auto-Regenerate on Edit", nullptr, &autoRegenerate_);
        ImGui::EndMenu();
    }

    // Right-aligned dirty document badge
    std::string badge = std::filesystem::path(configPath_).filename().string();
    if (commands_.isDirty()) badge += " *";
    float bw = ImGui::CalcTextSize(badge.c_str()).x + 18.0f;
    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowWidth() - bw));
    ImGui::TextColored(commands_.isDirty() ? ImVec4(0.96f, 0.68f, 0.16f, 1.0f) : ImVec4(0.65f, 0.78f, 0.92f, 1.0f),
                       "%s", badge.c_str());

    ImGui::EndMenuBar();
}

void EditorApp::renderToolbar(bool& needRegen) {
    auto modeBtn = [&](const char* label, WorkspaceMode m) {
        bool active = (layout_.mode == m);
        if (active) ImGui::PushStyleColor(ImGuiCol_Button, ThemeColors::Accent);
        if (ImGui::Button(label)) layout_.mode = m;
        if (active) ImGui::PopStyleColor();
    };
    modeBtn("1. Rooms (F1)", WorkspaceMode::TileEditor);
    ImGui::SameLine(0.0f, 3.0f);
    modeBtn("2. Flow Graph (F2)", WorkspaceMode::Biome);
    ImGui::SameLine(0.0f, 3.0f);
    modeBtn("3. 2D Map (F3)", WorkspaceMode::Map2D);
    ImGui::SameLine(0.0f, 3.0f);
    modeBtn("4. 3D World (F4)", WorkspaceMode::World3D);
    ImGui::SameLine(0.0f, 3.0f);
    modeBtn("Split", WorkspaceMode::Split2D3D);

    ImGui::SameLine(0.0f, 14.0f);
    ImGui::BeginDisabled(!commands_.canUndo());
    if (ImGui::Button("Undo")) commands_.undo();
    if (commands_.canUndo() && ImGui::IsItemHovered()) ImGui::SetTooltip("Undo %s (Ctrl+Z)", commands_.undoLabel());
    ImGui::EndDisabled();
    ImGui::SameLine(0.0f, 3.0f);
    ImGui::BeginDisabled(!commands_.canRedo());
    if (ImGui::Button("Redo")) commands_.redo();
    if (commands_.canRedo() && ImGui::IsItemHovered()) ImGui::SetTooltip("Redo %s (Ctrl+Shift+Z)", commands_.redoLabel());
    ImGui::EndDisabled();

    ImGui::SameLine(0.0f, 12.0f);
    if (ImGui::Button(commands_.isDirty() ? "Save *" : "Save")) saveCurrentTileset(configPath_);
    ImGui::SameLine(0.0f, 3.0f);
    ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(22, 145, 72, 235));
    if (ImGui::Button("Apply to Game")) {
        applyCurrentTilesetToGame();
    }
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered()) {
        bool isMacro = (cfg_.regionGeneratorId == "utility_macro" ||
                        cfg_.regionGeneratorId == "downtown_macro" ||
                        cfg_.regionGeneratorId == "sewer_macro");
        ImGui::SetTooltip("Validates, atomically saves current tileset & syncs world_gen_config in all mega.cfg files.\nActive mode: %s",
                          isMacro ? ("Infinite " + cfg_.regionGeneratorId).c_str() : "Finite FlowGraph (click 'Attach UtilityComplex' for infinite world)");
    }
    ImGui::SameLine(0.0f, 3.0f);
    if (ImGui::Button("Palette (Ctrl+P)")) commandPalette_.open();

    ImGui::SameLine(0.0f, 14.0f);
    ImGui::SetNextItemWidth(110.0f);
    ImGui::InputScalar("Seed", ImGuiDataType_U64, &seed_);
    ImGui::SameLine(0.0f, 3.0f);
    if (ImGui::Button("Rand")) {
        seed_ = seed_ * 6364136223846793005ULL + 1442695040888963407ULL;
        needRegen = true;
    }
    if (!cfg_.flowGraph.enabled) {
        ImGui::SameLine(0.0f, 6.0f);
        ImGui::SetNextItemWidth(85.0f);
        if (ImGui::SliderInt("Tiles", &cfg_.targetTileCount, 4, 128)) {
            if (autoRegenerate_) needRegen = true;
        }
    }
    ImGui::SameLine(0.0f, 4.0f);
    if (ImGui::Button("Regen")) needRegen = true;
    ImGui::SameLine();
    ImGui::TextDisabled("| %zu tiles | %zu doors | %.2f ms",
                        genOutput_.placedTiles.size(),
                        genOutput_.result.roomDoors.size(),
                        genOutput_.generationMs);

    ImGui::SameLine(0.0f, 10.0f);
    bool isUtilityMacro = (cfg_.regionGeneratorId == "utility_macro");
    if (isUtilityMacro) {
        ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(34, 120, 196, 235));
        if (ImGui::SmallButton("Gen: In-Game UtilityComplex")) {
            TileSetConfig before = cfg_;
            cfg_.regionGeneratorId.clear();
            cfg_.flowGraph.enabled = true;
            commands_.pushApplied(std::make_unique<SnapshotCommand<TileSetConfig>>(
                "Switch to Flow Graph", &cfg_, std::move(before), cfg_,
                [this]() { bus_.publish(TileMutatedEvent{true}); }));
            needRegen = true;
            bus_.publish(ToastEvent{ToastKind::Info, "Switched to Flow Graph generator.", 2.0f});
        }
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Editing rooms directly on top of the in-game UtilityComplex generator\n(ring + spokes + checkpoints + 9 clusters + pipes).\nClick to switch to Flow Graph.");
        }
    } else {
        if (ImGui::SmallButton("Gen: Flow Graph (Attach UtilityComplex)")) {
            TileSetConfig before = cfg_;
            cfg_.regionGeneratorId = "utility_macro";
            cfg_.flowGraph.enabled = false;
            commands_.pushApplied(std::make_unique<SnapshotCommand<TileSetConfig>>(
                "Attach In-Game UtilityComplex", &cfg_, std::move(before), cfg_,
                [this]() { bus_.publish(TileMutatedEvent{true}); }));
            needRegen = true;
            bus_.publish(ToastEvent{ToastKind::Success, "Attached to In-Game UtilityComplex (utility_macro).", 2.2f});
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Click to apply your room edits directly onto the real in-game UtilityComplex generator.");
        }
    }
}

void EditorApp::renderModals() {
    if (showSaveAsModal_) { ImGui::OpenPopup("Save Tileset As"); showSaveAsModal_ = false; }
    if (ImGui::BeginPopupModal("Save Tileset As", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Save inside %s/:", tilesetDir_.c_str());
        char buf[128];
        std::strncpy(buf, saveAsName_.c_str(), sizeof(buf) - 1);
        buf[sizeof(buf) - 1] = '\0';
        ImGui::SetNextItemWidth(320.0f);
        if (ImGui::InputText("##SaveAsFile", buf, sizeof(buf))) saveAsName_ = buf;
        if (ImGui::Button("Save", ImVec2(100.0f, 0.0f))) {
            std::string fn = saveAsName_.empty() ? "custom_tileset.json" : saveAsName_;
            if (fn.size() < 5 || fn.substr(fn.size() - 5) != ".json") fn += ".json";
            saveCurrentTileset(tilesetDir_ + "/" + fn);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100.0f, 0.0f))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    if (showQuitConfirm_) { ImGui::OpenPopup("Unsaved Changes"); showQuitConfirm_ = false; }
    if (ImGui::BeginPopupModal("Unsaved Changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("You have unsaved changes in %s.", std::filesystem::path(configPath_).filename().string().c_str());
        ImGui::Separator();
        if (ImGui::Button("Save & Quit", ImVec2(115.0f, 0.0f))) {
            saveCurrentTileset(configPath_);
            running_ = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Discard & Quit", ImVec2(120.0f, 0.0f))) {
            running_ = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(90.0f, 0.0f))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

void EditorApp::renderBottomDrawer() {
    if (ImGui::BeginTabBar("BottomDrawerTabs")) {
        if (ImGui::BeginTabItem("Content Browser")) {
            AssetBrowserCallbacks cb;
            cb.onOpenTileset = [this](const std::string& p) { loadTileset(p); };
            cb.onImportBlueprint = [this](const std::string& p) { importBlueprintIntoTile(p); };
            assetBrowser_.render(assetDb_, bus_, cb);
            ImGui::EndTabItem();
        }

        char diagTab[48];
        std::snprintf(diagTab, sizeof(diagTab), "Diagnostics (%zu)###DiagTab", diagnostics_.size());
        if (ImGui::BeginTabItem(diagTab)) {
            diagnosticsPanel_.render(diagnostics_, selection_, bus_);
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Console")) {
            console_.render();
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Profiler")) {
            std::vector<float> ft;
            metrics_.copyFrameTimes(ft);
            ImGui::Text("Avg: %.1f FPS (%.2f ms) | 1%% Low: %.1f FPS | Gen: %.2f ms",
                        metrics_.avgFps(), metrics_.avgFrameMs(), metrics_.onePercentLowFps(),
                        genOutput_.generationMs);
            if (!ft.empty()) {
                ImGui::PlotLines("##FrameMsPlot", ft.data(), static_cast<int>(ft.size()), 0,
                                 "Frame Time (ms)", 0.0f, 33.3f, ImVec2(-1.0f, 95.0f));
            }
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
}

void EditorApp::renderStatusBar() {
    int errCnt = 0, warnCnt = 0;
    for (const auto& d : diagnostics_) {
        if (d.severity == DiagnosticSeverity::Error) ++errCnt;
        else if (d.severity == DiagnosticSeverity::Warning) ++warnCnt;
    }

    if (errCnt > 0) {
        ImGui::TextColored(ImVec4(0.95f, 0.34f, 0.34f, 1.0f), "ERR %d  WARN %d", errCnt, warnCnt);
    } else if (warnCnt > 0) {
        ImGui::TextColored(ImVec4(0.96f, 0.68f, 0.16f, 1.0f), "OK  WARN %d", warnCnt);
    } else {
        ImGui::TextColored(ImVec4(0.24f, 0.82f, 0.45f, 1.0f), "VALID");
    }

    Vec3 cp = tileViewport_.cursorWorldPos();
    ImGui::SameLine(0.0f, 14.0f);
    ImGui::TextDisabled("| Cursor: (%.2f, %.2f, %.2f) m | Snap: %s | Undo: %zu | %.0f FPS (%.2f ms)",
                        cp.x, cp.y, cp.z,
                        gridSnapLabel(tileViewport_.snapMode()),
                        commands_.undoCount(),
                        metrics_.avgFps(),
                        metrics_.avgFrameMs());
}

void EditorApp::renderFrame(float dt) {
    // Push frame telemetry
    thumbnails_.beginFrame();
    FrameMetrics fm;
    fm.frameMs = dt * 1000.0f;
    fm.fps = (dt > 1e-5f) ? (1.0f / dt) : 0.0f;
    metrics_.push(fm);

    // Throttled asset hot-reload polling (0.5 s)
    hotReloadAccumSec_ += dt;
    if (hotReloadAccumSec_ >= 0.5f) {
        hotReloadAccumSec_ = 0.0f;
        auto changes = assetDb_.pollHotReload();
        if (!changes.empty()) placePalette_.syncModels(assetDb_);
        for (const auto& ch : changes) {
            bus_.publish(LogMessageEvent{LogSeverity::Info, "HotReload",
                                         (ch.deleted ? "Removed: " : "Modified: ") + ch.relPath});
            if (!ch.deleted && !commands_.isDirty() &&
                std::filesystem::path(ch.relPath) == std::filesystem::path(configPath_)) {
                loadTileset(configPath_);
            }
        }
    }

    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();

    bool needRegen = pendingRegen_;
    handleGlobalShortcuts(needRegen);

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    ImGuiWindowFlags rootFlags = ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoTitleBar |
                                 ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                 ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::Begin("MEGA Editor Root", nullptr, rootFlags);

    renderMenuBar(needRegen);
    renderModals();
    renderToolbar(needRegen);
    ImGui::Separator();

    const float statusH = 24.0f;
    float totalAvailH = std::max(180.0f, ImGui::GetContentRegionAvail().y - statusH);
    float bottomH = layout_.showBottom ? std::clamp(layout_.bottomHeight, 120.0f, totalAvailH * 0.55f) : 0.0f;
    float topH = std::max(120.0f, totalAvailH - (layout_.showBottom ? (bottomH + 6.0f) : 0.0f));
    float totalW = ImGui::GetContentRegionAvail().x;

    float leftW = layout_.showLeft ? std::clamp(layout_.leftWidth, 180.0f, totalW * 0.35f) : 0.0f;
    float rightW = layout_.showRight ? std::clamp(layout_.rightWidth, 240.0f, totalW * 0.42f) : 0.0f;
    float splitterTotal = (layout_.showLeft ? 5.0f : 0.0f) + (layout_.showRight ? 5.0f : 0.0f);
    float centerW = std::max(220.0f, totalW - leftW - rightW - splitterTotal);

    int prevTileIdx = selectedTileIndex_;

    // Left Pane: Outliner + Modern Place Objects Palette
    if (layout_.showLeft) {
        ImGui::BeginChild("LeftOutliner", ImVec2(leftW, topH), ImGuiChildFlags_Borders);
        if (ImGui::BeginTabBar("LeftPaneTabs")) {
            if (ImGui::BeginTabItem("Outliner")) {
                if (outliner_.render(cfg_, selectedTileIndex_, selection_, commands_, bus_)) {
                    tileViewport_.markTileDirty();
                    if (autoRegenerate_) needRegen = true;
                }
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Place Objects")) {
                placePalette_.render(&thumbnails_);
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
        ImGui::EndChild();
        WorkspaceLayout::verticalSplitter("##SplitL", layout_.leftWidth, 210.0f, totalW * 0.35f, topH, false);
    }

    // Center Pane: Viewport(s)
    ImGui::BeginChild("CenterViewport", ImVec2(centerW, topH), ImGuiChildFlags_Borders);
    if (layout_.mode == WorkspaceMode::TileEditor) {
        if (!cfg_.tiles.empty()) {
            selectedTileIndex_ = std::clamp(selectedTileIndex_, 0, static_cast<int>(cfg_.tiles.size()) - 1);
            if (tileViewport_.render(cfg_.tiles[selectedTileIndex_], cfg_, selection_, commands_, bus_, placePalette_, diagnostics_, dt)) {
                refreshDiagnostics();
                if (autoRegenerate_) needRegen = true;
            }
        } else {
            ImGui::TextDisabled("No tiles in tileset. Use '+ Tile' in the Outliner.");
        }
    } else if (layout_.mode == WorkspaceMode::Biome) {
        // Side-by-side Visual Flow Graph + Live 2D World Map Preview!
        float graphW = std::max(320.0f, ImGui::GetContentRegionAvail().x * 0.58f);
        ImGui::BeginChild("FlowGraphPane", ImVec2(graphW, 0.0f), ImGuiChildFlags_None);
        if (flowGraphPanel_.render(cfg_, commands_, bus_)) {
            if (autoRegenerate_) needRegen = true;
        }
        ImGui::EndChild();
        ImGui::SameLine();
        ImGui::BeginChild("FlowLiveMap", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders);
        if (view2D_.render(genOutput_, cfg_, heightMap_, selectedTileInstance_, selectedTileIndex_, commands_, bus_)) {
            needRegen = true;
        }
        ImGui::EndChild();
    } else if (layout_.mode == WorkspaceMode::Map2D) {
        if (view2D_.render(genOutput_, cfg_, heightMap_, selectedTileInstance_, selectedTileIndex_, commands_, bus_)) needRegen = true;
    } else if (layout_.mode == WorkspaceMode::World3D) {
        view3D_.render(genOutput_, dt);
    } else {
        float halfH = std::max(80.0f, ImGui::GetContentRegionAvail().y * 0.5f - 4.0f);
        ImGui::BeginChild("Split2D", ImVec2(0.0f, halfH), ImGuiChildFlags_None);
        if (view2D_.render(genOutput_, cfg_, heightMap_, selectedTileInstance_, selectedTileIndex_, commands_, bus_)) needRegen = true;
        ImGui::EndChild();
        ImGui::Separator();
        ImGui::BeginChild("Split3D", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
        view3D_.render(genOutput_, dt);
        ImGui::EndChild();
    }
    ImGui::EndChild();

    // Right Pane: Context-Sensitive Inspector
    if (layout_.showRight) {
        WorkspaceLayout::verticalSplitter("##SplitR", layout_.rightWidth, 240.0f, totalW * 0.42f, topH, true);
        ImGui::BeginChild("RightInspector", ImVec2(0.0f, topH), ImGuiChildFlags_Borders);
        if (inspector_.render(cfg_, selectedTileIndex_, selection_, commands_, bus_, tileViewport_.snapMode())) {
            tileViewport_.markTileDirty();
            refreshDiagnostics();
            if (autoRegenerate_) needRegen = true;
        }
        ImGui::EndChild();
    }

    if (selectedTileIndex_ != prevTileIdx) {
        tileViewport_.markTileDirty();
        refreshDiagnostics();
    }

    // Bottom Tabbed Drawer
    if (layout_.showBottom) {
        WorkspaceLayout::horizontalSplitter("##SplitB", layout_.bottomHeight, 120.0f, totalAvailH * 0.55f, totalW);
        ImGui::BeginChild("BottomDrawer", ImVec2(0.0f, bottomH), ImGuiChildFlags_Borders);
        renderBottomDrawer();
        ImGui::EndChild();
    }

    if (needRegen) {
        regenerate();
    }

    renderStatusBar();
    ImGui::End();

    // Floating overlays: Command Palette + Toasts
    if (commandPalette_.isOpen()) {
        commandPalette_.render(buildPaletteCommands());
    }
    toasts_.updateAndRender(dt);

    ImGui::Render();
    int dw = 0, dh = 0;
    SDL_GetWindowSizeInPixels(window_, &dw, &dh);
    glViewport(0, 0, dw, dh);
    glClearColor(0.078f, 0.086f, 0.098f, 1.0f);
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
                if (commands_.isDirty()) showQuitConfirm_ = true;
                else running_ = false;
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
