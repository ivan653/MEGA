#pragma once

#include "world/WorldGrid.hpp"
#include <cstdint>

namespace mega {

enum class BiomeType : uint8_t {
    UtilityComplex = 0,
    IndustrialFoundry,
    ReactorCore,
    HabitationHoneycomb,
    CorrosionSewers,
    BioMechanicalRift,
    MonumentalAtrium,
    Downtown,
    COUNT
};

struct BiomePalette {
    BiomeType type;
    const char* name;
    BlockType wallBlock;
    BlockType floorBlock;
    BlockType ceilingBlock;
    BlockType trimBlock;
    BlockType bridgeBlock;
    uint8_t ambientR, ambientG, ambientB;
    uint8_t lampR, lampG, lampB;
    BiomeFogConfig defaultFog;
};

inline const BiomePalette& getBiomePalette(BiomeType b) {
    static constexpr BiomePalette PALETTES[] = {
        {
            BiomeType::UtilityComplex, "UTILITY COMPLEX",
            BlockType::Concrete, BlockType::TechPanel, BlockType::DarkSteel,
            BlockType::RustPlate, BlockType::Grate,
            18, 22, 28,    // Dark cold ambient
            185, 225, 255, // Blue-white wall lamps
            {4.0f, 95.0f, 0.032f}
        },
        {
            BiomeType::IndustrialFoundry, "INDUSTRIAL FOUNDRY",
            BlockType::RustPlate, BlockType::TechPanel, BlockType::DarkSteel,
            BlockType::HazardStripe, BlockType::Grate,
            24, 20, 18,
            255, 175, 95,
            {6.0f, 110.0f, 0.028f}
        },
        {
            BiomeType::ReactorCore, "REACTOR CORE",
            BlockType::TechPanel, BlockType::DarkSteel, BlockType::DarkSteel,
            BlockType::HazardStripe, BlockType::Grate,
            16, 24, 30,
            90, 235, 255,
            {8.0f, 120.0f, 0.025f}
        },
        {
            BiomeType::HabitationHoneycomb, "HABITATION HONEYCOMB",
            BlockType::Concrete, BlockType::TechPanel, BlockType::DarkSteel,
            BlockType::DarkSteel, BlockType::Concrete,
            22, 22, 24,
            215, 230, 255,
            {4.0f, 90.0f, 0.032f}
        },
        {
            BiomeType::CorrosionSewers, "CORROSION SEWERS",
            BlockType::RustPlate, BlockType::RustPlate, BlockType::Concrete,
            BlockType::HazardStripe, BlockType::Grate,
            16, 22, 16,
            145, 240, 85,
            {3.0f, 65.0f, 0.042f}
        },
        {
            BiomeType::BioMechanicalRift, "BIO-MECHANICAL RIFT",
            BlockType::BioWall, BlockType::DarkSteel, BlockType::BioWall,
            BlockType::RustPlate, BlockType::Grate,
            24, 14, 16,
            255, 85, 75,
            {4.0f, 80.0f, 0.036f}
        },
        {
            BiomeType::MonumentalAtrium, "MONUMENTAL ATRIUM",
            BlockType::DarkSteel, BlockType::TechPanel, BlockType::DarkSteel,
            BlockType::TechPanel, BlockType::Grate,
            20, 22, 28,
            200, 225, 255,
            {15.0f, 180.0f, 0.014f}
        },
        {
            BiomeType::Downtown, "DOWNTOWN",
            BlockType::Concrete, BlockType::TechPanel, BlockType::Concrete,
            BlockType::DarkSteel, BlockType::Grate,
            16, 20, 26,
            200, 230, 255,
            {20.0f, 210.0f, 0.011f}
        }
    };
    return PALETTES[static_cast<size_t>(b) % static_cast<size_t>(BiomeType::COUNT)];
}

inline BiomeFogConfig getBiomeFog(BiomeType b, const GameSettings& s) {
    switch (b) {
        case BiomeType::UtilityComplex:      return s.fogUtility;
        case BiomeType::IndustrialFoundry:   return s.fogFoundry;
        case BiomeType::ReactorCore:         return s.fogReactor;
        case BiomeType::HabitationHoneycomb: return s.fogHabitation;
        case BiomeType::CorrosionSewers:     return s.fogSewers;
        case BiomeType::BioMechanicalRift:   return s.fogBioRift;
        case BiomeType::MonumentalAtrium:    return s.fogAtrium;
        case BiomeType::Downtown:            return s.fogDowntown;
        default:                             return {s.fogStart, s.fogEnd, s.fogDensity};
    }
}

} // namespace mega
