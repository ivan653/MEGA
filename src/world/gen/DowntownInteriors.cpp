#include "world/gen/DowntownInternal.hpp"
#include "world/gen/TileSetConfig.hpp"
#include <algorithm>
#include <cmath>

namespace mega::downtown {

namespace {

inline bool inReg(int x, int z, int rx0, int rx1, int rz0, int rz1) {
    return x >= rx0 && x < rx1 && z >= rz0 && z < rz1;
}

struct LocalRoomBuilder {
    MegaResult& state;
    int entryX = 0;
    int entryZ = 0;
    int fX = 0, fZ = 1;
    int rX = -1, rZ = 0;
    int rx0 = 0, rx1 = 0, rz0 = 0, rz1 = 0;
    int regX = 0, regZ = 0;

    void setVoxel(int fwd, int y, int right, BlockType bt, bool halfSlab = false) const {
        int wx = entryX + fX * fwd + rX * right;
        int wz = entryZ + fZ * fwd + rZ * right;
        if (!inReg(wx, wz, rx0, rx1, rz0, rz1)) return;
        state.world.setBlock(wx, y, wz, bt, halfSlab);
    }

    Vec3 toWorldPos(float fwd, float y, float right) const {
        float ox = static_cast<float>(entryX) + 0.5f;
        float oz = static_cast<float>(entryZ) + 0.5f;
        return {
            ox + static_cast<float>(fX) * fwd + static_cast<float>(rX) * right,
            y,
            oz + static_cast<float>(fZ) * fwd + static_cast<float>(rZ) * right
        };
    }

    void addProp(float f0, float y0, float r0, float f1, float y1, float r1,
                 BlockType mat, bool collidable = true, bool emissive = false,
                 bool stretchUV = false) const {
        Vec3 a = toWorldPos(f0, y0, r0);
        Vec3 b = toWorldPos(f1, y1, r1);
        AABB box{
            {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)},
            {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}
        };
        state.world.addProp(box, mat, collidable, emissive, stretchUV, regX, regZ);
    }

    void addWarmCeilingLamp(float fwd, float right, bool addLight) const {
        // Stem + socket + glowing incandescent bulb
        addProp(fwd - 0.04f, 4.72f, right - 0.04f, fwd + 0.04f, 5.00f, right + 0.04f,
                BlockType::DarkSteel, false, false, false);
        addProp(fwd - 0.14f, 4.52f, right - 0.14f, fwd + 0.14f, 4.74f, right + 0.14f,
                BlockType::WarmBulb, false, true, false);
        if (addLight) {
            PointLight3D pl;
            pl.pos = toWorldPos(fwd, 4.25f, right);
            pl.color = {1.00f, 0.84f, 0.54f}; // Warm tungsten incandescent light
            pl.radius = 15.0f;
            pl.intensity = 1.45f;
            pl.flickers = false;
            pl.regX = regX;
            pl.regZ = regZ;
            state.pointLights.push_back(pl);
        }
    }
};

// Carves the 14m wide x 16m deep x 4m tall interior shell (y=0 floor, y=1..4 air, y=5 ceiling)
void carveInteriorShell(const LocalRoomBuilder& rb, BlockType floorMat,
                        BlockType lowerWallMat, BlockType upperWallMat, BlockType ceilMat) {
    for (int fwd = 0; fwd <= 16; ++fwd) {
        for (int rt = -7; rt <= 7; ++rt) {
            rb.setVoxel(fwd, 0, rt, floorMat);
            rb.setVoxel(fwd, 5, rt, ceilMat);
            bool isFront = (fwd == 0);
            bool isShell = (fwd == 16 || rt == -7 || rt == 7);
            for (int y = 1; y <= 4; ++y) {
                BlockType wallMat = (y <= 2) ? lowerWallMat : upperWallMat;
                if (isFront) {
                    if (rt >= -1 && rt <= 0 && y <= 3) {
                        rb.setVoxel(fwd, y, rt, BlockType::Air); // Open 2x3m entrance
                    } else if (std::abs(rt) >= 2 && std::abs(rt) <= 6 && y >= 1 && y <= 3) {
                        rb.setVoxel(fwd, y, rt, BlockType::Glass); // Storefront window
                    } else {
                        rb.setVoxel(fwd, y, rt, wallMat);
                    }
                } else if (isShell) {
                    rb.setVoxel(fwd, y, rt, wallMat);
                } else {
                    rb.setVoxel(fwd, y, rt, BlockType::Air);
                }
            }
        }
    }
}

} // namespace

