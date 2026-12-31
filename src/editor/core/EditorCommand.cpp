#include "editor/core/EditorCommand.hpp"

namespace mega::editor {

void CommandStack::execute(std::unique_ptr<IEditorCommand> cmd, bool allowMerge) {
    if (!cmd) return;
    cmd->execute();
    pushApplied(std::move(cmd), allowMerge);
}

void CommandStack::pushApplied(std::unique_ptr<IEditorCommand> cmd, bool allowMerge) {
    if (!cmd) return;
    redoStack_.clear();

    if (allowMerge && !undoStack_.empty() && undoStack_.back()->tryMerge(*cmd)) {
        // Merged into top command; ensure dirty state reflects modification if we were at savedEpoch_.
        if (currentEpoch_ == savedEpoch_) {
            savedEpoch_ = -1;
        }
        return;
    }

    undoStack_.push_back(std::move(cmd));
    ++currentEpoch_;
    trimToMaxDepth();
}

bool CommandStack::undo() {
    if (undoStack_.empty()) return false;
    auto cmd = std::move(undoStack_.back());
    undoStack_.pop_back();
    cmd->undo();
    redoStack_.push_back(std::move(cmd));
    --currentEpoch_;
    return true;
}

bool CommandStack::redo() {
    if (redoStack_.empty()) return false;
    auto cmd = std::move(redoStack_.back());
    redoStack_.pop_back();
    cmd->execute();
    undoStack_.push_back(std::move(cmd));
    ++currentEpoch_;
    return true;
}

void CommandStack::clear() {
    undoStack_.clear();
    redoStack_.clear();
    currentEpoch_ = 0;
    savedEpoch_ = 0;
}

void CommandStack::trimToMaxDepth() {
    while (undoStack_.size() > maxDepth_) {
        undoStack_.erase(undoStack_.begin());
    }
}

} // namespace mega::editor
