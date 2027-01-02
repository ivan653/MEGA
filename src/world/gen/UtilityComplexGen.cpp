#include "world/gen/GeneratorInternal.hpp"
#include "world/gen/TileSetConfig.hpp"
#include "world/gen/UtilityMacroPlan.hpp"
#include <algorithm>
#include <cmath>

namespace mega::gen_detail {

namespace {

// Helper to mirror local [0..127] interior coordinates around (64, 64) for non-(0,0) regions.
// Border spines are NEVER mirrored so [0..127] portals always match 1:1 across regions!
struct SectorTransform {
    int baseX = 0;
    int baseZ = 0;
    bool flipX = false;
    bool flipZ = false;

    void boxX(int lx0, int lx1, int& outX0, int& outX1) const {
        if (flipX) {
            outX0 = baseX + (128 - lx1);
            outX1 = baseX + (128 - lx0);
        } else {
            outX0 = baseX + lx0;
            outX1 = baseX + lx1;
        }
    }

    void boxZ(int lz0, int lz1, int& outZ0, int& outZ1) const {
        if (flipZ) {
            outZ0 = baseZ + (128 - lz1);
            outZ1 = baseZ + (128 - lz0);
        } else {
            outZ0 = baseZ + lz0;
            outZ1 = baseZ + lz1;
        }
    }

