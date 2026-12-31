#include "editor/panels/CommandPalette.hpp"
#include "imgui.h"
#include <algorithm>
#include <cctype>

namespace mega::editor {

namespace {

bool fuzzyMatch(const std::string& hay, const std::string& needle) {
    if (needle.empty()) return true;
    std::string h = hay;
    std::string n = needle;
    std::transform(h.begin(), h.end(), h.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return h.find(n) != std::string::npos;
}

} // namespace

void CommandPalette::open() {
    open_ = true;
    focusInput_ = true;
    query_[0] = '\0';
    selectedIdx_ = 0;
}

void CommandPalette::render(const std::vector<PaletteCommand>& commands) {
    if (!open_) return;

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + 96.0f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(540.0f, 340.0f), ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar;
    if (!ImGui::Begin("##CommandPalette", &open_, flags)) {
        ImGui::End();
        return;
    }

    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        open_ = false;
        ImGui::End();
        return;
    }

    if (focusInput_) {
        ImGui::SetKeyboardFocusHere();
        focusInput_ = false;
    }

    ImGui::SetNextItemWidth(-1.0f);
    bool enterPressed = ImGui::InputTextWithHint("##PaletteSearch", "Type a command or asset name... (Esc to close)",
                                                 query_, sizeof(query_), ImGuiInputTextFlags_EnterReturnsTrue);

    std::vector<const PaletteCommand*> filtered;
    for (const auto& c : commands) {
        if (fuzzyMatch(c.category + " " + c.name, query_)) {
            filtered.push_back(&c);
        }
    }

    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow) && !filtered.empty()) {
        selectedIdx_ = (selectedIdx_ + 1) % static_cast<int>(filtered.size());
    }
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow) && !filtered.empty()) {
        selectedIdx_ = (selectedIdx_ - 1 + static_cast<int>(filtered.size())) % static_cast<int>(filtered.size());
    }
    if (selectedIdx_ >= static_cast<int>(filtered.size())) selectedIdx_ = 0;

    ImGui::Separator();
    ImGui::BeginChild("PaletteResults", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
    for (int i = 0; i < static_cast<int>(filtered.size()); ++i) {
        const auto* c = filtered[i];
        bool sel = (i == selectedIdx_);
        std::string row = "[" + c->category + "] " + c->name;
        if (!c->shortcut.empty()) row += "   (" + c->shortcut + ")";
        if (ImGui::Selectable(row.c_str(), sel) || (enterPressed && sel)) {
            open_ = false;
            if (c->action) c->action();
            break;
        }
    }
    if (filtered.empty()) {
        ImGui::TextDisabled("No matching commands or assets.");
    }
    ImGui::EndChild();
    ImGui::End();
}

} // namespace mega::editor
