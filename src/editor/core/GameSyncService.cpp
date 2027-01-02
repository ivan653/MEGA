#include "editor/core/GameSyncService.hpp"
#include "core/Config.hpp"
#include "editor/core/TileValidator.hpp"
#include <algorithm>
#include <system_error>

namespace mega::editor {

namespace {

bool isMacroGeneratorId(const std::string& id) {
    return id == "utility_macro" || id == "downtown_macro" || id == "sewer_macro";
}

std::string normalizeAbsolutePath(const std::filesystem::path& p) {
    std::error_code ec;
    auto absP = std::filesystem::weakly_canonical(p, ec);
    if (!ec && !absP.empty()) {
        return absP.string();
    }
    ec.clear();
    absP = std::filesystem::absolute(p, ec);
    if (!ec && !absP.empty()) {
        return absP.lexically_normal().string();
    }
    return p.lexically_normal().string();
}

} // namespace

std::filesystem::path resolveProjectRoot(const std::filesystem::path& startDir) {
    std::error_code ec;
    std::filesystem::path cur = std::filesystem::weakly_canonical(startDir, ec);
    if (ec || cur.empty()) cur = startDir;

    std::filesystem::path probe = cur;
    for (int depth = 0; depth < 4; ++depth) {
        bool hasCmake = std::filesystem::exists(probe / "CMakeLists.txt", ec);
        bool hasSrc = std::filesystem::is_directory(probe / "src", ec);
        if (hasCmake && hasSrc) {
            return probe;
        }
        if (!probe.has_parent_path() || probe.parent_path() == probe) break;
        probe = probe.parent_path();
    }
    return cur;
}

std::string resolveCanonicalTilesetDir(const std::filesystem::path& projectRoot) {
    return (projectRoot / "assets" / "world_gen").lexically_normal().string();
}

std::vector<std::string> discoverGameConfigPaths(const std::filesystem::path& projectRoot) {
    std::error_code ec;
    std::vector<std::string> result;
    auto addUnique = [&](const std::filesystem::path& p) {
        std::string norm = normalizeAbsolutePath(p);
        if (std::find(result.begin(), result.end(), norm) == result.end()) {
            result.push_back(norm);
        }
    };

    std::filesystem::path buildCfg = projectRoot / "build" / "mega.cfg";
    std::filesystem::path rootCfg = projectRoot / "mega.cfg";

    if (std::filesystem::exists(buildCfg, ec)) {
        addUnique(buildCfg);
    }
    ec.clear();
    if (std::filesystem::exists(rootCfg, ec)) {
        addUnique(rootCfg);
    }

    if (result.empty()) {
        ec.clear();
        if (std::filesystem::is_directory(projectRoot / "build", ec)) {
            addUnique(buildCfg);
        } else {
            addUnique(rootCfg);
        }
    }
    return result;
}

std::string findActiveWorldGenConfig(const std::filesystem::path& projectRoot) {
    std::error_code ec;
    auto cfgPaths = discoverGameConfigPaths(projectRoot);
    for (const auto& cfgFile : cfgPaths) {
        if (!std::filesystem::exists(cfgFile, ec)) continue;
        GameSettings gs = GameSettings::loadOrCreate(cfgFile);
        if (gs.worldGenConfigPath.empty()) continue;

        std::filesystem::path raw(gs.worldGenConfigPath);
        if (raw.is_absolute() && std::filesystem::exists(raw, ec)) {
            return normalizeAbsolutePath(raw);
        }
        ec.clear();
        std::filesystem::path relToCfg = std::filesystem::path(cfgFile).parent_path() / raw;
        if (std::filesystem::exists(relToCfg, ec)) {
            return normalizeAbsolutePath(relToCfg);
        }
        ec.clear();
        std::filesystem::path relToRoot = projectRoot / raw;
        if (std::filesystem::exists(relToRoot, ec)) {
            return normalizeAbsolutePath(relToRoot);
        }
    }
    return "";
}

bool saveTileSetAtomically(const std::string& path, const TileSetConfig& cfg, std::string* outError) {
    if (path.empty()) {
        if (outError) *outError = "Tileset path is empty";
        return false;
    }
    std::filesystem::path target(path);
    std::error_code ec;
    if (target.has_parent_path()) {
        std::filesystem::create_directories(target.parent_path(), ec);
        if (ec) {
            if (outError) *outError = "Failed to create directory: " + ec.message();
            return false;
        }
    }

    std::filesystem::path tmpPath = target;
    tmpPath += ".tmp";

    std::string saveErr;
    if (!saveTileSetToJson(tmpPath.string(), cfg, &saveErr)) {
        std::filesystem::remove(tmpPath, ec);
        if (outError) *outError = saveErr;
        return false;
    }

    std::filesystem::rename(tmpPath, target, ec);
    if (ec) {
        std::error_code rmEc;
        std::filesystem::remove(tmpPath, rmEc);
        if (outError) *outError = "Atomic rename failed: " + ec.message();
        return false;
    }
    return true;
}

GameApplyResult applyTilesetToGame(const TileSetConfig& cfg,
                                   const std::string& tilesetPath,
                                   const std::vector<std::string>& configPaths) {
    GameApplyResult res;
    res.isInfiniteMacro = isMacroGeneratorId(cfg.regionGeneratorId);

    if (tilesetPath.empty()) {
        res.error = "Tileset path is empty";
        return res;
    }
    if (configPaths.empty()) {
        res.error = "No target mega.cfg paths specified";
        return res;
    }

    auto diags = validateTileSetDiagnostics(cfg);
    for (const auto& d : diags) {
        if (d.severity == DiagnosticSeverity::Error) {
            res.error = "Validation error: " + d.message;
            return res;
        }
        if (d.severity == DiagnosticSeverity::Warning) {
            res.warningCount++;
        }
    }

    res.canonicalTilesetPath = normalizeAbsolutePath(tilesetPath);
    std::string ioErr;
    if (!saveTileSetAtomically(res.canonicalTilesetPath, cfg, &ioErr)) {
        res.error = "Failed to save tileset: " + ioErr;
        return res;
    }

    for (const auto& cfgFile : configPaths) {
        std::filesystem::path cfgP(cfgFile);
        std::error_code ec;
        if (cfgP.has_parent_path()) {
            std::filesystem::create_directories(cfgP.parent_path(), ec);
        }
        GameSettings gs = GameSettings::loadOrCreate(cfgFile);
        gs.worldGenConfigPath = res.canonicalTilesetPath;
        if (!gs.saveUserPreferences(cfgFile)) {
            res.error = "Failed to update " + cfgFile;
            return res;
        }
        res.updatedConfigs.push_back(cfgFile);
    }

    res.ok = true;
    return res;
}

GameResetResult resetGameToBuiltInBiomes(const std::vector<std::string>& configPaths) {
    GameResetResult res;
    if (configPaths.empty()) {
        res.error = "No target mega.cfg paths specified";
        return res;
    }
    for (const auto& cfgFile : configPaths) {
        GameSettings gs = GameSettings::loadOrCreate(cfgFile);
        gs.worldGenConfigPath.clear();
        if (!gs.saveUserPreferences(cfgFile)) {
            res.error = "Failed to update " + cfgFile;
            return res;
        }
        res.updatedConfigs.push_back(cfgFile);
    }
    res.ok = true;
    return res;
}

} // namespace mega::editor
