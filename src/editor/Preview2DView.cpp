#include "editor/Preview2DView.hpp"
#include "imgui.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace mega {

namespace {

ImU32 heightToColor(int floorY) {
    // Map floorY in [-10 .. +12] to cool-blue -> teal -> green -> amber -> red
    float t = std::clamp((static_cast<float>(floorY) + 8.0f) / 18.0f, 0.0f, 1.0f);
    int r = static_cast<int>(std::clamp((t - 0.35f) * 2.0f, 0.0f, 1.0f) * 210.0f) + 35;
    int g = static_cast<int>((1.0f - std::abs(t - 0.5f) * 1.7f) * 185.0f) + 40;
    int b = static_cast<int>(std::clamp((0.65f - t) * 2.0f, 0.0f, 1.0f) * 210.0f) + 35;
    return IM_COL32(r, g, b, 190);
}

ImU32 categoryToColor(TileCategory cat) {
    switch (cat) {
        case TileCategory::Corridor: return IM_COL32(75, 130, 195, 190);
        case TileCategory::Room:     return IM_COL32(85, 175, 120, 190);
        case TileCategory::Junction: return IM_COL32(195, 155, 70, 190);
        case TileCategory::Shaft:    return IM_COL32(175, 90, 195, 190);
        case TileCategory::DeadEnd:  return IM_COL32(205, 85, 85, 190);
        case TileCategory::Custom:   return IM_COL32(120, 185, 195, 190);
    }
    return IM_COL32(120, 120, 120, 190);
}

} // namespace

