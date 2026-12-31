#pragma once

#include "editor/core/EditorEventBus.hpp"
#include <functional>
#include <string>
#include <vector>

namespace mega::editor {

// Interactive severity-filtered Console panel with command execution hook.
class ConsolePanel {
public:
    using CommandHandler = std::function<void(const std::string& cmdLine)>;

    void addLog(LogSeverity severity, const std::string& category, const std::string& message);
    void clear();
    void setCommandHandler(CommandHandler handler) { onCommand_ = std::move(handler); }

    void render();

private:
    struct Entry {
        LogSeverity severity = LogSeverity::Info;
        std::string category;
        std::string message;
    };

    std::vector<Entry> logs_;
    bool showTrace_ = false;
    bool showInfo_  = true;
    bool showWarn_  = true;
    bool showError_ = true;
    bool autoScroll_ = true;
    char filterBuf_[96] = "";
    char cmdBuf_[256] = "";
    CommandHandler onCommand_;
};

} // namespace mega::editor
