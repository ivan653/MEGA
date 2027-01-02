#include "world/gen/GeneratorInternal.hpp"
#include "world/gen/TileSetConfig.hpp"
#include <algorithm>
#include <cmath>

namespace mega::gen_detail {

namespace {

// Local-space room coordinate frame so EVERY POI room is 100% orientation-agnostic:
//   v = 0      -> entry wall (touching corridor)
//   v = depth  -> far back wall
//   u in [0, width] -> left-to-right facing INTO the room from the entry wall
struct RoomFrame {
    float ox = 0.0f, oz = 0.0f; // World position of (u=0, v=0)
    float ux = 1.0f, uz = 0.0f; // Unit vector along +u
    float vx = 0.0f, vz = 1.0f; // Unit vector along +v (into room)
    float width = 5.0f;
    float depth = 5.0f;
    float fy0 = static_cast<float>(FLOOR_Y);

    static RoomFrame fromPlan(const PoiRoomPlan& plan) {
        float fx0 = static_cast<float>(plan.x0);
        float fz0 = static_cast<float>(plan.z0);
        float fx1 = static_cast<float>(plan.x1 + 1);
        float fz1 = static_cast<float>(plan.z1 + 1);
        float wX = fx1 - fx0;
        float dZ = fz1 - fz0;
        RoomFrame f;
        switch (plan.entrySide) {
            case 0: // North wall (z = fz0) is entry -> +v = +Z, +u = +X
                f.ox = fx0; f.oz = fz0;
                f.ux = 1.0f; f.uz = 0.0f;
                f.vx = 0.0f; f.vz = 1.0f;
                f.width = wX; f.depth = dZ;
                break;
            case 1: // South wall (z = fz1) is entry -> +v = -Z, +u = -X
                f.ox = fx1; f.oz = fz1;
                f.ux = -1.0f; f.uz = 0.0f;
                f.vx = 0.0f; f.vz = -1.0f;
                f.width = wX; f.depth = dZ;
                break;
            case 2: // West wall (x = fx0) is entry -> +v = +X, +u = -Z
                f.ox = fx0; f.oz = fz1;
                f.ux = 0.0f; f.uz = -1.0f;
                f.vx = 1.0f; f.vz = 0.0f;
                f.width = dZ; f.depth = wX;
                break;
            default: // East wall (x = fx1) is entry -> +v = -X, +u = +Z
                f.ox = fx1; f.oz = fz0;
                f.ux = 0.0f; f.uz = 1.0f;
                f.vx = -1.0f; f.vz = 0.0f;
                f.width = dZ; f.depth = wX;
                break;
        }
        return f;
    }

    Vec3 pt(float u, float yOff, float v) const {
        return {ox + ux * u + vx * v, fy0 + yOff, oz + uz * u + vz * v};
    }

    AABB box(float u0, float y0, float v0, float u1, float y1, float v1) const {
        Vec3 a = pt(u0, y0, v0);
        Vec3 b = pt(u1, y1, v1);
        return {
            {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)},
            {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}
        };
    }

    // World integer outward normal from local (du, dv) direction
    void dirNormal(float du, float dv, int& outNX, int& outNZ) const {
        float wx = ux * du + vx * dv;
        float wz = uz * du + vz * dv;
        outNX = static_cast<int>(std::lround(wx));
        outNZ = static_cast<int>(std::lround(wz));
    }

    // Checks that the concrete wall directly behind a local-space span is 100% solid (no doorway/archway/glass!)
    // wallDu, wallDv point INTO the backing wall (e.g. (-1,0) for Left wall u=0, (1,0) for Right wall u=W, (0,1) for Back wall v=D)
    bool hasSolidWallBehind(const WorldGrid& w, float u0, float v0, float u1, float v1,
                            float wallDu, float wallDv) const {
        const float step = 0.45f;
        float lenU = std::abs(u1 - u0);
        float lenV = std::abs(v1 - v0);
        int samples = std::max(2, static_cast<int>(std::ceil(std::max(lenU, lenV) / step)) + 1);
        for (int i = 0; i < samples; ++i) {
            float t = static_cast<float>(i) / static_cast<float>(samples - 1);
            float u = u0 + (u1 - u0) * t + wallDu * 0.45f;
            float v = v0 + (v1 - v0) * t + wallDv * 0.45f;
            Vec3 p = pt(u, 0.5f, v);
            int ix = static_cast<int>(std::floor(p.x));
            int iz = static_cast<int>(std::floor(p.z));
            BlockType b0 = w.getBlock(ix, FLOOR_Y, iz);
            BlockType b1 = w.getBlock(ix, FLOOR_Y + 1, iz);
            if (b0 == BlockType::Air || b0 == BlockType::Glass ||
                b1 == BlockType::Air || b1 == BlockType::Glass) {
                return false;
            }
        }
        return true;
    }
};

void addCeilLight(WorldGrid& w, std::vector<PointLight3D>& lights,
                  float cx, float cy, float cz,
                  BlockType mat, Vec3 color, float radius, float intensity,
                  bool flickers, int regX, int regZ) {
    w.addProp({{cx - 0.30f, cy - 0.06f, cz - 0.15f}, {cx + 0.30f, cy + 0.04f, cz + 0.15f}},
              mat, false, true, true, regX, regZ);
    PointLight3D pl;
    pl.pos = {cx, cy - 0.25f, cz};
    pl.color = color;
    pl.radius = radius;
    pl.intensity = intensity;
    pl.flickers = flickers;
    pl.flickerPhase = std::fmod(std::abs(cx * 0.41f + cz * 0.27f), 6.28f);
    pl.regX = regX;
    pl.regZ = regZ;
    lights.push_back(pl);
}

void buildRackUnitLocal(WorldGrid& w, std::vector<LootSurface>& lootSurfaces,
                        const RoomFrame& rf, float u0, float v0, float su, float sv,
                        int regX, int regZ, Rng& rng) {
    const float h = 2.15f;
    const float postT = 0.05f;
    const float midV = v0 + sv * 0.5f;

    // 4 corner posts + 2 middle divider posts (splits into two 1.05m bays)
    for (float pu : {u0, u0 + su - postT}) {
        for (float pv : {v0, midV - postT * 0.5f, v0 + sv - postT}) {
            w.addProp(rf.box(pu, 0.0f, pv, pu + postT, h, pv + postT),
                      BlockType::Grate, false, false, true, regX, regZ);
        }
    }

    const float shelfY[4] = {0.20f, 0.80f, 1.40f, 2.00f};
    for (int s = 0; s < 4; ++s) {
        float sy = shelfY[s];
        w.addProp(rf.box(u0, sy, v0, u0 + su, sy + 0.05f, v0 + sv),
                  BlockType::Grate, true, false, true, regX, regZ);
        if (s < 3 && rng.chance(0.28f)) {
            w.addProp(rf.box(u0 + 0.08f, sy + 0.05f, v0 + 0.12f, u0 + su - 0.08f, sy + 0.40f, midV - 0.08f),
                      BlockType::HazardStripe, false, false, true, regX, regZ);
        } else if (s < 3) {
            float nextY = shelfY[s + 1] - 0.01f;
            lootSurfaces.push_back({
                LootSource::ShelvingRack,
                rf.box(u0 + 0.06f, sy + 0.05f, v0 + 0.06f, u0 + su - 0.06f, nextY, midV - 0.04f),
                false, {}, regX, regZ
            });
            lootSurfaces.push_back({
                LootSource::ShelvingRack,
                rf.box(u0 + 0.06f, sy + 0.05f, midV + 0.04f, u0 + su - 0.06f, nextY, v0 + sv - 0.06f),
                false, {}, regX, regZ
            });
        }
    }
}

} // namespace

void fillPoiRoomShell(WorldGrid& w, const PoiRoomPlan& plan) {
    int h = std::clamp(plan.ceilingHeight, 3, 6);
    w.fillBox(plan.x0 - 1, FLOOR_Y - 1, plan.z0 - 1,
              plan.x1 + 1, FLOOR_Y + h, plan.z1 + 1,
              BlockType::Concrete);
}

