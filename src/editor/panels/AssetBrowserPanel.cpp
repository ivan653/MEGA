#include "editor/panels/AssetBrowserPanel.hpp"
#include "editor/EditorTheme.hpp"
#include "imgui.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace mega::editor {

namespace {

ImU32 badgeColorForType(AssetType t) {
    switch (t) {
        case AssetType::Folder:         return IM_COL32(215, 168, 72, 255);
        case AssetType::TilesetJson:    return IM_COL32(59, 130, 246, 255);
        case AssetType::BiomeJson:      return IM_COL32(52, 196, 107, 255);
        case AssetType::BlueprintJson:  return IM_COL32(56, 189, 248, 255);
        case AssetType::AnimPresetJson: return IM_COL32(168, 85, 247, 255);
        case AssetType::ModelObj:       return IM_COL32(249, 115, 22, 255);
        case AssetType::TexturePng:     return IM_COL32(236, 72, 153, 255);
        case AssetType::ConfigCfg:      return IM_COL32(148, 163, 184, 255);
        default:                        return IM_COL32(120, 130, 145, 255);
    }
}

bool filterMatches(AssetType t, int filterIdx) {
    if (filterIdx == 0) return true;
    if (filterIdx == 1) return t == AssetType::TilesetJson || t == AssetType::BiomeJson;
    if (filterIdx == 2) return t == AssetType::BlueprintJson;
    if (filterIdx == 3) return t == AssetType::ModelObj || t == AssetType::MaterialMtl;
    if (filterIdx == 4) return t == AssetType::TexturePng;
    if (filterIdx == 5) return t == AssetType::ConfigCfg;
    return true;
}

} // namespace

void AssetBrowserPanel::renderFolderTree(const AssetDatabase& db, const std::string& folderRelPath) {
    const AssetEntry* self = db.findByRelPath(folderRelPath);
    std::string label = self ? self->name : folderRelPath;
    auto children = db.childrenOf(folderRelPath);
    bool hasSubFolders = false;
    for (const auto* c : children) {
        if (c->isDirectory) { hasSubFolders = true; break; }
    }

    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
    if (!hasSubFolders) flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
    if (currentFolder_ == folderRelPath) flags |= ImGuiTreeNodeFlags_Selected;

    bool opened = ImGui::TreeNodeEx(label.c_str(), flags);
    if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
        currentFolder_ = folderRelPath;
    }

    if (opened && hasSubFolders) {
        for (const auto* c : children) {
            if (c->isDirectory) {
                renderFolderTree(db, c->relPath);
            }
        }
        ImGui::TreePop();
    }
}

