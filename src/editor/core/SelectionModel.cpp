#include "editor/core/SelectionModel.hpp"
#include <algorithm>

namespace mega::editor {

void SelectionModel::selectSingle(ObjectRef ref) {
    if (!ref.valid()) {
        clear();
        return;
    }
    if (items_.size() == 1 && items_[0] == ref) return;
    items_.clear();
    items_.push_back(ref);
    ++revision_;
}

void SelectionModel::add(ObjectRef ref) {
    if (!ref.valid()) return;
    auto it = std::find(items_.begin(), items_.end(), ref);
    if (it != items_.end()) {
        // Move to back as active item
        items_.erase(it);
    }
    items_.push_back(ref);
    ++revision_;
}

void SelectionModel::toggle(ObjectRef ref) {
    if (!ref.valid()) return;
    auto it = std::find(items_.begin(), items_.end(), ref);
    if (it != items_.end()) {
        items_.erase(it);
    } else {
        items_.push_back(ref);
    }
    ++revision_;
}

void SelectionModel::remove(ObjectRef ref) {
    auto it = std::find(items_.begin(), items_.end(), ref);
    if (it != items_.end()) {
        items_.erase(it);
        ++revision_;
    }
}

void SelectionModel::clear() {
    if (items_.empty()) return;
    items_.clear();
    ++revision_;
}

bool SelectionModel::isSelected(ObjectRef ref) const {
    return std::find(items_.begin(), items_.end(), ref) != items_.end();
}

} // namespace mega::editor