void carvePoiRoom(MegaResult& state, const PoiRoomPlan& plan) {
    auto& w = state.world;
    int h = std::clamp(plan.ceilingHeight, 3, 6);
    BlockType floorMat = (plan.type == UtilityPoiType::BreakRoom) ? BlockType::GreyTile : BlockType::TechPanel;

    w.fillBox(plan.x0, FLOOR_Y, plan.z0, plan.x1, FLOOR_Y + h - 1, plan.z1, BlockType::Air);
    w.fillBox(plan.x0, FLOOR_Y - 1, plan.z0, plan.x1, FLOOR_Y - 1, plan.z1, floorMat);
    for (int z = plan.z0; z <= plan.z1; ++z) {
        for (int x = plan.x0; x <= plan.x1; ++x) {
            if (w.getBlock(x, FLOOR_Y + h, z) != BlockType::Air) {
                w.setBlock(x, FLOOR_Y + h, z, BlockType::DarkSteel);
            }
        }
    }

    // Carve doorway / archway connecting to adjacent corridor
    if (plan.type != UtilityPoiType::PipeJunction) {
        int doorH = plan.hasDoor ? 2 : 3;
        w.fillBox(plan.entryX0, FLOOR_Y, plan.entryZ0,
                  plan.entryX1, FLOOR_Y + doorH - 1, plan.entryZ1, BlockType::Air);
        w.fillBox(plan.entryX0, FLOOR_Y - 1, plan.entryZ0,
                  plan.entryX1, FLOOR_Y - 1, plan.entryZ1, floorMat);
        if (plan.hasDoor) {
            state.poiRoomDoors.push_back(plan.door);
        }
        if (plan.hasSecondEntry) {
            w.fillBox(plan.entry2X0, FLOOR_Y, plan.entry2Z0,
                      plan.entry2X1, FLOOR_Y + 2, plan.entry2Z1, BlockType::Air);
            w.fillBox(plan.entry2X0, FLOOR_Y - 1, plan.entry2Z0,
                      plan.entry2X1, FLOOR_Y - 1, plan.entry2Z1, floorMat);
        }
        if (plan.hasThirdEntry) {
            w.fillBox(plan.entry3X0, FLOOR_Y, plan.entry3Z0,
                      plan.entry3X1, FLOOR_Y + 2, plan.entry3Z1, BlockType::Air);
            w.fillBox(plan.entry3X0, FLOOR_Y - 1, plan.entry3Z0,
                      plan.entry3X1, FLOOR_Y - 1, plan.entry3Z1, floorMat);
        }
    }

    // Carve Control Room semi-transparent viewing window (sill y=1, Glass y=2, lintel y=3)
    if (plan.hasViewingWindow) {
        w.fillBox(plan.winX0, FLOOR_Y + 1, plan.winZ0,
                  plan.winX1, FLOOR_Y + 1, plan.winZ1, BlockType::Glass);
    }

    UtilityPoiRoom rec;
    rec.type = plan.type;
    rec.zone = plan.zone;
    rec.x0 = plan.x0;
    rec.z0 = plan.z0;
    rec.x1 = plan.x1;
    rec.z1 = plan.z1;
    rec.ceilingHeight = h;
    rec.isShelterCandidate = (plan.type == UtilityPoiType::ControlRoom);
    rec.regX = plan.regX;
    rec.regZ = plan.regZ;
    state.utilityPoiRooms.push_back(rec);

    switch (plan.type) {
        case UtilityPoiType::BoilerHall:          state.utilityBoilerHallsCreated++; break;
        case UtilityPoiType::RackWarehouse:       state.utilityRackWarehousesCreated++; break;
        case UtilityPoiType::ControlRoom:         state.utilityControlRoomsCreated++; break;
        case UtilityPoiType::BreakRoom:           state.utilityBreakRoomsCreated++; break;
        case UtilityPoiType::PipeJunction:        state.utilityPipeJunctionsCreated++; break;
        case UtilityPoiType::TransformerRoom:     state.utilityTransformerRoomsCreated++; break;
        case UtilityPoiType::MaintenanceWorkshop: state.utilityWorkshopsCreated++; break;
    }
}

