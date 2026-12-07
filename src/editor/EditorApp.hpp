#pragma once

#include "editor/EditorPanels.hpp"
#include "editor/Preview2DView.hpp"
#include "editor/Preview3DView.hpp"
#include "world/gen/ModularTileGenerator.hpp"
#include "world/gen/TileSetConfig.hpp"
#include <SDL3/SDL.h>
#include <string>

namespace mega {

enum class PreviewMode : int {
    Map2D = 0,
    Fast3D = 1,
    Split = 2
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

    TileSetConfig cfg_;
    HeightMapOverride heightMap_;
    ModularGenOutput genOutput_;
    GameSettings settings_;

    EditorPanels panels_;
    Preview2DView view2D_;
    Preview3DView view3D_;

    PreviewMode previewMode_ = PreviewMode::Map2D;
    uint64_t seed_ = 0x4D4547410001ULL;
    bool autoRegenerate_ = true;
    int selectedTileInstance_ = -1;
    std::string configPath_ = "assets/world_gen/default_tileset.json";
    std::string cppExportPath_ = "assets/world_gen/exported_tileset.cpp";
    std::string statusMsg_ = "Ready.";

    void regenerate();
    void renderFrame(float dt);
};

} // namespace mega
