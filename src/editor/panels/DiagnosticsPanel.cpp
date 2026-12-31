#include "editor/panels/DiagnosticsPanel.hpp"
#include "imgui.h"
#include <cstdio>

namespace mega::editor {

void DiagnosticsPanel::render(const std::vector<DiagnosticItem>& items,
                              SelectionModel& selection,
                              EditorEventBus& bus) {
    int errCnt = 0, warnCnt = 0, infoCnt = 0;
    for (const auto& d : items) {
        if (d.severity == DiagnosticSeverity::Error) ++errCnt;
        else if (d.severity == DiagnosticSeverity::Warning) ++warnCnt;
        else ++infoCnt;
    }

    char eLbl[32], wLbl[32], iLbl[32];
    std::snprintf(eLbl, sizeof(eLbl), "Errors (%d)", errCnt);
    std::snprintf(wLbl, sizeof(wLbl), "Warnings (%d)", warnCnt);
    std::snprintf(iLbl, sizeof(iLbl), "Info (%d)", infoCnt);

    ImGui::Checkbox(eLbl, &showErrors_);
    ImGui::SameLine();
    ImGui::Checkbox(wLbl, &showWarnings_);
    ImGui::SameLine();
    ImGui::Checkbox(iLbl, &showInfo_);
    ImGui::Separator();

    if (items.empty()) {
        ImGui::TextColored(ImVec4(0.24f, 0.82f, 0.45f, 1.0f), "All architectural & tileset checks passed.");
        return;
    }

    ImGui::BeginChild("DiagList", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
    for (size_t i = 0; i < items.size(); ++i) {
        const auto& d = items[i];
        if (d.severity == DiagnosticSeverity::Error && !showErrors_) continue;
        if (d.severity == DiagnosticSeverity::Warning && !showWarnings_) continue;
        if (d.severity == DiagnosticSeverity::Info && !showInfo_) continue;

        ImVec4 col(0.60f, 0.78f, 0.98f, 1.0f);
        const char* badge = "INFO";
        if (d.severity == DiagnosticSeverity::Error) { col = ImVec4(0.95f, 0.34f, 0.34f, 1.0f); badge = "ERR "; }
        else if (d.severity == DiagnosticSeverity::Warning) { col = ImVec4(0.96f, 0.68f, 0.16f, 1.0f); badge = "WARN"; }

        ImGui::PushStyleColor(ImGuiCol_Text, col);
        char row[320];
        std::snprintf(row, sizeof(row), "[%s] %-13s %s##diag_%zu", badge, d.code.c_str(), d.message.c_str(), i);
        if (ImGui::Selectable(row)) {
            if (d.target.valid()) {
                selection.selectSingle(d.target);
                bus.publish(SelectionChangedEvent{selection.active(), selection.size()});
            }
            if (d.hasFocusBounds) {
                bus.publish(FocusObjectEvent{d.target, d.focusBounds, true});
            }
        }
        ImGui::PopStyleColor();
    }
    ImGui::EndChild();
}

} // namespace mega::editor
