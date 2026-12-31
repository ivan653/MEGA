#pragma once

#include "editor/core/AssetDatabase.hpp"
#include "editor/core/EditorEventBus.hpp"
#include <functional>
#include <string>

namespace mega::editor {

struct AssetBrowserCallbacks {
    std::function<void(const std::string& fullPath)> onOpenTileset;
    std::function<void(const std::string& fullPath)> onImportBlueprint;
};

// Two-pane Content Browser backed by headless AssetDatabase.
class AssetBrowserPanel {
public:
    void render(AssetDatabase& db, EditorEventBus& bus, const AssetBrowserCallbacks& cb);

private:
    std::string currentFolder_ = "assets";
    std::string selectedRelPath_;
    char searchBuf_[96] = "";
    int typeFilterIdx_ = 0; // 0=All, 1=Tileset, 2=Blueprint, 3=Model, 4=Texture, 5=Config
    bool gridView_ = true;
    float thumbSize_ = 76.0f;

    // Modal state
    bool showNewFolderPopup_ = false;
    char newFolderBuf_[64] = "new_folder";
    bool showRenamePopup_ = false;
    char renameBuf_[128] = "";
    std::string pendingOpRelPath_;
    bool showDeleteConfirm_ = false;

    void renderFolderTree(const AssetDatabase& db, const std::string& folderRelPath);
};

} // namespace mega::editor