// Soviet Grocery Store ("Продуктовий магазин"):
// - Grey square floor tiles, white square wall tiles up to 2m, green paint above, white ceiling
// - Left: shelves (cans, grains, sugar/salt boxes), wooden counters with juice cones & PH-10C13U scale,
//         glass refrigerated display counters with meat, sausages & cheese
// - Right (opposite): bakery racks with batons, dark rye bread, cheese buns
// - Back wall: square clock; Ceiling: warm incandescent bulbs
void buildGroceryStore(MegaResult& state, int entryX, int entryZ, int inDirX, int inDirZ,
                       int rx0, int rx1, int rz0, int rz1, int regX, int regZ) {
    LocalRoomBuilder rb{state, entryX, entryZ, inDirX, inDirZ, -inDirZ, inDirX,
                        rx0, rx1, rz0, rz1, regX, regZ};

    const TileTypeDef* tileDef = state.activeTileSet ? state.activeTileSet->findTile("downtown_grocery") : nullptr;
    BlockType floorMat = BlockType::GreyTile;
    BlockType lowerWallMat = BlockType::WhiteTile;
    BlockType upperWallMat = BlockType::GreenPaint;
    BlockType ceilMat = BlockType::WhitePaint;
    if (tileDef && !tileDef->variants.empty()) {
        const auto& v = tileDef->variants.front();
        floorMat = v.floorBlock;
        lowerWallMat = v.trimBlock;
        upperWallMat = v.wallBlock;
        ceilMat = v.ceilingBlock;
    }

    // Always carve the clipped voxel shell across region boundaries
    carveInteriorShell(rb, floorMat, lowerWallMat, upperWallMat, ceilMat);

    // Only emit interior props & lights once (owned by the region containing room center)
    int cx = entryX + inDirX * 8;
    int cz = entryZ + inDirZ * 8;
    if (!inReg(cx, cz, rx0, rx1, rz0, rz1)) {
        if (tileDef) {
            applyTileEditsInRoomFrame(state, *tileDef, entryX, 1, entryZ, inDirX, inDirZ,
                                      rx0, rx1, rz0, rz1, regX, regZ);
        }
        return;
    }

    state.downtownShopsCreated++;

    // 1. Ceiling warm incandescent lamps (2x2 grid)
    rb.addWarmCeilingLamp(4.5f, -2.5f, true);
    rb.addWarmCeilingLamp(4.5f,  2.5f, false);
    rb.addWarmCeilingLamp(11.5f, -2.5f, false);
    rb.addWarmCeilingLamp(11.5f,  2.5f, true);

    // 2. Square wall clock on back wall (fwd = 15.42, centered)
    rb.addProp(15.38f, 3.05f, -0.35f, 15.48f, 3.75f, 0.35f,
               BlockType::WallClock, false, false, true);

    // 3. Left wall shelving units (rt = -6.45..-5.55, fwd = 2.0..14.0):
    //    cans, grains, sugar & salt boxes
    for (int s = 0; s < 3; ++s) {
        float f0 = 2.2f + s * 3.9f;
        float f1 = f0 + 3.5f;
        // Side uprights & back panel
        rb.addProp(f0, 1.0f, -6.45f, f0 + 0.12f, 3.15f, -5.65f, BlockType::WoodWarm);
        rb.addProp(f1 - 0.12f, 1.0f, -6.45f, f1, 3.15f, -5.65f, BlockType::WoodWarm);
        // Stocked goods backing (cans, grains, sugar/salt boxes)
        rb.addProp(f0 + 0.12f, 1.15f, -6.42f, f1 - 0.12f, 3.05f, -5.82f, BlockType::GroceryGoods);
        // 4 horizontal wooden shelves + 3D boxes/cans sitting in front
        for (int tier = 0; tier < 4; ++tier) {
            float sy = 1.15f + tier * 0.56f;
            rb.addProp(f0, sy, -6.45f, f1, sy + 0.06f, -5.60f, BlockType::WoodWarm);
            // Individual boxes of sugar/salt & cans on front lip
            for (int k = 0; k < 4; ++k) {
                float kf = f0 + 0.35f + k * 0.80f;
                BlockType itemMat = (tier == 0) ? BlockType::WhitePaint   // Sugar/salt boxes
                                  : (tier == 1) ? BlockType::HazardStripe // Grain bags
                                                : BlockType::RustPlate;   // Tin cans
                rb.addProp(kf, sy + 0.06f, -5.82f, kf + 0.32f, sy + 0.34f, -5.64f,
                           itemMat, false);
            }
        }
    }

    // 4. Left wooden counter (rt = -4.20..-3.25, fwd = 2.2..8.6) with juice cones & PH-10C13U scale
    rb.addProp(2.2f, 1.0f, -4.20f, 8.6f, 1.92f, -3.30f, BlockType::WoodWarm);
    rb.addProp(2.15f, 1.92f, -4.28f, 8.65f, 1.98f, -3.22f, BlockType::WoodWarm);

    // 4a. Juice cones (соки в конусах): 3 inverted glass cones on a steel stand
    rb.addProp(2.8f, 1.98f, -3.95f, 4.9f, 2.08f, -3.48f, BlockType::DarkSteel, false);
    const BlockType juiceColors[3] = {BlockType::RedLeather, BlockType::HazardStripe, BlockType::BakeryGoods};
    for (int j = 0; j < 3; ++j) {
        float jf = 3.20f + j * 0.65f;
        // Support stem + spigot
        rb.addProp(jf - 0.05f, 2.08f, -3.76f, jf + 0.05f, 2.26f, -3.66f, BlockType::DarkSteel, false);
        // Stepped inverted glass cone (narrow bottom, wide top) + colored juice core
        rb.addProp(jf - 0.11f, 2.26f, -3.82f, jf + 0.11f, 2.48f, -3.60f, BlockType::Glass, false);
        rb.addProp(jf - 0.06f, 2.28f, -3.77f, jf + 0.06f, 2.46f, -3.65f, juiceColors[j], false);
        rb.addProp(jf - 0.17f, 2.48f, -3.88f, jf + 0.17f, 2.74f, -3.54f, BlockType::Glass, false);
        rb.addProp(jf - 0.11f, 2.48f, -3.82f, jf + 0.11f, 2.66f, -3.60f, juiceColors[j], false);
        // Lid cap
        rb.addProp(jf - 0.18f, 2.74f, -3.89f, jf + 0.18f, 2.79f, -3.53f, BlockType::DarkSteel, false);
    }

    // 4b. Soviet mechanical dial scale РН-10Ц13У ("тюльпан") on counter at fwd = 6.4
    {
        float sf = 6.40f;
        // White enameled base
        rb.addProp(sf - 0.28f, 1.98f, -3.92f, sf + 0.28f, 2.16f, -3.52f, BlockType::WhitePaint, false);
        // Vertical dial housing + dial face
        rb.addProp(sf - 0.10f, 2.16f, -3.86f, sf + 0.10f, 2.52f, -3.58f, BlockType::WhitePaint, false);
        rb.addProp(sf - 0.18f, 2.42f, -3.90f, sf + 0.18f, 2.72f, -3.54f, BlockType::WallClock, false, false, true);
        // Two steel weighing pans on left & right of dial
        rb.addProp(sf - 0.42f, 2.18f, -3.86f, sf - 0.14f, 2.24f, -3.58f, BlockType::Grate, false);
        rb.addProp(sf + 0.14f, 2.18f, -3.86f, sf + 0.42f, 2.24f, -3.58f, BlockType::Grate, false);
    }

    // 5. Left glass refrigerated display counters (прилавки-холодильники зі склом, fwd = 9.0..14.4)
    //    with meat, sausages, and cheese inside
    rb.addProp(9.0f, 1.0f, -4.25f, 14.4f, 1.72f, -3.15f, BlockType::WhitePaint);
    // Stainless cold tray
    rb.addProp(9.1f, 1.72f, -4.15f, 14.3f, 1.78f, -3.25f, BlockType::Grate, false);
    // Meat cuts (fwd 9.4..10.8)
    for (int m = 0; m < 3; ++m) {
        float mf = 9.45f + m * 0.48f;
        rb.addProp(mf, 1.78f, -3.95f, mf + 0.34f, 1.96f, -3.45f, BlockType::RedLeather, false);
    }
    // Sausages (ковбаси, fwd 11.1..12.6)
    for (int s = 0; s < 4; ++s) {
        float sf = 11.15f + s * 0.36f;
        rb.addProp(sf, 1.78f, -4.02f, sf + 0.16f, 1.90f, -3.38f, BlockType::RustPlate, false);
    }
    // Cheese wheels & wedges (сир, fwd 12.9..14.1)
    for (int c = 0; c < 3; ++c) {
        float cf = 12.95f + c * 0.40f;
        rb.addProp(cf, 1.78f, -3.96f, cf + 0.30f, 1.98f, -3.44f, BlockType::HazardStripe, false);
    }
    // Translucent glass fridge display cover (front, top, ends)
    rb.addProp(9.0f, 1.72f, -3.22f, 14.4f, 2.28f, -3.14f, BlockType::Glass, true);
    rb.addProp(9.0f, 2.24f, -4.25f, 14.4f, 2.32f, -3.14f, BlockType::Glass, true);
    rb.addProp(9.0f, 1.72f, -4.25f, 9.08f, 2.28f, -3.14f, BlockType::Glass, false);
    rb.addProp(14.32f, 1.72f, -4.25f, 14.4f, 2.28f, -3.14f, BlockType::Glass, false);

    // 6. Opposite (right side) bakery racks (rt = +5.45..+6.45, fwd = 2.2..14.0):
    //    batons, dark rye bread, cheese buns
    for (int b = 0; b < 3; ++b) {
        float f0 = 2.2f + b * 3.9f;
        float f1 = f0 + 3.5f;
        rb.addProp(f0, 1.0f, 5.55f, f0 + 0.12f, 3.05f, 6.45f, BlockType::WoodWarm);
        rb.addProp(f1 - 0.12f, 1.0f, 5.55f, f1, 3.05f, 6.45f, BlockType::WoodWarm);
        rb.addProp(f0 + 0.12f, 1.15f, 5.82f, f1 - 0.12f, 2.95f, 6.42f, BlockType::BakeryGoods);
        for (int tier = 0; tier < 3; ++tier) {
            float sy = 1.25f + tier * 0.62f;
            rb.addProp(f0, sy, 5.50f, f1, sy + 0.06f, 6.45f, BlockType::WoodWarm);
            // 3D loaves/buns on trays: tier 0 = dark rye, tier 1 = batons, tier 2 = cheese buns
            BlockType breadMat = (tier == 0) ? BlockType::RustPlate
                               : (tier == 1) ? BlockType::BakeryGoods
                                             : BlockType::WhitePaint;
            for (int k = 0; k < 5; ++k) {
                float kf = f0 + 0.25f + k * 0.64f;
                rb.addProp(kf, sy + 0.06f, 5.56f, kf + 0.44f, sy + 0.22f, 5.86f, breadMat, false);
            }
        }
    }

    if (tileDef) {
        applyTileEditsInRoomFrame(state, *tileDef, entryX, 1, entryZ, inDirX, inDirZ,
                                  rx0, rx1, rz0, rz1, regX, regZ);
    }
}

