#pragma once

#include "core/Math3D.hpp"
#include "editor/core/SelectionModel.hpp"
#include <cstdint>
#include <functional>
#include <string>
#include <typeindex>
#include <unordered_map>
#include <vector>

namespace mega::editor {

enum class LogSeverity : uint8_t {
    Trace = 0,
    Info,
    Warn,
    Error
};

enum class ToastKind : uint8_t {
    Info = 0,
    Success,
    Warning,
    Error
};

struct SelectionChangedEvent {
    ObjectRef active;
    size_t count = 0;
};

struct DocumentDirtyEvent {
    bool dirty = false;
};

struct AssetModifiedEvent {
    std::string relPath;
    bool deleted = false;
};

struct FocusObjectEvent {
    ObjectRef target;
    AABB bounds;
    bool hasBounds = false;
};

struct LogMessageEvent {
    LogSeverity severity = LogSeverity::Info;
    std::string category = "Editor";
    std::string message;
};

struct ToastEvent {
    ToastKind kind = ToastKind::Info;
    std::string message;
    float durationSec = 2.5f;
};

struct TileMutatedEvent {
    bool requestRegenerate = true;
};

// Lightweight typed synchronous event bus decoupling editor panels and core services.
class EditorEventBus {
public:
    using SubscriptionId = uint64_t;

    template <typename Event>
    SubscriptionId subscribe(std::function<void(const Event&)> handler) {
        SubscriptionId id = ++nextId_;
        auto& list = listeners_[std::type_index(typeid(Event))];
        list.push_back({id, [h = std::move(handler)](const void* ptr) {
            h(*static_cast<const Event*>(ptr));
        }});
        return id;
    }

    template <typename Event>
    void publish(const Event& ev) const {
        auto it = listeners_.find(std::type_index(typeid(Event)));
        if (it == listeners_.end()) return;
        // Copy list in case a callback subscribes/unsubscribes during dispatch
        auto snapshot = it->second;
        for (const auto& entry : snapshot) {
            entry.fn(&ev);
        }
    }

    void unsubscribe(SubscriptionId id) {
        for (auto& [type, list] : listeners_) {
            for (auto it = list.begin(); it != list.end(); ++it) {
                if (it->id == id) {
                    list.erase(it);
                    return;
                }
            }
        }
    }

    void clear() { listeners_.clear(); }

private:
    struct Entry {
        SubscriptionId id = 0;
        std::function<void(const void*)> fn;
    };

    SubscriptionId nextId_ = 0;
    std::unordered_map<std::type_index, std::vector<Entry>> listeners_;
};

} // namespace mega::editor
