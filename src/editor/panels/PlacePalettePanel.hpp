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
    ObjModel
};

enum class PlaceCategory : uint8_t {
    All = 0,
    Architecture,
    Furniture,
    Utilities,
    Prefabs,
    Models
};

struct PlaceCatalogItem {
    std::string id;
    std::string name;
    std::string subtitle;
    PlaceCategory category = PlaceCategory::Architecture;
    PlaceItemKind kind = PlaceItemKind::None;

    // Box defaults
    TileBoxKind boxKind = TileBoxKind::Wall;
    TileBoxShape boxShape = TileBoxShape::Box;
    Vec3 boxSize{2.0f, 3.0f, 0.30f};
    BlockType block = BlockType::Concrete;

    // Prop / Model defaults
    TilePropKind propKind = TilePropKind::Crate;
    std::string modelPath;
};

// Modern Unreal/Godot-style Place Actors Palette with search, category pills,
// crisp procedural vector icon cards, click-to-place mode, and drag-and-drop.
class PlacePalettePanel {
public:
    PlacePalettePanel();

    void syncModels(const AssetDatabase& db);

    // Returns true if user clicked/selected an item (armed for click-to-place).
    void render();

    bool hasArmedItem() const { return armedItem_.kind != PlaceItemKind::None; }
    const PlaceCatalogItem& armedItem() const { return armedItem_; }
    void clearArmedItem() { armedItem_ = PlaceCatalogItem{}; }

    const PlaceCatalogItem* findById(const std::string& id) const;

private:
    std::vector<PlaceCatalogItem> builtinItems_;
    std::vector<PlaceCatalogItem> modelItems_;
    PlaceCatalogItem armedItem_;

    PlaceCategory activeCategory_ = PlaceCategory::All;
    char searchBuf_[64] = "";

    void buildCatalog();
};

} // namespace mega::editor
