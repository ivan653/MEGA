#pragma once

#include "editor/core/EditorEventBus.hpp"
#include "editor/core/SelectionModel.hpp"
#include "editor/core/TileValidator.hpp"
#include <vector>

namespace mega::editor {

// Filterable Diagnostics tab displaying live architectural L0-L4 & tileset validation issues.
// Clicking an issue selects its ObjectRef and focuses the 3D viewport camera on it.
class DiagnosticsPanel {
public:
    void render(const std::vector<DiagnosticItem>& items,
                SelectionModel& selection,
                EditorEventBus& bus);

private:
    bool showErrors_   = true;
    bool showWarnings_ = true;
    bool showInfo_     = true;
};

} // namespace mega::editor
