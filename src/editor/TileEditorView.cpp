#include "editor/TileEditorView.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace mega {

namespace {

ImU32 blockPreviewColor(BlockType b) {
    switch (b) {
        case BlockType::Air:          return IM_COL32(30, 36, 46, 90);
        case BlockType::Concrete:     return IM_COL32(130, 138, 148, 225);
        case BlockType::RustPlate:    return IM_COL32(165, 95, 65, 225);
        case BlockType::HazardStripe: return IM_COL32(215, 175, 55, 225);
        case BlockType::Grate:        return IM_COL32(90, 105, 118, 225);
        case BlockType::DarkSteel:    return IM_COL32(72, 80, 92, 235);
        case BlockType::BioWall:      return IM_COL32(145, 65, 78, 225);
        case BlockType::SewerBrick:   return IM_COL32(105, 118, 88, 225);
        case BlockType::Glass:        return IM_COL32(115, 205, 235, 165);
        case BlockType::WhiteTile:    return IM_COL32(215, 222, 230, 225);
        case BlockType::WoodWarm:     return IM_COL32(168, 120, 74, 225);
        default:                      return IM_COL32(120, 132, 146, 220);
    }
}

bool drawAxisFloat(const char* label, const char* id, float& val, ImU32 chipCol, float step) {
    ImGui::PushID(id);
    ImGui::PushStyleColor(ImGuiCol_Button, chipCol);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, chipCol);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, chipCol);
    ImGui::Button(label, ImVec2(20.0f, 0.0f));
    ImGui::PopStyleColor(3);
    ImGui::SameLine(0.0f, 2.0f);
    ImGui::SetNextItemWidth(72.0f);
    bool changed = ImGui::DragFloat("##v", &val, step, -32.0f, 32.0f, "%.2f");
    ImGui::PopID();
    return changed;
}

void setCustomCell(TileTypeDef& tile, int x, int z, BlockType block, bool fullHeight) {
    for (auto& c : tile.customCells) {
        if (c.x == x && c.z == z) {
            c.block = block;
            c.fullHeight = fullHeight;
            return;
        }
    }
    tile.customCells.push_back({x, z, block, fullHeight});
}

void clearCustomCell(TileTypeDef& tile, int x, int z) {
    tile.customCells.erase(
        std::remove_if(tile.customCells.begin(), tile.customCells.end(),
                       [&](const TileCellOverride& c) { return c.x == x && c.z == z; }),
        tile.customCells.end());
}

const TileCellOverride* findCustomCell(const TileTypeDef& tile, int x, int z) {
    for (const auto& c : tile.customCells) {
        if (c.x == x && c.z == z) return &c;
    }
    return nullptr;
}

} // namespace