bool Preview2DView::render(const ModularGenOutput& gen, HeightMapOverride& heightMap, int& selectedTileInstance) {
    bool heightChanged = false;

    // Compact 2D toolbar
    ImGui::Checkbox("Height Brush", &heightEditEnabled_);
    ImGui::SameLine();
    int tgt = static_cast<int>(brushTarget_);
    ImGui::SetNextItemWidth(95.0f);
    if (ImGui::Combo("##BrushTgt", &tgt, "Floor Y\0Ceiling Y\0")) {
        brushTarget_ = static_cast<HeightBrushTarget>(tgt);
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(80.0f);
    ImGui::Combo("Radius##BrushRad", &brushRadiusCells_, "1x1\0""3x3\0""5x5\0");
    ImGui::SameLine();
    int cm = static_cast<int>(colorMode_);
    ImGui::SetNextItemWidth(105.0f);
    if (ImGui::Combo("Color##2DCol", &cm, "By Height\0By Category\0")) {
        colorMode_ = static_cast<Map2DColorMode>(cm);
    }
    ImGui::SameLine();
    ImGui::Checkbox("Ports", &showPorts_);
    ImGui::SameLine();
    ImGui::Checkbox("Props", &showProps_);
    ImGui::SameLine();
    ImGui::Checkbox("Labels", &showLabels_);
    ImGui::SameLine();
    if (ImGui::Button("Clear Heights")) {
        heightMap.clear();
        heightChanged = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset Cam")) {
        resetCamera();
    }

    ImGui::SetNextItemWidth(220.0f);
    ImGui::DragIntRange2("Y Slice Filter", &ySliceFilterMin_, &ySliceFilterMax_, 0.25f, -24, 32, "Min Y:%d", "Max Y:%d");
    ImGui::SameLine();
    ImGui::TextDisabled("LMB: +1m | Shift+LMB: -1m | RMB Drag: Pan | Wheel: Zoom");

    ImVec2 canvasPos = ImGui::GetCursorScreenPos();
    ImVec2 canvasSize = ImGui::GetContentRegionAvail();
    if (canvasSize.x < 50.0f) canvasSize.x = 50.0f;
    if (canvasSize.y < 50.0f) canvasSize.y = 50.0f;
    ImVec2 canvasEnd{canvasPos.x + canvasSize.x, canvasPos.y + canvasSize.y};
    ImVec2 center{canvasPos.x + canvasSize.x * 0.5f, canvasPos.y + canvasSize.y * 0.5f};

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(canvasPos, canvasEnd, IM_COL32(18, 21, 27, 255));
    dl->AddRect(canvasPos, canvasEnd, IM_COL32(70, 80, 95, 255));

    ImGui::InvisibleButton("Preview2DCanvas", canvasSize,
                           ImGuiButtonFlags_MouseButtonLeft |
                           ImGuiButtonFlags_MouseButtonRight |
                           ImGuiButtonFlags_MouseButtonMiddle);
    bool hovered = ImGui::IsItemHovered();
    ImGuiIO& io = ImGui::GetIO();

    auto worldToScreen = [&](float wx, float wz) -> ImVec2 {
        return {
            center.x + (wx - panX_) * pixelsPerMeter_,
            center.y + (wz - panZ_) * pixelsPerMeter_
        };
    };
    auto screenToWorld = [&](ImVec2 sp) -> Vec2 {
        return {
            panX_ + (sp.x - center.x) / pixelsPerMeter_,
            panZ_ + (sp.y - center.y) / pixelsPerMeter_
        };
    };

    // Pan & Zoom
    if (hovered) {
        if (io.MouseWheel != 0.0f) {
            float factor = (io.MouseWheel > 0.0f) ? 1.15f : (1.0f / 1.15f);
            pixelsPerMeter_ = std::clamp(pixelsPerMeter_ * factor, 3.0f, 48.0f);
        }
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Right) ||
            ImGui::IsMouseDragging(ImGuiMouseButton_Middle)) {
            panX_ -= io.MouseDelta.x / pixelsPerMeter_;
            panZ_ -= io.MouseDelta.y / pixelsPerMeter_;
        }
    }

    dl->PushClipRect(canvasPos, canvasEnd, true);

    // Draw background metric grid (every heightMap.cellSize meters)
    int stepM = std::max(1, heightMap.cellSize);
    Vec2 wMin = screenToWorld(canvasPos);
    Vec2 wMax = screenToWorld(canvasEnd);
    int gx0 = static_cast<int>(std::floor(wMin.x / stepM)) * stepM;
    int gx1 = static_cast<int>(std::ceil(wMax.x / stepM)) * stepM;
    int gz0 = static_cast<int>(std::floor(wMin.y / stepM)) * stepM;
    int gz1 = static_cast<int>(std::ceil(wMax.y / stepM)) * stepM;

    for (int x = gx0; x <= gx1; x += stepM) {
        ImVec2 a = worldToScreen(static_cast<float>(x), wMin.y);
        ImVec2 b = worldToScreen(static_cast<float>(x), wMax.y);
        dl->AddLine(a, b, (x == 0) ? IM_COL32(90, 110, 140, 140) : IM_COL32(38, 44, 54, 140));
    }
    for (int z = gz0; z <= gz1; z += stepM) {
        ImVec2 a = worldToScreen(wMin.x, static_cast<float>(z));
        ImVec2 b = worldToScreen(wMax.x, static_cast<float>(z));
        dl->AddLine(a, b, (z == 0) ? IM_COL32(90, 110, 140, 140) : IM_COL32(38, 44, 54, 140));
    }

    // Draw heightmap override cells
    for (const auto& kv : heightMap.floorDelta) {
        int gx = static_cast<int>(kv.first >> 32);
        int gz = static_cast<int>(static_cast<int32_t>(kv.first & 0xFFFFFFFFULL));
        ImVec2 p0 = worldToScreen(static_cast<float>(gx * stepM), static_cast<float>(gz * stepM));
        ImVec2 p1 = worldToScreen(static_cast<float>((gx + 1) * stepM), static_cast<float>((gz + 1) * stepM));
        ImU32 col = (kv.second > 0) ? IM_COL32(235, 165, 55, 70) : IM_COL32(65, 140, 235, 70);
        dl->AddRectFilled(p0, p1, col);
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%+d", kv.second);
        dl->AddText({p0.x + 3, p0.y + 2}, IM_COL32(240, 240, 240, 190), buf);
    }

    // Draw placed tiles (sorted low floorY -> high floorY so upper floors draw on top)
    std::vector<const PlacedTileRecord*> sortedTiles;
    sortedTiles.reserve(gen.placedTiles.size());
    for (const auto& t : gen.placedTiles) {
        if (t.floorY >= ySliceFilterMin_ && t.floorY <= ySliceFilterMax_) {
            sortedTiles.push_back(&t);
        }
    }
    std::sort(sortedTiles.begin(), sortedTiles.end(),
              [](const PlacedTileRecord* a, const PlacedTileRecord* b) { return a->floorY < b->floorY; });

    for (const PlacedTileRecord* t : sortedTiles) {
        ImVec2 p0 = worldToScreen(static_cast<float>(t->worldX), static_cast<float>(t->worldZ));
        ImVec2 p1 = worldToScreen(static_cast<float>(t->worldX + t->sizeX), static_cast<float>(t->worldZ + t->sizeZ));

        ImU32 fill = (colorMode_ == Map2DColorMode::ByHeight)
                         ? heightToColor(t->floorY)
                         : categoryToColor(t->category);
        bool isSelected = (t->instanceId == selectedTileInstance);
        dl->AddRectFilled(p0, p1, fill, 2.0f);
        dl->AddRect(p0, p1, isSelected ? IM_COL32(255, 235, 90, 255) : IM_COL32(220, 230, 245, 200),
                    2.0f, 0, isSelected ? 2.5f : 1.2f);

        if (showLabels_ && (p1.x - p0.x) > 36.0f) {
            char label[64];
            std::snprintf(label, sizeof(label), "%s\nY:%d..%d", t->tileTypeId.c_str(), t->floorY, t->ceilingY);
            dl->AddText({p0.x + 4.0f, p0.y + 3.0f}, IM_COL32(255, 255, 255, 235), label);
        }

        if (showPorts_) {
            for (const auto& port : t->ports) {
                ImVec2 pp = worldToScreen(static_cast<float>(port.worldX) + 0.5f,
                                          static_cast<float>(port.worldZ) + 0.5f);
                ImU32 pcol = (port.connectedToTile >= 0) ? IM_COL32(95, 245, 130, 255)
                                                         : IM_COL32(245, 120, 90, 210);
                if (port.side == PortSide::Up || port.side == PortSide::Down) {
                    dl->AddCircle(pp, 5.5f, IM_COL32(220, 120, 255, 255), 12, 2.0f);
                } else {
                    dl->AddCircleFilled(pp, 3.5f, pcol);
                }
            }
        }
    }

    // Draw props & loot surfaces
    if (showProps_) {
        for (const auto& ls : gen.result.lootSurfaces) {
            Vec3 c = (ls.surfaceBox.min + ls.surfaceBox.max) * 0.5f;
            if (c.y < ySliceFilterMin_ || c.y > ySliceFilterMax_) continue;
            ImVec2 sp = worldToScreen(c.x, c.z);
            dl->AddRectFilled({sp.x - 3, sp.y - 3}, {sp.x + 3, sp.y + 3}, IM_COL32(255, 220, 65, 240));
        }
        for (const auto& d : gen.result.roomDoors) {
            if (d.hingePos.y < ySliceFilterMin_ || d.hingePos.y > ySliceFilterMax_) continue;
            ImVec2 sp = worldToScreen(d.hingePos.x + 0.5f, d.hingePos.z + 0.5f);
            dl->AddCircleFilled(sp, 4.0f, d.locked ? IM_COL32(255, 65, 65, 255) : IM_COL32(100, 210, 255, 255));
        }
    }

    // Hover cursor & height editing interaction
    if (hovered) {
        Vec2 mw = screenToWorld(io.MousePos);
        int wx = static_cast<int>(std::floor(mw.x));
        int wz = static_cast<int>(std::floor(mw.y));

        if (heightEditEnabled_) {
            int gx = heightMap.worldToGrid(wx);
            int gz = heightMap.worldToGrid(wz);
            ImVec2 b0 = worldToScreen(static_cast<float>((gx - brushRadiusCells_) * stepM),
                                      static_cast<float>((gz - brushRadiusCells_) * stepM));
            ImVec2 b1 = worldToScreen(static_cast<float>((gx + brushRadiusCells_ + 1) * stepM),
                                      static_cast<float>((gz + brushRadiusCells_ + 1) * stepM));
            dl->AddRect(b0, b1, IM_COL32(255, 255, 120, 220), 0.0f, 0, 2.0f);

            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                int delta = io.KeyShift ? -1 : +1;
                if (brushTarget_ == HeightBrushTarget::FloorY) {
                    heightMap.addFloorDelta(wx, wz, delta, brushRadiusCells_);
                } else {
                    heightMap.addCeilingDelta(wx, wz, delta, brushRadiusCells_);
                }
                heightChanged = true;
            }
        } else if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            selectedTileInstance = -1;
            for (const PlacedTileRecord* t : sortedTiles) {
                if (mw.x >= t->worldX && mw.x <= t->worldX + t->sizeX &&
                    mw.y >= t->worldZ && mw.y <= t->worldZ + t->sizeZ) {
                    selectedTileInstance = t->instanceId;
                }
            }
        }

        // Hover tooltip
        ImGui::BeginTooltip();
        ImGui::Text("World: (%d, %d) | FloorDelta: %+d | CeilDelta: %+d",
                    wx, wz, heightMap.getFloorDelta(wx, wz), heightMap.getCeilingDelta(wx, wz));
        for (const PlacedTileRecord* t : sortedTiles) {
            if (mw.x >= t->worldX && mw.x <= t->worldX + t->sizeX &&
                mw.y >= t->worldZ && mw.y <= t->worldZ + t->sizeZ) {
                ImGui::Text("Tile #%d: %s [%s] Y=[%d..%d]",
                            t->instanceId, t->tileTypeId.c_str(), t->variantId.c_str(),
                            t->floorY, t->ceilingY);
            }
        }
        ImGui::EndTooltip();
    }

    dl->PopClipRect();
    return heightChanged;
}

} // namespace mega