// Soviet Cafe ("Кафе"):
// - 8 round tables (2 rows x 4) with salt shaker, napkins, round black ashtray
// - Metal-frame chairs with padded red leatherette (дермантин) seat & backrest
// - Walls: black & white mosaic lower half + white paint upper half; square clock + Lenin portrait
// - Right: long serving line with granite countertop, large thermos, cash register,
//          cakes & buns under glass dome, drinking glasses
// - Behind serving line: sideboard with dishware + menu board above
// - Ceiling: warm incandescent bulbs
void buildCafe(MegaResult& state, int entryX, int entryZ, int inDirX, int inDirZ,
               int rx0, int rx1, int rz0, int rz1, int regX, int regZ) {
    LocalRoomBuilder rb{state, entryX, entryZ, inDirX, inDirZ, -inDirZ, inDirX,
                        rx0, rx1, rz0, rz1, regX, regZ};

    const TileTypeDef* tileDef = state.activeTileSet ? state.activeTileSet->findTile("downtown_cafe") : nullptr;
    BlockType floorMat = BlockType::GreyTile;
    BlockType lowerWallMat = BlockType::BlackWhiteMosaic;
    BlockType upperWallMat = BlockType::WhitePaint;
    BlockType ceilMat = BlockType::WhitePaint;
    if (tileDef && !tileDef->variants.empty()) {
        const auto& v = tileDef->variants.front();
        floorMat = v.floorBlock;
        lowerWallMat = v.trimBlock;
        upperWallMat = v.wallBlock;
        ceilMat = v.ceilingBlock;
    }

    carveInteriorShell(rb, floorMat, lowerWallMat, upperWallMat, ceilMat);

    int cx = entryX + inDirX * 8;
    int cz = entryZ + inDirZ * 8;
    if (!inReg(cx, cz, rx0, rx1, rz0, rz1)) {
        if (tileDef) {
            applyTileEditsInRoomFrame(state, *tileDef, entryX, 1, entryZ, inDirX, inDirZ,
                                      rx0, rx1, rz0, rz1, regX, regZ);
        }
        return;
    }

    state.downtownCafesCreated++;

    // 1. Ceiling warm incandescent bulbs
    rb.addWarmCeilingLamp(4.5f, -2.5f, true);
    rb.addWarmCeilingLamp(4.5f,  2.8f, false);
    rb.addWarmCeilingLamp(11.5f, -2.5f, false);
    rb.addWarmCeilingLamp(11.5f,  2.8f, true);

    // 2. Wall decor: square clock + portrait of Lenin on back wall
    rb.addProp(15.38f, 3.00f, -4.40f, 15.48f, 3.70f, -3.70f,
               BlockType::WallClock, false, false, true);
    rb.addProp(15.38f, 2.75f, -1.65f, 15.48f, 3.95f, -0.65f,
               BlockType::PortraitLenin, false, false, true);

    // 3. Dining area: 2 rows x 4 round tables (8 tables total) + metal-frame red leatherette chairs
    const float rowR[2] = {-4.6f, -1.3f};
    const float colF[4] = {3.2f, 6.4f, 9.6f, 12.8f};

    auto addRedChair = [&](float cf, float cr, float faceF, float faceR) {
        // 4 slender metal legs
        rb.addProp(cf - 0.18f, 1.0f, cr - 0.18f, cf - 0.14f, 1.45f, cr - 0.14f, BlockType::DarkSteel, false);
        rb.addProp(cf + 0.14f, 1.0f, cr - 0.18f, cf + 0.18f, 1.45f, cr - 0.14f, BlockType::DarkSteel, false);
        rb.addProp(cf - 0.18f, 1.0f, cr + 0.14f, cf - 0.14f, 1.45f, cr + 0.18f, BlockType::DarkSteel, false);
        rb.addProp(cf + 0.14f, 1.0f, cr + 0.14f, cf + 0.18f, 1.45f, cr + 0.18f, BlockType::DarkSteel, false);
        // Padded red leatherette seat
        rb.addProp(cf - 0.21f, 1.44f, cr - 0.21f, cf + 0.21f, 1.52f, cr + 0.21f, BlockType::RedLeather, true);
        // Metal backrest posts + padded red backrest on the side away from the table
        float bf = cf - faceF * 0.18f;
        float br = cr - faceR * 0.18f;
        if (std::abs(faceF) > 0.5f) {
            rb.addProp(bf - 0.03f, 1.50f, br - 0.18f, bf + 0.03f, 1.92f, br - 0.14f, BlockType::DarkSteel, false);
            rb.addProp(bf - 0.03f, 1.50f, br + 0.14f, bf + 0.03f, 1.92f, br + 0.18f, BlockType::DarkSteel, false);
            rb.addProp(bf - 0.04f, 1.66f, br - 0.20f, bf + 0.04f, 1.92f, br + 0.20f, BlockType::RedLeather, false);
        } else {
            rb.addProp(bf - 0.18f, 1.50f, br - 0.03f, bf - 0.14f, 1.92f, br + 0.03f, BlockType::DarkSteel, false);
            rb.addProp(bf + 0.14f, 1.50f, br - 0.03f, bf + 0.18f, 1.92f, br + 0.03f, BlockType::DarkSteel, false);
            rb.addProp(bf - 0.20f, 1.66f, br - 0.04f, bf + 0.20f, 1.92f, br + 0.04f, BlockType::RedLeather, false);
        }
    };

    for (int row = 0; row < 2; ++row) {
        for (int col = 0; col < 4; ++col) {
            float tf = colF[col];
            float tr = rowR[row];
            // Central steel pedestal + base
            rb.addProp(tf - 0.28f, 1.0f, tr - 0.28f, tf + 0.28f, 1.06f, tr + 0.28f, BlockType::DarkSteel, false);
            rb.addProp(tf - 0.06f, 1.06f, tr - 0.06f, tf + 0.06f, 1.74f, tr + 0.06f, BlockType::DarkSteel, true);
            // Round tabletop (crossed overlapping rectangles forming an octagonal circle, diameter ~1.16m)
            rb.addProp(tf - 0.58f, 1.74f, tr - 0.36f, tf + 0.58f, 1.80f, tr + 0.36f, BlockType::WoodWarm, true);
            rb.addProp(tf - 0.36f, 1.74f, tr - 0.58f, tf + 0.36f, 1.80f, tr + 0.58f, BlockType::WoodWarm, true);

            // Tableware: salt shaker (сільничка), napkin holder (салфетки), round black ashtray (попільничка)
            rb.addProp(tf - 0.14f, 1.80f, tr - 0.08f, tf - 0.08f, 1.91f, tr - 0.02f, BlockType::WhitePaint, false);
            rb.addProp(tf + 0.04f, 1.80f, tr - 0.12f, tf + 0.16f, 1.95f, tr - 0.04f, BlockType::WhiteTile, false);
            rb.addProp(tf - 0.08f, 1.80f, tr + 0.08f, tf + 0.08f, 1.84f, tr + 0.22f, BlockType::DarkSteel, false);

            // 3 chairs around each table (facing inward)
            addRedChair(tf - 0.80f, tr,  1.0f, 0.0f);
            addRedChair(tf + 0.80f, tr, -1.0f, 0.0f);
            addRedChair(tf, tr + (row == 0 ? 0.80f : -0.80f), 0.0f, (row == 0 ? -1.0f : 1.0f));
        }
    }

    // 4. Right side: long serving line (лінія роздачі, rt = +2.8..+3.8, fwd = 2.2..13.8)
    //    with granite top (гранітне покриття)
    rb.addProp(2.2f, 1.0f, 2.85f, 13.8f, 1.86f, 3.75f, BlockType::WoodWarm, true);
    rb.addProp(2.15f, 1.86f, 2.78f, 13.85f, 1.96f, 3.82f, BlockType::Granite, true);
    // Steel tray-slide rail along front of serving line
    rb.addProp(2.2f, 1.78f, 2.52f, 13.8f, 1.84f, 2.66f, BlockType::DarkSteel, false);

    // 4a. Large metal thermos / samovar urn (великий термос) at fwd = 3.5
    rb.addProp(3.25f, 1.96f, 3.08f, 3.80f, 2.68f, 3.60f, BlockType::DarkSteel, false);
    rb.addProp(3.32f, 2.68f, 3.15f, 3.73f, 2.78f, 3.53f, BlockType::Grate, false);
    rb.addProp(3.48f, 2.12f, 2.94f, 3.56f, 2.18f, 3.08f, BlockType::DarkSteel, false); // Spigot

    // 4b. Drinking glasses (склянки) on a tray at fwd = 5.0..6.2
    rb.addProp(4.9f, 1.96f, 2.98f, 6.2f, 2.00f, 3.62f, BlockType::Grate, false);
    for (int g = 0; g < 5; ++g) {
        float gf = 5.05f + g * 0.24f;
        rb.addProp(gf, 2.00f, 3.08f, gf + 0.11f, 2.16f, 3.19f, BlockType::Glass, false);
        rb.addProp(gf, 2.00f, 3.36f, gf + 0.11f, 2.16f, 3.47f, BlockType::Glass, false);
    }

    // 4c. Cakes & buns under glass dome (торти, булочки під скляним ковпачком) at fwd = 7.4..9.8
    for (int d = 0; d < 2; ++d) {
        float df = 7.8f + d * 1.55f;
        rb.addProp(df - 0.50f, 1.96f, 2.96f, df + 0.50f, 2.02f, 3.66f, BlockType::WhiteTile, false);
        // Cakes / cheese & cherry buns inside
        rb.addProp(df - 0.34f, 2.02f, 3.08f, df - 0.04f, 2.20f, 3.50f, BlockType::BakeryGoods, false);
        rb.addProp(df + 0.06f, 2.02f, 3.10f, df + 0.34f, 2.18f, 3.48f, BlockType::WhitePaint, false);
        // Translucent glass dome cover
        rb.addProp(df - 0.46f, 2.02f, 3.00f, df + 0.46f, 2.40f, 3.62f, BlockType::Glass, false);
    }

    // 4d. Cash register (каса) at fwd = 12.2
    rb.addProp(11.85f, 1.96f, 3.00f, 12.55f, 2.14f, 3.62f, BlockType::DarkSteel, false);
    rb.addProp(11.92f, 2.14f, 3.10f, 12.48f, 2.46f, 3.58f, BlockType::Grate, false);
    rb.addProp(12.02f, 2.46f, 3.24f, 12.38f, 2.58f, 3.48f, BlockType::WhiteTile, false);

    // 5. Behind the serving line: sideboard with dishware (сервант із посудом, rt = +5.65..+6.45)
    rb.addProp(3.2f, 1.0f, 5.65f, 12.6f, 1.88f, 6.45f, BlockType::WoodWarm, true);
    rb.addProp(3.2f, 1.88f, 5.82f, 12.6f, 2.58f, 6.45f, BlockType::WoodWarm, true);
    // Dishware stacks (plates & cups) behind glass cabinet doors
    for (int p = 0; p < 6; ++p) {
        float pf = 3.8f + p * 1.45f;
        rb.addProp(pf, 1.94f, 5.92f, pf + 0.42f, 2.28f, 6.32f, BlockType::WhiteTile, false);
        rb.addProp(pf + 0.56f, 1.94f, 5.96f, pf + 0.88f, 2.20f, 6.28f, BlockType::WhitePaint, false);
    }
    rb.addProp(3.3f, 1.92f, 5.76f, 12.5f, 2.54f, 5.83f, BlockType::Glass, false);

    // 6. Menu board above the sideboard (rt = +6.42, fwd = 5.4..10.4, y = 2.75..4.05)
    //    Displays: пельмені 30 коп, чай 5 коп, кава 6 коп, булка із сиром/вишнею 8 коп, бутерброди з ковбасою 6 коп
    rb.addProp(5.4f, 2.75f, 6.38f, 10.4f, 4.05f, 6.48f,
               BlockType::CafeMenuBoard, false, false, true);

    if (tileDef) {
        applyTileEditsInRoomFrame(state, *tileDef, entryX, 1, entryZ, inDirX, inDirZ,
                                  rx0, rx1, rz0, rz1, regX, regZ);
    }
}

