#include "editor/panels/PlacePalettePanel.hpp"
#include "editor/EditorTheme.hpp"
#include "editor/render/ThumbnailRenderer.hpp"
#include "imgui.h"
#include <algorithm>
#include <cctype>
#include <cstdint>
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

} // namespace

PlacePalettePanel::PlacePalettePanel() {
    buildCatalog();
}

void PlacePalettePanel::buildCatalog() {
    builtinItems_ = {
        // Architecture (10)
        {"box_wall",         "Wall",           "2.0×3.0 m",  PlaceCategory::Architecture, PlaceItemKind::Box,            TileBoxKind::Wall,      TileBoxShape::Box,  {2.0f, 3.0f, 0.30f}, BlockType::Concrete,  TilePropKind::Crate, ""},
        {"box_window",       "Window",         "Glass 2.0m", PlaceCategory::Architecture, PlaceItemKind::Box,            TileBoxKind::Window,    TileBoxShape::Box,  {2.0f, 2.2f, 0.20f}, BlockType::Glass,     TilePropKind::Crate, ""},
        {"box_arch",         "Archway",        "2.4×3.2 m",  PlaceCategory::Architecture, PlaceItemKind::Box,            TileBoxKind::Wall,      TileBoxShape::Arch, {2.4f, 3.2f, 0.40f}, BlockType::Concrete,  TilePropKind::Crate, ""},
        {"box_pillar",       "Pillar",         "0.5×3.5 m",  PlaceCategory::Architecture, PlaceItemKind::Box,            TileBoxKind::Pillar,    TileBoxShape::Box,  {0.50f, 3.5f, 0.50f},BlockType::DarkSteel, TilePropKind::Crate, ""},
        {"box_slab",         "Floor Slab",     "2.0×0.25 m", PlaceCategory::Architecture, PlaceItemKind::Box,            TileBoxKind::FloorSlab, TileBoxShape::Box,  {2.0f, 0.25f, 2.0f}, BlockType::TechPanel, TilePropKind::Crate, ""},
        {"box_cutout",       "Cutout",         "Carve Air",  PlaceCategory::Architecture, PlaceItemKind::Box,            TileBoxKind::Cutout,    TileBoxShape::Box,  {1.2f, 2.4f, 0.60f}, BlockType::Air,       TilePropKind::Crate, ""},
        {"arch_stairs",      "Staircase",      "6-step 1.5m",PlaceCategory::Architecture, PlaceItemKind::PrefabAssembly, TileBoxKind::FloorSlab, TileBoxShape::Box,  {1.5f, 1.5f, 2.40f}, BlockType::DarkSteel, TilePropKind::Crate, ""},
        {"arch_catwalk",     "Catwalk",        "3.0×1.4 m",  PlaceCategory::Architecture, PlaceItemKind::PrefabAssembly, TileBoxKind::FloorSlab, TileBoxShape::Box,  {3.0f, 1.07f, 1.40f},BlockType::Grate,     TilePropKind::Crate, ""},
        {"arch_glass_part",  "Glass Partition","2.4×2.6 m",  PlaceCategory::Architecture, PlaceItemKind::PrefabAssembly, TileBoxKind::Window,    TileBoxShape::Box,  {2.4f, 2.6f, 0.25f}, BlockType::Glass,     TilePropKind::Crate, ""},
        {"arch_grate_fence", "Grate Fence",    "2.4×2.4 m",  PlaceCategory::Architecture, PlaceItemKind::PrefabAssembly, TileBoxKind::Wall,      TileBoxShape::Box,  {2.4f, 2.4f, 0.15f}, BlockType::Grate,     TilePropKind::Crate, ""},

        // Industrial Primitives (13)
        {"ind_boiler",        "Boiler Tank",   "1.6×3.3 m",  PlaceCategory::Industrial, PlaceItemKind::PrefabAssembly, TileBoxKind::Wall, TileBoxShape::Box, {1.6f, 3.35f, 1.6f}, BlockType::RustPlate,    TilePropKind::Crate, ""},
        {"ind_generator",     "Diesel Gen",    "2.2×2.2 m",  PlaceCategory::Industrial, PlaceItemKind::PrefabAssembly, TileBoxKind::Wall, TileBoxShape::Box, {2.2f, 2.20f, 1.15f},BlockType::RustPlate,    TilePropKind::Crate, ""},
        {"ind_console",       "Control Console","2.0×1.4 m", PlaceCategory::Industrial, PlaceItemKind::PrefabAssembly, TileBoxKind::Wall, TileBoxShape::Box, {2.0f, 1.40f, 0.75f},BlockType::DarkSteel,    TilePropKind::Crate, ""},
        {"ind_server_rack",   "Server Rack",   "0.85×2.2 m", PlaceCategory::Industrial, PlaceItemKind::PrefabAssembly, TileBoxKind::Wall, TileBoxShape::Box, {0.85f, 2.20f, 0.75f},BlockType::DarkSteel,   TilePropKind::Crate, ""},
        {"ind_fusebox",       "Fusebox",       "Wall Mount", PlaceCategory::Industrial, PlaceItemKind::PrefabAssembly, TileBoxKind::Wall, TileBoxShape::Box, {0.65f, 1.95f, 0.25f},BlockType::TechPanel,   TilePropKind::Crate, ""},
        {"ind_pipe_manifold", "Pipe Manifold", "3-Pipe+Vlv", PlaceCategory::Industrial, PlaceItemKind::PrefabAssembly, TileBoxKind::Wall, TileBoxShape::Box, {1.20f, 2.80f, 0.40f},BlockType::RustPlate,   TilePropKind::Crate, ""},
        {"ind_pipe_straight", "Pipe Run 3m",   "Overhead",   PlaceCategory::Industrial, PlaceItemKind::PrefabAssembly, TileBoxKind::Wall, TileBoxShape::Box, {3.00f, 0.34f, 0.34f},BlockType::RustPlate,   TilePropKind::Crate, ""},
        {"ind_pipe_corner",   "Pipe Corner",   "L-Joint",    PlaceCategory::Industrial, PlaceItemKind::PrefabAssembly, TileBoxKind::Wall, TileBoxShape::Box, {1.20f, 0.34f, 1.20f},BlockType::RustPlate,   TilePropKind::Crate, ""},
        {"ind_vent_duct",     "HVAC Duct",     "3.0×0.6 m",  PlaceCategory::Industrial, PlaceItemKind::PrefabAssembly, TileBoxKind::Wall, TileBoxShape::Box, {3.00f, 0.45f, 0.60f},BlockType::TechPanel,   TilePropKind::Crate, ""},
        {"ind_barrels",       "Barrel Cluster","3x Drums",   PlaceCategory::Industrial, PlaceItemKind::PrefabAssembly, TileBoxKind::Wall, TileBoxShape::Box, {1.25f, 0.95f, 1.25f},BlockType::RustPlate,   TilePropKind::Crate, ""},
        {"ind_pallet",        "Cargo Pallet",  "1.2×1.1 m",  PlaceCategory::Industrial, PlaceItemKind::PrefabAssembly, TileBoxKind::Wall, TileBoxShape::Box, {1.20f, 1.10f, 1.00f},BlockType::WoodWarm,    TilePropKind::Crate, ""},
        {"ind_barrier",       "Hazard Barrier","2.0×1.0 m",  PlaceCategory::Industrial, PlaceItemKind::PrefabAssembly, TileBoxKind::Wall, TileBoxShape::Box, {2.00f, 1.00f, 0.60f},BlockType::HazardStripe,TilePropKind::Crate, ""},
        {"prefab_car",        "Car Wreck",     "6-part Grp", PlaceCategory::Industrial, PlaceItemKind::CarPrefab,      TileBoxKind::Wall, TileBoxShape::Box, {3.80f, 1.50f, 1.75f},BlockType::RustPlate,   TilePropKind::Crate, ""},

        // Furniture & Loot (11)
        {"prop_crate",     "Crate",        "Lootable",   PlaceCategory::Furniture, PlaceItemKind::Prop,           TileBoxKind::Wall, TileBoxShape::Box, {0.85f, 0.85f, 0.85f}, BlockType::HazardStripe, TilePropKind::Crate, ""},
        {"prop_cabinet",   "Cabinet",      "Double",     PlaceCategory::Furniture, PlaceItemKind::Prop,           TileBoxKind::Wall, TileBoxShape::Box, {1.15f, 1.96f, 0.56f}, BlockType::RustPlate,    TilePropKind::Cabinet, ""},
        {"prop_rarecab",   "Rare Cabinet", "Locked",     PlaceCategory::Furniture, PlaceItemKind::Prop,           TileBoxKind::Wall, TileBoxShape::Box, {1.15f, 1.96f, 0.56f}, BlockType::DarkSteel,    TilePropKind::RareCabinet, ""},
        {"prop_shelf",     "Shelf Rack",   "Storage",    PlaceCategory::Furniture, PlaceItemKind::Prop,           TileBoxKind::Wall, TileBoxShape::Box, {1.30f, 1.85f, 0.56f}, BlockType::Grate,        TilePropKind::ShelvingRack, ""},
        {"prop_locker",    "Locker",       "Metal",      PlaceCategory::Furniture, PlaceItemKind::Prop,           TileBoxKind::Wall, TileBoxShape::Box, {0.90f, 2.05f, 0.90f}, BlockType::RustPlate,    TilePropKind::Locker, ""},
        {"furn_workbench", "Workbench",    "2.1×1.75 m", PlaceCategory::Furniture, PlaceItemKind::PrefabAssembly, TileBoxKind::Wall, TileBoxShape::Box, {2.10f, 1.75f, 0.80f}, BlockType::WoodWarm,     TilePropKind::Crate, ""},
        {"furn_table",     "Metal Table",  "1.6×0.9 m",  PlaceCategory::Furniture, PlaceItemKind::PrefabAssembly, TileBoxKind::Wall, TileBoxShape::Box, {1.60f, 0.83f, 0.90f}, BlockType::TechPanel,    TilePropKind::Crate, ""},
        {"furn_desk",      "Office Desk",  "1.5×0.75 m", PlaceCategory::Furniture, PlaceItemKind::PrefabAssembly, TileBoxKind::Wall, TileBoxShape::Box, {1.50f, 0.83f, 0.75f}, BlockType::WoodWarm,     TilePropKind::Crate, ""},
        {"furn_bunk",      "Bunk Bed",     "2.0×1.95 m", PlaceCategory::Furniture, PlaceItemKind::PrefabAssembly, TileBoxKind::Wall, TileBoxShape::Box, {2.00f, 1.95f, 0.95f}, BlockType::DarkSteel,    TilePropKind::Crate, ""},
        {"furn_bench",     "Locker Bench", "1.8×0.53 m", PlaceCategory::Furniture, PlaceItemKind::PrefabAssembly, TileBoxKind::Wall, TileBoxShape::Box, {1.80f, 0.53f, 0.45f}, BlockType::WoodWarm,     TilePropKind::Crate, ""},
        {"furn_medkit",    "Wall Medkit",  "First Aid",  PlaceCategory::Furniture, PlaceItemKind::PrefabAssembly, TileBoxKind::Wall, TileBoxShape::Box, {0.50f, 1.90f, 0.25f}, BlockType::WhiteTile,    TilePropKind::Crate, ""},

        // Doors, Lights & Ecology (6)
        {"prop_door",   "Room Door",   "Hinged",     PlaceCategory::Utilities, PlaceItemKind::Prop, TileBoxKind::Wall, TileBoxShape::Box, {1.0f, 2.0f, 0.15f}, BlockType::WoodWarm,  TilePropKind::RoomDoor, ""},
        {"prop_lamp",   "Lamp",        "PointLight", PlaceCategory::Utilities, PlaceItemKind::Prop, TileBoxKind::Wall, TileBoxShape::Box, {0.5f, 0.3f, 0.5f},  BlockType::WarmBulb,  TilePropKind::Lamp, ""},
        {"prop_ladder", "Ladder",      "Climbable",  PlaceCategory::Utilities, PlaceItemKind::Prop, TileBoxKind::Wall, TileBoxShape::Box, {0.8f, 3.0f, 0.25f}, BlockType::RustPlate, TilePropKind::Ladder, ""},
        {"prop_hatch",  "Floor Hatch", "Vertical",   PlaceCategory::Utilities, PlaceItemKind::Prop, TileBoxKind::Wall, TileBoxShape::Box, {1.0f, 0.2f, 1.0f},  BlockType::DarkSteel, TilePropKind::Hatch, ""},
        {"prop_burrow", "Rat Burrow",  "Ecology",    PlaceCategory::Utilities, PlaceItemKind::Prop, TileBoxKind::Wall, TileBoxShape::Box, {0.5f, 0.35f, 0.5f}, BlockType::BioWall,   TilePropKind::RatBurrow, ""},
        {"prop_moss",   "Moss Patch",  "Harvest",    PlaceCategory::Utilities, PlaceItemKind::Prop, TileBoxKind::Wall, TileBoxShape::Box, {0.6f, 0.6f, 0.2f},  BlockType::SewerLamp, TilePropKind::MossPatch, ""},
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

void PlacePalettePanel::render(ThumbnailRenderer* thumbs) {
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##PlaceSearch", "Search 40+ objects (boiler, crate, desk)...", searchBuf_, sizeof(searchBuf_));

    const char* cats[] = {"All", "Arch", "Ind", "Furn", "Util", "OBJ"};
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
        if (ImGui::SmallButton("Esc")) clearArmedItem();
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
            if (!icontains(it.name + " " + it.subtitle + " " + it.id, searchBuf_)) continue;
            visible.push_back(&it);
        }
    };
    collect(builtinItems_);
    collect(modelItems_);

    ImGui::BeginChild("PlaceCardsScroll", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
    float availW = ImGui::GetContentRegionAvail().x;
    int cols = std::max(1, static_cast<int>(availW / 106.0f));
    if (ImGui::BeginTable("PlaceGrid", cols, ImGuiTableFlags_SizingStretchSame)) {
        for (const auto* item : visible) {
            ImGui::TableNextColumn();
            ImGui::PushID(item->id.c_str());

            bool isArmed = (hasArmedItem() && armedItem_.id == item->id);
            ImVec2 cardSz(ImGui::GetContentRegionAvail().x, 94.0f);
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

            // Real 3D FBO-rendered thumbnail of the object with actual engine textures!
            ImVec2 img0(p0.x + 5.0f, p0.y + 5.0f);
            ImVec2 img1(p0.x + cardSz.x - 5.0f, p0.y + 62.0f);
            GLuint tex = thumbs ? thumbs->getOrRenderThumbnail(*item) : 0;
            if (tex != 0) {
                dl->AddImage(static_cast<ImTextureID>(static_cast<uintptr_t>(tex)),
                             img0, img1, ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
            } else {
                dl->AddRectFilled(img0, img1, IM_COL32(20, 24, 30, 220), 3.0f);
            }

            dl->PushClipRect(p0, p1, true);
            dl->AddText({p0.x + 6.0f, p0.y + 65.0f}, IM_COL32(236, 240, 248, 255), item->name.c_str());
            dl->AddText({p0.x + 6.0f, p0.y + 78.0f}, IM_COL32(138, 150, 170, 220), item->subtitle.c_str());
            dl->PopClipRect();

            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();
}

} // namespace mega::editor
