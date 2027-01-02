#include "editor/viewports/TileViewport.hpp"
#include "editor/EditorTheme.hpp"
#include "editor/panels/MaterialPicker.hpp"
#include "imgui.h"
#include "world/gen/ModularTileGenerator.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>

namespace mega::editor {

namespace {

const char* kTileMeshVert = R"GLSL(
#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;
layout (location = 2) in vec3 aUvLayer;
layout (location = 3) in float aAo;
layout (location = 4) in float aEmissive;

uniform mat4 uViewProj;

out vec3 vNormal;
out vec3 vUvLayer;
out float vAo;
out float vEmissive;

void main() {
    vNormal = aNormal;
    vUvLayer = aUvLayer;
    vAo = aAo;
    vEmissive = aEmissive;
    gl_Position = uViewProj * vec4(aPos, 1.0);
}
)GLSL";

const char* kTileMeshFrag = R"GLSL(
#version 330 core
in vec3 vNormal;
in vec3 vUvLayer;
in float vAo;
in float vEmissive;

uniform sampler2DArray uAtlas;
uniform float uAlpha;

out vec4 FragColor;

void main() {
    vec3 n = normalize(vNormal);
    vec3 lDir = normalize(vec3(0.45, 0.85, 0.35));
    float hemi = 0.44 + 0.56 * max(dot(n, lDir), 0.0);
    vec4 tex = texture(uAtlas, vUvLayer);
    vec3 col = tex.rgb * hemi * mix(0.58, 1.0, vAo);
    col += tex.rgb * vEmissive * 0.95;
    FragColor = vec4(col, tex.a * uAlpha);
}
)GLSL";

const char* kObjMeshVert = R"GLSL(
#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;
layout (location = 2) in vec3 aColor;

uniform mat4 uMVP;
uniform mat4 uModel;

out vec3 vNormal;
out vec3 vColor;

void main() {
    vNormal = mat3(uModel) * aNormal;
    vColor = aColor;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)GLSL";

const char* kObjMeshFrag = R"GLSL(
#version 330 core
in vec3 vNormal;
in vec3 vColor;
out vec4 FragColor;

void main() {
    vec3 n = normalize(vNormal);
    vec3 lDir = normalize(vec3(0.45, 0.85, 0.35));
    float hemi = 0.42 + 0.58 * max(dot(n, lDir), 0.0);
    FragColor = vec4(vColor * hemi, 1.0);
}
)GLSL";

Vec3 rotateXZAround(const Vec3& p, const Vec3& pivot, float deg) {
    float r = radians(deg);
    float c = std::cos(r);
    float s = std::sin(r);
    float dx = p.x - pivot.x;
    float dz = p.z - pivot.z;
    return {pivot.x + dx * c - dz * s, p.y, pivot.z + dx * s + dz * c};
}

} // namespace

TileViewport::~TileViewport() {
    for (auto& [k, m] : objCache_) {
        if (m.ebo) glDeleteBuffers(1, &m.ebo);
        if (m.vbo) glDeleteBuffers(1, &m.vbo);
        if (m.vao) glDeleteVertexArrays(1, &m.vao);
    }
    objCache_.clear();
}

bool TileViewport::init() {
    if (!atlas_.init()) return false;
    if (!meshShader_.compile(kTileMeshVert, kTileMeshFrag)) return false;
    if (!objShader_.compile(kObjMeshVert, kObjMeshFrag)) return false;
    if (!debugDraw_.init()) return false;
    return true;
}

void TileViewport::cycleSnapMode() {
    int next = (static_cast<int>(snapMode_) + 1) % 4;
    snapMode_ = static_cast<GridSnapMode>(next);
}

void TileViewport::focusBounds(const AABB& bounds) {
    camera_.frameAABB(bounds, true);
}

const TileViewport::ObjGpuMesh* TileViewport::getOrLoadObjMesh(const std::string& path) {
    auto it = objCache_.find(path);
    if (it != objCache_.end()) return it->second.loaded ? &it->second : nullptr;

    ObjGpuMesh gpu;
    ObjModelData data;
    std::string resolved = ObjLoader::resolveAssetPath(path);
    if (ObjLoader::loadFromFile(resolved, data) && !data.empty()) {
        glGenVertexArrays(1, &gpu.vao);
        glGenBuffers(1, &gpu.vbo);
        glGenBuffers(1, &gpu.ebo);
        glBindVertexArray(gpu.vao);

        glBindBuffer(GL_ARRAY_BUFFER, gpu.vbo);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(data.vertices.size() * sizeof(ObjVertex)),
                     data.vertices.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gpu.ebo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(data.indices.size() * sizeof(uint32_t)),
                     data.indices.data(), GL_STATIC_DRAW);

        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(ObjVertex), (void*)offsetof(ObjVertex, x));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(ObjVertex), (void*)offsetof(ObjVertex, nx));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(ObjVertex), (void*)offsetof(ObjVertex, r));
        glBindVertexArray(0);

        gpu.indexCount = static_cast<GLsizei>(data.indices.size());
        gpu.bounds = data.bounds;
        gpu.loaded = true;
    }
    auto [insIt, ok] = objCache_.emplace(path, gpu);
    return insIt->second.loaded ? &insIt->second : nullptr;
}

void TileViewport::renderObjModels(const TileTypeDef& tile, const Mat4& vp) {
    auto drawPropList = [&](const std::vector<TilePropSpawnDef>& list) {
        for (const auto& pr : list) {
            if (pr.kind != TilePropKind::CustomModel || pr.modelPath.empty()) continue;
            const ObjGpuMesh* mesh = getOrLoadObjMesh(pr.modelPath);
            if (!mesh) continue;
            Vec3 lp = propTileLocalPos(tile, pr);
            Vec3 wp{lp.x, static_cast<float>(tile.baseFloorY) + lp.y - mesh->bounds.min.y * pr.scale.y, lp.z};
            Mat4 model = Mat4::translate(wp) * Mat4::rotateY(radians(pr.yawDeg)) * Mat4::scale(pr.scale);
            Mat4 mvp = vp * model;
            objShader_.use();
            objShader_.setMat4("uMVP", mvp);
            objShader_.setMat4("uModel", model);
            glBindVertexArray(mesh->vao);
            glDrawElements(GL_TRIANGLES, mesh->indexCount, GL_UNSIGNED_INT, nullptr);
            glBindVertexArray(0);
        }
    };
    drawPropList(tile.props);
    if (!tile.variants.empty()) {
        int vi = std::clamp(previewVariantIdx_, 0, static_cast<int>(tile.variants.size()) - 1);
        drawPropList(tile.variants[vi].extraProps);
    }
}

Vec3 TileViewport::propTileLocalPos(const TileTypeDef& tile, const TilePropSpawnDef& pr) {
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

AABB TileViewport::propWorldAABB(const TileTypeDef& tile, const TilePropSpawnDef& pr) {
    Vec3 lp = propTileLocalPos(tile, pr);
    float fy = static_cast<float>(tile.baseFloorY);
    float sx = std::clamp(pr.scale.x, 0.2f, 6.0f);
    float sy = std::clamp(pr.scale.y, 0.2f, 6.0f);
    float sz = std::clamp(pr.scale.z, 0.2f, 6.0f);
    float hx = 0.48f * sx, hy = 1.0f * sy, hz = 0.48f * sz;
    if (pr.kind == TilePropKind::Cabinet || pr.kind == TilePropKind::RareCabinet) { hx = 0.58f * sx; hy = 1.96f * sy; hz = 0.30f * sz; }
    else if (pr.kind == TilePropKind::Locker) { hx = 0.45f * sx; hy = 2.05f * sy; hz = 0.45f * sz; }
    else if (pr.kind == TilePropKind::Lamp) { hx = 0.35f * sx; hy = 0.35f * sy; hz = 0.35f * sz; }
    else if (pr.kind == TilePropKind::CustomModel) { hx = 0.65f * sx; hy = 1.30f * sy; hz = 0.65f * sz; }
    return {{lp.x - hx, fy + lp.y, lp.z - hz}, {lp.x + hx, fy + lp.y + hy, lp.z + hz}};
}

AABB TileViewport::boxWorldAABB(const TileTypeDef& tile, const TileWallBoxDef& bx) {
    float fy = static_cast<float>(tile.baseFloorY);
    Vec3 sz{std::max(0.05f, bx.size.x), std::max(0.05f, bx.size.y), std::max(0.05f, bx.size.z)};
    float c = std::abs(std::cos(radians(bx.yawDeg)));
    float s = std::abs(std::sin(radians(bx.yawDeg)));
    float rx = sz.x * c + sz.z * s;
    float rz = sz.x * s + sz.z * c;
    Vec3 center = bx.pos + sz * 0.5f;
    return {{center.x - rx * 0.5f, fy + bx.pos.y, center.z - rz * 0.5f},
            {center.x + rx * 0.5f, fy + bx.pos.y + sz.y, center.z + rz * 0.5f}};
}

AABB TileViewport::portWorldAABB(const TileTypeDef& tile, const TilePort& p) {
    float fy = static_cast<float>(tile.baseFloorY);
    float cy = static_cast<float>(tile.baseCeilingY);
    if (p.side == PortSide::Up || p.side == PortSide::Down) {
        float y = (p.side == PortSide::Down) ? fy : cy;
        return {{static_cast<float>(p.offsetAlong), y - 0.15f, static_cast<float>(p.offsetDepth)},
                {static_cast<float>(p.offsetAlong + 1), y + 0.25f, static_cast<float>(p.offsetDepth + 1)}};
    }
    float y0 = fy + static_cast<float>(p.localY);
    float y1 = y0 + static_cast<float>(p.height);
    if (p.side == PortSide::North)
        return {{static_cast<float>(p.offsetAlong), y0, -0.15f}, {static_cast<float>(p.offsetAlong + p.width), y1, 0.35f}};
    if (p.side == PortSide::South)
        return {{static_cast<float>(p.offsetAlong), y0, static_cast<float>(tile.depth) - 0.35f},
                {static_cast<float>(p.offsetAlong + p.width), y1, static_cast<float>(tile.depth) + 0.15f}};
    if (p.side == PortSide::West)
        return {{-0.15f, y0, static_cast<float>(p.offsetAlong)}, {0.35f, y1, static_cast<float>(p.offsetAlong + p.width)}};
    return {{static_cast<float>(tile.width) - 0.35f, y0, static_cast<float>(p.offsetAlong)},
            {static_cast<float>(tile.width) + 0.15f, y1, static_cast<float>(p.offsetAlong + p.width)}};
}

bool TileViewport::computeSelectionCenterAndBounds(const TileTypeDef& tile, const SelectionModel& selection,
                                                   Vec3& outCenter, AABB& outBounds) {
    bool any = false;
    Vec3 mn{1e9f, 1e9f, 1e9f}, mx{-1e9f, -1e9f, -1e9f};
    auto expand = [&](const AABB& b) {
        mn.x = std::min(mn.x, b.min.x); mn.y = std::min(mn.y, b.min.y); mn.z = std::min(mn.z, b.min.z);
        mx.x = std::max(mx.x, b.max.x); mx.y = std::max(mx.y, b.max.y); mx.z = std::max(mx.z, b.max.z);
        any = true;
    };

    for (const auto& ref : selection.items()) {
        if (ref.kind == ObjectKind::TileBox && ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.customBoxes.size())) {
            expand(boxWorldAABB(tile, tile.customBoxes[ref.subIndex]));
        } else if (ref.kind == ObjectKind::TileProp && ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.props.size())) {
            expand(propWorldAABB(tile, tile.props[ref.subIndex]));
        } else if (ref.kind == ObjectKind::TilePort && ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.ports.size())) {
            expand(portWorldAABB(tile, tile.ports[ref.subIndex]));
        } else if (ref.kind == ObjectKind::VariantBox && ref.id < tile.variants.size() &&
                   ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.variants[ref.id].extraBoxes.size())) {
            expand(boxWorldAABB(tile, tile.variants[ref.id].extraBoxes[ref.subIndex]));
        } else if (ref.kind == ObjectKind::VariantProp && ref.id < tile.variants.size() &&
                   ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.variants[ref.id].extraProps.size())) {
            expand(propWorldAABB(tile, tile.variants[ref.id].extraProps[ref.subIndex]));
        }
    }
    if (!any) return false;
    outBounds = {mn, mx};
    outCenter = (mn + mx) * 0.5f;
    return true;
}

