#include "editor/panels/InspectorPanel.hpp"
#include "editor/EditorTheme.hpp"
#include "editor/panels/MaterialPicker.hpp"
#include "imgui.h"
#include <algorithm>
#include <cstring>

namespace mega::editor {

namespace {

bool dragAxisFloat(const char* axisLbl, const char* id, float& val, float defaultVal,
                   ImU32 chipCol, float step, float minV, float maxV, const char* fmt = "%.2f") {
    ImGui::PushID(id);
    ImGui::PushStyleColor(ImGuiCol_Button, chipCol);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, chipCol);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, chipCol);
    ImGui::Button(axisLbl, ImVec2(18.0f, 0.0f));
    ImGui::PopStyleColor(3);
    ImGui::SameLine(0.0f, 2.0f);

    float effectiveStep = step;
    if (ImGui::GetIO().KeyShift) effectiveStep *= 0.1f;

    ImGui::SetNextItemWidth(62.0f);
    bool changed = ImGui::DragFloat("##v", &val, effectiveStep, minV, maxV, fmt);
    if (ImGui::BeginPopupContextItem("AxisCtx")) {
        if (ImGui::MenuItem("Reset to Default")) {
            val = defaultVal;
            changed = true;
        }
        ImGui::EndPopup();
    }
    ImGui::PopID();
    return changed;
}

bool blockCombo(const char* id, BlockType& b) {
    return drawMaterialSwatchCombo(id, b);
}

} // namespace

