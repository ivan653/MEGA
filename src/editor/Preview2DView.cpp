#include "editor/Preview2DView.hpp"
#include "editor/EditorTheme.hpp"
#include "editor/panels/MaterialPicker.hpp"
#include "imgui.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace mega {

namespace {

ImU32 heightToColor(int floorY) {
    float t = std::clamp((static_cast<float>(floorY) + 8.0f) / 18.0f, 0.0f, 1.0f);
    int r = static_cast<int>(std::clamp((t - 0.35f) * 2.0f, 0.0f, 1.0f) * 210.0f) + 35;
    int g = static_cast<int>((1.0f - std::abs(t - 0.5f) * 1.7f) * 185.0f) + 40;
    int b = static_cast<int>(std::clamp((0.65f - t) * 2.0f, 0.0f, 1.0f) * 210.0f) + 35;
    return IM_COL32(r, g, b, 190);
}

ImU32 categoryToColor(TileCategory cat) {
    switch (cat) {
        case TileCategory::Corridor: return IM_COL32(62, 118, 185, 195);
        case TileCategory::Room:     return IM_COL32(72, 165, 112, 195);
        case TileCategory::Junction: return IM_COL32(195, 150, 62, 195);
        case TileCategory::Shaft:    return IM_COL32(168, 86, 192, 195);
        case TileCategory::DeadEnd:  return IM_COL32(198, 78, 78, 195);
        case TileCategory::Custom:   return IM_COL32(95, 175, 195, 195);
    }
    return IM_COL32(120, 120, 120, 190);
}

} // namespace

void Preview2DView::rotateCopiedZoneCW() {
    if (copiedZone_.empty()) return;
    int oldW = copiedZoneW_;
    int oldD = copiedZoneD_;
    for (auto& ct : copiedZone_) {
        int newRelX = oldD - (ct.relZ + ct.sizeZ);
        int newRelZ = ct.relX;
        ct.relX = newRelX;
        ct.relZ = newRelZ;
        std::swap(ct.sizeX, ct.sizeZ);
        ct.rotation90 = (ct.rotation90 + 1) & 3;
    }
    copiedZoneW_ = oldD;
    copiedZoneD_ = oldW;
}

