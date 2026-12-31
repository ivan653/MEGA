#pragma once

#include "imgui.h"
#include "world/WorldGrid.hpp"
#include <array>

namespace mega::editor {

inline ImU32 materialSwatchColor(BlockType b) {
    switch (b) {
        case BlockType::Air:              return IM_COL32(25, 28, 34, 255);
        case BlockType::Concrete:         return IM_COL32(142, 146, 152, 255);
        case BlockType::RustPlate:        return IM_COL32(146, 84, 52, 255);
        case BlockType::HazardStripe:     return IM_COL32(215, 168, 36, 255);
        case BlockType::Grate:            return IM_COL32(84, 92, 102, 255);
        case BlockType::TechPanel:        return IM_COL32(104, 120, 134, 255);
        case BlockType::ReactorGlow:      return IM_COL32(96, 235, 255, 255);
        case BlockType::DarkSteel:        return IM_COL32(58, 64, 74, 255);
        case BlockType::BioWall:          return IM_COL32(86, 108, 72, 255);
        case BlockType::SewerBrick:       return IM_COL32(102, 86, 74, 255);
        case BlockType::SewerFloor:       return IM_COL32(74, 82, 76, 255);
        case BlockType::SewerWater:       return IM_COL32(46, 118, 122, 255);
        case BlockType::SewerLamp:        return IM_COL32(140, 224, 128, 255);
        case BlockType::Glass:            return IM_COL32(138, 198, 236, 200);
        case BlockType::GreyTile:         return IM_COL32(132, 138, 146, 255);
        case BlockType::WhiteTile:        return IM_COL32(216, 220, 224, 255);
        case BlockType::GreenPaint:       return IM_COL32(74, 136, 98, 255);
        case BlockType::WhitePaint:       return IM_COL32(204, 202, 196, 255);
        case BlockType::BlackWhiteMosaic: return IM_COL32(190, 190, 196, 255);
        case BlockType::Granite:          return IM_COL32(118, 104, 98, 255);
        case BlockType::WoodWarm:         return IM_COL32(162, 114, 72, 255);
        case BlockType::WarmBulb:         return IM_COL32(255, 224, 138, 255);
        case BlockType::RedLeather:       return IM_COL32(158, 46, 46, 255);
        case BlockType::WallClock:        return IM_COL32(226, 222, 210, 255);
        case BlockType::PortraitLenin:    return IM_COL32(168, 56, 48, 255);
        case BlockType::CafeMenuBoard:    return IM_COL32(48, 54, 62, 255);
        case BlockType::GroceryGoods:     return IM_COL32(182, 142, 86, 255);
        case BlockType::BakeryGoods:      return IM_COL32(208, 166, 98, 255);
    }
    return IM_COL32(128, 128, 128, 255);
}

// Draws a patterned mini-texture swatch matching the block's visual appearance.
inline void drawMaterialPatternSwatch(ImDrawList* dl, BlockType b, ImVec2 p0, ImVec2 p1) {
    ImU32 base = materialSwatchColor(b);
    dl->AddRectFilled(p0, p1, base, 2.0f);
    float w = p1.x - p0.x;
    float h = p1.y - p0.y;
    float mx = (p0.x + p1.x) * 0.5f;
    float my = (p0.y + p1.y) * 0.5f;

    if (b == BlockType::BlackWhiteMosaic) {
        dl->AddRectFilled(p0, {mx, my}, IM_COL32(28, 30, 34, 255));
        dl->AddRectFilled({mx, my}, p1, IM_COL32(28, 30, 34, 255));
        dl->AddRectFilled({mx, p0.y}, {p1.x, my}, IM_COL32(232, 234, 238, 255));
        dl->AddRectFilled({p0.x, my}, {mx, p1.y}, IM_COL32(232, 234, 238, 255));
    } else if (b == BlockType::GreyTile || b == BlockType::WhiteTile || b == BlockType::TechPanel) {
        ImU32 seam = IM_COL32(45, 50, 58, 180);
        dl->AddLine({mx, p0.y}, {mx, p1.y}, seam, 1.0f);
        dl->AddLine({p0.x, my}, {p1.x, my}, seam, 1.0f);
    } else if (b == BlockType::WoodWarm) {
        ImU32 grain = IM_COL32(105, 68, 38, 190);
        dl->AddLine({p0.x, p0.y + h * 0.33f}, {p1.x, p0.y + h * 0.33f}, grain, 1.0f);
        dl->AddLine({p0.x, p0.y + h * 0.67f}, {p1.x, p0.y + h * 0.67f}, grain, 1.0f);
    } else if (b == BlockType::HazardStripe) {
        dl->AddTriangleFilled(p0, {mx, p0.y}, {p0.x, my}, IM_COL32(30, 30, 32, 255));
        dl->AddTriangleFilled({mx, p1.y}, p1, {p1.x, my}, IM_COL32(30, 30, 32, 255));
    } else if (b == BlockType::Grate) {
        ImU32 hole = IM_COL32(26, 30, 34, 220);
        dl->AddRectFilled({p0.x + w * 0.2f, p0.y + h * 0.2f}, {mx - 1.0f, my - 1.0f}, hole);
        dl->AddRectFilled({mx + 1.0f, p0.y + h * 0.2f}, {p1.x - w * 0.2f, my - 1.0f}, hole);
        dl->AddRectFilled({p0.x + w * 0.2f, my + 1.0f}, {mx - 1.0f, p1.y - h * 0.2f}, hole);
        dl->AddRectFilled({mx + 1.0f, my + 1.0f}, {p1.x - w * 0.2f, p1.y - h * 0.2f}, hole);
    } else if (b == BlockType::SewerBrick) {
        ImU32 mortar = IM_COL32(54, 46, 40, 200);
        dl->AddLine({p0.x, my}, {p1.x, my}, mortar, 1.0f);
        dl->AddLine({mx, p0.y}, {mx, my}, mortar, 1.0f);
    }

    dl->AddRect(p0, p1, IM_COL32(215, 222, 235, 190), 2.0f, 0, 1.0f);
}

inline const std::array<BlockType, 21>& editableBlockTypes() {
    static constexpr std::array<BlockType, 21> kBlocks = {
        BlockType::Concrete, BlockType::RustPlate, BlockType::HazardStripe,
        BlockType::Grate, BlockType::TechPanel, BlockType::ReactorGlow,
        BlockType::DarkSteel, BlockType::BioWall, BlockType::SewerBrick,
        BlockType::SewerFloor, BlockType::SewerWater, BlockType::SewerLamp,
        BlockType::Glass, BlockType::GreyTile, BlockType::WhiteTile,
        BlockType::GreenPaint, BlockType::WhitePaint, BlockType::BlackWhiteMosaic,
        BlockType::Granite, BlockType::WoodWarm, BlockType::WarmBulb
    };
    return kBlocks;
}

// Draws a patterned texture swatch + BlockType combo dropdown.
inline bool drawMaterialSwatchCombo(const char* label, BlockType& current, float width = -1.0f) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = ImGui::GetFrameHeight();
    drawMaterialPatternSwatch(dl, current, ImVec2(p.x, p.y + 2.0f), ImVec2(p.x + h - 4.0f, p.y + h - 2.0f));
    ImGui::Dummy(ImVec2(h - 2.0f, h));
    ImGui::SameLine(0.0f, 4.0f);

    if (width > 0.0f) ImGui::SetNextItemWidth(width);
    else ImGui::SetNextItemWidth(-1.0f);

    bool changed = false;
    if (ImGui::BeginCombo(label, blockTypeName(current))) {
        for (BlockType opt : editableBlockTypes()) {
            ImGui::PushID(static_cast<int>(opt));
            ImVec2 sp = ImGui::GetCursorScreenPos();
            float sh = ImGui::GetTextLineHeight();
            drawMaterialPatternSwatch(dl, opt, ImVec2(sp.x + 2.0f, sp.y + 1.0f), ImVec2(sp.x + sh + 2.0f, sp.y + sh - 1.0f));
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + sh + 8.0f);
            bool sel = (opt == current);
            if (ImGui::Selectable(blockTypeName(opt), sel)) {
                current = opt;
                changed = true;
            }
            if (sel) ImGui::SetItemDefaultFocus();
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    return changed;
}

} // namespace mega::editor
