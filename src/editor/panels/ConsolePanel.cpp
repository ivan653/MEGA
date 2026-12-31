#include "editor/panels/ConsolePanel.hpp"
#include "editor/EditorTheme.hpp"
#include "imgui.h"
#include <algorithm>
#include <cctype>

namespace mega::editor {

void ConsolePanel::addLog(LogSeverity severity, const std::string& category, const std::string& message) {
    if (logs_.size() >= 1000) {
        logs_.erase(logs_.begin(), logs_.begin() + 200);
    }
    logs_.push_back({severity, category, message});
}

void ConsolePanel::clear() {
    logs_.clear();
}

void ConsolePanel::render() {
    if (ImGui::SmallButton("Clear")) clear();
    ImGui::SameLine();
    ImGui::Checkbox("Info", &showInfo_);
    ImGui::SameLine();
    ImGui::Checkbox("Warn", &showWarn_);
    ImGui::SameLine();
    ImGui::Checkbox("Error", &showError_);
    ImGui::SameLine();
    ImGui::Checkbox("Trace", &showTrace_);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(200.0f);
    ImGui::InputTextWithHint("##ConsoleFilter", "Filter logs...", filterBuf_, sizeof(filterBuf_));

    ImGui::Separator();

    float inputH = ImGui::GetFrameHeightWithSpacing() + 4.0f;
    ImGui::BeginChild("ConsoleLogScroll", ImVec2(0.0f, -inputH), ImGuiChildFlags_None);

    std::string filt = filterBuf_;
    std::transform(filt.begin(), filt.end(), filt.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    for (const auto& e : logs_) {
        if (e.severity == LogSeverity::Trace && !showTrace_) continue;
        if (e.severity == LogSeverity::Info  && !showInfo_)  continue;
        if (e.severity == LogSeverity::Warn  && !showWarn_)  continue;
        if (e.severity == LogSeverity::Error && !showError_) continue;

        if (!filt.empty()) {
            std::string hay = e.category + " " + e.message;
            std::transform(hay.begin(), hay.end(), hay.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (hay.find(filt) == std::string::npos) continue;
        }

        ImVec4 col(0.84f, 0.87f, 0.92f, 1.0f);
        const char* tag = "INFO";
        if (e.severity == LogSeverity::Trace) { col = ImVec4(0.55f, 0.60f, 0.68f, 1.0f); tag = "TRCE"; }
        else if (e.severity == LogSeverity::Warn) { col = ImVec4(0.96f, 0.68f, 0.16f, 1.0f); tag = "WARN"; }
        else if (e.severity == LogSeverity::Error) { col = ImVec4(0.95f, 0.34f, 0.34f, 1.0f); tag = "ERR "; }

        ImGui::TextColored(col, "[%s][%s] %s", tag, e.category.c_str(), e.message.c_str());
    }

    if (autoScroll_ && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 8.0f) {
        ImGui::SetScrollHereY(1.0f);
    }
    ImGui::EndChild();

    ImGui::SetNextItemWidth(-70.0f);
    bool submit = ImGui::InputTextWithHint("##ConsoleCmd", "Command (help, regen, seed <n>, save, clear)...",
                                           cmdBuf_, sizeof(cmdBuf_), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    if (ImGui::Button("Run", ImVec2(62.0f, 0.0f)) || submit) {
        std::string line = cmdBuf_;
        cmdBuf_[0] = '\0';
        if (!line.empty()) {
            addLog(LogSeverity::Trace, "Cmd", "> " + line);
            if (line == "clear") {
                clear();
            } else if (onCommand_) {
                onCommand_(line);
            }
        }
    }
}

} // namespace mega::editor