void TileViewport::resetCameraForTile(const TileTypeDef& tile, int preset) {
    float cx = static_cast<float>(tile.width) * 0.5f;
    float cz = static_cast<float>(tile.depth) * 0.5f;
    float fy = static_cast<float>(tile.baseFloorY);
    float span = static_cast<float>(std::max(tile.width, tile.depth));
    Vec3 center{cx, fy + 1.5f, cz};
    if (preset == 1) {
        camera_.lookAtPoint({cx, fy + span * 1.45f + 4.0f, cz + 0.35f}, center);
    } else if (preset == 2) {
        camera_.lookAtPoint({cx, fy + 1.7f, cz + std::max(1.0f, cz * 0.45f)}, {cx, fy + 1.5f, cz - 2.0f});
    } else {
        camera_.lookAtPoint({cx + span * 0.85f + 2.5f, fy + span * 0.78f + 3.5f, cz + span * 0.85f + 2.5f}, center);
    }
}

void TileViewport::rebuildTileMesh(const TileTypeDef& tile, const TileSetConfig& cfg) {
    TileSetConfig single;
    single.targetTileCount = 1;
    single.rootTileId = tile.id;
    single.lootTables = cfg.lootTables;
    TileTypeDef copy = tile;
    copy.allowRotation = false;
    for (auto& pr : copy.props) pr.spawnChance = 1.0f;

    if (!copy.variants.empty()) {
        int vi = std::clamp(previewVariantIdx_, 0, static_cast<int>(copy.variants.size()) - 1);
        TileVariantDef chosen = copy.variants[vi];
        chosen.weight = 1.0f;
        for (auto& ep : chosen.extraProps) ep.spawnChance = 1.0f;
        copy.variants = {chosen};
    }

    // Remove CustomModel placeholder cubes from preview mesh so actual .obj models render cleanly
    auto stripCustomModels = [](std::vector<TilePropSpawnDef>& list) {
        list.erase(std::remove_if(list.begin(), list.end(), [](const TilePropSpawnDef& pr) {
            return pr.kind == TilePropKind::CustomModel && !pr.modelPath.empty();
        }), list.end());
    };
    stripCustomModels(copy.props);
    for (auto& v : copy.variants) stripCustomModels(v.extraProps);

    single.tiles.push_back(copy);
    ModularGenOutput out = ModularTileGenerator::generate(single, 1ULL);

    // Record carver-generated PropBoxes (excluding customBoxes/variant extraBoxes) so user can pick/extract them
    carverProps_.clear();
    for (const auto& pb : out.result.world.props()) {
        bool matchesEditable = false;
        for (const auto& bx : tile.customBoxes) {
            AABB eb = boxWorldAABB(tile, bx);
            if (lengthSq(eb.min - pb.box.min) < 0.02f && lengthSq(eb.max - pb.box.max) < 0.02f) {
                matchesEditable = true;
                break;
            }
        }
        if (!matchesEditable && !tile.variants.empty()) {
            int vi = std::clamp(previewVariantIdx_, 0, static_cast<int>(tile.variants.size()) - 1);
            for (const auto& bx : tile.variants[vi].extraBoxes) {
                AABB eb = boxWorldAABB(tile, bx);
                if (lengthSq(eb.min - pb.box.min) < 0.02f && lengthSq(eb.max - pb.box.max) < 0.02f) {
                    matchesEditable = true;
                    break;
                }
            }
        }
        if (!matchesEditable) {
            carverProps_.push_back({pb.box, pb.material, pb.collidable, pb.emissive});
        }
    }

    for (const auto& d : out.result.roomDoors) {
        out.result.world.addProp({{d.hingePos.x - 0.06f, d.hingePos.y, d.hingePos.z - 0.5f},
                                  {d.hingePos.x + 0.06f, d.hingePos.y + 2.0f, d.hingePos.z + 0.5f}},
                                 BlockType::RustPlate, false, false, true, 0, 0);
    }
    for (const auto& h : out.result.hatches) {
        out.result.world.addProp({{h.hingePos.x, h.hingePos.y - 0.05f, h.hingePos.z},
                                  {h.hingePos.x + h.width, h.hingePos.y + 0.08f, h.hingePos.z + h.length}},
                                 BlockType::DarkSteel, false, false, true, 0, 0);
    }
    for (const auto& rb : out.result.ratBurrows) {
        out.result.world.addProp({{rb.pos.x - 0.25f, rb.floorY, rb.pos.z - 0.25f},
                                  {rb.pos.x + 0.25f, rb.floorY + 0.35f, rb.pos.z + 0.25f}},
                                 BlockType::BioWall, false, false, true, 0, 0);
    }
    for (const auto& mp : out.result.mossPatches) {
        out.result.world.addProp({{mp.centerPos.x - 0.32f, mp.centerPos.y - 0.32f, mp.centerPos.z - 0.1f},
                                  {mp.centerPos.x + 0.32f, mp.centerPos.y + 0.32f, mp.centerPos.z + 0.1f}},
                                 BlockType::SewerLamp, false, false, true, 0, 0);
    }

    if (hideCeiling_ && !out.placedTiles.empty()) {
        const auto& rec = out.placedTiles[0];
        for (int x = rec.worldX; x < rec.worldX + rec.sizeX; ++x) {
            for (int z = rec.worldZ; z < rec.worldZ + rec.sizeZ; ++z) {
                out.result.world.setBlock(x, rec.ceilingY, z, BlockType::Air);
            }
        }
    }

    mesher_.syncWorld(out.result.world);
    tileMeshDirty_ = false;
    lastTileId_ = tile.id;
}

Vec3 TileViewport::raycastPlacementSurface(const TileTypeDef& tile, const Vec3& rayO, const Vec3& rayD) const {
    float bestT = 1e9f;
    Vec3 bestHit{static_cast<float>(tile.width) * 0.5f, static_cast<float>(tile.baseFloorY), static_cast<float>(tile.depth) * 0.5f};
    bool hasSurfaceHit = false;

    auto testAABB = [&](const AABB& b) {
        float tHit = 0.0f;
        Vec3 n{};
        if (rayIntersectAABB(rayO, rayD, b, 100.0f, tHit, &n) && tHit < bestT) {
            bestT = tHit;
            bestHit = rayO + rayD * tHit;
            if (n.y > 0.5f) bestHit.y = b.max.y;
            hasSurfaceHit = true;
        }
    };

    for (const auto& bx : tile.customBoxes) testAABB(boxWorldAABB(tile, bx));
    for (const auto& pr : tile.props)      testAABB(propWorldAABB(tile, pr));
    for (const auto& cp : carverProps_)    testAABB(cp.bounds);
    if (!tile.variants.empty()) {
        int vi = std::clamp(previewVariantIdx_, 0, static_cast<int>(tile.variants.size()) - 1);
        for (const auto& bx : tile.variants[vi].extraBoxes) testAABB(boxWorldAABB(tile, bx));
        for (const auto& pr : tile.variants[vi].extraProps) testAABB(propWorldAABB(tile, pr));
    }

    Vec3 floorHit{};
    if (rayPlaneIntersect(rayO, rayD, {0.0f, static_cast<float>(tile.baseFloorY), 0.0f}, {0.0f, 1.0f, 0.0f}, floorHit)) {
        float tFloor = length(floorHit - rayO);
        if (!hasSurfaceHit || tFloor < bestT) {
            bestHit = floorHit;
        }
    }
    return bestHit;
}

