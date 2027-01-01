#include "editor/core/RoomBrushTool.hpp"
#include <algorithm>
#include <cmath>

namespace mega::editor {

namespace {

float snap05(float v) {
    return std::round(v * 20.0f) / 20.0f;
}

TileWallBoxDef makePart(const std::string& name, const Vec3& pos, const Vec3& size,
                        BlockType mat, const std::string& grp,
                        TileBoxKind kind = TileBoxKind::Wall,
                        TileBoxShape shape = TileBoxShape::Box,
                        bool collidable = true, bool emissive = false) {
    TileWallBoxDef b;
    b.name = name;
    b.kind = kind;
    b.shape = shape;
    b.pos = {snap05(pos.x), snap05(pos.y), snap05(pos.z)};
    b.size = {std::max(0.05f, snap05(size.x)), std::max(0.05f, snap05(size.y)), std::max(0.05f, snap05(size.z))};
    b.block = mat;
    b.collidable = collidable;
    b.emissive = emissive;
    b.groupName = grp;
    return b;
}

} // namespace

std::vector<TileWallBoxDef> buildRoomBrushBoxes(float x0, float z0, float x1, float z1,
                                                const RoomBrushSettings& s,
                                                const std::string& groupTag) {
    std::vector<TileWallBoxDef> out;
    float minX = snap05(std::min(x0, x1));
    float maxX = snap05(std::max(x0, x1));
    float minZ = snap05(std::min(z0, z1));
    float maxZ = snap05(std::max(z0, z1));
    float w = maxX - minX;
    float d = maxZ - minZ;
    if (w < 1.0f || d < 1.0f) return out;

    float h = std::clamp(snap05(s.roomHeight), 2.0f, 8.0f);
    float t = std::clamp(snap05(s.wallThickness), 0.15f, 1.0f);
    float dw = std::clamp(snap05(s.doorWidth), 0.8f, 3.0f);
    float dh = std::clamp(snap05(s.doorHeight), 1.8f, h - 0.25f);

    if (s.includeFloor) {
        out.push_back(makePart("RoomFloor", {minX, 0.0f, minZ}, {w, 0.10f, d},
                               s.floorBlock, groupTag, TileBoxKind::FloorSlab));
    }
    if (s.includeCeiling) {
        out.push_back(makePart("RoomCeiling", {minX, h - 0.15f, minZ}, {w, 0.15f, d},
                               s.ceilingBlock, groupTag, TileBoxKind::FloorSlab));
    }

    auto emitWallX = [&](const char* nm, float wz, bool hasDoor) {
        if (!hasDoor || w < dw + 2.0f * t + 0.4f) {
            out.push_back(makePart(nm, {minX, 0.0f, wz}, {w, h, t}, s.wallBlock, groupTag));
            return;
        }
        float midX = minX + w * 0.5f;
        float d0 = snap05(midX - dw * 0.5f);
        float d1 = snap05(midX + dw * 0.5f);
        if (d0 - minX >= 0.10f)
            out.push_back(makePart(std::string(nm) + "_L", {minX, 0.0f, wz}, {d0 - minX, h, t}, s.wallBlock, groupTag));
        if (maxX - d1 >= 0.10f)
            out.push_back(makePart(std::string(nm) + "_R", {d1, 0.0f, wz}, {maxX - d1, h, t}, s.wallBlock, groupTag));
        if (h - dh >= 0.15f)
            out.push_back(makePart(std::string(nm) + "_Lintel", {d0, dh, wz}, {d1 - d0, h - dh, t}, s.wallBlock, groupTag));
    };

    auto emitWallZ = [&](const char* nm, float wx, bool hasDoor) {
        float innerZ0 = minZ + t;
        float innerD = std::max(0.10f, d - 2.0f * t);
        if (!hasDoor || innerD < dw + 0.4f) {
            out.push_back(makePart(nm, {wx, 0.0f, innerZ0}, {t, h, innerD}, s.wallBlock, groupTag));
            return;
        }
        float midZ = minZ + d * 0.5f;
        float d0 = snap05(midZ - dw * 0.5f);
        float d1 = snap05(midZ + dw * 0.5f);
        if (d0 - innerZ0 >= 0.10f)
            out.push_back(makePart(std::string(nm) + "_N", {wx, 0.0f, innerZ0}, {t, h, d0 - innerZ0}, s.wallBlock, groupTag));
        if ((minZ + d - t) - d1 >= 0.10f)
            out.push_back(makePart(std::string(nm) + "_S", {wx, 0.0f, d1}, {t, h, (minZ + d - t) - d1}, s.wallBlock, groupTag));
        if (h - dh >= 0.15f)
            out.push_back(makePart(std::string(nm) + "_Lintel", {wx, dh, d0}, {t, h - dh, d1 - d0}, s.wallBlock, groupTag));
    };

    emitWallX("Wall_North", minZ,     s.autoDoorway && s.doorSide == 1);
    emitWallX("Wall_South", maxZ - t, s.autoDoorway && s.doorSide == 0);
    emitWallZ("Wall_West",  minX,     s.autoDoorway && s.doorSide == 2);
    emitWallZ("Wall_East",  maxX - t, s.autoDoorway && s.doorSide == 3);
    return out;
}

std::vector<TileWallBoxDef> buildPrimitivePrefabBoxes(const std::string& id,
                                                      const Vec3& o,
                                                      const std::string& grp) {
    std::vector<TileWallBoxDef> out;

    if (id == "ind_boiler") {
        // Industrial Boiler Tank + Base Plinth + Top Steam Dome + Gauge Pipe
        out.push_back(makePart("Boiler_Plinth", {o.x, o.y, o.z}, {1.6f, 0.30f, 1.6f}, BlockType::Concrete, grp));
        out.push_back(makePart("Boiler_Drum",   {o.x + 0.10f, o.y + 0.30f, o.z + 0.10f}, {1.40f, 2.60f, 1.40f}, BlockType::RustPlate, grp));
        out.push_back(makePart("Boiler_Cap",    {o.x + 0.35f, o.y + 2.90f, o.z + 0.35f}, {0.90f, 0.45f, 0.90f}, BlockType::DarkSteel, grp));
        out.push_back(makePart("Boiler_Gauge",  {o.x + 0.65f, o.y + 1.45f, o.z + 1.48f}, {0.30f, 0.30f, 0.12f}, BlockType::ReactorGlow, grp, TileBoxKind::Wall, TileBoxShape::Box, false, true));
    } else if (id == "ind_generator") {
        // Diesel Generator Unit
        out.push_back(makePart("Gen_Frame",   {o.x, o.y, o.z}, {2.20f, 0.20f, 1.15f}, BlockType::DarkSteel, grp));
        out.push_back(makePart("Gen_Engine",  {o.x + 0.10f, o.y + 0.20f, o.z + 0.10f}, {1.50f, 1.05f, 0.95f}, BlockType::RustPlate, grp));
        out.push_back(makePart("Gen_Control", {o.x + 1.65f, o.y + 0.20f, o.z + 0.15f}, {0.45f, 1.25f, 0.85f}, BlockType::TechPanel, grp));
        out.push_back(makePart("Gen_Exhaust", {o.x + 0.35f, o.y + 1.25f, o.z + 0.45f}, {0.20f, 0.95f, 0.20f}, BlockType::DarkSteel, grp));
    } else if (id == "ind_console") {
        // Control Room Desk Console + Sloped Monitor Bank
        out.push_back(makePart("Console_Base",    {o.x, o.y, o.z}, {2.00f, 0.85f, 0.75f}, BlockType::DarkSteel, grp));
        out.push_back(makePart("Console_Monitor", {o.x + 0.10f, o.y + 0.85f, o.z + 0.05f}, {1.80f, 0.55f, 0.35f}, BlockType::TechPanel, grp));
        out.push_back(makePart("Console_Screen",  {o.x + 0.25f, o.y + 0.95f, o.z + 0.38f}, {0.65f, 0.35f, 0.08f}, BlockType::ReactorGlow, grp, TileBoxKind::Wall, TileBoxShape::Box, false, true));
        out.push_back(makePart("Console_Screen2", {o.x + 1.05f, o.y + 0.95f, o.z + 0.38f}, {0.65f, 0.35f, 0.08f}, BlockType::ReactorGlow, grp, TileBoxKind::Wall, TileBoxShape::Box, false, true));
    } else if (id == "ind_server_rack") {
        // Server / Switchgear Rack
        out.push_back(makePart("Rack_Body",  {o.x, o.y, o.z}, {0.85f, 2.20f, 0.75f}, BlockType::DarkSteel, grp));
        out.push_back(makePart("Rack_Face",  {o.x + 0.08f, o.y + 0.15f, o.z + 0.72f}, {0.69f, 1.90f, 0.08f}, BlockType::Grate, grp));
        out.push_back(makePart("Rack_Led",   {o.x + 0.15f, o.y + 1.85f, o.z + 0.78f}, {0.15f, 0.10f, 0.05f}, BlockType::ReactorGlow, grp, TileBoxKind::Wall, TileBoxShape::Box, false, true));
    } else if (id == "ind_fusebox") {
        // Wall-Mounted Electrical Fusebox
        out.push_back(makePart("Fuse_Cabinet", {o.x, o.y + 1.05f, o.z}, {0.65f, 0.85f, 0.25f}, BlockType::TechPanel, grp));
        out.push_back(makePart("Fuse_Conduit", {o.x + 0.25f, o.y + 1.90f, o.z + 0.05f}, {0.12f, 1.10f, 0.12f}, BlockType::DarkSteel, grp));
        out.push_back(makePart("Fuse_Warn",    {o.x + 0.22f, o.y + 1.40f, o.z + 0.24f}, {0.20f, 0.20f, 0.05f}, BlockType::HazardStripe, grp));
    } else if (id == "ind_pipe_manifold") {
        // Vertical 3-Pipe Wall Manifold + Valve Wheel
        out.push_back(makePart("Mani_Back",  {o.x, o.y, o.z}, {1.20f, 2.80f, 0.15f}, BlockType::DarkSteel, grp));
        out.push_back(makePart("Mani_Pipe1", {o.x + 0.15f, o.y, o.z + 0.15f}, {0.18f, 2.80f, 0.18f}, BlockType::RustPlate, grp));
        out.push_back(makePart("Mani_Pipe2", {o.x + 0.50f, o.y, o.z + 0.15f}, {0.18f, 2.80f, 0.18f}, BlockType::RustPlate, grp));
        out.push_back(makePart("Mani_Pipe3", {o.x + 0.85f, o.y, o.z + 0.15f}, {0.18f, 2.80f, 0.18f}, BlockType::DarkSteel, grp));
        out.push_back(makePart("Mani_Valve", {o.x + 0.44f, o.y + 1.30f, o.z + 0.30f}, {0.30f, 0.30f, 0.10f}, BlockType::HazardStripe, grp));
    } else if (id == "ind_pipe_straight") {
        // Overhead / Wall Horizontal Pipe Run (3m) + 2 Flanges
        out.push_back(makePart("Pipe_Run",   {o.x, o.y, o.z}, {3.00f, 0.24f, 0.24f}, BlockType::RustPlate, grp));
        out.push_back(makePart("Pipe_FlngL", {o.x + 0.05f, o.y - 0.05f, o.z - 0.05f}, {0.15f, 0.34f, 0.34f}, BlockType::DarkSteel, grp));
        out.push_back(makePart("Pipe_FlngR", {o.x + 2.80f, o.y - 0.05f, o.z - 0.05f}, {0.15f, 0.34f, 0.34f}, BlockType::DarkSteel, grp));
    } else if (id == "ind_pipe_corner") {
        // L-Shaped Pipe Corner + Bracket
        out.push_back(makePart("Pipe_LegX",  {o.x, o.y, o.z}, {1.20f, 0.24f, 0.24f}, BlockType::RustPlate, grp));
        out.push_back(makePart("Pipe_LegZ",  {o.x, o.y, o.z}, {0.24f, 0.24f, 1.20f}, BlockType::RustPlate, grp));
        out.push_back(makePart("Pipe_Joint", {o.x - 0.05f, o.y - 0.05f, o.z - 0.05f}, {0.34f, 0.34f, 0.34f}, BlockType::DarkSteel, grp));
    } else if (id == "ind_vent_duct") {
        // Rectangular Overhead HVAC Ventilation Duct
        out.push_back(makePart("Vent_Duct",  {o.x, o.y, o.z}, {3.00f, 0.45f, 0.60f}, BlockType::TechPanel, grp));
        out.push_back(makePart("Vent_Grate", {o.x + 1.15f, o.y - 0.05f, o.z + 0.10f}, {0.70f, 0.08f, 0.40f}, BlockType::Grate, grp));
    } else if (id == "ind_barrels") {
        // Cluster of 3 Industrial Drums
        out.push_back(makePart("Drum_1", {o.x, o.y, o.z}, {0.60f, 0.95f, 0.60f}, BlockType::RustPlate, grp));
        out.push_back(makePart("Drum_2", {o.x + 0.65f, o.y, o.z + 0.05f}, {0.60f, 0.95f, 0.60f}, BlockType::HazardStripe, grp));
        out.push_back(makePart("Drum_3", {o.x + 0.30f, o.y, o.z + 0.65f}, {0.60f, 0.95f, 0.60f}, BlockType::DarkSteel, grp));
    } else if (id == "ind_pallet") {
        // Wooden Cargo Pallet + Stacked Boxes
        out.push_back(makePart("Pallet_Base", {o.x, o.y, o.z}, {1.20f, 0.15f, 1.00f}, BlockType::WoodWarm, grp));
        out.push_back(makePart("Pallet_Box1", {o.x + 0.08f, o.y + 0.15f, o.z + 0.08f}, {0.50f, 0.55f, 0.45f}, BlockType::WoodWarm, grp));
        out.push_back(makePart("Pallet_Box2", {o.x + 0.62f, o.y + 0.15f, o.z + 0.08f}, {0.50f, 0.45f, 0.80f}, BlockType::HazardStripe, grp));
        out.push_back(makePart("Pallet_Box3", {o.x + 0.15f, o.y + 0.70f, o.z + 0.15f}, {0.45f, 0.40f, 0.45f}, BlockType::WoodWarm, grp));
    } else if (id == "ind_barrier") {
        // Concrete Jersey / Hazard Security Barrier
        out.push_back(makePart("Barrier_Base", {o.x, o.y, o.z}, {2.00f, 0.35f, 0.60f}, BlockType::Concrete, grp));
        out.push_back(makePart("Barrier_Top",  {o.x, o.y + 0.35f, o.z + 0.12f}, {2.00f, 0.65f, 0.36f}, BlockType::HazardStripe, grp));
    } else if (id == "arch_stairs") {
        // 6-Step Industrial Staircase (1.5m wide, 1.5m rise, 2.4m run)
        for (int i = 0; i < 6; ++i) {
            float sy = 0.25f * static_cast<float>(i + 1);
            float sz = 0.40f * static_cast<float>(i);
            out.push_back(makePart("Step_" + std::to_string(i + 1),
                                   {o.x, o.y, o.z + sz}, {1.50f, sy, 0.40f},
                                   BlockType::DarkSteel, grp, TileBoxKind::FloorSlab));
        }
    } else if (id == "arch_catwalk") {
        // Elevated Metal Grate Catwalk + Side Railings
        out.push_back(makePart("Catwalk_Deck",  {o.x, o.y, o.z}, {3.00f, 0.12f, 1.40f}, BlockType::Grate, grp, TileBoxKind::FloorSlab));
        out.push_back(makePart("Catwalk_RailN", {o.x, o.y + 0.12f, o.z}, {3.00f, 0.95f, 0.08f}, BlockType::DarkSteel, grp));
        out.push_back(makePart("Catwalk_RailS", {o.x, o.y + 0.12f, o.z + 1.32f}, {3.00f, 0.95f, 0.08f}, BlockType::DarkSteel, grp));
    } else if (id == "arch_glass_part") {
        // Security Viewing Partition (Concrete Knee-Wall + Glass Pane + Steel Top Frame)
        out.push_back(makePart("Part_Base",  {o.x, o.y, o.z}, {2.40f, 1.00f, 0.25f}, BlockType::Concrete, grp));
        out.push_back(makePart("Part_Glass", {o.x, o.y + 1.00f, o.z + 0.05f}, {2.40f, 1.35f, 0.15f}, BlockType::Glass, grp, TileBoxKind::Window));
        out.push_back(makePart("Part_Frame", {o.x, o.y + 2.35f, o.z}, {2.40f, 0.25f, 0.25f}, BlockType::DarkSteel, grp));
    } else if (id == "arch_grate_fence") {
        // Industrial Chainlink / Grate Fence + 2 Posts
        out.push_back(makePart("Fence_PostL", {o.x, o.y, o.z}, {0.15f, 2.40f, 0.15f}, BlockType::DarkSteel, grp));
        out.push_back(makePart("Fence_PostR", {o.x + 2.25f, o.y, o.z}, {0.15f, 2.40f, 0.15f}, BlockType::DarkSteel, grp));
        out.push_back(makePart("Fence_Mesh",  {o.x + 0.15f, o.y + 0.10f, o.z + 0.04f}, {2.10f, 2.20f, 0.08f}, BlockType::Grate, grp));
    } else if (id == "furn_workbench") {
        // Maintenance Workbench + Tool Pegboard
        out.push_back(makePart("Bench_Top",  {o.x, o.y + 0.85f, o.z}, {2.10f, 0.10f, 0.80f}, BlockType::WoodWarm, grp));
        out.push_back(makePart("Bench_LegL", {o.x + 0.05f, o.y, o.z + 0.05f}, {0.12f, 0.85f, 0.70f}, BlockType::DarkSteel, grp));
        out.push_back(makePart("Bench_LegR", {o.x + 1.93f, o.y, o.z + 0.05f}, {0.12f, 0.85f, 0.70f}, BlockType::DarkSteel, grp));
        out.push_back(makePart("Bench_Back", {o.x + 0.05f, o.y + 0.95f, o.z}, {2.00f, 0.80f, 0.08f}, BlockType::Grate, grp));
    } else if (id == "furn_table") {
        // Metal Cafeteria / Utility Table (4 Legs + Top)
        out.push_back(makePart("Table_Top", {o.x, o.y + 0.75f, o.z}, {1.60f, 0.08f, 0.90f}, BlockType::TechPanel, grp));
        out.push_back(makePart("Table_L1",  {o.x + 0.05f, o.y, o.z + 0.05f}, {0.08f, 0.75f, 0.08f}, BlockType::DarkSteel, grp));
        out.push_back(makePart("Table_L2",  {o.x + 1.47f, o.y, o.z + 0.05f}, {0.08f, 0.75f, 0.08f}, BlockType::DarkSteel, grp));
        out.push_back(makePart("Table_L3",  {o.x + 0.05f, o.y, o.z + 0.77f}, {0.08f, 0.75f, 0.08f}, BlockType::DarkSteel, grp));
        out.push_back(makePart("Table_L4",  {o.x + 1.47f, o.y, o.z + 0.77f}, {0.08f, 0.75f, 0.08f}, BlockType::DarkSteel, grp));
    } else if (id == "furn_desk") {
        // Office / Security Desk with Drawer Pedestal
        out.push_back(makePart("Desk_Top",     {o.x, o.y + 0.75f, o.z}, {1.50f, 0.08f, 0.75f}, BlockType::WoodWarm, grp));
        out.push_back(makePart("Desk_Drawers", {o.x + 0.95f, o.y, o.z + 0.05f}, {0.50f, 0.75f, 0.65f}, BlockType::DarkSteel, grp));
        out.push_back(makePart("Desk_LegL",    {o.x + 0.05f, o.y, o.z + 0.05f}, {0.10f, 0.75f, 0.65f}, BlockType::DarkSteel, grp));
    } else if (id == "furn_bunk") {
        // Dormitory Metal Bunk Bed
        out.push_back(makePart("Bunk_Post1", {o.x, o.y, o.z}, {0.10f, 1.95f, 0.10f}, BlockType::DarkSteel, grp));
        out.push_back(makePart("Bunk_Post2", {o.x + 1.90f, o.y, o.z}, {0.10f, 1.95f, 0.10f}, BlockType::DarkSteel, grp));
        out.push_back(makePart("Bunk_Post3", {o.x, o.y, o.z + 0.85f}, {0.10f, 1.95f, 0.10f}, BlockType::DarkSteel, grp));
        out.push_back(makePart("Bunk_Post4", {o.x + 1.90f, o.y, o.z + 0.85f}, {0.10f, 1.95f, 0.10f}, BlockType::DarkSteel, grp));
        out.push_back(makePart("Bunk_Low",   {o.x + 0.05f, o.y + 0.40f, o.z + 0.05f}, {1.90f, 0.20f, 0.85f}, BlockType::GreyTile, grp));
        out.push_back(makePart("Bunk_High",  {o.x + 0.05f, o.y + 1.35f, o.z + 0.05f}, {1.90f, 0.20f, 0.85f}, BlockType::GreyTile, grp));
    } else if (id == "furn_bench") {
        // Locker Room Wooden Bench
        out.push_back(makePart("Seat_Top",  {o.x, o.y + 0.45f, o.z}, {1.80f, 0.08f, 0.45f}, BlockType::WoodWarm, grp));
        out.push_back(makePart("Seat_LegL", {o.x + 0.15f, o.y, o.z + 0.05f}, {0.10f, 0.45f, 0.35f}, BlockType::DarkSteel, grp));
        out.push_back(makePart("Seat_LegR", {o.x + 1.55f, o.y, o.z + 0.05f}, {0.10f, 0.45f, 0.35f}, BlockType::DarkSteel, grp));
    } else if (id == "furn_medkit") {
        // Wall-Mounted First Aid Cabinet
        out.push_back(makePart("Medkit_Box",   {o.x, o.y + 1.30f, o.z}, {0.50f, 0.60f, 0.22f}, BlockType::WhiteTile, grp));
        out.push_back(makePart("Medkit_Cross", {o.x + 0.18f, o.y + 1.52f, o.z + 0.21f}, {0.14f, 0.16f, 0.05f}, BlockType::HazardStripe, grp));
    }
    return out;
}

void ZoneClipboard::clear() {
    boxes_.clear();
    props_.clear();
    size_ = {0.0f, 0.0f, 0.0f};
}

bool ZoneClipboard::copyFromSelection(const TileTypeDef& tile, const SelectionModel& selection,
                                      bool fromVariant, int variantIdx) {
    clear();
    if (selection.empty()) return false;

    const auto& srcBoxes = (fromVariant && variantIdx >= 0 && variantIdx < static_cast<int>(tile.variants.size()))
                               ? tile.variants[variantIdx].extraBoxes
                               : tile.customBoxes;
    const auto& srcProps = (fromVariant && variantIdx >= 0 && variantIdx < static_cast<int>(tile.variants.size()))
                               ? tile.variants[variantIdx].extraProps
                               : tile.props;

    Vec3 minP{1e9f, 1e9f, 1e9f};
    Vec3 maxP{-1e9f, -1e9f, -1e9f};
    auto expand = [&](const Vec3& a, const Vec3& b) {
        minP.x = std::min(minP.x, std::min(a.x, b.x));
        minP.y = std::min(minP.y, std::min(a.y, b.y));
        minP.z = std::min(minP.z, std::min(a.z, b.z));
        maxP.x = std::max(maxP.x, std::max(a.x, b.x));
        maxP.y = std::max(maxP.y, std::max(a.y, b.y));
        maxP.z = std::max(maxP.z, std::max(a.z, b.z));
    };

    for (const auto& ref : selection.items()) {
        if (ref.kind == ObjectKind::TileBox && ref.subIndex >= 0 &&
            ref.subIndex < static_cast<int>(srcBoxes.size())) {
            const auto& bx = srcBoxes[ref.subIndex];
            boxes_.push_back(bx);
            expand(bx.pos, bx.pos + bx.size);
        } else if (ref.kind == ObjectKind::TileProp && ref.subIndex >= 0 &&
                   ref.subIndex < static_cast<int>(srcProps.size())) {
            auto pr = srcProps[ref.subIndex];
            if (!pr.useExactPos) {
                pr.useExactPos = true;
                pr.exactPos = {tile.width * 0.5f, 0.0f, tile.depth * 0.5f};
            }
            props_.push_back(pr);
            expand(pr.exactPos - Vec3{0.4f, 0.0f, 0.4f}, pr.exactPos + Vec3{0.4f, 1.2f, 0.4f});
        }
    }

    if (empty()) return false;

    // Normalize relative to minP (XZ) and 0 (keep Y relative to floor)
    Vec3 origin{minP.x, 0.0f, minP.z};
    for (auto& bx : boxes_) bx.pos = bx.pos - origin;
    for (auto& pr : props_) pr.exactPos = pr.exactPos - origin;
    size_ = {std::max(0.2f, maxP.x - minP.x), std::max(0.2f, maxP.y - minP.y), std::max(0.2f, maxP.z - minP.z)};
    return true;
}

void ZoneClipboard::rotateCW() {
    if (empty()) return;
    // Rotate 90 deg CW in XZ: (x, z) -> (size_.z - z, x)
    float oldW = size_.x;
    float oldD = size_.z;
    for (auto& bx : boxes_) {
        Vec3 c = bx.pos + bx.size * 0.5f;
        Vec3 nc{oldD - c.z, c.y, c.x};
        std::swap(bx.size.x, bx.size.z);
        bx.pos = {snap05(nc.x - bx.size.x * 0.5f), bx.pos.y, snap05(nc.z - bx.size.z * 0.5f)};
        bx.yawDeg = std::fmod(bx.yawDeg + 90.0f, 360.0f);
    }
    for (auto& pr : props_) {
        Vec3 p = pr.exactPos;
        pr.exactPos = {snap05(oldD - p.z), p.y, snap05(p.x)};
        pr.yawDeg = std::fmod(pr.yawDeg + 90.0f, 360.0f);
    }
    size_.x = oldD;
    size_.z = oldW;
}

std::vector<AABB> ZoneClipboard::previewAABBs(const Vec3& anchorLocal, float tileFloorY) const {
    std::vector<AABB> out;
    out.reserve(boxes_.size() + props_.size());
    for (const auto& bx : boxes_) {
        Vec3 p = anchorLocal + bx.pos;
        out.push_back({{p.x, tileFloorY + p.y, p.z},
                       {p.x + bx.size.x, tileFloorY + p.y + bx.size.y, p.z + bx.size.z}});
    }
    for (const auto& pr : props_) {
        Vec3 p = anchorLocal + pr.exactPos;
        out.push_back({{p.x - 0.42f, tileFloorY + p.y, p.z - 0.42f},
                       {p.x + 0.42f, tileFloorY + p.y + 1.35f, p.z + 0.42f}});
    }
    return out;
}

bool ZoneClipboard::pasteIntoTile(TileTypeDef& tile, const Vec3& anchorLocal,
                                  bool intoVariant, int variantIdx,
                                  std::vector<ObjectRef>& outCreated) const {
    if (empty()) return false;
    outCreated.clear();

    auto& dstBoxes = (intoVariant && variantIdx >= 0 && variantIdx < static_cast<int>(tile.variants.size()))
                         ? tile.variants[variantIdx].extraBoxes
                         : tile.customBoxes;
    auto& dstProps = (intoVariant && variantIdx >= 0 && variantIdx < static_cast<int>(tile.variants.size()))
                         ? tile.variants[variantIdx].extraProps
                         : tile.props;

    for (auto bx : boxes_) {
        bx.pos = {snap05(anchorLocal.x + bx.pos.x), snap05(bx.pos.y), snap05(anchorLocal.z + bx.pos.z)};
        int idx = static_cast<int>(dstBoxes.size());
        dstBoxes.push_back(std::move(bx));
        outCreated.push_back({ObjectKind::TileBox, static_cast<uint64_t>(idx), idx});
    }
    for (auto pr : props_) {
        pr.useExactPos = true;
        pr.exactPos = {snap05(anchorLocal.x + pr.exactPos.x), snap05(pr.exactPos.y), snap05(anchorLocal.z + pr.exactPos.z)};
        int idx = static_cast<int>(dstProps.size());
        dstProps.push_back(std::move(pr));
        outCreated.push_back({ObjectKind::TileProp, static_cast<uint64_t>(idx), idx});
    }
    return !outCreated.empty();
}

} // namespace mega::editor