void TileEditorView::drawPropIcon(ImDrawList* dl, TilePropKind kind, ImVec2 p0, ImVec2 p1) {
    ImVec2 c{(p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f};
    float w = p1.x - p0.x;
    float h = p1.y - p0.y;
    float r = std::min(w, h) * 0.40f;

    switch (kind) {
        case TilePropKind::Crate: {
            dl->AddRectFilled({c.x - r, c.y - r}, {c.x + r, c.y + r}, IM_COL32(185, 130, 62, 235), 2.0f);
            dl->AddRect({c.x - r, c.y - r}, {c.x + r, c.y + r}, IM_COL32(245, 210, 140, 255), 2.0f, 0, 1.5f);
            dl->AddLine({c.x - r + 2, c.y - r + 2}, {c.x + r - 2, c.y + r - 2}, IM_COL32(115, 72, 28, 255), 1.5f);
            dl->AddLine({c.x + r - 2, c.y - r + 2}, {c.x - r + 2, c.y + r - 2}, IM_COL32(115, 72, 28, 255), 1.5f);
            break;
        }
        case TilePropKind::Cabinet:
        case TilePropKind::RareCabinet: {
            bool rare = (kind == TilePropKind::RareCabinet);
            ImU32 fill = rare ? IM_COL32(210, 165, 48, 235) : IM_COL32(115, 145, 175, 235);
            ImU32 rim  = rare ? IM_COL32(255, 235, 140, 255) : IM_COL32(205, 225, 245, 255);
            dl->AddRectFilled({c.x - r, c.y - r * 0.85f}, {c.x + r, c.y + r * 0.85f}, fill, 2.0f);
            dl->AddRect({c.x - r, c.y - r * 0.85f}, {c.x + r, c.y + r * 0.85f}, rim, 2.0f, 0, 1.5f);
            dl->AddLine({c.x, c.y - r * 0.85f}, {c.x, c.y + r * 0.85f}, rim, 1.5f);
            dl->AddCircleFilled({c.x - r * 0.25f, c.y}, 2.0f, rim);
            dl->AddCircleFilled({c.x + r * 0.25f, c.y}, 2.0f, rim);
            break;
        }
        case TilePropKind::ShelvingRack: {
            dl->AddRect({c.x - r, c.y - r}, {c.x + r, c.y + r}, IM_COL32(150, 180, 195, 255), 1.0f, 0, 1.5f);
            for (int i = -1; i <= 1; ++i) {
                float y = c.y + i * (r * 0.52f);
                dl->AddLine({c.x - r, y}, {c.x + r, y}, IM_COL32(200, 220, 235, 255), 1.5f);
            }
            break;
        }
        case TilePropKind::Locker: {
            dl->AddRectFilled({c.x - r * 0.7f, c.y - r}, {c.x + r * 0.7f, c.y + r}, IM_COL32(95, 125, 145, 235), 2.0f);
            dl->AddRect({c.x - r * 0.7f, c.y - r}, {c.x + r * 0.7f, c.y + r}, IM_COL32(190, 220, 240, 255), 2.0f, 0, 1.5f);
            dl->AddLine({c.x - r * 0.35f, c.y - r * 0.55f}, {c.x + r * 0.35f, c.y - r * 0.55f}, IM_COL32(230, 240, 250, 255), 1.2f);
            dl->AddLine({c.x - r * 0.35f, c.y - r * 0.30f}, {c.x + r * 0.35f, c.y - r * 0.30f}, IM_COL32(230, 240, 250, 255), 1.2f);
            break;
        }
        case TilePropKind::RoomDoor: {
            dl->AddLine({c.x - r, c.y + r * 0.6f}, {c.x + r, c.y + r * 0.6f}, IM_COL32(110, 215, 255, 255), 2.2f);
            dl->AddLine({c.x - r, c.y + r * 0.6f}, {c.x - r, c.y - r * 0.8f}, IM_COL32(110, 215, 255, 255), 2.2f);
            dl->PathArcTo({c.x - r, c.y + r * 0.6f}, r * 1.4f, -1.57f, 0.0f, 10);
            dl->PathStroke(IM_COL32(110, 215, 255, 180), 0, 1.4f);
            break;
        }
        case TilePropKind::Hatch: {
            dl->AddRectFilled({c.x - r, c.y - r}, {c.x + r, c.y + r}, IM_COL32(145, 92, 185, 220), 2.0f);
            dl->AddRect({c.x - r, c.y - r}, {c.x + r, c.y + r}, IM_COL32(230, 185, 255, 255), 2.0f, 0, 1.8f);
            dl->AddCircle(c, r * 0.35f, IM_COL32(245, 225, 255, 255), 10, 1.5f);
            break;
        }
        case TilePropKind::Ladder: {
            dl->AddLine({c.x - r * 0.5f, c.y - r}, {c.x - r * 0.5f, c.y + r}, IM_COL32(225, 200, 110, 255), 2.0f);
            dl->AddLine({c.x + r * 0.5f, c.y - r}, {c.x + r * 0.5f, c.y + r}, IM_COL32(225, 200, 110, 255), 2.0f);
            for (int i = -1; i <= 1; ++i) {
                float y = c.y + i * r * 0.55f;
                dl->AddLine({c.x - r * 0.5f, y}, {c.x + r * 0.5f, y}, IM_COL32(225, 200, 110, 255), 1.6f);
            }
            break;
        }
        case TilePropKind::RatBurrow: {
            dl->AddCircleFilled({c.x, c.y + r * 0.15f}, r * 0.72f, IM_COL32(55, 42, 36, 255), 12);
            dl->AddCircle({c.x, c.y + r * 0.15f}, r * 0.72f, IM_COL32(195, 130, 95, 255), 12, 1.8f);
            break;
        }
        case TilePropKind::MossPatch: {
            dl->AddCircleFilled({c.x - r * 0.35f, c.y + r * 0.1f}, r * 0.45f, IM_COL32(85, 185, 95, 235), 10);
            dl->AddCircleFilled({c.x + r * 0.30f, c.y - r * 0.15f}, r * 0.42f, IM_COL32(115, 215, 105, 235), 10);
            dl->AddCircleFilled({c.x + r * 0.10f, c.y + r * 0.35f}, r * 0.35f, IM_COL32(70, 165, 85, 235), 10);
            break;
        }
        case TilePropKind::Lamp: {
            dl->AddCircleFilled(c, r * 0.65f, IM_COL32(255, 235, 120, 240), 14);
            dl->AddCircle(c, r * 0.92f, IM_COL32(255, 245, 175, 180), 14, 1.5f);
            break;
        }
    }
}

float TileEditorView::snapStepMeters() const {
    switch (snapMode_) {
        case GridSnapMode::Snap5cm:  return 0.05f;
        case GridSnapMode::Snap25cm: return 0.25f;
        case GridSnapMode::Snap1m:   return 1.00f;
        case GridSnapMode::Free:     return 0.0f;
    }
    return 0.05f;
}

float TileEditorView::snapValue(float v) const {
    float step = snapStepMeters();
    if (step <= 0.0f) return v;
    return std::round(v / step) * step;
}

Vec3 TileEditorView::propTileLocalPos(const TileTypeDef& tile, const TilePropSpawnDef& pr) const {
    if (pr.useExactPos) return pr.exactPos;
    float cx = static_cast<float>(tile.width) * 0.5f;
    float cz = static_cast<float>(tile.depth) * 0.5f;
    Vec3 base{cx, 0.0f, cz};
    switch (pr.anchor) {
        case PropAnchor::Center:    break;
        case PropAnchor::WallNorth: base = {cx, 0.0f, 1.2f}; break;
        case PropAnchor::WallSouth: base = {cx, 0.0f, static_cast<float>(tile.depth) - 1.2f}; break;
        case PropAnchor::WallWest:  base = {1.2f, 0.0f, cz}; break;
        case PropAnchor::WallEast:  base = {static_cast<float>(tile.width) - 1.2f, 0.0f, cz}; break;
        case PropAnchor::CornerNW:  base = {1.3f, 0.0f, 1.3f}; break;
        case PropAnchor::CornerNE:  base = {static_cast<float>(tile.width) - 1.3f, 0.0f, 1.3f}; break;
        case PropAnchor::CornerSW:  base = {1.3f, 0.0f, static_cast<float>(tile.depth) - 1.3f}; break;
        case PropAnchor::CornerSE:  base = {static_cast<float>(tile.width) - 1.3f, 0.0f, static_cast<float>(tile.depth) - 1.3f}; break;
    }
    return base + pr.localOffset;
}

bool TileEditorView::renderPropPalette() {
    bool picked = false;
    ImGui::TextDisabled("Object Palette (Click icon to place):");
    ImDrawList* dl = ImGui::GetWindowDrawList();
    static constexpr TilePropKind kKinds[] = {
        TilePropKind::Crate, TilePropKind::Cabinet, TilePropKind::RareCabinet,
        TilePropKind::ShelvingRack, TilePropKind::Locker, TilePropKind::RoomDoor,
        TilePropKind::Hatch, TilePropKind::Ladder, TilePropKind::RatBurrow,
        TilePropKind::MossPatch, TilePropKind::Lamp
    };
    const float btnW = 74.0f;
    const float btnH = 44.0f;
    float availW = ImGui::GetContentRegionAvail().x;
    int cols = std::max(1, static_cast<int>(availW / (btnW + 6.0f)));

    for (int i = 0; i < static_cast<int>(std::size(kKinds)); ++i) {
        if (i % cols != 0) ImGui::SameLine(0.0f, 5.0f);
        TilePropKind k = kKinds[i];
        bool active = (tool_ == TileEditTool::PlaceProp && paletteProp_ == k);

        ImGui::PushID(5000 + i);
        ImVec2 pos = ImGui::GetCursorScreenPos();
        if (active) {
            ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(48, 108, 185, 255));
            ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(120, 195, 255, 255));
        } else {
            ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(36, 42, 52, 255));
            ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(68, 76, 90, 255));
        }
        if (ImGui::Button("##pal", ImVec2(btnW, btnH))) {
            paletteProp_ = k;
            tool_ = TileEditTool::PlaceProp;
            picked = true;
        }
        ImGui::PopStyleColor(2);

        drawPropIcon(dl, k, {pos.x + 22.0f, pos.y + 3.0f}, {pos.x + btnW - 22.0f, pos.y + 27.0f});
        const char* nm = tilePropKindName(k);
        ImVec2 ts = ImGui::CalcTextSize(nm);
        dl->AddText({pos.x + (btnW - ts.x) * 0.5f, pos.y + btnH - 15.0f},
                    IM_COL32(225, 232, 242, 235), nm);
        ImGui::PopID();
    }
    return picked;
}

