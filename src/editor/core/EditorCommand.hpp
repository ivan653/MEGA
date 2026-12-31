#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace mega::editor {

// Base interface for all reversible editor mutations.
struct IEditorCommand {
    virtual ~IEditorCommand() = default;
    virtual const char* label() const = 0;
    virtual void execute() = 0;
    virtual void undo() = 0;
    virtual bool tryMerge(const IEditorCommand& /*next*/) { return false; }
};

// Atomic group of sub-commands executed/undone as a single history step.
class CompoundCommand final : public IEditorCommand {
public:
    explicit CompoundCommand(std::string label) : label_(std::move(label)) {}

    void add(std::unique_ptr<IEditorCommand> cmd) {
        if (cmd) commands_.push_back(std::move(cmd));
    }

    bool empty() const { return commands_.empty(); }
    const char* label() const override { return label_.c_str(); }

    void execute() override {
        for (auto& cmd : commands_) cmd->execute();
    }

    void undo() override {
        for (auto it = commands_.rbegin(); it != commands_.rend(); ++it) {
            (*it)->undo();
        }
    }

private:
    std::string label_;
    std::vector<std::unique_ptr<IEditorCommand>> commands_;
};

// Generic value-snapshot command for structs (e.g. TileTypeDef, TileSetConfig, BiomePalette).
template <typename T>
class SnapshotCommand final : public IEditorCommand {
public:
    SnapshotCommand(std::string label, T* target, T before, T after,
                    std::function<void()> onApplied = nullptr,
                    uint64_t mergeKey = 0)
        : label_(std::move(label)),
          target_(target),
          before_(std::move(before)),
          after_(std::move(after)),
          onApplied_(std::move(onApplied)),
          mergeKey_(mergeKey) {}

    const char* label() const override { return label_.c_str(); }

    void execute() override {
        if (target_) *target_ = after_;
        if (onApplied_) onApplied_();
    }

    void undo() override {
        if (target_) *target_ = before_;
        if (onApplied_) onApplied_();
    }

    bool tryMerge(const IEditorCommand& next) override {
        if (mergeKey_ == 0) return false;
        const auto* other = dynamic_cast<const SnapshotCommand<T>*>(&next);
        if (!other || other->target_ != target_ || other->mergeKey_ != mergeKey_) {
            return false;
        }
        after_ = other->after_;
        label_ = other->label_;
        return true;
    }

private:
    std::string label_;
    T* target_ = nullptr;
    T before_;
    T after_;
    std::function<void()> onApplied_;
    uint64_t mergeKey_ = 0;
};

// Undo/Redo history stack with exact dirty tracking via epoch counter.
class CommandStack {
public:
    explicit CommandStack(size_t maxDepth = 256) : maxDepth_(maxDepth) {}

    // Executes cmd and pushes it onto the undo stack (clearing redo stack).
    void execute(std::unique_ptr<IEditorCommand> cmd, bool allowMerge = false);

    // Pushes an already-applied command onto the undo stack without calling execute().
    void pushApplied(std::unique_ptr<IEditorCommand> cmd, bool allowMerge = false);

    bool undo();
    bool redo();

    bool canUndo() const { return !undoStack_.empty(); }
    bool canRedo() const { return !redoStack_.empty(); }

    const char* undoLabel() const { return undoStack_.empty() ? "" : undoStack_.back()->label(); }
    const char* redoLabel() const { return redoStack_.empty() ? "" : redoStack_.back()->label(); }

    void markSaved() { savedEpoch_ = currentEpoch_; }
    bool isDirty() const { return currentEpoch_ != savedEpoch_; }

    void clear();
    size_t undoCount() const { return undoStack_.size(); }
    size_t redoCount() const { return redoStack_.size(); }
    size_t maxDepth() const { return maxDepth_; }

private:
    size_t maxDepth_ = 256;
    std::vector<std::unique_ptr<IEditorCommand>> undoStack_;
    std::vector<std::unique_ptr<IEditorCommand>> redoStack_;
    int64_t currentEpoch_ = 0;
    int64_t savedEpoch_ = 0;

    void trimToMaxDepth();
};

} // namespace mega::editor
