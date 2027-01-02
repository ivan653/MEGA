#pragma once

#include "core/Math3D.hpp"
#include "editor/core/SelectionModel.hpp"
#include "world/gen/TileSetConfig.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace mega::editor {

enum class RoomTemplateKind : uint8_t {
    EmptyShell = 0,
    SmallUtility,      // 6x6
    PillaredHall,      // 10x10
    ControlShelter,    // 6x7 with glass observation window
    CorridorJunction   // 4x8
};

struct RoomTemplatePresetInfo {
    RoomTemplateKind kind = RoomTemplateKind::EmptyShell;
    const char* name = "";
    const char* idPrefix = "";
    const char* description = "";
    TileCategory category = TileCategory::Room;
    int defaultWidth = 6;
    int defaultDepth = 6;
    int defaultHeight = 4;
};

struct RoomTemplateParams {
    RoomTemplateKind kind = RoomTemplateKind::SmallUtility;
    std::string id;    // Empty -> auto-generated from preset idPrefix
    std::string name;  // Empty -> preset display name
    int width = 0;     // <= 0 -> preset defaultWidth
    int depth = 0;     // <= 0 -> preset defaultDepth
    int height = 0;    // <= 0 -> preset defaultHeight
};

enum class MirrorAxis : uint8_t {
    X = 0, // Flip across X = pivotX
    Z = 1  // Flip across Z = pivotZ
};

struct PortClearanceZone {
    int portIndex = -1;
    PortSide side = PortSide::North;
    AABB worldBounds;
    float clearWidth = 0.0f;
    float clearHeight = 0.0f;
    bool blocked = false;
    std::string blockReason;
};

// Returns metadata for all 5 built-in room creation templates.
const std::vector<RoomTemplatePresetInfo>& roomTemplatePresets();
const RoomTemplatePresetInfo& getRoomTemplatePreset(RoomTemplateKind kind);

// Generates a unique tile ID not currently present in cfg.tiles.
std::string makeUniqueTileId(const TileSetConfig& cfg, const std::string& baseId);

// Builds a complete, architecturally valid TileTypeDef from a preset template.
// Every template is guaranteed to pass validateTileArchitecture() with 0 errors.
TileTypeDef createRoomFromTemplate(const RoomTemplateParams& params);

// Mirrors a discrete 90-degree clockwise rotation step (0..3) across X or Z.
int mirrorRotation90(int rotation90, MirrorAxis axis);

// Mirrors yaw in degrees (normalized to [0, 360)) across X or Z.
float mirrorYawDeg(float yawDeg, MirrorAxis axis);

// Mirrors all selected boxes & props (TileBox, TileProp, VariantBox, VariantProp)
// across the room center plane (or selection center when aroundRoomCenter == false).
// Returns the number of modified objects.
int mirrorSelection(TileTypeDef& tile, const SelectionModel& selection,
                    MirrorAxis axis, bool aroundRoomCenter = true);

// Drops all selected boxes & props vertically onto the floor (y = 0) or the highest
// non-selected support surface beneath their XZ footprint, snapped to the 5 cm grid.
// Returns the number of objects whose Y changed.
int dropSelectionToSupport(TileTypeDef& tile, const SelectionModel& selection);

// Snaps each selected box/prop flush against the nearest interior perimeter wall (N/S/E/W)
// and rotates it to face the center of the room (5 cm grid aligned).
// Returns the number of modified objects.
int alignSelectionToNearestWall(TileTypeDef& tile, const SelectionModel& selection);

// Computes 3D doorway/port clearance zones (width >= 0.80 m, height >= 2.0 m) extending
// inward from each TilePort and flags whether any solid box/prop or insufficient opening blocks it.
std::vector<PortClearanceZone> computePortClearanceZones(const TileTypeDef& tile,
                                                         int activeVariantIdx = -1);

} // namespace mega::editor
