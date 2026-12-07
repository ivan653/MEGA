#include "world/gen/DowntownInternal.hpp"
#include <algorithm>
#include <cmath>

namespace mega::downtown {

void placeDowntownLamp(MegaResult& state, float x, float z, float height,
                       float armDirX, float armDirZ, bool isCourtyard,
                       uint64_t lampHash, int regX, int regZ,
                       const GameSettings& settings) {
    WorldGrid& w = state.world;
    const float baseY = 1.0f;
    const float topY = baseY + height;

    // Base plinth
    w.addProp({{x - 0.24f, baseY, z - 0.24f}, {x + 0.24f, baseY + 0.55f, z + 0.24f}},
              BlockType::DarkSteel, true, false, false, regX, regZ);

    // Tall vertical pole
    const float poleR = isCourtyard ? 0.08f : 0.11f;
    w.addProp({{x - poleR, baseY + 0.55f, z - poleR}, {x + poleR, topY, z + poleR}},
              BlockType::DarkSteel, true, false, false, regX, regZ);

    // Overhanging arm toward road / path
    const float armLen = isCourtyard ? 0.9f : 2.1f;
    float headX = x + armDirX * armLen;
    float headZ = z + armDirZ * armLen;
    float ax0 = std::min(x, headX) - 0.07f;
    float ax1 = std::max(x, headX) + 0.07f;
    float az0 = std::min(z, headZ) - 0.07f;
    float az1 = std::max(z, headZ) + 0.07f;
    w.addProp({{ax0, topY - 0.16f, az0}, {ax1, topY, az1}},
              BlockType::DarkSteel, false, false, false, regX, regZ);

    // Fixture housing + glowing blue-white diffuser
    w.addProp({{headX - 0.28f, topY - 0.24f, headZ - 0.28f},
               {headX + 0.28f, topY - 0.06f, headZ + 0.28f}},
              BlockType::DarkSteel, false, false, false, regX, regZ);
    w.addProp({{headX - 0.24f, topY - 0.30f, headZ - 0.24f},
               {headX + 0.24f, topY - 0.22f, headZ + 0.24f}},
              BlockType::ReactorGlow, false, true, false, regX, regZ);

    // Deterministic 1/20 flicker (using settings.streetLampFlickerChance)
    double roll = static_cast<double>(lampHash % 10000ULL) / 10000.0;
    bool flickers = roll < static_cast<double>(settings.streetLampFlickerChance);

    PointLight3D pl;
    pl.pos = {headX, topY - 0.65f, headZ};
    pl.color = {settings.streetLampColorR, settings.streetLampColorG, settings.streetLampColorB};
    pl.radius = isCourtyard ? settings.courtyardLampRadius : settings.streetLampRadius;
    pl.intensity = isCourtyard ? settings.courtyardLampIntensity : settings.streetLampIntensity;
    pl.flickers = flickers;
    pl.downSpot = true;
    pl.flickerPhase = static_cast<float>((lampHash >> 16) % 628ULL) * 0.01f;
    pl.regX = regX;
    pl.regZ = regZ;
    state.pointLights.push_back(pl);

    state.downtownStreetLampsCreated++;
    if (flickers) state.downtownFlickerLampsCreated++;
}

// Enterable hexagonal trade kiosk on sidewalk (empty interior placeholder)
void placeHexagonalKiosk(WorldGrid& w, float cx, float cz, int doorSide, int regX, int regZ) {
    const float y0 = 1.0f;
    const float wallH = 2.75f;
    const float roofY = y0 + wallH;
    const float r = 1.95f;
    const float t = 0.14f;

    // Subtle floor pad
    w.addProp({{cx - r, y0, cz - r * 0.88f}, {cx + r, y0 + 0.08f, cz + r * 0.88f}},
              BlockType::Concrete, true, false, false, regX, regZ);

    // 6-sided hexagonal perimeter approximated cleanly with 6 wall panels:
    // Front (+Z), Back (-Z), and 4 chamfered side facets (NE, SE, NW, SW)
    // Side 0 = +Z (doorSide == 0 leaves 1.2m open doorway), Side 1 = -Z, etc.
    auto addWallOrDoor = [&](float x0, float z0, float x1, float z1, bool isDoorSide, bool hasWindow) {
        if (isDoorSide) {
            // Left & right jambs + top lintel so player can walk inside (1.3m opening)
            float midX = 0.5f * (x0 + x1);
            float midZ = 0.5f * (z0 + z1);
            bool horiz = (std::abs(x1 - x0) > std::abs(z1 - z0));
            if (horiz) {
                float halfOpen = 0.65f;
                if (midX - halfOpen > x0 + 0.05f) {
                    w.addProp({{x0, y0, z0}, {midX - halfOpen, roofY, z1}},
                              BlockType::RustPlate, true, false, false, regX, regZ);
                }
                if (x1 > midX + halfOpen + 0.05f) {
                    w.addProp({{midX + halfOpen, y0, z0}, {x1, roofY, z1}},
                              BlockType::RustPlate, true, false, false, regX, regZ);
                }
                w.addProp({{midX - halfOpen, y0 + 2.20f, z0}, {midX + halfOpen, roofY, z1}},
                          BlockType::RustPlate, true, false, false, regX, regZ);
            } else {
                float halfOpen = 0.65f;
                if (midZ - halfOpen > z0 + 0.05f) {
                    w.addProp({{x0, y0, z0}, {x1, roofY, midZ - halfOpen}},
                              BlockType::RustPlate, true, false, false, regX, regZ);
                }
                if (z1 > midZ + halfOpen + 0.05f) {
                    w.addProp({{x0, y0, midZ + halfOpen}, {x1, roofY, z1}},
                              BlockType::RustPlate, true, false, false, regX, regZ);
                }
                w.addProp({{x0, y0 + 2.20f, midZ - halfOpen}, {x1, roofY, midZ + halfOpen}},
                          BlockType::RustPlate, true, false, false, regX, regZ);
            }
            return;
        }
        if (hasWindow) {
            // Lower counter wall + translucent glass trade window + upper fascia
            w.addProp({{x0, y0, z0}, {x1, y0 + 1.10f, z1}},
                      BlockType::RustPlate, true, false, false, regX, regZ);
            w.addProp({{x0, y0 + 1.10f, z0}, {x1, y0 + 2.25f, z1}},
                      BlockType::Glass, true, false, false, regX, regZ);
            w.addProp({{x0, y0 + 2.25f, z0}, {x1, roofY, z1}},
                      BlockType::RustPlate, true, false, false, regX, regZ);
        } else {
            w.addProp({{x0, y0, z0}, {x1, roofY, z1}},
                      BlockType::RustPlate, true, false, false, regX, regZ);
        }
    };

    // Front (+Z) & Back (-Z) flat hex faces (width = 2.2m)
    const float flatHalf = 1.10f;
    addWallOrDoor(cx - flatHalf, cz + r - t, cx + flatHalf, cz + r, (doorSide == 0), true);
    addWallOrDoor(cx - flatHalf, cz - r, cx + flatHalf, cz - r + t, (doorSide == 1), true);

    // 4 stepped chamfered hex side facets (left/right corners + outer side walls)
    // Left (-X) outer facet & 2 corner chamfers
    addWallOrDoor(cx - r, cz - 0.95f, cx - r + t, cz + 0.95f, (doorSide == 2), true);
    addWallOrDoor(cx + r - t, cz - 0.95f, cx + r, cz + 0.95f, (doorSide == 3), true);

    // 4 corner bevel pillars to complete the hexagonal silhouette cleanly
    float corners[4][2] = {
        {cx - 1.52f, cz + 1.42f},
        {cx + 1.52f, cz + 1.42f},
        {cx - 1.52f, cz - 1.42f},
        {cx + 1.52f, cz - 1.42f}
    };
    for (const auto& c : corners) {
        w.addProp({{c[0] - 0.42f, y0, c[1] - 0.42f}, {c[0] + 0.42f, roofY, c[1] + 0.42f}},
                  BlockType::DarkSteel, true, false, false, regX, regZ);
    }

    // Overhanging hexagonal-tiered roof cap
    w.addProp({{cx - r - 0.18f, roofY, cz - r - 0.18f},
               {cx + r + 0.18f, roofY + 0.22f, cz + r + 0.18f}},
              BlockType::DarkSteel, true, false, false, regX, regZ);
    w.addProp({{cx - 1.25f, roofY + 0.22f, cz - 1.25f},
               {cx + 1.25f, roofY + 0.42f, cz + 1.25f}},
              BlockType::RustPlate, true, false, false, regX, regZ);
}

void placeBulletinBoard(WorldGrid& w, float cx, float cz, bool alongX, int regX, int regZ) {
    const float y0 = 1.0f;
    if (alongX) {
        // Two steel posts
        w.addProp({{cx - 1.05f, y0, cz - 0.06f}, {cx - 0.93f, y0 + 2.25f, cz + 0.06f}},
                  BlockType::DarkSteel, true, false, false, regX, regZ);
        w.addProp({{cx + 0.93f, y0, cz - 0.06f}, {cx + 1.05f, y0 + 2.25f, cz + 0.06f}},
                  BlockType::DarkSteel, true, false, false, regX, regZ);
        // Display board panel
        w.addProp({{cx - 0.96f, y0 + 0.85f, cz - 0.05f}, {cx + 0.96f, y0 + 2.15f, cz + 0.05f}},
                  BlockType::HazardStripe, true, false, false, regX, regZ);
        // Canopy strip
        w.addProp({{cx - 1.12f, y0 + 2.22f, cz - 0.22f}, {cx + 1.12f, y0 + 2.34f, cz + 0.22f}},
                  BlockType::DarkSteel, false, false, false, regX, regZ);
    } else {
        w.addProp({{cx - 0.06f, y0, cz - 1.05f}, {cx + 0.06f, y0 + 2.25f, cz - 0.93f}},
                  BlockType::DarkSteel, true, false, false, regX, regZ);
        w.addProp({{cx - 0.06f, y0, cz + 0.93f}, {cx + 0.06f, y0 + 2.25f, cz + 1.05f}},
                  BlockType::DarkSteel, true, false, false, regX, regZ);
        w.addProp({{cx - 0.05f, y0 + 0.85f, cz - 0.96f}, {cx + 0.05f, y0 + 2.15f, cz + 0.96f}},
                  BlockType::HazardStripe, true, false, false, regX, regZ);
        w.addProp({{cx - 0.22f, y0 + 2.22f, cz - 1.12f}, {cx + 0.22f, y0 + 2.34f, cz + 1.12f}},
                  BlockType::DarkSteel, false, false, false, regX, regZ);
    }
}

void placeTrashCan(WorldGrid& w, float cx, float cz, int regX, int regZ) {
    const float y0 = 1.0f;
    w.addProp({{cx - 0.26f, y0, cz - 0.26f}, {cx + 0.26f, y0 + 0.82f, cz + 0.26f}},
              BlockType::Grate, true, false, false, regX, regZ);
    w.addProp({{cx - 0.29f, y0 + 0.78f, cz - 0.29f}, {cx + 0.29f, y0 + 0.88f, cz + 0.29f}},
              BlockType::DarkSteel, true, false, false, regX, regZ);
}

void placeBench(WorldGrid& w, float cx, float cz, bool alongX, int regX, int regZ) {
    const float y0 = 1.0f;
    if (alongX) {
        // Legs
        w.addProp({{cx - 0.85f, y0, cz - 0.24f}, {cx - 0.72f, y0 + 0.44f, cz + 0.24f}},
                  BlockType::DarkSteel, true, false, false, regX, regZ);
        w.addProp({{cx + 0.72f, y0, cz - 0.24f}, {cx + 0.85f, y0 + 0.44f, cz + 0.24f}},
                  BlockType::DarkSteel, true, false, false, regX, regZ);
        // Seat & backrest
        w.addProp({{cx - 0.95f, y0 + 0.44f, cz - 0.26f}, {cx + 0.95f, y0 + 0.52f, cz + 0.26f}},
                  BlockType::HazardStripe, true, false, false, regX, regZ);
        w.addProp({{cx - 0.95f, y0 + 0.54f, cz - 0.28f}, {cx + 0.95f, y0 + 0.94f, cz - 0.20f}},
                  BlockType::HazardStripe, true, false, false, regX, regZ);
    } else {
        w.addProp({{cx - 0.24f, y0, cz - 0.85f}, {cx + 0.24f, y0 + 0.44f, cz - 0.72f}},
                  BlockType::DarkSteel, true, false, false, regX, regZ);
        w.addProp({{cx - 0.24f, y0, cz + 0.72f}, {cx + 0.24f, y0 + 0.44f, cz + 0.85f}},
                  BlockType::DarkSteel, true, false, false, regX, regZ);
        w.addProp({{cx - 0.26f, y0 + 0.44f, cz - 0.95f}, {cx + 0.26f, y0 + 0.52f, cz + 0.95f}},
                  BlockType::HazardStripe, true, false, false, regX, regZ);
        w.addProp({{cx - 0.28f, y0 + 0.54f, cz - 0.95f}, {cx - 0.20f, y0 + 0.94f, cz + 0.95f}},
                  BlockType::HazardStripe, true, false, false, regX, regZ);
    }
}

// Bare leafless tree for residential courtyards
void placeLeaflessTree(WorldGrid& w, float cx, float cz, uint64_t treeSeed, int regX, int regZ) {
    Rng rng(treeSeed);
    auto randRange = [&](float a, float b) { return a + (b - a) * rng.nextFloat(); };
    const float y0 = 1.0f;
    const float trunkH = randRange(3.8f, 6.4f);

    // Root planter / dirt curb
    w.addProp({{cx - 0.75f, y0, cz - 0.75f}, {cx + 0.75f, y0 + 0.16f, cz + 0.75f}},
              BlockType::Concrete, true, false, false, regX, regZ);

    // Lower & upper bare trunk segments
    w.addProp({{cx - 0.24f, y0, cz - 0.24f}, {cx + 0.24f, y0 + trunkH * 0.55f, cz + 0.24f}},
              BlockType::RustPlate, true, false, false, regX, regZ);
    w.addProp({{cx - 0.17f, y0 + trunkH * 0.52f, cz - 0.17f}, {cx + 0.17f, y0 + trunkH, cz + 0.17f}},
              BlockType::RustPlate, true, false, false, regX, regZ);

    // 4-6 bare stepped branches (no foliage)
    int branches = rng.rangeInt(4, 6);
    for (int i = 0; i < branches; ++i) {
        float ang = (static_cast<float>(i) / static_cast<float>(branches)) * 6.28318f + randRange(-0.35f, 0.35f);
        float startY = y0 + trunkH * randRange(0.55f, 0.92f);
        float reach = randRange(1.3f, 2.5f);
        float rise = randRange(0.8f, 1.9f);
        float dx = std::cos(ang);
        float dz = std::sin(ang);

        // Two stepped bare limb segments
        float midX = cx + dx * reach * 0.5f;
        float midZ = cz + dz * reach * 0.5f;
        float midY = startY + rise * 0.45f;
        w.addProp({{std::min(cx, midX) - 0.08f, startY - 0.06f, std::min(cz, midZ) - 0.08f},
                   {std::max(cx, midX) + 0.08f, midY + 0.08f, std::max(cz, midZ) + 0.08f}},
                  BlockType::RustPlate, false, false, false, regX, regZ);

        float tipX = cx + dx * reach;
        float tipZ = cz + dz * reach;
        float tipY = startY + rise;
        w.addProp({{std::min(midX, tipX) - 0.05f, midY - 0.04f, std::min(midZ, tipZ) - 0.05f},
                   {std::max(midX, tipX) + 0.05f, tipY + 0.06f, std::max(midZ, tipZ) + 0.05f}},
                  BlockType::RustPlate, false, false, false, regX, regZ);
    }
}

void placeRoadDetail(WorldGrid& w, float cx, float cz, bool alongX, int kind, int regX, int regZ) {
    const float y0 = 1.0f;
    if (kind == 0) {
        // Road lane marking dash (thin non-collidable strip)
        if (alongX) {
            w.addProp({{cx - 1.8f, y0, cz - 0.10f}, {cx + 1.8f, y0 + 0.02f, cz + 0.10f}},
                      BlockType::TechPanel, false, false, false, regX, regZ);
        } else {
            w.addProp({{cx - 0.10f, y0, cz - 1.8f}, {cx + 0.10f, y0 + 0.02f, cz + 1.8f}},
                      BlockType::TechPanel, false, false, false, regX, regZ);
        }
    } else if (kind == 1) {
        // Curb drainage grate (flush non-blocking decorative grate)
        w.addProp({{cx - 0.45f, y0, cz - 0.45f}, {cx + 0.45f, y0 + 0.03f, cz + 0.45f}},
                  BlockType::Grate, false, false, false, regX, regZ);
    } else {
        // Infrequent concrete traffic jersey barrier
        if (alongX) {
            w.addProp({{cx - 1.4f, y0, cz - 0.28f}, {cx + 1.4f, y0 + 0.85f, cz + 0.28f}},
                      BlockType::Concrete, true, false, false, regX, regZ);
        } else {
            w.addProp({{cx - 0.28f, y0, cz - 1.4f}, {cx + 0.28f, y0 + 0.85f, cz + 1.4f}},
                      BlockType::Concrete, true, false, false, regX, regZ);
        }
    }
}

void placeRoofDecorations(WorldGrid& w, const DowntownBlock& blk,
                          int rx0, int rx1, int rz0, int rz1,
                          uint64_t seed, int regX, int regZ) {
    const float roofY = static_cast<float>(blk.height + 1);
    const int step = 18;
    int gx0 = std::max(blk.x0 + 4, rx0);
    int gx1 = std::min(blk.x1 - 4, rx1);
    int gz0 = std::max(blk.z0 + 4, rz0);
    int gz1 = std::min(blk.z1 - 4, rz1);

    int startX = gx0 - WorldGrid::floorMod(gx0, step);
    int startZ = gz0 - WorldGrid::floorMod(gz0, step);

    for (int z = startZ; z < gz1; z += step) {
        if (z < gz0) continue;
        for (int x = startX; x < gx1; x += step) {
            if (x < gx0) continue;
            // Must sit on the building roof ring, not over the open courtyard
            if (blk.hasCourtyard &&
                x >= blk.courtyardX0 - 2 && x < blk.courtyardX1 + 2 &&
                z >= blk.courtyardZ0 - 2 && z < blk.courtyardZ1 + 2) {
                continue;
            }
            uint64_t h = mixHash(seed, x, z, 909);
            int roll = static_cast<int>(h % 10ULL);
            float fx = static_cast<float>(x) + 0.5f;
            float fz = static_cast<float>(z) + 0.5f;

            if (roll < 3) {
                // Tall rooftop radio/antenna mast with crossbars
                float mastH = 6.0f + static_cast<float>((h >> 8) % 9ULL);
                w.addProp({{fx - 0.35f, roofY, fz - 0.35f}, {fx + 0.35f, roofY + 0.55f, fz + 0.35f}},
                          BlockType::Concrete, true, false, false, regX, regZ);
                w.addProp({{fx - 0.08f, roofY + 0.55f, fz - 0.08f}, {fx + 0.08f, roofY + mastH, fz + 0.08f}},
                          BlockType::DarkSteel, true, false, false, regX, regZ);
                w.addProp({{fx - 1.35f, roofY + mastH * 0.65f, fz - 0.05f},
                           {fx + 1.35f, roofY + mastH * 0.65f + 0.10f, fz + 0.05f}},
                          BlockType::Grate, false, false, false, regX, regZ);
                w.addProp({{fx - 0.05f, roofY + mastH * 0.82f, fz - 0.95f},
                           {fx + 0.05f, roofY + mastH * 0.82f + 0.10f, fz + 0.95f}},
                          BlockType::Grate, false, false, false, regX, regZ);
            } else if (roll < 6) {
                // Rooftop HVAC / ventilation unit
                w.addProp({{fx - 1.4f, roofY, fz - 1.1f}, {fx + 1.4f, roofY + 1.45f, fz + 1.1f}},
                          BlockType::Grate, true, false, false, regX, regZ);
                w.addProp({{fx - 1.5f, roofY + 1.45f, fz - 1.2f}, {fx + 1.5f, roofY + 1.62f, fz + 1.2f}},
                          BlockType::DarkSteel, true, false, false, regX, regZ);
            } else if (roll == 6) {
                // Ventilation duct / chimney box
                w.addProp({{fx - 0.65f, roofY, fz - 0.65f}, {fx + 0.65f, roofY + 2.4f, fz + 0.65f}},
                          BlockType::Concrete, true, false, false, regX, regZ);
                w.addProp({{fx - 0.80f, roofY + 2.4f, fz - 0.80f}, {fx + 0.80f, roofY + 2.65f, fz + 0.80f}},
                          BlockType::DarkSteel, true, false, false, regX, regZ);
            }
        }
    }
}

} // namespace mega::downtown
