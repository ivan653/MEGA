#pragma once

#include "editor/core/EditorEventBus.hpp"
#include "imgui.h"
#include <SDL3/SDL.h>
#include <string>
#include <vector>

namespace mega::editor {

// Semantic palette constants matching game-editor-architecture UI/UX spec.
namespace ThemeColors {
    inline constexpr ImU32 AxisX     = IM_COL32(224, 82, 82, 255);   // #E05252
    inline constexpr ImU32 AxisY     = IM_COL32(82, 196, 107, 255);  // #52C46B
    inline constexpr ImU32 AxisZ     = IM_COL32(74, 144, 226, 255);  // #4A90E2
    inline constexpr ImU32 Accent    = IM_COL32(59, 130, 246, 255);  // #3B82F6
    inline constexpr ImU32 PieAmber  = IM_COL32(245, 158, 11, 255);  // #F59E0B
    inline constexpr ImU32 Valid     = IM_COL32(34, 197, 94, 255);   // #22C55E
    inline constexpr ImU32 Warning   = IM_COL32(245, 158, 11, 255);  // #F59E0B
    inline constexpr ImU32 Error     = IM_COL32(239, 68, 68, 255);   // #EF4444
}

// Applies the dark neutral charcoal engine theme and DPI scaling.
void applyEditorTheme(SDL_Window* window);

// Non-blocking corner toast notification queue.
class ToastManager {
public:
    void push(ToastKind kind, std::string message, float durationSec = 2.5f);
    void updateAndRender(float dt);

private:
    struct Toast {
        ToastKind kind = ToastKind::Info;
        std::string message;
        float remainingSec = 2.5f;
        float totalSec = 2.5f;
    };
    std::vector<Toast> toasts_;
};

} // namespace mega::editor