    int side(int s) const {
        if (s == 0 || s == 1) return flipZ ? (1 - s) : s;
        return flipX ? (5 - s) : s;
    }
};

RoomDoorPlacement makeDoorOnWall(int wallX, int wallZ, int entrySide, int regX, int regZ) {
    RoomDoorPlacement d;
    d.width = 1.0f;
    d.height = 2.0f;
    d.regX = regX;
    d.regZ = regZ;
    if (entrySide == 0) {
        d.hingePos = {static_cast<float>(wallX), static_cast<float>(FLOOR_Y), static_cast<float>(wallZ) + 0.92f};
        d.closedYaw = 0.0f;
        d.openSign = -1.0f;
    } else if (entrySide == 1) {
        d.hingePos = {static_cast<float>(wallX + 1), static_cast<float>(FLOOR_Y), static_cast<float>(wallZ) + 0.08f};
        d.closedYaw = PI;
        d.openSign = -1.0f;
    } else if (entrySide == 2) {
        d.hingePos = {static_cast<float>(wallX) + 0.92f, static_cast<float>(FLOOR_Y), static_cast<float>(wallZ)};
        d.closedYaw = -PI * 0.5f;
        d.openSign = 1.0f;
    } else {
        d.hingePos = {static_cast<float>(wallX) + 0.08f, static_cast<float>(FLOOR_Y), static_cast<float>(wallZ + 1)};
        d.closedYaw = PI * 0.5f;
        d.openSign = 1.0f;
    }
    return d;
}

// Recessed industrial pipe wall-entry flange/sleeve so pipes organically enter concrete walls
void addPipeWallSleeve(WorldGrid& w, float px, float py, float pz,
                       int normalX, int normalZ, int regX, int regZ) {
    constexpr float COLLAR = 0.24f;
    constexpr float HOLE = 0.14f;
    if (normalX != 0) {
        float x0 = px, x1 = px + normalX * 0.10f;
        float xMin = std::min(x0, x1), xMax = std::max(x0, x1);
        float xPort = px + normalX * 0.12f;
        w.addProp({{xMin, py - COLLAR, pz - COLLAR}, {xMax, py + COLLAR, pz + COLLAR}},
                  BlockType::Grate, false, false, true, regX, regZ);
        w.addProp({{std::min(x0, xPort), py - HOLE, pz - HOLE}, {std::max(x0, xPort), py + HOLE, pz + HOLE}},
                  BlockType::DarkSteel, false, false, true, regX, regZ);
    } else {
        float z0 = pz, z1 = pz + normalZ * 0.10f;
        float zMin = std::min(z0, z1), zMax = std::max(z0, z1);
        float zPort = pz + normalZ * 0.12f;
        w.addProp({{px - COLLAR, py - COLLAR, zMin}, {px + COLLAR, py + COLLAR, zMax}},
                  BlockType::Grate, false, false, true, regX, regZ);
        w.addProp({{px - HOLE, py - HOLE, std::min(z0, zPort)}, {px + HOLE, py + HOLE, std::max(z0, zPort)}},
                  BlockType::DarkSteel, false, false, true, regX, regZ);
    }
}

struct InternalHall {
    int x0 = 0, z0 = 0, x1 = 0, z1 = 0;
    int height = 3;
    BlockType floorMat = BlockType::TechPanel;
    UtilityZone zone = UtilityZone::BlackoutDark;
    bool addLights = true;
};

} // namespace

std::vector<HatchRoom> generateUtilityComplexRegion(MegaResult& state, int regX, int regZ,
                                                    const GameSettings& settings) {
    Rng rng(regionSeed(state.seed, regX, regZ));
    const int baseX = regX * cfg::REGION_SIZE;
    const int baseZ = regZ * cfg::REGION_SIZE;
    const int regMaxX = baseX + cfg::REGION_SIZE - 1;
    const int regMaxZ = baseZ + cfg::REGION_SIZE - 1;

    // Lazily build the biome-wide Variant B Macro-Plan (1408x1408m Asymmetric Industrial Ring +
    // Off-Center Spokes + 8 Checkpoints + 9 Massive 200-270m Organic Districts) once per seed!
    if (!state.utilityMacroPlan || state.utilityMacroPlan->seed != state.seed) {
        auto plan = std::make_shared<UtilityMacroPlan>(buildUtilityMacroPlan(state.seed, settings));
        state.utilityMacroDistrictsCreated = plan->districtsCreated;
        state.utilityMacroCheckpointsCreated = plan->checkpointsCreated;
        state.utilityMacroPlan = std::move(plan);
    }

    // Lazily ensure the unified infinite 128m blueprint cell exists for this region!
    {
        auto mutablePlan = std::const_pointer_cast<UtilityMacroPlan>(state.utilityMacroPlan);
        ensureUtilityMacroCellsForRegion(*mutablePlan, regX, regZ, settings);
    }

    // Materialize the clipped portion of the biome-wide UtilityMacroPlan uniformly for ALL regions
    // (no legacy central Region (0,0) crossroad/room — only the 2x2 crossroads, rectangular links & starter room near a crossroad!).
    {
        const auto& plan = *state.utilityMacroPlan;
        std::vector<HatchRoom> hatchRooms;
        std::vector<CorridorSegment> localCorridors;
        std::vector<PoiRoomPlan> ownedRooms;

        auto inReg = [&](int wx, int wz) {
            return wx >= baseX && wx <= regMaxX && wz >= baseZ && wz <= regMaxZ;
        };

        // 1) Collect overlapping MacroCorridors clipped strictly to [baseX..regMaxX] x [baseZ..regMaxZ]
        for (const auto& mc : plan.corridors) {
            int cMinX = mc.x0;
            int cMaxX = mc.alongX ? mc.x1 : (mc.x0 + mc.width - 1);
            int cMinZ = mc.z0;
            int cMaxZ = mc.alongX ? (mc.z0 + mc.width - 1) : mc.z1;
            if (cMaxX < baseX || cMinX > regMaxX || cMaxZ < baseZ || cMinZ > regMaxZ) continue;

            CorridorSegment seg;
            seg.width = mc.width;
            seg.height = mc.height;
            seg.alongX = mc.alongX;
            seg.kind = mc.kind;
            seg.zone = mc.zone;
            seg.isLoopReturn = mc.isLoopReturn;
            seg.connections = 2;
            seg.targetConnections = 3;
            seg.regX = regX;
            seg.regZ = regZ;
            if (mc.alongX) {
                seg.x0 = std::max(baseX, mc.x0);
                seg.x1 = std::min(regMaxX, mc.x1);
                seg.z0 = seg.z1 = mc.z0;
            } else {
                seg.x0 = seg.x1 = mc.x0;
                seg.z0 = std::max(baseZ, mc.z0);
                seg.z1 = std::min(regMaxZ, mc.z1);
            }
            localCorridors.push_back(seg);
        }

        // 2) Pass 1: Place outer Concrete shells ONLY where cells are not already carved Air/Glass
        //    so later-loaded regions can NEVER stamp a 1m Concrete wall across an already-open tunnel!
        auto fillShellSafe = [&](int x0, int y0, int z0, int x1, int y1, int z1) {
            for (int y = y0; y <= y1; ++y) {
                for (int z = z0; z <= z1; ++z) {
                    for (int x = x0; x <= x1; ++x) {
                        BlockType cur = state.world.getBlock(x, y, z);
                        if (cur != BlockType::Air && cur != BlockType::Glass &&
                            cur != BlockType::TechPanel && cur != BlockType::GreyTile) {
                            state.world.setBlock(x, y, z, BlockType::Concrete);
                        }
                    }
                }
            }
        };
        for (const auto& seg : localCorridors) {
            int minX = std::min(seg.x0, seg.x1), maxX = std::max(seg.x0, seg.x1);
            int minZ = std::min(seg.z0, seg.z1), maxZ = std::max(seg.z0, seg.z1);
            int h = std::clamp(seg.height, 3, 6);
            if (seg.alongX) {
                int sx0 = (minX <= baseX) ? minX : (minX - 1);
                int sx1 = (maxX >= regMaxX) ? maxX : (maxX + 1);
                fillShellSafe(sx0, FLOOR_Y - 1, minZ - 1, sx1, FLOOR_Y + h, minZ + seg.width);
            } else {
                int sz0 = (minZ <= baseZ) ? minZ : (minZ - 1);
                int sz1 = (maxZ >= regMaxZ) ? maxZ : (maxZ + 1);
                fillShellSafe(minX - 1, FLOOR_Y - 1, sz0, minX + seg.width, FLOOR_Y + h, sz1);
            }
        }
        for (const auto& mr : plan.rooms) {
            if (mr.x1 + 1 < baseX || mr.x0 - 1 > regMaxX ||
                mr.z1 + 1 < baseZ || mr.z0 - 1 > regMaxZ) continue;
            int sx0 = std::max(baseX, mr.x0 - 1);
            int sx1 = std::min(regMaxX, mr.x1 + 1);
            int sz0 = std::max(baseZ, mr.z0 - 1);
            int sz1 = std::min(regMaxZ, mr.z1 + 1);
            int h = std::clamp(mr.ceilingHeight, 3, 6);
            fillShellSafe(sx0, FLOOR_Y - 1, sz0, sx1, FLOOR_Y + h, sz1);
        }

        // 3) Pass 2: Carve clipped corridors, overlapping MacroRooms, and all room-to-room openings!
        for (const auto& seg : localCorridors) {
            carveCorridor(state.world, seg);
        }
        for (const auto& mr : plan.rooms) {
            if (mr.x1 + 1 < baseX || mr.x0 - 1 > regMaxX ||
                mr.z1 + 1 < baseZ || mr.z0 - 1 > regMaxZ) continue;
            int ix0 = std::max(baseX, mr.x0);
            int ix1 = std::min(regMaxX, mr.x1);
            int iz0 = std::max(baseZ, mr.z0);
            int iz1 = std::min(regMaxZ, mr.z1);
            int h = std::clamp(mr.ceilingHeight, 3, 6);
            BlockType floorMat = (mr.poiType == UtilityPoiType::BreakRoom) ? BlockType::GreyTile : BlockType::TechPanel;
            if (ix0 <= ix1 && iz0 <= iz1) {
                state.world.fillBox(ix0, FLOOR_Y, iz0, ix1, FLOOR_Y + h - 1, iz1, BlockType::Air);
                state.world.fillBox(ix0, FLOOR_Y - 1, iz0, ix1, FLOOR_Y - 1, iz1, floorMat);
                for (int z = iz0; z <= iz1; ++z) {
                    for (int x = ix0; x <= ix1; ++x) {
                        if (state.world.getBlock(x, FLOOR_Y + h, z) != BlockType::Air) {
                            state.world.setBlock(x, FLOOR_Y + h, z, BlockType::DarkSteel);
                        }
                    }
                }
                // 3x3 Bay Pillared Hall: place solid central Concrete column + perimeter bay ribs
                if (mr.hasCenterPillar && (mr.x1 - mr.x0) >= 8 && (mr.z1 - mr.z0) >= 8) {
                    int pmx = (mr.x0 + mr.x1) / 2;
                    int pmz = (mr.z0 + mr.z1) / 2;
                    int px0 = std::max(baseX, pmx - 1);
                    int px1 = std::min(regMaxX, pmx + 1);
                    int pz0 = std::max(baseZ, pmz - 1);
                    int pz1 = std::min(regMaxZ, pmz + 1);
                    if (px0 <= px1 && pz0 <= pz1) {
                        state.world.fillBox(px0, FLOOR_Y, pz0, px1, FLOOR_Y + h - 1, pz1, BlockType::Concrete);
                    }
                }
            }
            for (const auto& op : mr.openings) {
                int ox0 = std::max(baseX, op.x0);
                int ox1 = std::min(regMaxX, op.x1);
                int oz0 = std::max(baseZ, op.z0);
                int oz1 = std::min(regMaxZ, op.z1);
                if (ox0 > ox1 || oz0 > oz1) continue;
                if (op.isGlassWindow) {
                    state.world.fillBox(ox0, FLOOR_Y + 1, oz0, ox1, FLOOR_Y + 1, oz1, BlockType::Glass);
                } else {
                    state.world.fillBox(ox0, FLOOR_Y, oz0, ox1, FLOOR_Y + op.height - 1, oz1, BlockType::Air);
                    state.world.fillBox(ox0, FLOOR_Y - 1, oz0, ox1, FLOOR_Y - 1, oz1, floorMat);
                }
            }

            // Furnish each MacroRoom ONCE in the region that owns its center (prevents duplicate props/lights!)
            int cx = (mr.x0 + mr.x1) / 2;
            int cz = (mr.z0 + mr.z1) / 2;
            if (inReg(cx, cz)) {
                PoiRoomPlan pr;
                pr.type = mr.poiType;
                pr.zone = mr.zone;
                pr.cluster = mr.cluster;
                pr.x0 = mr.x0; pr.z0 = mr.z0; pr.x1 = mr.x1; pr.z1 = mr.z1;
                pr.ceilingHeight = h;
                pr.entrySide = mr.entrySide;
                if (!mr.openings.empty()) {
                    pr.entryX0 = mr.openings[0].x0; pr.entryZ0 = mr.openings[0].z0;
                    pr.entryX1 = mr.openings[0].x1; pr.entryZ1 = mr.openings[0].z1;
                }
                pr.steamCircuitId = mr.steamCircuitId;
                pr.gasCircuitId = mr.gasCircuitId;
                pr.regX = regX; pr.regZ = regZ;

                // Deterministically inject user-authored custom rooms from activeTileSet into
                // non-critical POI slots (never overriding ControlRoom shelters or Master Valve BoilerHalls!)
                const bool isCriticalSlot =
                    (mr.poiType == UtilityPoiType::ControlRoom) ||
                    (mr.poiType == UtilityPoiType::BoilerHall &&
                     (mr.steamCircuitId != 0 || mr.gasCircuitId != 0));
                if (!isCriticalSlot && state.activeTileSet) {
                    if (const TileTypeDef* customDef = selectCustomUtilityRoom(
                            *state.activeTileSet, state.seed, regX, regZ,
                            mr.x0, mr.z0, mr.x1 - mr.x0 + 1, mr.z1 - mr.z0 + 1)) {
                        pr.customTileId = customDef->id;
                    }
                }
                ownedRooms.push_back(pr);

                UtilityPoiRoom rec;
                rec.type = pr.type; rec.zone = pr.zone;
                rec.x0 = pr.x0; rec.z0 = pr.z0; rec.x1 = pr.x1; rec.z1 = pr.z1;
                rec.ceilingHeight = h;
                rec.isShelterCandidate = (pr.type == UtilityPoiType::ControlRoom);
                rec.regX = regX; rec.regZ = regZ;
                rec.customTileId = pr.customTileId;
                state.utilityPoiRooms.push_back(rec);
                if (!pr.customTileId.empty()) {
                    state.utilityCustomRoomsCreated++;
                } else {
                    switch (pr.type) {
                        case UtilityPoiType::BoilerHall:          state.utilityBoilerHallsCreated++; break;
                        case UtilityPoiType::RackWarehouse:       state.utilityRackWarehousesCreated++; break;
                        case UtilityPoiType::ControlRoom:         state.utilityControlRoomsCreated++; break;
                        case UtilityPoiType::BreakRoom:           state.utilityBreakRoomsCreated++; break;
                        case UtilityPoiType::TransformerRoom:     state.utilityTransformerRoomsCreated++; break;
                        case UtilityPoiType::MaintenanceWorkshop: state.utilityWorkshopsCreated++; break;
                        default: break;
                    }
                }
            }
        }

        // Re-carve ALL overlapping plan corridors & room openings (not just filtered state.corridors!)
        // so region-border shells from neighbors can NEVER leave a 1m Concrete wall across a tunnel!
        for (const auto& seg : localCorridors) {
            carveCorridor(state.world, seg);
        }
        for (const auto& mr : plan.rooms) {
            if (mr.x1 + 1 < baseX || mr.x0 - 1 > regMaxX ||
                mr.z1 + 1 < baseZ || mr.z0 - 1 > regMaxZ) continue;
            BlockType floorMat = (mr.poiType == UtilityPoiType::BreakRoom) ? BlockType::GreyTile : BlockType::TechPanel;
            for (const auto& op : mr.openings) {
                if (op.isGlassWindow) continue;
                int ox0 = std::max(baseX, op.x0);
                int ox1 = std::min(regMaxX, op.x1);
                int oz0 = std::max(baseZ, op.z0);
                int oz1 = std::min(regMaxZ, op.z1);
                if (ox0 > ox1 || oz0 > oz1) continue;
                state.world.fillBox(ox0, FLOOR_Y, oz0, ox1, FLOOR_Y + op.height - 1, oz1, BlockType::Air);
                state.world.fillBox(ox0, FLOOR_Y - 1, oz0, ox1, FLOOR_Y - 1, oz1, floorMat);
            }
        }
        for (const auto& existing : state.corridors) {
            if (std::abs(existing.regX - regX) <= 1 && std::abs(existing.regZ - regZ) <= 1) {
                carveCorridor(state.world, existing);
            }
        }

        // Pass 2.5: Spawn hinged doors ONLY AFTER all rooms and neighbor corridors have carved,
        // verifying solid Concrete jambs on BOTH sides at both floor and head height (no floating doors!)
        for (const auto& mr : plan.rooms) {
            if (mr.x1 + 1 < baseX || mr.x0 - 1 > regMaxX ||
                mr.z1 + 1 < baseZ || mr.z0 - 1 > regMaxZ) continue;
            for (const auto& op : mr.openings) {
                if (op.isGlassWindow || !op.hasDoor || !inReg(op.x0, op.z0)) continue;
                if (state.world.getBlock(op.x0, FLOOR_Y, op.z0) != BlockType::Air) continue;
                bool jambsSolid = false;
                if (op.entrySide == 0 || op.entrySide == 1) {
                    jambsSolid = (state.world.getBlock(op.x0 - 1, FLOOR_Y,     op.z0) != BlockType::Air &&
                                  state.world.getBlock(op.x0 + 1, FLOOR_Y,     op.z0) != BlockType::Air &&
                                  state.world.getBlock(op.x0 - 1, FLOOR_Y + 1, op.z0) != BlockType::Air &&
                                  state.world.getBlock(op.x0 + 1, FLOOR_Y + 1, op.z0) != BlockType::Air);
                } else {
                    jambsSolid = (state.world.getBlock(op.x0, FLOOR_Y,     op.z0 - 1) != BlockType::Air &&
                                  state.world.getBlock(op.x0, FLOOR_Y,     op.z0 + 1) != BlockType::Air &&
                                  state.world.getBlock(op.x0, FLOOR_Y + 1, op.z0 - 1) != BlockType::Air &&
                                  state.world.getBlock(op.x0, FLOOR_Y + 1, op.z0 + 1) != BlockType::Air);
                }
                if (jambsSolid) {
                    state.poiRoomDoors.push_back(makeDoorOnWall(op.x0, op.z0, op.entrySide, regX, regZ));
                }
            }
        }

        // 4) Emit MacroPipeRuns clipped to this region: supports both alongX and alongZ,
        //    wall-mounted with sleeves in corridors, and tight ceiling-bolted hangers ONLY for high pipes!
        auto findCeilingY = [&](int x, int yStart, int z) -> float {
            for (int y = yStart; y <= FLOOR_Y + 6; ++y) {
                if (state.world.getBlock(x, y, z) != BlockType::Air) {
                    return static_cast<float>(y);
                }
            }
            return -1.0f;
        };

        // Track placed pipe AABBs in this region so NO two pipes EVER overlap or Z-fight!
        std::vector<AABB> placedPipeBoxes;
        auto pipeOverlapsExisting = [&](const AABB& cand) -> bool {
            for (const auto& ex : placedPipeBoxes) {
                if (cand.min.x + 0.03f < ex.max.x && cand.max.x - 0.03f > ex.min.x &&
                    cand.min.y + 0.03f < ex.max.y && cand.max.y - 0.03f > ex.min.y &&
                    cand.min.z + 0.03f < ex.max.z && cand.max.z - 0.03f > ex.min.z) {
                    float ox = std::min(cand.max.x, ex.max.x) - std::max(cand.min.x, ex.min.x);
                    float oz = std::min(cand.max.z, ex.max.z) - std::max(cand.min.z, ex.min.z);
                    if (ox > 0.34f || oz > 0.34f) return true;
                }
            }
            return false;
        };

        for (const auto& pr : plan.pipeRuns) {
            if (pr.x1 < baseX || pr.x0 > regMaxX || pr.z1 < baseZ || pr.z0 > regMaxZ) continue;
            BlockType pMat = (pr.kind == PipeHazardKind::GasLeak) ? BlockType::RustPlate : BlockType::DarkSteel;
            BlockType collarMat = (pr.kind == PipeHazardKind::GasLeak) ? BlockType::HazardStripe : BlockType::Grate;
            const float rad = std::clamp(pr.pipeRadius, 0.13f, 0.17f);
            const float diam = rad * 2.0f;
            const float flangePad = 0.035f;
            const float ceilingDrop = 0.08f; // Tight realistic 8cm ceiling drop so pipes sit high overhead!
            const bool isLowOrMidPipe = (pr.yPipe < 3.60f);
            const int pyCell = std::clamp(static_cast<int>(std::floor(pr.yPipe)), FLOOR_Y, FLOOR_Y + 5);

            // Consistent lateral offset across BOTH walled cells and open intersections (ZERO jagged jumps!)
            auto laneOffset = [&](int coord, int wallSide) -> float {
                if (wallSide < 0) return static_cast<float>(coord) + 0.04f;
                if (wallSide > 0) return static_cast<float>(coord + 1) - 0.04f - diam;
                return static_cast<float>(coord) + 0.5f - rad;
            };

            if (pr.alongX) {
                int px0 = std::max(baseX, pr.x0);
                int px1 = std::min(regMaxX, pr.x1);
                int pz = pr.z0;
                const float zOff = laneOffset(pz, pr.wallSide);
                const float zMid = zOff + rad;
                bool hasRun = false;
                int runStart = 0;
                int runMode = 0; // 1 = wall-backed (sleeve ends), 2 = open/ceiling (short hanger brackets)
                float runY = pr.yPipe;

                auto flushX = [&](int rs, int re, int mode, float yVal) {
                    if (re - rs < 0) return;
                    AABB pBox{{static_cast<float>(rs), yVal, zOff},
                              {static_cast<float>(re + 1), yVal + diam, zOff + diam}};
                    if (pipeOverlapsExisting(pBox)) {
                        // Try stepping down slightly once if still high overhead; otherwise deduplicate cleanly!
                        if (!isLowOrMidPipe && yVal - 0.38f >= 3.65f) {
                            yVal -= 0.38f;
                            pBox.min.y = yVal;
                            pBox.max.y = yVal + diam;
                        }
                        if (pipeOverlapsExisting(pBox)) return;
                    }
                    placedPipeBoxes.push_back(pBox);
                    state.world.addProp(pBox, pMat, true, false, true, regX, regZ);
                    // Clean slim collar flanges every 4m along the pipe
                    for (int fx = rs + 2; fx <= re; fx += 4) {
                        state.world.addProp({{static_cast<float>(fx) - 0.06f, yVal - flangePad, zOff - flangePad},
                                             {static_cast<float>(fx) + 0.06f, yVal + diam + flangePad, zOff + diam + flangePad}},
                                            collarMat, false, false, true, regX, regZ);
                    }
                    // Add crisp short ceiling hanger brackets ONLY for high pipes crossing open air/rooms
                    if (mode == 2 && !isLowOrMidPipe) {
                        for (int bx = rs; bx <= re; bx += 4) {
                            float cy = findCeilingY(bx, static_cast<int>(std::floor(yVal + diam)), pz);
                            if (cy > yVal + diam + 0.01f && (cy - (yVal + diam)) <= 0.65f) {
                                state.world.addProp({{static_cast<float>(bx) + 0.44f, yVal + diam, zMid - 0.06f},
                                                     {static_cast<float>(bx) + 0.56f, cy, zMid + 0.06f}},
                                                    BlockType::DarkSteel, false, false, true, regX, regZ);
                            }
                        }
                    } else if (re - rs >= 2 && pr.wallSide != 0) {
                        float wallFaceZ = (pr.wallSide < 0) ? static_cast<float>(pz) : static_cast<float>(pz + 1);
                        addPipeWallSleeve(state.world, static_cast<float>(rs) + 0.14f, yVal + rad, wallFaceZ,
                                          0, -pr.wallSide, regX, regZ);
                        addPipeWallSleeve(state.world, static_cast<float>(re + 1) - 0.14f, yVal + rad, wallFaceZ,
                                          0, -pr.wallSide, regX, regZ);
                    }
                };

                for (int x = px0; x <= px1 + 1; ++x) {
                    int mode = 0;
                    float yVal = pr.yPipe;
                    if (x <= px1 && state.world.getBlock(x, pyCell, pz) == BlockType::Air) {
                        float cy = findCeilingY(x, pyCell, pz);
                        if (cy > static_cast<float>(FLOOR_Y) + 2.4f) {
                            bool wallBacked = false;
                            if (!pr.mountOnCeiling && pr.wallSide < 0)
                                wallBacked = (state.world.getBlock(x, pyCell, pz - 1) != BlockType::Air);
                            else if (!pr.mountOnCeiling && pr.wallSide > 0)
                                wallBacked = (state.world.getBlock(x, pyCell, pz + 1) != BlockType::Air);

                            if (isLowOrMidPipe) {
                                // Low/mid pipes NEVER float across doorways or intersections!
                                mode = wallBacked ? 1 : 0;
                            } else {
                                // High pipes stay tightly tucked under ceiling (never dangling > 0.45m!)
                                if (yVal + diam > cy - ceilingDrop) yVal = cy - diam - ceilingDrop;
                                if (!wallBacked && (cy - (yVal + diam)) > 0.45f) yVal = cy - diam - 0.35f;
                                mode = wallBacked ? 1 : 2;
                            }
                        }
                    }
                    if (mode != 0 && !hasRun) {
                        hasRun = true;
                        runStart = x;
                        runMode = mode;
                        runY = yVal;
                    } else if ((mode == 0 || mode != runMode || std::abs(yVal - runY) > 0.25f) && hasRun) {
                        flushX(runStart, x - 1, runMode, runY);
                        hasRun = (mode != 0);
                        runStart = x;
                        runMode = mode;
                        runY = yVal;
                    }
                }
            } else {
                int pz0 = std::max(baseZ, pr.z0);
                int pz1 = std::min(regMaxZ, pr.z1);
                int px = pr.x0;
                const float xOff = laneOffset(px, pr.wallSide);
                const float xMid = xOff + rad;
                bool hasRun = false;
                int runStart = 0;
                int runMode = 0; // 1 = wall-backed (sleeve ends), 2 = open/ceiling (short hanger brackets)
                float runY = pr.yPipe;

                auto flushZ = [&](int rs, int re, int mode, float yVal) {
                    if (re - rs < 0) return;
                    AABB pBox{{xOff, yVal, static_cast<float>(rs)},
                              {xOff + diam, yVal + diam, static_cast<float>(re + 1)}};
                    if (pipeOverlapsExisting(pBox)) {
                        if (!isLowOrMidPipe && yVal - 0.38f >= 3.65f) {
                            yVal -= 0.38f;
                            pBox.min.y = yVal;
                            pBox.max.y = yVal + diam;
                        }
                        if (pipeOverlapsExisting(pBox)) return;
                    }
                    placedPipeBoxes.push_back(pBox);
                    state.world.addProp(pBox, pMat, true, false, true, regX, regZ);
                    for (int fz = rs + 2; fz <= re; fz += 4) {
                        state.world.addProp({{xOff - flangePad, yVal - flangePad, static_cast<float>(fz) - 0.06f},
                                             {xOff + diam + flangePad, yVal + diam + flangePad, static_cast<float>(fz) + 0.06f}},
                                            collarMat, false, false, true, regX, regZ);
                    }
                    if (mode == 2 && !isLowOrMidPipe) {
                        for (int bz = rs; bz <= re; bz += 4) {
                            float cy = findCeilingY(px, static_cast<int>(std::floor(yVal + diam)), bz);
                            if (cy > yVal + diam + 0.01f && (cy - (yVal + diam)) <= 0.65f) {
                                state.world.addProp({{xMid - 0.06f, yVal + diam, static_cast<float>(bz) + 0.44f},
                                                     {xMid + 0.06f, cy, static_cast<float>(bz) + 0.56f}},
                                                    BlockType::DarkSteel, false, false, true, regX, regZ);
                            }
                        }
                    } else if (re - rs >= 2 && pr.wallSide != 0) {
                        float wallFaceX = (pr.wallSide < 0) ? static_cast<float>(px) : static_cast<float>(px + 1);
                        addPipeWallSleeve(state.world, wallFaceX, yVal + rad, static_cast<float>(rs) + 0.14f,
                                          -pr.wallSide, 0, regX, regZ);
                        addPipeWallSleeve(state.world, wallFaceX, yVal + rad, static_cast<float>(re + 1) - 0.14f,
                                          -pr.wallSide, 0, regX, regZ);
                    }
                };

                for (int z = pz0; z <= pz1 + 1; ++z) {
                    int mode = 0;
                    float yVal = pr.yPipe;
                    if (z <= pz1 && state.world.getBlock(px, pyCell, z) == BlockType::Air) {
                        float cy = findCeilingY(px, pyCell, z);
                        if (cy > static_cast<float>(FLOOR_Y) + 2.4f) {
                            bool wallBacked = false;
                            if (!pr.mountOnCeiling && pr.wallSide < 0)
                                wallBacked = (state.world.getBlock(px - 1, pyCell, z) != BlockType::Air);
                            else if (!pr.mountOnCeiling && pr.wallSide > 0)
                                wallBacked = (state.world.getBlock(px + 1, pyCell, z) != BlockType::Air);

                            if (isLowOrMidPipe) {
                                mode = wallBacked ? 1 : 0;
                            } else {
                                if (yVal + diam > cy - ceilingDrop) yVal = cy - diam - ceilingDrop;
                                if (!wallBacked && (cy - (yVal + diam)) > 0.45f) yVal = cy - diam - 0.35f;
                                mode = wallBacked ? 1 : 2;
                            }
                        }
                    }
                    if (mode != 0 && !hasRun) {
                        hasRun = true;
                        runStart = z;
                        runMode = mode;
                        runY = yVal;
                    } else if ((mode == 0 || mode != runMode || std::abs(yVal - runY) > 0.25f) && hasRun) {
                        flushZ(runStart, z - 1, runMode, runY);
                        hasRun = (mode != 0);
                        runStart = z;
                        runMode = mode;
                        runY = yVal;
                    }
                }
            }

            // Legacy single leak field
            if (pr.hasLeak && inReg(pr.leakX, pr.leakZ) &&
                state.world.getBlock(pr.leakX, pyCell, pr.leakZ) == BlockType::Air) {
                PipeHazardPlacement ph;
                ph.kind = pr.kind;
                ph.circuitId = pr.circuitId;
                ph.isMasterValve = false;
                ph.leakPos = {static_cast<float>(pr.leakX) + 0.5f, pr.yPipe - 0.05f, static_cast<float>(pr.leakZ) + 0.30f};
                ph.leakDir = pr.leakDir;
                ph.hazardRadius = (pr.kind == PipeHazardKind::GasLeak) ? 2.6f : 2.2f;
                ph.soundMaskRadius = (pr.kind == PipeHazardKind::SteamLeak) ? 10.5f : 0.0f;
                ph.hasValve = false;
                ph.regX = regX;
                ph.regZ = regZ;
                state.pipeHazards.push_back(ph);
                if (pr.kind == PipeHazardKind::SteamLeak) state.utilitySteamLeaksCreated++;
                else state.utilityGasLeaksCreated++;
            }

            // Organic multi-breach angled leaks along ~20m blocked zones + slim industrial ring snapped onto pipe!
            for (const auto& lk : pr.leaks) {
                int lx = static_cast<int>(std::floor(lk.x));
                int lz = static_cast<int>(std::floor(lk.z));
                if (!inReg(lx, lz)) continue;
                if (state.world.getBlock(lx, pyCell, lz) != BlockType::Air) continue;
                // Low/mid pipes only emit leaks where the pipe actually exists against a solid wall!
                if (isLowOrMidPipe) {
                    bool backed = pr.alongX
                        ? (pr.wallSide < 0 ? state.world.getBlock(lx, pyCell, pr.z0 - 1) != BlockType::Air
                                           : state.world.getBlock(lx, pyCell, pr.z0 + 1) != BlockType::Air)
                        : (pr.wallSide < 0 ? state.world.getBlock(pr.x0 - 1, pyCell, lz) != BlockType::Air
                                           : state.world.getBlock(pr.x0 + 1, pyCell, lz) != BlockType::Air);
                    if (!backed) continue;
                }
                float cx = lk.x;
                float cy = pr.yPipe + rad;
                float cz = lk.z;
                float cr = rad + 0.03f;
                if (pr.alongX) {
                    cz = laneOffset(pr.z0, pr.wallSide) + rad;
                    state.world.addProp({{cx - 0.07f, cy - cr, cz - cr},
                                         {cx + 0.07f, cy + cr, cz + cr}},
                                        collarMat, false, false, true, regX, regZ);
                } else {
                    cx = laneOffset(pr.x0, pr.wallSide) + rad;
                    state.world.addProp({{cx - cr, cy - cr, cz - 0.07f},
                                         {cx + cr, cy + cr, cz + 0.07f}},
                                        collarMat, false, false, true, regX, regZ);
                }
                PipeHazardPlacement ph;
                ph.kind = lk.kind;
                ph.circuitId = pr.circuitId;
                ph.isMasterValve = false;
                ph.leakPos = {cx, cy, cz};
                ph.leakDir = lk.dir;
                ph.hazardRadius = lk.hazardRadius;
                ph.soundMaskRadius = lk.soundMaskRadius;
                ph.hasValve = false;
                ph.regX = regX;
                ph.regZ = regZ;
                state.pipeHazards.push_back(ph);
                if (lk.kind == PipeHazardKind::SteamLeak) state.utilitySteamLeaksCreated++;
                else state.utilityGasLeaksCreated++;
            }
        }

        // 5) Populate clipped corridors & furnish all owned MacroRooms
        for (const auto& seg : localCorridors) {
            populateCorridor(state.world, seg, state.pointLights, state.lockers,
                             state.cabinets, state.lootSurfaces, state.ratBurrows,
                             state.pipeHazards, state.utilitySteamLeaksCreated, state.utilityGasLeaksCreated,
                             state.spawnPos, settings, rng);
            // Only record segments meeting minimum length in state.corridors for tests/streaming
            int len = seg.alongX ? std::abs(seg.x1 - seg.x0) : std::abs(seg.z1 - seg.z0);
            if (len >= (seg.isLoopReturn ? 12 : settings.corridorMinLen) && len <= settings.corridorMaxLen) {
                state.corridors.push_back(seg);
            }
        }
        for (const auto& pr : ownedRooms) {
            furnishPoiRoom(state, pr, settings, rng);
        }

        // 5.5) Carve hand-stamped pinnedTiles from activeTileSet overlapping this region
        //      (100% WYSIWYG parity between mega_editor 2D Map and live infinite UtilityComplex!)
        if (carvePinnedTilesForRegion(state, regX, regZ, settings, rng)) {
            for (const auto& seg : localCorridors) {
                carveCorridor(state.world, seg);
            }
        }

        // 6) Materialize Checkpoint Outgoing Tunnel Stalker Patrols
        //    (GasBlocked tunnels now emit organic ~20m multi-pipe hazard zones & guiding runs via plan.pipeRuns!)
        for (const auto& gate : plan.checkpointGates) {
            if (!inReg(gate.x, gate.z)) continue;
            if (gate.kind == CheckpointGateKind::StalkerPatrol) {
                StalkerSpawnPlacement sp;
                sp.pos = {static_cast<float>(gate.x) + 0.5f, static_cast<float>(FLOOR_Y), static_cast<float>(gate.z) + 0.5f};
                sp.patrolDir = gate.alongX ? Vec3{1.0f, 0.0f, 0.0f} : Vec3{0.0f, 0.0f, 1.0f};
                sp.patrolSpan = 22.0f;
                sp.checkpointIdx = gate.checkpointIdx;
                sp.seed = state.seed ^ (static_cast<uint64_t>(gate.checkpointIdx + 1) * 0x57A1CE4ULL);
                sp.regX = regX;
                sp.regZ = regZ;
                state.stalkerSpawns.push_back(sp);
            }
        }

        return hatchRooms;
    }

    SectorTransform tf;
    tf.baseX = baseX;
    tf.baseZ = baseZ;
    if (!(regX == 0 && regZ == 0)) {
        tf.flipX = rng.chance(0.5f);
        tf.flipZ = rng.chance(0.5f);
    }

    const uint64_t steamCircuitId = regionSeed(state.seed ^ 0x57EA11ULL, regX, regZ) | 1ULL;
    const uint64_t gasCircuitId   = regionSeed(state.seed ^ 0x6A5C12ULL, regX, regZ) | 1ULL;

    std::vector<CorridorSegment> regCorridors;
    std::vector<InternalHall> internalHalls;
    std::vector<PoiRoomPlan> poiRooms;
    std::vector<DeadEndRoom> deadEndRooms;
    std::vector<HatchRoom> hatchRooms;

    auto addRawSpine = [&](int x0, int z0, int x1, int z1, int w, int h,
                           bool alongX, UtilityZone zone) {
        CorridorSegment seg;
        seg.x0 = x0; seg.z0 = z0; seg.x1 = x1; seg.z1 = z1;
        seg.width = w; seg.height = h; seg.alongX = alongX;
        seg.kind = CorridorKind::MainTransit;
        seg.zone = zone;
        seg.isLoopReturn = false;
        seg.connections = 2;
        seg.targetConnections = 3;
        seg.regX = regX;
        seg.regZ = regZ;
        regCorridors.push_back(seg);
    };

    auto addCorridor = [&](int lx0, int lz0, int lx1, int lz1, int w, int h,
                           bool alongX, CorridorKind kind, UtilityZone zone, bool isLoop) {
        CorridorSegment seg;
        seg.width = w;
        seg.height = h;
        seg.alongX = alongX;
        seg.kind = kind;
        seg.zone = zone;
        seg.isLoopReturn = isLoop;
        seg.connections = 2;
        seg.targetConnections = 3;
        seg.regX = regX;
        seg.regZ = regZ;
        if (alongX) {
            int wx0, wx1, wz0, wz1;
            tf.boxX(lx0, lx1, wx0, wx1);
            tf.boxZ(lz0, lz0 + w - 1, wz0, wz1);
            seg.x0 = wx0; seg.x1 = wx1;
            seg.z0 = seg.z1 = wz0;
        } else {
            int wx0, wx1, wz0, wz1;
            tf.boxX(lx0, lx0 + w - 1, wx0, wx1);
            tf.boxZ(lz0, lz1, wz0, wz1);
            seg.x0 = seg.x1 = wx0;
            seg.z0 = wz0; seg.z1 = wz1;
        }
        regCorridors.push_back(seg);
    };

    auto addInternalHall = [&](int lx0, int lz0, int lx1, int lz1, int h,
                               BlockType floorMat, UtilityZone zone, bool addLights = true) {
        InternalHall ih;
        tf.boxX(lx0, lx1, ih.x0, ih.x1);
        tf.boxZ(lz0, lz1, ih.z0, ih.z1);
        ih.height = h;
        ih.floorMat = floorMat;
        ih.zone = zone;
        ih.addLights = addLights;
        internalHalls.push_back(ih);
    };

    // =========================================================================
    // 1. PRIMARY REGION-BORDER TRANSIT SPINES (ALWAYS exact 0..127 -> ZERO border gaps!)
    // =========================================================================
    addRawSpine(baseX + 63, baseZ +  0, baseX + 63,  baseZ +  68, 3, 4, false, UtilityZone::EmergencyAmber);   // spineNS1
    addRawSpine(baseX + 63, baseZ + 65, baseX + 63,  baseZ + 127, 3, 4, false, UtilityZone::ClutteredBurrows); // spineNS2
    addRawSpine(baseX +  0, baseZ + 63, baseX + 66,  baseZ +  63, 3, 4, true,  UtilityZone::BlackoutDark);     // spineWE1
    addRawSpine(baseX + 63, baseZ + 63, baseX + 127, baseZ +  63, 3, 4, true,  UtilityZone::EmergencyAmber);   // spineWE2

    int boilerApproachW = (regX == 0 && regZ == 0) ? 5 : rng.rangeInt(4, 6);
    int boilerApproachH = (boilerApproachW >= 5) ? 5 : 4;
    int nwLoopW = (regX == 0 && regZ == 0) ? 3 : rng.rangeInt(2, 4);
    int nwLoopH = (nwLoopW <= 2) ? 3 : 4;

    // =========================================================================
    // 2. NE SUB-LOCATION — THERMAL / BOILER BLOCK (Deep Energy Core + Vault Spur)
    // =========================================================================
    // Wide TechHall branching deep East to BoilerHall
    addCorridor(65, 28, 96, 28, boilerApproachW, boilerApproachH, true,
                CorridorKind::TechHall, UtilityZone::EmergencyAmber, false);
    // North Maintenance Bypass flanking Boiler Access Hall into BoilerHall's 2nd entrance
    addCorridor( 64, 12, 102, 12, 2, 3, true,  CorridorKind::LoopReturn, UtilityZone::BlackoutDark, true);
    addCorridor(101, 12, 101, 24, 2, 3, false, CorridorKind::LoopReturn, UtilityZone::BlackoutDark, true);
    state.ringLoopsCreated++;

    // BoilerHall (8x10m, H=6m) with 3 entrances: West main hall, North bypass, South internal vault spur!
    {
        PoiRoomPlan bh;
        bh.type = UtilityPoiType::BoilerHall;
        bh.zone = UtilityZone::EmergencyAmber;
        bh.cluster = UtilityCluster::ThermalCore;
        tf.boxX(98, 105, bh.x0, bh.x1);
        tf.boxZ(25,  34, bh.z0, bh.z1);
        bh.ceilingHeight = 6;
        bh.entrySide = tf.side(2); // West archway from Boiler Access Hall
        tf.boxX(97, 97, bh.entryX0, bh.entryX1);
        tf.boxZ(29, 30, bh.entryZ0, bh.entryZ1);
        bh.hasSecondEntry = true;  // North service bypass archway
        tf.boxX(101, 102, bh.entry2X0, bh.entry2X1);
        tf.boxZ( 24,  24, bh.entry2Z0, bh.entry2Z1);
        bh.hasThirdEntry = true;   // South internal spur to locked RareCabinet Thermal Vault
        tf.boxX(101, 102, bh.entry3X0, bh.entry3X1);
        tf.boxZ( 35,  35, bh.entry3Z0, bh.entry3Z1);
        bh.steamCircuitId = steamCircuitId;
        bh.gasCircuitId = gasCircuitId;
        bh.regX = regX; bh.regZ = regZ;
        poiRooms.push_back(bh);
    }
    // Deep internal service corridor South of BoilerHall leading to the Rare Reinforced Cabinet Vault
    addInternalHall(101, 35, 102, 44, 3, BlockType::TechPanel, UtilityZone::BlackoutDark);
    {
        DeadEndRoom rm{};
        tf.boxX(100, 102, rm.x0, rm.x1);
        tf.boxZ( 46,  49, rm.z0, rm.z1);
        int dwX0, dwX1, dwZ0, dwZ1;
        tf.boxX(101, 101, dwX0, dwX1);
        tf.boxZ( 45,  45, dwZ0, dwZ1);
        rm.doorX = dwX0;
        rm.doorZ = dwZ0;
        int entrySide = tf.side(0);
        rm.door = makeDoorOnWall(rm.doorX, rm.doorZ, entrySide, regX, regZ);
        rm.cabWallX = 0.5f * (rm.x0 + rm.x1 + 1);
        rm.cabWallZ = tf.flipZ ? static_cast<float>(rm.z0) : static_cast<float>(rm.z1 + 1);
        rm.cabNormalX = 0;
        rm.cabNormalZ = tf.flipZ ? 1 : -1;
        deadEndRooms.push_back(rm);
        state.deadEndRoomsCreated++;
    }

    // =========================================================================
    // 3. SE SUB-LOCATION — RECREATION & STAFF WING (Underrail-Style Deep Compound!)
    //    ControlRoom checkpoint -> Internal Staff Hallway -> 2 Locker/Break Rooms -> Rear Service Exit
    // =========================================================================
    {
        PoiRoomPlan ctrl;
        ctrl.type = UtilityPoiType::ControlRoom;
        ctrl.zone = UtilityZone::EmergencyAmber;
        ctrl.cluster = UtilityCluster::RecreationStaff;
        tf.boxX(68, 72, ctrl.x0, ctrl.x1);
        tf.boxZ(67, 72, ctrl.z0, ctrl.z1);
        ctrl.ceilingHeight = 3;
        ctrl.entrySide = tf.side(0); // North wall overlooks spineWE2 via Glass viewing window
        ctrl.hasDoor = true;
        ctrl.hasViewingWindow = true;
        tf.boxX(71, 71, ctrl.entryX0, ctrl.entryX1);
        tf.boxZ(66, 66, ctrl.entryZ0, ctrl.entryZ1);
        tf.boxX(69, 70, ctrl.winX0, ctrl.winX1);
        tf.boxZ(66, 66, ctrl.winZ0, ctrl.winZ1);
        ctrl.door = makeDoorOnWall(ctrl.entryX0, ctrl.entryZ0, ctrl.entrySide, regX, regZ);
        // Walk-through rear doorway into the deep Staff Wing Inner Hallway!
        ctrl.hasSecondEntry = true;
        tf.boxX(70, 71, ctrl.entry2X0, ctrl.entry2X1);
        tf.boxZ(73, 73, ctrl.entry2Z0, ctrl.entry2Z1);
        ctrl.regX = regX; ctrl.regZ = regZ;
        poiRooms.push_back(ctrl);
    }
    // Staff Wing Main Entry Vestibule (from spineWE2) + Deep Inner Hallway (separated from main highway!)
    addInternalHall(78, 66, 80, 76, 3, BlockType::GreyTile, UtilityZone::ClutteredBurrows);
    addInternalHall(70, 74, 93, 76, 3, BlockType::GreyTile, UtilityZone::ClutteredBurrows);

    // Deep BreakRoom #1 (Staff Lockers & Table) off Inner Hallway
    {
        PoiRoomPlan brk1;
        brk1.type = UtilityPoiType::BreakRoom;
        brk1.zone = UtilityZone::ClutteredBurrows;
        brk1.cluster = UtilityCluster::RecreationStaff;
        tf.boxX(74, 78, brk1.x0, brk1.x1);
        tf.boxZ(78, 84, brk1.z0, brk1.z1);
        brk1.ceilingHeight = 3;
        brk1.entrySide = tf.side(0); // Door North into Staff Inner Hallway
        brk1.hasDoor = true;
        tf.boxX(76, 76, brk1.entryX0, brk1.entryX1);
        tf.boxZ(77, 77, brk1.entryZ0, brk1.entryZ1);
        brk1.door = makeDoorOnWall(brk1.entryX0, brk1.entryZ0, brk1.entrySide, regX, regZ);
        brk1.regX = regX; brk1.regZ = regZ;
        poiRooms.push_back(brk1);
    }
    // Deep BreakRoom #2 (Staff Lounge / Rest Annex) further down Inner Hallway
    {
        PoiRoomPlan brk2;
        brk2.type = UtilityPoiType::BreakRoom;
        brk2.zone = UtilityZone::ClutteredBurrows;
        brk2.cluster = UtilityCluster::RecreationStaff;
        tf.boxX(84, 88, brk2.x0, brk2.x1);
        tf.boxZ(78, 83, brk2.z0, brk2.z1);
        brk2.ceilingHeight = 3;
        brk2.entrySide = tf.side(0);
        brk2.hasDoor = true;
        tf.boxX(86, 86, brk2.entryX0, brk2.entryX1);
        tf.boxZ(77, 77, brk2.entryZ0, brk2.entryZ1);
        brk2.door = makeDoorOnWall(brk2.entryX0, brk2.entryZ0, brk2.entrySide, regX, regZ);
        brk2.regX = regX; brk2.regZ = regZ;
        poiRooms.push_back(brk2);
    }
    // Rear Staff Service Loop exiting East end of Inner Hallway back to spineNS2!
    addCorridor(92, 76, 92, 92, 2, 3, false, CorridorKind::LoopReturn, UtilityZone::BlackoutDark, true);
    addCorridor(65, 91, 93, 91, 2, 3, true,  CorridorKind::LoopReturn, UtilityZone::BlackoutDark, true);
    state.ringLoopsCreated++;

    // =========================================================================
    // 4. SW SUB-LOCATION — INDUSTRIAL WORKSHOP, SUBSTATION & THROUGH-PASS WAREHOUSE
    //    Deep internal industrial cross-corridor linking Workshop, TransformerRoom & RackWarehouse!
    // =========================================================================
    // Workshop Access Spur from spineWE1 + Deep Industrial Cross-Corridor
    addInternalHall(34, 66, 36, 81, 4, BlockType::TechPanel, UtilityZone::ClutteredBurrows);
    addInternalHall(20, 79, 52, 81, 4, BlockType::TechPanel, UtilityZone::ClutteredBurrows);

    // Through-pass RackWarehouse (7x9m, H=4m): bridges spineWE1 directly into the Workshop Cross-Corridor!
    {
        PoiRoomPlan wh;
        wh.type = UtilityPoiType::RackWarehouse;
        wh.zone = UtilityZone::ClutteredBurrows;
        wh.cluster = UtilityCluster::IndustrialWorkshop;
        tf.boxX(46, 52, wh.x0, wh.x1);
        tf.boxZ(68, 76, wh.z0, wh.z1);
        wh.ceilingHeight = 4;
        wh.entrySide = tf.side(0); // North archway onto spineWE1
        tf.boxX(48, 49, wh.entryX0, wh.entryX1);
        tf.boxZ(66, 67, wh.entryZ0, wh.entryZ1);
        wh.hasSecondEntry = true;  // South archway directly into Workshop Cross-Corridor!
        tf.boxX(48, 49, wh.entry2X0, wh.entry2X1);
        tf.boxZ(77, 78, wh.entry2Z0, wh.entry2Z1);
        wh.regX = regX; wh.regZ = regZ;
        poiRooms.push_back(wh);
    }
    // Deep MaintenanceWorkshop (6x8m, H=4m) off Workshop Cross-Corridor
    {
        PoiRoomPlan ws;
        ws.type = UtilityPoiType::MaintenanceWorkshop;
        ws.zone = UtilityZone::ClutteredBurrows;
        ws.cluster = UtilityCluster::IndustrialWorkshop;
        tf.boxX(22, 27, ws.x0, ws.x1);
        tf.boxZ(83, 90, ws.z0, ws.z1);
        ws.ceilingHeight = 4;
        ws.entrySide = tf.side(0); // North archway into Workshop Cross-Corridor
        tf.boxX(24, 25, ws.entryX0, ws.entryX1);
        tf.boxZ(82, 82, ws.entryZ0, ws.entryZ1);
        ws.regX = regX; ws.regZ = regZ;
        poiRooms.push_back(ws);
    }
    // Deep Electrical Substation / TransformerRoom (6x7m, H=4m) off Workshop Cross-Corridor
    {
        PoiRoomPlan tr;
        tr.type = UtilityPoiType::TransformerRoom;
        tr.zone = UtilityZone::BlackoutDark;
        tr.cluster = UtilityCluster::IndustrialWorkshop;
        tf.boxX(36, 41, tr.x0, tr.x1);
        tf.boxZ(83, 89, tr.z0, tr.z1);
        tr.ceilingHeight = 4;
        tr.entrySide = tf.side(0); // North archway into Workshop Cross-Corridor
        tf.boxX(38, 39, tr.entryX0, tr.entryX1);
        tf.boxZ(82, 82, tr.entryZ0, tr.entryZ1);
        tr.regX = regX; tr.regZ = regZ;
        poiRooms.push_back(tr);
    }
    // South Industrial Return Loop from East end of Workshop Cross-Corridor back to spineNS2
    addCorridor(50, 81, 50, 94, 2, 3, false, CorridorKind::LoopReturn, UtilityZone::BlackoutDark, true);
    addCorridor(50, 93, 63, 93, 2, 3, true,  CorridorKind::LoopReturn, UtilityZone::BlackoutDark, true);
    state.ringLoopsCreated++;

    // =========================================================================
    // 5. NW SUB-LOCATION — STORAGE, GRATE SERVICE GALLERY & SEWER HATCH ACCESS
    // =========================================================================
    // Deep NW Ring Loop connecting spineWE1 back to spineNS1 (well clear of Starter Room 55..60!)
    addCorridor(36, 34, 36, 63, nwLoopW, nwLoopH, false, CorridorKind::LoopReturn, UtilityZone::ClutteredBurrows, true);
    addCorridor(36, 34, 63, 34, nwLoopW, nwLoopH, true,  CorridorKind::LoopReturn, UtilityZone::ClutteredBurrows, true);
    state.ringLoopsCreated++;

    // Guaranteed Sewer Hatch Room (3x3m) tucked off the NW Ring Loop
    {
        HatchRoom hr{};
        tf.boxX(32, 34, hr.x0, hr.x1);
        tf.boxZ(46, 48, hr.z0, hr.z1);
        int doorWallX0, doorWallX1, doorWallZ0, doorWallZ1;
        tf.boxX(35, 35, doorWallX0, doorWallX1);
        tf.boxZ(47, 47, doorWallZ0, doorWallZ1);
        hr.doorX = doorWallX0;
        hr.doorZ = doorWallZ0;
        int entrySide = tf.side(3);
        hr.door = makeDoorOnWall(hr.doorX, hr.doorZ, entrySide, regX, regZ);

        int hx0, hx1, hz0, hz1;
        tf.boxX(32, 32, hx0, hx1);
        tf.boxZ(47, 47, hz0, hz1);
        hr.hatchX = hx0;
        hr.hatchZ = hz0;
        hr.backNormalX = tf.flipX ? -1 : 1;
        hr.backNormalZ = 0;

        hr.hatch.width = 1.0f;
        hr.hatch.length = 0.96f;
        hr.hatch.cellX = hr.hatchX;
        hr.hatch.cellZ = hr.hatchZ;
        hr.hatch.regX = regX;
        hr.hatch.regZ = regZ;
        if (hr.backNormalX > 0) {
            hr.hatch.hingePos = {static_cast<float>(hr.hatchX) + 0.04f, static_cast<float>(FLOOR_Y), static_cast<float>(hr.hatchZ + 1)};
            hr.hatch.closedYaw = PI * 0.5f;
        } else {
            hr.hatch.hingePos = {static_cast<float>(hr.hatchX) + 0.96f, static_cast<float>(FLOOR_Y), static_cast<float>(hr.hatchZ)};
            hr.hatch.closedYaw = -PI * 0.5f;
        }
        hr.ladder.bottomY = static_cast<float>(SEWER_FLOOR_Y);
        hr.ladder.topY = static_cast<float>(FLOOR_Y);
        hr.ladder.wallNormal = {static_cast<float>(hr.backNormalX), 0.0f, 0.0f};
        hr.ladder.climbBox = {
            {static_cast<float>(hr.hatchX) + 0.08f, static_cast<float>(SEWER_FLOOR_Y), static_cast<float>(hr.hatchZ) + 0.08f},
            {static_cast<float>(hr.hatchX) + 0.92f, static_cast<float>(FLOOR_Y) + 0.22f, static_cast<float>(hr.hatchZ) + 0.92f}
        };
        hr.ladder.regX = regX;
        hr.ladder.regZ = regZ;
        hatchRooms.push_back(hr);
        state.hatchRoomsCreated++;
    }

    // =========================================================================
    // 6. PASS 1 (SHELLS) & PASS 2 (CARVING)
    // =========================================================================
    int galX0, galX1, galZ0, galZ1;
    tf.boxX(16, 30, galX0, galX1);
    tf.boxZ(59, 60, galZ0, galZ1);

    for (const auto& seg : regCorridors) fillCorridorShell(state.world, seg);
    for (const auto& ih : internalHalls) {
        state.world.fillBox(ih.x0 - 1, FLOOR_Y - 1, ih.z0 - 1, ih.x1 + 1, FLOOR_Y + ih.height, ih.z1 + 1, BlockType::Concrete);
    }
    for (const auto& pr : poiRooms) fillPoiRoomShell(state.world, pr);
    for (const auto& rm : deadEndRooms) {
        state.world.fillBox(rm.x0 - 1, FLOOR_Y - 1, rm.z0 - 1, rm.x1 + 1, FLOOR_Y + CEIL_H, rm.z1 + 1, BlockType::Concrete);
    }
    for (const auto& hr : hatchRooms) {
        state.world.fillBox(hr.x0 - 1, FLOOR_Y - 1, hr.z0 - 1, hr.x1 + 1, FLOOR_Y + CEIL_H, hr.z1 + 1, BlockType::Concrete);
    }
    state.world.fillBox(galX0 - 1, FLOOR_Y - 1, galZ0 - 1, galX1 + 1, FLOOR_Y + 3, galZ1 + 1, BlockType::Concrete);

    for (const auto& seg : regCorridors) carveCorridor(state.world, seg);
    for (const auto& ih : internalHalls) {
        state.world.fillBox(ih.x0, FLOOR_Y, ih.z0, ih.x1, FLOOR_Y + ih.height - 1, ih.z1, BlockType::Air);
        state.world.fillBox(ih.x0, FLOOR_Y - 1, ih.z0, ih.x1, FLOOR_Y - 1, ih.z1, ih.floorMat);
        for (int z = ih.z0; z <= ih.z1; ++z) {
            for (int x = ih.x0; x <= ih.x1; ++x) {
                if (state.world.getBlock(x, FLOOR_Y + ih.height, z) != BlockType::Air) {
                    state.world.setBlock(x, FLOOR_Y + ih.height, z, BlockType::DarkSteel);
                }
            }
        }
    }
    for (const auto& pr : poiRooms) carvePoiRoom(state, pr);
    for (const auto& rm : deadEndRooms) {
        state.world.fillBox(rm.x0, FLOOR_Y, rm.z0, rm.x1, FLOOR_Y + CEIL_H - 1, rm.z1, BlockType::Air);
        state.world.fillBox(rm.x0, FLOOR_Y - 1, rm.z0, rm.x1, FLOOR_Y - 1, rm.z1, BlockType::TechPanel);
        state.world.fillBox(rm.x0, FLOOR_Y + CEIL_H, rm.z0, rm.x1, FLOOR_Y + CEIL_H, rm.z1, BlockType::DarkSteel);
        state.world.fillBox(rm.doorX, FLOOR_Y, rm.doorZ, rm.doorX, FLOOR_Y + 1, rm.doorZ, BlockType::Air);
        state.world.setBlock(rm.doorX, FLOOR_Y - 1, rm.doorZ, BlockType::TechPanel);
        state.roomDoors.push_back(rm.door);
    }
    for (const auto& hr : hatchRooms) {
        state.world.fillBox(hr.x0, FLOOR_Y, hr.z0, hr.x1, FLOOR_Y + CEIL_H - 1, hr.z1, BlockType::Air);
        state.world.fillBox(hr.x0, FLOOR_Y - 1, hr.z0, hr.x1, FLOOR_Y - 1, hr.z1, BlockType::TechPanel);
        state.world.fillBox(hr.x0, FLOOR_Y + CEIL_H, hr.z0, hr.x1, FLOOR_Y + CEIL_H, hr.z1, BlockType::DarkSteel);
        state.world.fillBox(hr.doorX, FLOOR_Y, hr.doorZ, hr.doorX, FLOOR_Y + 1, hr.doorZ, BlockType::Air);
        state.world.setBlock(hr.doorX, FLOOR_Y - 1, hr.doorZ, BlockType::TechPanel);
        state.hatchRoomDoors.push_back(hr.door);
        state.hatches.push_back(hr.hatch);
        state.ladders.push_back(hr.ladder);
    }

    // Carve Parallel Grate Service Gallery + its 2 end openings into spineWE1 + Glass observation wall
    {
        state.world.fillBox(galX0, FLOOR_Y, galZ0, galX1, FLOOR_Y + 2, galZ1, BlockType::Air);
        state.world.fillBox(galX0, FLOOR_Y - 1, galZ0, galX1, FLOOR_Y - 1, galZ1, BlockType::Grate);
        state.world.fillBox(galX0, FLOOR_Y + 3, galZ0, galX1, FLOOR_Y + 3, galZ1, BlockType::DarkSteel);

        int connZ0, connZ1;
        tf.boxZ(61, 62, connZ0, connZ1);
        for (int endLocalX : {16, 29}) {
            int ex0, ex1;
            tf.boxX(endLocalX, endLocalX + 1, ex0, ex1);
            state.world.fillBox(ex0, FLOOR_Y, connZ0, ex1, FLOOR_Y + 2, connZ1, BlockType::Air);
            state.world.fillBox(ex0, FLOOR_Y - 1, connZ0, ex1, FLOOR_Y - 1, connZ1, BlockType::Grate);
            state.world.fillBox(ex0, FLOOR_Y + 3, connZ0, ex1, FLOOR_Y + 3, connZ1, BlockType::DarkSteel);
        }
        int winX0, winX1;
        tf.boxX(20, 26, winX0, winX1);
        state.world.fillBox(winX0, FLOOR_Y + 1, connZ0, winX1, FLOOR_Y + 1, connZ1, BlockType::Glass);
    }

    // Re-carve neighbor corridors so cross-region portals are ALWAYS 100% open Air
    for (const auto& existing : state.corridors) {
        if (std::abs(existing.regX - regX) <= 1 && std::abs(existing.regZ - regZ) <= 1) {
            carveCorridor(state.world, existing);
        }
    }

    // =========================================================================
    // 7. CONTINUOUS PHYSICAL PIPE CIRCUITS WITH RECESSED WALL-ENTRY SLEEVES
    //    Pipes terminate cleanly at x=96 (flush on BoilerHall outer wall x=97 -> ZERO stub inside BoilerHall!)
    // =========================================================================
    {
        const float yPipeGas   = static_cast<float>(FLOOR_Y) + 2.60f;
        const float yPipeSteam = static_cast<float>(FLOOR_Y) + 2.95f;
        const int gasWallLocalZ = 28 + boilerApproachW - 1;

        // A) GAS MAIN pipe: BoilerHall outer wall (x=96) -> West along Boiler Access Hall -> spineNS1 West wall (x=63)
        int gx0, gx1, gz0, gz1;
        tf.boxX(63, 96, gx0, gx1);
        tf.boxZ(gasWallLocalZ, gasWallLocalZ, gz0, gz1);
        float gasZ = tf.flipZ ? (static_cast<float>(gz0) + 0.04f) : (static_cast<float>(gz1 + 1) - 0.26f);
        state.world.addProp({{static_cast<float>(gx0), yPipeGas, gasZ},
                             {static_cast<float>(gx1 + 1), yPipeGas + 0.22f, gasZ + 0.22f}},
                            BlockType::RustPlate, false, false, true, regX, regZ);
        addPipeWallSleeve(state.world, static_cast<float>(tf.flipX ? gx1 + 1 : gx0), yPipeGas + 0.11f, gasZ + 0.11f,
                          tf.flipX ? -1 : 1, 0, regX, regZ);
        addPipeWallSleeve(state.world, static_cast<float>(tf.flipX ? gx0 : gx1 + 1), yPipeGas + 0.11f, gasZ + 0.11f,
                          tf.flipX ? 1 : -1, 0, regX, regZ);

        // B) GAS BRANCH pipe along spineNS1 (z=gasWallLocalZ..50) -> enters concrete wall via sleeve at z=50
        int nx0, nx1, nz0, nz1;
        tf.boxX(63, 63, nx0, nx1);
        tf.boxZ(gasWallLocalZ, 50, nz0, nz1);
        float nsWallX = tf.flipX ? (static_cast<float>(nx1 + 1) - 0.24f) : (static_cast<float>(nx0) + 0.04f);
        state.world.addProp({{nsWallX, yPipeGas, static_cast<float>(nz0)},
                             {nsWallX + 0.20f, yPipeGas + 0.22f, static_cast<float>(nz1 + 1)}},
                            BlockType::RustPlate, false, false, true, regX, regZ);
        float endZ = tf.flipZ ? (static_cast<float>(nz0) + 0.12f) : (static_cast<float>(nz1 + 1) - 0.12f);
        addPipeWallSleeve(state.world, tf.flipX ? static_cast<float>(nx1 + 1) : static_cast<float>(nx0),
                          yPipeGas + 0.11f, endZ, tf.flipX ? -1 : 1, 0, regX, regZ);

        int l2z0, l2z1;
        tf.boxZ(44, 44, l2z0, l2z1);
        {
            PipeHazardPlacement ph;
            ph.kind = PipeHazardKind::GasLeak;
            ph.circuitId = gasCircuitId;
            ph.isMasterValve = false;
            ph.leakPos = {nsWallX + (tf.flipX ? -0.10f : 0.30f), yPipeGas - 0.05f, static_cast<float>(l2z0) + 0.5f};
            ph.leakDir = {tf.flipX ? -0.85f : 0.85f, -0.50f, 0.0f};
            ph.hazardRadius = 2.6f;
            ph.soundMaskRadius = 0.0f;
            ph.hasValve = false;
            ph.regX = regX;
            ph.regZ = regZ;
            state.pipeHazards.push_back(ph);
            state.utilityGasLeaksCreated++;
        }

        // C) Gas Branch pipe on spineWE1 right outside Grate Service Gallery (x=20..32) with wall sleeves at BOTH ends
        int wx0, wx1, wz0, wz1;
        tf.boxX(20, 32, wx0, wx1);
        tf.boxZ(63, 63, wz0, wz1);
        float weWallZ = tf.flipZ ? (static_cast<float>(wz1 + 1) - 0.24f) : (static_cast<float>(wz0) + 0.04f);
        float weWallFaceZ = tf.flipZ ? static_cast<float>(wz1 + 1) : static_cast<float>(wz0);
        state.world.addProp({{static_cast<float>(wx0), yPipeGas, weWallZ},
                             {static_cast<float>(wx1 + 1), yPipeGas + 0.22f, weWallZ + 0.20f}},
                            BlockType::RustPlate, false, false, true, regX, regZ);
        addPipeWallSleeve(state.world, static_cast<float>(wx0) + 0.14f, yPipeGas + 0.11f, weWallFaceZ,
                          0, tf.flipZ ? -1 : 1, regX, regZ);
        addPipeWallSleeve(state.world, static_cast<float>(wx1 + 1) - 0.14f, yPipeGas + 0.11f, weWallFaceZ,
                          0, tf.flipZ ? -1 : 1, regX, regZ);

        int l3x0, l3x1;
        tf.boxX(23, 23, l3x0, l3x1);
        {
            PipeHazardPlacement ph;
            ph.kind = PipeHazardKind::GasLeak;
            ph.circuitId = gasCircuitId;
            ph.isMasterValve = false;
            ph.leakPos = {static_cast<float>(l3x0) + 0.5f, yPipeGas - 0.05f, weWallZ + (tf.flipZ ? -0.10f : 0.30f)};
            ph.leakDir = {0.0f, -0.50f, tf.flipZ ? -0.85f : 0.85f};
            ph.hazardRadius = 2.8f;
            ph.soundMaskRadius = 0.0f;
            ph.hasValve = false;
            ph.regX = regX;
            ph.regZ = regZ;
            state.pipeHazards.push_back(ph);
            state.utilityGasLeaksCreated++;
        }

        // D) STEAM MAIN pipe: BoilerHall outer wall (x=96) -> West along Boiler Access Hall -> spineNS1 West wall (x=63)
        int sx0, sx1, sz0, sz1;
        tf.boxX(63, 96, sx0, sx1);
        tf.boxZ(28, 28, sz0, sz1);
        float stWallZ = tf.flipZ ? (static_cast<float>(sz1 + 1) - 0.24f) : (static_cast<float>(sz0) + 0.04f);
        state.world.addProp({{static_cast<float>(sx0), yPipeSteam, stWallZ},
                             {static_cast<float>(sx1 + 1), yPipeSteam + 0.22f, stWallZ + 0.20f}},
                            BlockType::DarkSteel, false, false, true, regX, regZ);
        addPipeWallSleeve(state.world, static_cast<float>(tf.flipX ? sx1 + 1 : sx0), yPipeSteam + 0.11f, stWallZ + 0.10f,
                          tf.flipX ? -1 : 1, 0, regX, regZ);
        addPipeWallSleeve(state.world, static_cast<float>(tf.flipX ? sx0 : sx1 + 1), yPipeSteam + 0.11f, stWallZ + 0.10f,
                          tf.flipX ? 1 : -1, 0, regX, regZ);

        int slx0, slx1;
        tf.boxX(82, 82, slx0, slx1);
        {
            PipeHazardPlacement ph;
            ph.kind = PipeHazardKind::SteamLeak;
            ph.circuitId = steamCircuitId;
            ph.isMasterValve = false;
            ph.leakPos = {static_cast<float>(slx0) + 0.5f, yPipeSteam - 0.05f, stWallZ + (tf.flipZ ? -0.10f : 0.30f)};
            ph.leakDir = {0.0f, -0.58f, tf.flipZ ? -0.82f : 0.82f};
            ph.hazardRadius = 2.2f;
            ph.soundMaskRadius = 10.5f;
            ph.hasValve = false;
            ph.regX = regX;
            ph.regZ = regZ;
            state.pipeHazards.push_back(ph);
            state.utilitySteamLeaksCreated++;
        }
    }

    // =========================================================================
    // 8. POPULATE CORRIDORS, INTERNAL SUB-LOCATION HALLWAYS, POI ROOMS & VAULT/HATCH
    // =========================================================================
    for (const auto& seg : regCorridors) {
        populateCorridor(state.world, seg, state.pointLights, state.lockers,
                         state.cabinets, state.lootSurfaces, state.ratBurrows,
                         state.pipeHazards, state.utilitySteamLeaksCreated, state.utilityGasLeaksCreated,
                         state.spawnPos, settings, rng);
        state.corridors.push_back(seg);
    }

    // Cold ceiling lights inside deep sub-location internal hallways
    for (const auto& ih : internalHalls) {
        if (!ih.addLights) continue;
        float cx = 0.5f * (ih.x0 + ih.x1 + 1);
        float cz = 0.5f * (ih.z0 + ih.z1 + 1);
        float cy = static_cast<float>(FLOOR_Y + ih.height) - 0.16f;
        state.world.addProp({{cx - 0.30f, cy - 0.06f, cz - 0.15f}, {cx + 0.30f, cy + 0.04f, cz + 0.15f}},
                            BlockType::ReactorGlow, false, true, true, regX, regZ);
        PointLight3D pl;
        pl.pos = {cx, cy - 0.22f, cz};
        pl.color = {settings.lampColorR, settings.lampColorG, settings.lampColorB};
        pl.radius = settings.lampRadius * 0.90f;
        pl.intensity = (ih.zone == UtilityZone::BlackoutDark) ? settings.lampIntensity * 0.55f : settings.lampIntensity * 0.90f;
        pl.flickers = (ih.zone == UtilityZone::BlackoutDark);
        pl.flickerPhase = std::fmod(std::abs(cx * 0.31f + cz * 0.47f), 6.28f);
        pl.regX = regX; pl.regZ = regZ;
        state.pointLights.push_back(pl);
    }

    for (const auto& pr : poiRooms) {
        furnishPoiRoom(state, pr, settings, rng);
    }

    for (const auto& rm : deadEndRooms) {
        placeWallLamp(state.world, state.pointLights, rm.cabWallX, rm.cabWallZ,
                      rm.cabNormalX, rm.cabNormalZ, regX, regZ, settings,
                      UtilityZone::EmergencyAmber, CEIL_H, true);
        size_t beforeLoot = state.lootSurfaces.size();
        placeMetalCabinet(state.world, state.cabinets, state.lootSurfaces,
                          rm.cabWallX, rm.cabWallZ, rm.cabNormalX, rm.cabNormalZ,
                          regX, regZ, state.spawnPos, rng, true);
        for (size_t i = beforeLoot; i < state.lootSurfaces.size(); ++i) {
            state.lootSurfaces[i].cluster = UtilityCluster::ThermalCore;
        }
    }

    for (const auto& hr : hatchRooms) {
        float lampWallX = (hr.backNormalX < 0) ? static_cast<float>(hr.x1 + 1)
                        : (hr.backNormalX > 0) ? static_cast<float>(hr.x0)
                                               : (static_cast<float>(hr.hatchX) + 0.5f);
        float lampWallZ = (hr.backNormalZ < 0) ? static_cast<float>(hr.z1 + 1)
                        : (hr.backNormalZ > 0) ? static_cast<float>(hr.z0)
                                               : (static_cast<float>(hr.hatchZ) + 0.5f);
        placeWallLamp(state.world, state.pointLights, lampWallX, lampWallZ,
                      hr.backNormalX, hr.backNormalZ, regX, regZ, settings,
                      UtilityZone::EmergencyAmber, CEIL_H, true);
        float fx = static_cast<float>(hr.hatchX);
        float fz = static_cast<float>(hr.hatchZ);
        float fy = static_cast<float>(FLOOR_Y);
        state.world.addProp({{fx - 0.08f, fy, fz - 0.08f}, {fx + 1.08f, fy + 0.025f, fz}}, BlockType::HazardStripe, false, false, true, regX, regZ);
        state.world.addProp({{fx - 0.08f, fy, fz + 1.0f}, {fx + 1.08f, fy + 0.025f, fz + 1.08f}}, BlockType::HazardStripe, false, false, true, regX, regZ);
        state.world.addProp({{fx - 0.08f, fy, fz}, {fx, fy + 0.025f, fz + 1.0f}}, BlockType::HazardStripe, false, false, true, regX, regZ);
        state.world.addProp({{fx + 1.0f, fy, fz}, {fx + 1.08f, fy + 0.025f, fz + 1.0f}}, BlockType::HazardStripe, false, false, true, regX, regZ);
    }

    return hatchRooms;
}

} // namespace mega::gen_detail
