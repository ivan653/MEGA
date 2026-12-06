#include "world/gen/GeneratorInternal.hpp"
#include <algorithm>
#include <cmath>

namespace mega::gen_detail {

void sewerBounds(const SewerSegment& s, int& minX, int& maxX, int& minZ, int& maxZ) {
    if (s.alongX) {
        minX = std::min(s.x0, s.x1);
        maxX = std::max(s.x0, s.x1);
        minZ = s.z0;
        maxZ = s.z0 + s.width - 1;
    } else {
        minX = s.x0;
        maxX = s.x0 + s.width - 1;
        minZ = std::min(s.z0, s.z1);
        maxZ = std::max(s.z0, s.z1);
    }
}

void fillSewerShell(WorldGrid& w, const SewerSegment& seg) {
    int minX, maxX, minZ, maxZ;
    sewerBounds(seg, minX, maxX, minZ, maxZ);
    w.fillBox(minX - 1, SEWER_FLOOR_Y - 2, minZ - 1,
              maxX + 1, SEWER_FLOOR_Y + seg.height, maxZ + 1,
              BlockType::SewerBrick);
}

void carveSewerTunnel(WorldGrid& w, const SewerSegment& seg,
                      const std::set<std::pair<int, int>>& protectedFloorCells) {
    int minX, maxX, minZ, maxZ;
    sewerBounds(seg, minX, maxX, minZ, maxZ);

    w.fillBox(minX, SEWER_FLOOR_Y, minZ, maxX, SEWER_FLOOR_Y + seg.height - 1, maxZ, BlockType::Air);
    w.fillBox(minX, SEWER_FLOOR_Y - 1, minZ, maxX, SEWER_FLOOR_Y - 1, maxZ, BlockType::SewerFloor);
    w.fillBox(minX, SEWER_FLOOR_Y + seg.height, minZ, maxX, SEWER_FLOOR_Y + seg.height, maxZ, BlockType::DarkSteel);

    int c0 = seg.channelOffset;
    int c1 = seg.channelOffset + seg.channelWidth - 1;
    if (seg.alongX) {
        for (int x = minX; x <= maxX; ++x) {
            for (int cz = minZ + c0; cz <= minZ + c1; ++cz) {
                if (protectedFloorCells.count({x, cz}) > 0) continue;
                w.setBlock(x, SEWER_FLOOR_Y - 1, cz, BlockType::Air);
                w.setBlock(x, SEWER_FLOOR_Y - 2, cz, BlockType::SewerFloor);
            }
        }
    } else {
        for (int z = minZ; z <= maxZ; ++z) {
            for (int cx = minX + c0; cx <= minX + c1; ++cx) {
                if (protectedFloorCells.count({cx, z}) > 0) continue;
                w.setBlock(cx, SEWER_FLOOR_Y - 1, z, BlockType::Air);
                w.setBlock(cx, SEWER_FLOOR_Y - 2, z, BlockType::SewerFloor);
            }
        }
    }
}

void placeSewerWallLamp(WorldGrid& w, std::vector<PointLight3D>& lights,
                        float wallX, float wallZ, int normalX, int normalZ,
                        int tunnelHeight, int regX, int regZ) {
    float lampY = static_cast<float>(SEWER_FLOOR_Y) + ((tunnelHeight >= 3) ? 2.28f : 1.62f);
    int checkY = static_cast<int>(std::floor(lampY));
    int bx = static_cast<int>(std::floor(wallX - normalX * 0.25f));
    int bz = static_cast<int>(std::floor(wallZ - normalZ * 0.25f));
    int fx = static_cast<int>(std::floor(wallX + normalX * 0.35f));
    int fz = static_cast<int>(std::floor(wallZ + normalZ * 0.35f));
    if (w.getBlock(bx, checkY, bz) == BlockType::Air) return;
    if (w.getBlock(fx, checkY, fz) != BlockType::Air) return;

    Vec3 lightPos{wallX + normalX * 0.38f, lampY, wallZ + normalZ * 0.38f};
    for (const auto& l : lights) {
        if (lengthSq(l.pos - lightPos) < 8.5f * 8.5f) return;
    }

    float y0 = lampY - 0.14f;
    float y1 = lampY + 0.14f;
    float halfLen = 0.16f;
    if (normalX != 0) {
        float xOut1 = wallX + normalX * 0.05f;
        float xOut2 = wallX + normalX * 0.14f;
        w.addProp({{std::min(wallX, xOut1), y0 - 0.04f, wallZ - halfLen - 0.04f},
                   {std::max(wallX, xOut1), y1 + 0.04f, wallZ + halfLen + 0.04f}},
                  BlockType::Grate, false, false, true, regX, regZ);
        w.addProp({{std::min(xOut1, xOut2), y0, wallZ - halfLen},
                   {std::max(xOut1, xOut2), y1, wallZ + halfLen}},
                  BlockType::SewerLamp, false, true, true, regX, regZ);
    } else {
        float zOut1 = wallZ + normalZ * 0.05f;
        float zOut2 = wallZ + normalZ * 0.14f;
        w.addProp({{wallX - halfLen - 0.04f, y0 - 0.04f, std::min(wallZ, zOut1)},
                   {wallX + halfLen + 0.04f, y1 + 0.04f, std::max(wallZ, zOut1)}},
                  BlockType::Grate, false, false, true, regX, regZ);
        w.addProp({{wallX - halfLen, y0, std::min(zOut1, zOut2)},
                   {wallX + halfLen, y1, std::max(zOut1, zOut2)}},
                  BlockType::SewerLamp, false, true, true, regX, regZ);
    }

    PointLight3D pl;
    pl.pos = lightPos;
    pl.color = {0.74f, 0.88f, 0.42f};
    pl.radius = 15.0f;
    pl.intensity = 1.25f;
    pl.regX = regX;
    pl.regZ = regZ;
    lights.push_back(pl);
}

void placeSewerBridgeAt(WorldGrid& w, const SewerSegment& seg, int alongCoord) {
    int minX, maxX, minZ, maxZ;
    sewerBounds(seg, minX, maxX, minZ, maxZ);
    float yTop = static_cast<float>(SEWER_FLOOR_Y);
    float yBot = yTop - 0.09f;
    if (seg.alongX) {
        if (alongCoord < minX || alongCoord > maxX) return;
        float zA = static_cast<float>(minZ + seg.channelOffset) - 0.06f;
        float zB = static_cast<float>(minZ + seg.channelOffset + seg.channelWidth) + 0.06f;
        w.addProp({{static_cast<float>(alongCoord) - 0.10f, yBot, zA},
                   {static_cast<float>(alongCoord) + 1.10f, yTop, zB}},
                  BlockType::Grate, true, false, true, seg.regX, seg.regZ);
    } else {
        if (alongCoord < minZ || alongCoord > maxZ) return;
        float xA = static_cast<float>(minX + seg.channelOffset) - 0.06f;
        float xB = static_cast<float>(minX + seg.channelOffset + seg.channelWidth) + 0.06f;
        w.addProp({{xA, yBot, static_cast<float>(alongCoord) - 0.10f},
                   {xB, yTop, static_cast<float>(alongCoord) + 1.10f}},
                  BlockType::Grate, true, false, true, seg.regX, seg.regZ);
    }
}

void populateSewerTunnel(WorldGrid& w, const SewerSegment& seg,
                         std::vector<PointLight3D>& lights,
                         std::vector<LootSurface>& lootSurfaces,
                         std::vector<MossPatchPlacement>& mossPatches,
                         std::vector<RatBurrowPlacement>& ratBurrows,
                         const Vec3& spawnPos,
                         const GameSettings& settings,
                         const std::set<std::pair<int, int>>& protectedFloorCells,
                         Rng& rng) {
    int minX, maxX, minZ, maxZ;
    sewerBounds(seg, minX, maxX, minZ, maxZ);
    float floorY = static_cast<float>(SEWER_FLOOR_Y);
    float ceilY = floorY + static_cast<float>(seg.height);

    // 1. Flowing murky wastewater slab inside the 1m-deep drainage channel (non-collidable so player can wade!)
    {
        float waterBot = floorY - 1.0f;
        float waterTop = floorY - 0.68f;
        if (seg.alongX) {
            float cz0 = static_cast<float>(minZ + seg.channelOffset);
            float cz1 = static_cast<float>(minZ + seg.channelOffset + seg.channelWidth);
            int runStart = minX;
            for (int x = minX; x <= maxX + 1; ++x) {
                bool blocked = (x > maxX);
                if (!blocked) {
                    for (int cz = minZ + seg.channelOffset; cz < minZ + seg.channelOffset + seg.channelWidth; ++cz) {
                        if (protectedFloorCells.count({x, cz}) > 0) { blocked = true; break; }
                    }
                }
                if (blocked) {
                    if (x > runStart) {
                        w.addProp({{static_cast<float>(runStart), waterBot, cz0 + 0.01f},
                                   {static_cast<float>(x), waterTop, cz1 - 0.01f}},
                                  BlockType::SewerWater, false, false, false, seg.regX, seg.regZ);
                    }
                    runStart = x + 1;
                }
            }
        } else {
            float cx0 = static_cast<float>(minX + seg.channelOffset);
            float cx1 = static_cast<float>(minX + seg.channelOffset + seg.channelWidth);
            int runStart = minZ;
            for (int z = minZ; z <= maxZ + 1; ++z) {
                bool blocked = (z > maxZ);
                if (!blocked) {
                    for (int cx = minX + seg.channelOffset; cx < minX + seg.channelOffset + seg.channelWidth; ++cx) {
                        if (protectedFloorCells.count({cx, z}) > 0) { blocked = true; break; }
                    }
                }
                if (blocked) {
                    if (z > runStart) {
                        w.addProp({{cx0 + 0.01f, waterBot, static_cast<float>(runStart)},
                                   {cx1 - 0.01f, waterTop, static_cast<float>(z)}},
                                  BlockType::SewerWater, false, false, false, seg.regX, seg.regZ);
                    }
                    runStart = z + 1;
                }
            }
        }
    }

    // 2. Overhead rusty drainage pipes, caged sewer lamps, grates, footbridges, crates, moss & wall burrows
    float pipeY0 = ceilY - 0.24f;
    float pipeY1 = ceilY - 0.07f;
    if (seg.alongX) {
        float xA = static_cast<float>(minX) + 0.3f;
        float xB = static_cast<float>(maxX + 1) - 0.3f;
        if (xB > xA + 1.0f) {
            w.addProp({{xA, pipeY0, static_cast<float>(minZ) + 0.03f},
                       {xB, pipeY1, static_cast<float>(minZ) + 0.19f}},
                      BlockType::RustPlate, false, false, true, seg.regX, seg.regZ);
            w.addProp({{xA, pipeY0, static_cast<float>(maxZ + 1) - 0.19f},
                       {xB, pipeY1, static_cast<float>(maxZ + 1) - 0.03f}},
                      BlockType::RustPlate, false, false, true, seg.regX, seg.regZ);
            float ribThick = (seg.height >= 3) ? 0.22f : 0.10f;
            for (int x = minX + 4; x <= maxX - 3; x += 7) {
                w.addProp({{static_cast<float>(x) + 0.35f, ceilY - ribThick, static_cast<float>(minZ)},
                           {static_cast<float>(x) + 0.65f, ceilY, static_cast<float>(maxZ + 1)}},
                          BlockType::DarkSteel, false, false, true, seg.regX, seg.regZ);
            }
        }
        int lampStep = rng.rangeInt(11, 15);
        bool side = rng.chance(0.5f);
        for (int x = minX + 3; x <= maxX - 3; x += lampStep) {
            float wz = side ? static_cast<float>(minZ) : static_cast<float>(maxZ + 1);
            int nz = side ? 1 : -1;
            placeSewerWallLamp(w, lights, x + 0.5f, wz, 0, nz, seg.height, seg.regX, seg.regZ);
            if (rng.chance(0.45f)) side = !side;
        }
        for (int x = minX + 5; x <= maxX - 4; x += rng.rangeInt(9, 13)) {
            bool onNorth = (seg.width < 4) ? (seg.channelOffset == 0) : rng.chance(0.5f);
            int wallCheckZ = onNorth ? (minZ - 1) : (maxZ + 1);
            if (w.getBlock(x, SEWER_FLOOR_Y, wallCheckZ) == BlockType::Air) continue;
            float wz = onNorth ? static_cast<float>(minZ) : static_cast<float>(maxZ + 1);
            float zOut = wz + (onNorth ? 0.06f : -0.06f);
            w.addProp({{x + 0.15f, floorY + 0.12f, std::min(wz, zOut)},
                       {x + 0.85f, floorY + 0.78f, std::max(wz, zOut)}},
                      BlockType::Grate, false, false, true, seg.regX, seg.regZ);
        }
        if (seg.width >= 4) {
            for (int x = minX + 10; x <= maxX - 8; x += 16) {
                placeSewerBridgeAt(w, seg, x);
            }
        }
        int dryNorthW = seg.channelOffset;
        int drySouthW = seg.width - (seg.channelOffset + seg.channelWidth);
        if (dryNorthW >= 2 || drySouthW >= 2) {
            for (int x = minX + 6; x <= maxX - 6; x += rng.rangeInt(12, 18)) {
                bool useNorth = (dryNorthW >= 2) && (drySouthW < 2 || rng.chance(0.5f));
                int wallCheckZ = useNorth ? (minZ - 1) : (maxZ + 1);
                if (w.getBlock(x, SEWER_FLOOR_Y, wallCheckZ) == BlockType::Air) continue;
                float wz = useNorth ? static_cast<float>(minZ) : static_cast<float>(maxZ + 1);
                float nz = useNorth ? 1.0f : -1.0f;
                float depth = 0.64f, cw = 0.74f, ch = 0.68f;
                AABB box{{x + 0.5f - cw * 0.5f, floorY, std::min(wz + nz * 0.03f, wz + nz * (0.03f + depth))},
                         {x + 0.5f + cw * 0.5f, floorY + ch, std::max(wz + nz * 0.03f, wz + nz * (0.03f + depth))}};
                bool overlaps = false;
                for (const auto& pc : w.propColliders()) {
                    if (box.intersects(pc)) { overlaps = true; break; }
                }
                if (!overlaps) {
                    w.addProp(box, BlockType::HazardStripe, true, false, true, seg.regX, seg.regZ);
                    lootSurfaces.push_back({
                        LootSource::Crate,
                        {{box.min.x + 0.05f, box.max.y, box.min.z + 0.05f},
                         {box.max.x - 0.05f, ceilY - 0.12f, box.max.z - 0.05f}},
                        false, {}, seg.regX, seg.regZ
                    });
                }
            }
        }
        float mossSpawnChance = settings.sewerMossSpawnChance;
        if (mossSpawnChance > 0.0001f) {
            for (int x = minX + 3; x <= maxX - 3; x += 6) {
                if (!rng.chance(mossSpawnChance)) continue;
                bool preferNorth = (seg.width < 4) ? (seg.channelOffset != 0) : rng.chance(0.5f);
                int wallZ = preferNorth ? (minZ - 1) : (maxZ + 1);
                int airZ  = preferNorth ? minZ : maxZ;
                if (w.getBlock(x, SEWER_FLOOR_Y + 1, wallZ) == BlockType::Air) continue;
                if (w.getBlock(x, SEWER_FLOOR_Y + 1, airZ) != BlockType::Air) continue;

                float wz = preferNorth ? static_cast<float>(minZ) : static_cast<float>(maxZ + 1);
                int nz = preferNorth ? 1 : -1;
                float py = floorY + 1.12f + (rng.nextFloat() - 0.5f) * 0.24f;
                Vec3 cPos{x + 0.5f, py, wz + nz * 0.015f};

                AABB checkBox{{cPos.x - 0.40f, cPos.y - 0.40f, cPos.z - 0.18f},
                              {cPos.x + 0.40f, cPos.y + 0.40f, cPos.z + 0.18f}};
                bool hitProp = false;
                for (const auto& p : w.props()) {
                    if (checkBox.intersects(p.box)) { hitProp = true; break; }
                }
                if (!hitProp) {
                    uint64_t mSeed = (static_cast<uint64_t>(rng.nextU32()) << 32) | static_cast<uint64_t>(rng.nextU32());
                    mossPatches.push_back({cPos, 0, nz, 0.64f, 0.64f, mSeed, seg.regX, seg.regZ});
                }
            }
        }
        if (settings.ratBurrowSpawnChance > 0.0001f) {
            for (int x = minX + 5; x <= maxX - 5; x += 11) {
                if (!rng.chance(settings.ratBurrowSpawnChance)) continue;
                bool preferNorth = (seg.width < 4) ? (seg.channelOffset != 0) : rng.chance(0.5f);
                float wz = preferNorth ? static_cast<float>(minZ) : static_cast<float>(maxZ + 1);
                int nz = preferNorth ? 1 : -1;
                placeRatBurrow(w, ratBurrows, x + 0.5f, wz, 0, nz, floorY, seg.regX, seg.regZ, spawnPos, rng);
            }
        }
    } else {
        float zA = static_cast<float>(minZ) + 0.3f;
        float zB = static_cast<float>(maxZ + 1) - 0.3f;
        if (zB > zA + 1.0f) {
            w.addProp({{static_cast<float>(minX) + 0.03f, pipeY0, zA},
                       {static_cast<float>(minX) + 0.19f, pipeY1, zB}},
                      BlockType::RustPlate, false, false, true, seg.regX, seg.regZ);
            w.addProp({{static_cast<float>(maxX + 1) - 0.19f, pipeY0, zA},
                       {static_cast<float>(maxX + 1) - 0.03f, pipeY1, zB}},
                      BlockType::RustPlate, false, false, true, seg.regX, seg.regZ);
            float ribThick = (seg.height >= 3) ? 0.22f : 0.10f;
            for (int z = minZ + 4; z <= maxZ - 3; z += 7) {
                w.addProp({{static_cast<float>(minX), ceilY - ribThick, static_cast<float>(z) + 0.35f},
                           {static_cast<float>(maxX + 1), ceilY, static_cast<float>(z) + 0.65f}},
                          BlockType::DarkSteel, false, false, true, seg.regX, seg.regZ);
            }
        }
        int lampStep = rng.rangeInt(11, 15);
        bool side = rng.chance(0.5f);
        for (int z = minZ + 3; z <= maxZ - 3; z += lampStep) {
            float wx = side ? static_cast<float>(minX) : static_cast<float>(maxX + 1);
            int nx = side ? 1 : -1;
            placeSewerWallLamp(w, lights, wx, z + 0.5f, nx, 0, seg.height, seg.regX, seg.regZ);
            if (rng.chance(0.45f)) side = !side;
        }
        for (int z = minZ + 5; z <= maxZ - 4; z += rng.rangeInt(9, 13)) {
            bool onWest = (seg.width < 4) ? (seg.channelOffset == 0) : rng.chance(0.5f);
            int wallCheckX = onWest ? (minX - 1) : (maxX + 1);
            if (w.getBlock(wallCheckX, SEWER_FLOOR_Y, z) == BlockType::Air) continue;
            float wx = onWest ? static_cast<float>(minX) : static_cast<float>(maxX + 1);
            float xOut = wx + (onWest ? 0.06f : -0.06f);
            w.addProp({{std::min(wx, xOut), floorY + 0.12f, z + 0.15f},
                       {std::max(wx, xOut), floorY + 0.78f, z + 0.85f}},
                      BlockType::Grate, false, false, true, seg.regX, seg.regZ);
        }
        if (seg.width >= 4) {
            for (int z = minZ + 10; z <= maxZ - 8; z += 16) {
                placeSewerBridgeAt(w, seg, z);
            }
        }
        int dryWestW = seg.channelOffset;
        int dryEastW = seg.width - (seg.channelOffset + seg.channelWidth);
        if (dryWestW >= 2 || dryEastW >= 2) {
            for (int z = minZ + 6; z <= maxZ - 6; z += rng.rangeInt(12, 18)) {
                bool useWest = (dryWestW >= 2) && (dryEastW < 2 || rng.chance(0.5f));
                int wallCheckX = useWest ? (minX - 1) : (maxX + 1);
                if (w.getBlock(wallCheckX, SEWER_FLOOR_Y, z) == BlockType::Air) continue;
                float wx = useWest ? static_cast<float>(minX) : static_cast<float>(maxX + 1);
                float nx = useWest ? 1.0f : -1.0f;
                float depth = 0.64f, cw = 0.74f, ch = 0.68f;
                AABB box{{std::min(wx + nx * 0.03f, wx + nx * (0.03f + depth)), floorY, z + 0.5f - cw * 0.5f},
                         {std::max(wx + nx * 0.03f, wx + nx * (0.03f + depth)), floorY + ch, z + 0.5f + cw * 0.5f}};
                bool overlaps = false;
                for (const auto& pc : w.propColliders()) {
                    if (box.intersects(pc)) { overlaps = true; break; }
                }
                if (!overlaps) {
                    w.addProp(box, BlockType::HazardStripe, true, false, true, seg.regX, seg.regZ);
                    lootSurfaces.push_back({
                        LootSource::Crate,
                        {{box.min.x + 0.05f, box.max.y, box.min.z + 0.05f},
                         {box.max.x - 0.05f, ceilY - 0.12f, box.max.z - 0.05f}},
                        false, {}, seg.regX, seg.regZ
                    });
                }
            }
        }
        float mossSpawnChance = settings.sewerMossSpawnChance;
        if (mossSpawnChance > 0.0001f) {
            for (int z = minZ + 3; z <= maxZ - 3; z += 6) {
                if (!rng.chance(mossSpawnChance)) continue;
                bool preferWest = (seg.width < 4) ? (seg.channelOffset != 0) : rng.chance(0.5f);
                int wallX = preferWest ? (minX - 1) : (maxX + 1);
                int airX  = preferWest ? minX : maxX;
                if (w.getBlock(wallX, SEWER_FLOOR_Y + 1, z) == BlockType::Air) continue;
                if (w.getBlock(airX, SEWER_FLOOR_Y + 1, z) != BlockType::Air) continue;

                float wx = preferWest ? static_cast<float>(minX) : static_cast<float>(maxX + 1);
                int nx = preferWest ? 1 : -1;
                float py = floorY + 1.12f + (rng.nextFloat() - 0.5f) * 0.24f;
                Vec3 cPos{wx + nx * 0.015f, py, z + 0.5f};

                AABB checkBox{{cPos.x - 0.18f, cPos.y - 0.40f, cPos.z - 0.40f},
                              {cPos.x + 0.18f, cPos.y + 0.40f, cPos.z + 0.40f}};
                bool hitProp = false;
                for (const auto& p : w.props()) {
                    if (checkBox.intersects(p.box)) { hitProp = true; break; }
                }
                if (!hitProp) {
                    uint64_t mSeed = (static_cast<uint64_t>(rng.nextU32()) << 32) | static_cast<uint64_t>(rng.nextU32());
                    mossPatches.push_back({cPos, nx, 0, 0.64f, 0.64f, mSeed, seg.regX, seg.regZ});
                }
            }
        }
        if (settings.ratBurrowSpawnChance > 0.0001f) {
            for (int z = minZ + 5; z <= maxZ - 5; z += 11) {
                if (!rng.chance(settings.ratBurrowSpawnChance)) continue;
                bool preferWest = (seg.width < 4) ? (seg.channelOffset != 0) : rng.chance(0.5f);
                float wx = preferWest ? static_cast<float>(minX) : static_cast<float>(maxX + 1);
                int nx = preferWest ? 1 : -1;
                placeRatBurrow(w, ratBurrows, wx, z + 0.5f, nx, 0, floorY, seg.regX, seg.regZ, spawnPos, rng);
            }
        }
    }
}

void buildLadderProps(WorldGrid& w, int hx, int hz, int backNormalX, int backNormalZ, int regX, int regZ) {
    float yBot = static_cast<float>(SEWER_FLOOR_Y);
    float yTop = static_cast<float>(FLOOR_Y) - 0.02f;
    float railT = 0.045f;
    float rungT = 0.032f;

    if (backNormalX != 0) {
        float wallX = (backNormalX < 0) ? static_cast<float>(hx + 1) : static_cast<float>(hx);
        float rx0 = wallX + backNormalX * 0.03f;
        float rx1 = wallX + backNormalX * (0.03f + railT);
        float xMin = std::min(rx0, rx1), xMax = std::max(rx0, rx1);
        w.addProp({{xMin, yBot, hz + 0.18f}, {xMax, yTop, hz + 0.18f + railT}}, BlockType::DarkSteel, false, false, true, regX, regZ);
        w.addProp({{xMin, yBot, hz + 0.82f - railT}, {xMax, yTop, hz + 0.82f}}, BlockType::DarkSteel, false, false, true, regX, regZ);
        for (float ry = yBot + 0.24f; ry <= yTop - 0.12f; ry += 0.34f) {
            w.addProp({{xMin, ry, hz + 0.20f}, {xMax, ry + rungT, hz + 0.80f}}, BlockType::RustPlate, false, false, true, regX, regZ);
        }
    } else {
        float wallZ = (backNormalZ < 0) ? static_cast<float>(hz + 1) : static_cast<float>(hz);
        float rz0 = wallZ + backNormalZ * 0.03f;
        float rz1 = wallZ + backNormalZ * (0.03f + railT);
        float zMin = std::min(rz0, rz1), zMax = std::max(rz0, rz1);
        w.addProp({{hx + 0.18f, yBot, zMin}, {hx + 0.18f + railT, yTop, zMax}}, BlockType::DarkSteel, false, false, true, regX, regZ);
        w.addProp({{hx + 0.82f - railT, yBot, zMin}, {hx + 0.82f, yTop, zMax}}, BlockType::DarkSteel, false, false, true, regX, regZ);
        for (float ry = yBot + 0.24f; ry <= yTop - 0.12f; ry += 0.34f) {
            w.addProp({{hx + 0.20f, ry, zMin}, {hx + 0.80f, ry + rungT, zMax}}, BlockType::RustPlate, false, false, true, regX, regZ);
        }
    }
}

} // namespace mega::gen_detail
