#include "editor/EditorTheme.hpp"
#include <algorithm>

namespace mega::editor {

void applyEditorTheme(SDL_Window* window) {
    ImGuiStyle& s = ImGui::GetStyle();
    s = ImGuiStyle(); // Reset before scaling

    s.WindowRounding    = 4.0f;
    s.ChildRounding     = 4.0f;
    s.FrameRounding     = 4.0f;
    s.GrabRounding      = 4.0f;
    s.TabRounding       = 4.0f;
    s.PopupRounding     = 5.0f;
    s.ScrollbarRounding = 4.0f;
    s.WindowBorderSize  = 1.0f;
    s.ChildBorderSize   = 1.0f;
    s.FrameBorderSize   = 1.0f;
    s.WindowPadding     = ImVec2(8.0f, 8.0f);
    s.FramePadding      = ImVec2(7.0f, 4.0f);
    s.ItemSpacing       = ImVec2(7.0f, 5.0f);
    s.CellPadding       = ImVec2(5.0f, 3.0f);

    // Dark Neutral Surface Palette from game-editor-architecture
    // Canvas #141619, Panel #1C1F24, Header/Toolbar #242830, Input #111317, Border #2E3440, Accent #3B82F6
    ImVec4* c = s.Colors;
    c[ImGuiCol_Text]                 = ImVec4(0.90f, 0.92f, 0.95f, 1.00f);
    c[ImGuiCol_TextDisabled]         = ImVec4(0.52f, 0.56f, 0.63f, 1.00f);
    c[ImGuiCol_WindowBg]             = ImVec4(0.078f, 0.086f, 0.098f, 1.00f); // #141619
    c[ImGuiCol_ChildBg]              = ImVec4(0.110f, 0.122f, 0.141f, 1.00f); // #1C1F24
    c[ImGuiCol_PopupBg]              = ImVec4(0.098f, 0.110f, 0.129f, 0.98f);
    c[ImGuiCol_Border]               = ImVec4(0.180f, 0.204f, 0.251f, 0.95f); // #2E3440
    c[ImGuiCol_BorderShadow]         = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
    c[ImGuiCol_FrameBg]              = ImVec4(0.067f, 0.075f, 0.090f, 1.00f); // #111317
    c[ImGuiCol_FrameBgHovered]       = ImVec4(0.141f, 0.157f, 0.188f, 1.00f); // #242830
    c[ImGuiCol_FrameBgActive]        = ImVec4(0.180f, 0.240f, 0.340f, 1.00f);
    c[ImGuiCol_TitleBg]              = ImVec4(0.078f, 0.086f, 0.098f, 1.00f);
    c[ImGuiCol_TitleBgActive]        = ImVec4(0.141f, 0.157f, 0.188f, 1.00f);
    c[ImGuiCol_MenuBarBg]            = ImVec4(0.141f, 0.157f, 0.188f, 1.00f); // #242830
    c[ImGuiCol_ScrollbarBg]          = ImVec4(0.067f, 0.075f, 0.090f, 0.70f);
    c[ImGuiCol_ScrollbarGrab]        = ImVec4(0.24f, 0.27f, 0.33f, 1.00f);
    c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.32f, 0.36f, 0.44f, 1.00f);
    c[ImGuiCol_ScrollbarGrabActive]  = ImVec4(0.231f, 0.510f, 0.965f, 1.00f);
    c[ImGuiCol_CheckMark]            = ImVec4(0.231f, 0.510f, 0.965f, 1.00f); // #3B82F6
    c[ImGuiCol_SliderGrab]           = ImVec4(0.231f, 0.510f, 0.965f, 1.00f);
    c[ImGuiCol_SliderGrabActive]     = ImVec4(0.360f, 0.620f, 1.000f, 1.00f);
    c[ImGuiCol_Button]               = ImVec4(0.141f, 0.157f, 0.188f, 1.00f);
    c[ImGuiCol_ButtonHovered]        = ImVec4(0.200f, 0.280f, 0.420f, 1.00f);
    c[ImGuiCol_ButtonActive]         = ImVec4(0.231f, 0.510f, 0.965f, 1.00f);
    c[ImGuiCol_Header]               = ImVec4(0.176f, 0.255f, 0.392f, 0.75f);
    c[ImGuiCol_HeaderHovered]        = ImVec4(0.215f, 0.365f, 0.590f, 0.88f);
    c[ImGuiCol_HeaderActive]         = ImVec4(0.231f, 0.510f, 0.965f, 1.00f);
    c[ImGuiCol_Separator]            = ImVec4(0.180f, 0.204f, 0.251f, 1.00f);
    c[ImGuiCol_SeparatorHovered]     = ImVec4(0.231f, 0.510f, 0.965f, 0.85f);
    c[ImGuiCol_SeparatorActive]      = ImVec4(0.231f, 0.510f, 0.965f, 1.00f);
    c[ImGuiCol_Tab]                  = ImVec4(0.110f, 0.122f, 0.141f, 1.00f);
    c[ImGuiCol_TabHovered]           = ImVec4(0.200f, 0.340f, 0.560f, 1.00f);
    c[ImGuiCol_TabSelected]          = ImVec4(0.231f, 0.510f, 0.965f, 0.90f);
    c[ImGuiCol_TableHeaderBg]        = ImVec4(0.141f, 0.157f, 0.188f, 1.00f);
    c[ImGuiCol_TableBorderStrong]    = ImVec4(0.180f, 0.204f, 0.251f, 1.00f);
    c[ImGuiCol_TableBorderLight]     = ImVec4(0.141f, 0.157f, 0.188f, 0.80f);
    c[ImGuiCol_TableRowBg]           = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
    c[ImGuiCol_TableRowBgAlt]        = ImVec4(1.00f, 1.00f, 1.00f, 0.025f);

