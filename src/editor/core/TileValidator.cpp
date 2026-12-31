#include "editor/core/TileValidator.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace mega::editor {

namespace {

bool isAligned5cm(float v) {
    float q = std::round(v / 0.05f) * 0.05f;
    return std::abs(v - q) <= 0.002f;
}

AABB computeBoxAABB(const TileTypeDef& tile, const TileWallBoxDef& b) {
    Vec3 mn{b.pos.x, static_cast<float>(tile.baseFloorY) + b.pos.y, b.pos.z};
    Vec3 mx{mn.x + std::max(0.05f, b.size.x),
            mn.y + std::max(0.05f, b.size.y),
            mn.z + std::max(0.05f, b.size.z)};
    return {mn, mx};
}

AABB computePortAABB(const TileTypeDef& tile, const TilePort& p) {
    float fy = static_cast<float>(tile.baseFloorY + p.localY);
    float h = std::max(1.0f, static_cast<float>(p.height));
    float w = std::max(1.0f, static_cast<float>(p.width));
    switch (p.side) {
        case PortSide::North:
            return {{static_cast<float>(p.offsetAlong), fy, -0.15f},
                    {static_cast<float>(p.offsetAlong) + w, fy + h, 0.25f}};
        case PortSide::South:
            return {{static_cast<float>(p.offsetAlong), fy, static_cast<float>(tile.depth) - 0.25f},
                    {static_cast<float>(p.offsetAlong) + w, fy + h, static_cast<float>(tile.depth) + 0.15f}};
        case PortSide::West:
            return {{-0.15f, fy, static_cast<float>(p.offsetAlong)},
                    {0.25f, fy + h, static_cast<float>(p.offsetAlong) + w}};
        case PortSide::East:
            return {{static_cast<float>(tile.width) - 0.25f, fy, static_cast<float>(p.offsetAlong)},
                    {static_cast<float>(tile.width) + 0.15f, fy + h, static_cast<float>(p.offsetAlong) + w}};
        case PortSide::Up:
            return {{static_cast<float>(p.offsetAlong), static_cast<float>(tile.baseCeilingY) - 0.2f, static_cast<float>(p.offsetDepth)},
                    {static_cast<float>(p.offsetAlong) + w, static_cast<float>(tile.baseCeilingY) + 0.2f, static_cast<float>(p.offsetDepth) + w}};
        case PortSide::Down:
            return {{static_cast<float>(p.offsetAlong), static_cast<float>(tile.baseFloorY) - 0.2f, static_cast<float>(p.offsetDepth)},
                    {static_cast<float>(p.offsetAlong) + w, static_cast<float>(tile.baseFloorY) + 0.2f, static_cast<float>(p.offsetDepth) + w}};
    }
    return {};
}

bool aabbOverlaps(const AABB& a, const AABB& b) {
    return a.min.x < b.max.x && a.max.x > b.min.x &&
           a.min.y < b.max.y && a.max.y > b.min.y &&
           a.min.z < b.max.z && a.max.z > b.min.z;
}

float extractNumber(const std::string& src, const std::string& key, float fallback) {
    std::string needle = "\"" + key + "\"";
    size_t p = src.find(needle);
    if (p == std::string::npos) return fallback;
    p = src.find(':', p + needle.size());
    if (p == std::string::npos) return fallback;
    size_t i = p + 1;
    while (i < src.size() && (src[i] == ' ' || src[i] == '\t' || src[i] == '\n' || src[i] == '\r')) ++i;
    char* endPtr = nullptr;
    float val = std::strtof(src.c_str() + i, &endPtr);
    return (endPtr && endPtr != src.c_str() + i) ? val : fallback;
}

std::string extractString(const std::string& src, const std::string& key, const std::string& fallback) {
    std::string needle = "\"" + key + "\"";
    size_t p = src.find(needle);
    if (p == std::string::npos) return fallback;
    p = src.find(':', p + needle.size());
    if (p == std::string::npos) return fallback;
    size_t q1 = src.find('"', p + 1);
    if (q1 == std::string::npos) return fallback;
    size_t q2 = src.find('"', q1 + 1);
    if (q2 == std::string::npos) return fallback;
    return src.substr(q1 + 1, q2 - q1 - 1);
}

} // namespace

