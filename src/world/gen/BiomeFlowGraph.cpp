#include "world/gen/BiomeFlowGraph.hpp"

namespace mega {

const char* clusterModeName(ClusterStructureMode m) {
    switch (m) {
        case ClusterStructureMode::StrictSequence: return "Strict Sequence";
        case ClusterStructureMode::SemiStructured: return "Semi-Structured";
        case ClusterStructureMode::OrganicChaotic: return "Organic / Chaotic";
        case ClusterStructureMode::PrefabCluster:  return "Prefab Cluster";
    }
    return "Strict Sequence";
}

const char* branchSideName(BranchSideMode s) {
    switch (s) {
        case BranchSideMode::Both:  return "Left & Right";
        case BranchSideMode::Left:  return "Left Only";
        case BranchSideMode::Right: return "Right Only";
    }
    return "Left & Right";
}

BiomeFlowGraph createDefaultUtilityFlowGraph() {
    BiomeFlowGraph g;
    g.enabled = true;
    g.spineLength = 10;
    g.spineSegmentMeters = 10;
    g.spineWidth = 5;
    g.spineHeight = 4;
    g.spineTurnChance = 0.20f;

    // Cluster 1: Staff & Workshop Wing (Strict Logical Progression: Break/Lockers -> Control -> Workshop)
    {
        ClusterDef c;
        c.id = "staff_workshop_wing";
        c.name = "Staff & Workshop Wing";
        c.colorR = 0.25f; c.colorG = 0.78f; c.colorB = 0.52f;
        c.mode = ClusterStructureMode::StrictSequence;
        c.chaos = 0.15f;
        c.stages = {
            {"1. Staff Locker / Break", {"utility_break_room"},   1, 1, {}, 0.0f},
            {"2. Security Control",     {"utility_control_room"}, 1, 1, {}, 0.0f},
            {"3. Machine Workshop",     {"utility_workshop"},     1, 2, {}, 0.0f}
        };
        g.clusters.push_back(std::move(c));
    }

    // Cluster 2: Thermal Boiler Core (Semi-Structured: Boiler Hall -> Transformer + optional side utility)
    {
        ClusterDef c;
        c.id = "thermal_boiler_core";
        c.name = "Thermal Boiler Core";
        c.colorR = 0.90f; c.colorG = 0.52f; c.colorB = 0.22f;
        c.mode = ClusterStructureMode::SemiStructured;
        c.chaos = 0.30f;
        c.stages = {
            {"1. Main Boiler Hall", {"utility_boiler_hall"}, 1, 1, {"utility_control_room"}, 0.55f},
            {"2. Substation",       {"utility_transformer"}, 1, 1, {"utility_workshop"},     0.40f}
        };
        g.clusters.push_back(std::move(c));
    }

    // Cluster 3: Cargo Rack Bays (Organic / Chaotic storage wing)
    {
        ClusterDef c;
        c.id = "cargo_storage_bays";
        c.name = "Cargo Storage Bays";
        c.colorR = 0.35f; c.colorG = 0.62f; c.colorB = 0.92f;
        c.mode = ClusterStructureMode::OrganicChaotic;
        c.chaos = 0.65f;
        c.organicRoomPool = {"utility_rack_warehouse", "utility_workshop", "utility_break_room"};
        c.organicRoomBudget = 4;
        g.clusters.push_back(std::move(c));
    }

    // Branch Rules along the Main Spine Tunnel
    g.branchRules = {
        {"Right: Staff & Workshop", true, 0.55f, BranchSideMode::Right, 2, 3, true,  8, 4, "staff_workshop_wing", ""},
        {"Left: Thermal Boilers",   true, 0.45f, BranchSideMode::Left,  3, 2, true, 10, 4, "thermal_boiler_core", ""},
        {"Side: Cargo Storage",     true, 0.45f, BranchSideMode::Both,  2, 3, false, 6, 4, "cargo_storage_bays",  ""},
        {"Quick Security Post",     true, 0.35f, BranchSideMode::Both,  2, 3, false, 4, 3, "", "utility_control_room"}
    };

    return g;
}

} // namespace mega