void applyTileEditsInRoomFrame(MegaResult& state, const TileTypeDef& def,
                               int originX, int floorY, int originZ,
                               int inDirX, int inDirZ,
                               int rx0, int rx1, int rz0, int rz1,
                               int regX, int regZ) {
    bool oriented = (inDirX != 0 || inDirZ != 0);
    int fX = oriented ? inDirX : 0;
    int fZ = oriented ? inDirZ : 1;
    int rX = oriented ? -inDirZ : 1;
    int rZ = oriented ? inDirX : 0;

    int ceilingY = floorY + std::max(2, def.baseCeilingY - def.baseFloorY);

    auto localToWorld = [&](float lx, float ly, float lz) -> Vec3 {
        if (!oriented) {
            return {static_cast<float>(originX) + lx,
                    static_cast<float>(floorY) + ly,
                    static_cast<float>(originZ) + lz};
        }
        float right = lx - static_cast<float>(def.width) * 0.5f;
        float fwd = (static_cast<float>(def.depth) - 0.5f) - lz;
        float ox = static_cast<float>(originX) + 0.5f;
        float oz = static_cast<float>(originZ) + 0.5f;
        return {
            ox + static_cast<float>(fX) * fwd + static_cast<float>(rX) * right,
            static_cast<float>(floorY) + ly,
            oz + static_cast<float>(fZ) * fwd + static_cast<float>(rZ) * right
        };
    };

    auto inRegionFloat = [&](float wx, float wz) -> bool {
        int ix = static_cast<int>(std::floor(wx));
        int iz = static_cast<int>(std::floor(wz));
        return ix >= rx0 && ix < rx1 && iz >= rz0 && iz < rz1;
    };

    // 1. Custom voxel cell overrides
    for (const auto& ov : def.customCells) {
        if (ov.x < 0 || ov.x >= def.width || ov.z < 0 || ov.z >= def.depth) continue;
        int wx = 0, wz = 0;
        if (!oriented) {
            wx = originX + ov.x;
            wz = originZ + ov.z;
        } else {
            int right_i = ov.x - (def.width / 2);
            int fwd_i = (def.depth - 1) - ov.z;
            wx = originX + fX * fwd_i + rX * right_i;
            wz = originZ + fZ * fwd_i + rZ * right_i;
        }
        if (!inReg(wx, wz, rx0, rx1, rz0, rz1)) continue;
        int topY = ov.fullHeight ? ceilingY : std::min(ceilingY, floorY + 1);
        for (int y = floorY; y < topY; ++y) {
            state.world.setBlock(wx, y, wz, ov.block);
        }
    }

    // 2. Custom 3D boxes (Walls, Pillars, Windows, Cutouts, Arches)
    for (const auto& bx : def.customBoxes) {
        Vec3 sz{std::max(0.05f, bx.size.x), std::max(0.05f, bx.size.y), std::max(0.05f, bx.size.z)};
        Vec3 pA = localToWorld(bx.pos.x, bx.pos.y, bx.pos.z);
        Vec3 pB = localToWorld(bx.pos.x + sz.x, bx.pos.y + sz.y, bx.pos.z + sz.z);
        AABB wb{
            {std::min(pA.x, pB.x), std::min(pA.y, pB.y), std::min(pA.z, pB.z)},
            {std::max(pA.x, pB.x), std::max(pA.y, pB.y), std::max(pA.z, pB.z)}
        };

        if (bx.kind == TileBoxKind::Window || bx.kind == TileBoxKind::Cutout) {
            int ix0 = std::max(rx0, static_cast<int>(std::floor(wb.min.x)));
            int ix1 = std::min(rx1 - 1, static_cast<int>(std::floor(wb.max.x - 0.001f)));
            int iy0 = static_cast<int>(std::floor(wb.min.y));
            int iy1 = static_cast<int>(std::floor(wb.max.y - 0.001f));
            int iz0 = std::max(rz0, static_cast<int>(std::floor(wb.min.z)));
            int iz1 = std::min(rz1 - 1, static_cast<int>(std::floor(wb.max.z - 0.001f)));
            for (int vx = ix0; vx <= ix1; ++vx) {
                for (int vy = iy0; vy <= iy1; ++vy) {
                    for (int vz = iz0; vz <= iz1; ++vz) {
                        state.world.setBlock(vx, vy, vz, BlockType::Air);
                    }
                }
            }
            if (bx.kind == TileBoxKind::Cutout) continue;

            float cxp = (wb.min.x + wb.max.x) * 0.5f;
            float czp = (wb.min.z + wb.max.z) * 0.5f;
            if (!inRegionFloat(cxp, czp)) continue;

            state.world.addProp(wb, BlockType::Glass, bx.collidable, bx.emissive, true, regX, regZ);
            float fT = 0.08f;
            state.world.addProp({{wb.min.x, wb.min.y, wb.min.z}, {wb.max.x, wb.min.y + fT, wb.max.z}},
                                BlockType::DarkSteel, false, false, true, regX, regZ);
            state.world.addProp({{wb.min.x, wb.max.y - fT, wb.min.z}, {wb.max.x, wb.max.y, wb.max.z}},
                                BlockType::DarkSteel, false, false, true, regX, regZ);
            continue;
        }

        float cxp = (wb.min.x + wb.max.x) * 0.5f;
        float czp = (wb.min.z + wb.max.z) * 0.5f;
        if (!inRegionFloat(cxp, czp)) continue;

        if (bx.shape == TileBoxShape::Arch) {
            float spanX = wb.max.x - wb.min.x;
            float spanZ = wb.max.z - wb.min.z;
            float h = wb.max.y - wb.min.y;
            float lintelH = std::clamp(h * 0.28f, 0.25f, 1.2f);
            float archTop = wb.max.y - lintelH;
            state.world.addProp({{wb.min.x, archTop, wb.min.z}, {wb.max.x, wb.max.y, wb.max.z}},
                                bx.block, bx.collidable, bx.emissive, true, regX, regZ);
            if (spanX >= spanZ) {
                float jambW = std::clamp(spanX * 0.22f, 0.20f, 1.0f);
                state.world.addProp({{wb.min.x, wb.min.y, wb.min.z}, {wb.min.x + jambW, archTop, wb.max.z}},
                                    bx.block, bx.collidable, bx.emissive, true, regX, regZ);
                state.world.addProp({{wb.max.x - jambW, wb.min.y, wb.min.z}, {wb.max.x, archTop, wb.max.z}},
                                    bx.block, bx.collidable, bx.emissive, true, regX, regZ);
            } else {
                float jambD = std::clamp(spanZ * 0.22f, 0.20f, 1.0f);
                state.world.addProp({{wb.min.x, wb.min.y, wb.min.z}, {wb.max.x, archTop, wb.min.z + jambD}},
                                    bx.block, bx.collidable, bx.emissive, true, regX, regZ);
                state.world.addProp({{wb.min.x, wb.min.y, wb.max.z - jambD}, {wb.max.x, archTop, wb.max.z}},
                                    bx.block, bx.collidable, bx.emissive, true, regX, regZ);
            }
            continue;
        }

        state.world.addProp(wb, bx.block, bx.collidable, bx.emissive, true, regX, regZ);
    }

    // 3. Extra TilePropSpawnDefs authored in Tile Editor
    for (const auto& prop : def.props) {
        Vec3 lp = prop.useExactPos
            ? prop.exactPos
            : Vec3{static_cast<float>(def.width) * 0.5f + prop.localOffset.x,
                   prop.localOffset.y,
                   static_cast<float>(def.depth) * 0.5f + prop.localOffset.z};
        Vec3 wp = localToWorld(lp.x, lp.y, lp.z);
        if (!inRegionFloat(wp.x, wp.z)) continue;
        float sx = std::clamp(prop.scale.x, 0.2f, 6.0f);
        float sy = std::clamp(prop.scale.y, 0.2f, 6.0f);
        float sz = std::clamp(prop.scale.z, 0.2f, 6.0f);
        switch (prop.kind) {
            case TilePropKind::Lamp: {
                PointLight3D pl;
                pl.pos = wp;
                pl.color = {1.0f, 0.85f, 0.60f};
                pl.radius = 14.0f;
                pl.intensity = 1.25f;
                pl.flickers = false;
                pl.regX = regX;
                pl.regZ = regZ;
                state.pointLights.push_back(pl);
                break;
            }
            case TilePropKind::Crate: {
                AABB box{{wp.x - 0.42f * sx, wp.y, wp.z - 0.42f * sz},
                         {wp.x + 0.42f * sx, wp.y + 0.84f * sy, wp.z + 0.42f * sz}};
                state.world.addProp(box, BlockType::HazardStripe, true, false, true, regX, regZ);
                LootSurface ls;
                ls.source = LootSource::Crate;
                ls.surfaceBox = {{box.min.x + 0.06f, box.max.y, box.min.z + 0.06f},
                                 {box.max.x - 0.06f, box.max.y + 0.7f, box.max.z - 0.06f}};
                ls.regX = regX;
                ls.regZ = regZ;
                state.lootSurfaces.push_back(ls);
                break;
            }
            case TilePropKind::Cabinet:
            case TilePropKind::RareCabinet: {
                bool rare = (prop.kind == TilePropKind::RareCabinet);
                DoubleCabinetPlacement cab;
                cab.leftHingePos = {wp.x - 0.56f * sx, wp.y, wp.z};
                cab.rightHingePos = {wp.x + 0.56f * sx, wp.y, wp.z};
                cab.isRare = rare;
                cab.regX = regX;
                cab.regZ = regZ;
                state.cabinets.push_back(cab);
                AABB body{{wp.x - 0.58f * sx, wp.y, wp.z - 0.28f * sz},
                          {wp.x + 0.58f * sx, wp.y + 1.96f * sy, wp.z + 0.28f * sz}};
                state.world.addProp(body, rare ? BlockType::DarkSteel : BlockType::RustPlate, true, false, true, regX, regZ);
                break;
            }
            case TilePropKind::ShelvingRack: {
                AABB rack{{wp.x - 0.65f * sx, wp.y, wp.z - 0.28f * sz},
                          {wp.x + 0.65f * sx, wp.y + 1.85f * sy, wp.z + 0.28f * sz}};
                state.world.addProp(rack, BlockType::Grate, true, false, true, regX, regZ);
                LootSurface ls;
                ls.source = LootSource::ShelvingRack;
                ls.surfaceBox = {{wp.x - 0.55f * sx, wp.y + 0.9f * sy, wp.z - 0.22f * sz},
                                 {wp.x + 0.55f * sx, wp.y + 1.55f * sy, wp.z + 0.22f * sz}};
                ls.regX = regX;
                ls.regZ = regZ;
                state.lootSurfaces.push_back(ls);
                break;
            }
            case TilePropKind::Locker: {
                LockerPlacement loc;
                loc.hingePos = wp;
                loc.interiorBox = {{wp.x - 0.45f * sx, wp.y, wp.z - 0.45f * sz},
                                   {wp.x + 0.45f * sx, wp.y + 2.05f * sy, wp.z + 0.45f * sz}};
                loc.regX = regX;
                loc.regZ = regZ;
                state.lockers.push_back(loc);
                state.world.addProp(loc.interiorBox, BlockType::RustPlate, true, false, true, regX, regZ);
                break;
            }
            default:
                break;
        }
    }
}

} // namespace mega::downtown
