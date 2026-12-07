#pragma once

#include "editor/EditorPanels.hpp"
#include "editor/Preview2DView.hpp"
#include "editor/Preview3DView.hpp"
#include "editor/TileEditorView.hpp"
#include "world/gen/ModularTileGenerator.hpp"
#include "world/gen/TileSetConfig.hpp"
#include <SDL3/SDL.h>
#include <string>
#include <vector>

namespace mega {

enum class PreviewMode : int {
    TileEditor = 0,
    Map2D      = 1,
    Fast3D     = 2,
    Split      = 3
};

class EditorApp {
public:
    EditorApp() = default;
    ~EditorApp();

    bool init(const std::string& initialJsonPath = "");
    int run();

private:
    SDL_Window* window_ = nullptr;
    SDL_GLContext glCtx_ = nullptr;
    bool imguiInit_ = false;
    bool running_ = true;

    TileSetConfig cfg_;
    HeightMapOverride heightMap_;
    ModularGenOutput genOutput_;
    GameSettings settings_;

    EditorPanels panels_;
    TileEditorView tileEditor_;
    Preview2DView view2D_;
    Preview3DView view3D_;

    PreviewMode previewMode_ = PreviewMode::TileEditor;
    uint64_t seed_ = 0x4D4547410001ULL;
    bool autoRegenerate_ = true;
    bool unsavedChanges_ = false;
    int selectedTileInstance_ = -1;

    std::string tilesetDir_ = "assets/world_gen";
    std::string configPath_ = "assets/world_gen/default_tileset.json";
    std::string cppExportPath_ = "assets/world_gen/exported_tileset.cpp";
    std::string statusMsg_ = "Ready.";

    // Asset browser modal state
    bool showOpenModal_ = false;
    bool showSaveAsModal_ = false;
    std::string saveAsName_ = "my_tileset.json";
    std::vector<std::string> discoveredJsonFiles_;

    void applyUnrealTheme();
    void refreshTilesetList();
    bool saveCurrentTileset(const std::string& path);
    bool loadTileset(const std::string& path);
    void regenerate();
    void renderMenuBar(bool& needRegen);
    void renderAssetModals(bool& needRegen);
    void renderFrame(float dt);
};

} // namespace mega
