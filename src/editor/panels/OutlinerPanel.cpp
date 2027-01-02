#include "editor/panels/OutlinerPanel.hpp"
#include "editor/EditorTheme.hpp"
#include "editor/panels/MaterialPicker.hpp"
#include "imgui.h"
#include <algorithm>
#include <cctype>
#include <cstdio>

namespace mega::editor {

namespace {

bool matchesFilter(const std::string& text, const char* filter) {
    if (!filter || filter[0] == '\0') return true;
    std::string a = text;
    std::string b = filter;
    std::transform(a.begin(), a.end(), a.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::transform(b.begin(), b.end(), b.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return a.find(b) != std::string::npos;
}

const char* propKindShort(TilePropKind k) {
    switch (k) {
        case TilePropKind::Crate:        return "Crate";
        case TilePropKind::Cabinet:      return "Cabinet";
        case TilePropKind::RareCabinet:  return "RareCab";
        case TilePropKind::ShelvingRack: return "Shelf";
        case TilePropKind::Locker:       return "Locker";
        case TilePropKind::RoomDoor:     return "Door";
        case TilePropKind::Hatch:        return "Hatch";
        case TilePropKind::Ladder:       return "Ladder";
        case TilePropKind::RatBurrow:    return "Burrow";
        case TilePropKind::MossPatch:    return "Moss";
        case TilePropKind::Lamp:         return "Lamp";
        case TilePropKind::CustomModel:  return "Model";
    }
    return "Prop";
}

const char* portSideShort(PortSide s) {
    switch (s) {
        case PortSide::North: return "North";
        case PortSide::East:  return "East";
        case PortSide::South: return "South";
        case PortSide::West:  return "West";
        case PortSide::Up:    return "Up";
        case PortSide::Down:  return "Down";
    }
    return "Port";
}

ImU32 tileCategoryBadgeColor(TileCategory cat) {
    switch (cat) {
        case TileCategory::Corridor: return IM_COL32(66, 140, 220, 255);
        case TileCategory::Room:     return IM_COL32(52, 195, 118, 255);
        case TileCategory::Junction: return IM_COL32(235, 175, 55, 255);
        case TileCategory::Shaft:    return IM_COL32(185, 95, 225, 255);
        case TileCategory::DeadEnd:  return IM_COL32(225, 85, 85, 255);
        default:                     return IM_COL32(110, 195, 210, 255);
    }
}

void drawSmallIcon(ImDrawList* dl, ImVec2 pos, ImU32 col, int shape) {
    ImVec2 c{pos.x + 6.0f, pos.y + 7.0f};
    if (shape == 0) { // Filled square (Room / Box)
        dl->AddRectFilled({c.x - 4.5f, c.y - 4.5f}, {c.x + 4.5f, c.y + 4.5f}, col, 1.5f);
        dl->AddRect({c.x - 4.5f, c.y - 4.5f}, {c.x + 4.5f, c.y + 4.5f}, IM_COL32(240, 245, 255, 160), 1.5f);
    } else if (shape == 1) { // Diamond (Prop)
        dl->AddQuadFilled({c.x, c.y - 5.0f}, {c.x + 5.0f, c.y}, {c.x, c.y + 5.0f}, {c.x - 5.0f, c.y}, col);
    } else { // Circle (Port)
        dl->AddCircleFilled(c, 4.2f, col, 10);
    }
}

} // namespace

bool OutlinerPanel::render(TileSetConfig& cfg, int& selectedTileIndex,
                           SelectionModel& selection, CommandStack& commands,
                           EditorEventBus& bus) {
    bool mutated = false;

    ImGui::TextUnformatted("ROOMS & TILES");
    ImGui::SameLine();
    if (ImGui::SmallButton("+ Room")) {
        const auto& preset = getRoomTemplatePreset(newRoomPreset_);
        std::snprintf(newRoomName_, sizeof(newRoomName_), "%s", preset.name);
        newRoomW_ = preset.defaultWidth;
        newRoomD_ = preset.defaultDepth;
        newRoomH_ = preset.defaultHeight;
        ImGui::OpenPopup("##NewRoomTemplatePopup");
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Create a new room from an architectural preset template");
    }

    auto createRoomNow = [&](RoomTemplateKind kind, const std::string& displayName, int w, int d, int h) {
        const auto& preset = getRoomTemplatePreset(kind);
        TileSetConfig before = cfg;
        RoomTemplateParams params;
        params.kind = kind;
        params.id = makeUniqueTileId(cfg, preset.idPrefix);
        params.name = displayName.empty() ? std::string(preset.name) : displayName;
        params.width = w;
        params.depth = d;
        params.height = h;
        TileTypeDef nt = createRoomFromTemplate(params);
        cfg.tiles.push_back(nt);
        TileSetConfig after = cfg;
        int newIdx = static_cast<int>(cfg.tiles.size()) - 1;
        commands.pushApplied(std::make_unique<SnapshotCommand<TileSetConfig>>(
            "Add Room " + nt.id, &cfg, std::move(before), std::move(after),
            [&bus]() { bus.publish(TileMutatedEvent{true}); }));
        selectedTileIndex = newIdx;
        selection.clear();
        bus.publish(TileMutatedEvent{true});
        bus.publish(ToastEvent{ToastKind::Success, "Created room: " + nt.name + " (" + nt.id + ")", 2.2f});
        mutated = true;
    };

    if (ImGui::BeginPopup("##NewRoomTemplatePopup")) {
        ImGui::TextUnformatted("New Room Template");
        ImGui::Separator();

        const auto& presets = roomTemplatePresets();
        for (const auto& info : presets) {
            bool isSel = (newRoomPreset_ == info.kind);
            if (ImGui::Selectable(info.name, isSel, ImGuiSelectableFlags_DontClosePopups)) {
                newRoomPreset_ = info.kind;
                std::snprintf(newRoomName_, sizeof(newRoomName_), "%s", info.name);
                newRoomW_ = info.defaultWidth;
                newRoomD_ = info.defaultDepth;
                newRoomH_ = info.defaultHeight;
            }
            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                createRoomNow(info.kind, info.name, info.defaultWidth, info.defaultDepth, info.defaultHeight);
                ImGui::CloseCurrentPopup();
            }
        }

        const auto& activePreset = getRoomTemplatePreset(newRoomPreset_);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.68f, 0.74f, 0.82f, 1.0f));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 250.0f);
        ImGui::TextUnformatted(activePreset.description);
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();