bool TileViewport::placeCatalogItemAt(TileTypeDef& tile, const PlaceCatalogItem& item, const Vec3& worldPos,
                                      SelectionModel& selection, CommandStack& commands, EditorEventBus& bus) {
    auto snapCellCenter = [&](float v) {
        if (snapMode_ == GridSnapMode::Snap1m) return std::floor(v) + 0.5f;
        return snapValue(v, snapMode_);
    };
    float px = snapCellCenter(std::clamp(worldPos.x, 0.2f, std::max(0.2f, static_cast<float>(tile.width) - 0.2f)));
    float py = snapValue(std::max(0.0f, worldPos.y - static_cast<float>(tile.baseFloorY)), GridSnapMode::Snap5cm);
    float pz = snapCellCenter(std::clamp(worldPos.z, 0.2f, std::max(0.2f, static_cast<float>(tile.depth) - 0.2f)));

    bool toVariant = (editVariantMode_ && !tile.variants.empty());
    int vi = toVariant ? std::clamp(previewVariantIdx_, 0, static_cast<int>(tile.variants.size()) - 1) : 0;
    auto& targetBoxes = toVariant ? tile.variants[vi].extraBoxes : tile.customBoxes;
    auto& targetProps = toVariant ? tile.variants[vi].extraProps : tile.props;
    ObjectKind boxKind = toVariant ? ObjectKind::VariantBox : ObjectKind::TileBox;
    ObjectKind propKind = toVariant ? ObjectKind::VariantProp : ObjectKind::TileProp;
    uint64_t refId = toVariant ? static_cast<uint64_t>(vi) : 0ULL;

    TileTypeDef before = tile;

    if (item.kind == PlaceItemKind::Box) {
        TileWallBoxDef b;
        b.name = item.name;
        b.kind = item.boxKind;
        b.shape = item.boxShape;
        b.size = item.boxSize;
        b.pos = {snapValue(px - b.size.x * 0.5f, snapMode_), py, snapValue(pz - b.size.z * 0.5f, snapMode_)};
        b.block = item.block;
        b.collidable = (item.boxKind != TileBoxKind::Cutout);
        targetBoxes.push_back(b);
        int idx = static_cast<int>(targetBoxes.size()) - 1;
        commands.pushApplied(std::make_unique<SnapshotCommand<TileTypeDef>>(
            "Place " + item.name, &tile, std::move(before), tile,
            [this, &bus]() { tileMeshDirty_ = true; bus.publish(TileMutatedEvent{true}); }));
        selection.selectSingle({boxKind, toVariant ? refId : static_cast<uint64_t>(idx), idx});
    } else if (item.kind == PlaceItemKind::Prop || item.kind == PlaceItemKind::ObjModel) {
        TilePropSpawnDef pr;
        pr.kind = item.propKind;
        pr.modelPath = item.modelPath;
        pr.useExactPos = true;
        float propY = (pr.kind == TilePropKind::Lamp && py < 0.1f)
            ? (static_cast<float>(tile.baseCeilingY - tile.baseFloorY) - 0.35f) : py;
        pr.exactPos = {px, propY, pz};
        pr.spawnChance = 1.0f;
        targetProps.push_back(pr);
        int idx = static_cast<int>(targetProps.size()) - 1;
        commands.pushApplied(std::make_unique<SnapshotCommand<TileTypeDef>>(
            "Place " + item.name, &tile, std::move(before), tile,
            [this, &bus]() { tileMeshDirty_ = true; bus.publish(TileMutatedEvent{true}); }));
        selection.selectSingle({propKind, toVariant ? refId : static_cast<uint64_t>(idx), idx});
    } else if (item.kind == PlaceItemKind::CarPrefab) {
        std::string grp = "Car_" + std::to_string(targetBoxes.size() + 1);
        float ox = snapValue(px - 1.9f, snapMode_);
        float oz = snapValue(pz - 0.9f, snapMode_);
        int baseIdx = static_cast<int>(targetBoxes.size());
        targetBoxes.push_back({"Car_Chassis", TileBoxKind::Wall, TileBoxShape::Box, {ox, py + 0.25f, oz}, {3.8f, 0.65f, 1.75f}, BlockType::RustPlate, true, false, 0.0f, grp});
        targetBoxes.push_back({"Car_Cabin",   TileBoxKind::Wall, TileBoxShape::Box, {ox + 0.8f, py + 0.90f, oz + 0.10f}, {2.0f, 0.60f, 1.55f}, BlockType::Glass, true, false, 0.0f, grp});
        targetBoxes.push_back({"Car_WheelFL", TileBoxKind::Pillar, TileBoxShape::Box, {ox + 0.35f, py, oz - 0.10f}, {0.55f, 0.55f, 0.25f}, BlockType::DarkSteel, true, false, 0.0f, grp});
        targetBoxes.push_back({"Car_WheelFR", TileBoxKind::Pillar, TileBoxShape::Box, {ox + 0.35f, py, oz + 1.60f}, {0.55f, 0.55f, 0.25f}, BlockType::DarkSteel, true, false, 0.0f, grp});
        targetBoxes.push_back({"Car_WheelRL", TileBoxKind::Pillar, TileBoxShape::Box, {ox + 2.85f, py, oz - 0.10f}, {0.55f, 0.55f, 0.25f}, BlockType::DarkSteel, true, false, 0.0f, grp});
        targetBoxes.push_back({"Car_WheelRR", TileBoxKind::Pillar, TileBoxShape::Box, {ox + 2.85f, py, oz + 1.60f}, {0.55f, 0.55f, 0.25f}, BlockType::DarkSteel, true, false, 0.0f, grp});
        commands.pushApplied(std::make_unique<SnapshotCommand<TileTypeDef>>(
            "Place Car Prefab", &tile, std::move(before), tile,
            [this, &bus]() { tileMeshDirty_ = true; bus.publish(TileMutatedEvent{true}); }));
        selection.clear();
        for (int k = 0; k < 6; ++k) {
            selection.add({boxKind, toVariant ? refId : static_cast<uint64_t>(baseIdx + k), baseIdx + k});
        }
    } else if (item.kind == PlaceItemKind::PrefabAssembly) {
        std::string grp = item.id + "_" + std::to_string(targetBoxes.size() + 1);
        float ox = snapValue(std::clamp(px - item.boxSize.x * 0.5f, 0.05f, std::max(0.05f, static_cast<float>(tile.width) - item.boxSize.x)), snapMode_);
        float oz = snapValue(std::clamp(pz - item.boxSize.z * 0.5f, 0.05f, std::max(0.05f, static_cast<float>(tile.depth) - item.boxSize.z)), snapMode_);
        auto parts = buildPrimitivePrefabBoxes(item.id, {ox, py, oz}, grp);
        if (parts.empty()) return false;
        int baseIdx = static_cast<int>(targetBoxes.size());
        for (auto& pt : parts) targetBoxes.push_back(std::move(pt));
        commands.pushApplied(std::make_unique<SnapshotCommand<TileTypeDef>>(
            std::string("Place ") + item.name, &tile, std::move(before), tile,
            [this, &bus]() { tileMeshDirty_ = true; bus.publish(TileMutatedEvent{true}); }));
        selection.clear();
        for (size_t k = 0; k < parts.size(); ++k) {
            int idx = baseIdx + static_cast<int>(k);
            selection.add({boxKind, toVariant ? refId : static_cast<uint64_t>(idx), idx});
        }
    } else {
        return false;
    }

    tileMeshDirty_ = true;
    bus.publish(SelectionChangedEvent{selection.active(), selection.size()});
    bus.publish(ToastEvent{ToastKind::Success,
                           std::string("Placed ") + item.name + (toVariant ? " (in Variant)" : ""), 1.5f});
    return true;
}

bool TileViewport::extractCarverPropToBox(TileTypeDef& tile, int carverPropIdx,
                                          SelectionModel& selection, CommandStack& commands, EditorEventBus& bus) {
    if (carverPropIdx < 0 || carverPropIdx >= static_cast<int>(carverProps_.size())) return false;
    const auto& cp = carverProps_[carverPropIdx];
    TileTypeDef before = tile;

    // Suppress the original carver prop so moving/deleting the extracted box never leaves a ghost duplicate
    Vec3 worldCenter = (cp.bounds.min + cp.bounds.max) * 0.5f;
    Vec3 localCenter{worldCenter.x, worldCenter.y - static_cast<float>(tile.baseFloorY), worldCenter.z};
    tile.suppressedCarverCenters.push_back(localCenter);

    TileWallBoxDef bx;
    bx.name = std::string(blockTypeName(cp.material)) + "_Prop";
    bx.kind = TileBoxKind::Wall;
    bx.shape = TileBoxShape::Box;
    bx.pos = snapVec3({cp.bounds.min.x, cp.bounds.min.y - static_cast<float>(tile.baseFloorY), cp.bounds.min.z}, GridSnapMode::Snap5cm);
    bx.size = snapVec3(cp.bounds.max - cp.bounds.min, GridSnapMode::Snap5cm);
    bx.size.x = std::max(0.05f, bx.size.x);
    bx.size.y = std::max(0.05f, bx.size.y);
    bx.size.z = std::max(0.05f, bx.size.z);
    bx.block = cp.material;
    bx.collidable = cp.collidable;
    bx.emissive = cp.emissive;

    tile.customBoxes.push_back(bx);
    int idx = static_cast<int>(tile.customBoxes.size()) - 1;
    commands.pushApplied(std::make_unique<SnapshotCommand<TileTypeDef>>(
        "Extract Carver Furniture", &tile, std::move(before), tile,
        [this, &bus]() { tileMeshDirty_ = true; bus.publish(TileMutatedEvent{true}); }));
    selection.selectSingle({ObjectKind::TileBox, static_cast<uint64_t>(idx), idx});
    tileMeshDirty_ = true;
    bus.publish(SelectionChangedEvent{selection.active(), selection.size()});
    bus.publish(ToastEvent{ToastKind::Info, "Extracted furniture to editable 3D Box.", 1.8f});
    return true;
}

ObjectRef TileViewport::raycastTileObjects(const TileTypeDef& tile, const Vec3& rayO, const Vec3& rayD, int& outCarverPropIdx) const {
    float bestT = 1e9f;
    ObjectRef hitRef{};
    outCarverPropIdx = -1;

    for (int i = 0; i < static_cast<int>(tile.customBoxes.size()); ++i) {
        float tHit = 0.0f;
        if (rayIntersectAABB(rayO, rayD, boxWorldAABB(tile, tile.customBoxes[i]), 100.0f, tHit) && tHit < bestT) {
            bestT = tHit;
            hitRef = {ObjectKind::TileBox, static_cast<uint64_t>(i), i};
        }
    }
    for (int i = 0; i < static_cast<int>(tile.props.size()); ++i) {
        float tHit = 0.0f;
        if (rayIntersectAABB(rayO, rayD, propWorldAABB(tile, tile.props[i]), 100.0f, tHit) && tHit < bestT) {
            bestT = tHit;
            hitRef = {ObjectKind::TileProp, static_cast<uint64_t>(i), i};
        }
    }
    if (!tile.variants.empty()) {
        int vi = std::clamp(previewVariantIdx_, 0, static_cast<int>(tile.variants.size()) - 1);
        const auto& v = tile.variants[vi];
        for (int i = 0; i < static_cast<int>(v.extraBoxes.size()); ++i) {
            float tHit = 0.0f;
            if (rayIntersectAABB(rayO, rayD, boxWorldAABB(tile, v.extraBoxes[i]), 100.0f, tHit) && tHit < bestT) {
                bestT = tHit;
                hitRef = {ObjectKind::VariantBox, static_cast<uint64_t>(vi), i};
            }
        }
        for (int i = 0; i < static_cast<int>(v.extraProps.size()); ++i) {
            float tHit = 0.0f;
            if (rayIntersectAABB(rayO, rayD, propWorldAABB(tile, v.extraProps[i]), 100.0f, tHit) && tHit < bestT) {
                bestT = tHit;
                hitRef = {ObjectKind::VariantProp, static_cast<uint64_t>(vi), i};
            }
        }
    }
    if (showPorts3D_) {
        for (int i = 0; i < static_cast<int>(tile.ports.size()); ++i) {
            float tHit = 0.0f;
            if (rayIntersectAABB(rayO, rayD, portWorldAABB(tile, tile.ports[i]), 100.0f, tHit) && tHit < bestT) {
                bestT = tHit;
                hitRef = {ObjectKind::TilePort, static_cast<uint64_t>(i), i};
            }
        }
    }
    if (!hitRef.valid()) {
        for (int i = 0; i < static_cast<int>(carverProps_.size()); ++i) {
            float tHit = 0.0f;
            if (rayIntersectAABB(rayO, rayD, carverProps_[i].bounds, 100.0f, tHit) && tHit < bestT) {
                bestT = tHit;
                outCarverPropIdx = i;
            }
        }
    }
    return hitRef;
}

