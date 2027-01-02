#include "editor/core/RoomAuthoringOps.hpp"
#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace mega::editor {

namespace {

constexpr float kGrid5cm = 0.05f;
constexpr float kMinClearWidth = 0.80f;
constexpr float kMinClearHeight = 2.00f;
constexpr float kClearanceDepth = 1.00f;

float snap5cm(float v) {
    float q = std::round(v / kGrid5cm) * kGrid5cm;
    return (std::abs(q) < 1e-5f) ? 0.0f : q;
}

float normalizeYaw360(float deg) {
    float r = std::fmod(deg, 360.0f);
    if (r < 0.0f) r += 360.0f;
    if (std::abs(r - 360.0f) < 1e-4f || std::abs(r) < 1e-4f) r = 0.0f;
    return r;
}

Vec3 resolvePropLocalPos(const TileTypeDef& tile, const TilePropSpawnDef& pr) {
    if (pr.useExactPos) return pr.exactPos;
    float cx = static_cast<float>(tile.width) * 0.5f;
    float cz = static_cast<float>(tile.depth) * 0.5f;
    Vec3 base{cx, 0.0f, cz};
    switch (pr.anchor) {
        case PropAnchor::Center:    break;
        case PropAnchor::WallNorth: base = {cx, 0.0f, 1.2f}; break;
        case PropAnchor::WallSouth: base = {cx, 0.0f, static_cast<float>(tile.depth) - 1.2f}; break;
        case PropAnchor::WallWest:  base = {1.2f, 0.0f, cz}; break;
        case PropAnchor::WallEast:  base = {static_cast<float>(tile.width) - 1.2f, 0.0f, cz}; break;
        case PropAnchor::CornerNW:  base = {1.3f, 0.0f, 1.3f}; break;
        case PropAnchor::CornerNE:  base = {static_cast<float>(tile.width) - 1.3f, 0.0f, 1.3f}; break;
        case PropAnchor::CornerSW:  base = {1.3f, 0.0f, static_cast<float>(tile.depth) - 1.3f}; break;
        case PropAnchor::CornerSE:  base = {static_cast<float>(tile.width) - 1.3f, 0.0f, static_cast<float>(tile.depth) - 1.3f}; break;
    }
    return base + pr.localOffset;
}

Vec3 propHalfExtentsLocal(const TilePropSpawnDef& pr, float yawDeg) {
    float sx = std::clamp(pr.scale.x, 0.2f, 6.0f);
    float sy = std::clamp(pr.scale.y, 0.2f, 6.0f);
    float sz = std::clamp(pr.scale.z, 0.2f, 6.0f);
    float hx = 0.48f * sx;
    float hy = 1.00f * sy;
    float hz = 0.48f * sz;
    if (pr.kind == TilePropKind::Cabinet || pr.kind == TilePropKind::RareCabinet) {
        hx = 0.58f * sx; hy = 1.96f * sy; hz = 0.30f * sz;
    } else if (pr.kind == TilePropKind::Locker) {
        hx = 0.45f * sx; hy = 2.05f * sy; hz = 0.45f * sz;
    } else if (pr.kind == TilePropKind::ShelvingRack) {
        hx = 0.60f * sx; hy = 1.80f * sy; hz = 0.35f * sz;
    } else if (pr.kind == TilePropKind::Lamp) {
        hx = 0.35f * sx; hy = 0.35f * sy; hz = 0.35f * sz;
    } else if (pr.kind == TilePropKind::CustomModel) {
        hx = 0.65f * sx; hy = 1.30f * sy; hz = 0.65f * sz;
    }
    float c = std::abs(std::cos(radians(yawDeg)));
    float s = std::abs(std::sin(radians(yawDeg)));
    float rx = hx * c + hz * s;
    float rz = hx * s + hz * c;
    return {rx, hy, rz};
}

AABB boxLocalAABB(const TileWallBoxDef& bx) {
    Vec3 sz{std::max(kGrid5cm, bx.size.x), std::max(kGrid5cm, bx.size.y), std::max(kGrid5cm, bx.size.z)};
    float c = std::abs(std::cos(radians(bx.yawDeg)));
    float s = std::abs(std::sin(radians(bx.yawDeg)));
    float rx = sz.x * c + sz.z * s;
    float rz = sz.x * s + sz.z * c;
    Vec3 center = bx.pos + sz * 0.5f;
    return {{center.x - rx * 0.5f, bx.pos.y, center.z - rz * 0.5f},
            {center.x + rx * 0.5f, bx.pos.y + sz.y, center.z + rz * 0.5f}};
}

AABB propLocalAABB(const TileTypeDef& tile, const TilePropSpawnDef& pr) {
    Vec3 lp = resolvePropLocalPos(tile, pr);
    Vec3 he = propHalfExtentsLocal(pr, pr.yawDeg);
    return {{lp.x - he.x, lp.y, lp.z - he.z},
            {lp.x + he.x, lp.y + he.y, lp.z + he.z}};
}

bool isBlockingPropKind(TilePropKind k) {
    switch (k) {
        case TilePropKind::Lamp:
        case TilePropKind::MossPatch:
        case TilePropKind::RatBurrow:
        case TilePropKind::RoomDoor:
        case TilePropKind::Hatch:
        case TilePropKind::Ladder:
            return false;
        default:
            return true;
    }
}

bool aabbOverlapsStrict(const AABB& a, const AABB& b, float eps = 1e-3f) {
    return (a.min.x + eps) < b.max.x && (a.max.x - eps) > b.min.x &&
           (a.min.y + eps) < b.max.y && (a.max.y - eps) > b.min.y &&
           (a.min.z + eps) < b.max.z && (a.max.z - eps) > b.min.z;
}

bool xzOverlapsStrict(const AABB& a, const AABB& b, float eps = 1e-3f) {
    return (a.min.x + eps) < b.max.x && (a.max.x - eps) > b.min.x &&
           (a.min.z + eps) < b.max.z && (a.max.z - eps) > b.min.z;
}

uint64_t makeRefKey(const ObjectRef& ref) {
    return (static_cast<uint64_t>(ref.kind) << 56) ^
           ((ref.id & 0x0FFFFFFFULL) << 28) ^
           static_cast<uint64_t>(static_cast<uint32_t>(ref.subIndex) & 0x0FFFFFFFU);
}

float roomWallInset(const TileTypeDef& tile) {
    if (tile.carverId == "open_ground") return 0.0f;
    if (tile.width < 3 || tile.depth < 3) return 0.0f;
    return 1.0f;
}

TilePropSpawnDef makeLamp(float x, float ceilingHeight, float z) {
    TilePropSpawnDef lamp;
    lamp.kind = TilePropKind::Lamp;
    lamp.anchor = PropAnchor::Center;
    lamp.spawnChance = 1.0f;
    lamp.useExactPos = true;
    lamp.exactPos = {snap5cm(x), snap5cm(std::max(2.0f, ceilingHeight - 0.35f)), snap5cm(z)};
    return lamp;
}

TilePort makeHorizontalPort(PortSide side, int wallLen, int roomH, int desiredWidth = 2) {
    TilePort p;
    p.side = side;
    int maxW = std::max(1, wallLen - 2);
    p.width = std::clamp(desiredWidth, 1, maxW);
    p.height = std::clamp(3, 2, std::max(2, roomH - 1));
    p.offsetAlong = std::max(1, (wallLen - p.width) / 2);
    p.localY = 0;
    p.portTag = "corridor_3m";
    return p;
}

} // namespace

