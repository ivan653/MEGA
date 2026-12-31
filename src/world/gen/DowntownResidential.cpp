#include "world/gen/DowntownInternal.hpp"
#include "world/gen/TileSetConfig.hpp"
#include <algorithm>
#include <cmath>

namespace mega::downtown {

namespace {

inline bool inReg(int x, int z, int rx0, int rx1, int rz0, int rz1) {
    return x >= rx0 && x < rx1 && z >= rz0 && z < rz1;
}

// Local architectural frame for a residential building section:
// - fwd runs from street facade (0) into the building toward courtyard (D-1)
// - rt runs laterally centered on the 3.0m stairwell (rt in [-1.5 .. +1.5])
struct SectionFrame {
    MegaResult& state;
    int entryX = 0;
    int entryZ = 0;
    int fX = 0, fZ = 1;
    int rX = -1, rZ = 0;
    int rx0 = 0, rx1 = 0, rz0 = 0, rz1 = 0;
    int regX = 0, regZ = 0;

    void toWorld(int fwd, int rt, int& wx, int& wz) const {
        wx = entryX + fX * fwd + rX * rt;
        wz = entryZ + fZ * fwd + rZ * rt;
    }

    void setVoxel(int fwd, int y, int rt, BlockType bt, bool halfSlab = false) const {
        int wx, wz;
        toWorld(fwd, rt, wx, wz);
        if (!inReg(wx, wz, rx0, rx1, rz0, rz1)) return;
        state.world.setBlock(wx, y, wz, bt, halfSlab);
    }

    Vec3 toWorldF(float fwd, float y, float rt) const {
        float ox = static_cast<float>(entryX) + 0.5f;
        float oz = static_cast<float>(entryZ) + 0.5f;
        return {
            ox + static_cast<float>(fX) * fwd + static_cast<float>(rX) * rt,
            y,
            oz + static_cast<float>(fZ) * fwd + static_cast<float>(rZ) * rt
        };
    }

    void addProp(float f0, float y0, float r0, float f1, float y1, float r1,
                 BlockType mat, bool collidable = true, bool emissive = false) const {
        Vec3 a = toWorldF(f0, y0, r0);
        Vec3 b = toWorldF(f1, y1, r1);
        AABB box{
            {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)},
            {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}
        };
        float cx = (box.min.x + box.max.x) * 0.5f;
        float cz = (box.min.z + box.max.z) * 0.5f;
        if (!inReg(static_cast<int>(std::floor(cx)), static_cast<int>(std::floor(cz)),
                   rx0, rx1, rz0, rz1)) {
            return;
        }
        state.world.addProp(box, mat, collidable, emissive, false, regX, regZ);
    }

    // Thin partition wall along constant fwd (spanning r0..r1) with optional doorway [doorR0..doorR1]
    // halfT = 0.06f (0.12m partition) or 0.10f (0.20m party wall)
    void addWallAlongR(float fCenter, int floorY, float r0, float r1,
                       float doorR0, float doorR1, BlockType lowerMat, BlockType upperMat,
                       float halfT = 0.06f) const {
        float a0 = std::min(r0, r1);
        float a1 = std::max(r0, r1);
        float d0 = std::min(doorR0, doorR1);
        float d1 = std::max(doorR0, doorR1);
        float f0 = fCenter - halfT;
        float f1 = fCenter + halfT;
        float yBase = static_cast<float>(floorY);

        auto seg = [&](float ra, float rb) {
            if (rb - ra < 0.06f) return;
            if (lowerMat == upperMat) {
                addProp(f0, yBase, ra, f1, yBase + 3.00f, rb, upperMat, true);
            } else {
                addProp(f0, yBase, ra, f1, yBase + 1.10f, rb, lowerMat, true);
                addProp(f0, yBase + 1.10f, ra, f1, yBase + 3.00f, rb, upperMat, true);
            }
        };

        if (d1 > d0 && d0 >= a0 && d1 <= a1) {
            seg(a0, d0);
            seg(d1, a1);
            addProp(f0, yBase + 2.15f, d0, f1, yBase + 3.00f, d1, upperMat, true);
        } else {
            seg(a0, a1);
        }
    }

    // Thin partition wall along constant rt (spanning f0..f1) with optional doorway [doorF0..doorF1]
    // halfT = 0.06f (0.12m partition) or 0.10f (0.20m party wall)
    void addWallAlongF(float rCenter, int floorY, float f0, float f1,
                       float doorF0, float doorF1, BlockType lowerMat, BlockType upperMat,
                       float halfT = 0.06f) const {
        float a0 = std::min(f0, f1);
        float a1 = std::max(f0, f1);
        float d0 = std::min(doorF0, doorF1);
        float d1 = std::max(doorF0, doorF1);
        float r0 = rCenter - halfT;
        float r1 = rCenter + halfT;
        float yBase = static_cast<float>(floorY);

        auto seg = [&](float fa, float fb) {
            if (fb - fa < 0.06f) return;
            if (lowerMat == upperMat) {
                addProp(fa, yBase, r0, fb, yBase + 3.00f, r1, upperMat, true);
            } else {
                addProp(fa, yBase, r0, fb, yBase + 1.10f, r1, lowerMat, true);
                addProp(fa, yBase + 1.10f, r0, fb, yBase + 3.00f, r1, upperMat, true);
            }
        };

        if (d1 > d0 && d0 >= a0 && d1 <= a1) {
            seg(a0, d0);
            seg(d1, a1);
            addProp(d0, yBase + 2.15f, r0, d1, yBase + 3.00f, r1, upperMat, true);
        } else {
            seg(a0, a1);
        }
    }

    void addDoor(int fwd, int rt, int floorY, float yaw, bool locked) const {
        int wx, wz;
        toWorld(fwd, rt, wx, wz);
        RoomDoorPlacement rd;
        rd.hingePos = {static_cast<float>(wx), static_cast<float>(floorY), static_cast<float>(wz)};
        rd.closedYaw = yaw;
        rd.openSign = 1.0f;
        rd.width = 1.0f;
        rd.height = 2.0f;
        rd.locked = locked;
        rd.regX = regX;
        rd.regZ = regZ;
        state.roomDoors.push_back(rd);
    }

    void addCeilingLamp(float fwd, int floorY, float rt, bool emitLight, float radius = 9.0f) const {
        float yb = static_cast<float>(floorY);
        addProp(fwd - 0.04f, yb + 2.84f, rt - 0.04f, fwd + 0.04f, yb + 3.00f, rt + 0.04f, BlockType::DarkSteel, false);
        addProp(fwd - 0.11f, yb + 2.70f, rt - 0.11f, fwd + 0.11f, yb + 2.86f, rt + 0.11f, BlockType::WarmBulb, false, true);
        if (emitLight) {
            Vec3 wp = toWorldF(fwd, yb + 2.50f, rt);
            if (!inReg(static_cast<int>(std::floor(wp.x)), static_cast<int>(std::floor(wp.z)),
                       rx0, rx1, rz0, rz1)) {
                return;
            }
            PointLight3D pl;
            pl.pos = wp;
            pl.color = {1.00f, 0.86f, 0.60f};
            pl.radius = radius;
            pl.intensity = 1.05f;
            pl.flickers = false;
            pl.regX = regX;
            pl.regZ = regZ;
            state.pointLights.push_back(pl);
        }
    }

    // Builds the 3.0m x 5.0m (15.0 m^2) stairwell core at fwd=[0..4], rt=[-1..1]
    void buildStairwellFloor(int f, int startFloor, int floorY, BlockType floorMat,
                             BlockType lowerWallMat, BlockType upperWallMat) const {
        float yb = static_cast<float>(floorY);
        // Shell & landing windows (street facade fwd=0, rt=-1..1)
        for (int dy = 0; dy < FLOOR_HEIGHT; ++dy) {
            int y = floorY + dy;
            BlockType wm = (dy < 2) ? lowerWallMat : upperWallMat;
            for (int fwd = 0; fwd <= 4; ++fwd) {
                for (int rt = -1; rt <= 1; ++rt) {
                    bool isWindow = (fwd == 0 && (dy == 2 || dy == 3));
                    if (isWindow) {
                        setVoxel(fwd, y, rt, BlockType::Glass);
                    } else if (fwd == 0) {
                        setVoxel(fwd, y, rt, BlockType::Concrete);
                    } else {
                        setVoxel(fwd, y, rt, BlockType::Air);
                    }
                }
                setVoxel(fwd, y, -2, (fwd == 0) ? BlockType::Concrete : wm);
                setVoxel(fwd, y,  2, (fwd == 0) ? BlockType::Concrete : wm);
            }
        }

        // Floor landing slab at fwd=3..4 (leave fwd=1..2 open for stair flights on f > startFloor)
        for (int fwd = 1; fwd <= 4; ++fwd) {
            for (int rt = -1; rt <= 1; ++rt) {
                if (f == startFloor || fwd >= 3) {
                    setVoxel(fwd, floorY - 1, rt, floorMat);
                }
            }
        }

        // Mid-landing at y = floorY + 2.0 flush with street window (fwd = 0.50..1.75, rt = -1.50..+1.50)
        addProp(0.50f, yb + 1.82f, -1.50f, 1.75f, yb + 2.00f, 1.50f, BlockType::Concrete, true);
        addProp(0.45f, yb + 2.02f, -1.35f, 0.70f, yb + 2.10f, 1.35f, BlockType::WhitePaint, true);
        addProp(0.48f, yb + 2.12f, -0.90f, 0.66f, yb + 2.68f, 0.90f, BlockType::DarkSteel, true);

        // Two 1.25m parallel flights of 8 steps (0.25m rise x 0.28m run) between fwd=1.75 and fwd=4.00
        for (int s = 0; s < 8; ++s) {
            float f1 = 4.00f - static_cast<float>(s) * 0.28f;
            float f0 = f1 - 0.28f;
            float yTop = yb + static_cast<float>(s + 1) * 0.25f;
            float yBot = std::max(yb, yTop - 0.40f);
            addProp(f0, yBot, -1.45f, f1, yTop, -0.15f, BlockType::Concrete, true);
            if ((s & 1) == 0) {
                addProp(f0 + 0.11f, yTop, -0.16f, f0 + 0.17f, yTop + 0.90f, -0.10f, BlockType::DarkSteel, false);
            }
            addProp(f0, yTop + 0.88f, -0.18f, f1, yTop + 0.94f, -0.09f, BlockType::DarkSteel, false);

            float uf0 = 1.75f + static_cast<float>(s) * 0.28f;
            float uf1 = uf0 + 0.28f;
            float uyTop = yb + 2.00f + static_cast<float>(s + 1) * 0.25f;
            float uyBot = uyTop - 0.40f;
            addProp(uf0, uyBot, 0.15f, uf1, uyTop, 1.45f, BlockType::Concrete, true);
            if ((s & 1) == 0) {
                addProp(uf0 + 0.11f, uyTop, 0.10f, uf0 + 0.17f, uyTop + 0.90f, 0.16f, BlockType::DarkSteel, false);
            }
            addProp(uf0, uyTop + 0.88f, 0.09f, uf1, uyTop + 0.94f, 0.18f, BlockType::DarkSteel, false);
        }

        // Ground-floor entrance doorway + mailboxes + electrical panel + wall sconce
        if (f == 0) {
            for (int dy = 0; dy < 3; ++dy) {
                setVoxel(0, floorY + dy, 0, BlockType::Air);
            }
            float yawFwd = (fX != 0) ? 1.570796f : 0.0f;
            addDoor(0, 0, floorY, yawFwd, false);
            addProp(3.10f, yb + 1.05f, -1.48f, 4.10f, yb + 1.85f, -1.30f, BlockType::DarkSteel, true);
            addProp(3.15f, yb + 1.12f, -1.32f, 4.05f, yb + 1.78f, -1.26f, BlockType::RustPlate, false);
        }
        addProp(3.20f, yb + 1.25f, 1.32f, 3.75f, yb + 1.95f, 1.48f, BlockType::DarkSteel, true);
        addProp(3.32f, yb + 1.50f, 1.28f, 3.63f, yb + 1.70f, 1.34f, BlockType::HazardStripe, false);
        addCeilingLamp(4.20f, floorY, 0.0f, (f == startFloor || (f % 2 == 0 && f < 8)), 10.0f);
    }

