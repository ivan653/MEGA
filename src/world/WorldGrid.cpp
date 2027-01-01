#include "world/WorldGrid.hpp"
#include <algorithm>
#include <cmath>

namespace mega {

WorldGrid::WorldGrid(int chunksX, int chunksY, int chunksZ, BlockType defaultFill)
    : chunksX_(chunksX), chunksY_(chunksY), chunksZ_(chunksZ),
      infinite_(chunksX <= 0 || chunksZ <= 0),
      defaultFill_(defaultFill) {}

bool WorldGrid::inBounds(int x, int y, int z) const {
    if (infinite_) {
        return y >= cfg::WORLD_MIN_Y && y < cfg::WORLD_MAX_Y;
    }
    return x >= 0 && x < sizeX() &&
           y >= 0 && y < sizeY() &&
           z >= 0 && z < sizeZ();
}

Chunk& WorldGrid::getOrCreateChunk(int cx, int cy, int cz) {
    ChunkCoord key{cx, cy, cz};
    auto it = chunkMap_.find(key);
    if (it != chunkMap_.end()) return it->second;
    auto [ins, _] = chunkMap_.emplace(key, Chunk(defaultFill_));
    ins->second.cx = cx;
    ins->second.cy = cy;
    ins->second.cz = cz;
    ins->second.dirty = true;
    return ins->second;
}

void WorldGrid::markNeighborDirty(int cx, int cy, int cz) {
    auto it = chunkMap_.find({cx, cy, cz});
    if (it != chunkMap_.end()) {
        it->second.dirty = true;
    }
}

Cell WorldGrid::getCell(int x, int y, int z) const {
    if (!inBounds(x, y, z)) {
        Cell solid;
        solid.type = infinite_ ? defaultFill_ : BlockType::DarkSteel;
        return solid;
    }
    int cx = floorDiv(x, Chunk::SIZE), lx = floorMod(x, Chunk::SIZE);
    int cy = floorDiv(y, Chunk::SIZE), ly = floorMod(y, Chunk::SIZE);
    int cz = floorDiv(z, Chunk::SIZE), lz = floorMod(z, Chunk::SIZE);

    auto it = chunkMap_.find({cx, cy, cz});
    if (it == chunkMap_.end()) {
        Cell def;
        def.type = defaultFill_;
        return def;
    }
    return it->second.at(lx, ly, lz);
}

BlockType WorldGrid::getBlock(int x, int y, int z) const {
    return getCell(x, y, z).type;
}

void WorldGrid::setBlock(int x, int y, int z, BlockType type, bool halfSlab) {
    if (!inBounds(x, y, z)) return;
    int cx = floorDiv(x, Chunk::SIZE), lx = floorMod(x, Chunk::SIZE);
    int cy = floorDiv(y, Chunk::SIZE), ly = floorMod(y, Chunk::SIZE);
    int cz = floorDiv(z, Chunk::SIZE), lz = floorMod(z, Chunk::SIZE);

    auto& ch = getOrCreateChunk(cx, cy, cz);
    auto& cell = ch.at(lx, ly, lz);
    cell.type = type;
    cell.halfSlab = (type != BlockType::Air) && halfSlab;
    ch.dirty = true;

    if (lx == 0) markNeighborDirty(cx - 1, cy, cz);
    if (lx == Chunk::SIZE - 1) markNeighborDirty(cx + 1, cy, cz);
    if (ly == 0) markNeighborDirty(cx, cy - 1, cz);
    if (ly == Chunk::SIZE - 1) markNeighborDirty(cx, cy + 1, cz);
    if (lz == 0) markNeighborDirty(cx, cy, cz - 1);
    if (lz == Chunk::SIZE - 1) markNeighborDirty(cx, cy, cz + 1);
}

void WorldGrid::setLight(int x, int y, int z, uint8_t r, uint8_t g, uint8_t b) {
    if (!inBounds(x, y, z)) return;
    int cx = floorDiv(x, Chunk::SIZE), lx = floorMod(x, Chunk::SIZE);
    int cy = floorDiv(y, Chunk::SIZE), ly = floorMod(y, Chunk::SIZE);
    int cz = floorDiv(z, Chunk::SIZE), lz = floorMod(z, Chunk::SIZE);

    auto it = chunkMap_.find({cx, cy, cz});
    if (it == chunkMap_.end()) return;
    auto& c = it->second.at(lx, ly, lz);
    c.lightR = r;
    c.lightG = g;
    c.lightB = b;
    it->second.dirty = true;
}

void WorldGrid::fillBox(int x0, int y0, int z0, int x1, int y1, int z1, BlockType type, bool halfSlab) {
    int minX = std::min(x0, x1), maxX = std::max(x0, x1);
    int minY = std::min(y0, y1), maxY = std::max(y0, y1);
    int minZ = std::min(z0, z1), maxZ = std::max(z0, z1);
    for (int y = minY; y <= maxY; ++y) {
        for (int z = minZ; z <= maxZ; ++z) {
            for (int x = minX; x <= maxX; ++x) {
                setBlock(x, y, z, type, halfSlab);
            }
        }
    }
}

void WorldGrid::indexCollider(size_t idx, const AABB& box) {
    int cx0 = floorDiv(static_cast<int>(std::floor(box.min.x)), Chunk::SIZE);
    int cx1 = floorDiv(static_cast<int>(std::floor(box.max.x)), Chunk::SIZE);
    int cz0 = floorDiv(static_cast<int>(std::floor(box.min.z)), Chunk::SIZE);
    int cz1 = floorDiv(static_cast<int>(std::floor(box.max.z)), Chunk::SIZE);
    for (int cz = cz0; cz <= cz1; ++cz) {
        for (int cx = cx0; cx <= cx1; ++cx) {
            propColliderBuckets_[bucketKey(cx, cz)].push_back(idx);
        }
    }
}

void WorldGrid::rebuildPropColliderIndex() {
    propColliders_.clear();
    propColliderBuckets_.clear();
    for (const auto& p : props_) {
        if (p.collidable) {
            size_t idx = propColliders_.size();
            propColliders_.push_back(p.box);
            indexCollider(idx, p.box);
        }
    }
}

void WorldGrid::queryPropCollidersNear(const AABB& query, std::vector<AABB>& out) const {
    if (propColliderBuckets_.empty()) return;
    int cx0 = floorDiv(static_cast<int>(std::floor(query.min.x)), Chunk::SIZE);
    int cx1 = floorDiv(static_cast<int>(std::floor(query.max.x)), Chunk::SIZE);
    int cz0 = floorDiv(static_cast<int>(std::floor(query.min.z)), Chunk::SIZE);
    int cz1 = floorDiv(static_cast<int>(std::floor(query.max.z)), Chunk::SIZE);
    for (int cz = cz0; cz <= cz1; ++cz) {
        for (int cx = cx0; cx <= cx1; ++cx) {
            auto it = propColliderBuckets_.find(bucketKey(cx, cz));
            if (it == propColliderBuckets_.end()) continue;
            for (size_t idx : it->second) {
                const AABB& b = propColliders_[idx];
                if (query.intersects(b)) out.push_back(b);
            }
        }
    }
}

void WorldGrid::addProp(const AABB& box, BlockType material, bool collidable,
                        bool emissive, bool stretchUV, int regX, int regZ) {
    props_.push_back({box, material, emissive, stretchUV, collidable, regX, regZ});
    if (collidable) {
        size_t idx = propColliders_.size();
        propColliders_.push_back(box);
        indexCollider(idx, box);
    }
    propsDirty_ = true;
}

void WorldGrid::removePropsNear(const Vec3& worldCenter, float radius) {
    float rSq = radius * radius;
    size_t oldCount = props_.size();
    props_.erase(
        std::remove_if(props_.begin(), props_.end(), [&](const PropBox& p) {
            Vec3 c = (p.box.min + p.box.max) * 0.5f;
            return lengthSq(c - worldCenter) <= rSq;
        }),
        props_.end());
    if (props_.size() != oldCount) {
        rebuildPropColliderIndex();
        propsDirty_ = true;
    }
}

void WorldGrid::clearProps() {
    props_.clear();
    propColliders_.clear();
    propColliderBuckets_.clear();
    propsDirty_ = true;
}

void WorldGrid::unloadFarRegions(int centerRegX, int centerRegZ, int keepRadius) {
    const int chunksPerReg = cfg::REGION_SIZE / Chunk::SIZE;
    const int minCx = (centerRegX - keepRadius) * chunksPerReg;
    const int maxCx = (centerRegX + keepRadius + 1) * chunksPerReg - 1;
    const int minCz = (centerRegZ - keepRadius) * chunksPerReg;
    const int maxCz = (centerRegZ + keepRadius + 1) * chunksPerReg - 1;

    for (auto it = chunkMap_.begin(); it != chunkMap_.end();) {
        if (it->first.cx < minCx || it->first.cx > maxCx ||
            it->first.cz < minCz || it->first.cz > maxCz) {
            it = chunkMap_.erase(it);
        } else {
            ++it;
        }
    }

    size_t oldPropCount = props_.size();
    props_.erase(
        std::remove_if(props_.begin(), props_.end(),
                       [&](const PropBox& p) {
                           return std::abs(p.regX - centerRegX) > keepRadius ||
                                  std::abs(p.regZ - centerRegZ) > keepRadius;
                       }),
        props_.end());

    if (props_.size() != oldPropCount) {
        rebuildPropColliderIndex();
        propsDirty_ = true;
    }
}

} // namespace mega