const std::vector<RoomTemplatePresetInfo>& roomTemplatePresets() {
    static const std::vector<RoomTemplatePresetInfo> kPresets = {
        {RoomTemplateKind::EmptyShell, "Empty Shell", "empty_shell",
         "Clean bare room shell with 1 doorway port and ceiling lamp.",
         TileCategory::Room, 6, 6, 4},
        {RoomTemplateKind::SmallUtility, "Small Utility (6x6)", "small_utility",
         "Compact 6x6 utility room with crate, locker, and south doorway.",
         TileCategory::Room, 6, 6, 4},
        {RoomTemplateKind::PillaredHall, "Pillared Hall (10x10)", "pillared_hall",
         "10x10 hall with 4 symmetric structural pillars and N/S passages.",
         TileCategory::Room, 10, 10, 5},
        {RoomTemplateKind::ControlShelter, "Control / Shelter (6x7)", "control_shelter",
         "6x7 shelter with glass observation partition, console desk, and warm light.",
         TileCategory::Room, 6, 7, 4},
        {RoomTemplateKind::CorridorJunction, "Corridor / Junction (4x8)", "corridor_junction",
         "4x8 modular corridor with N/S spine ports and an East branch port.",
         TileCategory::Corridor, 4, 8, 4}
    };
    return kPresets;
}

const RoomTemplatePresetInfo& getRoomTemplatePreset(RoomTemplateKind kind) {
    const auto& presets = roomTemplatePresets();
    for (const auto& info : presets) {
        if (info.kind == kind) return info;
    }
    return presets.front();
}

