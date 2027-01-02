#pragma once

#include "editor/EditorTheme.hpp"
#include "editor/Preview2DView.hpp"
#include "editor/Preview3DView.hpp"
#include "editor/core/AssetDatabase.hpp"
#include "editor/core/DebugMetrics.hpp"
#include "editor/core/EditorCommand.hpp"
#include "editor/core/EditorEventBus.hpp"
#include "editor/core/GameSyncService.hpp"
#include "editor/core/SelectionModel.hpp"
#include "editor/core/TileValidator.hpp"
#include "editor/panels/AssetBrowserPanel.hpp"
#include "editor/panels/CommandPalette.hpp"
#include "editor/panels/ConsolePanel.hpp"
#include "editor/panels/DiagnosticsPanel.hpp"
#include "editor/panels/FlowGraphPanel.hpp"
#include "editor/panels/InspectorPanel.hpp"
#include "editor/panels/OutlinerPanel.hpp"
#include "editor/panels/PlacePalettePanel.hpp"
#include "editor/panels/WorkspaceLayout.hpp"
#include "editor/render/ThumbnailRenderer.hpp"
#include "editor/viewports/TileViewport.hpp"
#include "world/gen/ModularTileGenerator.hpp"
#include "world/gen/TileSetConfig.hpp"
#include <SDL3/SDL.h>
#include <filesystem>
#include <string>
#include <vector>

namespace mega {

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

    // Authored world-gen document state
    TileSetConfig cfg_;
    HeightMapOverride heightMap_;
    ModularGenOutput genOutput_;
    GameSettings settings_;
    uint64_t seed_ = 0x4D4547410001ULL;
    bool autoRegenerate_ = true;
    int selectedTileIndex_ = 0;
    int selectedTileInstance_ = -1;

    // Headless editor core services
    editor::CommandStack commands_{256};
    editor::SelectionModel selection_;
    editor::EditorEventBus bus_;
    editor::AssetDatabase assetDb_;
    editor::DebugMetricsBuffer<300> metrics_;
    std::vector<editor::DiagnosticItem> diagnostics_;

    // UI panels & viewports
    editor::WorkspaceLayout layout_;
    editor::ToastManager toasts_;
    editor::OutlinerPanel outliner_;
    editor::PlacePalettePanel placePalette_;
    editor::InspectorPanel inspector_;
    editor::AssetBrowserPanel assetBrowser_;
    editor::DiagnosticsPanel diagnosticsPanel_;
    editor::ConsolePanel console_;
    editor::CommandPalette commandPalette_;
    editor::FlowGraphPanel flowGraphPanel_;
    editor::ThumbnailRenderer thumbnails_;
    editor::TileViewport tileViewport_;
    Preview2DView view2D_;
    Preview3DView view3D_;

    // Paths & modal state
    std::filesystem::path projectRoot_;
    std::string tilesetDir_ = "assets/world_gen";
    std::string configPath_ = "assets/world_gen/utility_complex_macro.json";
    std::string cppExportPath_ = "assets/world_gen/exported_tileset.cpp";
    bool showSaveAsModal_ = false;
    std::string saveAsName_ = "my_tileset.json";
    bool showQuitConfirm_ = false;
    bool pendingRegen_ = false;
    float hotReloadAccumSec_ = 0.0f;

    void setupEventSubscriptions();
    void handleConsoleCommand(const std::string& cmdLine);
    bool saveCurrentTileset(const std::string& path);
    bool applyCurrentTilesetToGame();
    void resetGameToBuiltIn();
    bool loadTileset(const std::string& path);
    void importBlueprintIntoTile(const std::string& path);
    void regenerate();
    void refreshDiagnostics();
    std::vector<editor::PaletteCommand> buildPaletteCommands();

    void handleGlobalShortcuts(bool& needRegen);
    void renderMenuBar(bool& needRegen);
    void renderToolbar(bool& needRegen);
    void renderModals();
    void renderBottomDrawer();
    void renderStatusBar();
    void renderFrame(float dt);
};

} // namespace mega