bool InspectorPanel::render(TileSetConfig& cfg, int& selectedTileIndex,
                            SelectionModel& selection, CommandStack& commands,
                            EditorEventBus& bus, GridSnapMode snapMode) {
    bool mutated = false;
    ImGui::TextUnformatted("INSPECTOR");
    ImGui::Separator();

    ImGuiTabItemFlags selTabFlags = ImGuiTabItemFlags_None;
    if (selection.revision() != lastSelRevision_) {
        lastSelRevision_ = selection.revision();
        if (!selection.empty()) selTabFlags = ImGuiTabItemFlags_SetSelected;
    }

    if (ImGui::BeginTabBar("InspectorTabs")) {
        if (ImGui::BeginTabItem("Selection", nullptr, selTabFlags)) {
            if (!cfg.tiles.empty()) {
                selectedTileIndex = std::clamp(selectedTileIndex, 0, static_cast<int>(cfg.tiles.size()) - 1);
                mutated |= renderSelectedObjectInspector(cfg.tiles[selectedTileIndex], selection, commands, bus, snapMode);
            } else {
                ImGui::TextDisabled("No active tile.");
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Tile / Set")) {
            legacyPanels_.setSelectedTileIndex(selectedTileIndex);
            TileSetConfig before = cfg;
            if (legacyPanels_.renderSidebar(cfg)) {
                TileSetConfig after = cfg;
                commands.pushApplied(std::make_unique<SnapshotCommand<TileSetConfig>>(
                    "Edit Tileset Property", &cfg, std::move(before), std::move(after),
                    [&bus]() { bus.publish(TileMutatedEvent{true}); }), true);
                mutated = true;
            }
            selectedTileIndex = legacyPanels_.selectedTileIndex();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    return mutated;
}

bool InspectorPanel::renderSelectedObjectInspector(TileTypeDef& tile, SelectionModel& selection,
                                                   CommandStack& commands, EditorEventBus& bus,
                                                   GridSnapMode snapMode) {
    if (selection.empty()) {
        ImGui::TextDisabled("Select a 3D Box, Prop, or Port in the");
        ImGui::TextDisabled("Viewport or Outliner to inspect properties.");
        return false;
    }

    if (selection.size() > 1) {
        ImGui::TextColored(ImVec4(0.36f, 0.72f, 1.0f, 1.0f), "%zu objects selected (active shown below)", selection.size());
        ImGui::Separator();
    }

    ObjectRef ref = selection.active();
    float step = std::max(0.05f, snapStepMeters(snapMode));
    bool anyEdited = false;
    bool commitInstant = false;

    auto trackContinuous = [&](bool edited) {
        if (ImGui::IsItemActivated()) {
            beforeEditSnapshot_ = tile;
            capturingEdit_ = true;
        }
        if (edited) anyEdited = true;
        if (ImGui::IsItemDeactivatedAfterEdit() && capturingEdit_) {
            TileTypeDef after = tile;
            commands.pushApplied(std::make_unique<SnapshotCommand<TileTypeDef>>(
                "Edit Transform", &tile, beforeEditSnapshot_, std::move(after),
                [&bus]() { bus.publish(TileMutatedEvent{true}); }));
            capturingEdit_ = false;
        }
    };

    TileWallBoxDef* selBox = nullptr;
    std::vector<TileWallBoxDef>* selBoxList = nullptr;
    TilePropSpawnDef* selProp = nullptr;

    if (ref.kind == ObjectKind::TileBox && ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.customBoxes.size())) {
        selBox = &tile.customBoxes[ref.subIndex];
        selBoxList = &tile.customBoxes;
    } else if (ref.kind == ObjectKind::VariantBox && ref.id < tile.variants.size() &&
               ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.variants[ref.id].extraBoxes.size())) {
        selBox = &tile.variants[ref.id].extraBoxes[ref.subIndex];
        selBoxList = &tile.variants[ref.id].extraBoxes;
    } else if (ref.kind == ObjectKind::TileProp && ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.props.size())) {
        selProp = &tile.props[ref.subIndex];
    } else if (ref.kind == ObjectKind::VariantProp && ref.id < tile.variants.size() &&
               ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.variants[ref.id].extraProps.size())) {
        selProp = &tile.variants[ref.id].extraProps[ref.subIndex];
    }

    if (selBox) {
        TileWallBoxDef& bx = *selBox;
        TileTypeDef instantBefore = tile;

        if (ref.kind == ObjectKind::VariantBox) {
            ImGui::TextColored(ImVec4(0.96f, 0.68f, 0.16f, 1.0f), "Variant: %s", tile.variants[ref.id].name.c_str());
        }

        if (ImGui::CollapsingHeader("3D Box / Wall", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ImGui::BeginTable("BoxProps", 2, ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthStretch, 0.36f);
                ImGui::TableSetupColumn("Ctrl", ImGuiTableColumnFlags_WidthStretch, 0.64f);

                ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("Name");
                ImGui::TableNextColumn();
                char nbuf[96];
                std::strncpy(nbuf, bx.name.c_str(), sizeof(nbuf) - 1);
                nbuf[sizeof(nbuf) - 1] = '\0';
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::InputText("##BoxName", nbuf, sizeof(nbuf))) { bx.name = nbuf; anyEdited = true; }
                trackContinuous(false);

                ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("Group");
                ImGui::TableNextColumn();
                char gbuf[96];
                std::strncpy(gbuf, bx.groupName.c_str(), sizeof(gbuf) - 1);
                gbuf[sizeof(gbuf) - 1] = '\0';
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::InputTextWithHint("##BoxGroup", "Prefab group (e.g. Car_01)", gbuf, sizeof(gbuf))) {
                    bx.groupName = gbuf;
                    anyEdited = true;
                }
                trackContinuous(false);

                ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("Kind");
                ImGui::TableNextColumn();
                const char* kinds[] = {"Wall", "Window", "Pillar", "FloorSlab", "Cutout"};
                int k = static_cast<int>(bx.kind);
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::Combo("##BoxKind", &k, kinds, 5)) {
                    bx.kind = static_cast<TileBoxKind>(k);
                    commitInstant = true;
                }

                ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("Shape");
                ImGui::TableNextColumn();
                const char* shapes[] = {"Box", "Arch", "L-Shape", "Sloped"};
                int sh = static_cast<int>(bx.shape);
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::Combo("##BoxShape", &sh, shapes, 4)) {
                    bx.shape = static_cast<TileBoxShape>(sh);
                    commitInstant = true;
                }

                ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("Material");
                ImGui::TableNextColumn();
                if (blockCombo("##BoxMat", bx.block)) commitInstant = true;

                ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("Flags");
                ImGui::TableNextColumn();
                if (ImGui::Checkbox("Collidable", &bx.collidable)) commitInstant = true;
                ImGui::SameLine();
                if (ImGui::Checkbox("Emissive", &bx.emissive)) commitInstant = true;

                ImGui::EndTable();
            }
        }

        if (ImGui::CollapsingHeader("Transform (m)", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::TextDisabled("Position (min corner, m)");
            bool pX = dragAxisFloat("X", "bpx", bx.pos.x, 0.0f, ThemeColors::AxisX, step, -16.0f, 32.0f);
            trackContinuous(pX); ImGui::SameLine();
            bool pY = dragAxisFloat("Y", "bpy", bx.pos.y, 0.0f, ThemeColors::AxisY, step, -8.0f, 16.0f);
            trackContinuous(pY); ImGui::SameLine();
            bool pZ = dragAxisFloat("Z", "bpz", bx.pos.z, 0.0f, ThemeColors::AxisZ, step, -16.0f, 32.0f);
            trackContinuous(pZ);

            ImGui::TextDisabled("Size (W / H / D, m)");
            bool sX = dragAxisFloat("X", "bsx", bx.size.x, 1.0f, ThemeColors::AxisX, step, 0.05f, 32.0f);
            trackContinuous(sX); ImGui::SameLine();
            bool sY = dragAxisFloat("Y", "bsy", bx.size.y, 3.0f, ThemeColors::AxisY, step, 0.05f, 16.0f);
            trackContinuous(sY); ImGui::SameLine();
            bool sZ = dragAxisFloat("Z", "bsz", bx.size.z, 0.3f, ThemeColors::AxisZ, step, 0.05f, 32.0f);
            trackContinuous(sZ);

            ImGui::SetNextItemWidth(130.0f);
            bool byaw = ImGui::DragFloat("Yaw (deg)", &bx.yawDeg, 1.0f, -360.0f, 360.0f, "%.1f deg");
            trackContinuous(byaw);
            ImGui::SameLine();
            if (ImGui::SmallButton("+90##by")) {
                bx.yawDeg = std::fmod(bx.yawDeg + 90.0f, 360.0f);
                commitInstant = true;
            }

            if (ImGui::SmallButton("Snap Box to 5cm")) {
                bx.pos = snapVec3(bx.pos, GridSnapMode::Snap5cm);
                bx.size = snapVec3(bx.size, GridSnapMode::Snap5cm);
                bx.size.x = std::max(0.05f, bx.size.x);
                bx.size.y = std::max(0.05f, bx.size.y);
                bx.size.z = std::max(0.05f, bx.size.z);
                commitInstant = true;
            }
            if (!bx.groupName.empty() && selBoxList) {
                ImGui::SameLine();
                if (ImGui::SmallButton("Select Group")) {
                    std::string grp = bx.groupName;
                    ObjectKind grpKind = ref.kind;
                    uint64_t grpId = ref.id;
                    selection.clear();
                    for (int gi = 0; gi < static_cast<int>(selBoxList->size()); ++gi) {
                        if ((*selBoxList)[gi].groupName == grp) {
                            selection.add({grpKind, grpKind == ObjectKind::VariantBox ? grpId : static_cast<uint64_t>(gi), gi});
                        }
                    }
                    bus.publish(SelectionChangedEvent{selection.active(), selection.size()});
                }
            }
        }

        if (commitInstant) {
            TileTypeDef after = tile;
            commands.pushApplied(std::make_unique<SnapshotCommand<TileTypeDef>>(
                "Edit Box " + bx.name, &tile, std::move(instantBefore), std::move(after),
                [&bus]() { bus.publish(TileMutatedEvent{true}); }));
            anyEdited = true;
        }
    } else if (selProp) {
        TilePropSpawnDef& pr = *selProp;
        TileTypeDef instantBefore = tile;

        if (ref.kind == ObjectKind::VariantProp) {
            ImGui::TextColored(ImVec4(0.96f, 0.68f, 0.16f, 1.0f), "Variant: %s", tile.variants[ref.id].name.c_str());
        }

        if (ImGui::CollapsingHeader("Prop Spawn", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ImGui::Checkbox("Exact 3D Position", &pr.useExactPos)) commitInstant = true;

            ImGui::TextDisabled("Position (m)");
            Vec3& posRef = pr.useExactPos ? pr.exactPos : pr.localOffset;
            bool pX = dragAxisFloat("X", "ppx", posRef.x, 1.0f, ThemeColors::AxisX, step, -16.0f, 32.0f);
            trackContinuous(pX); ImGui::SameLine();
            bool pY = dragAxisFloat("Y", "ppy", posRef.y, 0.0f, ThemeColors::AxisY, step, -8.0f, 16.0f);
            trackContinuous(pY); ImGui::SameLine();
            bool pZ = dragAxisFloat("Z", "ppz", posRef.z, 1.0f, ThemeColors::AxisZ, step, -16.0f, 32.0f);
            trackContinuous(pZ);

            ImGui::SetNextItemWidth(130.0f);
            bool rotE = ImGui::DragFloat("Yaw (deg)", &pr.yawDeg, 1.0f, -360.0f, 360.0f, "%.1f deg");
            trackContinuous(rotE);
            ImGui::SameLine();
            if (ImGui::SmallButton("+90")) {
                pr.yawDeg = std::fmod(pr.yawDeg + 90.0f, 360.0f);
                commitInstant = true;
            }

            ImGui::TextDisabled("Scale");
            bool sX = dragAxisFloat("X", "psx", pr.scale.x, 1.0f, ThemeColors::AxisX, 0.05f, 0.1f, 8.0f);
            trackContinuous(sX); ImGui::SameLine();
            bool sY = dragAxisFloat("Y", "psy", pr.scale.y, 1.0f, ThemeColors::AxisY, 0.05f, 0.1f, 8.0f);
            trackContinuous(sY); ImGui::SameLine();
            bool sZ = dragAxisFloat("Z", "psz", pr.scale.z, 1.0f, ThemeColors::AxisZ, 0.05f, 0.1f, 8.0f);
            trackContinuous(sZ);

            ImGui::SetNextItemWidth(130.0f);
            bool chE = ImGui::SliderFloat("Spawn Chance", &pr.spawnChance, 0.0f, 1.0f, "%.2f");
            trackContinuous(chE);

            if (pr.kind == TilePropKind::CustomModel) {
                char mbuf[160];
                std::strncpy(mbuf, pr.modelPath.c_str(), sizeof(mbuf) - 1);
                mbuf[sizeof(mbuf) - 1] = '\0';
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::InputText("OBJ Model", mbuf, sizeof(mbuf))) {
                    pr.modelPath = mbuf;
                    anyEdited = true;
                }
                trackContinuous(false);
            }
        }

        if (commitInstant) {
            TileTypeDef after = tile;
            commands.pushApplied(std::make_unique<SnapshotCommand<TileTypeDef>>(
                "Edit Prop", &tile, std::move(instantBefore), std::move(after),
                [&bus]() { bus.publish(TileMutatedEvent{true}); }));
            anyEdited = true;
        }
    } else if (ref.kind == ObjectKind::TilePort && ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.ports.size())) {
        TilePort& p = tile.ports[ref.subIndex];
        TileTypeDef instantBefore = tile;

        if (ImGui::CollapsingHeader("Tile Connection Port", ImGuiTreeNodeFlags_DefaultOpen)) {
            const char* sides[] = {"North (-Z)", "East (+X)", "South (+Z)", "West (-X)", "Up (+Y)", "Down (-Y)"};
            int sd = static_cast<int>(p.side);
            if (ImGui::Combo("Side", &sd, sides, 6)) { p.side = static_cast<PortSide>(sd); commitInstant = true; }
            if (ImGui::DragInt("Offset Along (m)", &p.offsetAlong, 0.1f, 0, 31)) commitInstant = true;
            if (p.side == PortSide::Up || p.side == PortSide::Down) {
                if (ImGui::DragInt("Offset Depth (m)", &p.offsetDepth, 0.1f, 0, 31)) commitInstant = true;
            }
            if (ImGui::DragInt("Local Y (m)", &p.localY, 0.1f, -8, 16)) commitInstant = true;
            if (ImGui::DragInt("Width (m)", &p.width, 0.1f, 1, 12)) commitInstant = true;
            if (ImGui::DragInt("Height (m)", &p.height, 0.1f, 1, 12)) commitInstant = true;
            if (ImGui::Checkbox("Required Connection", &p.required)) commitInstant = true;
        }

        if (commitInstant) {
            TileTypeDef after = tile;
            commands.pushApplied(std::make_unique<SnapshotCommand<TileTypeDef>>(
                "Edit Port", &tile, std::move(instantBefore), std::move(after),
                [&bus]() { bus.publish(TileMutatedEvent{true}); }));
            anyEdited = true;
        }
    }

    if (anyEdited) {
        bus.publish(TileMutatedEvent{false});
    }
    return anyEdited;
}

} // namespace mega::editor