std::string makeUniqueTileId(const TileSetConfig& cfg, const std::string& baseId) {
    std::string clean = baseId.empty() ? "custom_room" : baseId;
    auto exists = [&](const std::string& candidate) {
        for (const auto& t : cfg.tiles) {
            if (t.id == candidate) return true;
        }
        return false;
    };
    if (!exists(clean)) return clean;
    for (int n = 1; n < 10000; ++n) {
        std::string candidate = clean + "_" + std::to_string(n);
        if (!exists(candidate)) return candidate;
    }
    return clean + "_new";
}

TileTypeDef createRoomFromTemplate(const RoomTemplateParams& params) {
    const auto& preset = getRoomTemplatePreset(params.kind);
    int w = std::clamp(params.width > 0 ? params.width : preset.defaultWidth, 4, 32);
    int d = std::clamp(params.depth > 0 ? params.depth : preset.defaultDepth, 4, 32);
    int h = std::clamp(params.height > 0 ? params.height : preset.defaultHeight, 3, 12);

    TileTypeDef t;
    t.id = params.id.empty() ? std::string(preset.idPrefix) : params.id;
    t.name = params.name.empty() ? std::string(preset.name) : params.name;
    t.category = preset.category;
    t.width = w;
    t.depth = d;
    t.baseFloorY = 1;
    t.baseCeilingY = t.baseFloorY + h;
    t.carverId = "box_room";

    TileVariantDef var;
    var.id = "default";
    var.name = "Standard";
    var.wallBlock = BlockType::Concrete;
    var.floorBlock = BlockType::TechPanel;
    var.ceilingBlock = BlockType::DarkSteel;
    var.trimBlock = BlockType::RustPlate;
    t.variants.push_back(var);

    float fw = static_cast<float>(w);
    float fd = static_cast<float>(d);
    float fh = static_cast<float>(h);

    switch (params.kind) {
        case RoomTemplateKind::EmptyShell: {
            t.ports.push_back(makeHorizontalPort(PortSide::South, w, h, 2));
            t.props.push_back(makeLamp(fw * 0.5f, fh, fd * 0.5f));
            break;
        }
        case RoomTemplateKind::SmallUtility: {
            t.ports.push_back(makeHorizontalPort(PortSide::South, w, h, 2));
            t.props.push_back(makeLamp(fw * 0.5f, fh, fd * 0.5f));

            TilePropSpawnDef crate;
            crate.kind = TilePropKind::Crate;
            crate.anchor = PropAnchor::WallNorth;
            crate.spawnChance = 1.0f;
            crate.useExactPos = true;
            crate.exactPos = {snap5cm(fw * 0.5f), 0.0f, snap5cm(1.50f)};
            crate.yawDeg = 0.0f;
            t.props.push_back(crate);

            TilePropSpawnDef locker;
            locker.kind = TilePropKind::Locker;
            locker.anchor = PropAnchor::WallWest;
            locker.spawnChance = 1.0f;
            locker.useExactPos = true;
            locker.exactPos = {snap5cm(1.45f), 0.0f, snap5cm(fd * 0.5f)};
            locker.yawDeg = 90.0f;
            t.props.push_back(locker);
            break;
        }
        case RoomTemplateKind::PillaredHall: {
            t.ports.push_back(makeHorizontalPort(PortSide::North, w, h, 2));
            t.ports.push_back(makeHorizontalPort(PortSide::South, w, h, 2));

            // Place 4 symmetric structural pillars well clear of ports and perimeter walls
            if (w >= 7 && d >= 7) {
                float pSize = 0.60f;
                float xL = snap5cm(2.20f);
                float xR = snap5cm(fw - 2.20f - pSize);
                float zN = snap5cm(2.20f);
                float zS = snap5cm(fd - 2.20f - pSize);
                auto addPillar = [&](const char* nm, float px, float pz) {
                    TileWallBoxDef b;
                    b.name = nm;
                    b.kind = TileBoxKind::Pillar;
                    b.shape = TileBoxShape::Box;
                    b.pos = {px, 0.0f, pz};
                    b.size = {pSize, snap5cm(fh), pSize};
                    b.block = BlockType::DarkSteel;
                    b.collidable = true;
                    t.customBoxes.push_back(b);
                };
                addPillar("Pillar_NW", xL, zN);
                addPillar("Pillar_NE", xR, zN);
                addPillar("Pillar_SW", xL, zS);
                addPillar("Pillar_SE", xR, zS);
            }
            t.props.push_back(makeLamp(fw * 0.5f, fh, fd * 0.35f));
            t.props.push_back(makeLamp(fw * 0.5f, fh, fd * 0.65f));
            break;
        }
        case RoomTemplateKind::ControlShelter: {
            t.ports.push_back(makeHorizontalPort(PortSide::South, w, h, 2));

            // Observation partition across Z = ~45% depth, leaving >= 1.2 m open doorway on East side
            float partZ = snap5cm(std::clamp(fd * 0.45f, 2.20f, fd - 2.60f));
            float doorGap = 1.40f;
            float partW = snap5cm(std::max(1.20f, (fw - 2.0f) - doorGap));
            float partX = 1.00f;

            // Knee wall below observation window
            TileWallBoxDef knee;
            knee.name = "Obs_KneeWall";
            knee.kind = TileBoxKind::Wall;
            knee.pos = {partX, 0.0f, partZ};
            knee.size = {partW, 1.00f, 0.25f};
            knee.block = BlockType::Concrete;
            knee.collidable = true;
            t.customBoxes.push_back(knee);

            // Glass observation window above knee wall
            TileWallBoxDef glass;
            glass.name = "Obs_GlassWindow";
            glass.kind = TileBoxKind::Window;
            glass.pos = {partX, 1.00f, partZ};
            glass.size = {partW, snap5cm(std::min(1.40f, fh - 1.40f)), 0.20f};
            glass.block = BlockType::Glass;
            glass.collidable = true;
            t.customBoxes.push_back(glass);

            // Control console desk behind the glass (North interior)
            TileWallBoxDef desk;
            desk.name = "Control_Console";
            desk.kind = TileBoxKind::Wall;
            desk.pos = {snap5cm(1.15f), 0.0f, snap5cm(1.15f)};
            desk.size = {snap5cm(std::min(2.20f, fw - 2.30f)), 0.85f, 0.65f};
            desk.block = BlockType::TechPanel;
            desk.collidable = true;
            t.customBoxes.push_back(desk);

            // Overhead emissive status strip + ceiling lamp
            TileWallBoxDef lightBar;
            lightBar.name = "Shelter_LightStrip";
            lightBar.kind = TileBoxKind::Wall;
            lightBar.pos = {snap5cm(fw * 0.5f - 0.60f), snap5cm(fh - 0.20f), snap5cm(1.60f)};
            lightBar.size = {1.20f, 0.15f, 0.20f};
            lightBar.block = BlockType::WarmBulb;
            lightBar.collidable = false;
            lightBar.emissive = true;
            t.customBoxes.push_back(lightBar);

            t.props.push_back(makeLamp(fw * 0.5f, fh, fd * 0.70f));
            break;
        }
        case RoomTemplateKind::CorridorJunction: {
            t.ports.push_back(makeHorizontalPort(PortSide::North, w, h, 2));
            t.ports.push_back(makeHorizontalPort(PortSide::South, w, h, 2));
            if (d >= 4) {
                t.ports.push_back(makeHorizontalPort(PortSide::East, d, h, 2));
            }
            t.props.push_back(makeLamp(fw * 0.5f, fh, fd * 0.30f));
            t.props.push_back(makeLamp(fw * 0.5f, fh, fd * 0.70f));
            break;
        }
    }

    return t;
}

