#pragma once

#include "world/gen/ModularTileGenerator.hpp"

namespace mega {

enum class HeightBrushTarget : int {
    FloorY   = 0,
    CeilingY = 1
};

enum class Map2DColorMode : int {
    ByHeight   = 0,
    ByCategory = 1
};

class Preview2DView {
public:
    // Renders the 2D interactive map + height brush inside the current ImGui window.
    // Returns true if the user edited the HeightMapOverride and regeneration is needed.
    bool render(const ModularGenOutput& gen, HeightMapOverride& heightMap, int& selectedTileInstance);

    void resetCamera() {
        panX_ = 0.0f;
        panZ_ = 0.0f;
        pixelsPerMeter_ = 14.0f;
    }

private:
    float panX_ = 0.0f;
    float panZ_ = 0.0f;
    float pixelsPerMeter_ = 14.0f;
    bool heightEditEnabled_ = true;
    HeightBrushTarget brushTarget_ = HeightBrushTarget::FloorY;
    Map2DColorMode colorMode_ = Map2DColorMode::ByHeight;
    int brushRadiusCells_ = 0; // 0 = 1x1 cell, 1 = 3x3 cells, 2 = 5x5 cells
    bool showPorts_ = true;
    bool showProps_ = true;
    bool showLabels_ = true;
    int ySliceFilterMin_ = -16;
    int ySliceFilterMax_ = 24;
};

} // namespace mega
