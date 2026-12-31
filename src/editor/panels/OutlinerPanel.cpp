#include "editor/panels/OutlinerPanel.hpp"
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

} // namespace

bool OutlinerPanel::render(TileSetConfig& cfg, int& selectedTileIndex,
                           SelectionModel& selection, CommandStack& commands,
                           EditorEventBus& bus) {
    bool mutated = false;

    ImGui::TextUnformatted("OUTLINER");
    ImGui::SameLine();
    if (ImGui::SmallButton("+ Tile")) {
        TileSetConfig before = cfg;
        TileTypeDef nt;
        nt.id = "custom_tile_" + std::to_string(cfg.tiles.size() + 1);
        nt.name = "Custom Tile " + std::to_string(cfg.tiles.size() + 1);
        nt.width = 6;
        nt.depth = 6;
        nt.baseFloorY = 1;
        nt.baseCeilingY = 5;
        nt.variants.push_back(TileVariantDef{});
        nt.ports.push_back(TilePort{PortSide::South, 2, 1, 0, 2, 3, "corridor_3m", false});
        cfg.tiles.push_back(nt);
        TileSetConfig after = cfg;
        int newIdx = static_cast<int>(cfg.tiles.size()) - 1;
        commands.pushApplied(std::make_unique<SnapshotCommand<TileSetConfig>>(
            "Add Tile " + nt.id, &cfg, std::move(before), std::move(after),
            [&bus]() { bus.publish(TileMutatedEvent{true}); }));
        selectedTileIndex = newIdx;
        selection.clear();
        bus.publish(ToastEvent{ToastKind::Success, "Added tile: " + nt.id, 2.0f});
        mutated = true;
    }
    if (!cfg.tiles.empty()) {
        ImGui::SameLine(0.0f, 3.0f);
        if (ImGui::SmallButton("Dup")) {
            int idx = std::clamp(selectedTileIndex, 0, static_cast<int>(cfg.tiles.size()) - 1);
            TileSetConfig before = cfg;
            TileTypeDef copy = cfg.tiles[idx];
            copy.id += "_var";
            copy.name += " (Variation)";
            cfg.tiles.push_back(copy);
            int newIdx = static_cast<int>(cfg.tiles.size()) - 1;
            TileSetConfig after = cfg;
            commands.pushApplied(std::make_unique<SnapshotCommand<TileSetConfig>>(
                "Duplicate Tile " + copy.id, &cfg, std::move(before), std::move(after),
                [&bus]() { bus.publish(TileMutatedEvent{true}); }));
            selectedTileIndex = newIdx;
            selection.clear();
            bus.publish(ToastEvent{ToastKind::Success, "Duplicated tile as " + copy.id, 2.0f});
            mutated = true;
        }
    }

    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##OutlinerFilter", "Filter tiles / objects...", filterBuf_, sizeof(filterBuf_));
    ImGui::Separator();

    // Tiles list
    float tilesH = std::min(190.0f, ImGui::GetContentRegionAvail().y * 0.38f);
    ImGui::BeginChild("OutlinerTiles", ImVec2(0.0f, tilesH), ImGuiChildFlags_None);
    if (ImGui::TreeNodeEx("Tileset Tiles", ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth)) {
        for (int i = 0; i < static_cast<int>(cfg.tiles.size()); ++i) {
            const auto& t = cfg.tiles[i];
            if (!matchesFilter(t.id + " " + t.name, filterBuf_)) continue;
            bool isActive = (i == selectedTileIndex);
            char label[160];
            std::snprintf(label, sizeof(label), "%s  (%dx%d)##tile_%d", t.id.c_str(), t.width, t.depth, i);
            if (ImGui::Selectable(label, isActive)) {
                selectedTileIndex = i;
                selection.clear();
                bus.publish(SelectionChangedEvent{selection.active(), selection.size()});
            }
            if (ImGui::BeginPopupContextItem()) {
                if (ImGui::MenuItem("Duplicate Tile")) {
                    TileSetConfig before = cfg;
                    TileTypeDef copy = cfg.tiles[i];
                    copy.id += "_var";
                    copy.name += " (Variation)";
                    cfg.tiles.push_back(copy);
                    int newIdx = static_cast<int>(cfg.tiles.size()) - 1;
                    TileSetConfig after = cfg;
                    commands.pushApplied(std::make_unique<SnapshotCommand<TileSetConfig>>(
                        "Duplicate Tile " + copy.id, &cfg, std::move(before), std::move(after),
                        [&bus]() { bus.publish(TileMutatedEvent{true}); }));
                    selectedTileIndex = newIdx;
                    selection.clear();
                    mutated = true;
                }
                if (cfg.tiles.size() > 1 && ImGui::MenuItem("Delete Tile")) {
                    TileSetConfig before = cfg;
                    std::string delId = cfg.tiles[i].id;
                    cfg.tiles.erase(cfg.tiles.begin() + i);
                    TileSetConfig after = cfg;
                    commands.pushApplied(std::make_unique<SnapshotCommand<TileSetConfig>>(
                        "Delete Tile " + delId, &cfg, std::move(before), std::move(after),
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
        ImGui::TreePop();
    }
    ImGui::EndChild();

    ImGui::Separator();

    // Active tile hierarchy
    ImGui::BeginChild("OutlinerSceneTree", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
    if (cfg.tiles.empty()) {
        ImGui::TextDisabled("No tiles in tileset.");
        ImGui::EndChild();
        return mutated;
    }

    selectedTileIndex = std::clamp(selectedTileIndex, 0, static_cast<int>(cfg.tiles.size()) - 1);
    TileTypeDef& tile = cfg.tiles[selectedTileIndex];
    ImGuiIO& io = ImGui::GetIO();

    auto handlePick = [&](ObjectRef ref, const AABB& bounds) {
        if (io.KeyCtrl) selection.toggle(ref);
        else selection.selectSingle(ref);
        bus.publish(SelectionChangedEvent{selection.active(), selection.size()});
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            bus.publish(FocusObjectEvent{ref, bounds, true});
        }
    };

    // Boxes
    char boxHeader[64];
    std::snprintf(boxHeader, sizeof(boxHeader), "3D Boxes (%zu)", tile.customBoxes.size());
    if (ImGui::TreeNodeEx(boxHeader, ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth)) {
        for (int i = 0; i < static_cast<int>(tile.customBoxes.size()); ++i) {
            const auto& bx = tile.customBoxes[i];
            if (!matchesFilter(bx.name, filterBuf_)) continue;
            ObjectRef ref{ObjectKind::TileBox, static_cast<uint64_t>(i), i};
            char row[160];
            std::snprintf(row, sizeof(row), "[Box] %s##obx_%d", bx.name.c_str(), i);
            if (ImGui::Selectable(row, selection.isSelected(ref))) {
                AABB bb{{bx.pos.x, static_cast<float>(tile.baseFloorY) + bx.pos.y, bx.pos.z},
                        {bx.pos.x + bx.size.x, static_cast<float>(tile.baseFloorY) + bx.pos.y + bx.size.y, bx.pos.z + bx.size.z}};
                handlePick(ref, bb);
            }
        }
        ImGui::TreePop();
    }

    // Props
    char propHeader[64];
    std::snprintf(propHeader, sizeof(propHeader), "Props (%zu)", tile.props.size());
    if (ImGui::TreeNodeEx(propHeader, ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth)) {
        for (int i = 0; i < static_cast<int>(tile.props.size()); ++i) {
            const auto& pr = tile.props[i];
            std::string nm = std::string(propKindShort(pr.kind)) + " #" + std::to_string(i);
            if (!matchesFilter(nm, filterBuf_)) continue;
            ObjectRef ref{ObjectKind::TileProp, static_cast<uint64_t>(i), i};
            char row[128];
            std::snprintf(row, sizeof(row), "[Prop] %s##opr_%d", nm.c_str(), i);
            if (ImGui::Selectable(row, selection.isSelected(ref))) {
                Vec3 p = pr.useExactPos
                    ? Vec3{pr.exactPos.x, static_cast<float>(tile.baseFloorY) + pr.exactPos.y, pr.exactPos.z}
                    : Vec3{tile.width * 0.5f, static_cast<float>(tile.baseFloorY), tile.depth * 0.5f};
                AABB bb{{p.x - 0.5f, p.y, p.z - 0.5f}, {p.x + 0.5f, p.y + 1.2f, p.z + 0.5f}};
                handlePick(ref, bb);
            }
        }
        ImGui::TreePop();
    }

    // Ports
    char portHeader[64];
    std::snprintf(portHeader, sizeof(portHeader), "Ports (%zu)", tile.ports.size());
    if (ImGui::TreeNodeEx(portHeader, ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth)) {
        for (int i = 0; i < static_cast<int>(tile.ports.size()); ++i) {
            const auto& p = tile.ports[i];
            std::string nm = std::string(portSideShort(p.side)) + " (" + p.portTag + ")";
            if (!matchesFilter(nm, filterBuf_)) continue;
            ObjectRef ref{ObjectKind::TilePort, static_cast<uint64_t>(i), i};
            char row[160];
            std::snprintf(row, sizeof(row), "[Port] %s##opt_%d", nm.c_str(), i);
            if (ImGui::Selectable(row, selection.isSelected(ref))) {
                AABB bb{{0.0f, static_cast<float>(tile.baseFloorY), 0.0f},
                        {static_cast<float>(tile.width), static_cast<float>(tile.baseCeilingY), static_cast<float>(tile.depth)}};
                handlePick(ref, bb);
            }
        }
        ImGui::TreePop();
    }

    // Variant-specific objects
    for (size_t vi = 0; vi < tile.variants.size(); ++vi) {
        const auto& v = tile.variants[vi];
        if (v.extraBoxes.empty() && v.extraProps.empty()) continue;
        char varHdr[128];
        std::snprintf(varHdr, sizeof(varHdr), "Variant: %s (%zu)##ovar_%zu",
                      v.name.c_str(), v.extraBoxes.size() + v.extraProps.size(), vi);
        if (ImGui::TreeNodeEx(varHdr, ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth)) {
            for (int bi = 0; bi < static_cast<int>(v.extraBoxes.size()); ++bi) {
                const auto& bx = v.extraBoxes[bi];
                if (!matchesFilter(bx.name, filterBuf_)) continue;
                ObjectRef ref{ObjectKind::VariantBox, static_cast<uint64_t>(vi), bi};
                char row[160];
                std::snprintf(row, sizeof(row), "[VarBox] %s##ovbx_%zu_%d", bx.name.c_str(), vi, bi);
                if (ImGui::Selectable(row, selection.isSelected(ref))) {
                    AABB bb{{bx.pos.x, static_cast<float>(tile.baseFloorY) + bx.pos.y, bx.pos.z},
                            {bx.pos.x + bx.size.x, static_cast<float>(tile.baseFloorY) + bx.pos.y + bx.size.y, bx.pos.z + bx.size.z}};
                    handlePick(ref, bb);
                }
            }
            for (int pi = 0; pi < static_cast<int>(v.extraProps.size()); ++pi) {
                const auto& pr = v.extraProps[pi];
                std::string nm = std::string(propKindShort(pr.kind)) + " #" + std::to_string(pi);
                if (!matchesFilter(nm, filterBuf_)) continue;
                ObjectRef ref{ObjectKind::VariantProp, static_cast<uint64_t>(vi), pi};
                char row[160];
                std::snprintf(row, sizeof(row), "[VarProp] %s##ovpr_%zu_%d", nm.c_str(), vi, pi);
                if (ImGui::Selectable(row, selection.isSelected(ref))) {
                    Vec3 p = pr.useExactPos
                        ? Vec3{pr.exactPos.x, static_cast<float>(tile.baseFloorY) + pr.exactPos.y, pr.exactPos.z}
                        : Vec3{tile.width * 0.5f, static_cast<float>(tile.baseFloorY), tile.depth * 0.5f};
                    AABB bb{{p.x - 0.5f, p.y, p.z - 0.5f}, {p.x + 0.5f, p.y + 1.2f, p.z + 0.5f}};
                    handlePick(ref, bb);
                }
            }
            ImGui::TreePop();
        }
    }

    ImGui::EndChild();
    return mutated;
}

} // namespace mega::editor