        ImGui::Separator();
        ImGui::SetNextItemWidth(220.0f);
        ImGui::InputText("Name", newRoomName_, sizeof(newRoomName_));
        ImGui::SetNextItemWidth(64.0f);
        ImGui::DragInt("W##RoomW", &newRoomW_, 0.2f, 4, 32, "%dm");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(64.0f);
        ImGui::DragInt("D##RoomD", &newRoomD_, 0.2f, 4, 32, "%dm");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(64.0f);
        ImGui::DragInt("H##RoomH", &newRoomH_, 0.2f, 3, 12, "%dm");

        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Button, ThemeColors::Accent);
        if (ImGui::Button("Create Room", ImVec2(120.0f, 0.0f))) {
            createRoomNow(newRoomPreset_, newRoomName_, newRoomW_, newRoomD_, newRoomH_);
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor();
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(76.0f, 0.0f))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (!cfg.tiles.empty()) {
        ImGui::SameLine(0.0f, 3.0f);
        if (ImGui::SmallButton("Dup")) {
            int idx = std::clamp(selectedTileIndex, 0, static_cast<int>(cfg.tiles.size()) - 1);
            TileSetConfig before = cfg;
            TileTypeDef copy = cfg.tiles[idx];
            copy.id += "_var";
            copy.name += " (Copy)";
            cfg.tiles.push_back(copy);
            int newIdx = static_cast<int>(cfg.tiles.size()) - 1;
            TileSetConfig after = cfg;
            commands.pushApplied(std::make_unique<SnapshotCommand<TileSetConfig>>(
                "Duplicate Room " + copy.id, &cfg, std::move(before), std::move(after),
                [&bus]() { bus.publish(TileMutatedEvent{true}); }));
            selectedTileIndex = newIdx;
            selection.clear();
            bus.publish(ToastEvent{ToastKind::Success, "Duplicated room as " + copy.id, 2.0f});
            mutated = true;
        }
    }

    // Room/Tile search + category pills
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##TileFilter", "Search rooms / tiles...", tileFilterBuf_, sizeof(tileFilterBuf_));
    const char* catNames[] = {"All", "Rooms", "Corr", "Other"};
    for (int ci = 0; ci < 4; ++ci) {
        if (ci > 0) ImGui::SameLine(0.0f, 3.0f);
        bool on = (categoryFilter_ == ci);
        if (on) ImGui::PushStyleColor(ImGuiCol_Button, ThemeColors::Accent);
        if (ImGui::SmallButton(catNames[ci])) categoryFilter_ = ci;
        if (on) ImGui::PopStyleColor();
    }

    // Tiles list with color-coded category icons
    float tilesH = std::min(195.0f, ImGui::GetContentRegionAvail().y * 0.40f);
    ImGui::BeginChild("OutlinerTiles", ImVec2(0.0f, tilesH), ImGuiChildFlags_None);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (int i = 0; i < static_cast<int>(cfg.tiles.size()); ++i) {
        const auto& t = cfg.tiles[i];
        if (categoryFilter_ == 1 && t.category != TileCategory::Room) continue;
        if (categoryFilter_ == 2 && t.category != TileCategory::Corridor) continue;
        if (categoryFilter_ == 3 && (t.category == TileCategory::Room || t.category == TileCategory::Corridor)) continue;
        if (!matchesFilter(t.id + " " + t.name, tileFilterBuf_)) continue;

        bool isActive = (i == selectedTileIndex);
        ImVec2 rowPos = ImGui::GetCursorScreenPos();
        if (isActive) ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32(45, 110, 195, 165));
        char label[176];
        std::snprintf(label, sizeof(label), "    %s  (%dx%d, H%d)##tile_%d",
                      t.name.empty() ? t.id.c_str() : t.name.c_str(),
                      t.width, t.depth, std::max(1, t.baseCeilingY - t.baseFloorY), i);
        if (ImGui::Selectable(label, isActive)) {
            selectedTileIndex = i;
            selection.clear();
            bus.publish(SelectionChangedEvent{selection.active(), selection.size()});
        }
        if (isActive) ImGui::PopStyleColor();
        drawSmallIcon(dl, rowPos, tileCategoryBadgeColor(t.category), 0);

        if (ImGui::BeginPopupContextItem()) {
            if (ImGui::MenuItem("Duplicate Room")) {
                TileSetConfig before = cfg;
                TileTypeDef copy = cfg.tiles[i];
                copy.id += "_var";
                copy.name += " (Copy)";
                cfg.tiles.push_back(copy);
                int newIdx = static_cast<int>(cfg.tiles.size()) - 1;
                TileSetConfig after = cfg;
                commands.pushApplied(std::make_unique<SnapshotCommand<TileSetConfig>>(
                    "Duplicate Room " + copy.id, &cfg, std::move(before), std::move(after),
                    [&bus]() { bus.publish(TileMutatedEvent{true}); }));
                selectedTileIndex = newIdx;
                selection.clear();
                mutated = true;
            }
            if (cfg.tiles.size() > 1 && ImGui::MenuItem("Delete Room")) {
                TileSetConfig before = cfg;
                std::string delId = cfg.tiles[i].id;
                cfg.tiles.erase(cfg.tiles.begin() + i);
                TileSetConfig after = cfg;
                commands.pushApplied(std::make_unique<SnapshotCommand<TileSetConfig>>(
                    "Delete Room " + delId, &cfg, std::move(before), std::move(after),
                    [&bus]() { bus.publish(TileMutatedEvent{true}); }));
                selectedTileIndex = std::clamp(selectedTileIndex, 0, static_cast<int>(cfg.tiles.size()) - 1);
                selection.clear();
                mutated = true;
                ImGui::EndPopup();
                break;
            }
            ImGui::EndPopup();
        }
    }
    ImGui::EndChild();

    ImGui::Separator();
    ImGui::TextUnformatted("SCENE OBJECTS");
    if (!selection.empty()) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.35f, 0.88f, 1.0f, 1.0f), "(%zu sel)", selection.size());
    }
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##ObjFilter", "Search objects (wall, crate, door)...", objFilterBuf_, sizeof(objFilterBuf_));

    // Active tile hierarchy with material & type icons
    ImGui::BeginChild("OutlinerSceneTree", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
    if (cfg.tiles.empty()) {
        ImGui::TextDisabled("No tiles in tileset.");
        ImGui::EndChild();
        return mutated;
    }

    selectedTileIndex = std::clamp(selectedTileIndex, 0, static_cast<int>(cfg.tiles.size()) - 1);
    TileTypeDef& tile = cfg.tiles[selectedTileIndex];
    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* treeDl = ImGui::GetWindowDrawList();

    auto handlePick = [&](ObjectRef ref, const AABB& bounds) {
        if (io.KeyCtrl) selection.toggle(ref);
        else selection.selectSingle(ref);
        bus.publish(SelectionChangedEvent{selection.active(), selection.size()});
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            bus.publish(FocusObjectEvent{ref, bounds, true});
        }
    };

    char boxHeader[64];
    std::snprintf(boxHeader, sizeof(boxHeader), "3D Geometry (%zu)", tile.customBoxes.size());
    if (ImGui::TreeNodeEx(boxHeader, ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth)) {
        for (int i = 0; i < static_cast<int>(tile.customBoxes.size()); ++i) {
            const auto& bx = tile.customBoxes[i];
            if (!matchesFilter(bx.name + " " + bx.groupName, objFilterBuf_)) continue;
            ObjectRef ref{ObjectKind::TileBox, static_cast<uint64_t>(i), i};
            bool sel = selection.isSelected(ref);
            ImVec2 rp = ImGui::GetCursorScreenPos();
            if (sel) ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32(215, 160, 28, 170));
            char row[168];
            std::snprintf(row, sizeof(row), "    %s##obx_%d", bx.name.c_str(), i);
            if (ImGui::Selectable(row, sel)) {
                AABB bb{{bx.pos.x, static_cast<float>(tile.baseFloorY) + bx.pos.y, bx.pos.z},
                        {bx.pos.x + bx.size.x, static_cast<float>(tile.baseFloorY) + bx.pos.y + bx.size.y, bx.pos.z + bx.size.z}};
                handlePick(ref, bb);
            }
            if (sel) ImGui::PopStyleColor();
            drawSmallIcon(treeDl, rp, materialSwatchColor(bx.block), 0);
        }
        ImGui::TreePop();
    }

    char propHeader[64];
    std::snprintf(propHeader, sizeof(propHeader), "Props & Loot (%zu)", tile.props.size());
    if (ImGui::TreeNodeEx(propHeader, ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth)) {
        for (int i = 0; i < static_cast<int>(tile.props.size()); ++i) {
            const auto& pr = tile.props[i];
            std::string nm = std::string(propKindShort(pr.kind)) + " #" + std::to_string(i);
            if (!matchesFilter(nm, objFilterBuf_)) continue;
            ObjectRef ref{ObjectKind::TileProp, static_cast<uint64_t>(i), i};
            bool sel = selection.isSelected(ref);
            ImVec2 rp = ImGui::GetCursorScreenPos();
            if (sel) ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32(34, 168, 92, 175));
            char row[140];
            std::snprintf(row, sizeof(row), "    %s##opr_%d", nm.c_str(), i);
            if (ImGui::Selectable(row, sel)) {
                Vec3 p = pr.useExactPos
                    ? Vec3{pr.exactPos.x, static_cast<float>(tile.baseFloorY) + pr.exactPos.y, pr.exactPos.z}
                    : Vec3{tile.width * 0.5f, static_cast<float>(tile.baseFloorY), tile.depth * 0.5f};
                AABB bb{{p.x - 0.5f, p.y, p.z - 0.5f}, {p.x + 0.5f, p.y + 1.2f, p.z + 0.5f}};
                handlePick(ref, bb);
            }
            if (sel) ImGui::PopStyleColor();
            drawSmallIcon(treeDl, rp, IM_COL32(72, 215, 132, 255), 1);
        }
        ImGui::TreePop();
    }

    char portHeader[64];
    std::snprintf(portHeader, sizeof(portHeader), "Ports (%zu)", tile.ports.size());
    if (ImGui::TreeNodeEx(portHeader, ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth)) {
        for (int i = 0; i < static_cast<int>(tile.ports.size()); ++i) {
            const auto& p = tile.ports[i];
            std::string nm = std::string(portSideShort(p.side)) + " (" + p.portTag + ")";
            if (!matchesFilter(nm, objFilterBuf_)) continue;
            ObjectRef ref{ObjectKind::TilePort, static_cast<uint64_t>(i), i};
            bool sel = selection.isSelected(ref);
            ImVec2 rp = ImGui::GetCursorScreenPos();
            char row[168];
            std::snprintf(row, sizeof(row), "    %s##opt_%d", nm.c_str(), i);
            if (ImGui::Selectable(row, sel)) {
                AABB bb{{0.0f, static_cast<float>(tile.baseFloorY), 0.0f},
                        {static_cast<float>(tile.width), static_cast<float>(tile.baseCeilingY), static_cast<float>(tile.depth)}};
                handlePick(ref, bb);
            }
            drawSmallIcon(treeDl, rp, p.required ? IM_COL32(245, 175, 45, 255) : IM_COL32(56, 200, 240, 255), 2);
        }
        ImGui::TreePop();
    }

    for (size_t vi = 0; vi < tile.variants.size(); ++vi) {
        const auto& v = tile.variants[vi];
        if (v.extraBoxes.empty() && v.extraProps.empty()) continue;
        char varHdr[128];
        std::snprintf(varHdr, sizeof(varHdr), "Variant: %s (%zu)##ovar_%zu",
                      v.name.c_str(), v.extraBoxes.size() + v.extraProps.size(), vi);
        if (ImGui::TreeNodeEx(varHdr, ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth)) {
            for (int bi = 0; bi < static_cast<int>(v.extraBoxes.size()); ++bi) {
                const auto& bx = v.extraBoxes[bi];
                if (!matchesFilter(bx.name, objFilterBuf_)) continue;
                ObjectRef ref{ObjectKind::VariantBox, vi, bi};
                ImVec2 rp = ImGui::GetCursorScreenPos();
                char row[168];
                std::snprintf(row, sizeof(row), "    %s##ovbx_%zu_%d", bx.name.c_str(), vi, bi);
                if (ImGui::Selectable(row, selection.isSelected(ref))) {
                    AABB bb{{bx.pos.x, static_cast<float>(tile.baseFloorY) + bx.pos.y, bx.pos.z},
                            {bx.pos.x + bx.size.x, static_cast<float>(tile.baseFloorY) + bx.pos.y + bx.size.y, bx.pos.z + bx.size.z}};
                    handlePick(ref, bb);
                }
                drawSmallIcon(treeDl, rp, materialSwatchColor(bx.block), 0);
            }
            for (int pi = 0; pi < static_cast<int>(v.extraProps.size()); ++pi) {
                const auto& pr = v.extraProps[pi];
                std::string nm = std::string(propKindShort(pr.kind)) + " #" + std::to_string(pi);
                if (!matchesFilter(nm, objFilterBuf_)) continue;
                ObjectRef ref{ObjectKind::VariantProp, vi, pi};
                ImVec2 rp = ImGui::GetCursorScreenPos();
                char row[140];
                std::snprintf(row, sizeof(row), "    %s##ovpr_%zu_%d", nm.c_str(), vi, pi);
                if (ImGui::Selectable(row, selection.isSelected(ref))) {
                    Vec3 p = pr.useExactPos
                        ? Vec3{pr.exactPos.x, static_cast<float>(tile.baseFloorY) + pr.exactPos.y, pr.exactPos.z}
                        : Vec3{tile.width * 0.5f, static_cast<float>(tile.baseFloorY), tile.depth * 0.5f};
                    AABB bb{{p.x - 0.5f, p.y, p.z - 0.5f}, {p.x + 0.5f, p.y + 1.2f, p.z + 0.5f}};
                    handlePick(ref, bb);
                }
                drawSmallIcon(treeDl, rp, IM_COL32(72, 215, 132, 255), 1);
            }
            ImGui::TreePop();
        }
    }

    ImGui::EndChild();
    return mutated;
}

} // namespace mega::editor