bool Preview2DView::render(const ModularGenOutput& gen, TileSetConfig& cfg,
                           HeightMapOverride& heightMap, int& selectedTileInstance,
                           int selectedTileTypeIdx,
                           editor::CommandStack& commands, editor::EditorEventBus& bus) {
    bool changed = false;

    // Row 1: Primary 2D Tool Switcher (Select/Marquee | Room Brush | Stamp Tile | Height)
    auto toolBtn = [&](const char* label, Map2DToolMode m, ImU32 activeCol) {
        bool active = (toolMode_ == m);
        if (active) ImGui::PushStyleColor(ImGuiCol_Button, activeCol);
        if (ImGui::SmallButton(label)) {
            toolMode_ = m;
            pasteGhostActive_ = false;
            brushDragging_ = false;
        }
        if (active) ImGui::PopStyleColor();
    };
    toolBtn("Select/Zone (Q)", Map2DToolMode::SelectMarquee, editor::ThemeColors::Accent);
    ImGui::SameLine(0.0f, 3.0f);
    toolBtn("Room Brush (B)", Map2DToolMode::RoomBrush, IM_COL32(22, 163, 74, 235));
    ImGui::SameLine(0.0f, 3.0f);
    toolBtn("Stamp Tile (T)", Map2DToolMode::StampTile, IM_COL32(14, 165, 233, 235));
    ImGui::SameLine(0.0f, 3.0f);
    toolBtn("Height (H)", Map2DToolMode::HeightBrush, IM_COL32(217, 119, 6, 235));

    ImGui::SameLine(0.0f, 10.0f);
    int cm = static_cast<int>(colorMode_);
    ImGui::SetNextItemWidth(98.0f);
    if (ImGui::Combo("##2DCol", &cm, "By Height\0By Category\0")) colorMode_ = static_cast<Map2DColorMode>(cm);
    ImGui::SameLine(0.0f, 6.0f);
    ImGui::Checkbox("Ports", &showPorts_);
    ImGui::SameLine(0.0f, 4.0f);
    ImGui::Checkbox("Props", &showProps_);
    ImGui::SameLine(0.0f, 4.0f);
    ImGui::Checkbox("Labels", &showLabels_);
    ImGui::SameLine(0.0f, 8.0f);
    if (!cfg.pinnedTiles.empty()) {
        char clrBuf[48];
        std::snprintf(clrBuf, sizeof(clrBuf), "Clear Pinned (%zu)", cfg.pinnedTiles.size());
        if (ImGui::SmallButton(clrBuf)) {
            TileSetConfig before = cfg;
            cfg.pinnedTiles.clear();
            commands.pushApplied(std::make_unique<editor::SnapshotCommand<TileSetConfig>>(
                "Clear Pinned Rooms", &cfg, std::move(before), cfg,
                [&bus]() { bus.publish(editor::TileMutatedEvent{true}); }));
            changed = true;
        }
        ImGui::SameLine(0.0f, 4.0f);
    }
    if (ImGui::SmallButton("Reset Cam")) resetCamera();

    // Row 2: Context-sensitive Tool Options
    if (toolMode_ == Map2DToolMode::RoomBrush) {
        ImGui::TextColored(ImVec4(0.35f, 0.92f, 0.55f, 1.0f), "Room Brush:");
        ImGui::SameLine(0.0f, 6.0f);
        ImGui::SetNextItemWidth(65.0f);
        ImGui::DragInt("Height##2DH", &brushRoomHeight_, 0.2f, 2, 8, "%dm");
        ImGui::SameLine(0.0f, 6.0f);
        ImGui::SetNextItemWidth(65.0f);
        ImGui::DragInt("FloorY##2DFY", &brushFloorY_, 0.2f, -10, 12, "Y:%d");
        ImGui::SameLine(0.0f, 6.0f);
        editor::drawMaterialSwatchCombo("##2DWall", brushWallBlock_, 110.0f);
        ImGui::SameLine(0.0f, 4.0f);
        editor::drawMaterialSwatchCombo("##2DFloor", brushFloorBlock_, 110.0f);
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::TextDisabled("Drag LMB to paint room with walls & auto-ports | RMB Pan");
    } else if (toolMode_ == Map2DToolMode::StampTile) {
        const TileTypeDef* st = (!cfg.tiles.empty())
            ? &cfg.tiles[std::clamp(selectedTileTypeIdx, 0, static_cast<int>(cfg.tiles.size()) - 1)]
            : nullptr;
        ImGui::TextColored(ImVec4(0.35f, 0.85f, 1.0f, 1.0f), "Stamp: %s (Rot %d deg)",
                           st ? st->name.c_str() : "None", stampRot90_ * 90);
        ImGui::SameLine(0.0f, 8.0f);
        if (ImGui::SmallButton("Rotate 90 (R)")) stampRot90_ = (stampRot90_ + 1) & 3;
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::TextDisabled("LMB Stamp Silhouette | R Rotate | RMB Pan");
    } else if (toolMode_ == Map2DToolMode::HeightBrush) {
        int tgt = static_cast<int>(brushTarget_);
        ImGui::SetNextItemWidth(95.0f);
        if (ImGui::Combo("##BrushTgt", &tgt, "Floor Y\0Ceiling Y\0")) brushTarget_ = static_cast<HeightBrushTarget>(tgt);
        ImGui::SameLine(0.0f, 4.0f);
        ImGui::SetNextItemWidth(75.0f);
        ImGui::Combo("Radius##BrushRad", &brushRadiusCells_, "1x1\0""3x3\0""5x5\0");
        ImGui::SameLine(0.0f, 6.0f);
        if (ImGui::SmallButton("Clear Heights")) { heightMap.clear(); changed = true; }
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::TextDisabled("LMB +1m | Shift+LMB -1m | RMB Pan");
    } else {
        ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.35f, 1.0f), "Zone Select (%zu selected)", selectedInstances_.size());
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::TextDisabled("Drag Box Select | Ctrl+C Copy Zone | Ctrl+V Paste Ghost | R Rotate | Del Remove Pinned");
    }

    ImVec2 canvasPos = ImGui::GetCursorScreenPos();
    ImVec2 canvasSize = ImGui::GetContentRegionAvail();
    if (canvasSize.x < 50.0f) canvasSize.x = 50.0f;
    if (canvasSize.y < 50.0f) canvasSize.y = 50.0f;
    ImVec2 canvasEnd{canvasPos.x + canvasSize.x, canvasPos.y + canvasSize.y};
    ImVec2 center{canvasPos.x + canvasSize.x * 0.5f, canvasPos.y + canvasSize.y * 0.5f};

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(canvasPos, canvasEnd, IM_COL32(15, 18, 24, 255));
    dl->AddRect(canvasPos, canvasEnd, IM_COL32(62, 72, 88, 255));

    ImGui::InvisibleButton("Preview2DCanvas", canvasSize,
                           ImGuiButtonFlags_MouseButtonLeft |
                           ImGuiButtonFlags_MouseButtonRight |
                           ImGuiButtonFlags_MouseButtonMiddle);
    bool hovered = ImGui::IsItemHovered();
    ImGuiIO& io = ImGui::GetIO();

    auto worldToScreen = [&](float wx, float wz) -> ImVec2 {
        return {center.x + (wx - panX_) * pixelsPerMeter_,
                center.y + (wz - panZ_) * pixelsPerMeter_};
    };
    auto screenToWorld = [&](ImVec2 sp) -> Vec2 {
        return {panX_ + (sp.x - center.x) / pixelsPerMeter_,
                panZ_ + (sp.y - center.y) / pixelsPerMeter_};
    };

    // Keyboard shortcuts when hovered
    if (hovered && !io.WantTextInput) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            pasteGhostActive_ = false;
            brushDragging_ = false;
            marqueeActive_ = false;
        }
        if (!io.KeyCtrl) {
            if (ImGui::IsKeyPressed(ImGuiKey_Q)) { toolMode_ = Map2DToolMode::SelectMarquee; pasteGhostActive_ = false; }
            if (ImGui::IsKeyPressed(ImGuiKey_B)) { toolMode_ = Map2DToolMode::RoomBrush;     pasteGhostActive_ = false; }
            if (ImGui::IsKeyPressed(ImGuiKey_T)) { toolMode_ = Map2DToolMode::StampTile;     pasteGhostActive_ = false; }
            if (ImGui::IsKeyPressed(ImGuiKey_H)) { toolMode_ = Map2DToolMode::HeightBrush;   pasteGhostActive_ = false; }
            if (ImGui::IsKeyPressed(ImGuiKey_R)) {
                if (pasteGhostActive_) rotateCopiedZoneCW();
                else if (toolMode_ == Map2DToolMode::StampTile) stampRot90_ = (stampRot90_ + 1) & 3;
            }
        }
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C) && !selectedInstances_.empty()) {
            copiedZone_.clear();
            int minX = 1e9, minZ = 1e9, maxX = -1e9, maxZ = -1e9;
            for (const auto& t : gen.placedTiles) {
                if (!selectedInstances_.count(t.instanceId)) continue;
                minX = std::min(minX, t.worldX);
                minZ = std::min(minZ, t.worldZ);
                maxX = std::max(maxX, t.worldX + t.sizeX);
                maxZ = std::max(maxZ, t.worldZ + t.sizeZ);
            }
            for (const auto& t : gen.placedTiles) {
                if (!selectedInstances_.count(t.instanceId)) continue;
                copiedZone_.push_back({t.tileTypeId, t.worldX - minX, t.worldZ - minZ,
                                       t.sizeX, t.sizeZ, t.floorY, t.ceilingY, t.rotation90});
            }
            copiedZoneW_ = std::max(1, maxX - minX);
            copiedZoneD_ = std::max(1, maxZ - minZ);
            if (!copiedZone_.empty()) {
                bus.publish(editor::ToastEvent{editor::ToastKind::Info,
                    "Copied zone (" + std::to_string(copiedZone_.size()) + " rooms). Press Ctrl+V to paste ghost.", 2.0f});
            }
        }
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_V) && !copiedZone_.empty()) {
            pasteGhostActive_ = true;
            bus.publish(editor::ToastEvent{editor::ToastKind::Info, "Paste Zone Ghost ON: LMB Stamp, R Rotate, Esc Cancel", 2.0f});
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Delete) && !selectedInstances_.empty() && !cfg.pinnedTiles.empty()) {
            TileSetConfig before = cfg;
            size_t beforeN = cfg.pinnedTiles.size();
            cfg.pinnedTiles.erase(std::remove_if(cfg.pinnedTiles.begin(), cfg.pinnedTiles.end(), [&](const PinnedTilePlacement& pin) {
                for (const auto& t : gen.placedTiles) {
                    if (selectedInstances_.count(t.instanceId) &&
                        t.worldX == pin.worldX && t.worldZ == pin.worldZ && t.tileTypeId == pin.tileTypeId) {
                        return true;
                    }
                }
                return false;
            }), cfg.pinnedTiles.end());
            if (cfg.pinnedTiles.size() != beforeN) {
                commands.pushApplied(std::make_unique<editor::SnapshotCommand<TileSetConfig>>(
                    "Delete Pinned Rooms", &cfg, std::move(before), cfg,
                    [&bus]() { bus.publish(editor::TileMutatedEvent{true}); }));
                selectedInstances_.clear();
                changed = true;
            }
        }
    }

    // Pan & Zoom
    if (hovered) {
        if (io.MouseWheel != 0.0f) {
            float factor = (io.MouseWheel > 0.0f) ? 1.15f : (1.0f / 1.15f);
            pixelsPerMeter_ = std::clamp(pixelsPerMeter_ * factor, 3.0f, 48.0f);
        }
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Right) || ImGui::IsMouseDragging(ImGuiMouseButton_Middle)) {
            panX_ -= io.MouseDelta.x / pixelsPerMeter_;
            panZ_ -= io.MouseDelta.y / pixelsPerMeter_;
        }
    }

    dl->PushClipRect(canvasPos, canvasEnd, true);

    // Draw background metric grid (1m fine when zoomed in + 4m/16m major)
    int stepM = std::max(1, heightMap.cellSize);
    Vec2 wMin = screenToWorld(canvasPos);
    Vec2 wMax = screenToWorld(canvasEnd);
    if (pixelsPerMeter_ >= 12.0f) {
        int fx0 = static_cast<int>(std::floor(wMin.x));
        int fx1 = static_cast<int>(std::ceil(wMax.x));
        int fz0 = static_cast<int>(std::floor(wMin.y));
        int fz1 = static_cast<int>(std::ceil(wMax.y));
        for (int x = fx0; x <= fx1; ++x)
            dl->AddLine(worldToScreen(static_cast<float>(x), wMin.y), worldToScreen(static_cast<float>(x), wMax.y), IM_COL32(28, 33, 42, 110));
        for (int z = fz0; z <= fz1; ++z)
            dl->AddLine(worldToScreen(wMin.x, static_cast<float>(z)), worldToScreen(wMax.x, static_cast<float>(z)), IM_COL32(28, 33, 42, 110));
    }
    int gx0 = static_cast<int>(std::floor(wMin.x / stepM)) * stepM;
    int gx1 = static_cast<int>(std::ceil(wMax.x / stepM)) * stepM;
    int gz0 = static_cast<int>(std::floor(wMin.y / stepM)) * stepM;
    int gz1 = static_cast<int>(std::ceil(wMax.y / stepM)) * stepM;
    for (int x = gx0; x <= gx1; x += stepM)
        dl->AddLine(worldToScreen(static_cast<float>(x), wMin.y), worldToScreen(static_cast<float>(x), wMax.y),
                    (x == 0) ? IM_COL32(95, 125, 165, 180) : IM_COL32(40, 47, 58, 165));
    for (int z = gz0; z <= gz1; z += stepM)
        dl->AddLine(worldToScreen(wMin.x, static_cast<float>(z)), worldToScreen(wMax.x, static_cast<float>(z)),
                    (z == 0) ? IM_COL32(95, 125, 165, 180) : IM_COL32(40, 47, 58, 165));

    // Draw placed tiles
    std::vector<const PlacedTileRecord*> sortedTiles;
    sortedTiles.reserve(gen.placedTiles.size());
    for (const auto& t : gen.placedTiles) {
        if (t.floorY >= ySliceFilterMin_ && t.floorY <= ySliceFilterMax_) sortedTiles.push_back(&t);
    }
    std::sort(sortedTiles.begin(), sortedTiles.end(),
              [](const PlacedTileRecord* a, const PlacedTileRecord* b) { return a->floorY < b->floorY; });

    for (const PlacedTileRecord* t : sortedTiles) {
        ImVec2 p0 = worldToScreen(static_cast<float>(t->worldX), static_cast<float>(t->worldZ));
        ImVec2 p1 = worldToScreen(static_cast<float>(t->worldX + t->sizeX), static_cast<float>(t->worldZ + t->sizeZ));

        ImU32 fill = (colorMode_ == Map2DColorMode::ByHeight) ? heightToColor(t->floorY) : categoryToColor(t->category);
        bool isSel = (t->instanceId == selectedTileInstance) || selectedInstances_.count(t->instanceId);
        dl->AddRectFilled(p0, p1, fill, 2.0f);
        dl->AddRect(p0, p1, isSel ? IM_COL32(255, 230, 70, 255) : IM_COL32(210, 224, 240, 195),
                    2.0f, 0, isSel ? 2.8f : 1.2f);
        if (isSel) {
            dl->AddRectFilled(p0, p1, IM_COL32(255, 230, 70, 42), 2.0f);
        }

        if (showLabels_ && (p1.x - p0.x) > 34.0f) {
            char label[72];
            std::snprintf(label, sizeof(label), "%s\n%dx%d H:%d",
                          t->tileTypeId.c_str(), t->sizeX, t->sizeZ, t->ceilingY - t->floorY);
            dl->AddText({p0.x + 4.0f, p0.y + 3.0f}, IM_COL32(255, 255, 255, 240), label);
        }

        if (showPorts_) {
            for (const auto& port : t->ports) {
                ImVec2 pp = worldToScreen(static_cast<float>(port.worldX) + 0.5f,
                                          static_cast<float>(port.worldZ) + 0.5f);
                ImU32 pcol = (port.connectedToTile >= 0) ? IM_COL32(95, 245, 130, 255) : IM_COL32(245, 120, 90, 210);
                if (port.side == PortSide::Up || port.side == PortSide::Down)
                    dl->AddCircle(pp, 5.5f, IM_COL32(220, 120, 255, 255), 12, 2.0f);
                else
                    dl->AddCircleFilled(pp, 3.2f, pcol);
            }
        }
    }

    if (showProps_) {
        for (const auto& ls : gen.result.lootSurfaces) {
            Vec3 c = (ls.surfaceBox.min + ls.surfaceBox.max) * 0.5f;
            if (c.y < ySliceFilterMin_ || c.y > ySliceFilterMax_) continue;
            ImVec2 sp = worldToScreen(c.x, c.z);
            dl->AddRectFilled({sp.x - 2.5f, sp.y - 2.5f}, {sp.x + 2.5f, sp.y + 2.5f}, IM_COL32(255, 220, 65, 235));
        }
    }

    // Interactive tools
    if (hovered) {
        Vec2 mw = screenToWorld(io.MousePos);
        int wx = static_cast<int>(std::floor(mw.x));
        int wz = static_cast<int>(std::floor(mw.y));

        // 0. Paste Zone Ghost Silhouette (Ctrl+V)
        if (pasteGhostActive_ && !copiedZone_.empty()) {
            for (const auto& ct : copiedZone_) {
                ImVec2 g0 = worldToScreen(static_cast<float>(wx + ct.relX), static_cast<float>(wz + ct.relZ));
                ImVec2 g1 = worldToScreen(static_cast<float>(wx + ct.relX + ct.sizeX), static_cast<float>(wz + ct.relZ + ct.sizeZ));
                dl->AddRectFilled(g0, g1, IM_COL32(56, 220, 255, 68), 2.0f);
                dl->AddRect(g0, g1, IM_COL32(80, 240, 255, 245), 2.0f, 0, 2.2f);
            }
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                TileSetConfig before = cfg;
                for (const auto& ct : copiedZone_) {
                    cfg.pinnedTiles.push_back({ct.tileTypeId, wx + ct.relX, wz + ct.relZ,
                                               ct.floorY, ct.ceilingY, ct.rotation90});
                }
                commands.pushApplied(std::make_unique<editor::SnapshotCommand<TileSetConfig>>(
                    "Paste 2D Zone", &cfg, std::move(before), cfg,
                    [&bus]() { bus.publish(editor::TileMutatedEvent{true}); }));
                bus.publish(editor::ToastEvent{editor::ToastKind::Success,
                    "Stamped zone (" + std::to_string(copiedZone_.size()) + " rooms)", 1.8f});
                if (!io.KeyShift) pasteGhostActive_ = false;
                changed = true;
            }
        }
        // 1. Escapists 2 / RimWorld Room Brush
        else if (toolMode_ == Map2DToolMode::RoomBrush) {
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                brushDragging_ = true;
                brushStartX_ = wx; brushStartZ_ = wz;
                brushEndX_ = wx;   brushEndZ_ = wz;
            }
            if (brushDragging_ && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                brushEndX_ = wx; brushEndZ_ = wz;
                int rx0 = std::min(brushStartX_, brushEndX_);
                int rz0 = std::min(brushStartZ_, brushEndZ_);
                int rx1 = std::max(brushStartX_, brushEndX_) + 1;
                int rz1 = std::max(brushStartZ_, brushEndZ_) + 1;
                ImVec2 b0 = worldToScreen(static_cast<float>(rx0), static_cast<float>(rz0));
                ImVec2 b1 = worldToScreen(static_cast<float>(rx1), static_cast<float>(rz1));
                dl->AddRectFilled(b0, b1, IM_COL32(34, 197, 94, 72), 2.0f);
                dl->AddRect(b0, b1, IM_COL32(74, 245, 138, 255), 2.0f, 0, 2.5f);
                char dim[64];
                std::snprintf(dim, sizeof(dim), "%d x %d m (H=%dm)", rx1 - rx0, rz1 - rz0, brushRoomHeight_);
                dl->AddText({b0.x + 6.0f, b0.y + 6.0f}, IM_COL32(240, 255, 245, 255), dim);
            }
            if (brushDragging_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                brushDragging_ = false;
                int rx0 = std::min(brushStartX_, brushEndX_);
                int rz0 = std::min(brushStartZ_, brushEndZ_);
                int rw = std::max(brushStartX_, brushEndX_) - rx0 + 1;
                int rd = std::max(brushStartZ_, brushEndZ_) - rz0 + 1;
                if (rw >= 3 && rd >= 3) {
                    TileSetConfig before = cfg;
                    std::string rid = "painted_room_" + std::to_string(rw) + "x" + std::to_string(rd) + "_h" + std::to_string(brushRoomHeight_);
                    if (!cfg.findTile(rid)) {
                        TileTypeDef nt;
                        nt.id = rid;
                        nt.name = "Painted Room " + std::to_string(rw) + "x" + std::to_string(rd);
                        nt.category = TileCategory::Room;
                        nt.width = rw;
                        nt.depth = rd;
                        nt.baseFloorY = brushFloorY_;
                        nt.baseCeilingY = brushFloorY_ + brushRoomHeight_;
                        nt.spawnWeight = 0.0f; // Hand-painted unless user raises weight!
                        nt.ports = {
                            {PortSide::North, std::max(1, rw / 2 - 1), 0, 0, std::min(2, rw - 2), std::min(3, brushRoomHeight_ - 1), "corridor_3m", false},
                            {PortSide::South, std::max(1, rw / 2 - 1), 0, 0, std::min(2, rw - 2), std::min(3, brushRoomHeight_ - 1), "corridor_3m", false},
                            {PortSide::West,  std::max(1, rd / 2 - 1), 0, 0, std::min(2, rd - 2), std::min(3, brushRoomHeight_ - 1), "corridor_3m", false},
                            {PortSide::East,  std::max(1, rd / 2 - 1), 0, 0, std::min(2, rd - 2), std::min(3, brushRoomHeight_ - 1), "corridor_3m", false}
                        };
                        nt.variants = {{"painted", "Painted Concrete", 1.0f, brushWallBlock_, brushFloorBlock_, BlockType::DarkSteel, BlockType::RustPlate, 0, false, false, false}};
                        nt.props = {{TilePropKind::Lamp, PropAnchor::Center, {0.0f, static_cast<float>(brushRoomHeight_) - 0.4f, 0.0f}, 1.0f, 1, 1, ""}};
                        cfg.tiles.push_back(std::move(nt));
                    }
                    cfg.pinnedTiles.push_back({rid, rx0, rz0, brushFloorY_, brushFloorY_ + brushRoomHeight_, 0});
                    commands.pushApplied(std::make_unique<editor::SnapshotCommand<TileSetConfig>>(
                        "Paint Room " + rid, &cfg, std::move(before), cfg,
                        [&bus]() { bus.publish(editor::TileMutatedEvent{true}); }));
                    bus.publish(editor::ToastEvent{editor::ToastKind::Success,
                        "Painted " + std::to_string(rw) + "x" + std::to_string(rd) + "m room (H=" + std::to_string(brushRoomHeight_) + "m)", 1.8f});
                    changed = true;
                }
            }
        }
        // 2. Stamp Tile with live silhouette
        else if (toolMode_ == Map2DToolMode::StampTile && !cfg.tiles.empty()) {
            const TileTypeDef& st = cfg.tiles[std::clamp(selectedTileTypeIdx, 0, static_cast<int>(cfg.tiles.size()) - 1)];
            int sx = (stampRot90_ % 2 == 0) ? st.width : st.depth;
            int sz = (stampRot90_ % 2 == 0) ? st.depth : st.width;
            int ox = wx - sx / 2;
            int oz = wz - sz / 2;
            ImVec2 g0 = worldToScreen(static_cast<float>(ox), static_cast<float>(oz));
            ImVec2 g1 = worldToScreen(static_cast<float>(ox + sx), static_cast<float>(oz + sz));
            dl->AddRectFilled(g0, g1, IM_COL32(56, 189, 248, 72), 2.0f);
            dl->AddRect(g0, g1, IM_COL32(125, 211, 252, 255), 2.0f, 0, 2.2f);
            dl->AddText({g0.x + 5.0f, g0.y + 5.0f}, IM_COL32(235, 250, 255, 255), st.name.c_str());

            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                TileSetConfig before = cfg;
                cfg.pinnedTiles.push_back({st.id, ox, oz, st.baseFloorY, st.baseCeilingY, stampRot90_});
                commands.pushApplied(std::make_unique<editor::SnapshotCommand<TileSetConfig>>(
                    "Stamp Tile " + st.id, &cfg, std::move(before), cfg,
                    [&bus]() { bus.publish(editor::TileMutatedEvent{true}); }));
                bus.publish(editor::ToastEvent{editor::ToastKind::Success, "Stamped " + st.name, 1.5f});
                changed = true;
            }
        }
        // 3. Height Brush
        else if (toolMode_ == Map2DToolMode::HeightBrush) {
            int gx = heightMap.worldToGrid(wx);
            int gz = heightMap.worldToGrid(wz);
            ImVec2 b0 = worldToScreen(static_cast<float>((gx - brushRadiusCells_) * stepM),
                                      static_cast<float>((gz - brushRadiusCells_) * stepM));
            ImVec2 b1 = worldToScreen(static_cast<float>((gx + brushRadiusCells_ + 1) * stepM),
                                      static_cast<float>((gz + brushRadiusCells_ + 1) * stepM));
            dl->AddRect(b0, b1, IM_COL32(255, 255, 120, 220), 0.0f, 0, 2.0f);

            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                int delta = io.KeyShift ? -1 : +1;
                if (brushTarget_ == HeightBrushTarget::FloorY) heightMap.addFloorDelta(wx, wz, delta, brushRadiusCells_);
                else heightMap.addCeilingDelta(wx, wz, delta, brushRadiusCells_);
                changed = true;
            }
        }
        // 4. Select & Marquee Zone Select
        else if (toolMode_ == Map2DToolMode::SelectMarquee) {
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                marqueeActive_ = true;
                marqueeStartW_ = mw;
                marqueeEndW_ = mw;
            }
            if (marqueeActive_ && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                marqueeEndW_ = mw;
                ImVec2 m0 = worldToScreen(std::min(marqueeStartW_.x, marqueeEndW_.x), std::min(marqueeStartW_.y, marqueeEndW_.y));
                ImVec2 m1 = worldToScreen(std::max(marqueeStartW_.x, marqueeEndW_.x), std::max(marqueeStartW_.y, marqueeEndW_.y));
                dl->AddRectFilled(m0, m1, IM_COL32(59, 130, 246, 48));
                dl->AddRect(m0, m1, IM_COL32(96, 165, 250, 240), 0.0f, 0, 1.8f);
            }
            if (marqueeActive_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                marqueeActive_ = false;
                float x0 = std::min(marqueeStartW_.x, marqueeEndW_.x);
                float x1 = std::max(marqueeStartW_.x, marqueeEndW_.x);
                float z0 = std::min(marqueeStartW_.y, marqueeEndW_.y);
                float z1 = std::max(marqueeStartW_.y, marqueeEndW_.y);
                if (!io.KeyShift) selectedInstances_.clear();
                selectedTileInstance = -1;
                for (const PlacedTileRecord* t : sortedTiles) {
                    bool hit = (x1 - x0 < 0.3f && z1 - z0 < 0.3f)
                        ? (mw.x >= t->worldX && mw.x <= t->worldX + t->sizeX && mw.y >= t->worldZ && mw.y <= t->worldZ + t->sizeZ)
                        : (t->worldX <= x1 && t->worldX + t->sizeX >= x0 && t->worldZ <= z1 && t->worldZ + t->sizeZ >= z0);
                    if (hit) {
                        selectedInstances_.insert(t->instanceId);
                        selectedTileInstance = t->instanceId;
                    }
                }
            }
        }
    }

    dl->PopClipRect();
    return changed;
}

} // namespace mega
