#pragma once

#include "world/gen/TileSetConfig.hpp"
#include "imgui.h"

namespace mega {

enum class TileEditTool : int {
    SelectMove = 0,
    PaintWall  = 1,
    EraseWall  = 2,
    PlacePort  = 3,
    PlaceProp  = 4
};

enum class GridSnapMode : int {
    Snap5cm  = 0, // 0.05 m (MEGA spatial grid)
    Snap25cm = 1, // 0.25 m
    Snap1m   = 2, // 1.00 m
    Free     = 3
};

// Unity/Unreal-inspired visual Tile Blueprint Editor:
// - Paint/erase walls & partitions per cell
// - Place/edit/delete 3D connection ports (N/E/S/W/Up/Down)
// - Visual icon palette for props + drag-and-drop transformation snapped to 5cm / 25cm / 1m
class TileEditorView {
public:
    // Renders the Tile Editor for `tile`. Returns true if `tile` was modified.
    bool render(TileTypeDef& tile, const TileSetConfig& cfg);

    // Draws a procedural vector icon for any TilePropKind inside [pMin, pMax].
    static void drawPropIcon(ImDrawList* dl, TilePropKind kind, ImVec2 pMin, ImVec2 pMax);

private:
    TileEditTool tool_ = TileEditTool::SelectMove;
    GridSnapMode snapMode_ = GridSnapMode::Snap5cm;
    BlockType paintBlock_ = BlockType::Concrete;
    bool paintFullHeight_ = true;
    TilePropKind paletteProp_ = TilePropKind::Crate;
    PortSide verticalPortSide_ = PortSide::Down;
    std::string newPortTag_ = "corridor_3m";

    int selectedPropIdx_ = -1;
    int selectedPortIdx_ = -1;
    bool draggingProp_ = false;
    Vec2 dragGrabOffset_{0.0f, 0.0f};

    float pixelsPerMeter_ = 64.0f;
    float panX_ = 0.0f;
    float panZ_ = 0.0f;

    float snapStepMeters() const;
    float snapValue(float v) const;
    Vec3 propTileLocalPos(const TileTypeDef& tile, const TilePropSpawnDef& pr) const;
    bool renderPropPalette();
    bool renderSelectionInspector(TileTypeDef& tile, const TileSetConfig& cfg);
};

} // namespace mega
