#pragma once

#include "editor/core/AssetDatabase.hpp"
#include "world/gen/TileSetConfig.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace mega::editor {

enum class PlaceItemKind : uint8_t {
    None = 0,
    Box,
    Prop,
    CarPrefab,
    PrefabAssembly, // Multi-part placeholder primitive built via buildPrimitivePrefabBoxes(id, ...)
    ObjModel
};

enum class PlaceCategory : uint8_t {
    All = 0,
    Architecture,
    Industrial,
    Furniture,
    Utilities,
    Models
};

struct PlaceCatalogItem {
    std::string id;
    std::string name;
    std::string subtitle;
    PlaceCategory category = PlaceCategory::Architecture;
    PlaceItemKind kind = PlaceItemKind::None;

    // Box / footprint defaults (used for ghost silhouette preview too!)
    TileBoxKind boxKind = TileBoxKind::Wall;
    TileBoxShape boxShape = TileBoxShape::Box;
    Vec3 boxSize{2.0f, 3.0f, 0.30f};
    BlockType block = BlockType::Concrete;

    // Prop / Model defaults
    TilePropKind propKind = TilePropKind::Crate;
    std::string modelPath;
};

class ThumbnailRenderer;

// Modern Unreal/Godot-style Place Actors Palette with search, category pills,
// 40+ industrial/interior placeholder primitives, REAL 3D FBO-rendered thumbnails,
// click-to-place ghost mode, and drag-and-drop.
class PlacePalettePanel {
public:
    PlacePalettePanel();

    void syncModels(const AssetDatabase& db);

    void render(ThumbnailRenderer* thumbs = nullptr);

    bool hasArmedItem() const { return armedItem_.kind != PlaceItemKind::None; }
    const PlaceCatalogItem& armedItem() const { return armedItem_; }
    void clearArmedItem() { armedItem_ = PlaceCatalogItem{}; }

    const PlaceCatalogItem* findById(const std::string& id) const;
    size_t builtinCount() const { return builtinItems_.size(); }

private:
    std::vector<PlaceCatalogItem> builtinItems_;
    std::vector<PlaceCatalogItem> modelItems_;
    PlaceCatalogItem armedItem_;

    PlaceCategory activeCategory_ = PlaceCategory::All;
    char searchBuf_[64] = "";

    void buildCatalog();
};

} // namespace mega::editor