int mirrorRotation90(int rotation90, MirrorAxis axis) {
    int r = ((rotation90 % 4) + 4) % 4;
    if (axis == MirrorAxis::X) {
        return (4 - r) % 4; // 0->0, 1->3, 2->2, 3->1
    }
    return (6 - r) % 4; // 0->2, 1->1, 2->0, 3->3
}

float mirrorYawDeg(float yawDeg, MirrorAxis axis) {
    if (axis == MirrorAxis::X) {
        return normalizeYaw360(-yawDeg);
    }
    return normalizeYaw360(180.0f - yawDeg);
}

int mirrorSelection(TileTypeDef& tile, const SelectionModel& selection,
                    MirrorAxis axis, bool aroundRoomCenter) {
    if (selection.empty()) return 0;

    float pivotX = static_cast<float>(tile.width) * 0.5f;
    float pivotZ = static_cast<float>(tile.depth) * 0.5f;

    if (!aroundRoomCenter) {
        float minX = 1e9f, maxX = -1e9f, minZ = 1e9f, maxZ = -1e9f;
        bool any = false;
        auto accum = [&](const AABB& bb) {
            minX = std::min(minX, bb.min.x);
            maxX = std::max(maxX, bb.max.x);
            minZ = std::min(minZ, bb.min.z);
            maxZ = std::max(maxZ, bb.max.z);
            any = true;
        };
        for (const auto& ref : selection.items()) {
            if (ref.kind == ObjectKind::TileBox && ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.customBoxes.size())) {
                accum(boxLocalAABB(tile.customBoxes[ref.subIndex]));
            } else if (ref.kind == ObjectKind::TileProp && ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.props.size())) {
                accum(propLocalAABB(tile, tile.props[ref.subIndex]));
            } else if (ref.kind == ObjectKind::VariantBox && ref.id < tile.variants.size() &&
                       ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.variants[ref.id].extraBoxes.size())) {
                accum(boxLocalAABB(tile.variants[ref.id].extraBoxes[ref.subIndex]));
            } else if (ref.kind == ObjectKind::VariantProp && ref.id < tile.variants.size() &&
                       ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.variants[ref.id].extraProps.size())) {
                accum(propLocalAABB(tile, tile.variants[ref.id].extraProps[ref.subIndex]));
            }
        }
        if (any) {
            pivotX = 0.5f * (minX + maxX);
            pivotZ = 0.5f * (minZ + maxZ);
        }
    }

    auto mirrorBox = [&](TileWallBoxDef& bx) {
        if (axis == MirrorAxis::X) {
            bx.pos.x = snap5cm(2.0f * pivotX - bx.pos.x - bx.size.x);
        } else {
            bx.pos.z = snap5cm(2.0f * pivotZ - bx.pos.z - bx.size.z);
        }
        bx.yawDeg = mirrorYawDeg(bx.yawDeg, axis);
    };

    auto mirrorProp = [&](TilePropSpawnDef& pr) {
        Vec3 lp = resolvePropLocalPos(tile, pr);
        pr.useExactPos = true;
        if (axis == MirrorAxis::X) {
            pr.exactPos = {snap5cm(2.0f * pivotX - lp.x), snap5cm(lp.y), snap5cm(lp.z)};
        } else {
            pr.exactPos = {snap5cm(lp.x), snap5cm(lp.y), snap5cm(2.0f * pivotZ - lp.z)};
        }
        pr.yawDeg = mirrorYawDeg(pr.yawDeg, axis);
    };

    int count = 0;
    for (const auto& ref : selection.items()) {
        if (ref.kind == ObjectKind::TileBox && ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.customBoxes.size())) {
            mirrorBox(tile.customBoxes[ref.subIndex]);
            ++count;
        } else if (ref.kind == ObjectKind::TileProp && ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.props.size())) {
            mirrorProp(tile.props[ref.subIndex]);
            ++count;
        } else if (ref.kind == ObjectKind::VariantBox && ref.id < tile.variants.size() &&
                   ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.variants[ref.id].extraBoxes.size())) {
            mirrorBox(tile.variants[ref.id].extraBoxes[ref.subIndex]);
            ++count;
        } else if (ref.kind == ObjectKind::VariantProp && ref.id < tile.variants.size() &&
                   ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.variants[ref.id].extraProps.size())) {
            mirrorProp(tile.variants[ref.id].extraProps[ref.subIndex]);
            ++count;
        }
    }
    return count;
}