std::vector<DiagnosticItem> validateTileArchitecture(const TileTypeDef& tile) {
    std::vector<DiagnosticItem> diags;
    int roomH = tile.baseCeilingY - tile.baseFloorY;
    AABB tileBounds{{0.0f, static_cast<float>(tile.baseFloorY), 0.0f},
                    {static_cast<float>(tile.width), static_cast<float>(tile.baseCeilingY), static_cast<float>(tile.depth)}};

    if (roomH < 2) {
        diags.push_back({DiagnosticSeverity::Error, "L1-HEADROOM",
                         "Tile '" + tile.id + "' ceiling height (" + std::to_string(roomH) + " m) < 2.0 m player headroom",
                         {}, tileBounds, true});
    }

    bool hasLight = false;
    for (const auto& pr : tile.props) {
        if (pr.kind == TilePropKind::Lamp) { hasLight = true; break; }
    }

    // Validate custom 3D boxes
    for (size_t i = 0; i < tile.customBoxes.size(); ++i) {
        const auto& bx = tile.customBoxes[i];
        ObjectRef ref{ObjectKind::TileBox, static_cast<uint64_t>(i), static_cast<int>(i)};
        AABB bb = computeBoxAABB(tile, bx);
        if (bx.emissive) hasLight = true;

        if (bx.size.x < 0.05f || bx.size.y < 0.05f || bx.size.z < 0.05f) {
            diags.push_back({DiagnosticSeverity::Error, "L0-SIZE",
                             "Box '" + bx.name + "' has dimension < 0.05 m",
                             ref, bb, true});
        }
        if (!isAligned5cm(bx.pos.x) || !isAligned5cm(bx.pos.y) || !isAligned5cm(bx.pos.z) ||
            !isAligned5cm(bx.size.x) || !isAligned5cm(bx.size.y) || !isAligned5cm(bx.size.z)) {
            diags.push_back({DiagnosticSeverity::Warning, "L0-SNAP",
                             "Box '" + bx.name + "' is not aligned to 0.05 m (5 cm) grid",
                             ref, bb, true});
        }
        if (bx.pos.x < -0.01f || bx.pos.z < -0.01f ||
            bx.pos.x + bx.size.x > static_cast<float>(tile.width) + 0.01f ||
            bx.pos.z + bx.size.z > static_cast<float>(tile.depth) + 0.01f) {
            diags.push_back({DiagnosticSeverity::Warning, "L0-BOUNDS",
                             "Box '" + bx.name + "' extends outside tile footprint",
                             ref, bb, true});
        }
    }

    // Validate ports: headroom, width, and blockage by solid boxes
    for (size_t i = 0; i < tile.ports.size(); ++i) {
        const auto& p = tile.ports[i];
        ObjectRef ref{ObjectKind::TilePort, static_cast<uint64_t>(i), static_cast<int>(i)};
        AABB pb = computePortAABB(tile, p);

        if (p.side != PortSide::Up && p.side != PortSide::Down) {
            if (p.height < 2) {
                diags.push_back({DiagnosticSeverity::Error, "L1-PORT-H",
                                 "Port #" + std::to_string(i) + " height (" + std::to_string(p.height) + " m) < 2.0 m",
                                 ref, pb, true});
            }
            if (p.width < 1) {
                diags.push_back({DiagnosticSeverity::Error, "L1-PORT-W",
                                 "Port #" + std::to_string(i) + " width < 1 m",
                                 ref, pb, true});
            }
        }

        for (size_t bi = 0; bi < tile.customBoxes.size(); ++bi) {
            const auto& bx = tile.customBoxes[bi];
            if (!bx.collidable || bx.kind == TileBoxKind::Cutout) continue;
            if (aabbOverlaps(pb, computeBoxAABB(tile, bx))) {
                diags.push_back({DiagnosticSeverity::Error, "L2-PORT-BLOCK",
                                 "Port #" + std::to_string(i) + " is blocked by box '" + bx.name + "'",
                                 ref, pb, true});
                break;
            }
        }
    }

    // Validate exact-placed props 5cm snap
    for (size_t i = 0; i < tile.props.size(); ++i) {
        const auto& pr = tile.props[i];
        if (!pr.useExactPos) continue;
        if (!isAligned5cm(pr.exactPos.x) || !isAligned5cm(pr.exactPos.y) || !isAligned5cm(pr.exactPos.z)) {
            Vec3 p{pr.exactPos.x, static_cast<float>(tile.baseFloorY) + pr.exactPos.y, pr.exactPos.z};
            AABB bb{{p.x - 0.3f, p.y, p.z - 0.3f}, {p.x + 0.3f, p.y + 0.8f, p.z + 0.3f}};
            diags.push_back({DiagnosticSeverity::Warning, "L0-PROP-SNAP",
                             "Prop #" + std::to_string(i) + " exact position is off the 0.05 m grid",
                             ObjectRef{ObjectKind::TileProp, static_cast<uint64_t>(i), static_cast<int>(i)},
                             bb, true});
        }
    }

    if (!hasLight && tile.category != TileCategory::Shaft) {
        diags.push_back({DiagnosticSeverity::Info, "L4-LIGHT",
                         "Tile '" + tile.id + "' has no Lamp prop or emissive box (relying on ambient)",
                         {}, tileBounds, true});
    }

    return diags;
}