    float dpiScale = 1.0f;
    if (window) {
        dpiScale = SDL_GetWindowDisplayScale(window);
        if (dpiScale < 0.75f || dpiScale > 3.0f) dpiScale = 1.0f;
    }
    s.ScaleAllSizes(dpiScale);
    ImGui::GetIO().FontGlobalScale = dpiScale;
}

void ToastManager::push(ToastKind kind, std::string message, float durationSec) {
    if (toasts_.size() >= 6) {
        toasts_.erase(toasts_.begin());
    }
    toasts_.push_back({kind, std::move(message), durationSec, durationSec});
}

void ToastManager::updateAndRender(float dt) {
    for (auto& t : toasts_) {
        t.remainingSec -= dt;
    }
    toasts_.erase(std::remove_if(toasts_.begin(), toasts_.end(), [](const Toast& t) {
        return t.remainingSec <= 0.0f;
    }), toasts_.end());

    if (toasts_.empty()) return;

    ImGuiViewport* vp = ImGui::GetMainViewport();
    float pad = 14.0f;
    float y = vp->Pos.y + vp->Size.y - 38.0f;

    ImDrawList* dl = ImGui::GetForegroundDrawList();
    for (int i = static_cast<int>(toasts_.size()) - 1; i >= 0; --i) {
        const Toast& t = toasts_[i];
        float alpha = std::clamp(t.remainingSec / 0.45f, 0.0f, 1.0f);

        ImVec2 textSz = ImGui::CalcTextSize(t.message.c_str());
        float boxW = textSz.x + 28.0f;
        float boxH = textSz.y + 14.0f;
        y -= (boxH + 6.0f);
        ImVec2 pMin(vp->Pos.x + vp->Size.x - pad - boxW, y);
        ImVec2 pMax(pMin.x + boxW, pMin.y + boxH);

        ImU32 accent = ThemeColors::Accent;
        if (t.kind == ToastKind::Success) accent = ThemeColors::Valid;
        else if (t.kind == ToastKind::Warning) accent = ThemeColors::Warning;
        else if (t.kind == ToastKind::Error) accent = ThemeColors::Error;

        ImU32 bg = IM_COL32(28, 31, 36, static_cast<int>(235 * alpha));
        ImU32 border = IM_COL32(46, 52, 64, static_cast<int>(240 * alpha));
        ImU32 accentA = (accent & 0x00FFFFFFU) | (static_cast<ImU32>(255 * alpha) << 24);
        ImU32 txtCol = IM_COL32(236, 240, 246, static_cast<int>(255 * alpha));

        dl->AddRectFilled(pMin, pMax, bg, 5.0f);
        dl->AddRectFilled(pMin, ImVec2(pMin.x + 4.0f, pMax.y), accentA, 5.0f, ImDrawFlags_RoundCornersLeft);
        dl->AddRect(pMin, pMax, border, 5.0f, 0, 1.0f);
        dl->AddText(ImVec2(pMin.x + 14.0f, pMin.y + 7.0f), txtCol, t.message.c_str());
    }
}

} // namespace mega::editor