void furnishPoiRoom(MegaResult& state, const PoiRoomPlan& plan,
                    const GameSettings& settings, Rng& rng) {
    auto& w = state.world;
    const size_t lootStartIdx = state.lootSurfaces.size();
    const RoomFrame rf = RoomFrame::fromPlan(plan);
    const float W = rf.width;
    const float D = rf.depth;
    const float ceilH = static_cast<float>(std::clamp(plan.ceilingHeight, 3, 6));
    const float ceilY = rf.fy0 + ceilH;
    const int rx = plan.regX;
    const int rz = plan.regZ;

    // Helper lambdas for orientation-aware custom tile overrides & prop spawning
    auto computeRotationForEntrySide = [](const TileTypeDef& def, int entrySide) -> int {
        if (!def.allowRotation) return 0;
        PortSide target = PortSide::South;
        switch (entrySide) {
            case 0: target = PortSide::North; break;
            case 1: target = PortSide::South; break;
            case 2: target = PortSide::West;  break;
            default: target = PortSide::East; break;
        }
        PortSide primaryPort = PortSide::South;
        for (const auto& p : def.ports) {
            if (p.side != PortSide::Up && p.side != PortSide::Down) {
                primaryPort = p.side;
                break;
            }
        }
        for (int rot = 0; rot < 4; ++rot) {
            if (rotatePortSideCW(primaryPort, rot) == target) return rot;
        }
        return 0;
    };

    auto rotateLocalPointCW = [](Vec3 local, int tileW, int tileD, int rot90) -> Vec3 {
        float x = local.x;
        float z = local.z;
        float curW = static_cast<float>(tileW);
        float curD = static_cast<float>(tileD);
        for (int r = 0; r < (rot90 & 3); ++r) {
            float nx = curD - z;
            float nz = x;
            x = nx;
            z = nz;
            std::swap(curW, curD);
        }
        return {x, local.y, z};
    };

    auto ensureOpeningsClear = [&](BlockType floorMat) {
        auto clearSpan = [&](int ax0, int az0, int ax1, int az1, int clearH) {
            if (ax0 == 0 && ax1 == 0 && az0 == 0 && az1 == 0) return;
            int xMin = std::min(ax0, ax1), xMax = std::max(ax0, ax1);
            int zMin = std::min(az0, az1), zMax = std::max(az0, az1);
            w.fillBox(xMin, FLOOR_Y, zMin, xMax, FLOOR_Y + clearH - 1, zMax, BlockType::Air);
            w.fillBox(xMin, FLOOR_Y - 1, zMin, xMax, FLOOR_Y - 1, zMax, floorMat);
        };
        clearSpan(plan.entryX0, plan.entryZ0, plan.entryX1, plan.entryZ1, plan.hasDoor ? 2 : 3);
        if (plan.hasSecondEntry) clearSpan(plan.entry2X0, plan.entry2Z0, plan.entry2X1, plan.entry2Z1, 3);
        if (plan.hasThirdEntry)  clearSpan(plan.entry3X0, plan.entry3Z0, plan.entry3X1, plan.entry3Z1, 3);
    };

    auto spawnTileProps = [&](const TileTypeDef& def, const TileVariantDef& var,
                              int originX, int originZ, int floorY, int rot90,
                              int effW, int effD, bool spawnAnchorProps) -> int {
        int lampsSpawned = 0;
        auto emitOne = [&](const TilePropSpawnDef& pr) {
            Vec3 localP{0.0f, 0.0f, 0.0f};
            if (pr.useExactPos) {
                localP = rotateLocalPointCW(pr.exactPos, def.width, def.depth, rot90);
            } else {
                if (!spawnAnchorProps) return;
                if (!rng.chance(std::clamp(pr.spawnChance, 0.0f, 1.0f))) return;
                float cx = static_cast<float>(def.width) * 0.5f;
                float cz = static_cast<float>(def.depth) * 0.5f;
                switch (pr.anchor) {
                    case PropAnchor::Center:    localP = {cx, 0.0f, cz}; break;
                    case PropAnchor::WallNorth: localP = {cx, 0.0f, 1.6f}; break;
                    case PropAnchor::WallSouth: localP = {cx, 0.0f, static_cast<float>(def.depth) - 1.6f}; break;
                    case PropAnchor::WallWest:  localP = {1.6f, 0.0f, cz}; break;
                    case PropAnchor::WallEast:  localP = {static_cast<float>(def.width) - 1.6f, 0.0f, cz}; break;
                    case PropAnchor::CornerNW:  localP = {1.6f, 0.0f, 1.6f}; break;
                    case PropAnchor::CornerNE:  localP = {static_cast<float>(def.width) - 1.6f, 0.0f, 1.6f}; break;
                    case PropAnchor::CornerSW:  localP = {1.6f, 0.0f, static_cast<float>(def.depth) - 1.6f}; break;
                    case PropAnchor::CornerSE:  localP = {static_cast<float>(def.width) - 1.6f, 0.0f, static_cast<float>(def.depth) - 1.6f}; break;
                }
                localP = localP + pr.localOffset;
                localP = rotateLocalPointCW(localP, def.width, def.depth, rot90);
            }

            // Clamp inside room interior so props never poke into adjacent corridors
            localP.x = std::clamp(localP.x, 1.25f, std::max(1.25f, static_cast<float>(effW) - 1.25f));
            localP.z = std::clamp(localP.z, 1.25f, std::max(1.25f, static_cast<float>(effD) - 1.25f));

            Vec3 p{static_cast<float>(originX) + localP.x,
                   static_cast<float>(floorY) + localP.y,
                   static_cast<float>(originZ) + localP.z};
            float sx = std::clamp(pr.scale.x, 0.2f, 6.0f);
            float sy = std::clamp(pr.scale.y, 0.2f, 6.0f);
            float sz = std::clamp(pr.scale.z, 0.2f, 6.0f);

            if (pr.kind == TilePropKind::Crate) {
                AABB box{{p.x - 0.42f * sx, p.y, p.z - 0.42f * sz},
                         {p.x + 0.42f * sx, p.y + 0.85f * sy, p.z + 0.42f * sz}};
                w.addProp(box, BlockType::HazardStripe, true, false, true, rx, rz);
                state.lootSurfaces.push_back({LootSource::Crate,
                    {{box.min.x + 0.05f, box.max.y, box.min.z + 0.05f},
                     {box.max.x - 0.05f, box.max.y + 0.9f, box.max.z - 0.05f}},
                    false, {}, rx, rz, plan.cluster});
            } else if (pr.kind == TilePropKind::Lamp) {
                addCeilLight(w, state.pointLights, p.x, p.y, p.z,
                             BlockType::ReactorGlow,
                             {settings.lampColorR, settings.lampColorG, settings.lampColorB},
                             settings.lampRadius, settings.lampIntensity, false, rx, rz);
                lampsSpawned++;
            } else if (pr.kind == TilePropKind::Locker) {
                AABB box{{p.x - 0.45f * sx, p.y, p.z - 0.45f * sz},
                         {p.x + 0.45f * sx, p.y + 2.05f * sy, p.z + 0.45f * sz}};
                w.addProp(box, BlockType::RustPlate, true, false, true, rx, rz);
            } else if (pr.kind == TilePropKind::Cabinet || pr.kind == TilePropKind::RareCabinet) {
                AABB box{{p.x - 0.58f * sx, p.y, p.z - 0.28f * sz},
                         {p.x + 0.58f * sx, p.y + 1.96f * sy, p.z + 0.28f * sz}};
                w.addProp(box, BlockType::DarkSteel, true, false, true, rx, rz);
                state.lootSurfaces.push_back({
                    pr.kind == TilePropKind::RareCabinet ? LootSource::RareCabinet : LootSource::CabinetShelf,
                    {{box.min.x + 0.06f, p.y + 0.55f, box.min.z + 0.05f},
                     {box.max.x - 0.06f, p.y + 1.35f, box.max.z - 0.05f}},
                    false, {}, rx, rz, plan.cluster});
            } else if (pr.kind == TilePropKind::ShelvingRack) {
                AABB box{{p.x - 0.55f * sx, p.y, p.z - 0.30f * sz},
                         {p.x + 0.55f * sx, p.y + 1.85f * sy, p.z + 0.30f * sz}};
                w.addProp(box, BlockType::DarkSteel, true, false, true, rx, rz);
                state.lootSurfaces.push_back({LootSource::ShelvingRack,
                    {{box.min.x + 0.05f, p.y + 0.72f, box.min.z + 0.05f},
                     {box.max.x - 0.05f, p.y + 1.28f, box.max.z - 0.05f}},
                    false, {}, rx, rz, plan.cluster});
            }
        };

        for (const auto& pr : def.props) emitOne(pr);
        for (const auto& pr : var.extraProps) emitOne(pr);
        return lampsSpawned;
    };

    // Custom user-authored room from mega_editor injected into a real UtilityComplex slot!
    if (!plan.customTileId.empty() && state.activeTileSet) {
        if (const TileTypeDef* def = state.activeTileSet->findTile(plan.customTileId)) {
            int roomW = plan.x1 - plan.x0 + 1;
            int roomD = plan.z1 - plan.z0 + 1;
            int rot90 = computeRotationForEntrySide(*def, plan.entrySide);
            int effW = ((rot90 & 1) == 0) ? def->width : def->depth;
            int effD = ((rot90 & 1) == 0) ? def->depth : def->width;

            TileVariantDef var = def->variants.empty() ? TileVariantDef{} : def->variants.front();
            if (def->variants.size() > 1) {
                float totalW = 0.0f;
                for (const auto& v : def->variants) totalW += std::max(0.01f, v.weight);
                float pick = rng.nextFloat() * totalW;
                float acc = 0.0f;
                for (const auto& v : def->variants) {
                    acc += std::max(0.01f, v.weight);
                    if (pick <= acc) { var = v; break; }
                }
            }

            // Paint variant floor & ceiling materials inside the real room footprint
            w.fillBox(plan.x0, FLOOR_Y - 1, plan.z0, plan.x1, FLOOR_Y - 1, plan.z1, var.floorBlock);
            int ceilBlockY = FLOOR_Y + static_cast<int>(ceilH);
            for (int z = plan.z0; z <= plan.z1; ++z) {
                for (int x = plan.x0; x <= plan.x1; ++x) {
                    if (w.getBlock(x, ceilBlockY, z) != BlockType::Air) {
                        w.setBlock(x, ceilBlockY, z, var.ceilingBlock);
                    }
                }
            }

            // Center the tile shell within the room bounds (clamped to never punch outside shell)
            int shellW = roomW + 2;
            int shellD = roomD + 2;
            int originX = (plan.x0 - 1) + (shellW - effW) / 2;
            int originZ = (plan.z0 - 1) + (shellD - effD) / 2;
            int ceilInt = FLOOR_Y + static_cast<int>(ceilH);

            TileCarveContext ctx{*def, var, originX, originZ, effW, effD, FLOOR_Y, ceilInt, rot90, rx, rz};
            applyTileOverrides(w, ctx, /*carvePorts=*/false);

            int lamps = spawnTileProps(*def, var, originX, originZ, FLOOR_Y, rot90, effW, effD, /*spawnAnchorProps=*/true);
            if (lamps == 0) {
                Vec3 lc = rf.pt(W * 0.5f, ceilH - 0.18f, D * 0.5f);
                addCeilLight(w, state.pointLights, lc.x, lc.y, lc.z,
                             BlockType::ReactorGlow,
                             {settings.lampColorR, settings.lampColorG, settings.lampColorB},
                             settings.lampRadius, settings.lampIntensity * 0.90f, false, rx, rz);
            }

            ensureOpeningsClear(var.floorBlock);
            for (size_t i = lootStartIdx; i < state.lootSurfaces.size(); ++i) {
                state.lootSurfaces[i].cluster = plan.cluster;
            }
            return;
        }
    }

    switch (plan.type) {
        case UtilityPoiType::BoilerHall: {
            // Orientation-agnostic Boiler/Pump Hall:
            // v in [0..2.0] is ALWAYS a clean entry vestibule!
            // Two heavy boilers along Left wall (u=0.20..1.80) connected by vertical risers to overhead steam pipes.
            // Pressure tank & crate along Right-Back (u=W-1.80..W-0.20).
            // Overhead steam pipe + vertical drop pipe to wall shutoff valve on Left wall near entry (u=0.02..0.22, v=1.60).
            float b1V0 = 2.40f, b1V1 = std::min(4.60f, D - 3.60f);
            float b2V0 = std::max(b1V1 + 1.00f, D - 2.80f), b2V1 = D - 0.60f;

            // Boilers on Left wall (only placed where backing wall is solid — never block side archways!)
            if (rf.hasSolidWallBehind(w, 0.0f, b1V0, 0.0f, b1V1, -1.0f, 0.0f)) {
                w.addProp(rf.box(0.20f, 0.0f, b1V0, 1.80f, 3.60f, b1V1), BlockType::RustPlate, true, false, true, rx, rz);
                w.addProp(rf.box(0.85f, 3.60f, b1V0 + 0.80f, 1.25f, 3.85f, b1V0 + 1.20f), BlockType::DarkSteel, false, false, true, rx, rz);
            }
            if (rf.hasSolidWallBehind(w, 0.0f, b2V0, 0.0f, b2V1, -1.0f, 0.0f)) {
                w.addProp(rf.box(0.20f, 0.0f, b2V0, 1.80f, 3.60f, b2V1), BlockType::RustPlate, true, false, true, rx, rz);
                w.addProp(rf.box(0.85f, 3.60f, b2V0 + 0.80f, 1.25f, 3.85f, b2V0 + 1.20f), BlockType::DarkSteel, false, false, true, rx, rz);
            }

            // Pressure tank on Right-Back corner (only if backing wall is solid!)
            if (rf.hasSolidWallBehind(w, W, D - 2.60f, W, D - 0.60f, 1.0f, 0.0f)) {
                w.addProp(rf.box(W - 1.80f, 0.0f, D - 2.60f, W - 0.20f, 2.40f, D - 0.60f), BlockType::DarkSteel, true, false, true, rx, rz);
            }
            // Overhead steam manifolds routed cleanly ALONG perimeter boiler walls (never clipping the 3x3 central pillar!)
            w.addProp(rf.box(0.85f, 3.85f, b1V0, 1.25f, 4.15f, b2V1), BlockType::RustPlate, false, false, true, rx, rz);
            w.addProp(rf.box(0.85f, 4.20f, b2V0 + 0.80f, W - 0.15f, 4.50f, b2V0 + 1.15f), BlockType::RustPlate, false, false, true, rx, rz);
            w.addProp(rf.box(W - 1.20f, 4.55f, 0.15f, W - 0.85f, 4.85f, D - 0.15f), BlockType::DarkSteel, false, false, true, rx, rz);

            // Supply crate on Right-Mid wall (only if Right wall is solid)
            if (rf.hasSolidWallBehind(w, W, 2.60f, W, 3.50f, 1.0f, 0.0f)) {
                AABB crateBox = rf.box(W - 1.00f, 0.0f, 2.60f, W - 0.10f, 0.80f, 3.50f);
                w.addProp(crateBox, BlockType::HazardStripe, true, false, true, rx, rz);
                state.lootSurfaces.push_back({
                    LootSource::Crate,
                    {{crateBox.min.x + 0.05f, crateBox.max.y, crateBox.min.z + 0.05f},
                     {crateBox.max.x - 0.05f, ceilY - 0.20f, crateBox.max.z - 0.05f}},
                    false, {}, rx, rz
                });
            }

            // TWO MASTER HEADER VALVES: pick a 100% solid concrete wall (Left, Right, or Back) so valves NEVER dangle in an open archway!
            bool leftSolid  = rf.hasSolidWallBehind(w, 0.0f, 1.00f, 0.0f, 2.30f, -1.0f, 0.0f);
            bool rightSolid = rf.hasSolidWallBehind(w, W,    1.00f, W,    2.30f,  1.0f, 0.0f);
            bool backSolid  = rf.hasSolidWallBehind(w, 1.20f, D,    2.80f, D,     0.0f, 1.0f);

            int vnx = 0, vnz = 0;
            Vec3 steamValvePos{}, gasValvePos{};
            if (leftSolid) {
                rf.dirNormal(1.0f, 0.0f, vnx, vnz);
                float sv = 1.25f, gv = 2.00f;
                w.addProp(rf.box(0.02f, 1.35f, sv - 0.08f, 0.22f, 3.85f, sv + 0.08f), BlockType::DarkSteel, false, false, true, rx, rz);
                w.addProp(rf.box(0.02f, 1.18f, sv - 0.16f, 0.28f, 1.52f, sv + 0.16f), BlockType::HazardStripe, true, false, true, rx, rz);
                w.addProp(rf.box(0.02f, 1.35f, gv - 0.08f, 0.22f, 3.85f, gv + 0.08f), BlockType::RustPlate, false, false, true, rx, rz);
                w.addProp(rf.box(0.02f, 1.18f, gv - 0.16f, 0.28f, 1.52f, gv + 0.16f), BlockType::SewerLamp, true, true, true, rx, rz);
                steamValvePos = rf.pt(0.24f, 1.35f, sv);
                gasValvePos   = rf.pt(0.24f, 1.35f, gv);
            } else if (rightSolid) {
                rf.dirNormal(-1.0f, 0.0f, vnx, vnz);
                float sv = 1.25f, gv = 2.00f;
                w.addProp(rf.box(W - 0.22f, 1.35f, sv - 0.08f, W - 0.02f, 3.85f, sv + 0.08f), BlockType::DarkSteel, false, false, true, rx, rz);
                w.addProp(rf.box(W - 0.28f, 1.18f, sv - 0.16f, W - 0.02f, 1.52f, sv + 0.16f), BlockType::HazardStripe, true, false, true, rx, rz);
                w.addProp(rf.box(W - 0.22f, 1.35f, gv - 0.08f, W - 0.02f, 3.85f, gv + 0.08f), BlockType::RustPlate, false, false, true, rx, rz);
                w.addProp(rf.box(W - 0.28f, 1.18f, gv - 0.16f, W - 0.02f, 1.52f, gv + 0.16f), BlockType::SewerLamp, true, true, true, rx, rz);
                steamValvePos = rf.pt(W - 0.24f, 1.35f, sv);
                gasValvePos   = rf.pt(W - 0.24f, 1.35f, gv);
            } else if (backSolid) {
                rf.dirNormal(0.0f, -1.0f, vnx, vnz);
                float su = 1.60f, gu = 2.40f;
                w.addProp(rf.box(su - 0.08f, 1.35f, D - 0.22f, su + 0.08f, 3.85f, D - 0.02f), BlockType::DarkSteel, false, false, true, rx, rz);
                w.addProp(rf.box(su - 0.16f, 1.18f, D - 0.28f, su + 0.16f, 1.52f, D - 0.02f), BlockType::HazardStripe, true, false, true, rx, rz);
                w.addProp(rf.box(gu - 0.08f, 1.35f, D - 0.22f, gu + 0.08f, 3.85f, D - 0.02f), BlockType::RustPlate, false, false, true, rx, rz);
                w.addProp(rf.box(gu - 0.16f, 1.18f, D - 0.28f, gu + 0.16f, 1.52f, D - 0.02f), BlockType::SewerLamp, true, true, true, rx, rz);
                steamValvePos = rf.pt(su, 1.35f, D - 0.24f);
                gasValvePos   = rf.pt(gu, 1.35f, D - 0.24f);
            } else {
                // Guaranteed fallback valve pedestal inside the boiler hall so Master Valves are NEVER missing!
                rf.dirNormal(0.0f, -1.0f, vnx, vnz);
                float su = W * 0.38f, gu = W * 0.62f, pv = D * 0.55f;
                w.addProp(rf.box(su - 0.14f, 0.0f, pv - 0.14f, su + 0.14f, 1.52f, pv + 0.14f), BlockType::HazardStripe, true, false, true, rx, rz);
                w.addProp(rf.box(gu - 0.14f, 0.0f, pv - 0.14f, gu + 0.14f, 1.52f, pv + 0.14f), BlockType::SewerLamp, true, true, true, rx, rz);
                steamValvePos = rf.pt(su, 1.35f, pv - 0.18f);
                gasValvePos   = rf.pt(gu, 1.35f, pv - 0.18f);
            }

            {
                PipeHazardPlacement ph;
                ph.kind = PipeHazardKind::SteamLeak;
                ph.circuitId = plan.steamCircuitId;
                ph.isMasterValve = true;
                ph.leakPos = rf.pt(W * 0.5f, 3.65f, b1V0 + 1.00f);
                ph.leakDir = {0.0f, -1.0f, 0.0f};
                ph.hazardRadius = 2.2f;
                ph.soundMaskRadius = 11.0f;
                ph.hasValve = true;
                ph.valvePos = steamValvePos;
                ph.valveNormalX = vnx;
                ph.valveNormalZ = vnz;
                ph.regX = rx;
                ph.regZ = rz;
                state.pipeHazards.push_back(ph);
                state.utilitySteamLeaksCreated++;

                PipeHazardPlacement phg;
                phg.kind = PipeHazardKind::GasLeak;
                phg.circuitId = plan.gasCircuitId;
                phg.isMasterValve = true;
                phg.leakPos = rf.pt(W * 0.5f, 3.65f, b2V0 + 1.00f);
                phg.leakDir = {0.0f, -1.0f, 0.0f};
                phg.hazardRadius = 1.8f;
                phg.soundMaskRadius = 0.0f;
                phg.hasValve = true;
                phg.valvePos = gasValvePos;
                phg.valveNormalX = vnx;
                phg.valveNormalZ = vnz;
                phg.regX = rx;
                phg.regZ = rz;
                state.pipeHazards.push_back(phg);
                state.utilityGasLeaksCreated++;
            }

            Vec3 l1 = rf.pt(W * 0.5f, ceilH - 0.40f, D * 0.28f);
            Vec3 l2 = rf.pt(W * 0.5f, ceilH - 0.40f, D * 0.72f);
            Vec3 coldCol{settings.lampColorR, settings.lampColorG, settings.lampColorB};
            addCeilLight(w, state.pointLights, l1.x, l1.y, l1.z,
                         BlockType::ReactorGlow, coldCol, settings.lampRadius * 1.15f,
                         settings.lampIntensity * 1.1f, false, rx, rz);
            addCeilLight(w, state.pointLights, l2.x, l2.y, l2.z,
                         BlockType::ReactorGlow, coldCol, settings.lampRadius * 1.15f,
                         settings.lampIntensity * 1.1f, (plan.zone == UtilityZone::BlackoutDark), rx, rz);
            break;
        }
        case UtilityPoiType::RackWarehouse: {
            // Orientation-agnostic Rack Warehouse:
            // v in [0..1.80] is ALWAYS an unobstructed entry apron; 3 parallel rack rows run along +v
            // with >= 1.35m stealth aisles and a 1.10m central cross-sightline aisle!
            float usableW = W - 1.20f;
            float rowSpacing = usableW / 3.0f;
            float rackSegLen = std::clamp((D - 3.60f) * 0.5f, 1.60f, 2.20f);
            float vStart1 = 1.85f;
            float vStart2 = vStart1 + rackSegLen + 1.10f;

            for (int r = 0; r < 3; ++r) {
                float u0 = 0.65f + r * rowSpacing;
                if (u0 + 0.60f <= W - 0.85f) {
                    buildRackUnitLocal(w, state.lootSurfaces, rf, u0, vStart1, 0.60f, rackSegLen, rx, rz, rng);
                    if (vStart2 + rackSegLen <= D - 0.50f) {
                        buildRackUnitLocal(w, state.lootSurfaces, rf, u0, vStart2, 0.60f, rackSegLen, rx, rz, rng);
                    }
                }
            }
            // Pallet crates along Right side wall (clear of BOTH North and South through-pass entrances!)
            for (float cv : {2.20f, D - 3.00f}) {
                AABB cb = rf.box(W - 0.90f, 0.0f, cv, W - 0.10f, 0.80f, cv + 0.80f);
                w.addProp(cb, BlockType::HazardStripe, true, false, true, rx, rz);
                state.lootSurfaces.push_back({
                    LootSource::Crate,
                    {{cb.min.x + 0.05f, cb.max.y, cb.min.z + 0.05f},
                     {cb.max.x - 0.05f, ceilY - 0.20f, cb.max.z - 0.05f}},
                    false, {}, rx, rz
                });
            }
            Vec3 l1 = rf.pt(W * 0.30f, ceilH - 0.20f, D * 0.50f);
            Vec3 l2 = rf.pt(W * 0.72f, ceilH - 0.20f, D * 0.50f);
            addCeilLight(w, state.pointLights, l1.x, l1.y, l1.z,
                         BlockType::ReactorGlow, {settings.lampColorR, settings.lampColorG, settings.lampColorB},
                         settings.lampRadius, settings.lampIntensity,
                         (plan.zone == UtilityZone::BlackoutDark), rx, rz);
            addCeilLight(w, state.pointLights, l2.x, l2.y, l2.z,
                         BlockType::ReactorGlow, {settings.lampColorR, settings.lampColorG, settings.lampColorB},
                         settings.lampRadius, settings.lampIntensity * 0.85f, false, rx, rz);
            break;
        }
        case UtilityPoiType::ControlRoom: {
            // Orientation-agnostic Control / Security Post (shelter candidate):
            // Doorway is near one corner of v=0; viewing window sits alongside it.
            // Keep desk cleanly under the window (leaving >= 1.25m clear doorway swing zone!)
            // Compute local U of doorway center so desk sits on the OTHER side of the entry wall!
            float doorWorldX = static_cast<float>(plan.entryX0) + 0.5f;
            float doorWorldZ = static_cast<float>(plan.entryZ0) + 0.5f;
            float doorU = (doorWorldX - rf.ox) * rf.ux + (doorWorldZ - rf.oz) * rf.uz;
            bool doorOnRight = (doorU > W * 0.5f);

            float deskU0 = doorOnRight ? 0.30f : (W - 2.60f);
            float deskU1 = doorOnRight ? 2.60f : (W - 0.30f);
            // Console desk flush against entry viewing-window wall (v = 0.05..0.85)
            w.addProp(rf.box(deskU0, 0.0f, 0.05f, deskU1, 0.90f, 0.85f), BlockType::DarkSteel, true, false, true, rx, rz);
            // Sloped monitor unit at back edge of desk (v = 0.08..0.38)
            w.addProp(rf.box(deskU0 + 0.15f, 0.90f, 0.08f, deskU1 - 0.15f, 1.22f, 0.38f), BlockType::TechPanel, true, false, true, rx, rz);
            // Loot surface ONLY on the clear front desk shelf (v = 0.42..0.82, zero overlap with monitor!)
            state.lootSurfaces.push_back({
                LootSource::Crate,
                rf.box(deskU0 + 0.10f, 0.90f, 0.42f, deskU1 - 0.10f, 1.80f, 0.82f),
                false, {}, rx, rz
            });
            // Breaker / server rack flush against far back wall (only if no 2nd rear checkpoint exit!)
            if (!plan.hasSecondEntry) {
                w.addProp(rf.box(1.40f, 0.0f, D - 0.65f, std::min(W - 0.40f, 3.40f), 2.20f, D - 0.05f),
                          BlockType::Grate, true, false, true, rx, rz);
            } else {
                w.addProp(rf.box(0.05f, 0.0f, 2.00f, 0.65f, 2.20f, 3.80f),
                          BlockType::Grate, true, false, true, rx, rz);
            }

            Vec3 lc = rf.pt(W * 0.5f, ceilH - 0.15f, D * 0.52f);
            addCeilLight(w, state.pointLights, lc.x, lc.y, lc.z,
                         BlockType::ReactorGlow, {settings.lampColorR, settings.lampColorG, settings.lampColorB},
                         settings.lampRadius * 0.95f, settings.lampIntensity, false, rx, rz);
            break;
        }
        case UtilityPoiType::BreakRoom: {
            // Orientation-agnostic Staff Break & Locker Room:
            // v in [0..1.60] is ALWAYS clear doorway swing vestibule!
            // 3 flush hideable lockers along Left wall (u=0, v=1.90, 3.00, 4.10) with tight 0.04m margin so ALL 3 place!
            int lnx = 0, lnz = 0;
            rf.dirNormal(1.0f, 0.0f, lnx, lnz);
            for (int k = 0; k < 3; ++k) {
                float lv = 2.05f + k * 1.12f;
                if (lv + 0.60f > D - 0.20f) break;
                Vec3 wp = rf.pt(0.0f, 0.0f, lv);
                placeHideableLocker(w, state.lockers, state.lootSurfaces,
                                    wp.x, wp.z, lnx, lnz, rx, rz, state.spawnPos, 0.04f);
            }
            // Break table on Right-Back side (u = W-1.50..W-0.30, v = 2.40..4.20) — NEVER blocks entry!
            float tu0 = W - 1.50f, tu1 = W - 0.30f;
            float tv0 = 2.40f, tv1 = std::min(4.20f, D - 0.80f);
            w.addProp(rf.box(tu0, 0.72f, tv0, tu1, 0.80f, tv1), BlockType::WoodWarm, true, false, true, rx, rz);
            for (float lu : {tu0 + 0.05f, tu1 - 0.15f}) {
                for (float lv : {tv0 + 0.05f, tv1 - 0.15f}) {
                    w.addProp(rf.box(lu, 0.0f, lv, lu + 0.10f, 0.72f, lv + 0.10f), BlockType::Grate, true, false, true, rx, rz);
                }
            }
            state.lootSurfaces.push_back({
                LootSource::Crate,
                rf.box(tu0 + 0.05f, 0.80f, tv0 + 0.05f, tu1 - 0.05f, 1.75f, tv1 - 0.05f),
                false, {}, rx, rz
            });
            // Wall medkit cabinet against far back wall (ONLY if back wall is solid Concrete — never float in mid-air!)
            if (rf.hasSolidWallBehind(w, W * 0.5f - 0.55f, D, W * 0.5f + 0.55f, D, 0.0f, 1.0f)) {
                w.addProp(rf.box(W * 0.5f - 0.55f, 1.15f, D - 0.35f, W * 0.5f + 0.55f, 1.85f, D - 0.05f),
                          BlockType::WhiteTile, true, false, true, rx, rz);
            }

            Vec3 lc = rf.pt(W * 0.5f, ceilH - 0.15f, D * 0.52f);
            addCeilLight(w, state.pointLights, lc.x, lc.y, lc.z,
                         BlockType::ReactorGlow, {settings.lampColorR, settings.lampColorG, settings.lampColorB},
                         settings.lampRadius, settings.lampIntensity, false, rx, rz);
            break;
        }
        case UtilityPoiType::PipeJunction: {
            // 5x5m Pipe Junction Hub placed at a real 3-way or 4-way corridor intersection:
            // Central 1x1m steel pillar at center cell with 2.0m clear passage on all 4 sides.
            // Overhead manifold pipes extend ONLY toward open corridor sides; closed sides drop into vertical risers.
            const float fx0 = static_cast<float>(plan.x0);
            const float fz0 = static_cast<float>(plan.z0);
            const float fx1 = static_cast<float>(plan.x1 + 1);
            const float fz1 = static_cast<float>(plan.z1 + 1);
            const float fy0 = rf.fy0;
            const float px = fx0 + 2.0f;
            const float pz = fz0 + 2.0f;

            w.addProp({{px, fy0, pz}, {px + 1.0f, ceilY, pz + 1.0f}},
                      BlockType::DarkSteel, true, false, true, rx, rz);
            // Vertical riser pipes on North/South faces of central pillar
            w.addProp({{px + 0.30f, fy0, pz - 0.25f}, {px + 0.70f, fy0 + 3.45f, pz}},
                      BlockType::RustPlate, true, false, true, rx, rz);
            w.addProp({{px + 0.30f, fy0, pz + 1.00f}, {px + 0.70f, fy0 + 3.45f, pz + 1.25f}},
                      BlockType::RustPlate, true, false, true, rx, rz);

            // Check which sides actually open into adjacent corridors
            bool openW = (w.getBlock(plan.x0 - 1, FLOOR_Y, plan.z0 + 2) == BlockType::Air);
            bool openE = (w.getBlock(plan.x1 + 1, FLOOR_Y, plan.z0 + 2) == BlockType::Air);
            bool openN = (w.getBlock(plan.x0 + 2, FLOOR_Y, plan.z0 - 1) == BlockType::Air);
            bool openS = (w.getBlock(plan.x0 + 2, FLOOR_Y, plan.z1 + 1) == BlockType::Air);

            if (openW) w.addProp({{fx0, fy0 + 3.40f, pz + 0.30f}, {px, fy0 + 3.80f, pz + 0.70f}}, BlockType::RustPlate, false, false, true, rx, rz);
            if (openE) w.addProp({{px + 1.0f, fy0 + 3.40f, pz + 0.30f}, {fx1, fy0 + 3.80f, pz + 0.70f}}, BlockType::RustPlate, false, false, true, rx, rz);
            if (openN) w.addProp({{px + 0.30f, fy0 + 3.40f, fz0}, {px + 0.70f, fy0 + 3.80f, pz}}, BlockType::RustPlate, false, false, true, rx, rz);
            if (openS) w.addProp({{px + 0.30f, fy0 + 3.40f, pz + 1.0f}, {px + 0.70f, fy0 + 3.80f, fz1}}, BlockType::RustPlate, false, false, true, rx, rz);

            // Gas leak off South pillar riser + reachable shutoff valve on North pillar riser
            float valveX = px + 0.50f;
            float valveY = fy0 + 1.35f;
            float valveZ = pz - 0.28f;
            w.addProp({{valveX - 0.15f, valveY - 0.15f, pz - 0.30f},
                       {valveX + 0.15f, valveY + 0.15f, pz - 0.05f}},
                      BlockType::HazardStripe, false, false, true, rx, rz);
            PipeHazardPlacement ph;
            ph.kind = PipeHazardKind::GasLeak;
            ph.circuitId = plan.gasCircuitId;
            ph.isMasterValve = false; // Local branch valve; ALSO shut off by BoilerHall Gas Master Valve!
            ph.leakPos = {px + 0.50f, fy0 + 2.00f, pz + 1.28f};
            ph.leakDir = {0.0f, -0.30f, 0.92f};
            ph.hazardRadius = 2.6f;
            ph.soundMaskRadius = 0.0f;
            ph.hasValve = true;
            ph.valvePos = {valveX, valveY, valveZ};
            ph.valveNormalX = 0;
            ph.valveNormalZ = -1;
            ph.regX = rx;
            ph.regZ = rz;
            state.pipeHazards.push_back(ph);
            state.utilityGasLeaksCreated++;

            addCeilLight(w, state.pointLights, fx0 + 1.0f, ceilY - 0.20f, fz0 + 1.0f,
                         BlockType::ReactorGlow, {settings.lampColorR, settings.lampColorG, settings.lampColorB},
                         settings.lampRadius, settings.lampIntensity * 0.95f, false, rx, rz);
            addCeilLight(w, state.pointLights, fx1 - 1.0f, ceilY - 0.20f, fz1 - 1.0f,
                         BlockType::ReactorGlow, {settings.lampColorR, settings.lampColorG, settings.lampColorB},
                         settings.lampRadius, settings.lampIntensity * 0.95f, false, rx, rz);
            break;
        }
        case UtilityPoiType::TransformerRoom: {
            // Orientation-agnostic Electrical Substation (6x7m, H=4m) with solid-wall checks!
            for (int k = 0; k < 2; ++k) {
                float tv0 = 2.00f + k * 2.10f;
                if (tv0 + 1.50f > D - 0.40f) break;
                if (rf.hasSolidWallBehind(w, 0.0f, tv0, 0.0f, tv0 + 1.50f, -1.0f, 0.0f)) {
                    w.addProp(rf.box(0.25f, 0.0f, tv0, 1.45f, 2.35f, tv0 + 1.50f), BlockType::DarkSteel, true, false, true, rx, rz);
                    w.addProp(rf.box(0.25f, 2.35f, tv0 + 0.55f, 0.65f, 3.20f, tv0 + 0.95f), BlockType::Grate, false, false, true, rx, rz);
                }
                if (rf.hasSolidWallBehind(w, W, tv0, W, tv0 + 1.50f, 1.0f, 0.0f)) {
                    w.addProp(rf.box(W - 1.45f, 0.0f, tv0, W - 0.25f, 2.35f, tv0 + 1.50f), BlockType::DarkSteel, true, false, true, rx, rz);
                    w.addProp(rf.box(W - 0.65f, 2.35f, tv0 + 0.55f, W - 0.25f, 3.20f, tv0 + 0.95f), BlockType::Grate, false, false, true, rx, rz);
                }
            }
            // Back breaker console + loot shelf (only if back wall is solid)
            if (rf.hasSolidWallBehind(w, 1.80f, D, W - 1.80f, D, 0.0f, 1.0f)) {
                w.addProp(rf.box(1.80f, 0.0f, D - 0.85f, W - 1.80f, 1.05f, D - 0.05f), BlockType::TechPanel, true, false, true, rx, rz);
                state.lootSurfaces.push_back({
                    LootSource::Crate,
                    rf.box(1.90f, 1.05f, D - 0.80f, W - 1.90f, 2.10f, D - 0.15f),
                    false, {}, rx, rz
                });
            }
            // Hazard warning strip down center maintenance aisle
            w.addProp(rf.box(1.55f, 0.0f, 1.80f, 1.70f, 0.025f, D - 1.00f), BlockType::HazardStripe, false, false, true, rx, rz);
            w.addProp(rf.box(W - 1.70f, 0.0f, 1.80f, W - 1.55f, 0.025f, D - 1.00f), BlockType::HazardStripe, false, false, true, rx, rz);

            Vec3 lc = rf.pt(W * 0.5f, ceilH - 0.18f, D * 0.50f);
            addCeilLight(w, state.pointLights, lc.x, lc.y, lc.z,
                         BlockType::ReactorGlow, {settings.lampColorR * 0.88f, settings.lampColorG * 0.94f, settings.lampColorB},
                         settings.lampRadius, settings.lampIntensity * 0.95f, true, rx, rz);
            break;
        }
        case UtilityPoiType::MaintenanceWorkshop: {
            // Orientation-agnostic Technician Maintenance Workshop with solid-wall checks (zero floating props!)
            if (rf.hasSolidWallBehind(w, 0.0f, 2.00f, 0.0f, 5.20f, -1.0f, 0.0f)) {
                w.addProp(rf.box(0.10f, 0.80f, 2.00f, 1.10f, 0.90f, 5.20f), BlockType::WoodWarm, true, false, true, rx, rz);
                for (float lv : {2.05f, 3.55f, 5.05f}) {
                    w.addProp(rf.box(0.15f, 0.0f, lv, 0.25f, 0.80f, lv + 0.10f), BlockType::DarkSteel, true, false, true, rx, rz);
                    w.addProp(rf.box(0.95f, 0.0f, lv, 1.05f, 0.80f, lv + 0.10f), BlockType::DarkSteel, true, false, true, rx, rz);
                }
                state.lootSurfaces.push_back({
                    LootSource::Crate,
                    rf.box(0.18f, 0.90f, 2.10f, 1.02f, 1.95f, 3.50f),
                    false, {}, rx, rz
                });
                state.lootSurfaces.push_back({
                    LootSource::Crate,
                    rf.box(0.18f, 0.90f, 3.65f, 1.02f, 1.95f, 5.10f),
                    false, {}, rx, rz
                });
                w.addProp(rf.box(0.02f, 1.15f, 2.20f, 0.12f, 2.15f, 5.00f), BlockType::Grate, false, false, true, rx, rz);
            }

            if (rf.hasSolidWallBehind(w, W, 2.20f, W, 3.00f, 1.0f, 0.0f)) {
                w.addProp(rf.box(W - 0.95f, 0.0f, 2.20f, W - 0.15f, 0.85f, 3.00f), BlockType::HazardStripe, true, false, true, rx, rz);
                state.lootSurfaces.push_back({
                    LootSource::Crate,
                    rf.box(W - 0.90f, 0.85f, 2.25f, W - 0.20f, 2.00f, 2.95f),
                    false, {}, rx, rz
                });
            }
            if (D > 4.20f && rf.hasSolidWallBehind(w, W, 3.40f, W, D - 0.50f, 1.0f, 0.0f)) {
                // Grounded pipe cradle legs + stacked spare pipes (never floating!)
                w.addProp(rf.box(W - 0.70f, 0.0f, 3.60f, W - 0.10f, 0.25f, 3.80f), BlockType::DarkSteel, true, false, true, rx, rz);
                w.addProp(rf.box(W - 0.70f, 0.0f, D - 0.80f, W - 0.10f, 0.25f, D - 0.60f), BlockType::DarkSteel, true, false, true, rx, rz);
                w.addProp(rf.box(W - 0.70f, 0.25f, 3.40f, W - 0.10f, 0.55f, D - 0.50f), BlockType::RustPlate, true, false, true, rx, rz);
                w.addProp(rf.box(W - 0.70f, 0.60f, 3.40f, W - 0.10f, 0.90f, D - 0.50f), BlockType::RustPlate, true, false, true, rx, rz);
            }

            if (rf.hasSolidWallBehind(w, 1.70f, D, 4.10f, D, 0.0f, 1.0f)) {
                buildRackUnitLocal(w, state.lootSurfaces, rf, 1.70f, D - 0.75f, 1.10f, 0.60f, rx, rz, rng);
                buildRackUnitLocal(w, state.lootSurfaces, rf, 3.00f, D - 0.75f, 1.10f, 0.60f, rx, rz, rng);
            }

            Vec3 l1 = rf.pt(W * 0.5f, ceilH - 0.18f, D * 0.32f);
            Vec3 l2 = rf.pt(W * 0.5f, ceilH - 0.18f, D * 0.72f);
            Vec3 coldCol{settings.lampColorR, settings.lampColorG, settings.lampColorB};
            addCeilLight(w, state.pointLights, l1.x, l1.y, l1.z,
                         BlockType::ReactorGlow, coldCol, settings.lampRadius, settings.lampIntensity, false, rx, rz);
            addCeilLight(w, state.pointLights, l2.x, l2.y, l2.z,
                         BlockType::ReactorGlow, coldCol, settings.lampRadius, settings.lampIntensity * 0.85f, false, rx, rz);
            break;
        }
    }

    // Tag all loot surfaces created inside this POI room with its sub-location cluster!
    for (size_t i = lootStartIdx; i < state.lootSurfaces.size(); ++i) {
        state.lootSurfaces[i].cluster = plan.cluster;
    }

    // Apply live user edits from mega_editor (activeTileSet) to every matching POI room!
    if (state.activeTileSet) {
        const char* tileId = nullptr;
        switch (plan.type) {
            case UtilityPoiType::BoilerHall:          tileId = "utility_boiler_hall"; break;
            case UtilityPoiType::RackWarehouse:       tileId = "utility_rack_warehouse"; break;
            case UtilityPoiType::ControlRoom:         tileId = "utility_control_room"; break;
            case UtilityPoiType::BreakRoom:           tileId = "utility_break_room"; break;
            case UtilityPoiType::TransformerRoom:     tileId = "utility_transformer"; break;
            case UtilityPoiType::MaintenanceWorkshop: tileId = "utility_workshop"; break;
            default: break;
        }
        if (tileId) {
            if (const TileTypeDef* def = state.activeTileSet->findTile(tileId)) {
                int roomW = plan.x1 - plan.x0 + 1;
                int roomD = plan.z1 - plan.z0 + 1;
                int rot90 = computeRotationForEntrySide(*def, plan.entrySide);
                for (const auto& sc : def->suppressedCarverCenters) {
                    Vec3 rsc = rotateLocalPointCW(sc, def->width, def->depth, rot90);
                    Vec3 wc{static_cast<float>(plan.x0 - 1) + rsc.x,
                            static_cast<float>(FLOOR_Y) + rsc.y,
                            static_cast<float>(plan.z0 - 1) + rsc.z};
                    w.removePropsNear(wc, 0.25f);
                }
                TileVariantDef var = def->variants.empty() ? TileVariantDef{} : def->variants.front();
                TileCarveContext ctx{*def, var, plan.x0 - 1, plan.z0 - 1, roomW + 2, roomD + 2,
                                     FLOOR_Y, static_cast<int>(FLOOR_Y) + static_cast<int>(ceilH), rot90, rx, rz};
                applyTileOverrides(w, ctx, /*carvePorts=*/false);
                spawnTileProps(*def, var, plan.x0 - 1, plan.z0 - 1, FLOOR_Y, rot90,
                               roomW + 2, roomD + 2, /*spawnAnchorProps=*/false);
                ensureOpeningsClear(var.floorBlock);
            }
        }
    }
}