bool TileEditorView::renderSelectionInspector(TileTypeDef& tile, const TileSetConfig& cfg) {
    bool dirty = false;
    ImGui::Separator();

    if (selectedPropIdx_ >= 0 && selectedPropIdx_ < static_cast<int>(tile.props.size())) {
        auto& pr = tile.props[selectedPropIdx_];
        if (!pr.useExactPos) {
            pr.exactPos = propTileLocalPos(tile, pr);
            pr.useExactPos = true;
        }
        float step = std::max(0.05f, snapStepMeters());
        ImGui::TextColored(ImVec4(0.45f, 0.82f, 1.0f, 1.0f), "Prop #%d [%s]",
                           selectedPropIdx_, tilePropKindName(pr.kind));
        ImGui::SameLine(0.0f, 12.0f);
        dirty |= drawAxisFloat("X", "px", pr.exactPos.x, IM_COL32(185, 55, 55, 255), step);
        ImGui::SameLine(0.0f, 6.0f);
        dirty |= drawAxisFloat("Y", "py", pr.exactPos.y, IM_COL32(55, 165, 75, 255), step);
        ImGui::SameLine(0.0f, 6.0f);
        dirty |= drawAxisFloat("Z", "pz", pr.exactPos.z, IM_COL32(55, 115, 205, 255), step);

        ImGui::SameLine(0.0f, 10.0f);
        ImGui::SetNextItemWidth(70.0f);
        dirty |= ImGui::DragFloat("Yaw", &pr.yawDeg, 15.0f, 0.0f, 360.0f, "%.0f deg");
        ImGui::SameLine();
        if (ImGui::SmallButton("Rot +90")) {
            pr.yawDeg = std::fmod(pr.yawDeg + 90.0f, 360.0f);
            dirty = true;
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(85.0f);
        dirty |= ImGui::SliderFloat("Chance", &pr.spawnChance, 0.0f, 1.0f, "%.2f");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(120.0f);
        const char* curLoot = pr.lootTableId.empty() ? "(None)" : pr.lootTableId.c_str();
        if (ImGui::BeginCombo("Loot##InsLoot", curLoot)) {
            if (ImGui::Selectable("(None)", pr.lootTableId.empty())) {
                pr.lootTableId.clear();
                dirty = true;
            }
            for (const auto& lt : cfg.lootTables) {
                if (ImGui::Selectable(lt.id.c_str(), pr.lootTableId == lt.id)) {
                    pr.lootTableId = lt.id;
                    dirty = true;
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("Delete Prop")) {
            tile.props.erase(tile.props.begin() + selectedPropIdx_);
            selectedPropIdx_ = -1;
            dirty = true;
        }
    } else if (selectedPortIdx_ >= 0 && selectedPortIdx_ < static_cast<int>(tile.ports.size())) {
        auto& p = tile.ports[selectedPortIdx_];
        ImGui::TextColored(ImVec4(0.45f, 0.95f, 0.65f, 1.0f), "Port #%d [%s]",
                           selectedPortIdx_, portSideName(p.side));
        ImGui::SameLine(0.0f, 10.0f);
        char tagBuf[64];
        std::strncpy(tagBuf, p.portTag.c_str(), sizeof(tagBuf) - 1);
        tagBuf[sizeof(tagBuf) - 1] = '\0';
        ImGui::SetNextItemWidth(115.0f);
        if (ImGui::InputText("Tag##Ptag", tagBuf, sizeof(tagBuf))) {
            p.portTag = tagBuf;
            dirty = true;
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(68.0f);
        dirty |= ImGui::DragInt("Offset##Poff", &p.offsetAlong, 0.1f, 1, 20);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(60.0f);
        dirty |= ImGui::DragInt("W##Pw", &p.width, 0.1f, 1, 8);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(60.0f);
        dirty |= ImGui::DragInt("H##Ph", &p.height, 0.1f, 2, 8);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(60.0f);
        dirty |= ImGui::DragInt("LocalY##Py", &p.localY, 0.1f, -4, 8);
        ImGui::SameLine();
        if (ImGui::Button("Delete Port")) {
            tile.ports.erase(tile.ports.begin() + selectedPortIdx_);
            selectedPortIdx_ = -1;
            dirty = true;
        }
    } else {
        ImGui::TextDisabled("Tip: Click a prop or port to inspect & transform. Drag props on grid (5cm / 1m snap). Press R to rotate.");
    }
    return dirty;
}

bool TileEditorView::render(TileTypeDef& tile, const TileSetConfig& cfg) {
    bool dirty = false;
    if (selectedPropIdx_ >= static_cast<int>(tile.props.size())) selectedPropIdx_ = -1;
    if (selectedPortIdx_ >= static_cast<int>(tile.ports.size())) selectedPortIdx_ = -1;

    // Top Tool Ribbon (Unity/Unreal style)
    int tInt = static_cast<int>(tool_);
    ImGui::RadioButton("1:Select/Move", &tInt, 0); ImGui::SameLine();
    ImGui::RadioButton("2:Paint Wall", &tInt, 1);  ImGui::SameLine();
    ImGui::RadioButton("3:Erase Wall", &tInt, 2);  ImGui::SameLine();
    ImGui::RadioButton("4:Place Port", &tInt, 3);  ImGui::SameLine();
    ImGui::RadioButton("5:Place Prop", &tInt, 4);
    tool_ = static_cast<TileEditTool>(tInt);

    ImGui::SameLine(0.0f, 16.0f);
    int snapInt = static_cast<int>(snapMode_);
    ImGui::SetNextItemWidth(105.0f);
    if (ImGui::Combo("Snap##GridSnap", &snapInt, "5 cm (0.05m)\0""25 cm\0""1 m (1.0m)\0Free\0")) {
        snapMode_ = static_cast<GridSnapMode>(snapInt);
    }

    // Tool-specific contextual controls
    if (tool_ == TileEditTool::PaintWall) {
        ImGui::SameLine();
        static constexpr BlockType kWallOpts[] = {
            BlockType::Concrete, BlockType::RustPlate, BlockType::DarkSteel,
            BlockType::Grate, BlockType::Glass, BlockType::SewerBrick,
            BlockType::WhiteTile, BlockType::WoodWarm, BlockType::BioWall
        };
        ImGui::SetNextItemWidth(110.0f);
        if (ImGui::BeginCombo("Material##WallMat", blockTypeName(paintBlock_))) {
            for (BlockType b : kWallOpts) {
                if (ImGui::Selectable(blockTypeName(b), b == paintBlock_)) paintBlock_ = b;
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        ImGui::Checkbox("Full Height", &paintFullHeight_);
        ImGui::SameLine();
        if (ImGui::SmallButton("Clear Custom Walls")) {
            tile.customCells.clear();
            dirty = true;
        }
    } else if (tool_ == TileEditTool::PlacePort) {
        ImGui::SameLine();
        char tagBuf[48];
        std::strncpy(tagBuf, newPortTag_.c_str(), sizeof(tagBuf) - 1);
        tagBuf[sizeof(tagBuf) - 1] = '\0';
        ImGui::SetNextItemWidth(110.0f);
        if (ImGui::InputText("Port Tag##NewPort", tagBuf, sizeof(tagBuf))) {
            newPortTag_ = tagBuf;
        }
        ImGui::SameLine();
        int vSide = (verticalPortSide_ == PortSide::Up) ? 0 : 1;
        ImGui::SetNextItemWidth(90.0f);
        if (ImGui::Combo("Interior##VPort", &vSide, "Up Shaft\0Down Shaft\0")) {
            verticalPortSide_ = (vSide == 0) ? PortSide::Up : PortSide::Down;
        }
    }

    // Visual Object Palette with icons
    renderPropPalette();

    // Reserve space for bottom inspector bar
    float inspectorH = 38.0f;
    ImVec2 canvasPos = ImGui::GetCursorScreenPos();
    ImVec2 canvasSize = ImGui::GetContentRegionAvail();
    canvasSize.y = std::max(140.0f, canvasSize.y - inspectorH);
    ImVec2 canvasEnd{canvasPos.x + canvasSize.x, canvasPos.y + canvasSize.y};
    ImVec2 origin{
        canvasPos.x + canvasSize.x * 0.5f - (static_cast<float>(tile.width) * 0.5f + panX_) * pixelsPerMeter_,
        canvasPos.y + canvasSize.y * 0.5f - (static_cast<float>(tile.depth) * 0.5f + panZ_) * pixelsPerMeter_
    };

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(canvasPos, canvasEnd, IM_COL32(20, 23, 29, 255));
    dl->AddRect(canvasPos, canvasEnd, IM_COL32(72, 82, 98, 255));

    ImGui::InvisibleButton("TileBlueprintCanvas", canvasSize,
                           ImGuiButtonFlags_MouseButtonLeft |
                           ImGuiButtonFlags_MouseButtonRight |
                           ImGuiButtonFlags_MouseButtonMiddle);
    bool hovered = ImGui::IsItemHovered();
    ImGuiIO& io = ImGui::GetIO();

    auto tileToScreen = [&](float lx, float lz) -> ImVec2 {
        return {origin.x + lx * pixelsPerMeter_, origin.y + lz * pixelsPerMeter_};
    };
    auto screenToTile = [&](ImVec2 sp) -> Vec2 {
        return {(sp.x - origin.x) / pixelsPerMeter_, (sp.y - origin.y) / pixelsPerMeter_};
    };

    // Hotkeys when canvas hovered
    if (hovered && !io.WantTextInput) {
        if (ImGui::IsKeyPressed(ImGuiKey_1)) tool_ = TileEditTool::SelectMove;
        if (ImGui::IsKeyPressed(ImGuiKey_2)) tool_ = TileEditTool::PaintWall;
        if (ImGui::IsKeyPressed(ImGuiKey_3)) tool_ = TileEditTool::EraseWall;
        if (ImGui::IsKeyPressed(ImGuiKey_4)) tool_ = TileEditTool::PlacePort;
        if (ImGui::IsKeyPressed(ImGuiKey_5)) tool_ = TileEditTool::PlaceProp;
        if (ImGui::IsKeyPressed(ImGuiKey_R) && selectedPropIdx_ >= 0 &&
            selectedPropIdx_ < static_cast<int>(tile.props.size())) {
            tile.props[selectedPropIdx_].yawDeg = std::fmod(tile.props[selectedPropIdx_].yawDeg + 90.0f, 360.0f);
            dirty = true;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Delete)) {
            if (selectedPropIdx_ >= 0 && selectedPropIdx_ < static_cast<int>(tile.props.size())) {
                tile.props.erase(tile.props.begin() + selectedPropIdx_);
                selectedPropIdx_ = -1;
                dirty = true;
            } else if (selectedPortIdx_ >= 0 && selectedPortIdx_ < static_cast<int>(tile.ports.size())) {
                tile.ports.erase(tile.ports.begin() + selectedPortIdx_);
                selectedPortIdx_ = -1;
                dirty = true;
            }
        }
        if (io.MouseWheel != 0.0f) {
            float factor = (io.MouseWheel > 0.0f) ? 1.15f : (1.0f / 1.15f);
            pixelsPerMeter_ = std::clamp(pixelsPerMeter_ * factor, 24.0f, 180.0f);
        }
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle) ||
            (tool_ != TileEditTool::PlacePort && ImGui::IsMouseDragging(ImGuiMouseButton_Right))) {
            panX_ -= io.MouseDelta.x / pixelsPerMeter_;
            panZ_ -= io.MouseDelta.y / pixelsPerMeter_;
        }
    }

    dl->PushClipRect(canvasPos, canvasEnd, true);

    // Draw tile floor & wall cells
    for (int x = 0; x < tile.width; ++x) {
        for (int z = 0; z < tile.depth; ++z) {
            ImVec2 c0 = tileToScreen(static_cast<float>(x), static_cast<float>(z));
            ImVec2 c1 = tileToScreen(static_cast<float>(x + 1), static_cast<float>(z + 1));
            bool perim = (x == 0 || x == tile.width - 1 || z == 0 || z == tile.depth - 1);
            const TileCellOverride* ov = findCustomCell(tile, x, z);

            ImU32 cellCol = perim ? IM_COL32(82, 92, 108, 225) : IM_COL32(36, 44, 54, 225);
            if (ov) {
                cellCol = blockPreviewColor(ov->block);
            }
            dl->AddRectFilled(c0, c1, cellCol);
            if (ov && !ov->fullHeight && ov->block != BlockType::Air) {
                dl->AddRect(c0, c1, IM_COL32(255, 220, 120, 210), 0.0f, 0, 2.0f);
            }
        }
    }

    // Draw 5cm sub-grid when zoomed in
    if (pixelsPerMeter_ >= 56.0f && snapMode_ == GridSnapMode::Snap5cm) {
        int stepsX = tile.width * 20;
        int stepsZ = tile.depth * 20;
        for (int i = 1; i < stepsX; ++i) {
            if (i % 20 == 0) continue;
            float x = static_cast<float>(i) * 0.05f;
            dl->AddLine(tileToScreen(x, 0.0f), tileToScreen(x, static_cast<float>(tile.depth)),
                        IM_COL32(255, 255, 255, 14));
        }
        for (int i = 1; i < stepsZ; ++i) {
            if (i % 20 == 0) continue;
            float z = static_cast<float>(i) * 0.05f;
            dl->AddLine(tileToScreen(0.0f, z), tileToScreen(static_cast<float>(tile.width), z),
                        IM_COL32(255, 255, 255, 14));
        }
    }

    // Draw 1m primary grid
    for (int x = 0; x <= tile.width; ++x) {
        dl->AddLine(tileToScreen(static_cast<float>(x), 0.0f),
                    tileToScreen(static_cast<float>(x), static_cast<float>(tile.depth)),
                    IM_COL32(160, 180, 205, 75), (x == 0 || x == tile.width) ? 2.0f : 1.0f);
    }
    for (int z = 0; z <= tile.depth; ++z) {
        dl->AddLine(tileToScreen(0.0f, static_cast<float>(z)),
                    tileToScreen(static_cast<float>(tile.width), static_cast<float>(z)),
                    IM_COL32(160, 180, 205, 75), (z == 0 || z == tile.depth) ? 2.0f : 1.0f);
    }

    // Draw 3D Ports
    for (int pi = 0; pi < static_cast<int>(tile.ports.size()); ++pi) {
        const auto& p = tile.ports[pi];
        bool sel = (pi == selectedPortIdx_);
        ImU32 pcol = sel ? IM_COL32(255, 235, 90, 255) : IM_COL32(85, 235, 160, 235);

        if (p.side == PortSide::Up || p.side == PortSide::Down) {
            ImVec2 pc = tileToScreen(static_cast<float>(p.offsetAlong) + 0.5f,
                                     static_cast<float>(p.offsetDepth) + 0.5f);
            dl->AddCircleFilled(pc, 13.0f, IM_COL32(155, 85, 225, 175), 16);
            dl->AddCircle(pc, 13.0f, sel ? IM_COL32(255, 235, 90, 255) : IM_COL32(225, 170, 255, 255), 16, 2.2f);
            dl->AddText({pc.x - 9.0f, pc.y - 7.0f}, IM_COL32(255, 255, 255, 255),
                        p.side == PortSide::Up ? "UP" : "DN");
        } else {
            ImVec2 a, b, arrowTip;
            float w = static_cast<float>(p.width);
            float off = static_cast<float>(p.offsetAlong);
            if (p.side == PortSide::North) {
                a = tileToScreen(off, 0.0f);
                b = tileToScreen(off + w, 0.0f);
                arrowTip = {(a.x + b.x) * 0.5f, a.y - 16.0f};
            } else if (p.side == PortSide::South) {
                a = tileToScreen(off, static_cast<float>(tile.depth));
                b = tileToScreen(off + w, static_cast<float>(tile.depth));
                arrowTip = {(a.x + b.x) * 0.5f, a.y + 16.0f};
            } else if (p.side == PortSide::West) {
                a = tileToScreen(0.0f, off);
                b = tileToScreen(0.0f, off + w);
                arrowTip = {a.x - 16.0f, (a.y + b.y) * 0.5f};
            } else {
                a = tileToScreen(static_cast<float>(tile.width), off);
                b = tileToScreen(static_cast<float>(tile.width), off + w);
                arrowTip = {a.x + 16.0f, (a.y + b.y) * 0.5f};
            }
            dl->AddLine(a, b, pcol, 5.5f);
            ImVec2 mid{(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f};
            dl->AddLine(mid, arrowTip, pcol, 2.5f);
            dl->AddCircleFilled(arrowTip, 4.0f, pcol);
            dl->AddText({arrowTip.x + 6.0f, arrowTip.y - 7.0f}, pcol, p.portTag.c_str());
        }
    }

    // Draw Placed Props with icons & transform gizmo on selection
    for (int i = 0; i < static_cast<int>(tile.props.size()); ++i) {
        const auto& pr = tile.props[i];
        Vec3 lp = propTileLocalPos(tile, pr);
        ImVec2 sc = tileToScreen(lp.x, lp.z);
        float half = std::clamp(pixelsPerMeter_ * 0.36f, 12.0f, 26.0f);
        bool sel = (i == selectedPropIdx_);

        if (sel) {
            dl->AddRectFilled({sc.x - half - 3, sc.y - half - 3}, {sc.x + half + 3, sc.y + half + 3},
                              IM_COL32(255, 220, 75, 55), 4.0f);
            dl->AddRect({sc.x - half - 3, sc.y - half - 3}, {sc.x + half + 3, sc.y + half + 3},
                        IM_COL32(255, 225, 85, 255), 4.0f, 0, 2.0f);
            // Unity/Unreal-style X (red) and Z (blue) move gizmo arrows
            dl->AddLine(sc, {sc.x + half + 18.0f, sc.y}, IM_COL32(235, 70, 70, 255), 2.2f);
            dl->AddLine(sc, {sc.x, sc.y + half + 18.0f}, IM_COL32(75, 145, 245, 255), 2.2f);
        }
        drawPropIcon(dl, pr.kind, {sc.x - half, sc.y - half}, {sc.x + half, sc.y + half});
        // Yaw direction tick
        float rad = pr.yawDeg * 0.01745329f;
        dl->AddLine(sc, {sc.x + std::sin(rad) * (half + 4.0f), sc.y - std::cos(rad) * (half + 4.0f)},
                    IM_COL32(255, 255, 255, 200), 1.6f);
    }

    // Handle canvas mouse interactions
    if (hovered) {
        Vec2 mt = screenToTile(io.MousePos);
        int cx = static_cast<int>(std::floor(mt.x));
        int cz = static_cast<int>(std::floor(mt.y));
        bool inTile = (cx >= 0 && cx < tile.width && cz >= 0 && cz < tile.depth);

        // Live ghost cursor for PlaceProp or PaintWall
        if (tool_ == TileEditTool::PlaceProp) {
            float sx = std::clamp(snapValue(mt.x), 0.25f, static_cast<float>(tile.width) - 0.25f);
            float sz = std::clamp(snapValue(mt.y), 0.25f, static_cast<float>(tile.depth) - 0.25f);
            ImVec2 gp = tileToScreen(sx, sz);
            float half = std::clamp(pixelsPerMeter_ * 0.36f, 12.0f, 26.0f);
            drawPropIcon(dl, paletteProp_, {gp.x - half, gp.y - half}, {gp.x + half, gp.y + half});
            dl->AddRect({gp.x - half, gp.y - half}, {gp.x + half, gp.y + half}, IM_COL32(120, 210, 255, 190), 2.0f);
        } else if ((tool_ == TileEditTool::PaintWall || tool_ == TileEditTool::EraseWall) && inTile) {
            ImVec2 c0 = tileToScreen(static_cast<float>(cx), static_cast<float>(cz));
            ImVec2 c1 = tileToScreen(static_cast<float>(cx + 1), static_cast<float>(cz + 1));
            dl->AddRect(c0, c1, tool_ == TileEditTool::PaintWall ? IM_COL32(110, 225, 255, 240)
                                                                 : IM_COL32(255, 105, 90, 240), 0.0f, 0, 2.5f);
        }

        if (tool_ == TileEditTool::SelectMove) {
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                selectedPropIdx_ = -1;
                selectedPortIdx_ = -1;
                draggingProp_ = false;
                // Hit-test props first
                for (int i = static_cast<int>(tile.props.size()) - 1; i >= 0; --i) {
                    Vec3 lp = propTileLocalPos(tile, tile.props[i]);
                    float dx = mt.x - lp.x;
                    float dz = mt.y - lp.z;
                    if (dx * dx + dz * dz <= 0.42f * 0.42f) {
                        selectedPropIdx_ = i;
                        draggingProp_ = true;
                        dragGrabOffset_ = {dx, dz};
                        if (!tile.props[i].useExactPos) {
                            tile.props[i].exactPos = lp;
                            tile.props[i].useExactPos = true;
                        }
                        break;
                    }
                }
                // Hit-test ports if no prop hit
                if (selectedPropIdx_ < 0) {
                    for (int pi = 0; pi < static_cast<int>(tile.ports.size()); ++pi) {
                        const auto& p = tile.ports[pi];
                        float px = static_cast<float>(p.offsetAlong) + 0.5f;
                        float pz = static_cast<float>(p.offsetDepth) + 0.5f;
                        if (p.side == PortSide::North) { px = p.offsetAlong + p.width * 0.5f; pz = 0.0f; }
                        else if (p.side == PortSide::South) { px = p.offsetAlong + p.width * 0.5f; pz = static_cast<float>(tile.depth); }
                        else if (p.side == PortSide::West) { px = 0.0f; pz = p.offsetAlong + p.width * 0.5f; }
                        else if (p.side == PortSide::East) { px = static_cast<float>(tile.width); pz = p.offsetAlong + p.width * 0.5f; }
                        float dx = mt.x - px;
                        float dz = mt.y - pz;
                        if (dx * dx + dz * dz <= 0.75f * 0.75f) {
                            selectedPortIdx_ = pi;
                            break;
                        }
                    }
                }
            }
            if (draggingProp_ && ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
                selectedPropIdx_ >= 0 && selectedPropIdx_ < static_cast<int>(tile.props.size())) {
                float nx = snapValue(mt.x - dragGrabOffset_.x);
                float nz = snapValue(mt.y - dragGrabOffset_.y);
                nx = std::clamp(nx, 0.25f, static_cast<float>(tile.width) - 0.25f);
                nz = std::clamp(nz, 0.25f, static_cast<float>(tile.depth) - 0.25f);
                auto& ep = tile.props[selectedPropIdx_].exactPos;
                if (std::abs(ep.x - nx) > 1e-4f || std::abs(ep.z - nz) > 1e-4f) {
                    ep.x = nx;
                    ep.z = nz;
                    dirty = true;
                }
            }
            if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
                draggingProp_ = false;
            }
        } else if (tool_ == TileEditTool::PaintWall && inTile && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            setCustomCell(tile, cx, cz, paintBlock_, paintFullHeight_);
            dirty = true;
        } else if (tool_ == TileEditTool::EraseWall && inTile && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            bool perim = (cx == 0 || cx == tile.width - 1 || cz == 0 || cz == tile.depth - 1);
            if (perim) {
                setCustomCell(tile, cx, cz, BlockType::Air, true);
            } else {
                clearCustomCell(tile, cx, cz);
            }
            dirty = true;
        } else if (tool_ == TileEditTool::PlacePort && inTile && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            TilePort np;
            np.portTag = newPortTag_;
            if (cz == 0) {
                np.side = PortSide::North;
                np.offsetAlong = std::clamp(cx, 1, std::max(1, tile.width - 3));
            } else if (cz == tile.depth - 1) {
                np.side = PortSide::South;
                np.offsetAlong = std::clamp(cx, 1, std::max(1, tile.width - 3));
            } else if (cx == 0) {
                np.side = PortSide::West;
                np.offsetAlong = std::clamp(cz, 1, std::max(1, tile.depth - 3));
            } else if (cx == tile.width - 1) {
                np.side = PortSide::East;
                np.offsetAlong = std::clamp(cz, 1, std::max(1, tile.depth - 3));
            } else {
                np.side = verticalPortSide_;
                np.offsetAlong = cx;
                np.offsetDepth = cz;
                np.width = 1;
                np.height = 1;
            }
            tile.ports.push_back(np);
            selectedPortIdx_ = static_cast<int>(tile.ports.size()) - 1;
            selectedPropIdx_ = -1;
            dirty = true;
        } else if (tool_ == TileEditTool::PlaceProp && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            TilePropSpawnDef np;
            np.kind = paletteProp_;
            np.useExactPos = true;
            np.exactPos = {
                std::clamp(snapValue(mt.x), 0.25f, static_cast<float>(tile.width) - 0.25f),
                (paletteProp_ == TilePropKind::Lamp) ? std::max(2.0f, static_cast<float>(tile.baseCeilingY - tile.baseFloorY) - 0.35f) : 0.0f,
                std::clamp(snapValue(mt.y), 0.25f, static_cast<float>(tile.depth) - 0.25f)
            };
            np.spawnChance = 1.0f;
            if (!cfg.lootTables.empty() &&
                (paletteProp_ == TilePropKind::Crate || paletteProp_ == TilePropKind::Cabinet ||
                 paletteProp_ == TilePropKind::RareCabinet || paletteProp_ == TilePropKind::ShelvingRack ||
                 paletteProp_ == TilePropKind::Locker)) {
                np.lootTableId = cfg.lootTables.front().id;
            } else {
                np.lootTableId.clear();
            }
            tile.props.push_back(np);
            selectedPropIdx_ = static_cast<int>(tile.props.size()) - 1;
            selectedPortIdx_ = -1;
            dirty = true;
        }

        // Coordinate readout pill in corner of canvas
        char coordBuf[64];
        std::snprintf(coordBuf, sizeof(coordBuf), "Tile Local: X=%.2fm  Z=%.2fm",
                      snapValue(mt.x), snapValue(mt.y));
        dl->AddRectFilled({canvasPos.x + 8, canvasEnd.y - 24}, {canvasPos.x + 235, canvasEnd.y - 6},
                          IM_COL32(14, 17, 22, 210), 3.0f);
        dl->AddText({canvasPos.x + 14, canvasEnd.y - 22}, IM_COL32(215, 228, 245, 240), coordBuf);
    }

    dl->PopClipRect();

    // Bottom inline transform inspector for selected Prop or Port
    dirty |= renderSelectionInspector(tile, cfg);
    return dirty;
}

} // namespace mega
