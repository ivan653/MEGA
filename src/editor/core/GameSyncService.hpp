#pragma once

#include "world/gen/TileSetConfig.hpp"
#include <filesystem>
#include <string>
#include <vector>

namespace mega::editor {

struct GameApplyResult {
    bool ok = false;
    std::string canonicalTilesetPath;
    std::vector<std::string> updatedConfigs;
    std::string error;
    int warningCount = 0;
    bool isInfiniteMacro = false;
};

struct GameResetResult {
    bool ok = false;
    std::vector<std::string> updatedConfigs;
    std::string error;
};

// Resolves the MEGA project root by walking up from startDir (at most 3 levels) looking for CMakeLists.txt + src/.
std::filesystem::path resolveProjectRoot(
    const std::filesystem::path& startDir = std::filesystem::current_path());

// Returns the canonical assets/world_gen directory under projectRoot.
std::string resolveCanonicalTilesetDir(const std::filesystem::path& projectRoot);

// Discovers all target mega.cfg paths under projectRoot (e.g. build/mega.cfg and root mega.cfg)
// so Apply to Game never leaves one CWD's mega.cfg pointing at a stale tileset.
std::vector<std::string> discoverGameConfigPaths(const std::filesystem::path& projectRoot);

// Reads discovered mega.cfg files (preferring build/mega.cfg) and returns the first existing
// world_gen_config JSON path (resolved to an absolute path), or empty string if none is active.
std::string findActiveWorldGenConfig(const std::filesystem::path& projectRoot);

// Atomically writes a TileSetConfig JSON via a sibling .tmp file + rename so readers never see partial files.
bool saveTileSetAtomically(const std::string& path, const TileSetConfig& cfg, std::string* outError = nullptr);

// Validates cfg, saves it atomically to tilesetPath, and updates world_gen_config in every configPath.
GameApplyResult applyTilesetToGame(const TileSetConfig& cfg,
                                   const std::string& tilesetPath,
                                   const std::vector<std::string>& configPaths);

// Clears world_gen_config in every configPath so the game reverts to built-in procedural biomes.
GameResetResult resetGameToBuiltInBiomes(const std::vector<std::string>& configPaths);

} // namespace mega::editor
