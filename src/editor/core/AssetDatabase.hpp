#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace mega::editor {

enum class AssetType : uint8_t {
    Folder = 0,
    TilesetJson,
    BiomeJson,
    BlueprintJson,
    AnimPresetJson,
    ModelObj,
    MaterialMtl,
    TexturePng,
    ShaderGlsl,
    AudioWav,
    ConfigCfg,
    Other
};

const char* assetTypeName(AssetType t);

struct AssetEntry {
    uint64_t id = 0;
    std::string relPath;       // Normalized forward-slash path relative to project root
    std::string fullPath;      // Filesystem path
    std::string name;          // Filename or directory name
    std::string extension;     // Lowercase extension including '.'
    std::string parentRelPath; // Parent directory relative path ("" for root)
    AssetType type = AssetType::Other;
    uint64_t fileSize = 0;
    int64_t lastWriteNs = 0;
    bool isDirectory = false;
};

struct AssetChange {
    std::string relPath;
    bool deleted = false;
};

// Headless project asset indexer, search/filter engine, safe file ops, and hot-reload poller.
class AssetDatabase {
public:
    void setRoots(std::vector<std::string> rootDirs);
    const std::vector<std::string>& roots() const { return roots_; }

    void scan();
    std::vector<AssetChange> pollHotReload();

    const std::vector<AssetEntry>& entries() const { return entries_; }
    std::vector<const AssetEntry*> childrenOf(const std::string& parentRelPath) const;
    std::vector<const AssetEntry*> search(const std::string& query,
                                          AssetType filter = AssetType::Other,
                                          bool useFilter = false) const;
    const AssetEntry* findByRelPath(const std::string& relPath) const;

    // Safe filesystem operations (automatically re-scans on success).
    bool createFolder(const std::string& parentRelPath, const std::string& folderName, std::string* err = nullptr);
    bool renameAsset(const std::string& relPath, const std::string& newName, std::string* err = nullptr);
    bool duplicateAsset(const std::string& relPath, std::string* outNewRelPath = nullptr, std::string* err = nullptr);
    bool deleteAsset(const std::string& relPath, std::string* err = nullptr);

    static AssetType classifyPath(const std::string& relPath, bool isDir);
    static uint64_t hashPath(const std::string& relPath);

private:
    std::vector<std::string> roots_ = {"assets", "docs/blueprints"};
    std::vector<AssetEntry> entries_;
    std::unordered_map<std::string, size_t> indexByRelPath_;
    std::unordered_map<std::string, int64_t> lastWriteByRelPath_;

    void indexRecursive(const std::string& rootDir);
};

} // namespace mega::editor
