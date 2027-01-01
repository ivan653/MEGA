#include "game/GameWorld.hpp"
#include "core/Rng.hpp"
#include <algorithm>
#include <cmath>

namespace mega {

AABB WorldItem::worldBounds() const {
    Int3 sz = orient.applyToSize(itemBaseGridSize(type));
    float hx = sz.x * Backpack3D::CELL_SIZE * 0.5f;
    float hy = sz.y * Backpack3D::CELL_SIZE;
    float hz = sz.z * Backpack3D::CELL_SIZE * 0.5f;
    return {
        {pos.x - hx, pos.y, pos.z - hz},
        {pos.x + hx, pos.y + hy, pos.z + hz}
    };
}

AABB WorldMossPatch::worldBounds() const {
    float hw = width * 0.5f;
    float hh = height * 0.5f;
    if (normalX != 0) {
        return {{pos.x - 0.06f, pos.y - hh, pos.z - hw},
                {pos.x + 0.06f, pos.y + hh, pos.z + hw}};
    }
    return {{pos.x - hw, pos.y - hh, pos.z - 0.06f},
            {pos.x + hw, pos.y + hh, pos.z + 0.06f}};
}

AABB HingeDoor::worldBounds() const {
    if (isHatch) {
        Mat4 m = Mat4::translate(hingePos) * Mat4::rotateY(closedYaw) * Mat4::rotateX(-angle);
        float halfT = thickness * 0.5f + 0.02f;
        Vec3 mn{1e9f, 1e9f, 1e9f};
        Vec3 mx{-1e9f, -1e9f, -1e9f};
        for (float lx : {0.0f, width}) {
            for (float ly : {-halfT, halfT}) {
                for (float lz : {0.0f, height}) {
                    Vec3 p = m.transformPoint({lx, ly, lz});
                    mn.x = std::min(mn.x, p.x); mn.y = std::min(mn.y, p.y); mn.z = std::min(mn.z, p.z);
                    mx.x = std::max(mx.x, p.x); mx.y = std::max(mx.y, p.y); mx.z = std::max(mx.z, p.z);
                }
            }
        }
        return {mn, mx};
    }
    float y = currentYaw();
    float c = std::cos(y), s = std::sin(y);
    // Door extends along local +X (width) and local +-Z (thickness/2)
    float dx = c * width;
    float dz = -s * width;
    float pad = thickness * 0.5f + 0.03f;
    float minX = std::min(hingePos.x, hingePos.x + dx) - pad;
    float maxX = std::max(hingePos.x, hingePos.x + dx) + pad;
    float minZ = std::min(hingePos.z, hingePos.z + dz) - pad;
    float maxZ = std::max(hingePos.z, hingePos.z + dz) + pad;
    return {{minX, hingePos.y, minZ}, {maxX, hingePos.y + height, maxZ}};
}

void GameWorld::syncLockersFromMap() {
    auto hasDoorNear = [&](const Vec3& pos, auto&& pred) {
        return std::any_of(doors.begin(), doors.end(), [&](const HingeDoor& d) {
            return pred(d) && lengthSq(d.hingePos - pos) < 0.01f;
        });
    };

    // 1) Hideable Corridor Lockers: 90% UNLOCKED (only 10% locked!)
    for (const auto& lp : map.lockers) {
        if (hasDoorNear(lp.hingePos, [](const HingeDoor& d) { return d.isLocker; })) continue;

        HingeDoor ld;
        ld.hingePos = lp.hingePos;
        ld.width = lp.width;
        ld.height = lp.height;
        ld.thickness = 0.05f;
        ld.closedYaw = lp.closedYaw;
        ld.openSign = lp.openSign;
        ld.maxAngle = 1.90f;
        ld.isCabinet = true;
        ld.isLocker = true;
        ld.lockerInterior = lp.interiorBox;
        ld.regX = lp.regX;
        ld.regZ = lp.regZ;

        uint64_t lSeed = map.seed ^
                         (static_cast<uint64_t>(std::llround(lp.hingePos.x * 100.0f)) * 73856093ULL) ^
                         (static_cast<uint64_t>(std::llround(lp.hingePos.z * 100.0f)) * 83492791ULL);
        Rng lRng(lSeed);
        ld.locked = lRng.chance(0.10f); // 90% open, 10% locked!
        ld.lockSeed = lSeed;
        doors.push_back(ld);
    }

    // 2) Metal Corridor Storage Cabinets: Double doors (2 handles) sharing 1 lock (ALWAYS LOCKED!)
    for (const auto& cp : map.cabinets) {
        if (hasDoorNear(cp.leftHingePos, [](const HingeDoor& d) { return d.isCabinet && !d.isLocker; })) continue;

        uint64_t cSeed = map.seed ^ 0xCA81E7ULL ^
                         (static_cast<uint64_t>(std::llround(cp.leftHingePos.x * 100.0f)) * 19349663ULL) ^
                         (static_cast<uint64_t>(std::llround(cp.leftHingePos.z * 100.0f)) * 83492791ULL);

        HingeDoor leftLeaf;
        leftLeaf.hingePos = cp.leftHingePos;
        leftLeaf.width = cp.leafWidth;
        leftLeaf.height = cp.height;
        leftLeaf.thickness = 0.045f;
        leftLeaf.closedYaw = cp.leftClosedYaw;
        leftLeaf.openSign = cp.leftOpenSign;
        leftLeaf.maxAngle = 1.85f;
        leftLeaf.isCabinet = true;
        leftLeaf.isRareCabinet = cp.isRare;
        leftLeaf.locked = true; // Metal cabinets always spawn locked!
        leftLeaf.lockSeed = cSeed;
        leftLeaf.regX = cp.regX;
        leftLeaf.regZ = cp.regZ;

        HingeDoor rightLeaf = leftLeaf;
        rightLeaf.hingePos = cp.rightHingePos;
        rightLeaf.closedYaw = cp.rightClosedYaw;
        rightLeaf.openSign = cp.rightOpenSign;

        int leftIdx = static_cast<int>(doors.size());
        int rightIdx = leftIdx + 1;
        leftLeaf.linkedDoorIdx = rightIdx;
        rightLeaf.linkedDoorIdx = leftIdx;
        doors.push_back(leftLeaf);
        doors.push_back(rightLeaf);
    }

    // 2.5) Hinged Metal Doors on Walled 3x4 Dead-End Rooms
    for (const auto& rd : map.roomDoors) {
        if (hasDoorNear(rd.hingePos, [](const HingeDoor& d) {
                return !d.isCabinet && !d.isLocker && !d.isExitDoor;
            })) continue;

        HingeDoor door;
        door.hingePos = rd.hingePos;
        door.width = rd.width;
        door.height = rd.height;
        door.thickness = 0.08f;
        door.closedYaw = rd.closedYaw;
        door.openSign = rd.openSign;
        door.maxAngle = 1.85f;
        door.locked = false; // Room door opens freely; rare cabinet inside holds the lock
        door.regX = rd.regX;
        door.regZ = rd.regZ;
        doors.push_back(door);
    }

    // 2.55) Hinged Metal Doors on UtilityComplex POI Rooms (Control Room, Break Room, etc.)
    for (const auto& rd : map.poiRoomDoors) {
        if (hasDoorNear(rd.hingePos, [](const HingeDoor& d) {
                return !d.isCabinet && !d.isLocker && !d.isExitDoor && !d.isHatch;
            })) continue;

        HingeDoor door;
        door.hingePos = rd.hingePos;
        door.width = rd.width;
        door.height = rd.height;
        door.thickness = 0.08f;
        door.closedYaw = rd.closedYaw;
        door.openSign = rd.openSign;
        door.maxAngle = 1.85f;
        door.locked = rd.locked;
        door.regX = rd.regX;
        door.regZ = rd.regZ;
        doors.push_back(door);
    }

    // 2.6) Hinged Metal Doors on 3x3 Sewer-Hatch Dead-End Rooms
    for (const auto& rd : map.hatchRoomDoors) {
        if (hasDoorNear(rd.hingePos, [](const HingeDoor& d) {
                return !d.isCabinet && !d.isLocker && !d.isExitDoor && !d.isHatch;
            })) continue;

        HingeDoor door;
        door.hingePos = rd.hingePos;
        door.width = rd.width;
        door.height = rd.height;
        door.thickness = 0.08f;
        door.closedYaw = rd.closedYaw;
        door.openSign = rd.openSign;
        door.maxAngle = 1.85f;
        door.locked = false;
        door.regX = rd.regX;
        door.regZ = rd.regZ;
        doors.push_back(door);
    }

    // 2.7) Hinged Metal Doors Separating Parallel Sewer Tunnels (10% locked!)
    for (const auto& rd : map.sewerDoors) {
        if (hasDoorNear(rd.hingePos, [](const HingeDoor& d) { return d.isSewerDoor; })) continue;

        HingeDoor door;
        door.hingePos = rd.hingePos;
        door.width = rd.width;
        door.height = rd.height;
        door.thickness = 0.08f;
        door.closedYaw = rd.closedYaw;
        door.openSign = rd.openSign;
        door.maxAngle = 1.85f;
        door.isSewerDoor = true;
        door.locked = rd.locked;
        door.lockSeed = map.seed ^ 0x5E7ED00BULL ^
                        (static_cast<uint64_t>(std::llround(rd.hingePos.x * 100.0f)) * 19349663ULL) ^
                        (static_cast<uint64_t>(std::llround(rd.hingePos.z * 100.0f)) * 83492791ULL);
        door.regX = rd.regX;
        door.regZ = rd.regZ;
        doors.push_back(door);
    }

    // 2.8) Openable Floor Hatches in 3x3 Rooms leading down 6m ladders into Sewer Biome
    for (const auto& hp : map.hatches) {
        if (hasDoorNear(hp.hingePos, [](const HingeDoor& d) { return d.isHatch; })) continue;

        HingeDoor hatch;
        hatch.hingePos = hp.hingePos;
        hatch.width = hp.width;
        hatch.height = hp.length; // Leaf span across 1x1 shaft opening
        hatch.thickness = 0.07f;
        hatch.closedYaw = hp.closedYaw;
        hatch.openSign = 1.0f;
        hatch.maxAngle = 1.72f;   // Swings ~98.5 deg upward cleanly against room back wall
        hatch.isHatch = true;
        hatch.locked = false;
        hatch.regX = hp.regX;
        hatch.regZ = hp.regZ;
        doors.push_back(hatch);
    }

    // 2.9) Unload distant region entities so vectors stay bounded during infinite streaming
    if (!mossMinigame.active && !draggingItem) {
        int keepRadius = settings.streamRadius + 1;
        mossPatches.erase(
            std::remove_if(mossPatches.begin(), mossPatches.end(),
                           [&](const WorldMossPatch& mp) {
                               return std::abs(mp.regX - map.currentRegX) > keepRadius ||
                                      std::abs(mp.regZ - map.currentRegZ) > keepRadius;
                           }),
            mossPatches.end());
        pipeHazards.erase(
            std::remove_if(pipeHazards.begin(), pipeHazards.end(),
                           [&](const WorldPipeHazard& ph) {
                               return std::abs(ph.regX - map.currentRegX) > keepRadius ||
                                      std::abs(ph.regZ - map.currentRegZ) > keepRadius;
                           }),
            pipeHazards.end());
        creatures.erase(
            std::remove_if(creatures.begin(), creatures.end(),
                           [&](const WorldCreature& cr) {
                               return cr.harvested ||
                                      std::abs(cr.regX - map.currentRegX) > keepRadius ||
                                      std::abs(cr.regZ - map.currentRegZ) > keepRadius;
                           }),
            creatures.end());
        saberStags.erase(
            std::remove_if(saberStags.begin(), saberStags.end(),
                           [&](const SaberStag& st) {
                               return st.harvested ||
                                      std::abs(st.regX - map.currentRegX) > keepRadius ||
                                      std::abs(st.regZ - map.currentRegZ) > keepRadius;
                           }),
            saberStags.end());
        for (auto it = spawnedStagRegions.begin(); it != spawnedStagRegions.end(); ) {
            if (std::abs(it->first - map.currentRegX) > keepRadius ||
                std::abs(it->second - map.currentRegZ) > keepRadius) {
                it = spawnedStagRegions.erase(it);
            } else {
                ++it;
            }
        }
        burrowRespawns.erase(
            std::remove_if(burrowRespawns.begin(), burrowRespawns.end(),
                           [&](const BurrowRespawn& br) {
                               return br.hasPos &&
                                      (std::abs(br.regX - map.currentRegX) > keepRadius ||
                                       std::abs(br.regZ - map.currentRegZ) > keepRadius);
                           }),
            burrowRespawns.end());
        worldItems.erase(
            std::remove_if(worldItems.begin(), worldItems.end(),
                           [&](const WorldItem& wi) {
                               if (wi.pickedUp) return true;
                               if (wi.regX == 0 && wi.regZ == 0) return false;
                               return std::abs(wi.regX - map.currentRegX) > keepRadius ||
                                      std::abs(wi.regZ - map.currentRegZ) > keepRadius;
                           }),
            worldItems.end());
        hoveredMossIdx = -1;
        hoveredValveIdx = -1;
        hoveredCreatureIdx = -1;
        hoveredStagIdx = -1;
        hoveredItemIdx = -1;

        // Prune distant region doors (preserving starter room (0,0) doors & remapping linkedDoorIdx!)
        if (grabbedDoorIdx < 0 && !lockpick.active) {
            std::vector<int> oldToNew(doors.size(), -1);
            std::vector<HingeDoor> keptDoors;
            keptDoors.reserve(doors.size());
            for (size_t i = 0; i < doors.size(); ++i) {
                const auto& d = doors[i];
                bool keep = (d.regX == 0 && d.regZ == 0) ||
                            (std::abs(d.regX - map.currentRegX) <= keepRadius &&
                             std::abs(d.regZ - map.currentRegZ) <= keepRadius);
                if (keep) {
                    oldToNew[i] = static_cast<int>(keptDoors.size());
                    keptDoors.push_back(d);
                }
            }
            if (keptDoors.size() != doors.size()) {
                for (auto& d : keptDoors) {
                    if (d.linkedDoorIdx >= 0 && d.linkedDoorIdx < static_cast<int>(oldToNew.size())) {
                        d.linkedDoorIdx = oldToNew[d.linkedDoorIdx];
                    } else {
                        d.linkedDoorIdx = -1;
                    }
                }
                doors.swap(keptDoors);
                hoveredDoorIdx = -1;
                for (auto& e : enemies) {
                    if (e.sawPlayerEnterLockerIdx >= 0 &&
                        e.sawPlayerEnterLockerIdx < static_cast<int>(oldToNew.size())) {
                        e.sawPlayerEnterLockerIdx = oldToNew[e.sawPlayerEnterLockerIdx];
                    } else {
                        e.sawPlayerEnterLockerIdx = -1;
                    }
                    if (e.openingDoorIdx >= 0 &&
                        e.openingDoorIdx < static_cast<int>(oldToNew.size())) {
                        e.openingDoorIdx = oldToNew[e.openingDoorIdx];
                    } else {
                        e.openingDoorIdx = -1;
                    }
                }
            }
        }
    }

    // Re-bind burrowIdx on active rats after map.ratBurrows streaming shifts
    for (auto& cr : creatures) {
        if (!cr.hasHomePos) continue;
        cr.burrowIdx = -1;
        cr.targetBurrowIdx = -1;
        for (size_t bi = 0; bi < map.ratBurrows.size(); ++bi) {
            if (lengthSq(map.ratBurrows[bi].pos - cr.homeBurrowPos) < 0.04f) {
                cr.burrowIdx = static_cast<int>(bi);
                break;
            }
        }
    }

    // Scrapeable Sewer Wall Moss Patches
    for (const auto& mp : map.mossPatches) {
        bool exists = false;
        for (const auto& existing : mossPatches) {
            if (lengthSq(existing.pos - mp.centerPos) < 0.01f) {
                exists = true;
                break;
            }
        }
        if (exists) continue;
        mossPatches.push_back({mp.centerPos, mp.normalX, mp.normalZ, mp.width, mp.height, mp.patchSeed, false, mp.regX, mp.regZ});
    }

    // UtilityComplex Steam & Gas Pipe Hazards (with interactive shutoff valves)
    for (const auto& ph : map.pipeHazards) {
        bool exists = false;
        for (const auto& existing : pipeHazards) {
            if (lengthSq(existing.leakPos - ph.leakPos) < 0.04f) {
                exists = true;
                break;
            }
        }
        if (exists) continue;
        WorldPipeHazard wph;
        wph.kind = ph.kind;
        wph.circuitId = ph.circuitId;
        wph.isMasterValve = ph.isMasterValve;
        wph.leakPos = ph.leakPos;
        wph.leakDir = ph.leakDir;
        wph.hazardRadius = ph.hazardRadius;
        wph.soundMaskRadius = ph.soundMaskRadius;
        wph.active = true;
        wph.hasValve = ph.hasValve;
        wph.valvePos = ph.valvePos;
        wph.valveNormalX = ph.valveNormalX;
        wph.valveNormalZ = ph.valveNormalZ;
        wph.regX = ph.regX;
        wph.regZ = ph.regZ;
        pipeHazards.push_back(wph);
    }

    // 2.10) Spawn Horned Rats at Wall Burrows in BOTH biomes (configurable maxRatsPerBurrow!)
    for (size_t bIdx = 0; bIdx < map.ratBurrows.size(); ++bIdx) {
        const auto& br = map.ratBurrows[bIdx];
        int countAtBurrow = 0;
        for (const auto& existing : creatures) {
            if (existing.harvested) continue;
            bool sameBurrow = existing.hasHomePos
                                  ? (lengthSq(existing.homeBurrowPos - br.pos) < 0.04f)
                                  : (existing.burrowIdx == static_cast<int>(bIdx));
            if (sameBurrow) countAtBurrow++;
        }
        for (const auto& pending : burrowRespawns) {
            bool sameBurrow = pending.hasPos
                                  ? (lengthSq(pending.burrowPos - br.pos) < 0.04f)
                                  : (pending.burrowIdx == static_cast<int>(bIdx));
            if (sameBurrow) countAtBurrow++;
        }
        if (countAtBurrow > 0) continue;

        Rng bRng(br.seed ^ 0x52415453ULL);
        int spawnCount = std::max(1, settings.maxRatsPerBurrow);
        for (int k = 0; k < spawnCount; ++k) {
            WorldCreature rat;
            float latOff = (k - (spawnCount - 1) * 0.5f) * 0.42f;
            float tangX = -static_cast<float>(br.normalZ);
            float tangZ = static_cast<float>(br.normalX);
            rat.pos = {
                br.pos.x + br.normalX * (0.55f + k * 0.25f) + tangX * latOff,
                br.floorY,
                br.pos.z + br.normalZ * (0.55f + k * 0.25f) + tangZ * latOff
            };
            rat.yaw = std::atan2(static_cast<float>(br.normalX), static_cast<float>(br.normalZ));
            rat.animTime = bRng.nextFloat() * 6.28f;
            rat.hp = 20.0f;
            rat.state = RatState::Roaming;
            rat.burrowIdx = static_cast<int>(bIdx);
            rat.homeBurrowPos = br.pos;
            rat.hasHomePos = true;
            rat.aiCheckTimer = static_cast<float>(k % 8) * 0.01f;
            rat.floorY = br.floorY;
            rat.wanderDirX = static_cast<float>(br.normalX);
            rat.wanderDirZ = static_cast<float>(br.normalZ);
            rat.wanderTimer = 1.0f + bRng.nextFloat() * 2.5f;
            rat.regX = br.regX;
            rat.regZ = br.regZ;
            creatures.push_back(rat);
        }
    }

    // 3) Spawn Loot on Crates, Metal Cabinet Shelves, Shelving Racks & Lockers from configurable LootTables
    //    Uses strict 3D volume fit checks so long items NEVER clip through storage walls/shelves,
    //    and falls back to placing tall items (Brooms/Mops) neatly on the adjacent floor beside storage!
    constexpr float GRID = Backpack3D::CELL_SIZE;

    auto tryPlaceInVolume = [&](const AABB& vol, ItemType itType, Rng& rng, uint64_t durSeed,
                                int regX, int regZ, bool checkWorldSolid, WorldItem& outItem) -> bool {
        float volW = vol.max.x - vol.min.x;
        float volH = vol.max.y - vol.min.y;
        float volD = vol.max.z - vol.min.z;
        if (volW <= 0.02f || volH <= 0.02f || volD <= 0.02f) return false;

        // Visual padding for flared Broom/Mop heads so bristles/cotton never poke through cabinet walls
        float extraXZ = (itType == ItemType::Broom || itType == ItemType::Mop) ? 0.03f : 0.005f;
        int startYaw = rng.rangeInt(0, 3);

        // Try upright orientations first, then horizontal orientations (rotX=1, rotZ=1) if item is taller than cavity
        ItemOrientation candidates[8] = {
            {0, (startYaw + 0) & 3, 0},
            {0, (startYaw + 1) & 3, 0},
            {0, (startYaw + 2) & 3, 0},
            {0, (startYaw + 3) & 3, 0},
            {1, (startYaw + 0) & 3, 0},
            {1, (startYaw + 1) & 3, 0},
            {0, (startYaw + 0) & 3, 1},
            {0, (startYaw + 1) & 3, 1}
        };

        for (const auto& ori : candidates) {
            // Never lay a Broom/Mop flat on the floor beside storage — keep them standing neatly upright!
            if (checkWorldSolid && (ori.rotX != 0 || ori.rotZ != 0) &&
                (itType == ItemType::Broom || itType == ItemType::Mop || itType == ItemType::Stick || itType == ItemType::Spear)) {
                continue;
            }
            Int3 sz = ori.applyToSize(itemBaseGridSize(itType));
            float sx = sz.x * GRID + extraXZ * 2.0f;
            float sy = sz.y * GRID;
            float szM = sz.z * GRID + extraXZ * 2.0f;
            if (sx > volW || sy > volH || szM > volD) continue;

            float minX = vol.min.x + sx * 0.5f;
            float maxX = vol.max.x - sx * 0.5f;
            float minZ = vol.min.z + szM * 0.5f;
            float maxZ = vol.max.z - szM * 0.5f;

            for (int attempt = 0; attempt < 5; ++attempt) {
                float px = (maxX > minX) ? (minX + rng.nextFloat() * (maxX - minX)) : 0.5f * (minX + maxX);
                float pz = (maxZ > minZ) ? (minZ + rng.nextFloat() * (maxZ - minZ)) : 0.5f * (minZ + maxZ);
                float snappedX = std::round(px / GRID) * GRID;
                float snappedZ = std::round(pz / GRID) * GRID;
                px = (snappedX >= minX && snappedX <= maxX) ? snappedX : clampf(px, minX, maxX);
                pz = (snappedZ >= minZ && snappedZ <= maxZ) ? snappedZ : clampf(pz, minZ, maxZ);

                int dur = defaultItemDurability(itType, durSeed);
                WorldItem cand{{px, vol.min.y, pz}, itType, false, regX, regZ, ori, dur};
                AABB cb = cand.worldBounds();

                // Verify strict 3D containment inside target volume
                if (cb.min.x < vol.min.x - 0.002f || cb.max.x > vol.max.x + 0.002f ||
                    cb.min.y < vol.min.y - 0.002f || cb.max.y > vol.max.y + 0.002f ||
                    cb.min.z < vol.min.z - 0.002f || cb.max.z > vol.max.z + 0.002f) {
                    continue;
                }

                // For adjacent floor spots, also ensure zero collision with walls or props
                if (checkWorldSolid) {
                    bool blocked = false;
                    int ix0 = static_cast<int>(std::floor(cb.min.x + 0.005f));
                    int ix1 = static_cast<int>(std::floor(cb.max.x - 0.005f));
                    int iy0 = static_cast<int>(std::floor(cb.min.y + 0.005f));
                    int iy1 = static_cast<int>(std::floor(cb.max.y - 0.005f));
                    int iz0 = static_cast<int>(std::floor(cb.min.z + 0.005f));
                    int iz1 = static_cast<int>(std::floor(cb.max.z - 0.005f));
                    for (int y = iy0; y <= iy1 && !blocked; ++y)
                        for (int z = iz0; z <= iz1 && !blocked; ++z)
                            for (int x = ix0; x <= ix1 && !blocked; ++x)
                                if (map.world.getCell(x, y, z).isSolid()) blocked = true;
                    if (blocked) continue;

                    for (const auto& pc : map.world.propColliders()) {
                        if (cb.intersects(pc)) { blocked = true; break; }
                    }
                    if (blocked) continue;
                }

                bool overlap = false;
                for (const auto& wi : worldItems) {
                    if (!wi.pickedUp && cb.intersects(wi.worldBounds())) {
                        overlap = true;
                        break;
                    }
                }
                if (!overlap) {
                    outItem = cand;
                    return true;
                }
            }
        }
        return false;
    };

    for (const auto& ls : map.lootSurfaces) {
        Vec3 surfCenter{
            0.5f * (ls.surfaceBox.min.x + ls.surfaceBox.max.x),
            ls.surfaceBox.min.y,
            0.5f * (ls.surfaceBox.min.z + ls.surfaceBox.max.z)
        };
        // Avoid spawning twice on the same surface across region stream ticks
        bool alreadyHasItem = false;
        for (const auto& wi : worldItems) {
            if (std::abs(wi.pos.y - surfCenter.y) < 0.08f &&
                wi.pos.x >= ls.surfaceBox.min.x - 0.04f && wi.pos.x <= ls.surfaceBox.max.x + 0.04f &&
                wi.pos.z >= ls.surfaceBox.min.z - 0.04f && wi.pos.z <= ls.surfaceBox.max.z + 0.04f) {
                alreadyHasItem = true;
                break;
            }
        }
        if (alreadyHasItem) continue;

        uint64_t sSeed = map.seed ^ 0x10075EEDULL ^
                         (static_cast<uint64_t>(std::llround(surfCenter.x * 100.0f)) * 73856093ULL) ^
                         (static_cast<uint64_t>(std::llround(surfCenter.y * 100.0f)) * 19349663ULL) ^
                         (static_cast<uint64_t>(std::llround(surfCenter.z * 100.0f)) * 83492791ULL);
        Rng sRng(sSeed);

        const auto& baseTbl = lootTables.get(ls.source);
        if (baseTbl.maxItems <= 0 || !sRng.chance(baseTbl.spawnChance)) continue;

        // Apply subtle Underrail-style proportional loot bias per sub-location cluster
        // (keeps all items possible, while giving each wing a learnable loot identity!)
        LootSourceTable tbl = baseTbl;
        auto boost = [&](ItemType t, float mult) {
            tbl.weights[static_cast<size_t>(t)] *= mult;
        };
        if (ls.cluster == UtilityCluster::RecreationStaff) {
            boost(ItemType::Food, 2.0f);
            boost(ItemType::Water, 2.0f);
            boost(ItemType::Bandage, 2.2f);
            boost(ItemType::Lockpick, 1.45f);
            boost(ItemType::Battery, 1.25f);
        } else if (ls.cluster == UtilityCluster::IndustrialWorkshop) {
            boost(ItemType::Knife, 2.2f);
            boost(ItemType::Battery, 1.8f);
            boost(ItemType::Flashlight, 1.6f);
            boost(ItemType::Broom, 1.45f);
            boost(ItemType::Mop, 1.45f);
            boost(ItemType::Food, 0.65f);
        } else if (ls.cluster == UtilityCluster::ThermalCore) {
            boost(ItemType::Lockpick, 1.8f);
            boost(ItemType::Battery, 1.75f);
            boost(ItemType::Water, 1.25f);
        } else if (ls.cluster == UtilityCluster::StorageSewer) {
            boost(ItemType::Food, 1.25f);
            boost(ItemType::Water, 1.25f);
            boost(ItemType::Broom, 1.3f);
            boost(ItemType::Mop, 1.3f);
        }

        int count = sRng.rangeInt(1, tbl.maxItems);
        for (int k = 0; k < count; ++k) {
            ItemType itType = tbl.rollItem(sRng);
            uint64_t durSeed = sSeed ^ static_cast<uint64_t>((k + 1) * 2654435761ULL);
            WorldItem placed{};

            // Step A: Try fitting strictly inside the storage 3D volume (never pokes through walls/shelves!)
            if (tryPlaceInVolume(ls.surfaceBox, itType, sRng, durSeed, ls.regX, ls.regZ, false, placed)) {
                worldItems.push_back(placed);
                continue;
            }
            // Step B: If too long/tall for inside storage (e.g. Broom/Mop), stand it neatly beside storage!
            if (ls.hasAdjacentFloor &&
                tryPlaceInVolume(ls.adjacentFloorBox, itType, sRng, durSeed, ls.regX, ls.regZ, true, placed)) {
                worldItems.push_back(placed);
                continue;
            }
            // Step C: Fallback re-rolls for smaller items that DO fit inside the storage cavity
            for (int retry = 0; retry < 3; ++retry) {
                ItemType altType = tbl.rollItem(sRng);
                if (tryPlaceInVolume(ls.surfaceBox, altType, sRng, durSeed ^ static_cast<uint64_t>(retry * 97),
                                     ls.regX, ls.regZ, false, placed)) {
                    worldItems.push_back(placed);
                    break;
                }
            }
        }
    }
}

} // namespace mega