bool TileViewport::duplicateSelection(TileTypeDef& tile, SelectionModel& selection,
                                      CommandStack& commands, EditorEventBus& bus) {
    if (selection.empty()) return false;
    TileTypeDef before = tile;
    float offset = std::max(0.25f, snapStepMeters(snapMode_));
    std::vector<ObjectRef> newRefs;

    for (const auto& ref : selection.items()) {
        if (ref.kind == ObjectKind::TileBox && ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.customBoxes.size())) {
            TileWallBoxDef copy = tile.customBoxes[ref.subIndex];
            copy.name += "_copy";
            copy.pos.x = snapValue(copy.pos.x + offset, snapMode_);
            tile.customBoxes.push_back(copy);
            int idx = static_cast<int>(tile.customBoxes.size()) - 1;
            newRefs.push_back({ObjectKind::TileBox, static_cast<uint64_t>(idx), idx});
        } else if (ref.kind == ObjectKind::TileProp && ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.props.size())) {
            TilePropSpawnDef copy = tile.props[ref.subIndex];
            copy.useExactPos = true;
            copy.exactPos = snapVec3(propTileLocalPos(tile, copy) + Vec3{offset, 0.0f, 0.0f}, snapMode_);
            tile.props.push_back(copy);
            int idx = static_cast<int>(tile.props.size()) - 1;
            newRefs.push_back({ObjectKind::TileProp, static_cast<uint64_t>(idx), idx});
        } else if (ref.kind == ObjectKind::VariantBox && ref.id < tile.variants.size() &&
                   ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.variants[ref.id].extraBoxes.size())) {
            auto& vec = tile.variants[ref.id].extraBoxes;
            TileWallBoxDef copy = vec[ref.subIndex];
            copy.name += "_copy";
            copy.pos.x = snapValue(copy.pos.x + offset, snapMode_);
            vec.push_back(copy);
            newRefs.push_back({ObjectKind::VariantBox, ref.id, static_cast<int>(vec.size()) - 1});
        } else if (ref.kind == ObjectKind::VariantProp && ref.id < tile.variants.size() &&
                   ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.variants[ref.id].extraProps.size())) {
            auto& vec = tile.variants[ref.id].extraProps;
            TilePropSpawnDef copy = vec[ref.subIndex];
            copy.useExactPos = true;
            copy.exactPos = snapVec3(propTileLocalPos(tile, copy) + Vec3{offset, 0.0f, 0.0f}, snapMode_);
            vec.push_back(copy);
            newRefs.push_back({ObjectKind::VariantProp, ref.id, static_cast<int>(vec.size()) - 1});
        }
    }

    if (newRefs.empty()) return false;
    commands.pushApplied(std::make_unique<SnapshotCommand<TileTypeDef>>(
        "Duplicate Selection", &tile, std::move(before), tile,
        [this, &bus]() { tileMeshDirty_ = true; bus.publish(TileMutatedEvent{true}); }));
    selection.clear();
    for (const auto& r : newRefs) selection.add(r);
    tileMeshDirty_ = true;
    bus.publish(SelectionChangedEvent{selection.active(), selection.size()});
    bus.publish(ToastEvent{ToastKind::Info, "Duplicated " + std::to_string(newRefs.size()) + " object(s)", 1.6f});
    return true;
}

bool TileViewport::deleteSelection(TileTypeDef& tile, SelectionModel& selection,
                                   CommandStack& commands, EditorEventBus& bus) {
    if (selection.empty()) return false;
    TileTypeDef before = tile;

    std::vector<int> boxIdxs, propIdxs, portIdxs;
    std::unordered_map<size_t, std::vector<int>> varBoxIdxs, varPropIdxs;
    for (const auto& ref : selection.items()) {
        if (ref.kind == ObjectKind::TileBox) boxIdxs.push_back(ref.subIndex);
        else if (ref.kind == ObjectKind::TileProp) propIdxs.push_back(ref.subIndex);
        else if (ref.kind == ObjectKind::TilePort) portIdxs.push_back(ref.subIndex);
        else if (ref.kind == ObjectKind::VariantBox) varBoxIdxs[ref.id].push_back(ref.subIndex);
        else if (ref.kind == ObjectKind::VariantProp) varPropIdxs[ref.id].push_back(ref.subIndex);
    }
    auto eraseSortedDesc = [](auto& vec, std::vector<int>& idxs) {
        std::sort(idxs.begin(), idxs.end(), std::greater<int>());
        idxs.erase(std::unique(idxs.begin(), idxs.end()), idxs.end());
        for (int idx : idxs) {
            if (idx >= 0 && idx < static_cast<int>(vec.size())) vec.erase(vec.begin() + idx);
        }
    };
    eraseSortedDesc(tile.customBoxes, boxIdxs);
    eraseSortedDesc(tile.props, propIdxs);
    eraseSortedDesc(tile.ports, portIdxs);
    for (auto& [vi, idxs] : varBoxIdxs) {
        if (vi < tile.variants.size()) eraseSortedDesc(tile.variants[vi].extraBoxes, idxs);
    }
    for (auto& [vi, idxs] : varPropIdxs) {
        if (vi < tile.variants.size()) eraseSortedDesc(tile.variants[vi].extraProps, idxs);
    }

    commands.pushApplied(std::make_unique<SnapshotCommand<TileTypeDef>>(
        "Delete Selection", &tile, std::move(before), tile,
        [this, &bus]() { tileMeshDirty_ = true; bus.publish(TileMutatedEvent{true}); }));
    selection.clear();
    tileMeshDirty_ = true;
    bus.publish(SelectionChangedEvent{selection.active(), selection.size()});
    bus.publish(ToastEvent{ToastKind::Warning, "Deleted selection.", 1.5f});
    return true;
}

bool TileViewport::mirrorSelected(TileTypeDef& tile, SelectionModel& selection, MirrorAxis axis,
                                  CommandStack& commands, EditorEventBus& bus) {
    if (selection.empty()) return false;
    TileTypeDef before = tile;
    int changed = mirrorSelection(tile, selection, axis, true);
    if (changed <= 0) return false;
    const char* axisName = (axis == MirrorAxis::X) ? "Mirror X" : "Mirror Z";
    commands.pushApplied(std::make_unique<SnapshotCommand<TileTypeDef>>(
        axisName, &tile, std::move(before), tile,
        [this, &bus]() { tileMeshDirty_ = true; bus.publish(TileMutatedEvent{true}); }));
    tileMeshDirty_ = true;
    bus.publish(TileMutatedEvent{true});
    bus.publish(ToastEvent{ToastKind::Info, std::string(axisName) + " (" + std::to_string(changed) + " obj)", 1.5f});
    return true;
}

bool TileViewport::dropSelectedToSupport(TileTypeDef& tile, SelectionModel& selection,
                                         CommandStack& commands, EditorEventBus& bus) {
    if (selection.empty()) return false;
    TileTypeDef before = tile;
    int moved = dropSelectionToSupport(tile, selection);
    if (moved <= 0) {
        bus.publish(ToastEvent{ToastKind::Info, "Selection already resting on support.", 1.3f});
        return false;
    }
    commands.pushApplied(std::make_unique<SnapshotCommand<TileTypeDef>>(
        "Drop to Support", &tile, std::move(before), tile,
        [this, &bus]() { tileMeshDirty_ = true; bus.publish(TileMutatedEvent{true}); }));
    tileMeshDirty_ = true;
    bus.publish(TileMutatedEvent{true});
    bus.publish(ToastEvent{ToastKind::Info, "Dropped " + std::to_string(moved) + " object(s) to support.", 1.5f});
    return true;
}

bool TileViewport::alignSelectedToNearestWall(TileTypeDef& tile, SelectionModel& selection,
                                              CommandStack& commands, EditorEventBus& bus) {
    if (selection.empty()) return false;
    TileTypeDef before = tile;
    int moved = alignSelectionToNearestWall(tile, selection);
    if (moved <= 0) return false;
    commands.pushApplied(std::make_unique<SnapshotCommand<TileTypeDef>>(
        "Snap to Nearest Wall", &tile, std::move(before), tile,
        [this, &bus]() { tileMeshDirty_ = true; bus.publish(TileMutatedEvent{true}); }));
    tileMeshDirty_ = true;
    bus.publish(TileMutatedEvent{true});
    bus.publish(ToastEvent{ToastKind::Info, "Snapped " + std::to_string(moved) + " object(s) to nearest wall.", 1.5f});
    return true;
}