    // Builds the 6.0m x 5.0m (30.0 m^2) stairwell + 2.0x2.0m elevator core at fwd=[0..4], rt=[-3..+3]
    void buildWideStairwellElevatorFloor(int f, int startFloor, int floorY, BlockType floorMat,
                                         BlockType lowerWallMat, BlockType upperWallMat) const {
        float yb = static_cast<float>(floorY);
        // Shell & landing windows (street facade fwd=0, rt=-3..+3)
        for (int dy = 0; dy < FLOOR_HEIGHT; ++dy) {
            int y = floorY + dy;
            BlockType wm = (dy < 2) ? lowerWallMat : upperWallMat;
            for (int fwd = 0; fwd <= 4; ++fwd) {
                for (int rt = -3; rt <= 3; ++rt) {
                    bool isWindow = (fwd == 0 && (rt == -2 || rt == -1) && (dy == 2 || dy == 3));
                    if (isWindow) {
                        setVoxel(fwd, y, rt, BlockType::Glass);
                    } else if (fwd == 0) {
                        setVoxel(fwd, y, rt, BlockType::Concrete);
                    } else {
                        setVoxel(fwd, y, rt, BlockType::Air);
                    }
                }
                (void)wm;
            }
        }

        // Floor landing slab (leave stair flights rt=-3..-1, fwd=1..3 and elevator shaft rt=1..2, fwd=1..2 open on f > startFloor)
        for (int fwd = 1; fwd <= 4; ++fwd) {
            for (int rt = -3; rt <= 3; ++rt) {
                bool inStairShaft = (fwd >= 1 && fwd <= 3 && rt >= -3 && rt <= -1);
                bool inElevShaft = (fwd >= 1 && fwd <= 2 && rt >= 1 && rt <= 2);
                if (f == startFloor || (!inStairShaft && !inElevShaft)) {
                    setVoxel(fwd, floorY - 1, rt, floorMat);
                }
            }
        }

        // Mid-landing at y = floorY + 2.0 flush with street window (fwd = 0.50..1.75, rt = -2.90..-0.20)
        addProp(0.50f, yb + 1.82f, -2.90f, 1.75f, yb + 2.00f, -0.20f, BlockType::Concrete, true);
        addProp(0.45f, yb + 2.02f, -2.65f, 0.70f, yb + 2.10f, -0.45f, BlockType::WhitePaint, true);
        addProp(0.48f, yb + 2.12f, -2.35f, 0.66f, yb + 2.68f, -0.75f, BlockType::DarkSteel, true);

        // Two 1.25m parallel flights of 8 steps (0.25m rise x 0.28m run) between fwd=1.75 and fwd=4.00
        for (int s = 0; s < 8; ++s) {
            float f1 = 4.00f - static_cast<float>(s) * 0.28f;
            float f0 = f1 - 0.28f;
            float yTop = yb + static_cast<float>(s + 1) * 0.25f;
            float yBot = std::max(yb, yTop - 0.40f);
            // Left flight going UP toward street mid-landing (rt = -2.85 .. -1.60)
            addProp(f0, yBot, -2.85f, f1, yTop, -1.60f, BlockType::Concrete, true);
            if ((s & 1) == 0) {
                addProp(f0 + 0.11f, yTop, -1.61f, f0 + 0.17f, yTop + 0.90f, -1.55f, BlockType::DarkSteel, false);
            }
            addProp(f0, yTop + 0.88f, -1.63f, f1, yTop + 0.94f, -1.54f, BlockType::DarkSteel, false);

            // Right flight going UP toward next floor landing (rt = -1.45 .. -0.20)
            float uf0 = 1.75f + static_cast<float>(s) * 0.28f;
            float uf1 = uf0 + 0.28f;
            float uyTop = yb + 2.00f + static_cast<float>(s + 1) * 0.25f;
            float uyBot = uyTop - 0.40f;
            addProp(uf0, uyBot, -1.45f, uf1, uyTop, -0.20f, BlockType::Concrete, true);
            if ((s & 1) == 0) {
                addProp(uf0 + 0.11f, uyTop, -1.51f, uf0 + 0.17f, uyTop + 0.90f, -1.45f, BlockType::DarkSteel, false);
                addProp(uf0 + 0.11f, uyTop, -0.21f, uf0 + 0.17f, uyTop + 0.90f, -0.15f, BlockType::DarkSteel, false);
            }
            addProp(uf0, uyTop + 0.88f, -1.53f, uf1, uyTop + 0.94f, -1.44f, BlockType::DarkSteel, false);
            addProp(uf0, uyTop + 0.88f, -0.22f, uf1, uyTop + 0.94f, -0.13f, BlockType::DarkSteel, false);
        }

        // 2.0m x 2.0m Elevator shaft (4.0 m^2) at bottom-right: rt = [+0.90..+2.90], fwd = [0.50..2.50]
        addWallAlongF(0.90f, floorY, 0.50f, 2.50f, -1.0f, -1.0f, BlockType::DarkSteel, BlockType::Concrete, 0.08f);
        addWallAlongR(2.50f, floorY, 0.90f, 2.90f, 1.40f, 2.40f, BlockType::DarkSteel, BlockType::Concrete, 0.08f);
        // Elevator door frame & closed steel doors on upper floors (cab rests on startFloor)
        addProp(2.44f, yb, 1.38f, 2.56f, yb + 2.15f, 1.44f, BlockType::DarkSteel, true);
        addProp(2.44f, yb, 2.36f, 2.56f, yb + 2.15f, 2.42f, BlockType::DarkSteel, true);
        if (f > startFloor) {
            addProp(2.46f, yb, 1.44f, 2.54f, yb + 2.12f, 1.89f, BlockType::DarkSteel, true);
            addProp(2.46f, yb, 1.91f, 2.54f, yb + 2.12f, 2.36f, BlockType::DarkSteel, true);
        } else {
            addProp(1.50f, yb + 2.75f, 1.90f, 1.70f, yb + 2.90f, 2.10f, BlockType::WarmBulb, false, true);
        }

        // Ground-floor entrance doorway + mailboxes + electrical panel
        if (f == 0) {
            for (int dy = 0; dy < 3; ++dy) {
                setVoxel(0, floorY + dy, 0, BlockType::Air);
            }
            float yawFwd = (fX != 0) ? 1.570796f : 0.0f;
            addDoor(0, 0, floorY, yawFwd, false);
            addProp(2.80f, yb + 1.05f, 2.72f, 3.80f, yb + 1.85f, 2.90f, BlockType::DarkSteel, true);
            addProp(2.85f, yb + 1.12f, 2.68f, 3.75f, yb + 1.78f, 2.74f, BlockType::RustPlate, false);
        }
        addProp(2.80f, yb + 1.25f, 0.72f, 3.35f, yb + 1.95f, 0.88f, BlockType::DarkSteel, true);
        addProp(2.92f, yb + 1.50f, 0.68f, 3.23f, yb + 1.70f, 0.74f, BlockType::HazardStripe, false);
        addCeilingLamp(3.80f, floorY, 1.20f, (f == startFloor || (f % 2 == 0 && f < 8)), 10.0f);
    }
};

struct AptMaterials {
    BlockType livingFloor = BlockType::WoodWarm;
    BlockType wetFloor    = BlockType::GreyTile;
    BlockType lowerWall   = BlockType::GreenPaint;
    BlockType upperWall   = BlockType::WhitePaint;
    BlockType ceilMat     = BlockType::WhitePaint;
};

AptMaterials resolveAptMaterials(const MegaResult& state) {
    AptMaterials m;
    if (const TileTypeDef* def = state.activeTileSet ? state.activeTileSet->findTile("downtown_apartment") : nullptr) {
        if (!def->variants.empty()) {
            const auto& v = def->variants.front();
            m.livingFloor = v.floorBlock;
            m.lowerWall = v.trimBlock;
            m.upperWall = v.wallBlock;
            m.ceilMat = v.ceilingBlock;
        }
    }
    return m;
}

} // namespace

