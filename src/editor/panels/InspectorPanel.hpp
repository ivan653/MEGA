#pragma once

#include "editor/EditorPanels.hpp"
#include "editor/core/EditorCommand.hpp"
#include "editor/core/EditorEventBus.hpp"
#include "editor/core/GizmoMath.hpp"
#include "editor/core/SelectionModel.hpp"
#include "world/gen/TileSetConfig.hpp"

namespace mega::editor {

// Context-sensitive right-side Inspector driven by SelectionModel & CommandStack.
class InspectorPanel {
public:
    bool render(TileSetConfig& cfg, int& selectedTileIndex,
                SelectionModel& selection, CommandStack& commands,
                EditorEventBus& bus, GridSnapMode snapMode);

private:
    EditorPanels legacyPanels_;
    bool capturingEdit_ = false;
    TileTypeDef beforeEditSnapshot_;
    uint64_t lastSelRevision_ = 0;

    bool renderSelectedObjectInspector(TileTypeDef& tile, SelectionModel& selection,
                                       CommandStack& commands, EditorEventBus& bus,
                                       GridSnapMode snapMode);
};

} // namespace mega::editor