namespace {

bool isReservedBuiltInUtilityTileId(const std::string& id) {
    return id == "utility_starter" ||
           id == "utility_boiler_hall" ||
           id == "utility_rack_warehouse" ||
           id == "utility_control_room" ||
           id == "utility_break_room" ||
           id == "utility_transformer" ||
           id == "utility_workshop" ||
           id == "utility_corridor_3m" ||
           id == "utility_collector_5m" ||
           id == "sewer_drain_tunnel";
}

} // namespace

const TileTypeDef* selectCustomUtilityRoom(const TileSetConfig& cfg, uint64_t seed,
                                           int regX, int regZ,
                                           int roomX0, int roomZ0,
                                           int roomW, int roomD) {
    std::vector<const TileTypeDef*> candidates;
    float totalWeight = 0.0f;
    for (const auto& t : cfg.tiles) {
        if (t.spawnWeight <= 0.0f) continue;
        if (t.category != TileCategory::Room && t.category != TileCategory::Custom) continue;
        if (isReservedBuiltInUtilityTileId(t.id)) continue;
        // Require the room slot to have enough interior space for at least a modest room
        int minDim = std::min(roomW, roomD);
        if (minDim < 4) continue;
        candidates.push_back(&t);
        totalWeight += t.spawnWeight;
    }
    if (candidates.empty() || totalWeight <= 0.0f) return nullptr;

    uint64_t h = seed ^ 0xC05704A1ULL;
    h ^= static_cast<uint64_t>(static_cast<uint32_t>(regX)) * 0x9E3779B97F4A7C15ULL;
    h ^= static_cast<uint64_t>(static_cast<uint32_t>(regZ)) * 0xBF58476D1CE4E5B9ULL;
    h ^= static_cast<uint64_t>(static_cast<uint32_t>(roomX0)) * 0x94D049BB133111EBULL;
    h ^= static_cast<uint64_t>(static_cast<uint32_t>(roomZ0)) * 0xD6E8FEB86659FD93ULL;
    Rng slotRng(h);

    // Probability scales smoothly with total custom room weight vs built-in baseline (2.0):
    // 1 custom room with weight=1.0 -> ~33% of non-critical slots; higher weights -> more frequent.
    float customChance = totalWeight / (totalWeight + 2.0f);
    if (!slotRng.chance(customChance)) return nullptr;

    float pick = slotRng.nextFloat() * totalWeight;
    float acc = 0.0f;
    for (const TileTypeDef* c : candidates) {
        acc += c->spawnWeight;
        if (pick <= acc) return c;
    }
    return candidates.back();
}

