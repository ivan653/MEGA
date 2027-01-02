#include "world/gen/GeneratorInternal.hpp"
#include "world/gen/UtilityMacroPlan.hpp"
#include <algorithm>
#include <cmath>

namespace mega::gen_detail {

namespace {

bool findAdjacentFloorZone(const WorldGrid& w, const AABB& propOuter,
                           int normalX, int /*normalZ*/, const Vec3& spawnPos,
                           AABB& outFloorBox) {
    float y0 = static_cast<float>(FLOOR_Y);
    float zoneW = 0.34f;
    float depthX = propOuter.max.x - propOuter.min.x;
    float depthZ = propOuter.max.z - propOuter.min.z;

    for (float side : {1.0f, -1.0f}) {
        AABB cand;
        if (normalX != 0) {
            float zA = (side > 0.0f) ? (propOuter.max.z + 0.04f) : (propOuter.min.z - 0.04f - zoneW);
            cand = {{propOuter.min.x + 0.02f, y0, zA},
                    {propOuter.min.x + std::min(depthX, 0.42f), y0 + 2.35f, zA + zoneW}};
        } else {
            float xA = (side > 0.0f) ? (propOuter.max.x + 0.04f) : (propOuter.min.x - 0.04f - zoneW);
            cand = {{xA, y0, propOuter.min.z + 0.02f},
                    {xA + zoneW, y0 + 2.35f, propOuter.min.z + std::min(depthZ, 0.42f)}};
        }
        if (canPlaceProp(w, cand, spawnPos, 0.04f)) {
            outFloorBox = cand;
            return true;
        }
    }
    return false;
}

} // namespace

UtilityZone pickUtilityZone(uint64_t baseSeed, int regX, int regZ, int worldX, int worldZ) {
    int lx = worldX - regX * cfg::REGION_SIZE;
    int lz = worldZ - regZ * cfg::REGION_SIZE;
    int qx = (lx >= cfg::REGION_SIZE / 2) ? 1 : 0;
    int qz = (lz >= cfg::REGION_SIZE / 2) ? 1 : 0;
    uint64_t h = regionSeed(baseSeed ^ 0x5A0E77ULL, regX * 2 + qx, regZ * 2 + qz);
    return static_cast<UtilityZone>(h % 3ULL);
}

bool canPlaceProp(const WorldGrid& w, const AABB& box, const Vec3& spawnPos, float clearanceMargin) {
    float cx = 0.5f * (box.min.x + box.max.x);
    float cz = 0.5f * (box.min.z + box.max.z);
    if (std::abs(cx - spawnPos.x) < 3.6f && std::abs(cz - spawnPos.z) < 3.6f) return false;
    // Keep starter room (centered around spawnPos) and its East doorway clear
    if (cx >= spawnPos.x - 4.5f && cx <= spawnPos.x + 6.5f &&
        cz >= spawnPos.z - 4.7f && cz <= spawnPos.z + 4.3f) return false;

    AABB expanded{
        {box.min.x - clearanceMargin, box.min.y, box.min.z - clearanceMargin},
        {box.max.x + clearanceMargin, box.max.y, box.max.z + clearanceMargin}
    };
    for (const auto& c : w.propColliders()) {
        if (expanded.intersects(c)) return false;
    }

    int x0 = static_cast<int>(std::floor(box.min.x + 0.05f));
    int x1 = static_cast<int>(std::floor(box.max.x - 0.05f));
    int z0 = static_cast<int>(std::floor(box.min.z + 0.05f));
    int z1 = static_cast<int>(std::floor(box.max.z - 0.05f));
    for (int z = z0; z <= z1; ++z) {
        for (int x = x0; x <= x1; ++x) {
            if (w.getBlock(x, FLOOR_Y, z) != BlockType::Air) return false;
            if (!w.getCell(x, FLOOR_Y - 1, z).isSolid()) return false;
        }
    }
    return true;
}

void placeWallLamp(WorldGrid& w, std::vector<PointLight3D>& lights,
                   float wallX, float wallZ, int normalX, int normalZ,
                   int regX, int regZ, const GameSettings& settings,
                   UtilityZone zone, int ceilH, bool ignoreLightDedupe) {
    int h = std::clamp(ceilH, 3, 6);
    int checkY = FLOOR_Y + std::min(h - 1, 2);
    int bx = static_cast<int>(std::floor(wallX - normalX * 0.25f));
    int bz = static_cast<int>(std::floor(wallZ - normalZ * 0.25f));
    int fx = static_cast<int>(std::floor(wallX + normalX * 0.35f));
    int fz = static_cast<int>(std::floor(wallZ + normalZ * 0.35f));
    if (w.getBlock(bx, checkY, bz) == BlockType::Air) return;
    if (w.getBlock(fx, checkY, fz) != BlockType::Air) return;

    float mountOffset = (h <= 3) ? 2.02f : ((h >= 5) ? 2.62f : 2.12f);
    Vec3 lightPos{
        wallX + normalX * 0.42f,
        static_cast<float>(FLOOR_Y) + mountOffset + 0.10f,
        wallZ + normalZ * 0.42f
    };
    if (!ignoreLightDedupe) {
        for (const auto& l : lights) {
            if (lengthSq(l.pos - lightPos) < 7.5f * 7.5f) return;
        }
    }

    float y0 = static_cast<float>(FLOOR_Y) + mountOffset;
    float y1 = y0 + 0.16f;
    float halfLen = 0.34f;
    // Cold industrial lighting only across UtilityComplex
    BlockType lampMat = BlockType::ReactorGlow;

    if (normalX != 0) {
        float xWall = wallX;
        float xOut1 = wallX + normalX * 0.05f;
        float xOut2 = wallX + normalX * 0.12f;
        w.addProp({{std::min(xWall, xOut1), y0 - 0.03f, wallZ - halfLen - 0.04f},
                   {std::max(xWall, xOut1), y1 + 0.03f, wallZ + halfLen + 0.04f}},
                  BlockType::Grate, false, false, true, regX, regZ);
        w.addProp({{std::min(xOut1, xOut2), y0, wallZ - halfLen},
                   {std::max(xOut1, xOut2), y1, wallZ + halfLen}},
                  lampMat, false, true, true, regX, regZ);
    } else {
        float zWall = wallZ;
        float zOut1 = wallZ + normalZ * 0.05f;
        float zOut2 = wallZ + normalZ * 0.12f;
        w.addProp({{wallX - halfLen - 0.04f, y0 - 0.03f, std::min(zWall, zOut1)},
                   {wallX + halfLen + 0.04f, y1 + 0.03f, std::max(zWall, zOut1)}},
                  BlockType::Grate, false, false, true, regX, regZ);
        w.addProp({{wallX - halfLen, y0, std::min(zOut1, zOut2)},
                   {wallX + halfLen, y1, std::max(zOut1, zOut2)}},
                  lampMat, false, true, true, regX, regZ);
    }

    PointLight3D pl;
    pl.pos = lightPos;
    pl.radius = settings.lampRadius;
    pl.intensity = settings.lampIntensity;
    if (zone == UtilityZone::BlackoutDark) {
        pl.color = {settings.lampColorR * 0.78f, settings.lampColorG * 0.86f, settings.lampColorB};
        pl.intensity = settings.lampIntensity * 0.58f;
        pl.radius = settings.lampRadius * 0.80f;
        pl.flickers = true;
        pl.flickerPhase = std::fmod(std::abs(wallX * 0.61f + wallZ * 0.29f), 6.28f);
    } else {
        pl.color = {settings.lampColorR, settings.lampColorG, settings.lampColorB};
        pl.flickers = (zone == UtilityZone::EmergencyAmber) &&
                      (std::abs(static_cast<int>(wallX * 7 + wallZ * 13)) % 6 == 0);
        pl.flickerPhase = std::fmod(std::abs(wallX * 0.37f + wallZ * 0.53f), 6.28f);
    }
    pl.regX = regX;
    pl.regZ = regZ;
    lights.push_back(pl);
}

void placeWoodenCrates(WorldGrid& w, std::vector<LootSurface>& lootSurfaces,
                       float wallX, float wallZ, int normalX, int normalZ,
                       int regX, int regZ, const Vec3& spawnPos, Rng& rng,
                       int ceilH) {
    float depth = 0.74f + rng.nextFloat() * 0.14f;
    float width = 0.78f + rng.nextFloat() * 0.22f;
    float height = 0.76f + rng.nextFloat() * 0.14f;
    float y0 = static_cast<float>(FLOOR_Y);
    float ceilY = static_cast<float>(FLOOR_Y + std::clamp(ceilH, 3, 6)) - 0.15f;

    AABB baseBox;
    if (normalX != 0) {
        float xA = wallX + normalX * 0.02f;
        float xB = wallX + normalX * (0.02f + depth);
        baseBox = {{std::min(xA, xB), y0, wallZ - width * 0.5f},
                   {std::max(xA, xB), y0 + height, wallZ + width * 0.5f}};
    } else {
        float zA = wallZ + normalZ * 0.02f;
        float zB = wallZ + normalZ * (0.02f + depth);
        baseBox = {{wallX - width * 0.5f, y0, std::min(zA, zB)},
                   {wallX + width * 0.5f, y0 + height, std::max(zA, zB)}};
    }

    if (!canPlaceProp(w, baseBox, spawnPos)) return;
    w.addProp(baseBox, BlockType::HazardStripe, true, false, true, regX, regZ);

    AABB topSurface = baseBox;
    if (rng.chance(0.55f)) {
        float shrink = 0.08f;
        float h2 = 0.64f + rng.nextFloat() * 0.12f;
        AABB topBox{
            {baseBox.min.x + shrink, baseBox.max.y, baseBox.min.z + shrink},
            {baseBox.max.x - shrink, baseBox.max.y + h2, baseBox.max.z - shrink}
        };
        if (canPlaceProp(w, topBox, spawnPos, 0.02f)) {
            w.addProp(topBox, BlockType::HazardStripe, true, false, true, regX, regZ);
            topSurface = topBox;
        }
    }
    AABB adjBox{};
    bool hasAdj = findAdjacentFloorZone(w, baseBox, normalX, normalZ, spawnPos, adjBox);
    lootSurfaces.push_back({
        LootSource::Crate,
        {{topSurface.min.x + 0.05f, topSurface.max.y, topSurface.min.z + 0.05f},
         {topSurface.max.x - 0.05f, ceilY, topSurface.max.z - 0.05f}},
        hasAdj, adjBox, regX, regZ
    });

    if (rng.chance(0.45f)) {
        float sideW = 0.70f;
        float sideH = 0.68f;
        AABB sideBox = baseBox;
        if (normalX != 0) {
            sideBox.min.z = baseBox.max.z + 0.04f;
            sideBox.max.z = sideBox.min.z + sideW;
        } else {
            sideBox.min.x = baseBox.max.x + 0.04f;
            sideBox.max.x = sideBox.min.x + sideW;
        }
        sideBox.max.y = y0 + sideH;
        // Verify backing wall behind side crate is solid (never block adjacent doorways!)
        int sbBackX = static_cast<int>(std::floor(0.5f * (sideBox.min.x + sideBox.max.x) - normalX * 0.65f));
        int sbBackZ = static_cast<int>(std::floor(0.5f * (sideBox.min.z + sideBox.max.z) - normalZ * 0.65f));
        if (w.getBlock(sbBackX, FLOOR_Y, sbBackZ) != BlockType::Air &&
            canPlaceProp(w, sideBox, spawnPos, 0.02f)) {
            w.addProp(sideBox, BlockType::HazardStripe, true, false, true, regX, regZ);
            AABB sideAdj{};
            bool hasSideAdj = findAdjacentFloorZone(w, sideBox, normalX, normalZ, spawnPos, sideAdj);
            lootSurfaces.push_back({
                LootSource::Crate,
                {{sideBox.min.x + 0.05f, sideBox.max.y, sideBox.min.z + 0.05f},
                 {sideBox.max.x - 0.05f, ceilY, sideBox.max.z - 0.05f}},
                hasSideAdj, sideAdj, regX, regZ
            });
        }
    }
}

void placeMetalCabinet(WorldGrid& w, std::vector<DoubleCabinetPlacement>& cabinets,
                       std::vector<LootSurface>& lootSurfaces,
                       float wallX, float wallZ, int normalX, int normalZ,
                       int regX, int regZ, const Vec3& spawnPos, Rng& rng,
                       bool isRare) {
    float depth = isRare ? 0.68f : 0.58f;
    float width = isRare ? 1.56f : (rng.chance(0.55f) ? 1.16f : 1.44f);
    float height = isRare ? 2.22f : 2.08f;
    float y0 = static_cast<float>(FLOOR_Y);
    float t = 0.055f;
    BlockType bodyMat = isRare ? BlockType::DarkSteel : BlockType::RustPlate;

    AABB outer;
    if (normalX != 0) {
        float xA = wallX + normalX * 0.02f;
        float xB = wallX + normalX * (0.02f + depth);
        outer = {{std::min(xA, xB), y0, wallZ - width * 0.5f},
                 {std::max(xA, xB), y0 + height, wallZ + width * 0.5f}};
    } else {
        float zA = wallZ + normalZ * 0.02f;
        float zB = wallZ + normalZ * (0.02f + depth);
        outer = {{wallX - width * 0.5f, y0, std::min(zA, zB)},
                 {wallX + width * 0.5f, y0 + height, std::max(zA, zB)}};
    }

    if (!isRare && !canPlaceProp(w, outer, spawnPos)) return;

    // Top & bottom plates
    w.addProp({{outer.min.x, outer.max.y - t, outer.min.z}, {outer.max.x, outer.max.y, outer.max.z}},
              bodyMat, true, false, true, regX, regZ);
    w.addProp({{outer.min.x, y0, outer.min.z}, {outer.max.x, y0 + t, outer.max.z}},
              bodyMat, true, false, true, regX, regZ);

    AABB inner{{outer.min.x + t, y0 + t, outer.min.z + t},
               {outer.max.x - t, outer.max.y - t, outer.max.z - t}};
    AABB safeInner = inner;
    if (normalX > 0) safeInner.max.x -= 0.04f;
    else if (normalX < 0) safeInner.min.x += 0.04f;
    else if (normalZ > 0) safeInner.max.z -= 0.04f;
    else safeInner.min.z += 0.04f;

    AABB adjBox{};
    bool hasAdj = findAdjacentFloorZone(w, outer, normalX, normalZ, spawnPos, adjBox);

    if (isRare) {
        float midX = 0.5f * (inner.min.x + inner.max.x);
        float midZ = 0.5f * (inner.min.z + inner.max.z);
        bool splitAlongZ = (normalX != 0);

        if (splitAlongZ) {
            w.addProp({{inner.min.x, inner.min.y, midZ - 0.02f}, {inner.max.x, inner.max.y, midZ + 0.02f}},
                      BlockType::Grate, true, false, true, regX, regZ);
        } else {
            w.addProp({{midX - 0.02f, inner.min.y, inner.min.z}, {midX + 0.02f, inner.max.y, inner.max.z}},
                      BlockType::Grate, true, false, true, regX, regZ);
        }

        const float shelfOffsets[3] = {0.48f, 0.98f, 1.48f};
        for (int s = 0; s < 3; ++s) {
            float sy = y0 + shelfOffsets[s];
            float ceilingY = (s < 2) ? (y0 + shelfOffsets[s + 1] - 0.01f) : (inner.max.y - 0.01f);
            AABB sBox = splitAlongZ
                            ? AABB{{inner.min.x, sy, inner.min.z}, {inner.max.x, sy + 0.045f, midZ - 0.02f}}
                            : AABB{{inner.min.x, sy, inner.min.z}, {midX - 0.02f, sy + 0.045f, inner.max.z}};
            w.addProp(sBox, BlockType::Grate, true, false, true, regX, regZ);
            AABB vol = splitAlongZ
                           ? AABB{{safeInner.min.x + 0.02f, sy + 0.045f, safeInner.min.z + 0.02f},
                                  {safeInner.max.x - 0.02f, ceilingY, midZ - 0.04f}}
                           : AABB{{safeInner.min.x + 0.02f, sy + 0.045f, safeInner.min.z + 0.02f},
                                  {midX - 0.04f, ceilingY, safeInner.max.z - 0.02f}};
            lootSurfaces.push_back({LootSource::RareCabinet, vol, hasAdj && (s == 0), adjBox, regX, regZ});
        }
        AABB bayBox = splitAlongZ
                          ? AABB{{safeInner.min.x + 0.02f, y0 + t, midZ + 0.04f},
                                 {safeInner.max.x - 0.02f, inner.max.y - 0.02f, safeInner.max.z - 0.02f}}
                          : AABB{{midX + 0.04f, y0 + t, safeInner.min.z + 0.02f},
                                 {safeInner.max.x - 0.02f, inner.max.y - 0.02f, safeInner.max.z - 0.02f}};
        lootSurfaces.push_back({LootSource::RareCabinet, bayBox, hasAdj, adjBox, regX, regZ});
    } else {
        const float shelfOffsets[3] = {0.52f, 1.04f, 1.54f};
        for (int s = 0; s < 3; ++s) {
            float sy = y0 + shelfOffsets[s];
            float ceilingY = (s < 2) ? (y0 + shelfOffsets[s + 1] - 0.01f) : (inner.max.y - 0.01f);
            w.addProp({{inner.min.x, sy, inner.min.z}, {inner.max.x, sy + 0.045f, inner.max.z}},
                      BlockType::Grate, true, false, true, regX, regZ);
            lootSurfaces.push_back({
                LootSource::CabinetShelf,
                {{safeInner.min.x + 0.02f, sy + 0.045f, safeInner.min.z + 0.02f},
                 {safeInner.max.x - 0.02f, ceilingY, safeInner.max.z - 0.02f}},
                hasAdj && (s == 0), adjBox, regX, regZ
            });
        }
    }

    DoubleCabinetPlacement cp;
    cp.leafWidth = (width - t * 2.0f) * 0.5f - 0.005f;
    cp.height = height - t * 2.0f;
    cp.isRare = isRare;
    cp.regX = regX;
    cp.regZ = regZ;

    if (normalX > 0) {
        w.addProp({{outer.min.x, y0, outer.min.z}, {outer.min.x + t, outer.max.y, outer.max.z}}, bodyMat, true, false, true, regX, regZ);
        w.addProp({{outer.min.x, y0, outer.min.z}, {outer.max.x, outer.max.y, outer.min.z + t}}, bodyMat, true, false, true, regX, regZ);
        w.addProp({{outer.min.x, y0, outer.max.z - t}, {outer.max.x, outer.max.y, outer.max.z}}, bodyMat, true, false, true, regX, regZ);
        cp.leftHingePos  = {outer.max.x, y0 + t, outer.min.z + t};
        cp.leftClosedYaw = -PI * 0.5f;
        cp.leftOpenSign  = 1.0f;
        cp.rightHingePos  = {outer.max.x, y0 + t, outer.max.z - t};
        cp.rightClosedYaw = PI * 0.5f;
        cp.rightOpenSign  = -1.0f;
    } else if (normalX < 0) {
        w.addProp({{outer.max.x - t, y0, outer.min.z}, {outer.max.x, outer.max.y, outer.max.z}}, bodyMat, true, false, true, regX, regZ);
        w.addProp({{outer.min.x, y0, outer.min.z}, {outer.max.x, outer.max.y, outer.min.z + t}}, bodyMat, true, false, true, regX, regZ);
        w.addProp({{outer.min.x, y0, outer.max.z - t}, {outer.max.x, outer.max.y, outer.max.z}}, bodyMat, true, false, true, regX, regZ);
        cp.leftHingePos  = {outer.min.x, y0 + t, outer.max.z - t};
        cp.leftClosedYaw = PI * 0.5f;
        cp.leftOpenSign  = 1.0f;
        cp.rightHingePos  = {outer.min.x, y0 + t, outer.min.z + t};
        cp.rightClosedYaw = -PI * 0.5f;
        cp.rightOpenSign  = -1.0f;
    } else if (normalZ > 0) {
        w.addProp({{outer.min.x, y0, outer.min.z}, {outer.max.x, outer.max.y, outer.min.z + t}}, bodyMat, true, false, true, regX, regZ);
        w.addProp({{outer.min.x, y0, outer.min.z}, {outer.min.x + t, outer.max.y, outer.max.z}}, bodyMat, true, false, true, regX, regZ);
        w.addProp({{outer.max.x - t, y0, outer.min.z}, {outer.max.x, outer.max.y, outer.max.z}}, bodyMat, true, false, true, regX, regZ);
        cp.leftHingePos  = {outer.min.x + t, y0 + t, outer.max.z};
        cp.leftClosedYaw = 0.0f;
        cp.leftOpenSign  = -1.0f;
        cp.rightHingePos  = {outer.max.x - t, y0 + t, outer.max.z};
        cp.rightClosedYaw = PI;
        cp.rightOpenSign  = 1.0f;
    } else {
        w.addProp({{outer.min.x, y0, outer.max.z - t}, {outer.max.x, outer.max.y, outer.max.z}}, bodyMat, true, false, true, regX, regZ);
        w.addProp({{outer.min.x, y0, outer.min.z}, {outer.min.x + t, outer.max.y, outer.max.z}}, bodyMat, true, false, true, regX, regZ);
        w.addProp({{outer.max.x - t, y0, outer.min.z}, {outer.max.x, outer.max.y, outer.max.z}}, bodyMat, true, false, true, regX, regZ);
        cp.leftHingePos  = {outer.max.x - t, y0 + t, outer.min.z};
        cp.leftClosedYaw = PI;
        cp.leftOpenSign  = -1.0f;
        cp.rightHingePos  = {outer.min.x + t, y0 + t, outer.min.z};
        cp.rightClosedYaw = 0.0f;
        cp.rightOpenSign  = 1.0f;
    }
    cabinets.push_back(cp);
}

void placeShelvingRack(WorldGrid& w, std::vector<LootSurface>& lootSurfaces,
                       float wallX, float wallZ, int normalX, int normalZ,
                       int regX, int regZ, const Vec3& spawnPos, Rng& rng) {
    float depth = 0.54f;
    float width = 1.55f;
    float height = 2.12f;
    float y0 = static_cast<float>(FLOOR_Y);

    AABB bounds;
    if (normalX != 0) {
        float xA = wallX + normalX * 0.02f;
        float xB = wallX + normalX * (0.02f + depth);
        bounds = {{std::min(xA, xB), y0, wallZ - width * 0.5f},
                  {std::max(xA, xB), y0 + height, wallZ + width * 0.5f}};
    } else {
        float zA = wallZ + normalZ * 0.02f;
        float zB = wallZ + normalZ * (0.02f + depth);
        bounds = {{wallX - width * 0.5f, y0, std::min(zA, zB)},
                  {wallX + width * 0.5f, y0 + height, std::max(zA, zB)}};
    }

    if (!canPlaceProp(w, bounds, spawnPos)) return;

    const float postT = 0.06f;
    float xs[2] = {bounds.min.x, bounds.max.x - postT};
    float zs[2] = {bounds.min.z, bounds.max.z - postT};
    for (int ix = 0; ix < 2; ++ix) {
        for (int iz = 0; iz < 2; ++iz) {
            w.addProp({{xs[ix], y0, zs[iz]},
                       {xs[ix] + postT, y0 + height, zs[iz] + postT}},
                      BlockType::Grate, false, false, true, regX, regZ);
        }
    }

    AABB rackAdj{};
    bool hasRackAdj = findAdjacentFloorZone(w, bounds, normalX, normalZ, spawnPos, rackAdj);

    const float shelfHeights[4] = {0.18f, 0.78f, 1.38f, 1.98f};
    for (int s = 0; s < 4; ++s) {
        float sy = y0 + shelfHeights[s];
        w.addProp({{bounds.min.x, sy, bounds.min.z},
                   {bounds.max.x, sy + 0.05f, bounds.max.z}},
                  BlockType::Grate, true, false, true, regX, regZ);

        if (s < 3 && rng.chance(0.32f)) {
            float boxH = 0.34f + rng.nextFloat() * 0.12f;
            float marginX = (bounds.max.x - bounds.min.x) * 0.14f;
            float marginZ = (bounds.max.z - bounds.min.z) * 0.14f;
            w.addProp({{bounds.min.x + marginX, sy + 0.05f, bounds.min.z + marginZ},
                       {bounds.max.x - marginX, sy + 0.05f + boxH, bounds.max.z - marginZ}},
                      BlockType::HazardStripe, false, false, true, regX, regZ);
        } else if (s < 3) {
            float nextShelfY = y0 + shelfHeights[s + 1] - 0.01f;
            lootSurfaces.push_back({
                LootSource::ShelvingRack,
                {{bounds.min.x + postT + 0.02f, sy + 0.05f, bounds.min.z + postT + 0.02f},
                 {bounds.max.x - postT - 0.02f, nextShelfY, bounds.max.z - postT - 0.02f}},
                hasRackAdj && (s == 0), rackAdj, regX, regZ
            });
        }
    }

    w.addProp({{bounds.min.x + 0.02f, y0, bounds.min.z + 0.02f},
               {bounds.max.x - 0.02f, y0 + 0.04f, bounds.max.z - 0.02f}},
              BlockType::Grate, true, false, true, regX, regZ);
}

void fillCorridorShell(WorldGrid& w, const CorridorSegment& seg) {
    int minX = std::min(seg.x0, seg.x1);
    int maxX = std::max(seg.x0, seg.x1);
    int minZ = std::min(seg.z0, seg.z1);
    int maxZ = std::max(seg.z0, seg.z1);
    int h = std::clamp(seg.height, 3, 6);
    int regMinX = seg.regX * cfg::REGION_SIZE;
    int regMaxX = regMinX + cfg::REGION_SIZE - 1;
    int regMinZ = seg.regZ * cfg::REGION_SIZE;
    int regMaxZ = regMinZ + cfg::REGION_SIZE - 1;

    if (seg.alongX) {
        int zStart = minZ;
        int zEnd = minZ + seg.width - 1;
        // Never cap across a region border (prevents concrete walls blocking adjacent region portals!)
        int sx0 = (minX <= regMinX) ? minX : (minX - 1);
        int sx1 = (maxX >= regMaxX) ? maxX : (maxX + 1);
        w.fillBox(sx0, FLOOR_Y - 1, zStart - 1, sx1, FLOOR_Y + h, zEnd + 1, BlockType::Concrete);
    } else {
        int xStart = minX;
        int xEnd = minX + seg.width - 1;
        int sz0 = (minZ <= regMinZ) ? minZ : (minZ - 1);
        int sz1 = (maxZ >= regMaxZ) ? maxZ : (maxZ + 1);
        w.fillBox(xStart - 1, FLOOR_Y - 1, sz0, xEnd + 1, FLOOR_Y + h, sz1, BlockType::Concrete);
    }
}

void carveCorridor(WorldGrid& w, const CorridorSegment& seg) {
    int minX = std::min(seg.x0, seg.x1);
    int maxX = std::max(seg.x0, seg.x1);
    int minZ = std::min(seg.z0, seg.z1);
    int maxZ = std::max(seg.z0, seg.z1);
    int h = std::clamp(seg.height, 3, 6);

    if (seg.alongX) {
        int zStart = minZ;
        int zEnd = minZ + seg.width - 1;
        w.fillBox(minX, FLOOR_Y, zStart, maxX, FLOOR_Y + h - 1, zEnd, BlockType::Air);
        w.fillBox(minX, FLOOR_Y - 1, zStart, maxX, FLOOR_Y - 1, zEnd, BlockType::TechPanel);
        for (int z = zStart; z <= zEnd; ++z) {
            for (int x = minX; x <= maxX; ++x) {
                if (w.getBlock(x, FLOOR_Y + h, z) != BlockType::Air) {
                    w.setBlock(x, FLOOR_Y + h, z, BlockType::DarkSteel);
                }
            }
        }
    } else {
        int xStart = minX;
        int xEnd = minX + seg.width - 1;
        w.fillBox(xStart, FLOOR_Y, minZ, xEnd, FLOOR_Y + h - 1, maxZ, BlockType::Air);
        w.fillBox(xStart, FLOOR_Y - 1, minZ, xEnd, FLOOR_Y - 1, maxZ, BlockType::TechPanel);
        for (int z = minZ; z <= maxZ; ++z) {
            for (int x = xStart; x <= xEnd; ++x) {
                if (w.getBlock(x, FLOOR_Y + h, z) != BlockType::Air) {
                    w.setBlock(x, FLOOR_Y + h, z, BlockType::DarkSteel);
                }
            }
        }
    }
}

void placeHideableLocker(WorldGrid& w, std::vector<LockerPlacement>& lockers,
                         std::vector<LootSurface>& lootSurfaces,
                         float wallX, float wallZ, int normalX, int normalZ,
                         int regX, int regZ, const Vec3& spawnPos,
                         float clearanceMargin) {
    float depth = 0.88f;
    float width = 1.02f;
    float height = 2.12f;
    float y0 = static_cast<float>(FLOOR_Y);
    float t = 0.06f;

    AABB outer;
    if (normalX != 0) {
        float xA = wallX + normalX * 0.01f;
        float xB = wallX + normalX * (0.01f + depth);
        outer = {{std::min(xA, xB), y0, wallZ - width * 0.5f},
                 {std::max(xA, xB), y0 + height, wallZ + width * 0.5f}};
    } else {
        float zA = wallZ + normalZ * 0.01f;
        float zB = wallZ + normalZ * (0.01f + depth);
        outer = {{wallX - width * 0.5f, y0, std::min(zA, zB)},
                 {wallX + width * 0.5f, y0 + height, std::max(zA, zB)}};
    }

    if (!canPlaceProp(w, outer, spawnPos, clearanceMargin)) return;

    w.addProp({{outer.min.x, outer.max.y - t, outer.min.z}, {outer.max.x, outer.max.y, outer.max.z}},
              BlockType::RustPlate, false, false, true, regX, regZ);
    w.addProp({{outer.min.x, outer.min.y, outer.min.z}, {outer.max.x, outer.min.y + 0.03f, outer.max.z}},
              BlockType::RustPlate, false, false, true, regX, regZ);

    LockerPlacement lp;
    lp.width = width - t * 2.0f;
    lp.height = height - t * 1.5f;
    lp.regX = regX;
    lp.regZ = regZ;
    lp.interiorBox = {{outer.min.x + t, y0, outer.min.z + t},
                      {outer.max.x - t, y0 + lp.height, outer.max.z - t}};

    if (normalX > 0) {
        w.addProp({{outer.min.x, y0, outer.min.z}, {outer.min.x + t, outer.max.y, outer.max.z}}, BlockType::RustPlate, true, false, true, regX, regZ);
        w.addProp({{outer.min.x, y0, outer.min.z}, {outer.max.x, outer.max.y, outer.min.z + t}}, BlockType::RustPlate, true, false, true, regX, regZ);
        w.addProp({{outer.min.x, y0, outer.max.z - t}, {outer.max.x, outer.max.y, outer.max.z}}, BlockType::RustPlate, true, false, true, regX, regZ);
        lp.hingePos = {outer.max.x, y0 + 0.03f, outer.min.z + t};
        lp.closedYaw = -PI * 0.5f;
        lp.openSign = 1.0f;
    } else if (normalX < 0) {
        w.addProp({{outer.max.x - t, y0, outer.min.z}, {outer.max.x, outer.max.y, outer.max.z}}, BlockType::RustPlate, true, false, true, regX, regZ);
        w.addProp({{outer.min.x, y0, outer.min.z}, {outer.max.x, outer.max.y, outer.min.z + t}}, BlockType::RustPlate, true, false, true, regX, regZ);
        w.addProp({{outer.min.x, y0, outer.max.z - t}, {outer.max.x, outer.max.y, outer.max.z}}, BlockType::RustPlate, true, false, true, regX, regZ);
        lp.hingePos = {outer.min.x, y0 + 0.03f, outer.max.z - t};
        lp.closedYaw = PI * 0.5f;
        lp.openSign = 1.0f;
    } else if (normalZ > 0) {
        w.addProp({{outer.min.x, y0, outer.min.z}, {outer.max.x, outer.max.y, outer.min.z + t}}, BlockType::RustPlate, true, false, true, regX, regZ);
        w.addProp({{outer.min.x, y0, outer.min.z}, {outer.min.x + t, outer.max.y, outer.max.z}}, BlockType::RustPlate, true, false, true, regX, regZ);
        w.addProp({{outer.max.x - t, y0, outer.min.z}, {outer.max.x, outer.max.y, outer.max.z}}, BlockType::RustPlate, true, false, true, regX, regZ);
        lp.hingePos = {outer.min.x + t, y0 + 0.03f, outer.max.z};
        lp.closedYaw = 0.0f;
        lp.openSign = -1.0f;
    } else {
        w.addProp({{outer.min.x, y0, outer.max.z - t}, {outer.max.x, outer.max.y, outer.max.z}}, BlockType::RustPlate, true, false, true, regX, regZ);
        w.addProp({{outer.min.x, y0, outer.min.z}, {outer.min.x + t, outer.max.y, outer.max.z}}, BlockType::RustPlate, true, false, true, regX, regZ);
        w.addProp({{outer.max.x - t, y0, outer.min.z}, {outer.max.x, outer.max.y, outer.max.z}}, BlockType::RustPlate, true, false, true, regX, regZ);
        lp.hingePos = {outer.max.x - t, y0 + 0.03f, outer.min.z};
        lp.closedYaw = PI;
        lp.openSign = -1.0f;
    }
    lockers.push_back(lp);
    AABB lockAdj{};
    bool hasLockAdj = findAdjacentFloorZone(w, outer, normalX, normalZ, spawnPos, lockAdj);
    lootSurfaces.push_back({
        LootSource::Locker,
        {{lp.interiorBox.min.x + 0.04f, y0 + 0.03f, lp.interiorBox.min.z + 0.04f},
         {lp.interiorBox.max.x - 0.04f, lp.interiorBox.max.y - 0.04f, lp.interiorBox.max.z - 0.04f}},
        hasLockAdj, lockAdj, regX, regZ
    });
}

void placeRatBurrow(WorldGrid& w, std::vector<RatBurrowPlacement>& burrows,
                    float wallX, float wallZ, int normalX, int normalZ,
                    float floorY, int regX, int regZ, const Vec3& spawnPos, Rng& rng) {
    if (std::abs(wallX - spawnPos.x) < 3.6f && std::abs(wallZ - spawnPos.z) < 3.6f) return;
    if (wallX >= spawnPos.x - 4.5f && wallX <= spawnPos.x + 6.5f &&
        wallZ >= spawnPos.z - 4.7f && wallZ <= spawnPos.z + 4.3f) return;

    int backX = static_cast<int>(std::floor(wallX - normalX * 0.25f));
    int backZ = static_cast<int>(std::floor(wallZ - normalZ * 0.25f));
    int frontX = static_cast<int>(std::floor(wallX + normalX * 0.35f));
    int frontZ = static_cast<int>(std::floor(wallZ + normalZ * 0.35f));
    int iy = static_cast<int>(std::floor(floorY + 0.15f));
    if (w.getBlock(backX, iy, backZ) == BlockType::Air) return;
    if (w.getBlock(frontX, iy, frontZ) != BlockType::Air) return;
    if (!w.getCell(frontX, iy - 1, frontZ).isSolid()) return;

    Vec3 pos{wallX + normalX * 0.012f, floorY, wallZ + normalZ * 0.012f};
    for (const auto& b : burrows) {
        if (lengthSq(b.pos - pos) < 6.0f * 6.0f) return;
    }

    AABB clearance{{pos.x - 0.36f, floorY + 0.02f, pos.z - 0.36f},
                   {pos.x + 0.36f, floorY + 0.48f, pos.z + 0.36f}};
    for (const auto& pc : w.propColliders()) {
        if (clearance.intersects(pc)) return;
    }

    float holeW = 0.44f, holeH = 0.38f, rimT = 0.05f;
    if (normalX != 0) {
        float x0 = wallX, x1 = wallX + normalX * 0.045f;
        float xMin = std::min(x0, x1), xMax = std::max(x0, x1);
        float xRim = wallX + normalX * 0.075f;
        float rMin = std::min(x0, xRim), rMax = std::max(x0, xRim);
        w.addProp({{xMin, floorY, wallZ - holeW * 0.5f}, {xMax, floorY + holeH, wallZ + holeW * 0.5f}},
                  BlockType::DarkSteel, false, false, true, regX, regZ);
        w.addProp({{rMin, floorY + holeH, wallZ - holeW * 0.5f - rimT}, {rMax, floorY + holeH + rimT, wallZ + holeW * 0.5f + rimT}},
                  BlockType::SewerBrick, false, false, true, regX, regZ);
        w.addProp({{rMin, floorY, wallZ - holeW * 0.5f - rimT}, {rMax, floorY + holeH, wallZ - holeW * 0.5f}},
                  BlockType::SewerBrick, false, false, true, regX, regZ);
        w.addProp({{rMin, floorY, wallZ + holeW * 0.5f}, {rMax, floorY + holeH, wallZ + holeW * 0.5f + rimT}},
                  BlockType::SewerBrick, false, false, true, regX, regZ);
    } else {
        float z0 = wallZ, z1 = wallZ + normalZ * 0.045f;
        float zMin = std::min(z0, z1), zMax = std::max(z0, z1);
        float zRim = wallZ + normalZ * 0.075f;
        float rMin = std::min(z0, zRim), rMax = std::max(z0, zRim);
        w.addProp({{wallX - holeW * 0.5f, floorY, zMin}, {wallX + holeW * 0.5f, floorY + holeH, zMax}},
                  BlockType::DarkSteel, false, false, true, regX, regZ);
        w.addProp({{wallX - holeW * 0.5f - rimT, floorY + holeH, rMin}, {wallX + holeW * 0.5f + rimT, floorY + holeH + rimT, rMax}},
                  BlockType::SewerBrick, false, false, true, regX, regZ);
        w.addProp({{wallX - holeW * 0.5f - rimT, floorY, rMin}, {wallX - holeW * 0.5f, floorY + holeH, rMax}},
                  BlockType::SewerBrick, false, false, true, regX, regZ);
        w.addProp({{wallX + holeW * 0.5f, floorY, rMin}, {wallX + holeW * 0.5f + rimT, floorY + holeH, rMax}},
                  BlockType::SewerBrick, false, false, true, regX, regZ);
    }

    uint64_t bSeed = (static_cast<uint64_t>(rng.nextU32()) << 32) | static_cast<uint64_t>(rng.nextU32());
    burrows.push_back({pos, normalX, normalZ, floorY, bSeed, regX, regZ});
}

void populateCorridor(WorldGrid& w, const CorridorSegment& seg,
                      std::vector<PointLight3D>& lights,
                      std::vector<LockerPlacement>& lockers,
                      std::vector<DoubleCabinetPlacement>& cabinets,
                      std::vector<LootSurface>& lootSurfaces,
                      std::vector<RatBurrowPlacement>& ratBurrows,
                      std::vector<PipeHazardPlacement>& pipeHazards,
                      int& steamLeaksCreated, int& gasLeaksCreated,
                      const Vec3& spawnPos, const GameSettings& settings, Rng& rng) {
    int minX = std::min(seg.x0, seg.x1);
    int maxX = std::max(seg.x0, seg.x1);
    int minZ = std::min(seg.z0, seg.z1);
    int maxZ = std::max(seg.z0, seg.z1);

    const int h = std::clamp(seg.height, 3, 6);
    const float lampSkipChance = (seg.zone == UtilityZone::BlackoutDark) ? 0.58f : 0.0f;
    const float burrowChance = (seg.zone == UtilityZone::ClutteredBurrows)
                                   ? std::min(0.95f, settings.ratBurrowSpawnChance * 2.2f)
                                   : settings.ratBurrowSpawnChance;
    const int burrowStep = (seg.zone == UtilityZone::ClutteredBurrows) ? 7 : 12;

    // For 2m corridors, pick ONE consistent wall side for furniture so opposing cabinets never choke the passage
    const bool narrowSingleSide = rng.chance(0.5f);

    (void)pipeHazards;
    (void)steamLeaksCreated;
    (void)gasLeaksCreated;

    if (seg.alongX) {
        float zNorthWall = static_cast<float>(minZ);
        float zSouthWall = static_cast<float>(minZ + seg.width);

        // Overhead ceiling lights for tall wide TechHalls (width >= 5), wall lamps for normal corridors
        int lampStep = (seg.zone == UtilityZone::BlackoutDark) ? rng.rangeInt(16, 22) : rng.rangeInt(12, 17);
        bool side = rng.chance(0.5f);
        for (int x = minX + 4; x <= maxX - 4; x += lampStep) {
            if (!rng.chance(lampSkipChance)) {
                if (seg.width >= 5) {
                    float cz = 0.5f * (zNorthWall + zSouthWall);
                    float cy = static_cast<float>(FLOOR_Y + h) - 0.18f;
                    w.addProp({{x + 0.15f, cy - 0.06f, cz - 0.30f}, {x + 0.85f, cy + 0.04f, cz + 0.30f}},
                              BlockType::ReactorGlow, false, true, true, seg.regX, seg.regZ);
                    PointLight3D pl;
                    pl.pos = {x + 0.5f, cy - 0.25f, cz};
                    pl.color = {settings.lampColorR, settings.lampColorG, settings.lampColorB};
                    pl.radius = settings.lampRadius * 1.15f;
                    pl.intensity = (seg.zone == UtilityZone::BlackoutDark) ? settings.lampIntensity * 0.60f : settings.lampIntensity * 1.10f;
                    pl.flickers = (seg.zone == UtilityZone::BlackoutDark);
                    pl.flickerPhase = std::fmod(std::abs(x * 0.37f + cz * 0.53f), 6.28f);
                    pl.regX = seg.regX; pl.regZ = seg.regZ;
                    lights.push_back(pl);
                } else {
                    if (side) placeWallLamp(w, lights, x + 0.5f, zNorthWall, 0, 1, seg.regX, seg.regZ, settings, seg.zone, h);
                    else      placeWallLamp(w, lights, x + 0.5f, zSouthWall, 0, -1, seg.regX, seg.regZ, settings, seg.zone, h);
                }
            }
            if (rng.chance(0.35f)) side = !side;
        }

        if (seg.width >= 2) {
            int step = (seg.zone == UtilityZone::ClutteredBurrows)
                           ? rng.rangeInt(4, 6)
                           : ((seg.width >= 3) ? rng.rangeInt(5, 8) : rng.rangeInt(9, 14));
            for (int x = minX + 3; x <= maxX - 3; x += step) {
                bool north = (seg.width == 2) ? narrowSingleSide : rng.chance(0.5f);
                float wz = north ? zNorthWall : zSouthWall;
                int nz = north ? 1 : -1;
                int wallCheckZ = north ? (minZ - 1) : (minZ + seg.width);
                if (w.getBlock(x, FLOOR_Y, wallCheckZ) == BlockType::Air ||
                    w.getBlock(x - 1, FLOOR_Y, wallCheckZ) == BlockType::Air ||
                    w.getBlock(x + 1, FLOOR_Y, wallCheckZ) == BlockType::Air) {
                    continue;
                }

                int roll = rng.rangeInt(0, 9);
                if (seg.width == 2) {
                    if (roll < 5) placeMetalCabinet(w, cabinets, lootSurfaces, x + 0.5f, wz, 0, nz, seg.regX, seg.regZ, spawnPos, rng);
                    else placeShelvingRack(w, lootSurfaces, x + 0.5f, wz, 0, nz, seg.regX, seg.regZ, spawnPos, rng);
                } else {
                    if (roll < 4) placeWoodenCrates(w, lootSurfaces, x + 0.5f, wz, 0, nz, seg.regX, seg.regZ, spawnPos, rng, h);
                    else if (roll < 7) {
                        if (rng.chance(0.25f)) placeHideableLocker(w, lockers, lootSurfaces, x + 0.5f, wz, 0, nz, seg.regX, seg.regZ, spawnPos);
                        else placeMetalCabinet(w, cabinets, lootSurfaces, x + 0.5f, wz, 0, nz, seg.regX, seg.regZ, spawnPos, rng);
                    } else placeShelvingRack(w, lootSurfaces, x + 0.5f, wz, 0, nz, seg.regX, seg.regZ, spawnPos, rng);
                }
            }
        }
        if (burrowChance > 0.0001f) {
            for (int x = minX + 5; x <= maxX - 5; x += burrowStep) {
                if (!rng.chance(burrowChance)) continue;
                bool north = rng.chance(0.5f);
                float wz = north ? zNorthWall : zSouthWall;
                int nz = north ? 1 : -1;
                placeRatBurrow(w, ratBurrows, x + 0.5f, wz, 0, nz, static_cast<float>(FLOOR_Y), seg.regX, seg.regZ, spawnPos, rng);
            }
        }
    } else {
        float xWestWall = static_cast<float>(minX);
        float xEastWall = static_cast<float>(minX + seg.width);

        int lampStep = (seg.zone == UtilityZone::BlackoutDark) ? rng.rangeInt(16, 22) : rng.rangeInt(12, 17);
        bool side = rng.chance(0.5f);
        for (int z = minZ + 4; z <= maxZ - 4; z += lampStep) {
            if (!rng.chance(lampSkipChance)) {
                if (seg.width >= 5) {
                    float cx = 0.5f * (xWestWall + xEastWall);
                    float cy = static_cast<float>(FLOOR_Y + h) - 0.18f;
                    w.addProp({{cx - 0.30f, cy - 0.06f, z + 0.15f}, {cx + 0.30f, cy + 0.04f, z + 0.85f}},
                              BlockType::ReactorGlow, false, true, true, seg.regX, seg.regZ);
                    PointLight3D pl;
                    pl.pos = {cx, cy - 0.25f, z + 0.5f};
                    pl.color = {settings.lampColorR, settings.lampColorG, settings.lampColorB};
                    pl.radius = settings.lampRadius * 1.15f;
                    pl.intensity = (seg.zone == UtilityZone::BlackoutDark) ? settings.lampIntensity * 0.60f : settings.lampIntensity * 1.10f;
                    pl.flickers = (seg.zone == UtilityZone::BlackoutDark);
                    pl.flickerPhase = std::fmod(std::abs(cx * 0.37f + z * 0.53f), 6.28f);
                    pl.regX = seg.regX; pl.regZ = seg.regZ;
                    lights.push_back(pl);
                } else {
                    if (side) placeWallLamp(w, lights, xWestWall, z + 0.5f, 1, 0, seg.regX, seg.regZ, settings, seg.zone, h);
                    else      placeWallLamp(w, lights, xEastWall, z + 0.5f, -1, 0, seg.regX, seg.regZ, settings, seg.zone, h);
                }
            }
            if (rng.chance(0.35f)) side = !side;
        }

        if (seg.width >= 2) {
            int step = (seg.zone == UtilityZone::ClutteredBurrows)
                           ? rng.rangeInt(4, 6)
                           : ((seg.width >= 3) ? rng.rangeInt(5, 8) : rng.rangeInt(9, 14));
            for (int z = minZ + 3; z <= maxZ - 3; z += step) {
                bool west = (seg.width == 2) ? narrowSingleSide : rng.chance(0.5f);
                float wx = west ? xWestWall : xEastWall;
                int nx = west ? 1 : -1;
                int wallCheckX = west ? (minX - 1) : (minX + seg.width);
                if (w.getBlock(wallCheckX, FLOOR_Y, z) == BlockType::Air ||
                    w.getBlock(wallCheckX, FLOOR_Y, z - 1) == BlockType::Air ||
                    w.getBlock(wallCheckX, FLOOR_Y, z + 1) == BlockType::Air) {
                    continue;
                }

                int roll = rng.rangeInt(0, 9);
                if (seg.width == 2) {
                    if (roll < 5) placeMetalCabinet(w, cabinets, lootSurfaces, wx, z + 0.5f, nx, 0, seg.regX, seg.regZ, spawnPos, rng);
                    else placeShelvingRack(w, lootSurfaces, wx, z + 0.5f, nx, 0, seg.regX, seg.regZ, spawnPos, rng);
                } else {
                    if (roll < 4) placeWoodenCrates(w, lootSurfaces, wx, z + 0.5f, nx, 0, seg.regX, seg.regZ, spawnPos, rng, h);
                    else if (roll < 7) {
                        if (rng.chance(0.25f)) placeHideableLocker(w, lockers, lootSurfaces, wx, z + 0.5f, nx, 0, seg.regX, seg.regZ, spawnPos);
                        else placeMetalCabinet(w, cabinets, lootSurfaces, wx, z + 0.5f, nx, 0, seg.regX, seg.regZ, spawnPos, rng);
                    } else placeShelvingRack(w, lootSurfaces, wx, z + 0.5f, nx, 0, seg.regX, seg.regZ, spawnPos, rng);
                }
            }
        }
        if (burrowChance > 0.0001f) {
            for (int z = minZ + 5; z <= maxZ - 5; z += burrowStep) {
                if (!rng.chance(burrowChance)) continue;
                bool west = rng.chance(0.5f);
                float wx = west ? xWestWall : xEastWall;
                int nx = west ? 1 : -1;
                placeRatBurrow(w, ratBurrows, wx, z + 0.5f, nx, 0, static_cast<float>(FLOOR_Y), seg.regX, seg.regZ, spawnPos, rng);
            }
        }
    }
}

void buildStarterRoom(MegaResult& state, const GameSettings& settings) {
    // Starter Room placed near one of the 4 crossroads from UtilityMacroPlan
    int sx0 = 55;
    int sz0 = 55;
    int regX = 0;
    int regZ = 0;
    if (state.utilityMacroPlan) {
        sx0 = state.utilityMacroPlan->starterRoom.x0;
        sz0 = state.utilityMacroPlan->starterRoom.z0;
        regX = state.utilityMacroPlan->starterRoom.regX;
        regZ = state.utilityMacroPlan->starterRoom.regZ;
    }
    const int dx = sx0 - 55;
    const int dz = sz0 - 55;
    const float fdx = static_cast<float>(dx);
    const float fdz = static_cast<float>(dz);

    auto& w = state.world;
    w.fillBox(54 + dx, FLOOR_Y - 1, 54 + dz, 62 + dx, FLOOR_Y + CEIL_H, 61 + dz, BlockType::Concrete);
    w.fillBox(55 + dx, FLOOR_Y, 55 + dz, 60 + dx, FLOOR_Y + CEIL_H - 1, 60 + dz, BlockType::Air);
    w.fillBox(55 + dx, FLOOR_Y - 1, 55 + dz, 60 + dx, FLOOR_Y - 1, 60 + dz, BlockType::TechPanel);
    w.fillBox(55 + dx, FLOOR_Y + CEIL_H, 55 + dz, 60 + dx, FLOOR_Y + CEIL_H, 60 + dz, BlockType::DarkSteel);

    // 1m x 2m Doorway on East wall opening directly into the adjacent vertical main artery
    w.fillBox(61 + dx, FLOOR_Y, 58 + dz, 62 + dx, FLOOR_Y + 1, 58 + dz, BlockType::Air);
    w.fillBox(61 + dx, FLOOR_Y - 1, 58 + dz, 62 + dx, FLOOR_Y - 1, 58 + dz, BlockType::TechPanel);

    // 1) Table against West wall
    w.addProp({{55.15f + fdx, 1.76f, 57.00f + fdz}, {56.15f + fdx, 1.84f, 58.80f + fdz}}, BlockType::HazardStripe, true, false, true, regX, regZ);
    w.addProp({{55.20f + fdx, 1.00f, 57.05f + fdz}, {55.30f + fdx, 1.76f, 57.15f + fdz}}, BlockType::Grate, true, false, true, regX, regZ);
    w.addProp({{56.00f + fdx, 1.00f, 57.05f + fdz}, {56.10f + fdx, 1.76f, 57.15f + fdz}}, BlockType::Grate, true, false, true, regX, regZ);
    w.addProp({{55.20f + fdx, 1.00f, 58.65f + fdz}, {55.30f + fdx, 1.76f, 58.75f + fdz}}, BlockType::Grate, true, false, true, regX, regZ);
    w.addProp({{56.00f + fdx, 1.00f, 58.65f + fdz}, {56.10f + fdx, 1.76f, 58.75f + fdz}}, BlockType::Grate, true, false, true, regX, regZ);

    // 2) Hollow Openable Food/Water Cabinet against North wall
    w.addProp({{57.30f + fdx, 1.00f, 55.05f + fdz}, {58.70f + fdx, 2.85f, 55.13f + fdz}}, BlockType::RustPlate, true, false, true, regX, regZ);
    w.addProp({{57.30f + fdx, 1.00f, 55.05f + fdz}, {57.38f + fdx, 2.85f, 56.05f + fdz}}, BlockType::RustPlate, true, false, true, regX, regZ);
    w.addProp({{58.62f + fdx, 1.00f, 55.05f + fdz}, {58.70f + fdx, 2.85f, 56.05f + fdz}}, BlockType::RustPlate, true, false, true, regX, regZ);
    w.addProp({{57.30f + fdx, 2.77f, 55.05f + fdz}, {58.70f + fdx, 2.85f, 56.05f + fdz}}, BlockType::RustPlate, false, false, true, regX, regZ);
    w.addProp({{57.30f + fdx, 1.00f, 55.05f + fdz}, {58.70f + fdx, 1.08f, 56.05f + fdz}}, BlockType::RustPlate, false, false, true, regX, regZ);
    w.addProp({{57.38f + fdx, 1.58f, 55.13f + fdz}, {58.62f + fdx, 1.64f, 56.00f + fdz}}, BlockType::Grate, false, false, true, regX, regZ);
    w.addProp({{57.38f + fdx, 2.10f, 55.13f + fdz}, {58.62f + fdx, 2.16f, 56.00f + fdz}}, BlockType::Grate, false, false, true, regX, regZ);

    // 3) Wall lamp inside starter room (ignore 7.5m dedupe so corridor lamps never black out starter room!)
    placeWallLamp(w, state.pointLights, 58.0f + fdx, 61.0f + fdz, 0, -1, regX, regZ, settings,
                  UtilityZone::EmergencyAmber, CEIL_H, true);
}

} // namespace mega::gen_detail
