#pragma once

#include "core/Math3D.hpp"
#include "editor/core/SelectionModel.hpp"
#include "world/gen/TileSetConfig.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace mega::editor {

enum class DiagnosticSeverity : uint8_t {
    Info = 0,
    Warning,
    Error
};

struct DiagnosticItem {
    DiagnosticSeverity severity = DiagnosticSeverity::Warning;
    std::string code;
    std::string message;
    ObjectRef target;
    AABB focusBounds;
    bool hasFocusBounds = false;
};

// Validates a single TileTypeDef against MEGA architectural rules (L0-L4):
// - 0.05 m (5 cm) PropBox grid alignment
// - Valid box bounds & non-degenerate dimensions
// - Doorway/port headroom (>= 2.0 m) and clear width (>= 0.80 m)
// - Blocked TilePort detection
// - Lighting coverage (lamp or emissive box)
std::vector<DiagnosticItem> validateTileArchitecture(const TileTypeDef& tile);

// Validates the full TileSetConfig and converts errors into Diagnostics.
std::vector<DiagnosticItem> validateTileSetDiagnostics(const TileSetConfig& cfg);

// Imports a game-architecture-blueprint JSON file (e.g. docs/blueprints/*.json)
// into a TileTypeDef (dimensions, wall/slab boxes, ports, and props).
bool importBlueprintJsonToTile(const std::string& jsonPath, TileTypeDef& outTile, std::string* err = nullptr);

} // namespace mega::editor