void AssetBrowserPanel::render(AssetDatabase& db, EditorEventBus& bus, const AssetBrowserCallbacks& cb) {
    // Top toolbar: Breadcrumb, Search, Type filters, View toggle, Refresh
    if (ImGui::SmallButton("Refresh")) {
        db.scan();
        bus.publish(ToastEvent{ToastKind::Info, "Asset database refreshed.", 1.8f});
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("+ Folder")) {
        showNewFolderPopup_ = true;
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(190.0f);
    ImGui::InputTextWithHint("##AssetSearch", "Search assets...", searchBuf_, sizeof(searchBuf_));

    ImGui::SameLine();
    const char* filters[] = {"All", "Tileset", "Blueprint", "Model", "Texture", "Config"};
    for (int i = 0; i < 6; ++i) {
        if (i > 0) ImGui::SameLine(0.0f, 3.0f);
        bool active = (typeFilterIdx_ == i);
        if (active) ImGui::PushStyleColor(ImGuiCol_Button, ThemeColors::Accent);
        if (ImGui::SmallButton(filters[i])) typeFilterIdx_ = i;
        if (active) ImGui::PopStyleColor();
    }

    ImGui::SameLine();
    if (ImGui::SmallButton(gridView_ ? "List" : "Grid")) gridView_ = !gridView_;
    ImGui::SameLine();
    ImGui::TextDisabled("| %s", currentFolder_.c_str());
    ImGui::Separator();

    // Two-pane layout: Left Folder Tree + Right Content Grid/List
    float treeW = 190.0f;
    ImGui::BeginChild("AssetTree", ImVec2(treeW, 0.0f), ImGuiChildFlags_Borders);
    ImGui::TextDisabled("FAVORITES");
    if (ImGui::Selectable("  Tilesets", currentFolder_ == "assets/world_gen")) currentFolder_ = "assets/world_gen";
    if (ImGui::Selectable("  Blueprints", currentFolder_ == "docs/blueprints")) currentFolder_ = "docs/blueprints";
    if (ImGui::Selectable("  Models", currentFolder_ == "assets/models")) currentFolder_ = "assets/models";
    ImGui::Separator();
    ImGui::TextDisabled("FOLDERS");
    for (const auto& root : db.roots()) {
        if (db.findByRelPath(root)) {
            renderFolderTree(db, root);
        }
    }
    ImGui::EndChild();

    ImGui::SameLine();

    ImGui::BeginChild("AssetContent", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
    std::vector<const AssetEntry*> items;
    if (searchBuf_[0] != '\0' || typeFilterIdx_ != 0) {
        auto all = db.search(searchBuf_);
        for (const auto* e : all) {
            if (filterMatches(e->type, typeFilterIdx_)) items.push_back(e);
        }
    } else {
        items = db.childrenOf(currentFolder_);
    }

    auto triggerOpen = [&](const AssetEntry& e) {
        if (e.isDirectory) {
            currentFolder_ = e.relPath;
            return;
        }
        if (e.type == AssetType::TilesetJson && cb.onOpenTileset) {
            cb.onOpenTileset(e.fullPath);
        } else if (e.type == AssetType::BlueprintJson && cb.onImportBlueprint) {
            cb.onImportBlueprint(e.fullPath);
        } else {
            bus.publish(ToastEvent{ToastKind::Info, "Selected: " + e.relPath, 1.8f});
        }
    };

    auto contextMenu = [&](const AssetEntry& e) {
        if (ImGui::BeginPopupContextItem()) {
            if (!e.isDirectory && e.type == AssetType::TilesetJson && ImGui::MenuItem("Open Tileset")) {
                if (cb.onOpenTileset) cb.onOpenTileset(e.fullPath);
            }
            if (!e.isDirectory && e.type == AssetType::BlueprintJson && ImGui::MenuItem("Import Blueprint into Tile")) {
                if (cb.onImportBlueprint) cb.onImportBlueprint(e.fullPath);
            }
            if (!e.isDirectory && ImGui::MenuItem("Duplicate")) {
                std::string newPath, err;
                if (db.duplicateAsset(e.relPath, &newPath, &err)) {
                    bus.publish(ToastEvent{ToastKind::Success, "Duplicated: " + newPath, 2.0f});
                } else {
                    bus.publish(ToastEvent{ToastKind::Error, "Duplicate failed: " + err, 2.5f});
                }
            }
            if (ImGui::MenuItem("Rename...")) {
                pendingOpRelPath_ = e.relPath;
                std::strncpy(renameBuf_, e.name.c_str(), sizeof(renameBuf_) - 1);
                renameBuf_[sizeof(renameBuf_) - 1] = '\0';
                showRenamePopup_ = true;
            }
            if (ImGui::MenuItem("Copy Relative Path")) {
                ImGui::SetClipboardText(e.relPath.c_str());
                bus.publish(ToastEvent{ToastKind::Info, "Copied path to clipboard.", 1.5f});
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Delete...")) {
                pendingOpRelPath_ = e.relPath;
                showDeleteConfirm_ = true;
            }
            ImGui::EndPopup();
        }
    };

    if (gridView_) {
        float availW = ImGui::GetContentRegionAvail().x;
        int cols = std::max(1, static_cast<int>(availW / (thumbSize_ + 22.0f)));
        if (ImGui::BeginTable("AssetGrid", cols)) {
            for (const auto* e : items) {
                ImGui::TableNextColumn();
                ImGui::PushID(e->relPath.c_str());
                bool selected = (selectedRelPath_ == e->relPath);
                ImVec2 cardSz(thumbSize_ + 12.0f, thumbSize_ + 18.0f);
                ImVec2 p0 = ImGui::GetCursorScreenPos();

                if (ImGui::Selectable("##card", selected, ImGuiSelectableFlags_AllowDoubleClick, cardSz)) {
                    selectedRelPath_ = e->relPath;
                    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                        triggerOpen(*e);
                    }
                }
                if (!e->isDirectory && ImGui::BeginDragDropSource()) {
                    ImGui::SetDragDropPayload("MEGA_ASSET_PATH", e->fullPath.c_str(), e->fullPath.size() + 1);
                    ImGui::Text("%s (%s)", e->name.c_str(), assetTypeName(e->type));
                    ImGui::EndDragDropSource();
                }
                contextMenu(*e);

                ImDrawList* dl = ImGui::GetWindowDrawList();
                ImU32 badgeCol = badgeColorForType(e->type);
                ImVec2 bMin(p0.x + 8.0f, p0.y + 6.0f);
                ImVec2 bMax(p0.x + cardSz.x - 8.0f, p0.y + thumbSize_ - 16.0f);
                dl->AddRectFilled(bMin, bMax, IM_COL32(22, 25, 31, 255), 4.0f);
                dl->AddRectFilled(bMin, ImVec2(bMax.x, bMin.y + 4.0f), badgeCol, 4.0f, ImDrawFlags_RoundCornersTop);
                dl->AddRect(bMin, bMax, badgeCol, 4.0f, 0, 1.0f);

                const char* tag = assetTypeName(e->type);
                ImVec2 tagSz = ImGui::CalcTextSize(tag);
                dl->AddText(ImVec2((bMin.x + bMax.x - tagSz.x) * 0.5f, (bMin.y + bMax.y - tagSz.y) * 0.5f),
                            badgeCol, tag);

                // Truncated filename below badge
                std::string shortName = e->name.size() > 13 ? (e->name.substr(0, 11) + "..") : e->name;
                dl->AddText(ImVec2(p0.x + 6.0f, bMax.y + 5.0f), IM_COL32(224, 228, 236, 255), shortName.c_str());

                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s\nType: %s\nSize: %llu bytes",
                                      e->relPath.c_str(), assetTypeName(e->type),
                                      static_cast<unsigned long long>(e->fileSize));
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    } else {
        if (ImGui::BeginTable("AssetList", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerH)) {
            ImGui::TableSetupColumn("Name");
            ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 90.0f);
            ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthFixed, 85.0f);
            ImGui::TableHeadersRow();
            for (const auto* e : items) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::PushID(e->relPath.c_str());
                bool sel = (selectedRelPath_ == e->relPath);
                if (ImGui::Selectable(e->name.c_str(), sel, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick)) {
                    selectedRelPath_ = e->relPath;
                    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) triggerOpen(*e);
                }
                contextMenu(*e);
                ImGui::TableNextColumn();
                ImGui::TextDisabled("%s", assetTypeName(e->type));
                ImGui::TableNextColumn();
                if (!e->isDirectory) ImGui::TextDisabled("%llu B", static_cast<unsigned long long>(e->fileSize));
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }
    ImGui::EndChild();

    // Popups for Create Folder, Rename, Delete Confirmation
    if (showNewFolderPopup_) { ImGui::OpenPopup("Create Folder"); showNewFolderPopup_ = false; }
    if (ImGui::BeginPopupModal("Create Folder", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Parent: %s", currentFolder_.c_str());
        ImGui::InputText("##NewFolderName", newFolderBuf_, sizeof(newFolderBuf_));
        if (ImGui::Button("Create", ImVec2(90.0f, 0.0f))) {
            std::string err;
            if (db.createFolder(currentFolder_, newFolderBuf_, &err)) {
                bus.publish(ToastEvent{ToastKind::Success, "Created folder: " + std::string(newFolderBuf_), 2.0f});
            } else {
                bus.publish(ToastEvent{ToastKind::Error, "Create folder failed: " + err, 2.5f});
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(90.0f, 0.0f))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    if (showRenamePopup_) { ImGui::OpenPopup("Rename Asset"); showRenamePopup_ = false; }
    if (ImGui::BeginPopupModal("Rename Asset", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Rename: %s", pendingOpRelPath_.c_str());
        ImGui::InputText("##RenameInput", renameBuf_, sizeof(renameBuf_));
        if (ImGui::Button("Rename", ImVec2(90.0f, 0.0f))) {
            std::string err;
            if (db.renameAsset(pendingOpRelPath_, renameBuf_, &err)) {
                bus.publish(ToastEvent{ToastKind::Success, "Renamed to " + std::string(renameBuf_), 2.0f});
            } else {
                bus.publish(ToastEvent{ToastKind::Error, "Rename failed: " + err, 2.5f});
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(90.0f, 0.0f))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    if (showDeleteConfirm_) { ImGui::OpenPopup("Confirm Delete"); showDeleteConfirm_ = false; }
    if (ImGui::BeginPopupModal("Confirm Delete", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextColored(ImVec4(0.95f, 0.35f, 0.35f, 1.0f), "Permanently delete:");
        ImGui::Text("%s", pendingOpRelPath_.c_str());
        if (ImGui::Button("Delete", ImVec2(90.0f, 0.0f))) {
            std::string err;
            if (db.deleteAsset(pendingOpRelPath_, &err)) {
                bus.publish(ToastEvent{ToastKind::Warning, "Deleted: " + pendingOpRelPath_, 2.0f});
            } else {
                bus.publish(ToastEvent{ToastKind::Error, "Delete failed: " + err, 2.5f});
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(90.0f, 0.0f))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

} // namespace mega::editor