bool TileViewport::renderViewportToolbar(TileTypeDef& tile, SelectionModel& selection,
                                         CommandStack& commands, EditorEventBus& bus, PlacePalettePanel& placePalette) {
    bool dirty = false;

    auto modeBtn = [&](const char* lbl, GizmoMode m) {
        bool act = (paintMode_ == PaintToolMode::Off && !placePalette.hasArmedItem() && gizmoMode_ == m);
        if (act) ImGui::PushStyleColor(ImGuiCol_Button, ThemeColors::Accent);
        if (ImGui::SmallButton(lbl)) {
            paintMode_ = PaintToolMode::Off;
            placePalette.clearArmedItem();
            gizmoMode_ = m;
        }
        if (act) ImGui::PopStyleColor();
    };
    modeBtn("Select (Q)", GizmoMode::Select); ImGui::SameLine(0.0f, 3.0f);
    modeBtn("Move (W)", GizmoMode::Translate); ImGui::SameLine(0.0f, 3.0f);
    modeBtn("Rotate (E)", GizmoMode::Rotate); ImGui::SameLine(0.0f, 3.0f);
    modeBtn("Scale (R)", GizmoMode::Scale);

    ImGui::SameLine(0.0f, 8.0f);
    auto paintBtn = [&](const char* lbl, PaintToolMode pm) {
        bool act = (paintMode_ == pm);
        if (act) ImGui::PushStyleColor(ImGuiCol_Button, ThemeColors::PieAmber);
        if (ImGui::SmallButton(lbl)) {
            placePalette.clearArmedItem();
            paintMode_ = (paintMode_ == pm) ? PaintToolMode::Off : pm;
        }
        if (act) ImGui::PopStyleColor();
    };
    paintBtn("Paint Floor (B)", PaintToolMode::Floor); ImGui::SameLine(0.0f, 3.0f);
    paintBtn("Paint Wall", PaintToolMode::Wall);
    if (paintMode_ != PaintToolMode::Off) {
        ImGui::SameLine(0.0f, 6.0f);
        drawMaterialSwatchCombo("##PaintMat", paintBlock_, 115.0f);
    }
    if (!tile.customCells.empty()) {
        ImGui::SameLine(0.0f, 4.0f);
        if (ImGui::SmallButton("Clear Paint")) {
            TileTypeDef before = tile;
            tile.customCells.clear();
            commands.pushApplied(std::make_unique<SnapshotCommand<TileTypeDef>>(
                "Clear Painted Cells", &tile, std::move(before), tile,
                [this, &bus]() { tileMeshDirty_ = true; bus.publish(TileMutatedEvent{true}); }));
            tileMeshDirty_ = true;
            dirty = true;
            bus.publish(ToastEvent{ToastKind::Info, "Cleared painted cells.", 1.6f});
        }
    }

    ImGui::SameLine(0.0f, 8.0f);
    int snapInt = static_cast<int>(snapMode_);
    ImGui::SetNextItemWidth(70.0f);
    if (ImGui::Combo("##Snap3D", &snapInt, "5 cm\0" "25 cm\0" "1.0 m\0Free\0")) {
        snapMode_ = static_cast<GridSnapMode>(snapInt);
    }

    // Active Variant preview + Target Base/Variant toggle
    if (!tile.variants.empty()) {
        previewVariantIdx_ = std::clamp(previewVariantIdx_, 0, static_cast<int>(tile.variants.size()) - 1);
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::SetNextItemWidth(130.0f);
        if (ImGui::BeginCombo("##VarSel", tile.variants[previewVariantIdx_].name.c_str())) {
            for (int vi = 0; vi < static_cast<int>(tile.variants.size()); ++vi) {
                if (ImGui::Selectable(tile.variants[vi].name.c_str(), vi == previewVariantIdx_)) {
                    previewVariantIdx_ = vi;
                    tileMeshDirty_ = true;
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine(0.0f, 3.0f);
        if (editVariantMode_) ImGui::PushStyleColor(ImGuiCol_Button, ThemeColors::PieAmber);
        if (ImGui::SmallButton(editVariantMode_ ? "Target: Variant" : "Target: Base")) {
            editVariantMode_ = !editVariantMode_;
        }
        if (editVariantMode_) ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Choose whether newly placed objects go into the Base Tile (all variants)\nor only into the currently selected Variant.");
        }
    }

    ImGui::SameLine(0.0f, 8.0f);
    if (ImGui::Checkbox("No Ceil", &hideCeiling_)) tileMeshDirty_ = true;
    ImGui::SameLine();
    ImGui::Checkbox("Grid", &showGrid_);
    ImGui::SameLine();
    ImGui::Checkbox("Ports", &showPorts3D_);
    ImGui::SameLine();
    ImGui::Checkbox("Clearance & Scale", &showClearanceAndScale_);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Show 3D port clearance zones (green/red) and a 0.60x1.75m player scale silhouette.");
    }
    ImGui::SameLine();
    ImGui::Checkbox("Wire", &wireframe_);

    ImGui::SameLine(0.0f, 8.0f);
    if (ImGui::SmallButton("Iso")) resetCameraForTile(tile, 0);
    ImGui::SameLine(0.0f, 3.0f);
    if (ImGui::SmallButton("Top")) resetCameraForTile(tile, 1);
    ImGui::SameLine(0.0f, 3.0f);
    if (ImGui::SmallButton("Eye")) resetCameraForTile(tile, 2);

    // Room Brush & Zone Copy/Paste quick bar
    ImGui::SameLine(0.0f, 10.0f);
    bool roomOn = (paintMode_ == PaintToolMode::RoomBrush);
    if (roomOn) ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(22, 163, 74, 235));
    if (ImGui::SmallButton("Room Brush (N)")) {
        placePalette.clearArmedItem();
        pasteGhostMode_ = false;
        paintMode_ = roomOn ? PaintToolMode::Off : PaintToolMode::RoomBrush;
    }
    if (roomOn) ImGui::PopStyleColor();
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Escapists 2 / RimWorld Room Brush: Click-drag on floor to draw a room with walls, floor & doorway.");
    }

    // Quick selection authoring actions (Mirror X/Z, Drop to Support, Wall Snap)
    ImGui::SameLine(0.0f, 8.0f);
    ImGui::BeginDisabled(selection.empty());
    if (ImGui::SmallButton("Mirror X")) {
        dirty |= mirrorSelected(tile, selection, MirrorAxis::X, commands, bus);
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("Mirror selection across room X center (Shift+X)");
    }
    ImGui::SameLine(0.0f, 3.0f);
    if (ImGui::SmallButton("Mirror Z")) {
        dirty |= mirrorSelected(tile, selection, MirrorAxis::Z, commands, bus);
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("Mirror selection across room Z center (Shift+Z)");
    }
    ImGui::SameLine(0.0f, 3.0f);
    if (ImGui::SmallButton("Drop")) {
        dirty |= dropSelectedToSupport(tile, selection, commands, bus);
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("Drop selection onto floor or support beneath (End)");
    }
    ImGui::SameLine(0.0f, 3.0f);
    if (ImGui::SmallButton("Wall Snap")) {
        dirty |= alignSelectedToNearestWall(tile, selection, commands, bus);
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("Snap selection flush to nearest wall facing room center (Shift+W)");
    }
    ImGui::EndDisabled();

    if (roomOn) {
        ImGui::SetNextItemWidth(68.0f);
        ImGui::DragFloat("H##RoomH", &roomBrush_.roomHeight, 0.25f, 2.0f, 8.0f, "%.1fm");
        ImGui::SameLine(0.0f, 6.0f);
        drawMaterialSwatchCombo("##RoomWallMat", roomBrush_.wallBlock, 115.0f);
        ImGui::SameLine(0.0f, 4.0f);
        drawMaterialSwatchCombo("##RoomFloorMat", roomBrush_.floorBlock, 115.0f);
        ImGui::SameLine(0.0f, 6.0f);
        ImGui::Checkbox("Door##RmDoor", &roomBrush_.autoDoorway);
        if (roomBrush_.autoDoorway) {
            ImGui::SameLine(0.0f, 3.0f);
            ImGui::SetNextItemWidth(68.0f);
            ImGui::Combo("##RmDoorSide", &roomBrush_.doorSide, "South\0North\0West\0East\0");
        }
        ImGui::SameLine(0.0f, 6.0f);
        ImGui::Checkbox("Ceil##RmCeil", &roomBrush_.includeCeiling);
    }

    return dirty;
}

