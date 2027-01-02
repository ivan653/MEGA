#pragma once

#include "world/gen/MegaGenerator.hpp"
#include <cstdint>
#include <set>
#include <utility>
#include <vector>

namespace mega {

struct MacroCorridor {
    int x0 = 0, z0 = 0, x1 = 0, z1 = 0; // Axis-aligned corridor centerline/corner bounds (inclusive)
    int width = 5;
    int height = 5;
    bool alongX = true;
    CorridorKind kind = CorridorKind::MainTransit;
    UtilityZone zone = UtilityZone::BlackoutDark;
    UtilityCluster cluster = UtilityCluster::Neutral;
    bool isLoopReturn = false;
};

struct MacroDoorway {
    int x0 = 0, z0 = 0, x1 = 0, z1 = 0; // Voxel opening span
    int height = 3;                     // 2 for hinged door, 3 for industrial archway
    bool hasDoor = false;
    bool isGlassWindow = false;
    int entrySide = 0;                  // 0=N, 1=S, 2=W, 3=E
};

struct MacroRoom {
    int x0 = 0, z0 = 0, x1 = 0, z1 = 0; // Interior walkable voxel bounds (inclusive)
    int ceilingHeight = 4;
    UtilityPoiType poiType = UtilityPoiType::BoilerHall;
    UtilityZone zone = UtilityZone::EmergencyAmber;
    UtilityCluster cluster = UtilityCluster::ThermalCore;
    int entrySide = 0;
    bool isLargeHall = false;
    bool hasCenterPillar = false; // 3x3 bay hall with central structural column
    uint64_t steamCircuitId = 0;
    uint64_t gasCircuitId = 0;
    std::vector<MacroDoorway> openings;
};

struct MacroPipeLeak {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    Vec3 dir{0.0f, -0.55f, 0.85f};
    PipeHazardKind kind = PipeHazardKind::GasLeak;
    float hazardRadius = 2.4f;
    float soundMaskRadius = 0.0f;
};

struct MacroPipeRun {
    int x0 = 0, z0 = 0, x1 = 0, z1 = 0;
    float yPipe = 3.6f;
    float pipeRadius = 0.11f;
    int wallSide = -1;           // -1 = North(-Z)/West(-X), +1 = South(+Z)/East(+X), 0 = ceiling center
    bool alongX = true;
    bool mountOnCeiling = false; // Bolted to ceiling with brackets when crossing rooms/archways
    PipeHazardKind kind = PipeHazardKind::GasLeak;
    uint64_t circuitId = 0;
    bool hasLeak = false;
    int leakX = 0, leakZ = 0;
    Vec3 leakDir{0.0f, -0.55f, 0.85f};
    std::vector<MacroPipeLeak> leaks;
};

struct StarterRoomSpec {
    int x0 = 55, z0 = 55;     // 6x6 walkable interior bounds (inclusive)
    int x1 = 60, z1 = 60;
    int regX = 0, regZ = 0;   // Streaming region owning starter room
    int doorWallX = 61;       // East wall doorway X (x0..x0+5, wall at x0+6..x0+7 -> artery at x0+8)
    int doorWallZ = 58;
    int arteryX = 63;         // Vertical main artery X adjacent to starter room doorway
    Vec3 spawnPos{58.0f, 1.0f, 58.2f};
};

enum class CheckpointGateKind : uint8_t {
    Clear = 0,
    GasBlocked = 1,
    StalkerPatrol = 2
};

struct CheckpointGate {
    int checkpointIdx = 0;       // 0..7
    int x = 0, z = 0;            // World voxel center of the gated outgoing tunnel
    int tunnelWidth = 4;         // 4 (spoke) or 5 (ring)
    bool alongX = false;         // Orientation of the gated corridor
    CheckpointGateKind kind = CheckpointGateKind::Clear;
    uint64_t gasCircuitId = 0;   // Linked ThermalCore BoilerHall Master Valve circuitId (if GasBlocked)
    int masterValveRoomIdx = -1; // Index into plan.rooms for the BoilerHall owning gasCircuitId
    int regX = 0, regZ = 0;      // Region owning (x, z)
};

struct UtilityMacroPlan {
    uint64_t seed = 0;
    StarterRoomSpec starterRoom;
    std::vector<MacroCorridor> corridors;
    std::vector<MacroRoom> rooms;
    std::vector<MacroPipeRun> pipeRuns;
    std::vector<CheckpointGate> checkpointGates;
    std::set<std::pair<int, int>> generatedCells; // Infinite outer 256x256m macro-cells already emitted
    int districtsCreated = 0;
    int checkpointsCreated = 0;
};

UtilityMacroPlan buildUtilityMacroPlan(uint64_t seed, const GameSettings& settings = GameSettings{});

// Generates outer 256x256m procedural blueprint macro-cells around (regX, regZ) on demand
// so UtilityComplex extends infinitely in all directions with matching clustering & gates.
void ensureUtilityMacroCellsForRegion(UtilityMacroPlan& plan, int regX, int regZ,
                                      const GameSettings& settings = GameSettings{});

// Deterministic 2D walkable BFS verifier: checks that from Region (0,0) center (63, 63),
// every BoilerHall owning a GasBlocked checkpoint gate's gasCircuitId is physically reachable
// WITHOUT crossing any GasBlocked tunnel barrier.
bool verifyMacroPlanMasterValveReachability(const UtilityMacroPlan& plan,
                                            std::vector<int>* outUnreachableGateIndices = nullptr);

} // namespace mega