int dropSelectionToSupport(TileTypeDef& tile, const SelectionModel& selection) {
    if (selection.empty()) return 0;

    std::unordered_set<uint64_t> selectedKeys;
    for (const auto& ref : selection.items()) {
        selectedKeys.insert(makeRefKey(ref));
    }

    auto findSupportY = [&](const AABB& itemBB, int variantIdx) -> float {
        float bestY = 0.0f; // Room walkable floor in tile-local coords
        float curBottom = itemBB.min.y;

        auto testBox = [&](const TileWallBoxDef& b, const ObjectRef& candRef) {
            if (selectedKeys.count(makeRefKey(candRef))) return;
            if (!b.collidable || b.kind == TileBoxKind::Cutout) return;
            AABB candBB = boxLocalAABB(b);
            if (!xzOverlapsStrict(itemBB, candBB)) return;
            if (candBB.max.y <= curBottom + 0.051f && candBB.max.y > bestY) {
                bestY = candBB.max.y;
            }
        };

        auto testProp = [&](const TilePropSpawnDef& p, const ObjectRef& candRef) {
            if (selectedKeys.count(makeRefKey(candRef))) return;
            if (!isBlockingPropKind(p.kind)) return;
            AABB candBB = propLocalAABB(tile, p);
            if (!xzOverlapsStrict(itemBB, candBB)) return;
            if (candBB.max.y <= curBottom + 0.051f && candBB.max.y > bestY) {
                bestY = candBB.max.y;
            }
        };

        for (int i = 0; i < static_cast<int>(tile.customBoxes.size()); ++i) {
            testBox(tile.customBoxes[i], {ObjectKind::TileBox, static_cast<uint64_t>(i), i});
        }
        for (int i = 0; i < static_cast<int>(tile.props.size()); ++i) {
            testProp(tile.props[i], {ObjectKind::TileProp, static_cast<uint64_t>(i), i});
        }
        if (variantIdx >= 0 && variantIdx < static_cast<int>(tile.variants.size())) {
            const auto& v = tile.variants[variantIdx];
            for (int i = 0; i < static_cast<int>(v.extraBoxes.size()); ++i) {
                testBox(v.extraBoxes[i], {ObjectKind::VariantBox, static_cast<uint64_t>(variantIdx), i});
            }
            for (int i = 0; i < static_cast<int>(v.extraProps.size()); ++i) {
                testProp(v.extraProps[i], {ObjectKind::VariantProp, static_cast<uint64_t>(variantIdx), i});
            }
        }
        return snap5cm(std::max(0.0f, bestY));
    };

    int moved = 0;
    for (const auto& ref : selection.items()) {
        if (ref.kind == ObjectKind::TileBox && ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.customBoxes.size())) {
            auto& bx = tile.customBoxes[ref.subIndex];
            float targetY = findSupportY(boxLocalAABB(bx), -1);
            if (std::abs(bx.pos.y - targetY) > 1e-4f) {
                bx.pos.y = targetY;
                ++moved;
            }
        } else if (ref.kind == ObjectKind::TileProp && ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.props.size())) {
            auto& pr = tile.props[ref.subIndex];
            Vec3 lp = resolvePropLocalPos(tile, pr);
            float targetY = findSupportY(propLocalAABB(tile, pr), -1);
            if (!pr.useExactPos || std::abs(lp.y - targetY) > 1e-4f) {
                pr.useExactPos = true;
                pr.exactPos = {snap5cm(lp.x), targetY, snap5cm(lp.z)};
                ++moved;
            }
        } else if (ref.kind == ObjectKind::VariantBox && ref.id < tile.variants.size() &&
                   ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.variants[ref.id].extraBoxes.size())) {
            auto& bx = tile.variants[ref.id].extraBoxes[ref.subIndex];
            float targetY = findSupportY(boxLocalAABB(bx), static_cast<int>(ref.id));
            if (std::abs(bx.pos.y - targetY) > 1e-4f) {
                bx.pos.y = targetY;
                ++moved;
            }
        } else if (ref.kind == ObjectKind::VariantProp && ref.id < tile.variants.size() &&
                   ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.variants[ref.id].extraProps.size())) {
            auto& pr = tile.variants[ref.id].extraProps[ref.subIndex];
            Vec3 lp = resolvePropLocalPos(tile, pr);
            float targetY = findSupportY(propLocalAABB(tile, pr), static_cast<int>(ref.id));
            if (!pr.useExactPos || std::abs(lp.y - targetY) > 1e-4f) {
                pr.useExactPos = true;
                pr.exactPos = {snap5cm(lp.x), targetY, snap5cm(lp.z)};
                ++moved;
            }
        }
    }
    return moved;
}