std::vector<DiagnosticItem> validateTileSetDiagnostics(const TileSetConfig& cfg) {
    std::vector<DiagnosticItem> out;
    for (const auto& err : validateTileSetConfig(cfg)) {
        out.push_back({DiagnosticSeverity::Error, "TILESET", err, {}, {}, false});
    }
    return out;
}

bool importBlueprintJsonToTile(const std::string& jsonPath, TileTypeDef& outTile, std::string* err) {
    std::ifstream f(jsonPath);
    if (!f.is_open()) {
        if (err) *err = "Cannot open blueprint file: " + jsonPath;
        return false;
    }
    std::ostringstream ss;
    ss << f.rdbuf();
    std::string txt = ss.str();
    if (txt.empty()) {
        if (err) *err = "Empty blueprint file";
        return false;
    }

    TileTypeDef t;
    t.id = extractString(txt, "id", "imported_blueprint");
    t.name = extractString(txt, "name", t.id);
    t.category = TileCategory::Room;
    t.width = std::clamp(static_cast<int>(std::round(extractNumber(txt, "width_m", extractNumber(txt, "width", 8.0f)))), 2, 32);
    t.depth = std::clamp(static_cast<int>(std::round(extractNumber(txt, "depth_m", extractNumber(txt, "depth", 8.0f)))), 2, 32);
    int heightM = std::clamp(static_cast<int>(std::round(extractNumber(txt, "height_m", extractNumber(txt, "ceiling_height", 4.0f)))), 2, 16);
    t.baseFloorY = 1;
    t.baseCeilingY = t.baseFloorY + heightM;
    t.carverId = "box_room";

    TileVariantDef v;
    v.id = "blueprint_default";
    v.name = "Blueprint Standard";
    t.variants.push_back(v);

    // Add default South entrance port
    TilePort p;
    p.side = PortSide::South;
    p.offsetAlong = std::max(0, t.width / 2 - 1);
    p.width = std::min(2, t.width);
    p.height = std::min(3, heightM);
    t.ports.push_back(p);

    // Parse leaf {...} box/wall objects containing x/z and w/width
    size_t searchPos = 0;
    int boxIdx = 0;
    while (boxIdx < 128) {
        size_t objEnd = txt.find('}', searchPos);
        if (objEnd == std::string::npos) break;
        size_t objStart = txt.rfind('{', objEnd);
        searchPos = objEnd + 1;
        if (objStart == std::string::npos) continue;
        std::string chunk = txt.substr(objStart, objEnd - objStart + 1);
        // Skip non-leaf objects that contain another brace inside
        if (chunk.find('{', 1) != std::string::npos || chunk.find('}') != chunk.size() - 1) continue;

        bool hasW = chunk.find("\"w\"") != std::string::npos || chunk.find("\"width\"") != std::string::npos;
        bool hasX = chunk.find("\"x\"") != std::string::npos;
        bool hasZ = chunk.find("\"z\"") != std::string::npos;
        if (hasW && hasX && hasZ) {
            TileWallBoxDef bx;
            bx.name = extractString(chunk, "name", "BP_Box_" + std::to_string(boxIdx));
            bx.pos.x = std::round(extractNumber(chunk, "x", 0.0f) / 0.05f) * 0.05f;
            bx.pos.y = std::round(extractNumber(chunk, "y", 0.0f) / 0.05f) * 0.05f;
            bx.pos.z = std::round(extractNumber(chunk, "z", 0.0f) / 0.05f) * 0.05f;
            bx.size.x = std::max(0.05f, std::round(extractNumber(chunk, "w", extractNumber(chunk, "width", 1.0f)) / 0.05f) * 0.05f);
            bx.size.y = std::max(0.05f, std::round(extractNumber(chunk, "h", extractNumber(chunk, "height", 3.0f)) / 0.05f) * 0.05f);
            bx.size.z = std::max(0.05f, std::round(extractNumber(chunk, "d", extractNumber(chunk, "depth", 0.25f)) / 0.05f) * 0.05f);
            t.customBoxes.push_back(bx);
            ++boxIdx;
        }
    }

    outTile = std::move(t);
    return true;
}

} // namespace mega::editor
