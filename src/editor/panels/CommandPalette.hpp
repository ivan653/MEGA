#pragma once

#include <functional>
#include <string>
#include <vector>

namespace mega::editor {

struct PaletteCommand {
    std::string name;
    std::string category;
    std::string shortcut;
    std::function<void()> action;
};

// Ctrl+P fuzzy Command Palette & Quick-Open launcher.
class CommandPalette {
public:
    void open();
    bool isOpen() const { return open_; }

    void render(const std::vector<PaletteCommand>& commands);

private:
    bool open_ = false;
    bool focusInput_ = false;
    char query_[128] = "";
    int selectedIdx_ = 0;
};

} // namespace mega::editor
