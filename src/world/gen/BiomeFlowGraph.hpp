#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace mega {

// Spectrum of architectural order vs randomness for a Cluster:
// - StrictSequence:  exact ordered chain (e.g. Locker Room -> Break Room -> Workshop)
// - SemiStructured:  ordered chain + optional side-room branches & slight turns
// - OrganicChaotic:  free branching cluster from a room pool within a room budget
// - PrefabCluster:   pre-authored fixed room arrangement placed as a unit off the tunnel
enum class ClusterStructureMode : uint8_t {
    StrictSequence = 0,
    SemiStructured = 1,
    OrganicChaotic = 2,
    PrefabCluster  = 3
};

enum class BranchSideMode : uint8_t {
    Both  = 0,
    Left  = 1,
    Right = 2
};

struct ClusterStageDef {
    std::string name = "Stage";
    std::vector<std::string> allowedTileIds; // Pool of valid tiles for this stage (picked randomly if >1)
    int minCount = 1;
    int maxCount = 1;
    std::vector<std::string> sideTileIds;    // Optional side-rooms attached to this stage (SemiStructured)
    float sideBranchChance = 0.0f;           // 0..1 chance to spawn a side room off this stage
};

struct PrefabClusterRoom {
    std::string tileTypeId;
    int relX = 0;
    int relZ = 0;
    int rotation90 = 0;
};

struct ClusterDef {
    std::string id = "cluster_1";
    std::string name = "New Cluster";
    float colorR = 0.28f;
    float colorG = 0.72f;
    float colorB = 0.48f;
    ClusterStructureMode mode = ClusterStructureMode::StrictSequence;
    float chaos = 0.20f; // 0 = straight & rigid, 1 = winding & varied

    // StrictSequence / SemiStructured ordered chain
    std::vector<ClusterStageDef> stages;

    // OrganicChaotic room pool & budget
    std::vector<std::string> organicRoomPool;
    int organicRoomBudget = 6;

    // PrefabCluster fixed arrangement
    std::vector<PrefabClusterRoom> prefabRooms;
};

struct SpineBranchRule {
    std::string name = "Side Branch";
    bool enabled = true;
    float chance = 0.40f;                    // Probability per eligible spine segment
    BranchSideMode side = BranchSideMode::Both;
    int minSpacing = 2;                      // Minimum spine segments between triggers of this rule
    int maxInstances = 4;                    // Maximum times this branch can spawn
    bool viaSubTunnel = true;                // Carve a secondary tunnel before entering the cluster
    int subTunnelLength = 8;                 // Length of secondary tunnel in meters (4..24)
    int subTunnelWidth = 4;                  // Width of secondary tunnel (3..6)
    std::string targetClusterId;             // Target ClusterDef::id (preferred)
    std::string targetTileId;                // Or single TileTypeDef::id if targetClusterId is empty
};

struct BiomeFlowGraph {
    bool enabled = false;
    int spineLength = 10;                    // Number of main tunnel segments (3..32)
    int spineSegmentMeters = 10;             // Length per spine segment (6..20)
    int spineWidth = 5;                      // Main tunnel width (3..8)
    int spineHeight = 4;                     // Main tunnel height (3..7)
    float spineTurnChance = 0.22f;           // 0 = straight tunnel, 0.5 = meandering industrial artery
    std::vector<SpineBranchRule> branchRules;
    std::vector<ClusterDef> clusters;

    const ClusterDef* findCluster(const std::string& id) const {
        for (const auto& c : clusters) {
            if (c.id == id) return &c;
        }
        return nullptr;
    }
};

// Creates a clean, well-structured default UtilityComplex BiomeFlowGraph:
// Main Tunnel -> Staff & Workshop Wing (Strict: Break Room -> Control Post -> Workshop),
// Thermal Core (SemiStructured: Boiler Hall -> Transformer + side rooms),
// Cargo Storage Bay (OrganicChaotic rack warehouse cluster).
BiomeFlowGraph createDefaultUtilityFlowGraph();

const char* clusterModeName(ClusterStructureMode m);
const char* branchSideName(BranchSideMode s);

} // namespace mega