bool carvePinnedTilesForRegion(MegaResult& state, int regX, int regZ,
                               const GameSettings& settings, Rng& rng) {
    if (!state.activeTileSet || state.activeTileSet->pinnedTiles.empty()) return false;

    const int baseX = regX * cfg::REGION_SIZE;
    const int baseZ = regZ * cfg::REGION_SIZE;
    const int regMaxX = baseX + cfg::REGION_SIZE - 1;
    const int regMaxZ = baseZ + cfg::REGION_SIZE - 1;

    bool carvedAny = false;
    for (const auto& pin : state.activeTileSet->pinnedTiles) {
        const TileTypeDef* def = state.activeTileSet->findTile(pin.tileTypeId);
        if (!def) continue;
        int rot = pin.rotation90 & 3;
        int sx = ((rot & 1) == 0) ? def->width : def->depth;
        int sz = ((rot & 1) == 0) ? def->depth : def->width;
        int x1 = pin.worldX + sx - 1;
        int z1 = pin.worldZ + sz - 1;

        if (x1 < baseX || pin.worldX > regMaxX || z1 < baseZ || pin.worldZ > regMaxZ) continue;

        TileVariantDef var = def->variants.empty() ? TileVariantDef{} : def->variants.front();
        int fy = pin.floorY;
        int cy = (pin.ceilingY > fy) ? pin.ceilingY : (fy + std::max(2, def->baseCeilingY - def->baseFloorY));

        int cx = pin.worldX + sx / 2;
        int cz = pin.worldZ + sz / 2;
        bool ownsCenter = (cx >= baseX && cx <= regMaxX && cz >= baseZ && cz <= regMaxZ);

        TileCarveContext ctx{*def, var, pin.worldX, pin.worldZ, sx, sz, fy, cy, rot, regX, regZ};
        const TileCarverFn* fn = TileCarverRegistry::instance().find(def->carverId);
        if (!fn) fn = TileCarverRegistry::instance().find("box_room");
        if (fn) (*fn)(state.world, ctx, rng);
        applyTileOverrides(state.world, ctx, /*carvePorts=*/true);
        carvedAny = true;

        if (ownsCenter) {
            // Spawn exact-placed props & lamps for pinned tiles with proper streaming region tags
            auto rotPt = [&](Vec3 local) -> Vec3 {
                float x = local.x, z = local.z;
                float curW = static_cast<float>(def->width);
                float curD = static_cast<float>(def->depth);
                for (int r = 0; r < rot; ++r) {
                    float nx = curD - z;
                    float nz = x;
                    x = nx; z = nz;
                    std::swap(curW, curD);
                }
                return {x, local.y, z};
            };
            auto emitPinnedProp = [&](const TilePropSpawnDef& pr) {
                if (!pr.useExactPos) return;
                Vec3 lp = rotPt(pr.exactPos);
                Vec3 p{static_cast<float>(pin.worldX) + lp.x,
                       static_cast<float>(fy) + lp.y,
                       static_cast<float>(pin.worldZ) + lp.z};
                float scx = std::clamp(pr.scale.x, 0.2f, 6.0f);
                float scy = std::clamp(pr.scale.y, 0.2f, 6.0f);
                float scz = std::clamp(pr.scale.z, 0.2f, 6.0f);
                if (pr.kind == TilePropKind::Crate) {
                    AABB box{{p.x - 0.42f * scx, p.y, p.z - 0.42f * scz},
                             {p.x + 0.42f * scx, p.y + 0.85f * scy, p.z + 0.42f * scz}};
                    state.world.addProp(box, BlockType::HazardStripe, true, false, true, regX, regZ);
                    state.lootSurfaces.push_back({LootSource::Crate,
                        {{box.min.x + 0.05f, box.max.y, box.min.z + 0.05f},
                         {box.max.x - 0.05f, box.max.y + 0.9f, box.max.z - 0.05f}},
                        false, {}, regX, regZ, UtilityCluster::Neutral});
                } else if (pr.kind == TilePropKind::Lamp) {
                    addCeilLight(state.world, state.pointLights, p.x, p.y, p.z,
                                 BlockType::ReactorGlow,
                                 {settings.lampColorR, settings.lampColorG, settings.lampColorB},
                                 settings.lampRadius, settings.lampIntensity, false, regX, regZ);
                } else if (pr.kind == TilePropKind::Locker) {
                    AABB box{{p.x - 0.45f * scx, p.y, p.z - 0.45f * scz},
                             {p.x + 0.45f * scx, p.y + 2.05f * scy, p.z + 0.45f * scz}};
                    state.world.addProp(box, BlockType::RustPlate, true, false, true, regX, regZ);
                } else if (pr.kind == TilePropKind::Cabinet || pr.kind == TilePropKind::RareCabinet) {
                    AABB box{{p.x - 0.58f * scx, p.y, p.z - 0.28f * scz},
                             {p.x + 0.58f * scx, p.y + 1.96f * scy, p.z + 0.28f * scz}};
                    state.world.addProp(box, BlockType::DarkSteel, true, false, true, regX, regZ);
                }
            };
            for (const auto& pr : def->props) emitPinnedProp(pr);
            for (const auto& pr : var.extraProps) emitPinnedProp(pr);

            UtilityPoiRoom rec;
            rec.type = UtilityPoiType::MaintenanceWorkshop;
            rec.zone = UtilityZone::EmergencyAmber;
            rec.x0 = pin.worldX + 1;
            rec.z0 = pin.worldZ + 1;
            rec.x1 = std::max(rec.x0, x1 - 1);
            rec.z1 = std::max(rec.z0, z1 - 1);
            rec.ceilingHeight = std::max(2, cy - fy);
            rec.regX = regX;
            rec.regZ = regZ;
            rec.customTileId = pin.tileTypeId;
            state.utilityPoiRooms.push_back(std::move(rec));
            state.utilityCustomRoomsCreated++;
        }
    }
    return carvedAny;
}

} // namespace mega::gen_detail
