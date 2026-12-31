#include "editor/core/AssetDatabase.hpp"
#include <algorithm>
#include <cctype>
#include <filesystem>

namespace fs = std::filesystem;

namespace mega::editor {

namespace {

std::string toLowerCopy(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

std::string normalizeRelPath(const fs::path& p) {
    std::string s = p.generic_string();
    while (s.size() >= 2 && s[0] == '.' && s[1] == '/') s.erase(0, 2);
    while (!s.empty() && s.back() == '/') s.pop_back();
    return s;
}

int64_t fileTimeToNs(const fs::file_time_type& ft) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(ft.time_since_epoch()).count();
}

} // namespace

const char* assetTypeName(AssetType t) {
    switch (t) {
        case AssetType::Folder:         return "Folder";
        case AssetType::TilesetJson:    return "Tileset";
        case AssetType::BiomeJson:      return "Biome";
        case AssetType::BlueprintJson:  return "Blueprint";
        case AssetType::AnimPresetJson: return "AnimPreset";
        case AssetType::ModelObj:       return "Model";
        case AssetType::MaterialMtl:    return "Material";
        case AssetType::TexturePng:     return "Texture";
        case AssetType::ShaderGlsl:     return "Shader";
        case AssetType::AudioWav:       return "Audio";
        case AssetType::ConfigCfg:      return "Config";
        case AssetType::Other:          return "File";
    }
    return "File";
}

uint64_t AssetDatabase::hashPath(const std::string& relPath) {
    // FNV-1a 64-bit
    uint64_t h = 14695981039346656037ULL;
    for (unsigned char c : relPath) {
        h ^= static_cast<uint64_t>(c);
        h *= 1099511628211ULL;
    }
    return h;
}

AssetType AssetDatabase::classifyPath(const std::string& relPath, bool isDir) {
    if (isDir) return AssetType::Folder;
    std::string low = toLowerCopy(relPath);
    std::string ext = toLowerCopy(fs::path(relPath).extension().string());

    if (ext == ".json") {
        if (low.find("biome") != std::string::npos) return AssetType::BiomeJson;
        if (low.find("blueprint") != std::string::npos) return AssetType::BlueprintJson;
        if (low.find("anim") != std::string::npos) return AssetType::AnimPresetJson;
        return AssetType::TilesetJson;
    }
    if (ext == ".obj") return AssetType::ModelObj;
    if (ext == ".mtl") return AssetType::MaterialMtl;
    if (ext == ".png" || ext == ".jpg" || ext == ".jpeg") return AssetType::TexturePng;
    if (ext == ".glsl" || ext == ".vert" || ext == ".frag") return AssetType::ShaderGlsl;
    if (ext == ".wav" || ext == ".ogg") return AssetType::AudioWav;
    if (ext == ".cfg" || ext == ".ini") return AssetType::ConfigCfg;
    return AssetType::Other;
}

void AssetDatabase::setRoots(std::vector<std::string> rootDirs) {
    roots_ = std::move(rootDirs);
}

void AssetDatabase::scan() {
    entries_.clear();
    indexByRelPath_.clear();
    lastWriteByRelPath_.clear();

    for (const auto& root : roots_) {
        indexRecursive(root);
    }

    std::sort(entries_.begin(), entries_.end(), [](const AssetEntry& a, const AssetEntry& b) {
        if (a.isDirectory != b.isDirectory) return a.isDirectory > b.isDirectory;
        return a.relPath < b.relPath;
    });

    for (size_t i = 0; i < entries_.size(); ++i) {
        indexByRelPath_[entries_[i].relPath] = i;
        if (!entries_[i].isDirectory) {
            lastWriteByRelPath_[entries_[i].relPath] = entries_[i].lastWriteNs;
        }
    }
}

void AssetDatabase::indexRecursive(const std::string& rootDir) {
    std::error_code ec;
    fs::path rootPath(rootDir);
    if (!fs::exists(rootPath, ec) || !fs::is_directory(rootPath, ec)) return;

    std::string rootRel = normalizeRelPath(rootPath);
    AssetEntry rootEntry;
    rootEntry.id = hashPath(rootRel);
    rootEntry.relPath = rootRel;
    rootEntry.fullPath = rootPath.string();
    rootEntry.name = rootPath.filename().string();
    if (rootEntry.name.empty()) rootEntry.name = rootRel;
    rootEntry.parentRelPath = "";
    rootEntry.type = AssetType::Folder;
    rootEntry.isDirectory = true;
    entries_.push_back(std::move(rootEntry));

    for (auto it = fs::recursive_directory_iterator(rootPath, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        const fs::path& p = it->path();
        std::string rel = normalizeRelPath(p);
        if (rel.empty()) continue;

        bool isDir = it->is_directory(ec);
        AssetEntry e;
        e.id = hashPath(rel);
        e.relPath = rel;
        e.fullPath = p.string();
        e.name = p.filename().string();
        e.extension = isDir ? "" : toLowerCopy(p.extension().string());
        e.parentRelPath = normalizeRelPath(p.parent_path());
        e.isDirectory = isDir;
        e.type = classifyPath(rel, isDir);
        if (!isDir) {
            e.fileSize = it->file_size(ec);
            auto ft = it->last_write_time(ec);
            if (!ec) e.lastWriteNs = fileTimeToNs(ft);
        }
        entries_.push_back(std::move(e));
    }
}

std::vector<AssetChange> AssetDatabase::pollHotReload() {
    auto oldMap = lastWriteByRelPath_;
    scan();

    std::vector<AssetChange> changes;
    for (const auto& [path, newNs] : lastWriteByRelPath_) {
        auto it = oldMap.find(path);
        if (it == oldMap.end() || it->second != newNs) {
            changes.push_back({path, false});
        }
    }
    for (const auto& [path, oldNs] : oldMap) {
        (void)oldNs;
        if (lastWriteByRelPath_.find(path) == lastWriteByRelPath_.end()) {
            changes.push_back({path, true});
        }
    }
    return changes;
}

std::vector<const AssetEntry*> AssetDatabase::childrenOf(const std::string& parentRelPath) const {
    std::vector<const AssetEntry*> out;
    for (const auto& e : entries_) {
        if (e.parentRelPath == parentRelPath) {
            out.push_back(&e);
        }
    }
    return out;
}

std::vector<const AssetEntry*> AssetDatabase::search(const std::string& query,
                                                     AssetType filter,
                                                     bool useFilter) const {
    std::string q = toLowerCopy(query);
    std::vector<const AssetEntry*> out;
    for (const auto& e : entries_) {
        if (e.isDirectory) continue;
        if (useFilter && e.type != filter) continue;
        if (!q.empty()) {
            std::string hay = toLowerCopy(e.relPath);
            if (hay.find(q) == std::string::npos) continue;
        }
        out.push_back(&e);
    }
    return out;
}

const AssetEntry* AssetDatabase::findByRelPath(const std::string& relPath) const {
    auto it = indexByRelPath_.find(relPath);
    if (it == indexByRelPath_.end()) return nullptr;
    return &entries_[it->second];
}

bool AssetDatabase::createFolder(const std::string& parentRelPath, const std::string& folderName, std::string* err) {
    if (folderName.empty() || folderName.find('/') != std::string::npos || folderName.find("..") != std::string::npos) {
        if (err) *err = "Invalid folder name";
        return false;
    }
    std::error_code ec;
    fs::path target = fs::path(parentRelPath) / folderName;
    if (!fs::create_directories(target, ec) && ec) {
        if (err) *err = ec.message();
        return false;
    }
    scan();
    return true;
}

bool AssetDatabase::renameAsset(const std::string& relPath, const std::string& newName, std::string* err) {
    if (newName.empty() || newName.find('/') != std::string::npos || newName.find("..") != std::string::npos) {
        if (err) *err = "Invalid new name";
        return false;
    }
    const AssetEntry* entry = findByRelPath(relPath);
    if (!entry) {
        if (err) *err = "Asset not found";
        return false;
    }
    fs::path oldP(entry->fullPath);
    fs::path newP = oldP.parent_path() / newName;
    std::error_code ec;
    fs::rename(oldP, newP, ec);
    if (ec) {
        if (err) *err = ec.message();
        return false;
    }
    scan();
    return true;
}

bool AssetDatabase::duplicateAsset(const std::string& relPath, std::string* outNewRelPath, std::string* err) {
    const AssetEntry* entry = findByRelPath(relPath);
    if (!entry || entry->isDirectory) {
        if (err) *err = "Only regular files can be duplicated";
        return false;
    }
    fs::path src(entry->fullPath);
    std::string stem = src.stem().string();
    std::string ext = src.extension().string();
    fs::path dst;
    std::error_code ec;
    for (int i = 1; i < 1000; ++i) {
        dst = src.parent_path() / (stem + "_copy" + std::to_string(i) + ext);
        if (!fs::exists(dst, ec)) break;
    }
    fs::copy_file(src, dst, ec);
    if (ec) {
        if (err) *err = ec.message();
        return false;
    }
    if (outNewRelPath) *outNewRelPath = normalizeRelPath(dst);
    scan();
    return true;
}

bool AssetDatabase::deleteAsset(const std::string& relPath, std::string* err) {
    const AssetEntry* entry = findByRelPath(relPath);
    if (!entry) {
        if (err) *err = "Asset not found";
        return false;
    }
    std::error_code ec;
    fs::remove_all(fs::path(entry->fullPath), ec);
    if (ec) {
        if (err) *err = ec.message();
        return false;
    }
    scan();
    return true;
}

} // namespace mega::editor
