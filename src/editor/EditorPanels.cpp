#include "editor/EditorPanels.hpp"
#include "imgui.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace mega {

namespace {

bool inputStdString(const char* label, std::string& str, size_t maxLen = 64) {
    char buf[128];
    size_t cap = std::min(maxLen, sizeof(buf) - 1);
    std::strncpy(buf, str.c_str(), cap);
    buf[cap] = '\0';
    if (ImGui::InputText(label, buf, cap + 1)) {
        str = buf;
        return true;
    }
    return false;
}

bool blockTypeCombo(const char* label, BlockType& b) {
    static constexpr BlockType kBlocks[] = {
        BlockType::Concrete, BlockType::RustPlate, BlockType::HazardStripe,
        BlockType::Grate, BlockType::TechPanel, BlockType::ReactorGlow,
        BlockType::DarkSteel, BlockType::BioWall, BlockType::SewerBrick,
        BlockType::SewerFloor, BlockType::SewerWater, BlockType::SewerLamp,
        BlockType::Glass, BlockType::GreyTile, BlockType::WhiteTile,
        BlockType::GreenPaint, BlockType::WhitePaint, BlockType::BlackWhiteMosaic,
        BlockType::Granite, BlockType::WoodWarm, BlockType::WarmBulb
    };
    bool changed = false;
    if (ImGui::BeginCombo(label, blockTypeName(b))) {
        for (BlockType opt : kBlocks) {
            bool sel = (opt == b);
            if (ImGui::Selectable(blockTypeName(opt), sel)) {
                b = opt;
                changed = true;
            }
            if (sel) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    return changed;
}

} // namespace

bool EditorPanels::renderSidebar(TileSetConfig& cfg) {
    bool dirty = false;
    if (ImGui::BeginTabBar("AuthoringTabs")) {
        if (ImGui::BeginTabItem("Tiles & Variants")) {
            dirty |= renderTilesTab(cfg);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Interactions")) {
            dirty |= renderInteractionsTab(cfg);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Tile Props")) {
            dirty |= renderPropsTab(cfg);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Loot Tables")) {
            dirty |= renderLootTab(cfg);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    return dirty;
}

bool EditorPanels::renderTilesTab(TileSetConfig& cfg) {
    bool dirty = false;

    if (ImGui::Button("+ Add Tile")) {
        TileTypeDef nt;
        nt.id = "custom_tile_" + std::to_string(cfg.tiles.size() + 1);
        nt.name = "Custom Tile " + std::to_string(cfg.tiles.size() + 1);
        nt.ports.push_back({PortSide::North, 1, 0, 0, 2, 3, "corridor_3m", false});
        nt.variants.push_back(TileVariantDef{});
        cfg.tiles.push_back(std::move(nt));
        selectedTileIdx_ = static_cast<int>(cfg.tiles.size()) - 1;
        dirty = true;
    }
    ImGui::SameLine();
    if (!cfg.tiles.empty() && ImGui::Button("Duplicate")) {
        TileTypeDef copy = cfg.tiles[selectedTileIdx_];
        copy.id += "_copy";
        copy.name += " (Copy)";
        cfg.tiles.push_back(std::move(copy));
        selectedTileIdx_ = static_cast<int>(cfg.tiles.size()) - 1;
        dirty = true;
    }
    ImGui::SameLine();
    if (cfg.tiles.size() > 1 && ImGui::Button("Delete Tile")) {
        cfg.tiles.erase(cfg.tiles.begin() + selectedTileIdx_);
        selectedTileIdx_ = std::clamp(selectedTileIdx_, 0, static_cast<int>(cfg.tiles.size()) - 1);
        dirty = true;
    }

    if (cfg.tiles.empty()) return dirty;
    selectedTileIdx_ = std::clamp(selectedTileIdx_, 0, static_cast<int>(cfg.tiles.size()) - 1);

    // Tile list selector
    if (ImGui::BeginListBox("##TileList", ImVec2(-1.0f, 120.0f))) {
        for (int i = 0; i < static_cast<int>(cfg.tiles.size()); ++i) {
            const auto& t = cfg.tiles[i];
            char row[128];
            std::snprintf(row, sizeof(row), "%s  (%dx%d, %zu ports)",
                          t.id.c_str(), t.width, t.depth, t.ports.size());
            if (ImGui::Selectable(row, i == selectedTileIdx_)) {
                selectedTileIdx_ = i;
            }
        }
        ImGui::EndListBox();
    }

    TileTypeDef& t = cfg.tiles[selectedTileIdx_];
    ImGui::SeparatorText("Tile Properties");
    dirty |= inputStdString("ID##TileId", t.id);
    dirty |= inputStdString("Name##TileName", t.name);

    int cat = static_cast<int>(t.category);
    if (ImGui::Combo("Category", &cat, "Corridor\0Room\0Junction\0Shaft\0DeadEnd\0Custom\0")) {
        t.category = static_cast<TileCategory>(cat);
        dirty = true;
    }

    // Code-first C++ Carver selector
    auto carvers = TileCarverRegistry::instance().listIds();
    if (ImGui::BeginCombo("C++ Carver", t.carverId.c_str())) {
        for (const auto& cid : carvers) {
            bool sel = (cid == t.carverId);
            if (ImGui::Selectable(cid.c_str(), sel)) {
                t.carverId = cid;
                dirty = true;
            }
        }
        ImGui::EndCombo();
    }

    dirty |= ImGui::SliderInt("Width (X)", &t.width, 3, 24);
    dirty |= ImGui::SliderInt("Depth (Z)", &t.depth, 3, 24);
    dirty |= ImGui::SliderInt("Base Floor Y", &t.baseFloorY, -12, 16);
    dirty |= ImGui::SliderInt("Base Ceiling Y", &t.baseCeilingY, t.baseFloorY + 2, 24);
    dirty |= ImGui::SliderFloat("Spawn Weight", &t.spawnWeight, 0.0f, 5.0f, "%.2f");
    dirty |= ImGui::Checkbox("Allow 90-deg Rotation", &t.allowRotation);

    // 3D Ports section
    if (ImGui::CollapsingHeader("3D Connection Ports", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (ImGui::Button("+ Add 3D Port")) {
            t.ports.push_back(TilePort{});
            dirty = true;
        }
        for (int pi = 0; pi < static_cast<int>(t.ports.size()); ++pi) {
            ImGui::PushID(pi);
            auto& p = t.ports[pi];
            int side = static_cast<int>(p.side);
            ImGui::SetNextItemWidth(85.0f);
            if (ImGui::Combo("##Side", &side, "North\0East\0South\0West\0Up\0Down\0")) {
                p.side = static_cast<PortSide>(side);
                dirty = true;
            }
            ImGui::SameLine();
            ImGui::SetNextItemWidth(110.0f);
            dirty |= inputStdString("##Tag", p.portTag, 32);
            ImGui::SameLine();
            if (ImGui::SmallButton("X")) {
                t.ports.erase(t.ports.begin() + pi);
                ImGui::PopID();
                dirty = true;
                break;
            }
            dirty |= ImGui::DragInt("Offset Along", &p.offsetAlong, 0.1f, 1, 20);
            if (p.side == PortSide::Up || p.side == PortSide::Down) {
                dirty |= ImGui::DragInt("Offset Depth", &p.offsetDepth, 0.1f, 1, 20);
            } else {
                dirty |= ImGui::DragInt("Local Y", &p.localY, 0.1f, -4, 8);
                dirty |= ImGui::DragInt("Opening W", &p.width, 0.1f, 1, 8);
                dirty |= ImGui::DragInt("Opening H", &p.height, 0.1f, 2, 8);
            }
            ImGui::Separator();
            ImGui::PopID();
        }
    }

    // Variants section
    if (ImGui::CollapsingHeader("Tile Variants (Subtypes)", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (ImGui::Button("+ Add Variant")) {
            TileVariantDef v;
            v.id = "var_" + std::to_string(t.variants.size() + 1);
            v.name = "Variant " + std::to_string(t.variants.size() + 1);
            t.variants.push_back(std::move(v));
            dirty = true;
        }
        for (int vi = 0; vi < static_cast<int>(t.variants.size()); ++vi) {
            ImGui::PushID(1000 + vi);
            auto& v = t.variants[vi];
            bool open = ImGui::TreeNode(v.id.c_str(), "%s (w=%.2f)", v.name.c_str(), v.weight);
            if (t.variants.size() > 1) {
                ImGui::SameLine();
                if (ImGui::SmallButton("Remove")) {
                    if (open) ImGui::TreePop();
                    t.variants.erase(t.variants.begin() + vi);
                    ImGui::PopID();
                    dirty = true;
                    break;
                }
            }
            if (open) {
                dirty |= inputStdString("Variant ID", v.id);
                dirty |= inputStdString("Variant Name", v.name);
                dirty |= ImGui::SliderFloat("Weight", &v.weight, 0.0f, 5.0f, "%.2f");
                dirty |= blockTypeCombo("Wall Block", v.wallBlock);
                dirty |= blockTypeCombo("Floor Block", v.floorBlock);
                dirty |= blockTypeCombo("Ceiling Block", v.ceilingBlock);
                dirty |= blockTypeCombo("Trim Block", v.trimBlock);
                dirty |= ImGui::SliderInt("Height Delta", &v.heightDelta, -2, 8);
                dirty |= ImGui::Checkbox("Drainage Channel", &v.hasDrainageChannel);
                ImGui::SameLine();
                dirty |= ImGui::Checkbox("Pillars", &v.hasPillars);
                ImGui::SameLine();
                dirty |= ImGui::Checkbox("Windows", &v.hasWindows);
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
    }

    return dirty;
}

bool EditorPanels::renderInteractionsTab(TileSetConfig& cfg) {
    bool dirty = false;
    if (ImGui::Button("+ Add Interaction Rule")) {
        cfg.interactions.push_back(TileInteractionRule{});
        dirty = true;
    }
    ImGui::TextDisabled("Use '*' as wildcard for any tile type or port tag.");
    ImGui::Separator();

    for (int i = 0; i < static_cast<int>(cfg.interactions.size()); ++i) {
        ImGui::PushID(2000 + i);
        auto& r = cfg.interactions[i];
        char hdr[128];
        std::snprintf(hdr, sizeof(hdr), "[%s] %s:%s <-> %s:%s",
                      r.allowed ? "ALLOW" : "DENY",
                      r.tileTypeA.c_str(), r.portTagA.c_str(),
                      r.tileTypeB.c_str(), r.portTagB.c_str());
        bool open = ImGui::TreeNode("##Rule", "%s", hdr);
        ImGui::SameLine();
        if (ImGui::SmallButton("Delete")) {
            if (open) ImGui::TreePop();
            cfg.interactions.erase(cfg.interactions.begin() + i);
            ImGui::PopID();
            dirty = true;
            break;
        }
        if (open) {
            dirty |= inputStdString("Tile Type A", r.tileTypeA);
            dirty |= inputStdString("Port Tag A", r.portTagA);
            dirty |= inputStdString("Tile Type B", r.tileTypeB);
            dirty |= inputStdString("Port Tag B", r.portTagB);
            dirty |= ImGui::Checkbox("Allowed", &r.allowed);
            dirty |= ImGui::SliderFloat("Weight Multiplier", &r.weightMultiplier, 0.0f, 5.0f, "%.2f");
            dirty |= ImGui::SliderInt("Min Hop Distance", &r.minDistanceBetween, 0, 12);
            dirty |= ImGui::SliderFloat("Door Spawn Chance", &r.doorSpawnChance, 0.0f, 1.0f, "%.2f");
            dirty |= ImGui::SliderFloat("Locked Door Chance", &r.lockedDoorChance, 0.0f, 1.0f, "%.2f");
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    return dirty;
}

bool EditorPanels::renderPropsTab(TileSetConfig& cfg) {
    bool dirty = false;
    if (cfg.tiles.empty()) return false;
    selectedTileIdx_ = std::clamp(selectedTileIdx_, 0, static_cast<int>(cfg.tiles.size()) - 1);

    if (ImGui::BeginCombo("Target Tile", cfg.tiles[selectedTileIdx_].id.c_str())) {
        for (int i = 0; i < static_cast<int>(cfg.tiles.size()); ++i) {
            if (ImGui::Selectable(cfg.tiles[i].id.c_str(), i == selectedTileIdx_)) {
                selectedTileIdx_ = i;
            }
        }
        ImGui::EndCombo();
    }

    TileTypeDef& t = cfg.tiles[selectedTileIdx_];
    if (ImGui::Button("+ Add Prop Spawn")) {
        t.props.push_back(TilePropSpawnDef{});
        dirty = true;
    }
    ImGui::Separator();

    for (int i = 0; i < static_cast<int>(t.props.size()); ++i) {
        ImGui::PushID(3000 + i);
        auto& pr = t.props[i];
        char hdr[96];
        std::snprintf(hdr, sizeof(hdr), "%s @ %s (%.0f%%)",
                      tilePropKindName(pr.kind), propAnchorName(pr.anchor), pr.spawnChance * 100.0f);
        bool open = ImGui::TreeNode("##Prop", "%s", hdr);
        ImGui::SameLine();
        if (ImGui::SmallButton("Delete")) {
            if (open) ImGui::TreePop();
            t.props.erase(t.props.begin() + i);
            ImGui::PopID();
            dirty = true;
            break;
        }
        if (open) {
            int kind = static_cast<int>(pr.kind);
            if (ImGui::Combo("Prop Kind", &kind,
                             "Crate\0Cabinet\0RareCabinet\0ShelvingRack\0Locker\0RoomDoor\0Hatch\0Ladder\0RatBurrow\0MossPatch\0Lamp\0")) {
                pr.kind = static_cast<TilePropKind>(kind);
                dirty = true;
            }
            int anc = static_cast<int>(pr.anchor);
            if (ImGui::Combo("Anchor", &anc,
                             "Center\0WallNorth\0WallEast\0WallSouth\0WallWest\0CornerNE\0CornerNW\0CornerSE\0CornerSW\0")) {
                pr.anchor = static_cast<PropAnchor>(anc);
                dirty = true;
            }
            float off[3] = {pr.localOffset.x, pr.localOffset.y, pr.localOffset.z};
            if (ImGui::DragFloat3("Local Offset", off, 0.05f, -5.0f, 5.0f)) {
                pr.localOffset = {off[0], off[1], off[2]};
                dirty = true;
            }
            dirty |= ImGui::SliderFloat("Spawn Chance", &pr.spawnChance, 0.0f, 1.0f, "%.2f");
            dirty |= ImGui::SliderInt("Min Count", &pr.minCount, 1, 6);
            dirty |= ImGui::SliderInt("Max Count", &pr.maxCount, pr.minCount, 8);

            // Loot table binding dropdown
            const char* curLoot = pr.lootTableId.empty() ? "(None)" : pr.lootTableId.c_str();
            if (ImGui::BeginCombo("Loot Table", curLoot)) {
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
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    return dirty;
}

bool EditorPanels::renderLootTab(TileSetConfig& cfg) {
    bool dirty = false;
    if (ImGui::Button("+ Add Loot Table")) {
        CustomLootTableDef lt;
        lt.id = "loot_" + std::to_string(cfg.lootTables.size() + 1);
        lt.name = "Custom Loot " + std::to_string(cfg.lootTables.size() + 1);
        cfg.lootTables.push_back(std::move(lt));
        selectedLootIdx_ = static_cast<int>(cfg.lootTables.size()) - 1;
        dirty = true;
    }
    ImGui::SameLine();
    if (cfg.lootTables.size() > 1 && ImGui::Button("Delete Loot Table")) {
        cfg.lootTables.erase(cfg.lootTables.begin() + selectedLootIdx_);
        selectedLootIdx_ = std::clamp(selectedLootIdx_, 0, static_cast<int>(cfg.lootTables.size()) - 1);
        dirty = true;
    }

    if (cfg.lootTables.empty()) return dirty;
    selectedLootIdx_ = std::clamp(selectedLootIdx_, 0, static_cast<int>(cfg.lootTables.size()) - 1);

    if (ImGui::BeginListBox("##LootList", ImVec2(-1.0f, 95.0f))) {
        for (int i = 0; i < static_cast<int>(cfg.lootTables.size()); ++i) {
            if (ImGui::Selectable(cfg.lootTables[i].id.c_str(), i == selectedLootIdx_)) {
                selectedLootIdx_ = i;
            }
        }
        ImGui::EndListBox();
    }

    auto& lt = cfg.lootTables[selectedLootIdx_];
    dirty |= inputStdString("Table ID", lt.id);
    dirty |= inputStdString("Table Name", lt.name);
    dirty |= ImGui::SliderFloat("Surface Spawn Chance", &lt.spawnChance, 0.0f, 1.0f, "%.2f");
    dirty |= ImGui::SliderInt("Max Items / Surface", &lt.maxItems, 1, 6);

    float sumW = 0.0f;
    for (float w : lt.weights) sumW += std::max(0.0f, w);

    ImGui::SeparatorText("Item Weights");
    for (int i = 0; i < ITEM_TYPE_COUNT; ++i) {
        float pct = (sumW > 1e-5f) ? (100.0f * std::max(0.0f, lt.weights[i]) / sumW) : 0.0f;
        char lbl[64];
        std::snprintf(lbl, sizeof(lbl), "%-11s (%4.1f%%)##w%d",
                      itemTypeName(static_cast<ItemType>(i)), pct, i);
        dirty |= ImGui::SliderFloat(lbl, &lt.weights[i], 0.0f, 1.0f, "%.3f");
    }

    return dirty;
}

} // namespace mega
