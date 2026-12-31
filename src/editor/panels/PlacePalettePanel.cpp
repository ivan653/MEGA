#include "editor/panels/PlacePalettePanel.hpp"
#include "editor/EditorTheme.hpp"
#include "editor/panels/MaterialPicker.hpp"
#include "imgui.h"
#include <algorithm>
#include <cctype>
#include <filesystem>

namespace mega::editor {

namespace {

bool icontains(const std::string& hay, const char* needle) {
    if (!needle || needle[0] == '\0') return true;
    std::string a = hay;
    std::string b = needle;
    std::transform(a.begin(), a.end(), a.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::transform(b.begin(), b.end(), b.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return a.find(b) != std::string::npos;
}

void drawItemVectorIcon(ImDrawList* dl, const PlaceCatalogItem& item, ImVec2 p0, ImVec2 p1) {
    ImVec2 c{(p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f};
    float r = std::min(p1.x - p0.x, p1.y - p0.y) * 0.36f;

    if (item.kind == PlaceItemKind::CarPrefab) {
        dl->AddRectFilled({c.x - r * 1.1f, c.y - r * 0.2f}, {c.x + r * 1.1f, c.y + r * 0.55f}, IM_COL32(186, 98, 56, 240), 3.0f);
        dl->AddRectFilled({c.x - r * 0.6f, c.y - r * 0.72f}, {c.x + r * 0.55f, c.y - r * 0.15f}, IM_COL32(120, 190, 235, 220), 2.5f);
        dl->AddCircleFilled({c.x - r * 0.65f, c.y + r * 0.62f}, r * 0.28f, IM_COL32(32, 36, 42, 255));
        dl->AddCircleFilled({c.x + r * 0.65f, c.y + r * 0.62f}, r * 0.28f, IM_COL32(32, 36, 42, 255));
        return;
    }

    if (item.kind == PlaceItemKind::ObjModel) {
        // 3D wireframe cube icon
        ImVec2 a{c.x, c.y - r}, b{c.x + r * 0.9f, c.y - r * 0.4f}, d{c.x + r * 0.9f, c.y + r * 0.5f};
        ImVec2 e{c.x, c.y + r}, f{c.x - r * 0.9f, c.y + r * 0.5f}, g{c.x - r * 0.9f, c.y - r * 0.4f};
        ImU32 col = IM_COL32(249, 115, 22, 255);
        dl->AddQuad(a, b, d, e, col, 1.5f);
        dl->AddQuad(a, g, f, e, col, 1.5f);
        dl->AddLine(a, c, col, 1.2f);
        dl->AddLine(c, e, col, 1.2f);
        return;
    }

    if (item.kind == PlaceItemKind::Box) {
        ImU32 fill = materialSwatchColor(item.block);
        ImU32 rim = IM_COL32(226, 232, 240, 220);
        if (item.boxKind == TileBoxKind::Window) {
            dl->AddRectFilled({c.x - r, c.y - r * 0.8f}, {c.x + r, c.y + r * 0.8f}, IM_COL32(90, 175, 230, 140), 2.0f);
            dl->AddRect({c.x - r, c.y - r * 0.8f}, {c.x + r, c.y + r * 0.8f}, rim, 2.0f, 0, 1.6f);
            dl->AddLine({c.x, c.y - r * 0.8f}, {c.x, c.y + r * 0.8f}, rim, 1.2f);
            dl->AddLine({c.x - r, c.y}, {c.x + r, c.y}, rim, 1.2f);
        } else if (item.boxKind == TileBoxKind::Cutout) {
            dl->AddRect({c.x - r, c.y - r * 0.8f}, {c.x + r, c.y + r * 0.8f}, IM_COL32(239, 68, 68, 240), 2.0f, 0, 1.8f);
            dl->AddLine({c.x - r, c.y - r * 0.8f}, {c.x + r, c.y + r * 0.8f}, IM_COL32(239, 68, 68, 180), 1.4f);
        } else if (item.boxShape == TileBoxShape::Arch) {
            dl->AddRectFilled({c.x - r, c.y - r}, {c.x - r * 0.45f, c.y + r}, fill, 1.0f);
            dl->AddRectFilled({c.x + r * 0.45f, c.y - r}, {c.x + r, c.y + r}, fill, 1.0f);
            dl->AddRectFilled({c.x - r, c.y - r}, {c.x + r, c.y - r * 0.35f}, fill, 1.0f);
            dl->AddRect({c.x - r, c.y - r}, {c.x + r, c.y + r}, rim, 1.0f, 0, 1.2f);
        } else if (item.boxKind == TileBoxKind::FloorSlab) {
            dl->AddRectFilled({c.x - r, c.y + r * 0.1f}, {c.x + r, c.y + r * 0.7f}, fill, 2.0f);
            dl->AddRect({c.x - r, c.y + r * 0.1f}, {c.x + r, c.y + r * 0.7f}, rim, 2.0f, 0, 1.4f);
        } else {
            dl->AddRectFilled({c.x - r * 0.85f, c.y - r * 0.85f}, {c.x + r * 0.85f, c.y + r * 0.85f}, fill, 2.0f);
            dl->AddRect({c.x - r * 0.85f, c.y - r * 0.85f}, {c.x + r * 0.85f, c.y + r * 0.85f}, rim, 2.0f, 0, 1.4f);
        }
        return;
    }

    // Prop icons
    switch (item.propKind) {
        case TilePropKind::Crate:
            dl->AddRectFilled({c.x - r, c.y - r}, {c.x + r, c.y + r}, IM_COL32(185, 130, 62, 235), 2.0f);
            dl->AddRect({c.x - r, c.y - r}, {c.x + r, c.y + r}, IM_COL32(245, 210, 140, 255), 2.0f, 0, 1.4f);
            dl->AddLine({c.x - r + 2, c.y - r + 2}, {c.x + r - 2, c.y + r - 2}, IM_COL32(115, 72, 28, 255), 1.4f);
            dl->AddLine({c.x + r - 2, c.y - r + 2}, {c.x - r + 2, c.y + r - 2}, IM_COL32(115, 72, 28, 255), 1.4f);
            break;
        case TilePropKind::Cabinet:
        case TilePropKind::RareCabinet: {
            bool rare = (item.propKind == TilePropKind::RareCabinet);
            ImU32 fill = rare ? IM_COL32(210, 165, 48, 235) : IM_COL32(100, 132, 165, 235);
            ImU32 rim  = rare ? IM_COL32(255, 235, 140, 255) : IM_COL32(205, 225, 245, 255);
            dl->AddRectFilled({c.x - r * 0.9f, c.y - r}, {c.x + r * 0.9f, c.y + r}, fill, 2.0f);
            dl->AddRect({c.x - r * 0.9f, c.y - r}, {c.x + r * 0.9f, c.y + r}, rim, 2.0f, 0, 1.4f);
            dl->AddLine({c.x, c.y - r}, {c.x, c.y + r}, rim, 1.3f);
            break;
        }
        case TilePropKind::ShelvingRack:
            dl->AddRect({c.x - r, c.y - r}, {c.x + r, c.y + r}, IM_COL32(150, 180, 195, 255), 1.0f, 0, 1.4f);
            for (int i = -1; i <= 1; ++i)
                dl->AddLine({c.x - r, c.y + i * r * 0.48f}, {c.x + r, c.y + i * r * 0.48f}, IM_COL32(200, 220, 235, 255), 1.4f);
            break;
        case TilePropKind::Locker:
            dl->AddRectFilled({c.x - r * 0.65f, c.y - r}, {c.x + r * 0.65f, c.y + r}, IM_COL32(95, 125, 145, 235), 2.0f);
            dl->AddRect({c.x - r * 0.65f, c.y - r}, {c.x + r * 0.65f, c.y + r}, IM_COL32(190, 220, 240, 255), 2.0f, 0, 1.4f);
            break;
        case TilePropKind::RoomDoor:
            dl->AddRectFilled({c.x - r * 0.55f, c.y - r}, {c.x + r * 0.55f, c.y + r}, IM_COL32(126, 92, 68, 235), 2.0f);
            dl->AddRect({c.x - r * 0.55f, c.y - r}, {c.x + r * 0.55f, c.y + r}, IM_COL32(220, 210, 195, 255), 2.0f, 0, 1.4f);
            dl->AddCircleFilled({c.x + r * 0.25f, c.y}, 2.0f, IM_COL32(250, 215, 110, 255));
            break;
        case TilePropKind::Lamp:
            dl->AddCircleFilled(c, r * 0.62f, IM_COL32(255, 232, 118, 245), 14);
            dl->AddCircle(c, r * 0.92f, IM_COL32(255, 245, 175, 160), 14, 1.4f);
            break;
        case TilePropKind::Ladder:
            dl->AddLine({c.x - r * 0.45f, c.y - r}, {c.x - r * 0.45f, c.y + r}, IM_COL32(225, 200, 110, 255), 1.8f);
            dl->AddLine({c.x + r * 0.45f, c.y - r}, {c.x + r * 0.45f, c.y + r}, IM_COL32(225, 200, 110, 255), 1.8f);
            for (int i = -1; i <= 1; ++i)
                dl->AddLine({c.x - r * 0.45f, c.y + i * r * 0.5f}, {c.x + r * 0.45f, c.y + i * r * 0.5f}, IM_COL32(225, 200, 110, 255), 1.4f);
            break;
        default:
            dl->AddCircleFilled(c, r * 0.65f, IM_COL32(115, 185, 130, 235), 12);
            break;
    }
}

} // namespace

PlacePalettePanel::PlacePalettePanel() {
    buildCatalog();
}

void PlacePalettePanel::buildCatalog() {
    builtinItems_ = {
        // Architecture
        {"box_wall",   "Wall",       "2.0×3.0 m", PlaceCategory::Architecture, PlaceItemKind::Box, TileBoxKind::Wall,      TileBoxShape::Box,  {2.0f, 3.0f, 0.30f}, BlockType::Concrete, TilePropKind::Crate, ""},
        {"box_window", "Window",     "Glass 2.0m",PlaceCategory::Architecture, PlaceItemKind::Box, TileBoxKind::Window,    TileBoxShape::Box,  {2.0f, 2.2f, 0.20f}, BlockType::Glass,    TilePropKind::Crate, ""},
        {"box_arch",   "Archway",    "2.4×3.2 m", PlaceCategory::Architecture, PlaceItemKind::Box, TileBoxKind::Wall,      TileBoxShape::Arch, {2.4f, 3.2f, 0.40f}, BlockType::Concrete, TilePropKind::Crate, ""},
        {"box_pillar", "Pillar",     "0.5×3.5 m", PlaceCategory::Architecture, PlaceItemKind::Box, TileBoxKind::Pillar,    TileBoxShape::Box,  {0.50f, 3.5f, 0.50f}, BlockType::DarkSteel, TilePropKind::Crate, ""},
        {"box_slab",   "Floor Slab", "2.0×0.25 m",PlaceCategory::Architecture, PlaceItemKind::Box, TileBoxKind::FloorSlab, TileBoxShape::Box,  {2.0f, 0.25f, 2.0f}, BlockType::TechPanel, TilePropKind::Crate, ""},
        {"box_cutout", "Cutout",     "Carve Air", PlaceCategory::Architecture, PlaceItemKind::Box, TileBoxKind::Cutout,    TileBoxShape::Box,  {1.2f, 2.4f, 0.60f}, BlockType::Air,       TilePropKind::Crate, ""},

        // Furniture & Loot
        {"prop_crate",    "Crate",        "Lootable", PlaceCategory::Furniture, PlaceItemKind::Prop, TileBoxKind::Wall, TileBoxShape::Box, {0.85f, 0.85f, 0.85f}, BlockType::HazardStripe, TilePropKind::Crate, ""},
        {"prop_cabinet",  "Cabinet",      "Double",   PlaceCategory::Furniture, PlaceItemKind::Prop, TileBoxKind::Wall, TileBoxShape::Box, {1.15f, 1.96f, 0.56f}, BlockType::RustPlate,    TilePropKind::Cabinet, ""},
        {"prop_rarecab",  "Rare Cabinet", "Locked",   PlaceCategory::Furniture, PlaceItemKind::Prop, TileBoxKind::Wall, TileBoxShape::Box, {1.15f, 1.96f, 0.56f}, BlockType::DarkSteel,    TilePropKind::RareCabinet, ""},
        {"prop_shelf",    "Shelf Rack",   "Storage",  PlaceCategory::Furniture, PlaceItemKind::Prop, TileBoxKind::Wall, TileBoxShape::Box, {1.30f, 1.85f, 0.56f}, BlockType::Grate,        TilePropKind::ShelvingRack, ""},
        {"prop_locker",   "Locker",       "Metal",    PlaceCategory::Furniture, PlaceItemKind::Prop, TileBoxKind::Wall, TileBoxShape::Box, {0.90f, 2.05f, 0.90f}, BlockType::RustPlate,    TilePropKind::Locker, ""},

        // Doors, Lights & Ecology
        {"prop_door",   "Room Door",  "Hinged",   PlaceCategory::Utilities, PlaceItemKind::Prop, TileBoxKind::Wall, TileBoxShape::Box, {1.0f, 2.0f, 0.15f}, BlockType::WoodWarm,    TilePropKind::RoomDoor, ""},
        {"prop_lamp",   "Lamp",       "PointLight",PlaceCategory::Utilities,PlaceItemKind::Prop, TileBoxKind::Wall, TileBoxShape::Box, {0.5f, 0.3f, 0.5f},  BlockType::WarmBulb,    TilePropKind::Lamp, ""},
        {"prop_ladder", "Ladder",     "Climbable",PlaceCategory::Utilities, PlaceItemKind::Prop, TileBoxKind::Wall, TileBoxShape::Box, {0.8f, 3.0f, 0.25f}, BlockType::RustPlate,   TilePropKind::Ladder, ""},
        {"prop_hatch",  "Floor Hatch","Vertical", PlaceCategory::Utilities, PlaceItemKind::Prop, TileBoxKind::Wall, TileBoxShape::Box, {1.0f, 0.2f, 1.0f},  BlockType::DarkSteel,   TilePropKind::Hatch, ""},
        {"prop_burrow", "Rat Burrow", "Ecology",  PlaceCategory::Utilities, PlaceItemKind::Prop, TileBoxKind::Wall, TileBoxShape::Box, {0.5f, 0.35f, 0.5f}, BlockType::BioWall,     TilePropKind::RatBurrow, ""},
        {"prop_moss",   "Moss Patch", "Harvest",  PlaceCategory::Utilities, PlaceItemKind::Prop, TileBoxKind::Wall, TileBoxShape::Box, {0.6f, 0.6f, 0.2f},  BlockType::SewerLamp,   TilePropKind::MossPatch, ""},

        // Prefabs
        {"prefab_car",  "Car Wreck",  "6-part Grp", PlaceCategory::Prefabs, PlaceItemKind::CarPrefab, TileBoxKind::Wall, TileBoxShape::Box, {3.8f, 1.5f, 1.75f}, BlockType::RustPlate, TilePropKind::Crate, ""},
    };
}

void PlacePalettePanel::syncModels(const AssetDatabase& db) {
    modelItems_.clear();
    for (const auto& e : db.entries()) {
        if (e.isDirectory || e.type != AssetType::ModelObj) continue;
        PlaceCatalogItem item;
        item.id = "obj_" + e.relPath;
        item.name = std::filesystem::path(e.name).stem().string();
        item.subtitle = ".obj model";
        item.category = PlaceCategory::Models;
        item.kind = PlaceItemKind::ObjModel;
        item.propKind = TilePropKind::CustomModel;
        item.boxSize = {1.3f, 1.3f, 1.3f};
        item.modelPath = e.relPath;
        modelItems_.push_back(std::move(item));
    }
}

const PlaceCatalogItem* PlacePalettePanel::findById(const std::string& id) const {
    for (const auto& it : builtinItems_) if (it.id == id) return &it;
    for (const auto& it : modelItems_)   if (it.id == id) return &it;
    return nullptr;
}

void PlacePalettePanel::render() {
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##PlaceSearch", "Search objects (crate, car, wall)...", searchBuf_, sizeof(searchBuf_));

    // Category filter pills
    const char* cats[] = {"All", "Arch", "Props", "Util", "Prefab", "OBJ"};
    for (int i = 0; i < 6; ++i) {
        if (i > 0 && i != 3) ImGui::SameLine(0.0f, 3.0f);
        bool active = (static_cast<int>(activeCategory_) == i);
        if (active) ImGui::PushStyleColor(ImGuiCol_Button, ThemeColors::Accent);
        if (ImGui::SmallButton(cats[i])) activeCategory_ = static_cast<PlaceCategory>(i);
        if (active) ImGui::PopStyleColor();
    }

    if (hasArmedItem()) {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(34, 52, 78, 220));
        ImGui::BeginChild("ArmedBanner", ImVec2(0.0f, 30.0f), ImGuiChildFlags_Borders);
        ImGui::TextColored(ImVec4(0.45f, 0.85f, 1.0f, 1.0f), "Placing: %s", armedItem_.name.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Cancel (Esc)")) clearArmedItem();
        ImGui::EndChild();
        ImGui::PopStyleColor();
    } else {
        ImGui::TextDisabled("Click to stamp or Drag into 3D view");
    }

    ImGui::Separator();

    std::vector<const PlaceCatalogItem*> visible;
    auto collect = [&](const std::vector<PlaceCatalogItem>& src) {
        for (const auto& it : src) {
            if (activeCategory_ != PlaceCategory::All && it.category != activeCategory_) continue;
            if (!icontains(it.name + " " + it.subtitle, searchBuf_)) continue;
            visible.push_back(&it);
        }
    };
    collect(builtinItems_);
    collect(modelItems_);

    ImGui::BeginChild("PlaceCardsScroll", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
    float availW = ImGui::GetContentRegionAvail().x;
    int cols = std::max(1, static_cast<int>(availW / 108.0f));
    if (ImGui::BeginTable("PlaceGrid", cols, ImGuiTableFlags_SizingStretchSame)) {
        for (const auto* item : visible) {
            ImGui::TableNextColumn();
            ImGui::PushID(item->id.c_str());

            bool isArmed = (hasArmedItem() && armedItem_.id == item->id);
            ImVec2 cardSz(ImGui::GetContentRegionAvail().x, 68.0f);
            ImVec2 p0 = ImGui::GetCursorScreenPos();

            if (isArmed) ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32(59, 130, 246, 130));
            if (ImGui::Selectable("##placecard", isArmed, 0, cardSz)) {
                if (isArmed) clearArmedItem();
                else armedItem_ = *item;
            }
            if (isArmed) ImGui::PopStyleColor();

            if (ImGui::BeginDragDropSource()) {
                ImGui::SetDragDropPayload("MEGA_PLACE_ITEM", item->id.c_str(), item->id.size() + 1);
                ImGui::Text("Place: %s", item->name.c_str());
                ImGui::EndDragDropSource();
            }

            ImDrawList* dl = ImGui::GetWindowDrawList();
            ImVec2 p1(p0.x + cardSz.x, p0.y + cardSz.y);
            dl->AddRect(p0, p1, isArmed ? ThemeColors::Accent : IM_COL32(46, 52, 64, 220), 4.0f, 0, isArmed ? 1.8f : 1.0f);

            ImVec2 ico0(p0.x + 6.0f, p0.y + 6.0f);
            ImVec2 ico1(p0.x + cardSz.x - 6.0f, p0.y + 38.0f);
            dl->AddRectFilled(ico0, ico1, IM_COL32(20, 23, 29, 220), 3.0f);
            drawItemVectorIcon(dl, *item, ico0, ico1);

            std::string lbl = item->name.size() > 13 ? (item->name.substr(0, 11) + "..") : item->name;
            dl->AddText(ImVec2(p0.x + 6.0f, p0.y + 41.0f), IM_COL32(232, 236, 244, 255), lbl.c_str());
            dl->AddText(ImVec2(p0.x + 6.0f, p0.y + 54.0f), IM_COL32(138, 148, 166, 255), item->subtitle.c_str());

            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();
}

} // namespace mega::editor
