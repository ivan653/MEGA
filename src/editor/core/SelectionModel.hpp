#pragma once

#include <cstdint>
#include <vector>

namespace mega::editor {

enum class ObjectKind : uint8_t {
    None = 0,
    TileBox,
    TileProp,
    TilePort,
    VariantBox,
    VariantProp,
    TileInstance,
    Biome,
    AnimBone,
    AnimTarget,
    PieEntity,
    Asset
};

struct ObjectRef {
    ObjectKind kind = ObjectKind::None;
    uint64_t id = 0;
    int subIndex = -1;

    bool valid() const { return kind != ObjectKind::None; }

    bool operator==(const ObjectRef& o) const {
        return kind == o.kind && id == o.id && subIndex == o.subIndex;
    }
    bool operator!=(const ObjectRef& o) const { return !(*this == o); }
};

// Multi-selection state model with primary (active) selection.
class SelectionModel {
public:
    void selectSingle(ObjectRef ref);
    void add(ObjectRef ref);
    void toggle(ObjectRef ref);
    void remove(ObjectRef ref);
    void clear();

    bool isSelected(ObjectRef ref) const;
    bool empty() const { return items_.empty(); }
    size_t size() const { return items_.size(); }

    ObjectRef active() const { return items_.empty() ? ObjectRef{} : items_.back(); }
    const std::vector<ObjectRef>& items() const { return items_; }

    uint64_t revision() const { return revision_; }

private:
    std::vector<ObjectRef> items_;
    uint64_t revision_ = 0;
};

} // namespace mega::editor
