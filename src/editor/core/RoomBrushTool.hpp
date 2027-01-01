#pragma once

#include "core/Math3D.hpp"
#include "editor/core/SelectionModel.hpp"
#include "world/gen/TileSetConfig.hpp"
#include <string>
#include <vector>

namespace mega::editor {

// Settings for the Escapists 2 / RimWorld-style interactive Room Brush
struct RoomBrushSettings {
    float roomHeight = 4.0f;            // Wall height in meters (2.0 .. 8.0)
    float wallThickness = 0.30f;        // Perimeter wall thickness (0.20 .. 1.0)
    BlockType wallBlock = BlockType::Concrete;
    BlockType floorBlock = BlockType::TechPanel;
    BlockType ceilingBlock = BlockType::DarkSteel;
    bool includeFloor = true;
    bool includeCeiling = false;
    bool autoDoorway = true;
    int doorSide = 0;                   // 0=South (+Z), 1=North (-Z), 2=West (-X), 3=East (+X)
    float doorWidth = 1.20f;
    float doorHeight = 2.20f;
};

// Generates perimeter walls (with optional doorway opening), floor slab, and optional ceiling
// for a dragged rectangle [minX..maxX] x [minZ..maxZ] inside a TileTypeDef.
std::vector<TileWallBoxDef> buildRoomBrushBoxes(float x0, float z0, float x1, float z1,
                                                const RoomBrushSettings& settings,
                                                const std::string& groupTag);

// Builds multi-part 3D placeholder primitive / industrial prefab assemblies at tile-local origin.
// Returns empty vector if prefabId is not a multi-box prefab.
std::vector<TileWallBoxDef> buildPrimitivePrefabBoxes(const std::string& prefabId,
                                                      const Vec3& origin,
                                                      const std::string& groupTag);

// Headless Copy / Paste / Duplicate clipboard for zones of boxes & props inside a TileTypeDef.
// Supports 90-degree rotation and live ghost-silhouette AABB generation.
class ZoneClipboard {
public:
    void clear();
    bool empty() const { return boxes_.empty() && props_.empty(); }
    size_t itemCount() const { return boxes_.size() + props_.size(); }
    Vec3 footprintSize() const { return size_; }

    // Copies all currently selected boxes & props relative to their combined min-XZ / min-Y anchor.
    bool copyFromSelection(const TileTypeDef& tile, const SelectionModel& selection,
                           bool fromVariant, int variantIdx);

    // Rotates all clipboard items 90 degrees clockwise around the footprint center.
    void rotateCW();

    // Returns world-space AABBs for rendering translucent ghost silhouettes at anchorLocal.
    std::vector<AABB> previewAABBs(const Vec3& anchorLocal, float tileFloorY) const;

    // Pastes clipboard items into tile (base or variant) at anchorLocal and outputs their new ObjectRefs.
    bool pasteIntoTile(TileTypeDef& tile, const Vec3& anchorLocal,
                       bool intoVariant, int variantIdx,
                       std::vector<ObjectRef>& outCreated) const;

private:
    std::vector<TileWallBoxDef> boxes_;
    std::vector<TilePropSpawnDef> props_;
    Vec3 size_{0.0f, 0.0f, 0.0f};
};

} // namespace mega::editor