bool TileViewport::render(TileTypeDef& tile, const TileSetConfig& cfg,
                          SelectionModel& selection, CommandStack& commands,
                          EditorEventBus& bus, PlacePalettePanel& placePalette,
                          const std::vector<DiagnosticItem>& diagnostics,
                          float dt) {
    bool dirty = false;

    if (lastTileId_ != tile.id) {
        previewVariantIdx_ = 0;
        tileMeshDirty_ = true;
        resetCameraForTile(tile, 0);
    }

    dirty |= renderViewportToolbar(tile, selection, commands, bus, placePalette);
    ImGui::Separator();

    if (tileMeshDirty_) {
        rebuildTileMesh(tile, cfg);
    }
    pulseTime_ += dt;
    camera_.update(dt);

    ImVec2 avail = ImGui::GetContentRegionAvail();
    int vpW = std::max(128, static_cast<int>(avail.x));
    int vpH = std::max(128, static_cast<int>(avail.y));
    fbo_.ensureSize(vpW, vpH);

    float aspect = static_cast<float>(vpW) / static_cast<float>(vpH);
    Mat4 vp = camera_.viewProjMatrix(aspect);

    Vec3 gizmoOrigin{};
    AABB selBounds{};
    bool hasSel = computeSelectionCenterAndBounds(tile, selection, gizmoOrigin, selBounds);
    float gizmoScale = hasSel ? std::clamp(length(gizmoOrigin - camera_.pos) * 0.14f, 0.65f, 3.0f) : 1.0f;

    ImVec2 imgPos = ImGui::GetCursorScreenPos();
    ImGui::Image(static_cast<ImTextureID>(fbo_.colorTexture()),
                 ImVec2(static_cast<float>(vpW), static_cast<float>(vpH)),
                 ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
    ImGui::SetCursorScreenPos(imgPos);
    ImGui::InvisibleButton("##TileViewportCanvas", ImVec2(static_cast<float>(vpW), static_cast<float>(vpH)),
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    bool hovered = ImGui::IsItemHovered();
    ImGuiIO& io = ImGui::GetIO();

    float u = (io.MousePos.x - imgPos.x) / static_cast<float>(vpW);
    float v = (io.MousePos.y - imgPos.y) / static_cast<float>(vpH);
    Vec3 rayO{}, rayD{};
    camera_.screenToWorldRay(u, v, aspect, rayO, rayD);

    cursorWorldPos_ = raycastPlacementSurface(tile, rayO, rayD);

    // Drag-and-drop from PlacePalettePanel OR AssetBrowserPanel
    const PlaceCatalogItem* dragPreviewItem = nullptr;
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("MEGA_PLACE_ITEM", ImGuiDragDropFlags_AcceptBeforeDelivery)) {
            std::string itemId(static_cast<const char*>(payload->Data));
            dragPreviewItem = placePalette.findById(itemId);
            if (payload->IsDelivery() && dragPreviewItem) {
                dirty |= placeCatalogItemAt(tile, *dragPreviewItem, cursorWorldPos_, selection, commands, bus);
            }
        }
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("MEGA_ASSET_PATH")) {
            std::string path(static_cast<const char*>(payload->Data));
            if (path.size() > 4 && path.substr(path.size() - 4) == ".obj") {
                PlaceCatalogItem objItem;
                objItem.name = std::filesystem::path(path).stem().string();
                objItem.kind = PlaceItemKind::ObjModel;
                objItem.propKind = TilePropKind::CustomModel;
                objItem.modelPath = path;
                dirty |= placeCatalogItemAt(tile, objItem, cursorWorldPos_, selection, commands, bus);
            } else if (path.find("blueprint") != std::string::npos && path.size() > 5 && path.substr(path.size() - 5) == ".json") {
                TileTypeDef imported;
                std::string err;
                if (importBlueprintJsonToTile(path, imported, &err)) {
                    TileTypeDef before = tile;
                    tile = imported;
                    commands.pushApplied(std::make_unique<SnapshotCommand<TileTypeDef>>(
                        "Import Blueprint", &tile, std::move(before), tile,
                        [this, &bus]() { tileMeshDirty_ = true; bus.publish(TileMutatedEvent{true}); }));
                    tileMeshDirty_ = true;
                    dirty = true;
                    bus.publish(ToastEvent{ToastKind::Success, "Imported blueprint into active tile.", 2.5f});
                } else {
                    bus.publish(ToastEvent{ToastKind::Error, "Blueprint import failed: " + err, 2.5f});
                }
            }
        }
        ImGui::EndDragDropTarget();
    }

    // Viewport shortcuts when hovered and not typing
    if (hovered && !io.WantTextInput) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            placePalette.clearArmedItem();
            paintMode_ = PaintToolMode::Off;
            pasteGhostMode_ = false;
            roomDragging_ = false;
            marqueeActive_ = false;
        }
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C)) {
            if (clipboard_.copyFromSelection(tile, selection, editVariantMode_, previewVariantIdx_)) {
                bus.publish(ToastEvent{ToastKind::Info,
                    "Copied " + std::to_string(clipboard_.itemCount()) + " object(s). Press Ctrl+V to paste ghost.", 2.0f});
            }
        }
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_V) && !clipboard_.empty()) {
            placePalette.clearArmedItem();
            paintMode_ = PaintToolMode::Off;
            pasteGhostMode_ = true;
            bus.publish(ToastEvent{ToastKind::Info, "Paste Ghost ON: Click to stamp, R to rotate 90 deg, Esc to cancel.", 2.0f});
        }
        if (!io.KeyCtrl) {
            if (!selection.empty() && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
                if (ImGui::IsKeyPressed(ImGuiKey_End)) {
                    dirty |= dropSelectedToSupport(tile, selection, commands, bus);
                }
                if (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_X)) {
                    dirty |= mirrorSelected(tile, selection, MirrorAxis::X, commands, bus);
                }
                if (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z)) {
                    dirty |= mirrorSelected(tile, selection, MirrorAxis::Z, commands, bus);
                }
                if (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_W)) {
                    dirty |= alignSelectedToNearestWall(tile, selection, commands, bus);
                }
            }
            if (ImGui::IsKeyPressed(ImGuiKey_R) && pasteGhostMode_) {
                clipboard_.rotateCW();
            } else if (ImGui::IsKeyPressed(ImGuiKey_R)) {
                paintMode_ = PaintToolMode::Off; placePalette.clearArmedItem(); gizmoMode_ = GizmoMode::Scale;
            }
            if (ImGui::IsKeyPressed(ImGuiKey_Q)) { paintMode_ = PaintToolMode::Off; placePalette.clearArmedItem(); pasteGhostMode_ = false; gizmoMode_ = GizmoMode::Select; }
            if (ImGui::IsKeyPressed(ImGuiKey_W) && !io.KeyShift && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) { paintMode_ = PaintToolMode::Off; placePalette.clearArmedItem(); pasteGhostMode_ = false; gizmoMode_ = GizmoMode::Translate; }
            if (ImGui::IsKeyPressed(ImGuiKey_E) && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) { paintMode_ = PaintToolMode::Off; placePalette.clearArmedItem(); pasteGhostMode_ = false; gizmoMode_ = GizmoMode::Rotate; }
            if (ImGui::IsKeyPressed(ImGuiKey_N)) {
                placePalette.clearArmedItem();
                pasteGhostMode_ = false;
                paintMode_ = (paintMode_ == PaintToolMode::RoomBrush) ? PaintToolMode::Off : PaintToolMode::RoomBrush;
                bus.publish(ToastEvent{ToastKind::Info, paintMode_ == PaintToolMode::RoomBrush ? "Room Brush ON: Drag to build room" : "Room Brush OFF", 1.8f});
            }
            if (ImGui::IsKeyPressed(ImGuiKey_B)) {
                placePalette.clearArmedItem();
                paintMode_ = (paintMode_ == PaintToolMode::Floor) ? PaintToolMode::Off : PaintToolMode::Floor;
                bus.publish(ToastEvent{ToastKind::Info, paintMode_ == PaintToolMode::Floor ? "Paint Floor Brush ON (Shift+Click erases)" : "Paint Brush OFF", 1.8f});
            }
            if (ImGui::IsKeyPressed(ImGuiKey_G)) {
                cycleSnapMode();
                bus.publish(ToastEvent{ToastKind::Info, std::string("Grid Snap: ") + gridSnapLabel(snapMode_), 1.5f});
            }
            if (ImGui::IsKeyPressed(ImGuiKey_F)) {
                if (hasSel) camera_.frameAABB(selBounds, true);
                else camera_.frameAABB({{0.0f, static_cast<float>(tile.baseFloorY), 0.0f},
                                        {static_cast<float>(tile.width), static_cast<float>(tile.baseCeilingY), static_cast<float>(tile.depth)}}, true);
            }
        }
        if (ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
                if (placePalette.hasArmedItem()) placePalette.clearArmedItem();
                if (pasteGhostMode_) pasteGhostMode_ = false;
            }
            camera_.flyLook(io.MouseDelta.x, io.MouseDelta.y);
            float f = (ImGui::IsKeyDown(ImGuiKey_W) ? 1.0f : 0.0f) - (ImGui::IsKeyDown(ImGuiKey_S) ? 1.0f : 0.0f);
            float r = (ImGui::IsKeyDown(ImGuiKey_D) ? 1.0f : 0.0f) - (ImGui::IsKeyDown(ImGuiKey_A) ? 1.0f : 0.0f);
            float uIn = (ImGui::IsKeyDown(ImGuiKey_E) ? 1.0f : 0.0f) - (ImGui::IsKeyDown(ImGuiKey_Q) ? 1.0f : 0.0f);
            camera_.flyMove(f, r, uIn, dt, io.KeyShift ? 2.2f : 1.0f);
        } else if (io.KeyAlt && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            camera_.orbit(io.MouseDelta.x, io.MouseDelta.y);
        } else if (ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
            camera_.pan(io.MouseDelta.x, io.MouseDelta.y);
        }
        if (std::abs(io.MouseWheel) > 1e-4f) {
            camera_.zoom(io.MouseWheel);
        }
    }

    hoveredObj_ = {};
    hoveredCarverPropIdx_ = -1;
    if (!draggingGizmo_) {
        bool normalMode = (paintMode_ == PaintToolMode::Off && !placePalette.hasArmedItem() && hovered && !io.KeyAlt);
        hoveredAxis_ = (normalMode && hasSel)
            ? pickGizmoAxis(rayO, rayD, gizmoOrigin, gizmoMode_, gizmoScale)
            : GizmoAxis::None;
        if (normalMode && hoveredAxis_ == GizmoAxis::None) {
            hoveredObj_ = raycastTileObjects(tile, rayO, rayD, hoveredCarverPropIdx_);
        }
    }

    // 0. Paste Zone Ghost mode (Ctrl+V)
    if (pasteGhostMode_ && hovered && !io.KeyAlt && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        Vec3 anchor{snapValue(cursorWorldPos_.x, snapMode_), 0.0f, snapValue(cursorWorldPos_.z, snapMode_)};
        TileTypeDef before = tile;
        std::vector<ObjectRef> created;
        if (clipboard_.pasteIntoTile(tile, anchor, editVariantMode_, previewVariantIdx_, created)) {
            commands.pushApplied(std::make_unique<SnapshotCommand<TileTypeDef>>(
                "Paste Zone", &tile, std::move(before), tile,
                [this, &bus]() { tileMeshDirty_ = true; bus.publish(TileMutatedEvent{true}); }));
            selection.clear();
            for (const auto& r : created) selection.add(r);
            tileMeshDirty_ = true;
            dirty = true;
            bus.publish(SelectionChangedEvent{selection.active(), selection.size()});
            bus.publish(ToastEvent{ToastKind::Success, "Pasted " + std::to_string(created.size()) + " object(s)", 1.6f});
        }
        if (!io.KeyShift) pasteGhostMode_ = false;
    }
    // 0.5. Escapists 2 / RimWorld Room Brush (drag rectangle on floor -> build walls + floor + door)
    else if (paintMode_ == PaintToolMode::RoomBrush && hovered && !io.KeyAlt) {
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            roomDragging_ = true;
            roomDragStart_ = {snapValue(cursorWorldPos_.x, snapMode_), 0.0f, snapValue(cursorWorldPos_.z, snapMode_)};
            roomDragEnd_ = roomDragStart_;
        }
        if (roomDragging_ && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            roomDragEnd_ = {snapValue(cursorWorldPos_.x, snapMode_), 0.0f, snapValue(cursorWorldPos_.z, snapMode_)};
        }
        if (roomDragging_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            roomDragging_ = false;
            auto parts = buildRoomBrushBoxes(roomDragStart_.x, roomDragStart_.z, roomDragEnd_.x, roomDragEnd_.z,
                                             roomBrush_, "Room_" + std::to_string(tile.customBoxes.size() + 1));
            if (!parts.empty()) {
                TileTypeDef before = tile;
                bool toVariant = editVariantMode_ && !tile.variants.empty();
                int vi = toVariant ? std::clamp(previewVariantIdx_, 0, static_cast<int>(tile.variants.size()) - 1) : 0;
                auto& dst = toVariant ? tile.variants[vi].extraBoxes : tile.customBoxes;
                ObjectKind boxKind = toVariant ? ObjectKind::VariantBox : ObjectKind::TileBox;
                int baseIdx = static_cast<int>(dst.size());
                for (auto& pt : parts) dst.push_back(std::move(pt));
                commands.pushApplied(std::make_unique<SnapshotCommand<TileTypeDef>>(
                    "Room Brush", &tile, std::move(before), tile,
                    [this, &bus]() { tileMeshDirty_ = true; bus.publish(TileMutatedEvent{true}); }));
                selection.clear();
                for (size_t k = 0; k < parts.size(); ++k) {
                    int idx = baseIdx + static_cast<int>(k);
                    selection.add({boxKind, toVariant ? static_cast<uint64_t>(vi) : static_cast<uint64_t>(idx), idx});
                }
                tileMeshDirty_ = true;
                dirty = true;
                bus.publish(SelectionChangedEvent{selection.active(), selection.size()});
                bus.publish(ToastEvent{ToastKind::Success, "Built room (" + std::to_string(parts.size()) + " parts)", 1.8f});
            }
        }
    }
    // 1. Click-to-place armed item from PlacePalettePanel
    else if (placePalette.hasArmedItem() && hovered && !io.KeyAlt && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        dirty |= placeCatalogItemAt(tile, placePalette.armedItem(), cursorWorldPos_, selection, commands, bus);
    }
    // 2. Floor / Wall Voxel Paint Brush
    else if (paintMode_ != PaintToolMode::Off && hovered && !io.KeyAlt) {
        int cellX = static_cast<int>(std::floor(cursorWorldPos_.x));
        int cellZ = static_cast<int>(std::floor(cursorWorldPos_.z));
        bool inTile = (cellX >= 0 && cellX < tile.width && cellZ >= 0 && cellZ < tile.depth);
        bool isFloorBrush = (paintMode_ == PaintToolMode::Floor);

        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && inTile) {
            paintingStroke_ = true;
            paintBeforeSnapshot_ = tile;
        }
        if (paintingStroke_ && ImGui::IsMouseDown(ImGuiMouseButton_Left) && inTile) {
            if (io.KeyShift) {
                auto it = std::remove_if(tile.customCells.begin(), tile.customCells.end(), [&](const TileCellOverride& ov) {
                    return ov.x == cellX && ov.z == cellZ && ov.isFloor == isFloorBrush;
                });
                if (it != tile.customCells.end()) {
                    tile.customCells.erase(it, tile.customCells.end());
                    tileMeshDirty_ = true;
                    dirty = true;
                }
            } else {
                bool updated = false;
                for (auto& ov : tile.customCells) {
                    if (ov.x == cellX && ov.z == cellZ && ov.isFloor == isFloorBrush) {
                        if (ov.block != paintBlock_) {
                            ov.block = paintBlock_;
                            tileMeshDirty_ = true;
                            dirty = true;
                        }
                        updated = true;
                        break;
                    }
                }
                if (!updated) {
                    tile.customCells.push_back({cellX, cellZ, paintBlock_, true, isFloorBrush});
                    tileMeshDirty_ = true;
                    dirty = true;
                }
            }
        }
        if (paintingStroke_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            paintingStroke_ = false;
            commands.pushApplied(std::make_unique<SnapshotCommand<TileTypeDef>>(
                isFloorBrush ? "Paint Floor Cells" : "Paint Wall Cells",
                &tile, paintBeforeSnapshot_, tile,
                [this, &bus]() { tileMeshDirty_ = true; bus.publish(TileMutatedEvent{true}); }));
        }
    }
    // 3. Object Selection & Gizmo / Deadzone-Protected Direct Drag
    else if (hovered && !io.KeyAlt && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        if (hasSel && hoveredAxis_ != GizmoAxis::None) {
            draggingGizmo_ = true;
            activeAxis_ = hoveredAxis_;
            dragStartRayOrigin_ = rayO;
            dragStartRayDir_ = rayD;
            dragGizmoOrigin_ = gizmoOrigin;
            dragBeforeSnapshot_ = tile;
            dragDeltaText_.clear();
        } else if (hoveredObj_.valid()) {
            bool alreadySelected = selection.isSelected(hoveredObj_);
            if (io.KeyCtrl) {
                selection.toggle(hoveredObj_);
            } else if (!alreadySelected) {
                selection.selectSingle(hoveredObj_);
            }
            bus.publish(SelectionChangedEvent{selection.active(), selection.size()});

            // Arm deadzone direct XZ drag (5 px threshold prevents accidental nudges on click)
            if (!io.KeyCtrl && gizmoMode_ == GizmoMode::Translate && hoveredObj_.kind != ObjectKind::TilePort) {
                computeSelectionCenterAndBounds(tile, selection, gizmoOrigin, selBounds);
                pendingDirectDrag_ = true;
                pendingDragMouseX_ = io.MousePos.x;
                pendingDragMouseY_ = io.MousePos.y;
                dragStartRayOrigin_ = rayO;
                dragStartRayDir_ = rayD;
                dragGizmoOrigin_ = gizmoOrigin;
                dragBeforeSnapshot_ = tile;
            }
        } else if (hoveredCarverPropIdx_ >= 0) {
            dirty |= extractCarverPropToBox(tile, hoveredCarverPropIdx_, selection, commands, bus);
        } else if (!io.KeyCtrl) {
            selection.clear();
            bus.publish(SelectionChangedEvent{selection.active(), selection.size()});
        }
    }

    // Activate direct drag once mouse moves > 5 pixels
    if (pendingDirectDrag_) {
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            pendingDirectDrag_ = false;
        } else {
            float dx = io.MousePos.x - pendingDragMouseX_;
            float dy = io.MousePos.y - pendingDragMouseY_;
            if (dx * dx + dy * dy >= 25.0f) {
                pendingDirectDrag_ = false;
                draggingGizmo_ = true;
                activeAxis_ = GizmoAxis::XZ;
                dragDeltaText_.clear();
            }
        }
    }

    if (draggingGizmo_) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            GridSnapMode effSnap = io.KeyCtrl ? GridSnapMode::Free : snapMode_;
            tile = dragBeforeSnapshot_;

            auto resolveBox = [&](const ObjectRef& ref) -> TileWallBoxDef* {
                if (ref.kind == ObjectKind::TileBox && ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.customBoxes.size()))
                    return &tile.customBoxes[ref.subIndex];
                if (ref.kind == ObjectKind::VariantBox && ref.id < tile.variants.size() &&
                    ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.variants[ref.id].extraBoxes.size()))
                    return &tile.variants[ref.id].extraBoxes[ref.subIndex];
                return nullptr;
            };
            auto resolveProp = [&](const ObjectRef& ref) -> TilePropSpawnDef* {
                if (ref.kind == ObjectKind::TileProp && ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.props.size()))
                    return &tile.props[ref.subIndex];
                if (ref.kind == ObjectKind::VariantProp && ref.id < tile.variants.size() &&
                    ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.variants[ref.id].extraProps.size()))
                    return &tile.variants[ref.id].extraProps[ref.subIndex];
                return nullptr;
            };

            if (gizmoMode_ == GizmoMode::Translate) {
                Vec3 delta = computeAxisTranslateDelta(dragStartRayOrigin_, dragStartRayDir_, rayO, rayD, dragGizmoOrigin_, activeAxis_);
                delta = snapVec3(delta, effSnap);
                if (lengthSq(delta) > 1e-6f) {
                    char buf[64];
                    std::snprintf(buf, sizeof(buf), "Move (%+.2f, %+.2f, %+.2f) m", delta.x, delta.y, delta.z);
                    dragDeltaText_ = buf;
                    for (const auto& ref : selection.items()) {
                        if (auto* bx = resolveBox(ref)) {
                            bx->pos = snapVec3(bx->pos + delta, effSnap);
                        } else if (auto* pr = resolveProp(ref)) {
                            pr->useExactPos = true;
                            pr->exactPos = snapVec3(propTileLocalPos(dragBeforeSnapshot_, *pr) + delta, effSnap);
                        }
                    }
                    tileMeshDirty_ = true;
                    dirty = true;
                }
            } else if (gizmoMode_ == GizmoMode::Rotate) {
                float deg = computeAxisRotateDeltaDeg(dragStartRayOrigin_, dragStartRayDir_, rayO, rayD, dragGizmoOrigin_, activeAxis_);
                if (!io.KeyCtrl) deg = snapAngleDeg(deg, 15.0f);
                char buf[48];
                std::snprintf(buf, sizeof(buf), "Rotate %+.1f deg", deg);
                dragDeltaText_ = buf;
                Vec3 pivotLocal{dragGizmoOrigin_.x, 0.0f, dragGizmoOrigin_.z};
                for (const auto& ref : selection.items()) {
                    if (auto* pr = resolveProp(ref)) {
                        pr->yawDeg += deg;
                        if (selection.size() > 1) {
                            Vec3 lp = propTileLocalPos(dragBeforeSnapshot_, *pr);
                            pr->useExactPos = true;
                            pr->exactPos = rotateXZAround(lp, pivotLocal, deg);
                        }
                    } else if (auto* bx = resolveBox(ref)) {
                        bx->yawDeg += deg;
                        if (selection.size() > 1) {
                            Vec3 c = bx->pos + bx->size * 0.5f;
                            Vec3 rc = rotateXZAround(c, pivotLocal, deg);
                            bx->pos.x = rc.x - bx->size.x * 0.5f;
                            bx->pos.z = rc.z - bx->size.z * 0.5f;
                        }
                    }
                }
                tileMeshDirty_ = true;
                dirty = true;
            } else if (gizmoMode_ == GizmoMode::Scale) {
                Vec3 delta = computeAxisTranslateDelta(dragStartRayOrigin_, dragStartRayDir_, rayO, rayD, dragGizmoOrigin_, activeAxis_);
                delta = snapVec3(delta, effSnap);
                char buf[64];
                std::snprintf(buf, sizeof(buf), "Scale (%+.2f, %+.2f, %+.2f) m", delta.x, delta.y, delta.z);
                dragDeltaText_ = buf;
                for (const auto& ref : selection.items()) {
                    if (auto* bx = resolveBox(ref)) {
                        bx->size.x = std::max(0.05f, snapValue(bx->size.x + delta.x, effSnap));
                        bx->size.y = std::max(0.05f, snapValue(bx->size.y + delta.y, effSnap));
                        bx->size.z = std::max(0.05f, snapValue(bx->size.z + delta.z, effSnap));
                    } else if (auto* pr = resolveProp(ref)) {
                        pr->scale.x = std::clamp(pr->scale.x + delta.x, 0.1f, 8.0f);
                        pr->scale.y = std::clamp(pr->scale.y + delta.y, 0.1f, 8.0f);
                        pr->scale.z = std::clamp(pr->scale.z + delta.z, 0.1f, 8.0f);
                    }
                }
                tileMeshDirty_ = true;
                dirty = true;
            }
        } else {
            if (!dragDeltaText_.empty()) {
                const char* cmdName = (gizmoMode_ == GizmoMode::Rotate) ? "Rotate Selection"
                                    : (gizmoMode_ == GizmoMode::Scale)  ? "Scale Selection"
                                                                        : "Move Selection";
                commands.pushApplied(std::make_unique<SnapshotCommand<TileTypeDef>>(
                    cmdName, &tile, dragBeforeSnapshot_, tile,
                    [this, &bus]() { tileMeshDirty_ = true; bus.publish(TileMutatedEvent{true}); }));
            }
            draggingGizmo_ = false;
            activeAxis_ = GizmoAxis::None;
            dragDeltaText_.clear();
        }
    }

    hasSel = computeSelectionCenterAndBounds(tile, selection, gizmoOrigin, selBounds);
    gizmoScale = hasSel ? std::clamp(length(gizmoOrigin - camera_.pos) * 0.14f, 0.65f, 3.0f) : 1.0f;

    // Render 3D scene into FBO
    fbo_.bind();
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glClearColor(0.08f, 0.09f, 0.11f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    if (wireframe_) glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    meshShader_.use();
    meshShader_.setMat4("uViewProj", vp);
    meshShader_.setInt("uAtlas", 0);
    meshShader_.setFloat("uAlpha", 1.0f);
    atlas_.bind(0);
    mesher_.render();
    renderObjModels(tile, vp);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    meshShader_.use();
    meshShader_.setFloat("uAlpha", 0.42f);
    atlas_.bind(0);
    mesher_.renderTranslucent();
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    if (wireframe_) glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    // Build batched 3D debug overlays
    debugDraw_.clear();
    float fy = static_cast<float>(tile.baseFloorY);
    if (showGrid_) {
        float step = (snapMode_ == GridSnapMode::Snap1m) ? 1.0f : 0.25f;
        debugDraw_.gridXZ(0.0f, static_cast<float>(tile.width), 0.0f, static_cast<float>(tile.depth),
                          fy + 0.01f, step, {0.20f, 0.23f, 0.28f}, {0.34f, 0.42f, 0.54f}, (snapMode_ == GridSnapMode::Snap1m) ? 2 : 4);
    }
    if (showPorts3D_) {
        for (const auto& p : tile.ports) {
            debugDraw_.aabb(portWorldAABB(tile, p), p.required ? Vec3{0.96f, 0.68f, 0.16f} : Vec3{0.25f, 0.85f, 0.96f}, false);
        }
    }
    if (showClearanceAndScale_) {
        int activeVar = tile.variants.empty() ? -1 : previewVariantIdx_;
        auto zones = computePortClearanceZones(tile, activeVar);
        for (const auto& z : zones) {
            Vec3 col = z.blocked ? Vec3{0.96f, 0.22f, 0.22f} : Vec3{0.20f, 0.92f, 0.45f};
            debugDraw_.aabb(z.worldBounds, col, z.blocked);
            if (z.blocked) {
                float yMid = z.worldBounds.min.y + 0.04f;
                debugDraw_.line({z.worldBounds.min.x, yMid, z.worldBounds.min.z},
                                {z.worldBounds.max.x, yMid, z.worldBounds.max.z}, col, true);
                debugDraw_.line({z.worldBounds.max.x, yMid, z.worldBounds.min.z},
                                {z.worldBounds.min.x, yMid, z.worldBounds.max.z}, col, true);
            }
        }

        // Player scale silhouette (0.60m wide x 1.75m tall) at room center for spatial reference
        float px = static_cast<float>(tile.width) * 0.5f;
        float pz = static_cast<float>(tile.depth) * 0.5f;
        Vec3 boxCol{0.35f, 0.82f, 1.0f};
        Vec3 figCol{0.95f, 0.96f, 0.98f};
        debugDraw_.aabb({{px - 0.30f, fy, pz - 0.30f}, {px + 0.30f, fy + 1.75f, pz + 0.30f}}, boxCol, false);
        // Legs (0.0 .. 0.85 m)
        debugDraw_.line({px - 0.12f, fy, pz}, {px - 0.10f, fy + 0.85f, pz}, figCol, false);
        debugDraw_.line({px + 0.12f, fy, pz}, {px + 0.10f, fy + 0.85f, pz}, figCol, false);
        // Torso box (0.44 x 0.58 x 0.22 m)
        debugDraw_.aabb({{px - 0.22f, fy + 0.85f, pz - 0.11f}, {px + 0.22f, fy + 1.43f, pz + 0.11f}}, figCol, false);
        // Head sphere (top at 1.75 m, radius 0.14 m)
        debugDraw_.sphere({px, fy + 1.61f, pz}, 0.14f, figCol, 14, false);
        // Eye-level cross at 1.62 m
        debugDraw_.line({px - 0.24f, fy + 1.62f, pz}, {px + 0.24f, fy + 1.62f, pz}, boxCol, false);
    }

    for (const auto& diag : diagnostics) {
        if (!diag.hasFocusBounds) continue;
        if (diag.severity == DiagnosticSeverity::Error) {
            debugDraw_.aabb(diag.focusBounds, {0.95f, 0.25f, 0.25f}, true);
        } else if (diag.severity == DiagnosticSeverity::Warning) {
            debugDraw_.aabb(diag.focusBounds, {0.96f, 0.65f, 0.12f}, false);
        }
    }

    auto drawRefAABB = [&](const ObjectRef& ref, const Vec3& col) {
        if (ref.kind == ObjectKind::TileBox && ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.customBoxes.size())) {
            debugDraw_.aabb(boxWorldAABB(tile, tile.customBoxes[ref.subIndex]), col, true);
        } else if (ref.kind == ObjectKind::TileProp && ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.props.size())) {
            debugDraw_.aabb(propWorldAABB(tile, tile.props[ref.subIndex]), col, true);
        } else if (ref.kind == ObjectKind::TilePort && ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.ports.size())) {
            debugDraw_.aabb(portWorldAABB(tile, tile.ports[ref.subIndex]), col, true);
        } else if (ref.kind == ObjectKind::VariantBox && ref.id < tile.variants.size() &&
                   ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.variants[ref.id].extraBoxes.size())) {
            debugDraw_.aabb(boxWorldAABB(tile, tile.variants[ref.id].extraBoxes[ref.subIndex]), col, true);
        } else if (ref.kind == ObjectKind::VariantProp && ref.id < tile.variants.size() &&
                   ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.variants[ref.id].extraProps.size())) {
            debugDraw_.aabb(propWorldAABB(tile, tile.variants[ref.id].extraProps[ref.subIndex]), col, true);
        }
    };

    if (hoveredObj_.valid() && !selection.isSelected(hoveredObj_)) {
        drawRefAABB(hoveredObj_, {0.40f, 0.88f, 1.0f});
    } else if (hoveredCarverPropIdx_ >= 0 && hoveredCarverPropIdx_ < static_cast<int>(carverProps_.size())) {
        debugDraw_.aabb(carverProps_[hoveredCarverPropIdx_].bounds, {0.96f, 0.72f, 0.24f}, true);
    }

    float pulse = 0.78f + 0.22f * std::sin(pulseTime_ * 6.0f);
    for (const auto& ref : selection.items()) {
        Vec3 col = (ref.kind == ObjectKind::TileProp || ref.kind == ObjectKind::VariantProp)
            ? Vec3{0.25f * pulse, 1.0f * pulse, 0.55f * pulse}
            : Vec3{1.0f * pulse, 0.88f * pulse, 0.18f * pulse};
        drawRefAABB(ref, col);
        // Double outer halo for unmistakable visual selection feedback
        AABB bb{};
        bool gotBb = false;
        if (ref.kind == ObjectKind::TileBox && ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.customBoxes.size())) {
            bb = boxWorldAABB(tile, tile.customBoxes[ref.subIndex]); gotBb = true;
        } else if (ref.kind == ObjectKind::TileProp && ref.subIndex >= 0 && ref.subIndex < static_cast<int>(tile.props.size())) {
            bb = propWorldAABB(tile, tile.props[ref.subIndex]); gotBb = true;
        }
        if (gotBb) {
            AABB halo{{bb.min.x - 0.04f, bb.min.y - 0.04f, bb.min.z - 0.04f},
                      {bb.max.x + 0.04f, bb.max.y + 0.04f, bb.max.z + 0.04f}};
            debugDraw_.aabb(halo, {0.25f, 0.92f, 1.0f}, true);
        }
    }
    if (hasSel && paintMode_ == PaintToolMode::Off && !placePalette.hasArmedItem() && !pasteGhostMode_) {
        debugDraw_.gizmo(gizmoOrigin, gizmoMode_, gizmoScale, hoveredAxis_, activeAxis_);
    }

    // Live 3D Ghost Silhouette for Zone Paste (Ctrl+V)
    if (pasteGhostMode_ && hovered && !clipboard_.empty()) {
        Vec3 anchor{snapValue(cursorWorldPos_.x, snapMode_), 0.0f, snapValue(cursorWorldPos_.z, snapMode_)};
        for (const auto& gb : clipboard_.previewAABBs(anchor, fy)) {
            debugDraw_.aabb(gb, {0.22f, 0.95f, 1.0f}, true);
        }
    }

    // Live 3D Ghost Silhouette for Room Brush drag
    if (roomDragging_) {
        auto previewParts = buildRoomBrushBoxes(roomDragStart_.x, roomDragStart_.z, roomDragEnd_.x, roomDragEnd_.z,
                                                roomBrush_, "Preview");
        for (const auto& pp : previewParts) {
            debugDraw_.aabb(boxWorldAABB(tile, pp), {0.22f, 0.96f, 0.58f}, true);
        }
    }

    const PlaceCatalogItem* ghostItem = dragPreviewItem ? dragPreviewItem
                                      : (placePalette.hasArmedItem() && hovered ? &placePalette.armedItem() : nullptr);
    if (ghostItem) {
        auto snapCellCenter = [&](float v) {
            if (snapMode_ == GridSnapMode::Snap1m) return std::floor(v) + 0.5f;
            return snapValue(v, snapMode_);
        };
        float gx = snapCellCenter(std::clamp(cursorWorldPos_.x, 0.2f, std::max(0.2f, static_cast<float>(tile.width) - 0.2f)));
        float gy = fy + snapValue(std::max(0.0f, cursorWorldPos_.y - fy), GridSnapMode::Snap5cm);
        float gz = snapCellCenter(std::clamp(cursorWorldPos_.z, 0.2f, std::max(0.2f, static_cast<float>(tile.depth) - 0.2f)));
        if (ghostItem->kind == PlaceItemKind::PrefabAssembly) {
            float ox = snapValue(gx - ghostItem->boxSize.x * 0.5f, snapMode_);
            float oz = snapValue(gz - ghostItem->boxSize.z * 0.5f, snapMode_);
            for (const auto& part : buildPrimitivePrefabBoxes(ghostItem->id, {ox, gy - fy, oz}, "Ghost")) {
                debugDraw_.aabb(boxWorldAABB(tile, part), {0.28f, 0.92f, 0.98f}, true);
            }
        } else {
            Vec3 hs = ghostItem->boxSize * 0.5f;
            AABB ghostBox{{gx - hs.x, gy, gz - hs.z}, {gx + hs.x, gy + ghostItem->boxSize.y, gz + hs.z}};
            debugDraw_.aabb(ghostBox, {0.28f, 0.92f, 0.98f}, true);
        }
    }

    if (paintMode_ != PaintToolMode::Off && hovered) {
        int cxCell = static_cast<int>(std::floor(cursorWorldPos_.x));
        int czCell = static_cast<int>(std::floor(cursorWorldPos_.z));
        if (cxCell >= 0 && cxCell < tile.width && czCell >= 0 && czCell < tile.depth) {
            float y0 = (paintMode_ == PaintToolMode::Floor) ? (fy - 0.05f) : fy;
            float y1 = (paintMode_ == PaintToolMode::Floor) ? (fy + 0.08f) : static_cast<float>(tile.baseCeilingY);
            debugDraw_.aabb({{static_cast<float>(cxCell), y0, static_cast<float>(czCell)},
                             {static_cast<float>(cxCell + 1), y1, static_cast<float>(czCell + 1)}},
                            io.KeyShift ? Vec3{0.95f, 0.30f, 0.30f} : Vec3{0.25f, 0.88f, 0.98f}, true);
        }
    }

    debugDraw_.flush(vp);
    fbo_.unbind();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    char hud[192];
    if (pasteGhostMode_) {
        std::snprintf(hud, sizeof(hud), "PASTE GHOST (%zu items) | LMB Stamp | Shift+LMB Multi-Stamp | R Rotate 90 | Esc Cancel",
                      clipboard_.itemCount());
    } else if (paintMode_ == PaintToolMode::RoomBrush) {
        if (roomDragging_) {
            float rw = std::abs(roomDragEnd_.x - roomDragStart_.x);
            float rd = std::abs(roomDragEnd_.z - roomDragStart_.z);
            std::snprintf(hud, sizeof(hud), "ROOM BRUSH: %.1f x %.1f x %.1f m | Release LMB to Build",
                          rw, rd, roomBrush_.roomHeight);
        } else {
            std::snprintf(hud, sizeof(hud), "ROOM BRUSH (H=%.1fm) | Click-Drag on Floor to Build Room | Esc Exit",
                          roomBrush_.roomHeight);
        }
    } else if (placePalette.hasArmedItem()) {
        std::snprintf(hud, sizeof(hud), "PLACING (%s): %s | LMB Stamp (Stacks on Surfaces) | RMB/Esc Cancel",
                      editVariantMode_ ? "Variant" : "Base", placePalette.armedItem().name.c_str());
    } else if (paintMode_ != PaintToolMode::Off) {
        std::snprintf(hud, sizeof(hud), "PAINT %s: %s | LMB Paint | Shift+LMB Erase | Esc Exit",
                      paintMode_ == PaintToolMode::Floor ? "FLOOR" : "WALL", blockTypeName(paintBlock_));
    } else {
        std::snprintf(hud, sizeof(hud), "Snap: %s | Ctrl+C/V Copy-Paste Ghost | N Room Brush | RMB+WASD Fly | F Frame",
                      gridSnapLabel(snapMode_));
    }
    dl->AddRectFilled(ImVec2(imgPos.x + 8.0f, imgPos.y + 8.0f),
                      ImVec2(imgPos.x + 8.0f + ImGui::CalcTextSize(hud).x + 14.0f, imgPos.y + 30.0f),
                      IM_COL32(18, 20, 26, 215), 4.0f);
    dl->AddText(ImVec2(imgPos.x + 15.0f, imgPos.y + 12.0f), IM_COL32(215, 224, 238, 245), hud);

    // Prominent Selection Summary Badge (top-right of viewport) so user ALWAYS sees what is selected
    if (hasSel) {
        Vec3 ssz = selBounds.max - selBounds.min;
        char selHud[128];
        std::snprintf(selHud, sizeof(selHud), "SELECTED: %zu obj (%.1f x %.1f x %.1f m)",
                      selection.size(), ssz.x, ssz.y, ssz.z);
        ImVec2 tw = ImGui::CalcTextSize(selHud);
        float rx = imgPos.x + static_cast<float>(vpW) - tw.x - 24.0f;
        dl->AddRectFilled(ImVec2(rx, imgPos.y + 8.0f),
                          ImVec2(rx + tw.x + 16.0f, imgPos.y + 30.0f),
                          IM_COL32(28, 78, 128, 225), 4.0f);
        dl->AddRect(ImVec2(rx, imgPos.y + 8.0f),
                    ImVec2(rx + tw.x + 16.0f, imgPos.y + 30.0f),
                    IM_COL32(95, 210, 255, 240), 4.0f, 0, 1.4f);
        dl->AddText(ImVec2(rx + 8.0f, imgPos.y + 12.0f), IM_COL32(245, 250, 255, 255), selHud);
    }

    if (hovered && hoveredCarverPropIdx_ >= 0 && !draggingGizmo_) {
        ImGui::SetTooltip("Carver Furniture (%s)\nClick to extract to Editable 3D Box",
                          blockTypeName(carverProps_[hoveredCarverPropIdx_].material));
    }

    if (!dragDeltaText_.empty()) {
        ImVec2 sz = ImGui::CalcTextSize(dragDeltaText_.c_str());
        ImVec2 p(imgPos.x + 12.0f, imgPos.y + 38.0f);
        dl->AddRectFilled(p, ImVec2(p.x + sz.x + 14.0f, p.y + sz.y + 8.0f), IM_COL32(245, 158, 11, 225), 4.0f);
        dl->AddText(ImVec2(p.x + 7.0f, p.y + 4.0f), IM_COL32(15, 17, 22, 255), dragDeltaText_.c_str());
    }

    return dirty;
}

} // namespace mega::editor