int alignSelectionToNearestWall(TileTypeDef& tile, const SelectionModel& selection) {
    if (selection.empty()) return 0;

    float inset = roomWallInset(tile);
    float minX = inset;
    float maxX = std::max(minX + 0.5f, static_cast<float>(tile.width) - inset);
    float minZ = inset;
    float maxZ = std::max(minZ + 0.5f, static_cast<float>(tile.depth) - inset);

    auto pickNearestWall = [&](float cx, float cz) -> PortSide {
        float dN = std::abs(cz - minZ);
        float dS = std::abs(maxZ - cz);
        float dW = std::abs(cx - minX);
        float dE = std::abs(maxX - cx);
        PortSide best = PortSide::North;
        float bestD = dN;
        if (dS < bestD) { bestD = dS; best = PortSide::South; }
        if (dW < bestD) { bestD = dW; best = PortSide::West; }
        if (dE < bestD) { best = PortSide::East; }
        return best;
    };

    auto wallFacingYaw = [](PortSide wall) -> float {
        switch (wall) {
            case PortSide::North: return 0.0f;   // Face +Z (into room center)
            case PortSide::West:  return 90.0f;  // Face +X (into room center)
            case PortSide::South: return 180.0f; // Face -Z (into room center)
            case PortSide::East:  return 270.0f; // Face -X (into room center)
            default:              return 0.0f;
        }
    };

    auto wallToAnchor = [](PortSide wall) -> PropAnchor {
        switch (wall) {
            case PortSide::North: return PropAnchor::WallNorth;
            case PortSide::South: return PropAnchor::WallSouth;
            case PortSide::West:  return PropAnchor::WallWest;
            case PortSide::East:  return PropAnchor::WallEast;
            default:              return PropAnchor::Center;
        }
    };

    auto alignBox = [&](TileWallBoxDef& bx) {
        AABB bb = boxLocalAABB(bx);
        Vec3 c = (bb.min + bb.max) * 0.5f;
        PortSide wall = pickNearestWall(c.x, c.z);
        bx.yawDeg = wallFacingYaw(wall);
        // Compute half-extents after new yaw
        float ca = std::abs(std::cos(radians(bx.yawDeg)));
        float sa = std::abs(std::sin(radians(bx.yawDeg)));
        float rx = std::max(kGrid5cm, bx.size.x) * ca + std::max(kGrid5cm, bx.size.z) * sa;
        float rz = std::max(kGrid5cm, bx.size.x) * sa + std::max(kGrid5cm, bx.size.z) * ca;
        float newCx = c.x;
        float newCz = c.z;
        if (wall == PortSide::North)      newCz = minZ + rz * 0.5f;
        else if (wall == PortSide::South) newCz = maxZ - rz * 0.5f;
        else if (wall == PortSide::West)  newCx = minX + rx * 0.5f;
        else if (wall == PortSide::East)  newCx = maxX - rx * 0.5f;
        bx.pos.x = snap5cm(newCx - bx.size.x * 0.5f);
        bx.pos.z = snap5cm(newCz - bx.size.z * 0.5f);
    };

    auto alignProp = [&](TilePropSpawnDef& pr) {
        Vec3 lp = resolvePropLocalPos(tile, pr);
        PortSide wall = pickNearestWall(lp.x, lp.z);
        float newYaw = wallFacingYaw(wall);
        Vec3 he = propHalfExtentsLocal(pr, newYaw);
        pr.useExactPos = true;
        pr.yawDeg = newYaw;
        pr.anchor = wallToAnchor(wall);
        float nx = lp.x;
        float nz = lp.z;
        if (wall == PortSide::North)      nz = minZ + he.z;
        else if (wall == PortSide::South) nz = maxZ - he.z;
        else if (wall == PortSide::West)  nx = minX + he.x;
        else if (wall == PortSide::East)  nx = maxX - he.x;
        pr.exactPos = {snap5cm(nx), snap5cm(lp.y), snap5cm(nz)};
    };

    int count = 0;
    for (const auto& ref : selection.items()) {
        if (ref.kind == ObjectKind::TileBox && ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.customBoxes.size())) {
            alignBox(tile.customBoxes[ref.subIndex]);
            ++count;
        } else if (ref.kind == ObjectKind::TileProp && ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.props.size())) {
            alignProp(tile.props[ref.subIndex]);
            ++count;
        } else if (ref.kind == ObjectKind::VariantBox && ref.id < tile.variants.size() &&
                   ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.variants[ref.id].extraBoxes.size())) {
            alignBox(tile.variants[ref.id].extraBoxes[ref.subIndex]);
            ++count;
        } else if (ref.kind == ObjectKind::VariantProp && ref.id < tile.variants.size() &&
                   ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.variants[ref.id].extraProps.size())) {
            alignProp(tile.variants[ref.id].extraProps[ref.subIndex]);
            ++count;
        }
    }
    return count;
}

