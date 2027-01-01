#pragma once

#include "editor/core/EditorCommand.hpp"
#include "editor/core/EditorEventBus.hpp"
#include "world/gen/ModularTileGenerator.hpp"
#include <unordered_set>
#include <vector>

namespace mega {

enum class HeightBrushTarget : int {
    FloorY   = 0,
    CeilingY = 1
};

enum class Map2DColorMode : int {
    ByHeight   = 0,
    ByCategory = 1
};

enum class Map2DToolMode : int {
    SelectMarquee = 0, // Click or drag-box select zones, Ctrl+C/V copy/paste with ghost silhouette
    RoomBrush     = 1, // Escapists 2 / RimWorld drag-paint rooms with height + walls + auto-ports
    StampTile     = 2, // Live ghost silhouette of selected TileTypeDef + R to rotate + click to stamp
    HeightBrush   = 3  // Sculpt FloorY / CeilingY height overrides
};

class Preview2DView {
public:
    // Renders the 2D interactive infinite world map with Room Brush, Tile Stamp,
    // Marquee Zone Copy/Paste Ghost, and Height Brush.
    // Returns true if cfg or heightMap changed and live regeneration is needed.
    bool render(const ModularGenOutput& gen, TileSetConfig& cfg,
                HeightMapOverride& heightMap, int& selectedTileInstance,
                int selectedTileTypeIdx,
                editor::CommandStack& commands, editor::EditorEventBus& bus);

    void resetCamera() {
        panX_ = 0.0f;
        panZ_ = 0.0f;
        pixelsPerMeter_ = 14.0f;
    }

private:
    struct CopiedMapTile {
        std::string tileTypeId;
        int relX = 0;
        int relZ = 0;
        int sizeX = 4;
        int sizeZ = 4;
        int floorY = 1;
        int ceilingY = 5;
        int rotation90 = 0;
    };

    float panX_ = 0.0f;
    float panZ_ = 0.0f;
    float pixelsPerMeter_ = 14.0f;
    Map2DToolMode toolMode_ = Map2DToolMode::RoomBrush;
    HeightBrushTarget brushTarget_ = HeightBrushTarget::FloorY;
    Map2DColorMode colorMode_ = Map2DColorMode::ByCategory;
    int brushRadiusCells_ = 0;
    bool showPorts_ = true;
    bool showProps_ = true;
    bool showLabels_ = true;
    int ySliceFilterMin_ = -16;
    int ySliceFilterMax_ = 24;

    // Room Brush (RimWorld / Escapists 2) state
    int brushRoomHeight_ = 4;
    int brushFloorY_ = 1;
    BlockType brushWallBlock_ = BlockType::Concrete;
    BlockType brushFloorBlock_ = BlockType::TechPanel;
    bool brushDragging_ = false;
    int brushStartX_ = 0, brushStartZ_ = 0;
    int brushEndX_ = 0, brushEndZ_ = 0;

    // Tile Stamp ghost state
    int stampRot90_ = 0;

    // Marquee Zone Select + Copy/Paste Ghost state
    bool marqueeActive_ = false;
    Vec2 marqueeStartW_{};
    Vec2 marqueeEndW_{};
    std::unordered_set<int> selectedInstances_;
    std::vector<CopiedMapTile> copiedZone_;
    int copiedZoneW_ = 0, copiedZoneD_ = 0;
    bool pasteGhostActive_ = false;

    void rotateCopiedZoneCW();
};

} // namespace mega
