#pragma once

#include "editor/core/EditorCommand.hpp"
#include "editor/core/EditorEventBus.hpp"
#include "editor/core/SelectionModel.hpp"
#include "world/gen/TileSetConfig.hpp"
#include <string>

namespace mega::editor {

// Left hierarchical Outliner for Tileset tiles and the active tile's Boxes, Props, and Ports.
class OutlinerPanel {
public:
    bool render(TileSetConfig& cfg, int& selectedTileIndex,
                SelectionModel& selection, CommandStack& commands,
                EditorEventBus& bus);

private:
    char filterBuf_[96] = "";
};

} // namespace mega::editor
