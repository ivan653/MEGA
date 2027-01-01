#include "world/gen/ModularTileGenerator.hpp"
#include "world/gen/DowntownInternal.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <queue>

namespace mega {

namespace {

bool matchesWildcard(const std::string& pattern, const std::string& value) {
    return pattern == "*" || pattern == value;
}

struct RuleEval {
    bool allowed = true;
    float weightMult = 1.0f;
    int minDist = 0;
    float doorChance = 0.0f;
    float lockedChance = 0.0f;
};

RuleEval evaluateInteraction(const TileSetConfig& cfg,
                             const std::string& typeA, const std::string& tagA,
                             const std::string& typeB, const std::string& tagB) {
    RuleEval ev;
    bool matchedAny = false;
    for (const auto& r : cfg.interactions) {
        bool fwd = matchesWildcard(r.tileTypeA, typeA) && matchesWildcard(r.portTagA, tagA) &&
                   matchesWildcard(r.tileTypeB, typeB) && matchesWildcard(r.portTagB, tagB);
        bool rev = matchesWildcard(r.tileTypeA, typeB) && matchesWildcard(r.portTagA, tagB) &&
                   matchesWildcard(r.tileTypeB, typeA) && matchesWildcard(r.portTagB, tagA);
        if (!fwd && !rev) continue;
        matchedAny = true;
        if (!r.allowed) {
            ev.allowed = false;
            return ev;
        }
        ev.weightMult *= std::max(0.0f, r.weightMultiplier);
        ev.minDist = std::max(ev.minDist, r.minDistanceBetween);
        ev.doorChance = std::max(ev.doorChance, r.doorSpawnChance);
        ev.lockedChance = std::max(ev.lockedChance, r.lockedDoorChance);
    }
    // Require port tags to match if no explicit rule bridged different tags
    if (!matchedAny && tagA != tagB) {
        ev.allowed = false;
    }
    return ev;
}

void rotatedSize(const TileTypeDef& t, int rot90, int& outSX, int& outSZ) {
    if ((rot90 & 1) == 0) {
        outSX = t.width;
        outSZ = t.depth;
    } else {
        outSX = t.depth;
        outSZ = t.width;
    }
}

// Compute world-space port coordinates for a tile placed at (wx, fy, wz) with rotation rot90
WorldPortInstance computeWorldPort(const TileTypeDef& t, const TilePort& p,
                                   int wx, int fy, int cy, int wz, int rot90) {
    int sx = 0, sz = 0;
    rotatedSize(t, rot90, sx, sz);

    PortSide rs = rotatePortSideCW(p.side, rot90);
    WorldPortInstance wp;
    wp.side = rs;
    wp.width = p.width;
    wp.height = p.height;
    wp.portTag = p.portTag;

    if (rs == PortSide::Up || rs == PortSide::Down) {
        int lx = std::clamp(p.offsetAlong, 1, std::max(1, t.width - 2));
        int lz = std::clamp(p.offsetDepth, 1, std::max(1, t.depth - 2));
        // Rotate (lx, lz) CW inside tile
        int rx = lx, rz = lz;
        int curW = t.width, curD = t.depth;
        for (int r = 0; r < (rot90 & 3); ++r) {
            int nx = curD - 1 - rz;
            int nz = rx;
            rx = nx;
            rz = nz;
            std::swap(curW, curD);
        }
        wp.worldX = wx + std::clamp(rx, 1, std::max(1, sx - 2));
        wp.worldZ = wz + std::clamp(rz, 1, std::max(1, sz - 2));
        wp.worldY = (rs == PortSide::Down) ? fy : cy;
        return wp;
    }

    int alongMax = (rs == PortSide::North || rs == PortSide::South) ? sx : sz;
    int off = std::clamp(p.offsetAlong, 1, std::max(1, alongMax - p.width - 1));

    wp.worldY = fy + p.localY;
    switch (rs) {
        case PortSide::North:
            wp.worldX = wx + off;
            wp.worldZ = wz;
            break;
        case PortSide::South:
            wp.worldX = wx + off;
            wp.worldZ = wz + sz - 1;
            break;
        case PortSide::West:
            wp.worldX = wx;
            wp.worldZ = wz + off;
            break;
        case PortSide::East:
            wp.worldX = wx + sx - 1;
            wp.worldZ = wz + off;
            break;
        default:
            break;
    }
    return wp;
}

bool aabbInteriorOverlap(const AABB& a, const AABB& b) {
    const float eps = 0.05f;
    return (a.min.x + eps < b.max.x) && (a.max.x - eps > b.min.x) &&
           (a.min.y + eps < b.max.y) && (a.max.y - eps > b.min.y) &&
           (a.min.z + eps < b.max.z) && (a.max.z - eps > b.min.z);
}

const TileVariantDef& pickVariant(const TileTypeDef& t, Rng& rng) {
    static const TileVariantDef kFallback{};
    if (t.variants.empty()) return kFallback;
    float sum = 0.0f;
    for (const auto& v : t.variants) sum += std::max(0.0f, v.weight);
    if (sum <= 1e-5f) return t.variants.front();
    float r = rng.nextFloat() * sum;
    float acc = 0.0f;
    for (const auto& v : t.variants) {
        acc += std::max(0.0f, v.weight);
        if (r <= acc) return v;
    }
    return t.variants.back();
}

void carvePortOpening(WorldGrid& world,
                      const PlacedTileRecord& a, const WorldPortInstance& pa,
                      const PlacedTileRecord& b, const WorldPortInstance& pb) {
    if (pa.side == PortSide::Down || pa.side == PortSide::Up) {
        int minY = std::min(a.floorY, b.floorY);
        int maxY = std::max(a.ceilingY, b.ceilingY);
        for (int y = minY; y <= maxY; ++y) {
            world.setBlock(pa.worldX, y, pa.worldZ, BlockType::Air);
        }
        return;
    }

    int openW = std::min(pa.width, pb.width);
    int openH = std::min(pa.height, pb.height);
    int baseY = std::min(a.floorY, b.floorY);
    int topY = std::max(a.floorY, b.floorY) + openH;

    for (int d = 0; d < openW; ++d) {
        int ax = pa.worldX + ((pa.side == PortSide::North || pa.side == PortSide::South) ? d : 0);
        int az = pa.worldZ + ((pa.side == PortSide::East || pa.side == PortSide::West) ? d : 0);
        int bx = pb.worldX + ((pb.side == PortSide::North || pb.side == PortSide::South) ? d : 0);
        int bz = pb.worldZ + ((pb.side == PortSide::East || pb.side == PortSide::West) ? d : 0);

        for (int y = baseY; y < topY; ++y) {
            world.setBlock(ax, y, az, BlockType::Air);
            world.setBlock(bx, y, bz, BlockType::Air);
        }

        // Fill floor under threshold if heights differ so player can step across
        int stepY = std::min(a.floorY, b.floorY);
        world.setBlock(ax, stepY - 1, az, BlockType::TechPanel);
        world.setBlock(bx, stepY - 1, bz, BlockType::TechPanel);
        if (std::abs(a.floorY - b.floorY) >= 1) {
            int highY = std::max(a.floorY, b.floorY);
            int lowX = (a.floorY < b.floorY) ? ax : bx;
            int lowZ = (a.floorY < b.floorY) ? az : bz;
            for (int y = stepY; y < highY; ++y) {
                world.setBlock(lowX, y, lowZ, BlockType::Grate, y == highY - 1);
            }
        }
    }
}

Vec3 resolveAnchorPos(const PlacedTileRecord& rec, PropAnchor anchor, const Vec3& offset) {
    float cx = static_cast<float>(rec.worldX) + static_cast<float>(rec.sizeX) * 0.5f;
    float cz = static_cast<float>(rec.worldZ) + static_cast<float>(rec.sizeZ) * 0.5f;
    float fy = static_cast<float>(rec.floorY);
    Vec3 base{cx, fy, cz};
    switch (anchor) {
        case PropAnchor::Center:    break;
        case PropAnchor::WallNorth: base = {cx, fy, static_cast<float>(rec.worldZ) + 1.2f}; break;
        case PropAnchor::WallSouth: base = {cx, fy, static_cast<float>(rec.worldZ + rec.sizeZ) - 1.2f}; break;
        case PropAnchor::WallWest:  base = {static_cast<float>(rec.worldX) + 1.2f, fy, cz}; break;
        case PropAnchor::WallEast:  base = {static_cast<float>(rec.worldX + rec.sizeX) - 1.2f, fy, cz}; break;
        case PropAnchor::CornerNW:  base = {static_cast<float>(rec.worldX) + 1.3f, fy, static_cast<float>(rec.worldZ) + 1.3f}; break;
        case PropAnchor::CornerNE:  base = {static_cast<float>(rec.worldX + rec.sizeX) - 1.3f, fy, static_cast<float>(rec.worldZ) + 1.3f}; break;
        case PropAnchor::CornerSW:  base = {static_cast<float>(rec.worldX) + 1.3f, fy, static_cast<float>(rec.worldZ + rec.sizeZ) - 1.3f}; break;
        case PropAnchor::CornerSE:  base = {static_cast<float>(rec.worldX + rec.sizeX) - 1.3f, fy, static_cast<float>(rec.worldZ + rec.sizeZ) - 1.3f}; break;
    }
    return base + offset;
}

LootSource lootSourceForProp(TilePropKind k) {
    switch (k) {
        case TilePropKind::Crate:        return LootSource::Crate;
        case TilePropKind::Cabinet:      return LootSource::CabinetShelf;
        case TilePropKind::RareCabinet:  return LootSource::RareCabinet;
        case TilePropKind::ShelvingRack: return LootSource::ShelvingRack;
        case TilePropKind::Locker:       return LootSource::Locker;
        default:                         return LootSource::Crate;
    }
}

void spawnTileProps(MegaResult& res, const PlacedTileRecord& rec,
                    const TileTypeDef& tile, Rng& rng) {
    for (const auto& pr : tile.props) {
        if (rng.nextFloat() > pr.spawnChance) continue;
        int count = std::max(1, pr.minCount);
        if (pr.maxCount > pr.minCount) {
            count = rng.rangeInt(pr.minCount, pr.maxCount);
        }
        for (int i = 0; i < count; ++i) {
            Vec3 jitter{(i > 0 ? (rng.nextFloat() * 1.2f - 0.6f) : 0.0f), 0.0f,
                        (i > 0 ? (rng.nextFloat() * 1.2f - 0.6f) : 0.0f)};
            Vec3 p;
            if (pr.useExactPos) {
                float lx = pr.exactPos.x;
                float lz = pr.exactPos.z;
                float curW = static_cast<float>(tile.width);
                float curD = static_cast<float>(tile.depth);
                for (int r = 0; r < (rec.rotation90 & 3); ++r) {
                    float nx = curD - lz;
                    float nz = lx;
                    lx = nx;
                    lz = nz;
                    std::swap(curW, curD);
                }
                p = Vec3{static_cast<float>(rec.worldX) + lx,
                         static_cast<float>(rec.floorY) + pr.exactPos.y,
                         static_cast<float>(rec.worldZ) + lz} + jitter;
            } else {
                p = resolveAnchorPos(rec, pr.anchor, pr.localOffset + jitter);
            }

            float sx = std::clamp(pr.scale.x, 0.2f, 6.0f);
            float sy = std::clamp(pr.scale.y, 0.2f, 6.0f);
            float sz = std::clamp(pr.scale.z, 0.2f, 6.0f);
            switch (pr.kind) {
                case TilePropKind::Crate: {
                    AABB box{{p.x - 0.42f * sx, p.y, p.z - 0.42f * sz},
                             {p.x + 0.42f * sx, p.y + 0.84f * sy, p.z + 0.42f * sz}};
                    res.world.addProp(box, BlockType::HazardStripe, true, false, true, 0, 0);
                    LootSurface ls;
                    ls.source = LootSource::Crate;
                    ls.surfaceBox = {{box.min.x + 0.06f, box.max.y, box.min.z + 0.06f},
                                     {box.max.x - 0.06f, box.max.y + 0.7f, box.max.z - 0.06f}};
                    res.lootSurfaces.push_back(ls);
                    break;
                }
                case TilePropKind::Cabinet:
                case TilePropKind::RareCabinet: {
                    bool rare = (pr.kind == TilePropKind::RareCabinet);
                    DoubleCabinetPlacement cab;
                    cab.leftHingePos = {p.x - 0.56f * sx, p.y, p.z};
                    cab.rightHingePos = {p.x + 0.56f * sx, p.y, p.z};
                    cab.isRare = rare;
                    res.cabinets.push_back(cab);
                    AABB body{{p.x - 0.58f * sx, p.y, p.z - 0.28f * sz},
                              {p.x + 0.58f * sx, p.y + 1.96f * sy, p.z + 0.28f * sz}};
                    res.world.addProp(body, rare ? BlockType::DarkSteel : BlockType::RustPlate, true, false, true, 0, 0);
                    LootSurface ls;
                    ls.source = lootSourceForProp(pr.kind);
                    ls.surfaceBox = {{p.x - 0.48f * sx, p.y + 0.95f * sy, p.z - 0.22f * sz},
                                     {p.x + 0.48f * sx, p.y + 1.65f * sy, p.z + 0.22f * sz}};
                    res.lootSurfaces.push_back(ls);
                    break;
                }
                case TilePropKind::ShelvingRack: {
                    AABB rack{{p.x - 0.65f * sx, p.y, p.z - 0.28f * sz},
                              {p.x + 0.65f * sx, p.y + 1.85f * sy, p.z + 0.28f * sz}};
                    res.world.addProp(rack, BlockType::Grate, true, false, true, 0, 0);
                    LootSurface ls;
                    ls.source = LootSource::ShelvingRack;
                    ls.surfaceBox = {{p.x - 0.55f * sx, p.y + 0.9f * sy, p.z - 0.22f * sz},
                                     {p.x + 0.55f * sx, p.y + 1.55f * sy, p.z + 0.22f * sz}};
                    res.lootSurfaces.push_back(ls);
                    break;
                }
                case TilePropKind::Locker: {
                    LockerPlacement lk;
                    lk.hingePos = p;
                    lk.interiorBox = {{p.x - 0.45f * sx, p.y, p.z - 0.45f * sz},
                                      {p.x + 0.45f * sx, p.y + 2.05f * sy, p.z + 0.45f * sz}};
                    res.lockers.push_back(lk);
                    res.world.addProp(lk.interiorBox, BlockType::RustPlate, true, false, true, 0, 0);
                    LootSurface ls;
                    ls.source = LootSource::Locker;
                    ls.surfaceBox = {{p.x - 0.35f * sx, p.y + 0.05f, p.z - 0.35f * sz},
                                     {p.x + 0.35f * sx, p.y + 1.2f * sy, p.z + 0.35f * sz}};
                    res.lootSurfaces.push_back(ls);
                    break;
                }
                case TilePropKind::Hatch: {
                    HatchPlacement hp;
                    hp.hingePos = {p.x - 0.5f, p.y, p.z - 0.48f};
                    hp.cellX = static_cast<int>(std::floor(p.x));
                    hp.cellZ = static_cast<int>(std::floor(p.z));
                    res.hatches.push_back(hp);
                    break;
                }
                case TilePropKind::Ladder: {
                    LadderPlacement lp;
                    lp.bottomY = static_cast<float>(rec.floorY - 6);
                    lp.topY = static_cast<float>(rec.floorY);
                    lp.climbBox = {{p.x - 0.4f, lp.bottomY, p.z - 0.4f},
                                   {p.x + 0.4f, lp.topY + 0.5f, p.z + 0.4f}};
                    res.ladders.push_back(lp);
                    // Visual ladder rails so it appears in 3D preview as well
                    res.world.addProp({{p.x - 0.35f, static_cast<float>(rec.floorY), p.z - 0.08f},
                                       {p.x - 0.27f, static_cast<float>(rec.ceilingY), p.z + 0.08f}},
                                      BlockType::RustPlate, false, false, true, 0, 0);
                    res.world.addProp({{p.x + 0.27f, static_cast<float>(rec.floorY), p.z - 0.08f},
                                       {p.x + 0.35f, static_cast<float>(rec.ceilingY), p.z + 0.08f}},
                                      BlockType::RustPlate, false, false, true, 0, 0);
                    break;
                }
                case TilePropKind::RatBurrow: {
                    RatBurrowPlacement rb;
                    rb.pos = p;
                    rb.floorY = static_cast<float>(rec.floorY);
                    rb.seed = static_cast<uint64_t>(rng.nextU32());
                    res.ratBurrows.push_back(rb);
                    break;
                }
                case TilePropKind::MossPatch: {
                    MossPatchPlacement mp;
                    mp.centerPos = p;
                    mp.patchSeed = static_cast<uint64_t>(rng.nextU32());
                    res.mossPatches.push_back(mp);
                    break;
                }
                case TilePropKind::Lamp: {
                    PointLight3D pl;
                    pl.pos = p;
                    pl.radius = 16.0f;
                    pl.intensity = 1.4f;
                    res.pointLights.push_back(pl);
                    AABB lampBox{{p.x - 0.25f, p.y - 0.08f, p.z - 0.25f},
                                 {p.x + 0.25f, p.y + 0.08f, p.z + 0.25f}};
                    res.world.addProp(lampBox, BlockType::ReactorGlow, false, true, true, 0, 0);
                    break;
                }
                case TilePropKind::RoomDoor: {
                    RoomDoorPlacement rd;
                    rd.hingePos = p;
                    res.roomDoors.push_back(rd);
                    break;
                }
                case TilePropKind::CustomModel: {
                    AABB modelBox{{p.x - 0.65f * sx, p.y, p.z - 0.65f * sz},
                                  {p.x + 0.65f * sx, p.y + 1.30f * sy, p.z + 0.65f * sz}};
                    res.world.addProp(modelBox, BlockType::HazardStripe, true, false, true, 0, 0);
                    break;
                }
            }
        }
    }
}

} // namespace

ModularGenOutput ModularTileGenerator::generate(const TileSetConfig& cfg,
                                                uint64_t seed,
                                                const GameSettings& settings,
                                                const HeightMapOverride* heightOverride) {
    auto t0 = std::chrono::steady_clock::now();
    ModularGenOutput out;
    out.result.seed = seed;

    // Code-first macro-region biome hook (Downtown preserves macro street/block patterns AND applies user-edited TileTypeDefs!)
    if (cfg.regionGeneratorId == "downtown_macro") {
        out.result.activeBiome = BiomeType::Downtown;
        out.result.isCustomTileSet = true;
        out.result.spawnPos = {45.0f, 1.0f, 65.0f};
        out.result.loadedRegions.insert({0, 0});
        out.result.activeTileSet = std::make_shared<TileSetConfig>(cfg);
        downtown::generateDowntownRegion(out.result, 0, 0, settings);

        auto recordPlacedTile = [&](const std::string& typeId, int wx, int fy, int wz) {
            const TileTypeDef* def = cfg.findTile(typeId);
            if (!def) return;
            PlacedTileRecord r;
            r.instanceId = static_cast<int>(out.placedTiles.size());
            r.tileTypeId = def->id;
            r.variantId = def->variants.empty() ? "default" : def->variants.front().id;
            r.category = def->category;
            r.worldX = wx;
            r.worldZ = wz;
            r.sizeX = def->width;
            r.sizeZ = def->depth;
            r.floorY = fy;
            r.ceilingY = fy + std::max(2, def->baseCeilingY - def->baseFloorY);
            r.bounds = {{static_cast<float>(wx), static_cast<float>(fy - 1), static_cast<float>(wz)},
                        {static_cast<float>(wx + def->width), static_cast<float>(r.ceilingY + 1), static_cast<float>(wz + def->depth)}};
            out.placedTiles.push_back(std::move(r));
        };

        auto xBands = downtown::queryAxisBands(seed, 0, 0, cfg::REGION_SIZE);
        auto zBands = downtown::queryAxisBands(seed, 1, 0, cfg::REGION_SIZE);
        for (const auto& bx : xBands) {
            recordPlacedTile("downtown_street", bx.streetStart, 1, 56);
            for (const auto& bz : zBands) {
                auto blk = downtown::describeBlock(seed, bx, bz);
                recordPlacedTile("downtown_block_tower", blk.x0, 1, blk.z0);
            }
        }
        auto t1 = std::chrono::steady_clock::now();
        out.generationMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
        out.result.generationMs = out.generationMs;
        return out;
    }

    // =========================================================================
    // HIERARCHICAL BIOME FLOW GRAPH GENERATOR (Spine -> Branch Rules -> Clusters)
    // Supports StrictSequence, SemiStructured, OrganicChaotic & PrefabCluster
    // with ZERO room/corridor overlaps and guaranteed carved doorways!
    // =========================================================================
    if (cfg.flowGraph.enabled && cfg.regionGeneratorId.empty() && !cfg.tiles.empty()) {
        out.result.activeBiome = BiomeType::UtilityComplex;
        out.result.isCustomTileSet = true;
        out.result.activeTileSet = std::make_shared<TileSetConfig>(cfg);
        Rng rng(seed);
        const auto& fg = cfg.flowGraph;

        auto isFree = [&](int wx, int wz, int sx, int sz) -> bool {
            for (const auto& r : out.placedTiles) {
                if (wx < r.worldX + r.sizeX && wx + sx > r.worldX &&
                    wz < r.worldZ + r.sizeZ && wz + sz > r.worldZ) {
                    return false;
                }
            }
            return true;
        };

        auto carvePassageBetween = [&](const PlacedTileRecord& a, const PlacedTileRecord& b) {
            int fy = std::max(a.floorY, b.floorY);
            int topY = std::min(a.ceilingY, b.ceilingY) - 1;
            if (topY < fy + 1) return;
            bool bothCorridors = (a.category == TileCategory::Corridor && b.category == TileCategory::Corridor);
            int openTop = bothCorridors ? topY : std::min(topY, fy + 2);
            // East-West touching
            if (a.worldX + a.sizeX == b.worldX || b.worldX + b.sizeX == a.worldX) {
                int wx = (a.worldX + a.sizeX == b.worldX) ? b.worldX : a.worldX;
                int oz0 = std::max(a.worldZ, b.worldZ) + 1;
                int oz1 = std::min(a.worldZ + a.sizeZ, b.worldZ + b.sizeZ) - 2;
                if (oz1 >= oz0) {
                    int zA = bothCorridors ? oz0 : (oz0 + oz1) / 2;
                    int zB = bothCorridors ? oz1 : std::min(oz1, zA + 1);
                    out.result.world.fillBox(wx - 1, fy, zA, wx, openTop, zB, BlockType::Air);
                    out.result.world.fillBox(wx - 1, fy - 1, zA, wx, fy - 1, zB, BlockType::TechPanel);
                }
            }
            // North-South touching
            if (a.worldZ + a.sizeZ == b.worldZ || b.worldZ + b.sizeZ == a.worldZ) {
                int wz = (a.worldZ + a.sizeZ == b.worldZ) ? b.worldZ : a.worldZ;
                int ox0 = std::max(a.worldX, b.worldX) + 1;
                int ox1 = std::min(a.worldX + a.sizeX, b.worldX + b.sizeX) - 2;
                if (ox1 >= ox0) {
                    int xA = bothCorridors ? ox0 : (ox0 + ox1) / 2;
                    int xB = bothCorridors ? ox1 : std::min(ox1, xA + 1);
                    out.result.world.fillBox(xA, fy, wz - 1, xB, openTop, wz, BlockType::Air);
                    out.result.world.fillBox(xA, fy - 1, wz - 1, xB, fy - 1, wz, BlockType::TechPanel);
                }
            }
        };

        auto carveTunnelBox = [&](const std::string& label, int wx, int wz, int sx, int sz, int fy, int h) -> int {
            int cy = fy + std::clamp(h, 3, 7);
            out.result.world.fillBox(wx, fy - 1, wz, wx + sx - 1, cy, wz + sz - 1, BlockType::Concrete);
            out.result.world.fillBox(wx + 1, fy, wz + 1, wx + sx - 2, cy - 1, wz + sz - 2, BlockType::Air);
            out.result.world.fillBox(wx + 1, fy - 1, wz + 1, wx + sx - 2, fy - 1, wz + sz - 2, BlockType::TechPanel);
            out.result.world.fillBox(wx + 1, cy, wz + 1, wx + sx - 2, cy, wz + sz - 2, BlockType::DarkSteel);

            // Cold industrial ceiling lamp in center of tunnel segment
            float lx = static_cast<float>(wx) + static_cast<float>(sx) * 0.5f;
            float lz = static_cast<float>(wz) + static_cast<float>(sz) * 0.5f;
            out.result.world.addProp({{lx - 0.3f, static_cast<float>(cy) - 0.12f, lz - 0.3f},
                                      {lx + 0.3f, static_cast<float>(cy), lz + 0.3f}},
                                     BlockType::ReactorGlow, false, true, true, 0, 0);
            PointLight3D pl;
            pl.pos = {lx, static_cast<float>(cy) - 0.3f, lz};
            pl.radius = 16.0f;
            pl.intensity = 1.25f;
            out.result.pointLights.push_back(pl);

            PlacedTileRecord rec;
            rec.instanceId = static_cast<int>(out.placedTiles.size());
            rec.tileTypeId = label;
            rec.variantId = "spine";
            rec.category = TileCategory::Corridor;
            rec.worldX = wx; rec.worldZ = wz; rec.sizeX = sx; rec.sizeZ = sz;
            rec.floorY = fy; rec.ceilingY = cy;
            rec.bounds = {{static_cast<float>(wx), static_cast<float>(fy - 1), static_cast<float>(wz)},
                          {static_cast<float>(wx + sx), static_cast<float>(cy + 1), static_cast<float>(wz + sz)}};
            out.placedTiles.push_back(std::move(rec));
            return static_cast<int>(out.placedTiles.size()) - 1;
        };

        auto placeFlowRoom = [&](const TileTypeDef& def, int wx, int wz, int fy, int rot90,
                                 const std::string& clusterTag) -> int {
            const TileVariantDef& var = pickVariant(def, rng);
            int sx = 0, sz = 0;
            rotatedSize(def, rot90, sx, sz);
            int cy = fy + std::max(2, (def.baseCeilingY - def.baseFloorY) + var.heightDelta);

            PlacedTileRecord rec;
            rec.instanceId = static_cast<int>(out.placedTiles.size());
            rec.tileTypeId = def.id;
            rec.variantId = clusterTag.empty() ? var.id : clusterTag;
            rec.category = def.category;
            rec.worldX = wx; rec.worldZ = wz; rec.sizeX = sx; rec.sizeZ = sz;
            rec.floorY = fy; rec.ceilingY = cy;
            rec.rotation90 = rot90;
            rec.bounds = {{static_cast<float>(wx), static_cast<float>(fy - 1), static_cast<float>(wz)},
                          {static_cast<float>(wx + sx), static_cast<float>(cy + 1), static_cast<float>(wz + sz)}};
            for (const auto& p : def.ports) {
                rec.ports.push_back(computeWorldPort(def, p, wx, fy, cy, wz, rot90));
            }

            TileCarveContext ctx{def, var, wx, wz, sx, sz, fy, cy, rot90};
            const TileCarverFn* fn = TileCarverRegistry::instance().find(def.carverId);
            if (!fn) fn = TileCarverRegistry::instance().find("box_room");
            if (fn) (*fn)(out.result.world, ctx, rng);
            // Do NOT carve unconnected TilePort holes into void — carvePassageBetween opens only real connections!
            applyTileOverrides(out.result.world, ctx, /*carvePorts=*/false);
            spawnTileProps(out.result, rec, def, rng);
            if (!var.extraProps.empty()) {
                TileTypeDef varPropHost = def;
                varPropHost.props = var.extraProps;
                spawnTileProps(out.result, rec, varPropHost, rng);
            }

            out.placedTiles.push_back(std::move(rec));
            return static_cast<int>(out.placedTiles.size()) - 1;
        };

        auto attachCoords = [](const PlacedTileRecord& parent, int dir, int csx, int csz, int& outX, int& outZ) {
            if (dir == 0) { // North (-Z)
                outX = parent.worldX + (parent.sizeX - csx) / 2;
                outZ = parent.worldZ - csz;
            } else if (dir == 1) { // East (+X)
                outX = parent.worldX + parent.sizeX;
                outZ = parent.worldZ + (parent.sizeZ - csz) / 2;
            } else if (dir == 2) { // South (+Z)
                outX = parent.worldX + (parent.sizeX - csx) / 2;
                outZ = parent.worldZ + parent.sizeZ;
            } else { // West (-X)
                outX = parent.worldX - csx;
                outZ = parent.worldZ + (parent.sizeZ - csz) / 2;
            }
        };

        // 1) Optional Starter Root Room at (0, 0) — if rootTileId == "__none__", start straight on the Main Tunnel Spine!
        int prevIdx = -1;
        if (cfg.rootTileId != "__none__") {
            const TileTypeDef* rootDef = cfg.findTile(cfg.rootTileId);
            if (!rootDef) rootDef = &cfg.tiles.front();
            prevIdx = placeFlowRoom(*rootDef, 0, 0, rootDef->baseFloorY, 0, "starter");
            out.result.spawnPos = {
                static_cast<float>(out.placedTiles[prevIdx].worldX) + out.placedTiles[prevIdx].sizeX * 0.5f,
                static_cast<float>(out.placedTiles[prevIdx].floorY),
                static_cast<float>(out.placedTiles[prevIdx].worldZ) + out.placedTiles[prevIdx].sizeZ * 0.5f
            };
        }

        // 2) Build Main Spine Tunnel (with controlled turns/meander)
        int spineDir = 1; // Start going East (+X)
        int segLen = std::clamp(fg.spineSegmentMeters, 6, 20);
        int spW = std::clamp(fg.spineWidth, 3, 8);
        int spH = std::clamp(fg.spineHeight, 3, 7);
        int spCount = std::clamp(fg.spineLength, 2, 32);

        struct SpineNode { int tileIdx; int dir; };
        std::vector<SpineNode> spineNodes;

        for (int s = 0; s < spCount; ++s) {
            int tryDirs[3] = {spineDir, (spineDir + 1) & 3, (spineDir + 3) & 3};
            if (s > 1 && rng.chance(fg.spineTurnChance)) {
                int turn = rng.chance(0.5f) ? ((spineDir + 1) & 3) : ((spineDir + 3) & 3);
                tryDirs[0] = turn;
                tryDirs[1] = spineDir;
                tryDirs[2] = (turn + 2) & 3;
            }
            bool placed = false;
            for (int d : tryDirs) {
                int sx = (d == 1 || d == 3) ? segLen : spW;
                int sz = (d == 0 || d == 2) ? segLen : spW;
                int nx = 0, nz = 0;
                if (prevIdx >= 0) {
                    attachCoords(out.placedTiles[prevIdx], d, sx, sz, nx, nz);
                }
                if (!isFree(nx, nz, sx, sz)) continue;
                int idx = carveTunnelBox("main_tunnel", nx, nz, sx, sz, 1, spH);
                if (prevIdx >= 0) {
                    carvePassageBetween(out.placedTiles[prevIdx], out.placedTiles[idx]);
                } else {
                    out.result.spawnPos = {
                        static_cast<float>(nx) + static_cast<float>(sx) * 0.5f,
                        1.0f,
                        static_cast<float>(nz) + static_cast<float>(sz) * 0.5f
                    };
                }
                spineNodes.push_back({idx, d});
                prevIdx = idx;
                spineDir = d;
                placed = true;
                break;
            }
            if (!placed) break;
        }

        // Helper: grow a ClusterDef starting from entryTileIdx going in outward direction `dir`
        auto growCluster = [&](const ClusterDef& cl, int entryTileIdx, int dir) {
            if (cl.mode == ClusterStructureMode::PrefabCluster && !cl.prefabRooms.empty()) {
                int minRx = 1e9, minRz = 1e9, maxRx = -1e9, maxRz = -1e9;
                for (const auto& pr : cl.prefabRooms) {
                    const TileTypeDef* td = cfg.findTile(pr.tileTypeId);
                    if (!td) continue;
                    int sx = 0, sz = 0;
                    rotatedSize(*td, pr.rotation90 & 3, sx, sz);
                    minRx = std::min(minRx, pr.relX); minRz = std::min(minRz, pr.relZ);
                    maxRx = std::max(maxRx, pr.relX + sx); maxRz = std::max(maxRz, pr.relZ + sz);
                }
                if (minRx > maxRx) return;
                int bx = 0, bz = 0;
                attachCoords(out.placedTiles[entryTileIdx], dir, maxRx - minRx, maxRz - minRz, bx, bz);
                bool allOk = true;
                for (const auto& pr : cl.prefabRooms) {
                    const TileTypeDef* td = cfg.findTile(pr.tileTypeId);
                    if (!td) continue;
                    int sx = 0, sz = 0;
                    rotatedSize(*td, pr.rotation90 & 3, sx, sz);
                    if (!isFree(bx + (pr.relX - minRx), bz + (pr.relZ - minRz), sx, sz)) { allOk = false; break; }
                }
                if (!allOk) return;
                std::vector<int> placedIds;
                for (const auto& pr : cl.prefabRooms) {
                    const TileTypeDef* td = cfg.findTile(pr.tileTypeId);
                    if (!td) continue;
                    int idx = placeFlowRoom(*td, bx + (pr.relX - minRx), bz + (pr.relZ - minRz), 1, pr.rotation90 & 3, cl.id);
                    carvePassageBetween(out.placedTiles[entryTileIdx], out.placedTiles[idx]);
                    for (int other : placedIds) carvePassageBetween(out.placedTiles[other], out.placedTiles[idx]);
                    placedIds.push_back(idx);
                }
                return;
            }

            if (cl.mode == ClusterStructureMode::OrganicChaotic) {
                if (cl.organicRoomPool.empty()) return;
                std::vector<int> clusterNodes;
                int curAnchor = entryTileIdx;
                int budget = std::clamp(cl.organicRoomBudget, 1, 16);
                for (int k = 0; k < budget; ++k) {
                    const std::string& tid = cl.organicRoomPool[rng.rangeInt(0, static_cast<int>(cl.organicRoomPool.size()) - 1)];
                    const TileTypeDef* td = cfg.findTile(tid);
                    if (!td) continue;
                    int parentIdx = (k == 0 || clusterNodes.empty())
                        ? curAnchor
                        : clusterNodes[rng.rangeInt(0, static_cast<int>(clusterNodes.size()) - 1)];
                    int tryD[4] = {dir, (dir + 1) & 3, (dir + 3) & 3, (dir + 2) & 3};
                    if (k > 0 && rng.chance(cl.chaos)) {
                        std::swap(tryD[0], tryD[rng.rangeInt(1, 2)]);
                    }
                    for (int d : tryD) {
                        int nx = 0, nz = 0;
                        attachCoords(out.placedTiles[parentIdx], d, td->width, td->depth, nx, nz);
                        if (!isFree(nx, nz, td->width, td->depth)) continue;
                        int idx = placeFlowRoom(*td, nx, nz, 1, 0, cl.id);
                        carvePassageBetween(out.placedTiles[parentIdx], out.placedTiles[idx]);
                        clusterNodes.push_back(idx);
                        break;
                    }
                }
                return;
            }

            // StrictSequence: pre-verify the ENTIRE straight chain fits before placing (no silent 90° bends or partial truncation!)
            if (cl.mode == ClusterStructureMode::StrictSequence) {
                struct PlannedRoom { const TileTypeDef* def; int x; int z; };
                std::vector<PlannedRoom> planList;
                PlacedTileRecord simParent = out.placedTiles[entryTileIdx];
                bool fits = true;
                for (const auto& st : cl.stages) {
                    if (st.allowedTileIds.empty()) continue;
                    int lo = std::max(1, st.minCount);
                    int hi = std::max(lo, st.maxCount);
                    int count = (lo == hi) ? lo : rng.rangeInt(lo, hi);
                    for (int c = 0; c < count; ++c) {
                        const std::string& tid = st.allowedTileIds[rng.rangeInt(0, static_cast<int>(st.allowedTileIds.size()) - 1)];
                        const TileTypeDef* td = cfg.findTile(tid);
                        if (!td) continue;
                        int nx = 0, nz = 0;
                        attachCoords(simParent, dir, td->width, td->depth, nx, nz);
                        if (!isFree(nx, nz, td->width, td->depth)) { fits = false; break; }
                        for (const auto& pr : planList) {
                            if (nx < pr.x + pr.def->width && nx + td->width > pr.x &&
                                nz < pr.z + pr.def->depth && nz + td->depth > pr.z) {
                                fits = false;
                                break;
                            }
                        }
                        if (!fits) break;
                        planList.push_back({td, nx, nz});
                        simParent.worldX = nx; simParent.worldZ = nz;
                        simParent.sizeX = td->width; simParent.sizeZ = td->depth;
                    }
                    if (!fits) break;
                }
                if (fits && !planList.empty()) {
                    int curParent = entryTileIdx;
                    for (const auto& pr : planList) {
                        int idx = placeFlowRoom(*pr.def, pr.x, pr.z, 1, 0, cl.id);
                        carvePassageBetween(out.placedTiles[curParent], out.placedTiles[idx]);
                        curParent = idx;
                    }
                }
                return;
            }

            // SemiStructured: walk stages in exact order Stage 0 -> Stage 1 -> ... with optional side rooms
            int curParent = entryTileIdx;
            int curDir = dir;
            for (const auto& st : cl.stages) {
                if (st.allowedTileIds.empty()) continue;
                int lo = std::max(1, st.minCount);
                int hi = std::max(lo, st.maxCount);
                int count = (lo == hi) ? lo : rng.rangeInt(lo, hi);
                for (int c = 0; c < count; ++c) {
                    const std::string& tid = st.allowedTileIds[rng.rangeInt(0, static_cast<int>(st.allowedTileIds.size()) - 1)];
                    const TileTypeDef* td = cfg.findTile(tid);
                    if (!td) continue;
                    int tryD[3] = {curDir, (curDir + 1) & 3, (curDir + 3) & 3};
                    if (cl.mode == ClusterStructureMode::SemiStructured && rng.chance(cl.chaos * 0.5f)) {
                        std::swap(tryD[0], tryD[rng.chance(0.5f) ? 1 : 2]);
                    }
                    bool placed = false;
                    for (int d : tryD) {
                        int nx = 0, nz = 0;
                        attachCoords(out.placedTiles[curParent], d, td->width, td->depth, nx, nz);
                        if (!isFree(nx, nz, td->width, td->depth)) continue;
                        int idx = placeFlowRoom(*td, nx, nz, 1, 0, cl.id);
                        carvePassageBetween(out.placedTiles[curParent], out.placedTiles[idx]);
                        curParent = idx;
                        curDir = d;
                        placed = true;
                        break;
                    }
                    if (!placed) break;

                    // Optional side-room branch in SemiStructured mode
                    if (cl.mode == ClusterStructureMode::SemiStructured &&
                        !st.sideTileIds.empty() && rng.chance(st.sideBranchChance)) {
                        const std::string& sid = st.sideTileIds[rng.rangeInt(0, static_cast<int>(st.sideTileIds.size()) - 1)];
                        if (const TileTypeDef* stdDef = cfg.findTile(sid)) {
                            int sideDirs[2] = {(curDir + 1) & 3, (curDir + 3) & 3};
                            for (int sd : sideDirs) {
                                int sx = 0, sz = 0;
                                attachCoords(out.placedTiles[curParent], sd, stdDef->width, stdDef->depth, sx, sz);
                                if (!isFree(sx, sz, stdDef->width, stdDef->depth)) continue;
                                int sidx = placeFlowRoom(*stdDef, sx, sz, 1, 0, cl.id);
                                carvePassageBetween(out.placedTiles[curParent], out.placedTiles[sidx]);
                                break;
                            }
                        }
                    }
                }
            }
        };

        // 3) Evaluate Branch Rules along Main Spine
        std::vector<int> ruleLastSeg(fg.branchRules.size(), -100);
        std::vector<int> ruleCount(fg.branchRules.size(), 0);
        for (size_t si = 0; si < spineNodes.size(); ++si) {
            const auto& sn = spineNodes[si];
            for (size_t ri = 0; ri < fg.branchRules.size(); ++ri) {
                const auto& br = fg.branchRules[ri];
                if (!br.enabled) continue;
                if (ruleCount[ri] >= br.maxInstances) continue;
                if (static_cast<int>(si) - ruleLastSeg[ri] < std::max(1, br.minSpacing)) continue;
                if (!rng.chance(br.chance)) continue;

                // Determine outward branch direction (Left = (dir+3)&3, Right = (dir+1)&3)
                std::vector<int> candDirs;
                if (br.side == BranchSideMode::Left) candDirs.push_back((sn.dir + 3) & 3);
                else if (br.side == BranchSideMode::Right) candDirs.push_back((sn.dir + 1) & 3);
                else {
                    if (rng.chance(0.5f)) { candDirs.push_back((sn.dir + 1) & 3); candDirs.push_back((sn.dir + 3) & 3); }
                    else                  { candDirs.push_back((sn.dir + 3) & 3); candDirs.push_back((sn.dir + 1) & 3); }
                }

                for (int bDir : candDirs) {
                    int entryIdx = sn.tileIdx;
                    if (br.viaSubTunnel) {
                        int subL = std::clamp(br.subTunnelLength, 4, 24);
                        int subW = std::clamp(br.subTunnelWidth, 3, 6);
                        int sx = (bDir == 1 || bDir == 3) ? subL : subW;
                        int sz = (bDir == 0 || bDir == 2) ? subL : subW;
                        int nx = 0, nz = 0;
                        attachCoords(out.placedTiles[sn.tileIdx], bDir, sx, sz, nx, nz);
                        if (!isFree(nx, nz, sx, sz)) continue;
                        entryIdx = carveTunnelBox("sub_tunnel", nx, nz, sx, sz, 1, spH);
                        carvePassageBetween(out.placedTiles[sn.tileIdx], out.placedTiles[entryIdx]);
                    }

                    size_t beforeRooms = out.placedTiles.size();
                    if (!br.targetClusterId.empty()) {
                        if (const ClusterDef* cl = fg.findCluster(br.targetClusterId)) {
                            growCluster(*cl, entryIdx, bDir);
                        }
                    } else if (!br.targetTileId.empty()) {
                        if (const TileTypeDef* td = cfg.findTile(br.targetTileId)) {
                            int nx = 0, nz = 0;
                            attachCoords(out.placedTiles[entryIdx], bDir, td->width, td->depth, nx, nz);
                            if (isFree(nx, nz, td->width, td->depth)) {
                                int idx = placeFlowRoom(*td, nx, nz, 1, 0, "branch_room");
                                carvePassageBetween(out.placedTiles[entryIdx], out.placedTiles[idx]);
                            }
                        }
                    }
                    if (out.placedTiles.size() > beforeRooms || br.viaSubTunnel) {
                        ruleLastSeg[ri] = static_cast<int>(si);
                        ruleCount[ri]++;
                        break;
                    }
                }
            }
        }

        // 4) Also materialize any user-pinned hand-painted rooms from 2D Map
        for (const auto& pin : cfg.pinnedTiles) {
            const TileTypeDef* td = cfg.findTile(pin.tileTypeId);
            if (!td) continue;
            int idx = placeFlowRoom(*td, pin.worldX, pin.worldZ, pin.floorY, pin.rotation90 & 3, "pinned");
            for (int k = 0; k < idx; ++k) {
                carvePassageBetween(out.placedTiles[k], out.placedTiles[idx]);
            }
        }

        auto t1 = std::chrono::steady_clock::now();
        out.generationMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
        out.result.generationMs = out.generationMs;
        return out;
    }

    // Code-first macro-region biome hook for REAL in-game UtilityComplex (Ring + Spokes + Checkpoints + 9 Districts!)
    if (cfg.regionGeneratorId == "utility_macro") {
        out.result.activeBiome = BiomeType::UtilityComplex;
        out.result.isCustomTileSet = true;
        out.result.spawnPos = {58.0f, 1.0f, 58.2f};
        out.result.activeTileSet = std::make_shared<TileSetConfig>(cfg);

        // Generate central 5-region cross (Starter Region + N/S/E/W Spokes, Checkpoints & inner Districts)
        const int previewRegs[][2] = {{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (const auto& rg : previewRegs) {
            MegaGenerator::generateRegion(out.result, rg[0], rg[1], settings);
        }

        // Carve any user hand-painted / stamped pinnedTiles directly on top of the real UtilityComplex!
        Rng pinRng(seed ^ 0x50114EDULL);
        for (const auto& pin : cfg.pinnedTiles) {
            const TileTypeDef* def = cfg.findTile(pin.tileTypeId);
            if (!def) continue;
            const TileVariantDef& var = pickVariant(*def, pinRng);
            int sx = 0, sz = 0;
            rotatedSize(*def, pin.rotation90 & 3, sx, sz);
            int fy = pin.floorY;
            int cy = (pin.ceilingY > fy) ? pin.ceilingY : (fy + std::max(2, def->baseCeilingY - def->baseFloorY));
            TileCarveContext ctx{*def, var, pin.worldX, pin.worldZ, sx, sz, fy, cy, pin.rotation90 & 3};
            const TileCarverFn* fn = TileCarverRegistry::instance().find(def->carverId);
            if (!fn) fn = TileCarverRegistry::instance().find("box_room");
            if (fn) (*fn)(out.result.world, ctx, pinRng);
            applyTileOverrides(out.result.world, ctx);
        }

        // Populate 2D Map placedTiles from real UtilityComplex corridors, POI rooms, Starter Room & pinnedTiles
        auto pushRec = [&](const std::string& id, TileCategory cat, int wx, int wz, int sx, int sz, int fy, int cy) {
            PlacedTileRecord r;
            r.instanceId = static_cast<int>(out.placedTiles.size());
            r.tileTypeId = id;
            r.variantId = "in_game";
            r.category = cat;
            r.worldX = wx; r.worldZ = wz; r.sizeX = sx; r.sizeZ = sz;
            r.floorY = fy; r.ceilingY = cy;
            r.bounds = {{static_cast<float>(wx), static_cast<float>(fy - 1), static_cast<float>(wz)},
                        {static_cast<float>(wx + sx), static_cast<float>(cy + 1), static_cast<float>(wz + sz)}};
            out.placedTiles.push_back(std::move(r));
        };

        pushRec("utility_starter", TileCategory::Junction, 54, 54, 8, 8, 1, 5);
        for (const auto& c : out.result.corridors) {
            int cx0 = c.x0, cz0 = c.z0;
            int sx = c.alongX ? (c.x1 - c.x0 + 1) : c.width;
            int sz = c.alongX ? c.width : (c.z1 - c.z0 + 1);
            pushRec(c.width >= 5 ? "collector_5m" : "corridor", TileCategory::Corridor,
                    cx0, cz0, std::max(1, sx), std::max(1, sz), 1, 1 + c.height);
        }
        for (const auto& rm : out.result.utilityPoiRooms) {
            const char* nm = "poi_room";
            switch (rm.type) {
                case UtilityPoiType::BoilerHall:          nm = "boiler_hall"; break;
                case UtilityPoiType::RackWarehouse:       nm = "warehouse"; break;
                case UtilityPoiType::ControlRoom:         nm = "control_room"; break;
                case UtilityPoiType::BreakRoom:           nm = "break_room"; break;
                case UtilityPoiType::TransformerRoom:     nm = "transformer"; break;
                case UtilityPoiType::MaintenanceWorkshop: nm = "workshop"; break;
                default: break;
            }
            pushRec(nm, TileCategory::Room, rm.x0, rm.z0,
                    std::max(1, rm.x1 - rm.x0 + 1), std::max(1, rm.z1 - rm.z0 + 1),
                    1, 1 + rm.ceilingHeight);
        }
        for (const auto& pin : cfg.pinnedTiles) {
            const TileTypeDef* def = cfg.findTile(pin.tileTypeId);
            if (!def) continue;
            int sx = 0, sz = 0;
            rotatedSize(*def, pin.rotation90 & 3, sx, sz);
            pushRec(pin.tileTypeId, TileCategory::Custom, pin.worldX, pin.worldZ, sx, sz,
                    pin.floorY, (pin.ceilingY > pin.floorY) ? pin.ceilingY : (pin.floorY + 4));
        }

        auto t1 = std::chrono::steady_clock::now();
        out.generationMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
        out.result.generationMs = out.generationMs;
        return out;
    }

    // Code-first macro-region biome hook for REAL in-game CorrosionSewers!
    if (cfg.regionGeneratorId == "sewer_macro") {
        out.result.activeBiome = BiomeType::UtilityComplex;
        out.result.isCustomTileSet = true;
        out.result.spawnPos = {64.0f, -5.0f, 64.0f};
        out.result.activeTileSet = std::make_shared<TileSetConfig>(cfg);
        MegaGenerator::generateRegion(out.result, 0, 0, settings);

        for (const auto& st : out.result.sewerTunnels) {
            PlacedTileRecord r;
            r.instanceId = static_cast<int>(out.placedTiles.size());
            r.tileTypeId = "sewer_tunnel";
            r.variantId = "in_game";
            r.category = TileCategory::Corridor;
            r.worldX = st.x0; r.worldZ = st.z0;
            r.sizeX = std::max(1, st.x1 - st.x0 + 1);
            r.sizeZ = std::max(1, st.z1 - st.z0 + 1);
            r.floorY = -5; r.ceilingY = -1;
            r.bounds = {{static_cast<float>(r.worldX), -6.0f, static_cast<float>(r.worldZ)},
                        {static_cast<float>(r.worldX + r.sizeX), 0.0f, static_cast<float>(r.worldZ + r.sizeZ)}};
            out.placedTiles.push_back(std::move(r));
        }

        auto t1 = std::chrono::steady_clock::now();
        out.generationMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
        out.result.generationMs = out.generationMs;
        return out;
    }

    out.result.activeBiome = BiomeType::UtilityComplex;
    out.result.isCustomTileSet = true;
    if (cfg.tiles.empty()) return out;

    Rng rng(seed);
    const TileTypeDef* rootDef = cfg.findTile(cfg.rootTileId);
    if (!rootDef) rootDef = &cfg.tiles.front();

    auto placeTile = [&](const TileTypeDef& def, int wx, int baseFy, int wz, int rot90, int depth) -> int {
        const TileVariantDef& var = pickVariant(def, rng);
        int sx = 0, sz = 0;
        rotatedSize(def, rot90, sx, sz);

        int cx = wx + sx / 2;
        int cz = wz + sz / 2;
        int fDelta = heightOverride ? heightOverride->getFloorDelta(cx, cz) : 0;
        int cDelta = heightOverride ? heightOverride->getCeilingDelta(cx, cz) : 0;

        int fy = baseFy + fDelta;
        int nominalH = std::max(2, (def.baseCeilingY - def.baseFloorY) + var.heightDelta + cDelta);
        int cy = fy + nominalH;

        PlacedTileRecord rec;
        rec.instanceId = static_cast<int>(out.placedTiles.size());
        rec.tileTypeId = def.id;
        rec.variantId = var.id;
        rec.category = def.category;
        rec.worldX = wx;
        rec.worldZ = wz;
        rec.sizeX = sx;
        rec.sizeZ = sz;
        rec.floorY = fy;
        rec.ceilingY = cy;
        rec.rotation90 = rot90;
        rec.graphDepth = depth;
        rec.bounds = {
            {static_cast<float>(wx), static_cast<float>(fy - 1), static_cast<float>(wz)},
            {static_cast<float>(wx + sx), static_cast<float>(cy + 1), static_cast<float>(wz + sz)}
        };

        for (const auto& p : def.ports) {
            rec.ports.push_back(computeWorldPort(def, p, wx, fy, cy, wz, rot90));
        }

        // Carve via code-first C++ TileCarverRegistry + remove suppressed carver props + universal post-carver overrides
        TileCarveContext ctx{def, var, wx, wz, sx, sz, fy, cy, rot90};
        const TileCarverFn* fn = TileCarverRegistry::instance().find(def.carverId);
        if (!fn) fn = TileCarverRegistry::instance().find("box_room");
        if (fn) (*fn)(out.result.world, ctx, rng);

        for (const auto& sc : def.suppressedCarverCenters) {
            float lx = sc.x;
            float lz = sc.z;
            float curW = static_cast<float>(def.width);
            float curD = static_cast<float>(def.depth);
            for (int r = 0; r < (rot90 & 3); ++r) {
                float nx = curD - lz;
                float nz = lx;
                lx = nx;
                lz = nz;
                std::swap(curW, curD);
            }
            Vec3 wc{static_cast<float>(wx) + lx, static_cast<float>(fy) + sc.y, static_cast<float>(wz) + lz};
            out.result.world.removePropsNear(wc, 0.12f);
        }

        applyTileOverrides(out.result.world, ctx);

        spawnTileProps(out.result, rec, def, rng);
        if (!var.extraProps.empty()) {
            TileTypeDef varPropHost = def;
            varPropHost.props = var.extraProps;
            spawnTileProps(out.result, rec, varPropHost, rng);
        }
        out.placedTiles.push_back(std::move(rec));
        return static_cast<int>(out.placedTiles.size()) - 1;
    };

    struct OpenPortRef {
        int tileIdx;
        int portIdx;
    };
    std::vector<OpenPortRef> frontier;

    // Place any hand-painted / stamped PinnedTilePlacements FIRST (from 2D World Map Room Brush / Stamp)
    if (!cfg.pinnedTiles.empty()) {
        for (const auto& pin : cfg.pinnedTiles) {
            const TileTypeDef* pDef = cfg.findTile(pin.tileTypeId);
            if (!pDef) continue;
            TileTypeDef overrideDef = *pDef;
            if (pin.ceilingY > pin.floorY) {
                overrideDef.baseFloorY = pin.floorY;
                overrideDef.baseCeilingY = pin.ceilingY;
            }
            int idx = placeTile(overrideDef, pin.worldX, pin.floorY, pin.worldZ, pin.rotation90 & 3, 0);
            for (int pi = 0; pi < static_cast<int>(out.placedTiles[idx].ports.size()); ++pi) {
                frontier.push_back({idx, pi});
            }
        }
        // Auto-carve clean passages between touching pinned tiles whose edges overlap
        for (size_t a = 0; a < out.placedTiles.size(); ++a) {
            for (size_t b = a + 1; b < out.placedTiles.size(); ++b) {
                const auto& ra = out.placedTiles[a];
                const auto& rb = out.placedTiles[b];
                if (std::abs(ra.floorY - rb.floorY) > 1) continue;
                int fy = std::max(ra.floorY, rb.floorY);
                int topY = std::min(ra.ceilingY, rb.ceilingY) - 1;
                if (topY < fy + 1) continue;
                int openTop = std::min(topY, fy + 2);
                // East-West touching
                if (ra.worldX + ra.sizeX == rb.worldX || rb.worldX + rb.sizeX == ra.worldX) {
                    int wx = (ra.worldX + ra.sizeX == rb.worldX) ? rb.worldX : ra.worldX;
                    int oz0 = std::max(ra.worldZ, rb.worldZ) + 1;
                    int oz1 = std::min(ra.worldZ + ra.sizeZ, rb.worldZ + rb.sizeZ) - 2;
                    if (oz1 >= oz0) {
                        int mz = (oz0 + oz1) / 2;
                        out.result.world.fillBox(wx - 1, fy, mz, wx, openTop, std::min(oz1, mz + 1), BlockType::Air);
                    }
                }
                // North-South touching
                if (ra.worldZ + ra.sizeZ == rb.worldZ || rb.worldZ + rb.sizeZ == ra.worldZ) {
                    int wz = (ra.worldZ + ra.sizeZ == rb.worldZ) ? rb.worldZ : ra.worldZ;
                    int ox0 = std::max(ra.worldX, rb.worldX) + 1;
                    int ox1 = std::min(ra.worldX + ra.sizeX, rb.worldX + rb.sizeX) - 2;
                    if (ox1 >= ox0) {
                        int mx = (ox0 + ox1) / 2;
                        out.result.world.fillBox(mx, fy, wz - 1, std::min(ox1, mx + 1), openTop, wz, BlockType::Air);
                    }
                }
            }
        }
    }

    // Place root tile if no pinned tiles were placed
    if (out.placedTiles.empty()) {
        int rootIdx = placeTile(*rootDef, 0, rootDef->baseFloorY, 0, 0, 0);
        for (int pi = 0; pi < static_cast<int>(out.placedTiles[rootIdx].ports.size()); ++pi) {
            frontier.push_back({rootIdx, pi});
        }
    }
    {
        const auto& r = out.placedTiles.front();
        out.result.spawnPos = {
            static_cast<float>(r.worldX) + static_cast<float>(r.sizeX) * 0.5f,
            static_cast<float>(r.floorY),
            static_cast<float>(r.worldZ) + static_cast<float>(r.sizeZ) * 0.5f
        };
    }

    int targetCount = std::clamp(cfg.targetTileCount, 1, 256);

    while (!frontier.empty() && static_cast<int>(out.placedTiles.size()) < targetCount) {
        int pickIdx = rng.rangeInt(0, static_cast<int>(frontier.size()) - 1);
        OpenPortRef open = frontier[pickIdx];
        frontier.erase(frontier.begin() + pickIdx);

        if (out.placedTiles[open.tileIdx].ports[open.portIdx].connectedToTile >= 0) continue;

        const PlacedTileRecord srcTile = out.placedTiles[open.tileIdx];
        const WorldPortInstance srcPort = srcTile.ports[open.portIdx];
        PortSide neededSide = oppositePortSide(srcPort.side);

        struct Candidate {
            const TileTypeDef* def = nullptr;
            int rot90 = 0;
            int matchPortIdx = 0;
            int wx = 0, fy = 0, wz = 0;
            float weight = 0.0f;
            float doorChance = 0.0f;
            float lockedChance = 0.0f;
        };
        std::vector<Candidate> candidates;

        for (const auto& candDef : cfg.tiles) {
            if (candDef.spawnWeight <= 0.0f) continue;

            int maxRots = candDef.allowRotation ? 4 : 1;
            for (int rot = 0; rot < maxRots; ++rot) {
                int csx = 0, csz = 0;
                rotatedSize(candDef, rot, csx, csz);

                for (int cpi = 0; cpi < static_cast<int>(candDef.ports.size()); ++cpi) {
                    const auto& cp = candDef.ports[cpi];
                    PortSide crs = rotatePortSideCW(cp.side, rot);
                    if (crs != neededSide) continue;

                    RuleEval ev = evaluateInteraction(cfg, srcTile.tileTypeId, srcPort.portTag,
                                                      candDef.id, cp.portTag);
                    if (!ev.allowed || ev.weightMult <= 0.0f) {
                        out.rejectedRules++;
                        continue;
                    }

                    // Enforce minDistanceBetween (graph depth distance to nearest same-type tile)
                    if (ev.minDist > 0) {
                        bool tooClose = false;
                        for (const auto& existing : out.placedTiles) {
                            if (existing.tileTypeId == candDef.id) {
                                int hopDist = std::abs((srcTile.graphDepth + 1) - existing.graphDepth);
                                if (hopDist < ev.minDist) {
                                    tooClose = true;
                                    break;
                                }
                            }
                        }
                        if (tooClose) {
                            out.rejectedRules++;
                            continue;
                        }
                    }

                    // Compute aligned world origin (wx, fy, wz) so srcPort and candPort meet flush
                    int candBaseFy = (srcPort.side == PortSide::Down || srcPort.side == PortSide::Up)
                                         ? candDef.baseFloorY
                                         : (srcPort.worldY - cp.localY);
                    int candBaseCy = candBaseFy + std::max(2, candDef.baseCeilingY - candDef.baseFloorY);

                    WorldPortInstance relP = computeWorldPort(candDef, cp, 0, candBaseFy, candBaseCy, 0, rot);
                    int wx = srcPort.worldX - relP.worldX;
                    int wz = srcPort.worldZ - relP.worldZ;
                    int fy = candBaseFy;

                    switch (srcPort.side) {
                        case PortSide::North: wz -= 1; break;
                        case PortSide::South: wz += 1; break;
                        case PortSide::West:  wx -= 1; break;
                        case PortSide::East:  wx += 1; break;
                        case PortSide::Down:
                            fy = srcTile.floorY - std::max(3, candDef.baseCeilingY - candDef.baseFloorY) - 2;
                            break;
                        case PortSide::Up:
                            fy = srcTile.ceilingY + 2;
                            break;
                    }

                    int hDelta = heightOverride ? heightOverride->getFloorDelta(wx + csx / 2, wz + csz / 2) : 0;
                    int cDelta = heightOverride ? heightOverride->getCeilingDelta(wx + csx / 2, wz + csz / 2) : 0;
                    int effFy = fy + hDelta;
                    int effCy = effFy + std::max(2, (candDef.baseCeilingY - candDef.baseFloorY) + cDelta);

                    AABB candBox{
                        {static_cast<float>(wx), static_cast<float>(effFy - 1), static_cast<float>(wz)},
                        {static_cast<float>(wx + csx), static_cast<float>(effCy + 1), static_cast<float>(wz + csz)}
                    };

                    bool overlaps = false;
                    for (const auto& existing : out.placedTiles) {
                        if (aabbInteriorOverlap(candBox, existing.bounds)) {
                            overlaps = true;
                            break;
                        }
                    }
                    if (overlaps) {
                        out.rejectedOverlaps++;
                        continue;
                    }

                    candidates.push_back({&candDef, rot, cpi, wx, fy, wz,
                                          candDef.spawnWeight * ev.weightMult,
                                          ev.doorChance, ev.lockedChance});
                }
            }
        }

        if (candidates.empty()) continue;

        float totalW = 0.0f;
        for (const auto& c : candidates) totalW += c.weight;
        float roll = rng.nextFloat() * totalW;
        float acc = 0.0f;
        const Candidate* chosen = &candidates.back();
        for (const auto& c : candidates) {
            acc += c.weight;
            if (roll <= acc) {
                chosen = &c;
                break;
            }
        }

        int newIdx = placeTile(*chosen->def, chosen->wx, chosen->fy, chosen->wz,
                               chosen->rot90, srcTile.graphDepth + 1);

        // Link ports
        out.placedTiles[open.tileIdx].ports[open.portIdx].connectedToTile = newIdx;
        out.placedTiles[newIdx].ports[chosen->matchPortIdx].connectedToTile = open.tileIdx;

        // Carve opening & step transitions between connected tiles
        carvePortOpening(out.result.world,
                         out.placedTiles[open.tileIdx],
                         out.placedTiles[open.tileIdx].ports[open.portIdx],
                         out.placedTiles[newIdx],
                         out.placedTiles[newIdx].ports[chosen->matchPortIdx]);

        // Optional door at horizontal port boundary
        if (srcPort.side != PortSide::Up && srcPort.side != PortSide::Down &&
            chosen->doorChance > 0.0f && rng.nextFloat() < chosen->doorChance) {
            RoomDoorPlacement rd;
            rd.hingePos = {static_cast<float>(srcPort.worldX),
                           static_cast<float>(std::max(out.placedTiles[open.tileIdx].floorY,
                                                       out.placedTiles[newIdx].floorY)),
                           static_cast<float>(srcPort.worldZ)};
            rd.closedYaw = (srcPort.side == PortSide::East || srcPort.side == PortSide::West)
                               ? 1.5707963f : 0.0f;
            rd.locked = (rng.nextFloat() < chosen->lockedChance);
            out.result.roomDoors.push_back(rd);
        }

        // Push remaining open ports of the new tile into frontier
        for (int pi = 0; pi < static_cast<int>(out.placedTiles[newIdx].ports.size()); ++pi) {
            if (pi != chosen->matchPortIdx) {
                frontier.push_back({newIdx, pi});
            }
        }
    }

    auto t1 = std::chrono::steady_clock::now();
    out.generationMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
    out.result.generationMs = out.generationMs;
    return out;
}

} // namespace mega
