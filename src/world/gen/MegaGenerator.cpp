#include "world/gen/MegaGenerator.hpp"
#include "world/gen/DowntownInternal.hpp"
#include "world/gen/GeneratorInternal.hpp"
#include "world/gen/ModularTileGenerator.hpp"
#include "world/gen/TileSetConfig.hpp"
#include "world/gen/UtilityMacroPlan.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <utility>
#include <vector>

namespace mega {

namespace {

template <typename T>
void eraseFarRegionEntries(std::vector<T>& vec, int rx, int rz, int keepRadius) {
    vec.erase(
        std::remove_if(vec.begin(), vec.end(),
                       [&](const T& item) {
                           return std::abs(item.regX - rx) > keepRadius ||
                                  std::abs(item.regZ - rz) > keepRadius;
                       }),
        vec.end());
}

} // namespace

void MegaGenerator::generateRegion(MegaResult& state, int regX, int regZ,
                                   const GameSettings& settings) {
    if (state.activeBiome == BiomeType::Downtown) {
        if (state.loadedRegions.count({regX, regZ}) > 0) return;
        state.loadedRegions.insert({regX, regZ});
        downtown::generateDowntownRegion(state, regX, regZ, settings);
        return;
    }

    if (!isInsideUtilityBiome(regX, regZ)) {
        // Infinite outer UtilityComplex streaming: no hard cap at 1.4km!
    }
    if (state.loadedRegions.count({regX, regZ}) > 0) return;
    state.loadedRegions.insert({regX, regZ});

    auto hatchRooms = gen_detail::generateUtilityComplexRegion(state, regX, regZ, settings);
    gen_detail::generateSewerBiomeRegion(state, regX, regZ, hatchRooms, settings);

    if (state.utilityMacroPlan &&
        regX == state.utilityMacroPlan->starterRoom.regX &&
        regZ == state.utilityMacroPlan->starterRoom.regZ) {
        gen_detail::buildStarterRoom(state, settings);
    }
}

bool MegaGenerator::updateInfiniteStream(MegaResult& state, const Vec3& playerPos,
                                         const GameSettings& settings) {
    if (state.isCustomTileSet) {
        return false;
    }
    int rx = WorldGrid::floorDiv(static_cast<int>(std::floor(playerPos.x)), cfg::REGION_SIZE);
    int rz = WorldGrid::floorDiv(static_cast<int>(std::floor(playerPos.z)), cfg::REGION_SIZE);
    state.currentRegX = rx;
    state.currentRegZ = rz;

    bool changed = false;
    int R = settings.streamRadius;
    for (int dz = -R; dz <= R; ++dz) {
        for (int dx = -R; dx <= R; ++dx) {
            int nx = rx + dx;
            int nz = rz + dz;
            if (state.loadedRegions.count({nx, nz}) == 0) {
                generateRegion(state, nx, nz, settings);
                changed = true;
            }
        }
    }

    // Unload regions outside keepRadius = R + 1
    int keepRadius = R + 1;
    std::vector<std::pair<int, int>> toUnload;
    for (const auto& reg : state.loadedRegions) {
        if (std::abs(reg.first - rx) > keepRadius || std::abs(reg.second - rz) > keepRadius) {
            toUnload.push_back(reg);
        }
    }

    if (!toUnload.empty()) {
        for (const auto& reg : toUnload) {
            state.loadedRegions.erase(reg);
        }
        state.world.unloadFarRegions(rx, rz, keepRadius);
        eraseFarRegionEntries(state.pointLights, rx, rz, keepRadius);
        eraseFarRegionEntries(state.corridors, rx, rz, keepRadius);
        eraseFarRegionEntries(state.lockers, rx, rz, keepRadius);
        eraseFarRegionEntries(state.cabinets, rx, rz, keepRadius);
        eraseFarRegionEntries(state.roomDoors, rx, rz, keepRadius);
        eraseFarRegionEntries(state.poiRoomDoors, rx, rz, keepRadius);
        eraseFarRegionEntries(state.hatchRoomDoors, rx, rz, keepRadius);
        eraseFarRegionEntries(state.sewerDoors, rx, rz, keepRadius);
        eraseFarRegionEntries(state.hatches, rx, rz, keepRadius);
        eraseFarRegionEntries(state.ladders, rx, rz, keepRadius);
        eraseFarRegionEntries(state.sewerTunnels, rx, rz, keepRadius);
        eraseFarRegionEntries(state.mossPatches, rx, rz, keepRadius);
        eraseFarRegionEntries(state.ratBurrows, rx, rz, keepRadius);
        eraseFarRegionEntries(state.lootSurfaces, rx, rz, keepRadius);
        eraseFarRegionEntries(state.utilityPoiRooms, rx, rz, keepRadius);
        eraseFarRegionEntries(state.pipeHazards, rx, rz, keepRadius);
        changed = true;
    }

    return changed;
}

MegaResult MegaGenerator::generateBiome(BiomeType biome, uint64_t seed, const GameSettings& settings) {
    auto t0 = std::chrono::steady_clock::now();
    MegaResult res(biome);
    res.seed = seed;
    if (biome == BiomeType::Downtown) {
        // Spawn player on the 10m sidewalk of Street 0 looking down the 30m roadway
        res.spawnPos = {45.0f, 1.0f, 65.0f};
    } else {
        auto plan = std::make_shared<UtilityMacroPlan>(buildUtilityMacroPlan(seed, settings));
        res.utilityMacroDistrictsCreated = plan->districtsCreated;
        res.utilityMacroCheckpointsCreated = plan->checkpointsCreated;
        res.spawnPos = plan->starterRoom.spawnPos;
        res.utilityMacroPlan = std::move(plan);
    }

    // Generate initial active region window around spawn
    updateInfiniteStream(res, res.spawnPos, settings);

    auto t1 = std::chrono::steady_clock::now();
    res.generationMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return res;
}

MegaResult MegaGenerator::generateFromTileSet(const TileSetConfig& cfg,
                                              uint64_t seed,
                                              const GameSettings& settings,
                                              const HeightMapOverride* heightOverride) {
    if ((cfg.regionGeneratorId == "downtown_macro" ||
         cfg.regionGeneratorId == "utility_macro" ||
         cfg.regionGeneratorId == "sewer_macro") && heightOverride == nullptr) {
        // Keep full infinite region streaming active for in-game macro biomes,
        // while preserving cfg so room generators apply all user edits from mega_editor!
        auto t0 = std::chrono::steady_clock::now();
        BiomeType bType = (cfg.regionGeneratorId == "downtown_macro")
                              ? BiomeType::Downtown
                              : BiomeType::UtilityComplex;
        MegaResult res(bType);
        res.seed = seed;
        res.spawnPos = (bType == BiomeType::Downtown)
                           ? Vec3{45.0f, 1.0f, 65.0f}
                           : Vec3{58.0f, static_cast<float>(gen_detail::FLOOR_Y), 58.2f};
        if (bType != BiomeType::Downtown) {
            auto plan = std::make_shared<UtilityMacroPlan>(buildUtilityMacroPlan(seed, settings));
            res.utilityMacroDistrictsCreated = plan->districtsCreated;
            res.utilityMacroCheckpointsCreated = plan->checkpointsCreated;
            res.spawnPos = plan->starterRoom.spawnPos;
            res.utilityMacroPlan = std::move(plan);
        }
        res.activeTileSet = std::make_shared<TileSetConfig>(cfg);
        updateInfiniteStream(res, res.spawnPos, settings);
        auto t1 = std::chrono::steady_clock::now();
        res.generationMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
        return res;
    }
    MegaResult res = ModularTileGenerator::generate(cfg, seed, settings, heightOverride).result;
    res.isCustomTileSet = true;
    return res;
}

MegaResult MegaGenerator::generate(uint64_t seed, const GameSettings& settings) {
    if (!settings.worldGenConfigPath.empty()) {
        TileSetConfig customCfg;
        std::string loadedPath;
        if (loadTileSetFromJson(settings.worldGenConfigPath, customCfg)) {
            loadedPath = settings.worldGenConfigPath;
        } else if (loadTileSetFromJson("../" + settings.worldGenConfigPath, customCfg)) {
            loadedPath = "../" + settings.worldGenConfigPath;
        }
        if (!loadedPath.empty()) {
            std::cout << "[WorldGen] Loaded world_gen_config: " << loadedPath
                      << " (regionGeneratorId=" << (customCfg.regionGeneratorId.empty() ? "flow_graph" : customCfg.regionGeneratorId)
                      << ", tiles=" << customCfg.tiles.size()
                      << ", pinned=" << customCfg.pinnedTiles.size() << ")\n";
            return generateFromTileSet(customCfg, seed, settings);
        }
        std::cerr << "[WorldGen] Warning: failed to load world_gen_config '"
                  << settings.worldGenConfigPath << "', falling back to built-in biome.\n";
    }
    BiomeType biome = (settings.startBiome == "downtown")
                          ? BiomeType::Downtown
                          : BiomeType::UtilityComplex;
    return generateBiome(biome, seed, settings);
}

} // namespace mega