// 1. Standard 38.0m x 18.0m residential section (1:1 from docs/blueprints/building_blueprint.json):
//    - 0.50m Concrete exterior walls with 0.10m Glass windows, 0.90m sills, and 2.30..3.00m lintels
//    - 8.0m x 8.0m stairwell + elevator core at street facade (z_bp = 9.50..17.50, x_bp = 15.00..23.00)
//    - 2-flight switchback stairs (0.35m rise x 0.40m tread, mid-landing at +2.00m, FloorSlab infills)
//    - 3 spacious apartments per floor (1.5x scaled rooms, clean architecture without placeholder furniture)
void buildStandardPanelSection(MegaResult& state, const DowntownBlock& blk,
                               int entryX, int entryZ, int inDirX, int inDirZ,
                               int startFloor, int rx0, int rx1, int rz0, int rz1,
                               int regX, int regZ) {
    // Check AABB overlap with current 128x128 region so sections straddling a region boundary
    // are completed seamlessly on both sides instead of being sliced open.
    SectionFrame sf{state, entryX, entryZ, inDirX, inDirZ, -inDirZ, inDirX,
                    rx0, rx1, rz0, rz1, regX, regZ};
    Vec3 c0 = sf.toWorldF(-0.5f, 0.0f, -19.5f);
    Vec3 c1 = sf.toWorldF(17.5f, 0.0f,  18.5f);
    int secMinX = static_cast<int>(std::floor(std::min(c0.x, c1.x)));
    int secMaxX = static_cast<int>(std::ceil(std::max(c0.x, c1.x)));
    int secMinZ = static_cast<int>(std::floor(std::min(c0.z, c1.z)));
    int secMaxZ = static_cast<int>(std::ceil(std::max(c0.z, c1.z)));
    if (secMaxX <= rx0 || secMinX >= rx1 || secMaxZ <= rz0 || secMinZ >= rz1) return;

    int centerX = entryX + inDirX * 9;
    int centerZ = entryZ + inDirZ * 9;
    const bool centerInReg = inReg(centerX, centerZ, rx0, rx1, rz0, rz1);
    if (centerInReg) {
        state.downtownStairwellsCreated++;
    }
    const int numFloors = blk.height / FLOOR_HEIGHT;
    const int D = std::clamp(blk.depth, 18, 20);
    const AptMaterials am = resolveAptMaterials(state);

    const TileTypeDef* stairDef = state.activeTileSet ? state.activeTileSet->findTile("downtown_stairwell") : nullptr;
    BlockType stFloor = (stairDef && !stairDef->variants.empty()) ? stairDef->variants.front().floorBlock : BlockType::GreyTile;

    // Map blueprint coordinates (x_bp in [0..38], y_bp in [0..4], z_bp in [0..18])
    // into SectionFrame (fwd = 17.5 - z_bp, rt = x_bp - 19.5)
    auto addBpProp = [&](float x0, float y0, float z0, float x1, float y1, float z1,
                         int floorY, BlockType mat, bool collidable = true, bool emissive = false) {
        float yb = static_cast<float>(floorY);
        sf.addProp(17.5f - z1, yb + y0, x0 - 19.5f,
                   17.5f - z0, yb + y1, x1 - 19.5f,
                   mat, collidable, emissive);
    };

    auto addBpLamp = [&](float x_bp, float z_bp, int floorY, BlockType bulbMat, bool emitLight, float radius = 10.0f) {
        float yb = static_cast<float>(floorY);
        float fwd = 17.5f - z_bp;
        float rt = x_bp - 19.5f;
        sf.addProp(fwd - 0.04f, yb + 2.84f, rt - 0.04f, fwd + 0.04f, yb + 3.00f, rt + 0.04f, BlockType::DarkSteel, false);
        sf.addProp(fwd - 0.11f, yb + 2.70f, rt - 0.11f, fwd + 0.11f, yb + 2.86f, rt + 0.11f, bulbMat, false, true);
        if (emitLight) {
            Vec3 wp = sf.toWorldF(fwd, yb + 2.50f, rt);
            if (inReg(static_cast<int>(std::floor(wp.x)), static_cast<int>(std::floor(wp.z)),
                      rx0, rx1, rz0, rz1)) {
                PointLight3D pl;
                pl.pos = wp;
                pl.color = (bulbMat == BlockType::ReactorGlow) ? Vec3{0.65f, 0.90f, 1.00f} : Vec3{1.00f, 0.86f, 0.60f};
                pl.radius = radius;
                pl.intensity = 1.05f;
                pl.flickers = false;
                pl.regX = regX;
                pl.regZ = regZ;
                state.pointLights.push_back(pl);
            }
        }
    };

    // Orientation-exact door helper: spans from blueprint hinge (xA, zA) to latch (xB, zB)
    auto addBpDoor = [&](float xA, float zA, float xB, float zB, int floorY, bool locked) {
        Vec3 pA = sf.toWorldF(17.5f - zA, static_cast<float>(floorY), xA - 19.5f);
        Vec3 pB = sf.toWorldF(17.5f - zB, static_cast<float>(floorY), xB - 19.5f);
        if (!inReg(static_cast<int>(std::floor(pA.x)), static_cast<int>(std::floor(pA.z)),
                   rx0, rx1, rz0, rz1)) {
            return;
        }
        float dx = pB.x - pA.x;
        float dz = pB.z - pA.z;
        RoomDoorPlacement rd;
        rd.hingePos = pA;
        rd.closedYaw = std::atan2(-dz, dx);
        rd.openSign = 1.0f;
        rd.width = std::sqrt(dx * dx + dz * dz);
        rd.height = 2.15f;
        rd.locked = locked;
        rd.regX = regX;
        rd.regZ = regZ;
        state.roomDoors.push_back(rd);
    };

    for (int f = startFloor; f < numFloors; ++f) {
        int floorY = 1 + f * FLOOR_HEIGHT;
        bool lightApts = (f < 3 || f == numFloors - 1);

        // 1. Voxel envelope: carve 38.0m x 18.0m interior Air, floor slabs, and ceiling slabs
        for (int fwd = 0; fwd < D; ++fwd) {
            for (int rt = -19; rt <= 18; ++rt) {
                int xBp = rt + 19; // 0..37
                int zBp = 17 - fwd; // 0..17 (for D==18)
                bool inStairShaft = (xBp >= 15 && xBp <= 19 && zBp >= 12 && zBp <= 17);
                bool inElevShaft  = (xBp >= 20 && xBp <= 22 && zBp >= 12 && zBp <= 13);

                if (f == startFloor || (!inStairShaft && !inElevShaft)) {
                    bool inCore = (xBp >= 15 && xBp <= 22 && zBp >= 9 && zBp <= 17);
                    bool inWet1 = (xBp >= 6 && xBp <= 14 && zBp >= 12 && zBp <= 17);
                    bool inWet2 = (xBp >= 15 && xBp <= 22 && zBp >= 0 && zBp <= 8);
                    bool inWet3 = (xBp >= 23 && xBp <= 31 && zBp >= 12 && zBp <= 17);
                    BlockType fl = inCore ? stFloor : ((inWet1 || inWet2 || inWet3) ? am.wetFloor : am.livingFloor);
                    sf.setVoxel(fwd, floorY - 1, rt, fl);
                } else {
                    sf.setVoxel(fwd, floorY - 1, rt, BlockType::Air);
                }

                if (f == numFloors - 1 || (!inStairShaft && !inElevShaft)) {
                    sf.setVoxel(fwd, floorY + 3, rt, am.ceilMat);
                }
                for (int dy = 0; dy < 3; ++dy) {
                    sf.setVoxel(fwd, floorY + dy, rt, BlockType::Air);
                }
            }
        }

        // Seal 0.05m gaps between 1.0m voxel shaft cutouts and PropBox stair/elevator walls on upper floors
        if (f > startFloor) {
            addBpProp(15.00f, -1.00f, 12.00f, 15.50f, 0.00f, 18.00f, floorY, stFloor); // West stair wall margin
            addBpProp(19.25f, -1.00f, 12.00f, 20.50f, 0.00f, 14.00f, floorY, stFloor); // Corridor between stairs & elevator
            addBpProp(19.25f, -1.00f, 14.00f, 23.00f, 0.00f, 18.00f, floorY, stFloor); // East of mid-landing & south lobby
            addBpProp(22.50f, -1.00f, 12.00f, 23.00f, 0.00f, 14.00f, floorY, stFloor); // East stairwell wall margin
        }

        // 2. Exterior 0.50m Concrete walls (full 4.0m floor-to-floor height to seal inter-floor slab edge) + 0.10m Glass windows
        auto addFacadeWindowBay = [&](float x0, float x1, float z0, float z1) {
            addBpProp(x0, 0.00f, z0, x1, 0.90f, z1, floorY, BlockType::Concrete);
            addBpProp(x0, 2.30f, z0, x1, 4.00f, z1, floorY, BlockType::Concrete);
            addBpProp(x0, 0.90f, z0 + 0.20f, x1, 2.30f, z0 + 0.30f, floorY, BlockType::Glass);
        };

        // North facade (z_bp = 0.00..0.50)
        addBpProp(0.00f, 0.00f, 0.00f, 3.00f, 4.00f, 0.50f, floorY, BlockType::Concrete);
        addFacadeWindowBay(3.00f, 6.50f, 0.00f, 0.50f);
        addBpProp(6.50f, 0.00f, 0.00f, 11.50f, 4.00f, 0.50f, floorY, BlockType::Concrete);
        addFacadeWindowBay(11.50f, 14.50f, 0.00f, 0.50f);
        addBpProp(14.50f, 0.00f, 0.00f, 19.50f, 4.00f, 0.50f, floorY, BlockType::Concrete);
        addFacadeWindowBay(19.50f, 22.00f, 0.00f, 0.50f);
        addBpProp(22.00f, 0.00f, 0.00f, 24.00f, 4.00f, 0.50f, floorY, BlockType::Concrete);
        addFacadeWindowBay(24.00f, 26.50f, 0.00f, 0.50f);
        addBpProp(26.50f, 0.00f, 0.00f, 31.50f, 4.00f, 0.50f, floorY, BlockType::Concrete);
        addFacadeWindowBay(31.50f, 35.00f, 0.00f, 0.50f);
        addBpProp(35.00f, 0.00f, 0.00f, 38.00f, 4.00f, 0.50f, floorY, BlockType::Concrete);

        // South facade (z_bp = 17.50..18.00, street)
        addBpProp(0.00f, 0.00f, 17.50f, 2.00f, 4.00f, 18.00f, floorY, BlockType::Concrete);
        addFacadeWindowBay(2.00f, 5.00f, 17.50f, 18.00f);
        addBpProp(5.00f, 0.00f, 17.50f, 7.00f, 4.00f, 18.00f, floorY, BlockType::Concrete);
        addFacadeWindowBay(7.00f, 9.50f, 17.50f, 18.00f);
        addBpProp(9.50f, 0.00f, 17.50f, 19.50f, 4.00f, 18.00f, floorY, BlockType::Concrete);
        if (f == 0) {
            addBpProp(19.50f, 2.15f, 17.50f, 21.50f, 4.00f, 18.00f, floorY, BlockType::Concrete);
            addBpDoor(19.50f, 17.75f, 20.50f, 17.75f, floorY, false);
            addBpDoor(21.50f, 17.75f, 20.50f, 17.75f, floorY, false);
        } else {
            addFacadeWindowBay(19.50f, 21.50f, 17.50f, 18.00f);
        }
        addBpProp(21.50f, 0.00f, 17.50f, 28.50f, 4.00f, 18.00f, floorY, BlockType::Concrete);
        addFacadeWindowBay(28.50f, 31.00f, 17.50f, 18.00f);
        addBpProp(31.00f, 0.00f, 17.50f, 33.00f, 4.00f, 18.00f, floorY, BlockType::Concrete);
        addFacadeWindowBay(33.00f, 36.00f, 17.50f, 18.00f);
        addBpProp(36.00f, 0.00f, 17.50f, 38.00f, 4.00f, 18.00f, floorY, BlockType::Concrete);

        // West & East 0.50m exterior walls
        addBpProp(0.00f, 0.00f, 0.50f, 0.50f, 4.00f, 17.50f, floorY, BlockType::Concrete);
        addBpProp(37.50f, 0.00f, 0.50f, 38.00f, 4.00f, 17.50f, floorY, BlockType::Concrete);

        // 3. Structural 0.50m party & stairwell core walls
        addBpProp(9.50f, 0.00f, 0.50f, 10.00f, 3.00f, 9.50f, floorY, BlockType::Concrete);
        addBpProp(28.00f, 0.00f, 0.50f, 28.50f, 3.00f, 9.50f, floorY, BlockType::Concrete);
        addBpProp(10.00f, 0.00f, 9.00f, 18.50f, 3.00f, 9.50f, floorY, BlockType::Concrete);
        addBpProp(18.50f, 2.15f, 9.00f, 19.50f, 3.00f, 9.50f, floorY, BlockType::Concrete);
        addBpProp(19.50f, 0.00f, 9.00f, 28.00f, 3.00f, 9.50f, floorY, BlockType::Concrete);

        // Stairwell West & East 0.50m walls (doorways at z = 10.25..11.25)
        addBpProp(15.00f, 0.00f, 9.50f, 15.50f, 3.00f, 10.25f, floorY, BlockType::Concrete);
        addBpProp(15.00f, 2.15f, 10.25f, 15.50f, 3.00f, 11.25f, floorY, BlockType::Concrete);
        addBpProp(15.00f, 0.00f, 11.25f, 15.50f, 3.00f, 17.50f, floorY, BlockType::Concrete);
        addBpProp(22.50f, 0.00f, 9.50f, 23.00f, 3.00f, 10.25f, floorY, BlockType::Concrete);
        addBpProp(22.50f, 2.15f, 10.25f, 23.00f, 3.00f, 11.25f, floorY, BlockType::Concrete);
        addBpProp(22.50f, 0.00f, 11.25f, 23.00f, 3.00f, 17.50f, floorY, BlockType::Concrete);

        // Elevator shaft (x = 20.50..22.50, z = 11.75..14.00)
        addBpProp(20.50f, 0.00f, 11.75f, 22.50f, 3.00f, 11.90f, floorY, BlockType::Concrete);
        addBpProp(20.50f, 0.00f, 11.90f, 20.65f, 3.00f, 14.00f, floorY, BlockType::Concrete);
        addBpProp(20.65f, 0.00f, 13.85f, 20.95f, 3.00f, 14.00f, floorY, BlockType::Concrete);
        addBpProp(20.95f, 2.15f, 13.85f, 21.95f, 3.00f, 14.00f, floorY, BlockType::Concrete);
        addBpProp(21.95f, 0.00f, 13.85f, 22.50f, 3.00f, 14.00f, floorY, BlockType::Concrete);
        if (f > startFloor) {
            addBpProp(20.95f, 0.00f, 13.89f, 21.44f, 2.15f, 13.96f, floorY, BlockType::DarkSteel);
            addBpProp(21.46f, 0.00f, 13.89f, 21.95f, 2.15f, 13.96f, floorY, BlockType::DarkSteel);
        }

        // 4. 2-flight switchback stairs (x = 15.50..19.25, z = 12.15..17.50, scaled to FLOOR_HEIGHT=4.0m)
        for (int s = 0; s < 5; ++s) {
            float z0 = 12.15f + static_cast<float>(s) * 0.40f;
            float z1 = z0 + 0.40f;
            float yTop = static_cast<float>(s + 1) * 0.35f; // 0.35..1.75m
            float yBot = std::max(0.00f, yTop - 0.55f);
            addBpProp(15.50f, yBot, z0, 17.30f, yTop, z1, floorY, BlockType::Concrete);
        }
        addBpProp(15.50f, 1.65f, 14.15f, 19.25f, 2.00f, 17.50f, floorY, BlockType::Concrete); // mid-landing
        addBpProp(17.30f, 0.00f, 11.75f, 17.45f, 2.60f, 14.50f, floorY, BlockType::Concrete); // stringer
        for (int s = 0; s < 5; ++s) {
            float z1 = 14.15f - static_cast<float>(s) * 0.40f;
            float z0 = z1 - 0.40f;
            float yTop = 2.00f + static_cast<float>(s + 1) * 0.35f; // 2.35..3.75m -> next floor 4.00m
            float yBot = std::max(1.65f, yTop - 0.55f);
            addBpProp(17.45f, yBot, z0, 19.25f, yTop, z1, floorY, BlockType::Concrete);
        }

        // 5. Interior 0.15m partitions (Apt 1, Apt 2, Apt 3 - clean architecture, no furniture placeholders)
        // Apt 1 (West)
        addBpProp(0.50f, 0.00f, 9.35f, 6.80f, 3.00f, 9.50f, floorY, am.upperWall);
        addBpProp(6.80f, 2.15f, 9.35f, 7.80f, 3.00f, 9.50f, floorY, am.upperWall);
        addBpProp(7.80f, 0.00f, 9.35f, 9.50f, 3.00f, 9.50f, floorY, am.upperWall);
        addBpProp(10.00f, 0.00f, 11.75f, 10.50f, 3.00f, 11.90f, floorY, am.upperWall);
        addBpProp(10.50f, 2.15f, 11.75f, 11.50f, 3.00f, 11.90f, floorY, am.upperWall);
        addBpProp(11.50f, 0.00f, 11.75f, 15.00f, 3.00f, 11.90f, floorY, am.upperWall);
        addBpProp(6.25f, 0.00f, 9.50f, 6.40f, 3.00f, 10.25f, floorY, am.upperWall);
        addBpProp(6.25f, 2.15f, 10.25f, 6.40f, 3.00f, 11.25f, floorY, am.upperWall);
        addBpProp(6.25f, 0.00f, 11.25f, 6.40f, 3.00f, 17.50f, floorY, am.upperWall);
        addBpProp(10.25f, 0.00f, 11.90f, 10.40f, 3.00f, 17.50f, floorY, am.upperWall);

        // Apt 2 (Center-North)
        addBpProp(15.75f, 0.00f, 0.50f, 15.90f, 3.00f, 6.50f, floorY, am.upperWall);
        addBpProp(15.75f, 2.15f, 6.50f, 15.90f, 3.00f, 7.50f, floorY, am.upperWall);
        addBpProp(15.75f, 0.00f, 7.50f, 15.90f, 3.00f, 9.00f, floorY, am.upperWall);
        addBpProp(18.90f, 0.00f, 0.50f, 19.05f, 3.00f, 5.35f, floorY, BlockType::WhiteTile);
        addBpProp(22.10f, 0.00f, 0.50f, 22.25f, 3.00f, 6.50f, floorY, am.upperWall);
        addBpProp(22.10f, 2.15f, 6.50f, 22.25f, 3.00f, 7.50f, floorY, am.upperWall);
        addBpProp(22.10f, 0.00f, 7.50f, 22.25f, 3.00f, 9.00f, floorY, am.upperWall);
        addBpProp(15.90f, 0.00f, 5.35f, 16.90f, 3.00f, 5.50f, floorY, am.upperWall);
        addBpProp(16.90f, 2.15f, 5.35f, 17.90f, 3.00f, 5.50f, floorY, am.upperWall);
        addBpProp(17.90f, 0.00f, 5.35f, 20.10f, 3.00f, 5.50f, floorY, am.upperWall);
        addBpProp(20.10f, 2.15f, 5.35f, 21.10f, 3.00f, 5.50f, floorY, am.upperWall);
        addBpProp(21.10f, 0.00f, 5.35f, 22.10f, 3.00f, 5.50f, floorY, am.upperWall);

        // Apt 3 (East)
        addBpProp(28.50f, 0.00f, 9.35f, 30.20f, 3.00f, 9.50f, floorY, am.upperWall);
        addBpProp(30.20f, 2.15f, 9.35f, 31.20f, 3.00f, 9.50f, floorY, am.upperWall);
        addBpProp(31.20f, 0.00f, 9.35f, 37.50f, 3.00f, 9.50f, floorY, am.upperWall);
        addBpProp(23.00f, 0.00f, 11.75f, 26.50f, 3.00f, 11.90f, floorY, am.upperWall);
        addBpProp(26.50f, 2.15f, 11.75f, 27.50f, 3.00f, 11.90f, floorY, am.upperWall);
        addBpProp(27.50f, 0.00f, 11.75f, 28.00f, 3.00f, 11.90f, floorY, am.upperWall);
        addBpProp(31.60f, 0.00f, 9.50f, 31.75f, 3.00f, 10.25f, floorY, am.upperWall);
        addBpProp(31.60f, 2.15f, 10.25f, 31.75f, 3.00f, 11.25f, floorY, am.upperWall);
        addBpProp(31.60f, 0.00f, 11.25f, 31.75f, 3.00f, 17.50f, floorY, am.upperWall);
        addBpProp(27.60f, 0.00f, 11.90f, 27.75f, 3.00f, 17.50f, floorY, am.upperWall);

        // 6. Ceiling Lamps (16 per floor + mid-landing)
        addBpLamp(4.80f, 4.80f, floorY, BlockType::WarmBulb, lightApts, 11.0f);
        addBpLamp(3.30f, 13.50f, floorY, BlockType::WarmBulb, lightApts, 9.5f);
        addBpLamp(8.30f, 14.50f, floorY, BlockType::WarmBulb, lightApts, 8.5f);
        addBpLamp(12.70f, 14.50f, floorY, BlockType::ReactorGlow, lightApts, 8.5f);
        addBpLamp(11.50f, 10.60f, floorY, BlockType::WarmBulb, lightApts, 8.0f);
        addBpLamp(12.80f, 4.80f, floorY, BlockType::WarmBulb, lightApts, 10.0f);
        addBpLamp(17.40f, 3.00f, floorY, BlockType::ReactorGlow, lightApts, 8.0f);
        addBpLamp(20.60f, 3.00f, floorY, BlockType::WarmBulb, lightApts, 8.0f);
        addBpLamp(25.20f, 4.80f, floorY, BlockType::WarmBulb, lightApts, 10.0f);
        addBpLamp(19.00f, 7.20f, floorY, BlockType::WarmBulb, lightApts, 8.0f);
        addBpLamp(17.50f, 10.80f, floorY, BlockType::WarmBulb, (f < 8 || f == numFloors - 1), 13.0f);
        addBpLamp(26.50f, 10.60f, floorY, BlockType::WarmBulb, lightApts, 8.0f);
        addBpLamp(33.20f, 4.80f, floorY, BlockType::WarmBulb, lightApts, 11.0f);
        addBpLamp(34.70f, 13.50f, floorY, BlockType::WarmBulb, lightApts, 9.5f);
        addBpLamp(29.70f, 14.50f, floorY, BlockType::WarmBulb, lightApts, 8.5f);
        addBpLamp(25.30f, 14.50f, floorY, BlockType::ReactorGlow, lightApts, 8.5f);

        // 7. Doors & Loot Spawns
        if (f < 5 || f == numFloors - 1) {
            uint64_t h1 = mixHash(state.seed, entryX, entryZ, f * 31 + 1);
            uint64_t h2 = mixHash(state.seed, entryX, entryZ, f * 31 + 2);
            uint64_t h3 = mixHash(state.seed, entryX, entryZ, f * 31 + 3);
            addBpDoor(15.25f, 10.25f, 15.25f, 11.25f, floorY, (h1 % 4ULL) == 0);
            addBpDoor(22.75f, 10.25f, 22.75f, 11.25f, floorY, (h3 % 4ULL) == 0);
            addBpDoor(18.50f, 9.25f,  19.50f, 9.25f,  floorY, (h2 % 4ULL) == 0);
            addBpDoor(6.80f,  9.425f, 7.80f,  9.425f, floorY, false);
            addBpDoor(6.325f, 10.25f, 6.325f, 11.25f, floorY, false);
            addBpDoor(10.50f, 11.825f, 11.50f, 11.825f, floorY, false);
            addBpDoor(15.825f, 6.50f, 15.825f, 7.50f,  floorY, false);
            addBpDoor(16.90f, 5.425f, 17.90f, 5.425f, floorY, false);
            addBpDoor(20.10f, 5.425f, 21.10f, 5.425f, floorY, false);
            addBpDoor(22.175f, 6.50f, 22.175f, 7.50f,  floorY, false);
            addBpDoor(30.20f, 9.425f, 31.20f, 9.425f, floorY, false);
            addBpDoor(31.675f, 10.25f, 31.675f, 11.25f, floorY, false);
            addBpDoor(26.50f, 11.825f, 27.50f, 11.825f, floorY, false);

            auto addBpCrate = [&](float x_bp, float z_bp) {
                Vec3 wp = sf.toWorldF(17.5f - z_bp, static_cast<float>(floorY), x_bp - 19.5f);
                if (!inReg(static_cast<int>(std::floor(wp.x)), static_cast<int>(std::floor(wp.z)), rx0, rx1, rz0, rz1)) return;
                AABB box{{wp.x - 0.42f, wp.y, wp.z - 0.42f}, {wp.x + 0.42f, wp.y + 0.84f, wp.z + 0.42f}};
                state.world.addProp(box, BlockType::HazardStripe, true, false, true, regX, regZ);
                state.lootSurfaces.push_back({LootSource::Crate, {{box.min.x + 0.06f, box.max.y, box.min.z + 0.06f}, {box.max.x - 0.06f, box.max.y + 0.7f, box.max.z - 0.06f}}, false, {}, regX, regZ});
            };
            auto addBpRareCab = [&](float xCenter, float zBack) {
                const float halfW = 0.58f, depth = 0.52f, height = 1.96f, t = 0.05f;
                float x0 = xCenter - halfW, x1 = xCenter + halfW;
                float z0 = zBack, z1 = zBack + depth;
                Vec3 c = sf.toWorldF(17.5f - (z0 + depth * 0.5f), static_cast<float>(floorY), xCenter - 19.5f);
                if (!inReg(static_cast<int>(std::floor(c.x)), static_cast<int>(std::floor(c.z)), rx0, rx1, rz0, rz1)) return;
                addBpProp(x0, 0.00f, z0, x1, height, z0 + t, floorY, BlockType::DarkSteel);
                addBpProp(x0, 0.00f, z0, x0 + t, height, z1, floorY, BlockType::DarkSteel);
                addBpProp(x1 - t, 0.00f, z0, x1, height, z1, floorY, BlockType::DarkSteel);
                addBpProp(x0, 0.00f, z0, x1, t, z1, floorY, BlockType::DarkSteel);
                addBpProp(x0, height - t, z0, x1, height, z1, floorY, BlockType::DarkSteel);
                Vec3 pL = sf.toWorldF(17.5f - z1, static_cast<float>(floorY) + t, (x0 + t) - 19.5f);
                Vec3 pM = sf.toWorldF(17.5f - z1, static_cast<float>(floorY) + t, xCenter - 19.5f);
                Vec3 pR = sf.toWorldF(17.5f - z1, static_cast<float>(floorY) + t, (x1 - t) - 19.5f);
                DoubleCabinetPlacement cab;
                cab.leftHingePos   = pL;
                cab.leftClosedYaw  = std::atan2(-(pM.z - pL.z), pM.x - pL.x);
                cab.leftOpenSign   = -1.0f;
                cab.rightHingePos  = pR;
                cab.rightClosedYaw = std::atan2(-(pM.z - pR.z), pM.x - pR.x);
                cab.rightOpenSign  = 1.0f;
                cab.leafWidth      = halfW - t;
                cab.height         = height - t * 2.0f;
                cab.isRare         = true;
                cab.regX           = regX;
                cab.regZ           = regZ;
                state.cabinets.push_back(cab);
            };
            auto addBpShelf = [&](float x_bp, float z_bp) {
                Vec3 wp = sf.toWorldF(17.5f - z_bp, static_cast<float>(floorY), x_bp - 19.5f);
                if (!inReg(static_cast<int>(std::floor(wp.x)), static_cast<int>(std::floor(wp.z)), rx0, rx1, rz0, rz1)) return;
                AABB rack{{wp.x - 0.65f, wp.y, wp.z - 0.28f}, {wp.x + 0.65f, wp.y + 1.85f, wp.z + 0.28f}};
                state.world.addProp(rack, BlockType::Grate, true, false, true, regX, regZ);
                state.lootSurfaces.push_back({LootSource::ShelvingRack, {{wp.x - 0.55f, wp.y + 0.9f, wp.z - 0.22f}, {wp.x + 0.55f, wp.y + 1.55f, wp.z + 0.22f}}, false, {}, regX, regZ});
            };
            auto addBpLocker = [&](float xCenter, float zBack) {
                const float halfW = 0.35f, depth = 0.50f, height = 2.05f, t = 0.05f;
                float x0 = xCenter - halfW, x1 = xCenter + halfW;
                float z0 = zBack, z1 = zBack + depth;
                Vec3 c = sf.toWorldF(17.5f - (z0 + depth * 0.5f), static_cast<float>(floorY), xCenter - 19.5f);
                if (!inReg(static_cast<int>(std::floor(c.x)), static_cast<int>(std::floor(c.z)), rx0, rx1, rz0, rz1)) return;
                addBpProp(x0, 0.00f, z0, x1, height, z0 + t, floorY, BlockType::RustPlate);
                addBpProp(x0, 0.00f, z0, x0 + t, height, z1, floorY, BlockType::RustPlate);
                addBpProp(x1 - t, 0.00f, z0, x1, height, z1, floorY, BlockType::RustPlate);
                addBpProp(x0, 0.00f, z0, x1, t, z1, floorY, BlockType::RustPlate);
                addBpProp(x0, height - t, z0, x1, height, z1, floorY, BlockType::RustPlate);
                Vec3 pA = sf.toWorldF(17.5f - z1, static_cast<float>(floorY) + 0.03f, (x0 + t) - 19.5f);
                Vec3 pB = sf.toWorldF(17.5f - z1, static_cast<float>(floorY) + 0.03f, (x1 - t) - 19.5f);
                Vec3 inA = sf.toWorldF(17.5f - (z1 - t), static_cast<float>(floorY), (x0 + t) - 19.5f);
                Vec3 inB = sf.toWorldF(17.5f - (z0 + t), static_cast<float>(floorY) + height - t, (x1 - t) - 19.5f);
                LockerPlacement loc;
                loc.hingePos  = pA;
                loc.closedYaw = std::atan2(-(pB.z - pA.z), pB.x - pA.x);
                loc.openSign  = -1.0f;
                loc.width     = (halfW - t) * 2.0f;
                loc.height    = height - t * 1.5f;
                loc.interiorBox = {{std::min(inA.x, inB.x), std::min(inA.y, inB.y), std::min(inA.z, inB.z)},
                                   {std::max(inA.x, inB.x), std::max(inA.y, inB.y), std::max(inA.z, inB.z)}};
                loc.regX = regX;
                loc.regZ = regZ;
                state.lockers.push_back(loc);
            };

            addBpCrate(1.20f, 1.20f);
            addBpRareCab(27.00f, 0.50f);
            addBpShelf(36.50f, 1.00f);
            addBpLocker(21.80f, 9.50f);
        }

        if (centerInReg) {
            state.downtownApartmentsCreated += 3;
        }
    }

    // Continuous ladder to roof inside elevator shaft (xBp = 21, zBp = 12 -> fwd = 5, rt = +2)
    int lx, lz;
    sf.toWorld(5, 2, lx, lz);
    if (inReg(lx, lz, rx0, rx1, rz0, rz1)) {
        float topY = static_cast<float>(blk.height + 1);
        float botY = static_cast<float>(1 + startFloor * FLOOR_HEIGHT);
        LadderPlacement lad;
        lad.climbBox = {{lx + 0.1f, botY, lz + 0.1f}, {lx + 0.9f, topY, lz + 0.9f}};
        lad.wallNormal = {static_cast<float>(-inDirX), 0.0f, static_cast<float>(-inDirZ)};
        lad.bottomY = botY;
        lad.topY = topY;
        lad.regX = regX;
        lad.regZ = regZ;
        state.ladders.push_back(lad);
    }
}