std::vector<PortClearanceZone> computePortClearanceZones(const TileTypeDef& tile,
                                                         int activeVariantIdx) {
    std::vector<PortClearanceZone> zones;
    zones.reserve(tile.ports.size());

    float fy = static_cast<float>(tile.baseFloorY);
    float inset = roomWallInset(tile);
    float reach = inset + kClearanceDepth; // Covers wall opening + 1.0 m interior vestibule

    for (int i = 0; i < static_cast<int>(tile.ports.size()); ++i) {
        const auto& p = tile.ports[i];
        PortClearanceZone z;
        z.portIndex = i;
        z.side = p.side;
        z.clearWidth = static_cast<float>(p.width);
        z.clearHeight = static_cast<float>(p.height);

        float reqW = std::max(kMinClearWidth, static_cast<float>(p.width));
        float reqH = std::max(kMinClearHeight, static_cast<float>(p.height));
        float y0 = fy + static_cast<float>(p.localY);
        float y1 = y0 + reqH;

        AABB localZone{};
        switch (p.side) {
            case PortSide::North: {
                float x0 = static_cast<float>(p.offsetAlong);
                float z1 = std::min(static_cast<float>(tile.depth) - 0.1f, reach);
                localZone = {{x0, static_cast<float>(p.localY), 0.0f},
                             {x0 + reqW, static_cast<float>(p.localY) + reqH, std::max(0.5f, z1)}};
                break;
            }
            case PortSide::South: {
                float x0 = static_cast<float>(p.offsetAlong);
                float z0 = std::max(0.1f, static_cast<float>(tile.depth) - reach);
                localZone = {{x0, static_cast<float>(p.localY), z0},
                             {x0 + reqW, static_cast<float>(p.localY) + reqH, static_cast<float>(tile.depth)}};
                break;
            }
            case PortSide::West: {
                float z0 = static_cast<float>(p.offsetAlong);
                float x1 = std::min(static_cast<float>(tile.width) - 0.1f, reach);
                localZone = {{0.0f, static_cast<float>(p.localY), z0},
                             {std::max(0.5f, x1), static_cast<float>(p.localY) + reqH, z0 + reqW}};
                break;
            }
            case PortSide::East: {
                float z0 = static_cast<float>(p.offsetAlong);
                float x0 = std::max(0.1f, static_cast<float>(tile.width) - reach);
                localZone = {{x0, static_cast<float>(p.localY), z0},
                             {static_cast<float>(tile.width), static_cast<float>(p.localY) + reqH, z0 + reqW}};
                break;
            }
            case PortSide::Up: {
                float x0 = static_cast<float>(p.offsetAlong);
                float z0 = static_cast<float>(p.offsetDepth);
                float ch = static_cast<float>(tile.baseCeilingY - tile.baseFloorY);
                localZone = {{x0, std::max(0.0f, ch - 2.0f), z0},
                             {x0 + reqW, ch, z0 + reqW}};
                break;
            }
            case PortSide::Down: {
                float x0 = static_cast<float>(p.offsetAlong);
                float z0 = static_cast<float>(p.offsetDepth);
                localZone = {{x0, 0.0f, z0},
                             {x0 + reqW, kMinClearHeight, z0 + reqW}};
                break;
            }
        }

        z.worldBounds = {{localZone.min.x, fy + localZone.min.y, localZone.min.z},
                         {localZone.max.x, fy + localZone.max.y, localZone.max.z}};

        // Check geometric opening requirements first
        if (p.side != PortSide::Up && p.side != PortSide::Down) {
            if (z.clearHeight < kMinClearHeight - 1e-4f) {
                z.blocked = true;
                z.blockReason = "Port headroom < 2.0 m";
            } else if (z.clearWidth < kMinClearWidth - 1e-4f) {
                z.blocked = true;
                z.blockReason = "Port width < 0.80 m";
            } else if (y1 > static_cast<float>(tile.baseCeilingY) + 1e-3f) {
                z.blocked = true;
                z.blockReason = "Ceiling below 2.0 m clearance";
            }
        }

        // Check obstruction against solid custom boxes
        auto checkBoxes = [&](const std::vector<TileWallBoxDef>& boxes) {
            if (z.blocked) return;
            for (const auto& bx : boxes) {
                if (!bx.collidable || bx.kind == TileBoxKind::Cutout) continue;
                if (aabbOverlapsStrict(localZone, boxLocalAABB(bx))) {
                    z.blocked = true;
                    z.blockReason = "Blocked by box '" + bx.name + "'";
                    return;
                }
            }
        };

        auto checkProps = [&](const std::vector<TilePropSpawnDef>& props) {
            if (z.blocked) return;
            for (size_t pi = 0; pi < props.size(); ++pi) {
                const auto& pr = props[pi];
                if (!isBlockingPropKind(pr.kind)) continue;
                if (aabbOverlapsStrict(localZone, propLocalAABB(tile, pr))) {
                    z.blocked = true;
                    z.blockReason = "Blocked by prop #" + std::to_string(pi);
                    return;
                }
            }
        };

        checkBoxes(tile.customBoxes);
        checkProps(tile.props);
        if (activeVariantIdx >= 0 && activeVariantIdx < static_cast<int>(tile.variants.size())) {
            checkBoxes(tile.variants[activeVariantIdx].extraBoxes);
            checkProps(tile.variants[activeVariantIdx].extraProps);
        }

        zones.push_back(std::move(z));
    }

    return zones;
}

} // namespace mega::editor
