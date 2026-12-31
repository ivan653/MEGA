#pragma once

#include "imgui.h"
#include <algorithm>
#include <cstdint>

namespace mega::editor {

enum class WorkspaceMode : uint8_t {
    TileEditor = 0,
    Map2D      = 1,
    World3D    = 2,
    Split2D3D  = 3,
    Biome      = 4,
    Animation  = 5,
    Pie        = 6
};

enum class BottomTab : uint8_t {
    ContentBrowser = 0,
    Diagnostics    = 1,
    Console        = 2,
    Profiler       = 3
};

// Flexible resizable split-pane layout compatible with standard Dear ImGui 1.91.9b.
struct WorkspaceLayout {
    float leftWidth    = 260.0f;
    float rightWidth   = 350.0f;
    float bottomHeight = 210.0f;

    bool showLeft   = true;
    bool showRight  = true;
    bool showBottom = true;

    WorkspaceMode mode = WorkspaceMode::TileEditor;
    BottomTab bottomTab = BottomTab::ContentBrowser;

    void applyPreset(WorkspaceMode preset) {
        mode = preset;
        switch (preset) {
            case WorkspaceMode::TileEditor:
                showLeft = true; showRight = true; showBottom = true;
                leftWidth = 260.0f; rightWidth = 350.0f; bottomHeight = 205.0f;
                break;
            case WorkspaceMode::Map2D:
            case WorkspaceMode::World3D:
            case WorkspaceMode::Split2D3D:
                showLeft = true; showRight = true; showBottom = true;
                leftWidth = 240.0f; rightWidth = 340.0f; bottomHeight = 180.0f;
                break;
            case WorkspaceMode::Biome:
            case WorkspaceMode::Animation:
                showLeft = true; showRight = true; showBottom = true;
                leftWidth = 250.0f; rightWidth = 370.0f; bottomHeight = 200.0f;
                break;
            case WorkspaceMode::Pie:
                showLeft = false; showRight = true; showBottom = true;
                rightWidth = 320.0f; bottomHeight = 185.0f;
                break;
        }
    }

    // Draws an invisible vertical splitter handle between side panes.
    static void verticalSplitter(const char* id, float& size, float minSize, float maxSize, float height, bool invertDelta = false) {
        ImGui::SameLine(0.0f, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(36, 40, 48, 255));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(59, 130, 246, 180));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(59, 130, 246, 255));
        ImGui::Button(id, ImVec2(5.0f, std::max(32.0f, height)));
        ImGui::PopStyleColor(3);
        if (ImGui::IsItemHovered() || ImGui::IsItemActive()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        }
        if (ImGui::IsItemActive()) {
            float dx = ImGui::GetIO().MouseDelta.x;
            size = std::clamp(size + (invertDelta ? -dx : dx), minSize, maxSize);
        }
        ImGui::SameLine(0.0f, 0.0f);
    }

    // Draws an invisible horizontal splitter handle above the bottom drawer.
    static void horizontalSplitter(const char* id, float& bottomSize, float minSize, float maxSize, float width) {
        ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(36, 40, 48, 255));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(59, 130, 246, 180));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(59, 130, 246, 255));
        ImGui::Button(id, ImVec2(std::max(32.0f, width), 5.0f));
        ImGui::PopStyleColor(3);
        if (ImGui::IsItemHovered() || ImGui::IsItemActive()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
        }
        if (ImGui::IsItemActive()) {
            bottomSize = std::clamp(bottomSize - ImGui::GetIO().MouseDelta.y, minSize, maxSize);
        }
    }
};

} // namespace mega::editor