// 2. Deep parametric 24.0m x [16+12N]m DBN-compliant corridor section (from docs/blueprints/deep_building_blueprint.json):
//    - Module C (Tail, courtyard end): 24.0 x tailD m (tailD >= 6m, absorbs remainder for arbitrary depth D)
//    - Module B (Repeating Bay, N >= 1): 24.0 x 12.0 m (2 mirrored apartments with Kitchen/Living/Bedroom
//      on 6.0m exterior daylight wings + Bath/Hall/Pantry on 3.1m inner band along 3.5m central corridor)
//    - Module A (Head, street facade): 24.0 x 10.0 m (32-deg 2-flight stairs + 2.0x2.25m elevator + FloorSlab infills)
void buildDeepCorridorSection(MegaResult& state, const DowntownBlock& blk,
                              int entryX, int entryZ, int inDirX, int inDirZ,
                              int startFloor, int rx0, int rx1, int rz0, int rz1,
                              int regX, int regZ) {
    const int D = std::clamp(blk.depth, 28, 64);
    const int headD = 10;
    const int bayD = 12;
    const int numBays = std::max(1, (D - 16) / bayD);
    const int tailD = D - (numBays * bayD + headD); // >= 6m
    const float Df = static_cast<float>(D);
    const float zh = static_cast<float>(tailD + numBays * bayD);

    // Check AABB overlap with current 128x128 region so sections straddling a boundary finish seamlessly
    SectionFrame sf{state, entryX, entryZ, inDirX, inDirZ, -inDirZ, inDirX,
                    rx0, rx1, rz0, rz1, regX, regZ};
    Vec3 c0 = sf.toWorldF(-0.5f, 0.0f, -12.5f);
    Vec3 c1 = sf.toWorldF(Df - 0.5f, 0.0f, 11.5f);
    int secMinX = static_cast<int>(std::floor(std::min(c0.x, c1.x)));
    int secMaxX = static_cast<int>(std::ceil(std::max(c0.x, c1.x)));
    int secMinZ = static_cast<int>(std::floor(std::min(c0.z, c1.z)));
    int secMaxZ = static_cast<int>(std::ceil(std::max(c0.z, c1.z)));
    if (secMaxX <= rx0 || secMinX >= rx1 || secMaxZ <= rz0 || secMinZ >= rz1) return;

    int centerX = entryX + inDirX * (D / 2);
    int centerZ = entryZ + inDirZ * (D / 2);
    const bool centerInReg = inReg(centerX, centerZ, rx0, rx1, rz0, rz1);
    if (centerInReg) {
        state.downtownStairwellsCreated++;
    }

    const int numFloors = blk.height / FLOOR_HEIGHT;
    const AptMaterials am = resolveAptMaterials(state);
    const TileTypeDef* stairDef = state.activeTileSet ? state.activeTileSet->findTile("downtown_stairwell") : nullptr;
    BlockType stFloor = (stairDef && !stairDef->variants.empty()) ? stairDef->variants.front().floorBlock : BlockType::GreyTile;

    // Map blueprint coords (x_bp in [0..24], y_bp in [0..4], z_bp in [0..D]) into SectionFrame
    auto addBpProp = [&](float x0, float y0, float z0, float x1, float y1, float z1,
                         int floorY, BlockType mat, bool collidable = true, bool emissive = false) {
        float yb = static_cast<float>(floorY);
        sf.addProp((Df - 0.5f) - z1, yb + y0, x0 - 12.5f,
                   (Df - 0.5f) - z0, yb + y1, x1 - 12.5f,
                   mat, collidable, emissive);
    };

    auto addBpLamp = [&](float x_bp, float z_bp, int floorY, BlockType bulbMat, bool emitLight, float radius = 9.0f) {
        float yb = static_cast<float>(floorY);
        float fwd = (Df - 0.5f) - z_bp;
        float rt = x_bp - 12.5f;
        sf.addProp(fwd - 0.04f, yb + 2.84f, rt - 0.04f, fwd + 0.04f, yb + 3.00f, rt + 0.04f, BlockType::DarkSteel, false);
        sf.addProp(fwd - 0.11f, yb + 2.70f, rt - 0.11f, fwd + 0.11f, yb + 2.86f, rt + 0.11f, bulbMat, false, true);
        if (emitLight) {
            Vec3 wp = sf.toWorldF(fwd, yb + 2.50f, rt);
            if (inReg(static_cast<int>(std::floor(wp.x)), static_cast<int>(std::floor(wp.z)),
                      rx0, rx1, rz0, rz1)) {
                PointLight3D pl;
                pl.pos = wp;
                pl.color = (bulbMat == BlockType::ReactorGlow) ? Vec3{0.65f, 0.90f, 1.00f} : Vec3{1.00f, 0.86f, 0.60f};
                pl.radius = radius;
                pl.intensity = 1.05f;
                pl.flickers = false;
                pl.regX = regX;
                pl.regZ = regZ;
                state.pointLights.push_back(pl);
            }
        }
    };

    auto addBpDoor = [&](float xA, float zA, float xB, float zB, int floorY, bool locked) {
        Vec3 pA = sf.toWorldF((Df - 0.5f) - zA, static_cast<float>(floorY), xA - 12.5f);
        Vec3 pB = sf.toWorldF((Df - 0.5f) - zB, static_cast<float>(floorY), xB - 12.5f);
        if (!inReg(static_cast<int>(std::floor(pA.x)), static_cast<int>(std::floor(pA.z)),
                   rx0, rx1, rz0, rz1)) {
            return;
        }
        float dx = pB.x - pA.x;
        float dz = pB.z - pA.z;
        RoomDoorPlacement rd;
        rd.hingePos = pA;
        rd.closedYaw = std::atan2(-dz, dx);
        rd.openSign = 1.0f;
        rd.width = std::sqrt(dx * dx + dz * dz);
        rd.height = 2.15f;
        rd.locked = locked;
        rd.regX = regX;
        rd.regZ = regZ;
        state.roomDoors.push_back(rd);
    };

    auto addWinBayX = [&](float x0, float x1, float z0, float z1, int floorY) {
        addBpProp(x0, 0.00f, z0, x1, 0.90f, z1, floorY, BlockType::Concrete);
        addBpProp(x0, 2.30f, z0, x1, 4.00f, z1, floorY, BlockType::Concrete);
        addBpProp(x0, 0.90f, z0 + 0.20f, x1, 2.30f, z0 + 0.30f, floorY, BlockType::Glass);
    };
    auto addWinBayZ = [&](float x0, float x1, float z0, float z1, int floorY) {
        addBpProp(x0, 0.00f, z0, x1, 0.90f, z1, floorY, BlockType::Concrete);
        addBpProp(x0, 2.30f, z0, x1, 4.00f, z1, floorY, BlockType::Concrete);
        addBpProp(x0 + 0.20f, 0.90f, z0, x0 + 0.30f, 2.30f, z1, floorY, BlockType::Glass);
    };

    const int zStairCut0 = static_cast<int>(zh) + 4;
    for (int f = startFloor; f < numFloors; ++f) {
        int floorY = 1 + f * FLOOR_HEIGHT;
        bool lightApts = (f < 2 || f == numFloors - 1);

        // 1. Voxel envelope: carve 24 x D interior Air, floor slabs, and ceiling slabs
        for (int fwd = 0; fwd < D; ++fwd) {
            for (int rt = -12; rt <= 11; ++rt) {
                int xBp = rt + 12; // 0..23
                int zBp = (D - 1) - fwd; // 0..D-1
                bool inStairShaft = (xBp >= 8 && xBp <= 11 && zBp >= zStairCut0 && zBp < D);
                bool inElevShaft  = (xBp >= 14 && xBp <= 15 && zBp >= zStairCut0 && zBp < zStairCut0 + 2);
                bool inCorrOrCore = (xBp >= 10 && xBp <= 13) || (zBp >= static_cast<int>(zh) && xBp >= 8 && xBp <= 15);
                bool inWetZone    = (xBp >= 6 && xBp <= 9) || (xBp >= 14 && xBp <= 17);

                if (f == startFloor || (!inStairShaft && !inElevShaft)) {
                    BlockType fl = inCorrOrCore ? stFloor : (inWetZone ? am.wetFloor : am.livingFloor);
                    sf.setVoxel(fwd, floorY - 1, rt, fl);
                } else {
                    sf.setVoxel(fwd, floorY - 1, rt, BlockType::Air);
                }

                if (f == numFloors - 1 || (!inStairShaft && !inElevShaft)) {
                    sf.setVoxel(fwd, floorY + 3, rt, am.ceilMat);
                }
                for (int dy = 0; dy < 3; ++dy) {
                    sf.setVoxel(fwd, floorY + dy, rt, BlockType::Air);
                }
            }
        }

        // Seal 0.05m gaps between 1.0m voxel shaft cutouts and PropBox stair/elevator walls on upper floors
        if (f > startFloor) {
            addBpProp(11.75f, -1.00f, zh + 4.00f, 14.00f, 0.00f, zh + 5.60f, floorY, stFloor);
            addBpProp(11.75f, -1.00f, zh + 5.60f, 14.00f, 0.00f, Df, floorY, stFloor);
            addBpProp(14.00f, -1.00f, zh + 5.75f, 16.00f, 0.00f, Df, floorY, stFloor);
        }

        // 2. MODULE C: Courtyard End Cap (z = 0.0 .. tailD)
        addBpProp(0.00f, 0.00f, 0.00f, 3.50f, 4.00f, 0.50f, floorY, BlockType::Concrete);
        addWinBayX(3.50f, 6.50f, 0.00f, 0.50f, floorY);
        addBpProp(6.50f, 0.00f, 0.00f, 10.50f, 4.00f, 0.50f, floorY, BlockType::Concrete);
        addWinBayX(10.50f, 13.50f, 0.00f, 0.50f, floorY);
        addBpProp(13.50f, 0.00f, 0.00f, 17.50f, 4.00f, 0.50f, floorY, BlockType::Concrete);
        addWinBayX(17.50f, 20.50f, 0.00f, 0.50f, floorY);
        addBpProp(20.50f, 0.00f, 0.00f, 24.00f, 4.00f, 0.50f, floorY, BlockType::Concrete);

        addBpProp(0.00f, 0.00f, 0.50f, 0.50f, 4.00f, 2.00f, floorY, BlockType::Concrete);
        addWinBayZ(0.00f, 0.50f, 2.00f, 4.50f, floorY);
        addBpProp(0.00f, 0.00f, 4.50f, 0.50f, 4.00f, static_cast<float>(tailD), floorY, BlockType::Concrete);
        addBpProp(23.50f, 0.00f, 0.50f, 24.00f, 4.00f, 2.00f, floorY, BlockType::Concrete);
        addWinBayZ(23.50f, 24.00f, 2.00f, 4.50f, floorY);
        addBpProp(23.50f, 0.00f, 4.50f, 24.00f, 4.00f, static_cast<float>(tailD), floorY, BlockType::Concrete);

        // Tail corridor walls with outward doors
        addBpProp(9.75f, 0.00f, 0.50f, 10.25f, 3.00f, 2.00f, floorY, BlockType::Concrete);
        addBpProp(9.75f, 2.15f, 2.00f, 10.25f, 3.00f, 3.00f, floorY, BlockType::Concrete);
        addBpProp(9.75f, 0.00f, 3.00f, 10.25f, 3.00f, static_cast<float>(tailD), floorY, BlockType::Concrete);
        addBpProp(13.75f, 0.00f, 0.50f, 14.25f, 3.00f, 2.00f, floorY, BlockType::Concrete);
        addBpProp(13.75f, 2.15f, 2.00f, 14.25f, 3.00f, 3.00f, floorY, BlockType::Concrete);
        addBpProp(13.75f, 0.00f, 3.00f, 14.25f, 3.00f, static_cast<float>(tailD), floorY, BlockType::Concrete);
        if (f < 3 || f == numFloors - 1) {
            addBpDoor(10.00f, 2.00f, 10.00f, 3.00f, floorY, false);
            addBpDoor(14.00f, 2.00f, 14.00f, 3.00f, floorY, false);
        }
        addBpLamp(12.00f, 3.00f, floorY, BlockType::WarmBulb, (f == startFloor || f == numFloors - 1), 10.0f);
        addBpLamp(5.00f, 3.00f, floorY, BlockType::WarmBulb, lightApts, 9.0f);
        addBpLamp(19.00f, 3.00f, floorY, BlockType::WarmBulb, lightApts, 9.0f);

        // 3. MODULE B: Repeating DBN-compliant 12m Apartment Bays
        for (int k = 0; k < numBays; ++k) {
            float zb = static_cast<float>(tailD + k * bayD);

            // 0.50m structural party walls separating bays
            addBpProp(0.50f, 0.00f, zb, 9.75f, 3.00f, zb + 0.50f, floorY, BlockType::Concrete);
            addBpProp(14.25f, 0.00f, zb, 23.50f, 3.00f, zb + 0.50f, floorY, BlockType::Concrete);

            // Full 4.0m exterior walls with Kitchen, Living, and Bedroom windows
            for (int side : {0, 1}) {
                float wx0 = side ? 23.50f : 0.00f;
                float wx1 = side ? 24.00f : 0.50f;
                addBpProp(wx0, 0.00f, zb, wx1, 4.00f, zb + 1.00f, floorY, BlockType::Concrete);
                addWinBayZ(wx0, wx1, zb + 1.00f, zb + 3.25f, floorY);
                addBpProp(wx0, 0.00f, zb + 3.25f, wx1, 4.00f, zb + 5.25f, floorY, BlockType::Concrete);
                addWinBayZ(wx0, wx1, zb + 5.25f, zb + 7.75f, floorY);
                addBpProp(wx0, 0.00f, zb + 7.75f, wx1, 4.00f, zb + 9.00f, floorY, BlockType::Concrete);
                addWinBayZ(wx0, wx1, zb + 9.00f, zb + 11.25f, floorY);
                addBpProp(wx0, 0.00f, zb + 11.25f, wx1, 4.00f, zb + 12.00f, floorY, BlockType::Concrete);
            }

            // Corridor 0.50m walls with apartment entry doors
            addBpProp(9.75f, 0.00f, zb, 10.25f, 3.00f, zb + 5.50f, floorY, BlockType::Concrete);
            addBpProp(9.75f, 2.15f, zb + 5.50f, 10.25f, 3.00f, zb + 6.50f, floorY, BlockType::Concrete);
            addBpProp(9.75f, 0.00f, zb + 6.50f, 10.25f, 3.00f, zb + 12.00f, floorY, BlockType::Concrete);
            addBpProp(13.75f, 0.00f, zb, 14.25f, 3.00f, zb + 5.50f, floorY, BlockType::Concrete);
            addBpProp(13.75f, 2.15f, zb + 5.50f, 14.25f, 3.00f, zb + 6.50f, floorY, BlockType::Concrete);
            addBpProp(13.75f, 0.00f, zb + 6.50f, 14.25f, 3.00f, zb + 12.00f, floorY, BlockType::Concrete);

            // West apartment partitions (6.0m daylight wing | 3.1m service band)
            addBpProp(6.50f, 0.00f, zb + 0.50f, 6.65f, 3.00f, zb + 3.85f, floorY, BlockType::WhiteTile);
            addBpProp(6.50f, 0.00f, zb + 3.85f, 6.65f, 3.00f, zb + 5.50f, floorY, am.upperWall);
            addBpProp(6.50f, 2.15f, zb + 5.50f, 6.65f, 3.00f, zb + 6.50f, floorY, am.upperWall);
            addBpProp(6.50f, 0.00f, zb + 6.50f, 6.65f, 3.00f, zb + 8.80f, floorY, am.upperWall);
            addBpProp(6.50f, 2.15f, zb + 8.80f, 6.65f, 3.00f, zb + 9.80f, floorY, am.upperWall);
            addBpProp(6.50f, 0.00f, zb + 9.80f, 6.65f, 3.00f, zb + 12.00f, floorY, am.upperWall);
            addBpProp(0.50f, 0.00f, zb + 3.85f, 5.25f, 3.00f, zb + 4.00f, floorY, am.upperWall);
            addBpProp(5.25f, 2.15f, zb + 3.85f, 6.25f, 3.00f, zb + 4.00f, floorY, am.upperWall);
            addBpProp(6.25f, 0.00f, zb + 3.85f, 6.50f, 3.00f, zb + 4.00f, floorY, am.upperWall);
            addBpProp(0.50f, 0.00f, zb + 8.35f, 6.50f, 3.00f, zb + 8.50f, floorY, am.upperWall);
            addBpProp(6.65f, 0.00f, zb + 3.85f, 7.65f, 3.00f, zb + 4.00f, floorY, BlockType::WhiteTile);
            addBpProp(7.65f, 2.15f, zb + 3.85f, 8.65f, 3.00f, zb + 4.00f, floorY, BlockType::WhiteTile);
            addBpProp(8.65f, 0.00f, zb + 3.85f, 9.75f, 3.00f, zb + 4.00f, floorY, BlockType::WhiteTile);
            addBpProp(6.65f, 0.00f, zb + 10.20f, 7.65f, 3.00f, zb + 10.35f, floorY, am.upperWall);
            addBpProp(7.65f, 2.15f, zb + 10.20f, 8.65f, 3.00f, zb + 10.35f, floorY, am.upperWall);
            addBpProp(8.65f, 0.00f, zb + 10.20f, 9.75f, 3.00f, zb + 10.35f, floorY, am.upperWall);

            // East apartment partitions (mirrored around x = 12.0)
            addBpProp(17.35f, 0.00f, zb + 0.50f, 17.50f, 3.00f, zb + 3.85f, floorY, BlockType::WhiteTile);
            addBpProp(17.35f, 0.00f, zb + 3.85f, 17.50f, 3.00f, zb + 5.50f, floorY, am.upperWall);
            addBpProp(17.35f, 2.15f, zb + 5.50f, 17.50f, 3.00f, zb + 6.50f, floorY, am.upperWall);
            addBpProp(17.35f, 0.00f, zb + 6.50f, 17.50f, 3.00f, zb + 8.80f, floorY, am.upperWall);
            addBpProp(17.35f, 2.15f, zb + 8.80f, 17.50f, 3.00f, zb + 9.80f, floorY, am.upperWall);
            addBpProp(17.35f, 0.00f, zb + 9.80f, 17.50f, 3.00f, zb + 12.00f, floorY, am.upperWall);
            addBpProp(17.50f, 0.00f, zb + 3.85f, 17.75f, 3.00f, zb + 4.00f, floorY, am.upperWall);
            addBpProp(17.75f, 2.15f, zb + 3.85f, 18.75f, 3.00f, zb + 4.00f, floorY, am.upperWall);
            addBpProp(18.75f, 0.00f, zb + 3.85f, 23.50f, 3.00f, zb + 4.00f, floorY, am.upperWall);
            addBpProp(17.50f, 0.00f, zb + 8.35f, 23.50f, 3.00f, zb + 8.50f, floorY, am.upperWall);
            addBpProp(14.25f, 0.00f, zb + 3.85f, 15.35f, 3.00f, zb + 4.00f, floorY, BlockType::WhiteTile);
            addBpProp(15.35f, 2.15f, zb + 3.85f, 16.35f, 3.00f, zb + 4.00f, floorY, BlockType::WhiteTile);
            addBpProp(16.35f, 0.00f, zb + 3.85f, 17.35f, 3.00f, zb + 4.00f, floorY, BlockType::WhiteTile);
            addBpProp(14.25f, 0.00f, zb + 10.20f, 15.35f, 3.00f, zb + 10.35f, floorY, am.upperWall);
            addBpProp(15.35f, 2.15f, zb + 10.20f, 16.35f, 3.00f, zb + 10.35f, floorY, am.upperWall);
            addBpProp(16.35f, 0.00f, zb + 10.20f, 17.35f, 3.00f, zb + 10.35f, floorY, am.upperWall);

            // Doors (orientation-exact)
            if (f < 3 || f == numFloors - 1) {
                uint64_t hL = mixHash(state.seed, entryX, entryZ, f * 97 + k * 2);
                uint64_t hR = mixHash(state.seed, entryX, entryZ, f * 97 + k * 2 + 1);
                addBpDoor(10.00f, zb + 5.50f, 10.00f, zb + 6.50f, floorY, (hL % 4ULL) == 0);
                addBpDoor(14.00f, zb + 5.50f, 14.00f, zb + 6.50f, floorY, (hR % 4ULL) == 0);
                addBpDoor(5.25f, zb + 3.925f, 6.25f, zb + 3.925f, floorY, false);
                addBpDoor(6.575f, zb + 5.50f, 6.575f, zb + 6.50f, floorY, false);
                addBpDoor(6.575f, zb + 8.80f, 6.575f, zb + 9.80f, floorY, false);
                addBpDoor(7.65f, zb + 3.925f, 8.65f, zb + 3.925f, floorY, false);
                addBpDoor(7.65f, zb + 10.275f, 8.65f, zb + 10.275f, floorY, false);
                addBpDoor(17.75f, zb + 3.925f, 18.75f, zb + 3.925f, floorY, false);
                addBpDoor(17.425f, zb + 5.50f, 17.425f, zb + 6.50f, floorY, false);
                addBpDoor(17.425f, zb + 8.80f, 17.425f, zb + 9.80f, floorY, false);
                addBpDoor(15.35f, zb + 3.925f, 16.35f, zb + 3.925f, floorY, false);
                addBpDoor(15.35f, zb + 10.275f, 16.35f, zb + 10.275f, floorY, false);
            }

            // Room lights
            addBpLamp(12.00f, zb + 6.00f, floorY, BlockType::WarmBulb, (f < 4 || f == numFloors - 1), 11.0f);
            addBpLamp(3.50f, zb + 2.20f, floorY, BlockType::WarmBulb, lightApts, 8.5f);
            addBpLamp(3.50f, zb + 6.20f, floorY, BlockType::WarmBulb, lightApts, 8.5f);
            addBpLamp(3.50f, zb + 10.20f, floorY, BlockType::WarmBulb, lightApts, 8.5f);
            addBpLamp(8.20f, zb + 2.20f, floorY, BlockType::ReactorGlow, lightApts, 6.5f);
            addBpLamp(8.20f, zb + 7.00f, floorY, BlockType::WarmBulb, lightApts, 7.0f);
            addBpLamp(8.20f, zb + 11.10f, floorY, BlockType::WarmBulb, false);
            addBpLamp(20.50f, zb + 2.20f, floorY, BlockType::WarmBulb, lightApts, 8.5f);
            addBpLamp(20.50f, zb + 6.20f, floorY, BlockType::WarmBulb, lightApts, 8.5f);
            addBpLamp(20.50f, zb + 10.20f, floorY, BlockType::WarmBulb, lightApts, 8.5f);
            addBpLamp(15.80f, zb + 2.20f, floorY, BlockType::ReactorGlow, lightApts, 6.5f);
            addBpLamp(15.80f, zb + 7.00f, floorY, BlockType::WarmBulb, lightApts, 7.0f);
            addBpLamp(15.80f, zb + 11.10f, floorY, BlockType::WarmBulb, false);

            if (centerInReg) {
                state.downtownApartmentsCreated += 2;
            }
        }

        // 4. MODULE A: Street Stairwell & Elevator Head (z = zh .. Df)
        addBpProp(0.50f, 0.00f, zh, 9.75f, 3.00f, zh + 0.50f, floorY, BlockType::Concrete);
        addBpProp(14.25f, 0.00f, zh, 23.50f, 3.00f, zh + 0.50f, floorY, BlockType::Concrete);

        addBpProp(0.00f, 0.00f, zh, 0.50f, 4.00f, zh + 2.00f, floorY, BlockType::Concrete);
        addWinBayZ(0.00f, 0.50f, zh + 2.00f, zh + 5.50f, floorY);
        addBpProp(0.00f, 0.00f, zh + 5.50f, 0.50f, 4.00f, Df - 0.50f, floorY, BlockType::Concrete);
        addBpProp(23.50f, 0.00f, zh, 24.00f, 4.00f, zh + 2.00f, floorY, BlockType::Concrete);
        addWinBayZ(23.50f, 24.00f, zh + 2.00f, zh + 5.50f, floorY);
        addBpProp(23.50f, 0.00f, zh + 5.50f, 24.00f, 4.00f, Df - 0.50f, floorY, BlockType::Concrete);

        addBpProp(0.00f, 0.00f, Df - 0.50f, 2.50f, 4.00f, Df, floorY, BlockType::Concrete);
        addWinBayX(2.50f, 5.50f, Df - 0.50f, Df, floorY);
        addBpProp(5.50f, 0.00f, Df - 0.50f, 11.00f, 4.00f, Df, floorY, BlockType::Concrete);
        if (f == 0) {
            addBpProp(11.00f, 2.15f, Df - 0.50f, 13.00f, 4.00f, Df, floorY, BlockType::Concrete);
            addBpDoor(11.00f, Df - 0.25f, 12.00f, Df - 0.25f, floorY, false);
            addBpDoor(13.00f, Df - 0.25f, 12.00f, Df - 0.25f, floorY, false);
        } else {
            addWinBayX(11.00f, 13.00f, Df - 0.50f, Df, floorY);
        }
        addBpProp(13.00f, 0.00f, Df - 0.50f, 18.50f, 4.00f, Df, floorY, BlockType::Concrete);
        addWinBayX(18.50f, 21.50f, Df - 0.50f, Df, floorY);
        addBpProp(21.50f, 0.00f, Df - 0.50f, 24.00f, 4.00f, Df, floorY, BlockType::Concrete);

        // Stairwell/elevator core walls
        addBpProp(7.50f, 0.00f, zh + 0.50f, 8.00f, 3.00f, zh + 1.50f, floorY, BlockType::Concrete);
        addBpProp(7.50f, 2.15f, zh + 1.50f, 8.00f, 3.00f, zh + 2.50f, floorY, BlockType::Concrete);
        addBpProp(7.50f, 0.00f, zh + 2.50f, 8.00f, 3.00f, Df - 0.50f, floorY, BlockType::Concrete);
        addBpProp(16.00f, 0.00f, zh + 0.50f, 16.50f, 3.00f, zh + 1.50f, floorY, BlockType::Concrete);
        addBpProp(16.00f, 2.15f, zh + 1.50f, 16.50f, 3.00f, zh + 2.50f, floorY, BlockType::Concrete);
        addBpProp(16.00f, 0.00f, zh + 2.50f, 16.50f, 3.00f, Df - 0.50f, floorY, BlockType::Concrete);
        if (f < 3 || f == numFloors - 1) {
            addBpDoor(7.75f, zh + 1.50f, 7.75f, zh + 2.50f, floorY, false);
            addBpDoor(16.25f, zh + 1.50f, 16.25f, zh + 2.50f, floorY, false);
        }

        // 2-flight stairs scaled to FLOOR_HEIGHT=4.0m (0.35m rise x 0.40m tread, 0.55m overlap)
        for (int s = 0; s < 5; ++s) {
            float z0 = zh + 4.00f + static_cast<float>(s) * 0.40f;
            float z1 = z0 + 0.40f;
            float yTop = static_cast<float>(s + 1) * 0.35f;
            float yBot = std::max(0.00f, yTop - 0.55f);
            addBpProp(8.00f, yBot, z0, 9.80f, yTop, z1, floorY, BlockType::Concrete);
        }
        addBpProp(8.00f, 1.65f, zh + 6.00f, 11.75f, 2.00f, Df - 0.50f, floorY, BlockType::Concrete);
        addBpProp(9.80f, 0.00f, zh + 3.50f, 9.95f, 2.60f, zh + 6.35f, floorY, BlockType::Concrete);
        for (int s = 0; s < 5; ++s) {
            float z1 = zh + 6.00f - static_cast<float>(s) * 0.40f;
            float z0 = z1 - 0.40f;
            float yTop = 2.00f + static_cast<float>(s + 1) * 0.35f;
            float yBot = std::max(1.65f, yTop - 0.55f);
            addBpProp(9.95f, yBot, z0, 11.75f, yTop, z1, floorY, BlockType::Concrete);
        }

        // Elevator shaft
        addBpProp(14.00f, 0.00f, zh + 3.50f, 16.00f, 3.00f, zh + 3.65f, floorY, BlockType::Concrete);
        addBpProp(14.00f, 0.00f, zh + 3.65f, 14.15f, 3.00f, zh + 5.75f, floorY, BlockType::Concrete);
        addBpProp(14.15f, 0.00f, zh + 5.60f, 14.50f, 3.00f, zh + 5.75f, floorY, BlockType::Concrete);
        addBpProp(14.50f, 2.15f, zh + 5.60f, 15.50f, 3.00f, zh + 5.75f, floorY, BlockType::Concrete);
        addBpProp(15.50f, 0.00f, zh + 5.60f, 16.00f, 3.00f, zh + 5.75f, floorY, BlockType::Concrete);
        if (f > startFloor) {
            addBpProp(14.50f, 0.00f, zh + 5.64f, 14.99f, 2.15f, zh + 5.71f, floorY, BlockType::DarkSteel);
            addBpProp(15.01f, 0.00f, zh + 5.64f, 15.50f, 2.15f, zh + 5.71f, floorY, BlockType::DarkSteel);
        }

        addBpLamp(12.00f, zh + 2.00f, floorY, BlockType::WarmBulb, (f < 8 || f == numFloors - 1), 13.0f);
        addBpLamp(4.00f, zh + 5.00f, floorY, BlockType::WarmBulb, lightApts, 9.0f);
        addBpLamp(20.00f, zh + 5.00f, floorY, BlockType::WarmBulb, lightApts, 9.0f);
    }

    // Continuous ladder to roof inside elevator shaft
    int lx, lz;
    sf.toWorld(D - 1 - zStairCut0, 2, lx, lz);
    if (inReg(lx, lz, rx0, rx1, rz0, rz1)) {
        float topY = static_cast<float>(blk.height + 1);
        float botY = static_cast<float>(1 + startFloor * FLOOR_HEIGHT);
        LadderPlacement lad;
        lad.climbBox = {{lx + 0.1f, botY, lz + 0.1f}, {lx + 0.9f, topY, lz + 0.9f}};
        lad.wallNormal = {static_cast<float>(-inDirX), 0.0f, static_cast<float>(-inDirZ)};
        lad.bottomY = botY;
        lad.topY = topY;
        lad.regX = regX;
        lad.regZ = regZ;
        state.ladders.push_back(lad);
    }
}

} // namespace mega::downtown
