#pragma once

#include "editor/core/EditorCommand.hpp"
#include "editor/core/EditorEventBus.hpp"
#include "editor/core/SelectionModel.hpp"
#include "world/gen/TileSetConfig.hpp"
#include <string>

namespace mega::editor {

// Left hierarchical Outliner for Tileset rooms/tiles and the active tile's Boxes, Props, and Ports,
// with separate Room & Object search bars, category filter pills, and color-coded vector icons.
class OutlinerPanel {
public:
    bool render(TileSetConfig& cfg, int& selectedTileIndex,
                SelectionModel& selection, CommandStack& commands,
                EditorEventBus& bus);

private:
    char tileFilterBuf_[96] = "";
    char objFilterBuf_[96] = "";
    int categoryFilter_ = 0; // 0=All, 1=Room, 2=Corridor, 3=Junction/Other
};

} // namespace mega::editor
