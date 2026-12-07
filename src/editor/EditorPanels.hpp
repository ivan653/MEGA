#pragma once

#include "world/gen/TileSetConfig.hpp"

namespace mega {

// Modular Dear ImGui authoring panels for TileSetConfig.
// Returns true whenever any parameter is modified (for auto-regenerate).
class EditorPanels {
public:
    bool renderSidebar(TileSetConfig& cfg);
    int selectedTileIndex() const { return selectedTileIdx_; }
    void setSelectedTileIndex(int idx) { selectedTileIdx_ = idx; }

private:
    int selectedTileIdx_ = 0;
    int selectedLootIdx_ = 0;

    bool renderTilesTab(TileSetConfig& cfg);
    bool renderInteractionsTab(TileSetConfig& cfg);
    bool renderPropsTab(TileSetConfig& cfg);
    bool renderLootTab(TileSetConfig& cfg);
};

} // namespace mega
