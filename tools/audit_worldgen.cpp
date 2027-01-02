#include "world/gen/MegaGenerator.hpp"
#include "world/gen/UtilityMacroPlan.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

using namespace mega;

namespace {

struct AuditStats {
    int roomRoomOverlaps = 0;
    int roomCorridorOverlaps = 0;
    int starterViolations = 0;
    int blockedCorridorVoxels = 0;
    int floatingLowPipeProps = 0;
    int tallHangerPoles = 0;
    int pipePipeOverlaps = 0;
    int pipeFurnitureOverlaps = 0;
    int unreachableValves = 0;
    int disconnectedGuides = 0;
    int farBoilerGates = 0;
    int borderDeadEnds = 0;
    int gasH = 0;
    int gasV = 0;
    int farPipeProps = 0;
};

bool boxOverlap2D(int ax0, int az0, int ax1, int az1,
                  int bx0, int bz0, int bx1, int bz1, int margin) {
    return (ax0 - margin <= bx1 && ax1 + margin >= bx0 &&
            az0 - margin <= bz1 && az1 + margin >= bz0);
}

bool aabbStrictOverlap(const AABB& a, const AABB& b, float eps = 0.04f) {
    return (a.min.x + eps < b.max.x && a.max.x - eps > b.min.x &&
            a.min.y + eps < b.max.y && a.max.y - eps > b.min.y &&
            a.min.z + eps < b.max.z && a.max.z - eps > b.min.z);
}

} // namespace

// Permanent CLI auditor for MEGA UtilityComplex generation.
// Compile example:
//   g++ -std=c++20 -O2 -Isrc tools/audit_worldgen.cpp \
//       build/CMakeFiles/mega_sim.dir/src/world/gen/*.o \
//       build/CMakeFiles/mega_sim.dir/src/world/*.o \
//       build/CMakeFiles/mega_sim.dir/src/core/*.o -lSDL3 -o build/audit_worldgen
// Usage:
//   ./build/audit_worldgen [--seeds N] [--check-far]
int main(int argc, char** argv) {
    int seedCount = 21;
    bool checkFar = true;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--seeds" && i + 1 < argc) {
            seedCount = std::max(1, std::atoi(argv[++i]));
        } else if (arg == "--no-far") {
            checkFar = false;
        }
    }

    GameSettings settings;
    settings.utilityGasGateChance = 0.45f;
    settings.streamRadius = 1;

    std::vector<uint64_t> seeds;
    for (int i = 1; i <= seedCount; ++i) seeds.push_back(static_cast<uint64_t>(i));
    for (uint64_t extra : {42ULL, 101ULL, 404ULL, 1337ULL, 2026ULL, 9999ULL}) {
        if (std::find(seeds.begin(), seeds.end(), extra) == seeds.end()) seeds.push_back(extra);
    }

    AuditStats total{};
    double distSum = 0.0;
    int distCount = 0;
    float minDist = 1e9f, maxDist = 0.0f;

    for (uint64_t seed : seeds) {
        AuditStats st{};
        MegaResult res = MegaGenerator::generateBiome(BiomeType::UtilityComplex, seed, settings);
        // Load 4x4 = 16 regions [-2..1] x [-2..1] covering all 4 quadrants around origin
        for (int rz = -2; rz <= 1; ++rz) {
            for (int rx = -2; rx <= 1; ++rx) {
                MegaGenerator::generateRegion(res, rx, rz, settings);
            }
        }
        const auto& plan = *res.utilityMacroPlan;

        for (size_t i = 0; i < plan.rooms.size(); ++i) {
            for (size_t j = i + 1; j < plan.rooms.size(); ++j) {
                if (boxOverlap2D(plan.rooms[i].x0, plan.rooms[i].z0, plan.rooms[i].x1, plan.rooms[i].z1,
                                 plan.rooms[j].x0, plan.rooms[j].z0, plan.rooms[j].x1, plan.rooms[j].z1, 1)) {
                    st.roomRoomOverlaps++;
                }
            }
            for (const auto& c : plan.corridors) {
                int cx0 = c.x0, cz0 = c.z0;
                int cx1 = c.alongX ? c.x1 : (c.x0 + c.width - 1);
                int cz1 = c.alongX ? (c.z0 + c.width - 1) : c.z1;
                int margin = c.isLoopReturn ? 0 : 1;
                if (boxOverlap2D(plan.rooms[i].x0, plan.rooms[i].z0, plan.rooms[i].x1, plan.rooms[i].z1,
                                 cx0, cz0, cx1, cz1, margin)) {
                    st.roomCorridorOverlaps++;
                }
            }
        }

        const auto& sr = plan.starterRoom;
        for (const auto& r : plan.rooms) {
            if (boxOverlap2D(sr.x0 - 1, sr.z0 - 1, sr.x1 + 2, sr.z1 + 1, r.x0, r.z0, r.x1, r.z1, 1)) {
                st.starterViolations++;
            }
        }
        if (res.world.getBlock(sr.x0 + 3, 1, sr.z0 + 3) != BlockType::Air ||
            res.world.getBlock(sr.doorWallX, 1, sr.doorWallZ) != BlockType::Air ||
            res.world.getBlock(sr.arteryX, 1, sr.doorWallZ) != BlockType::Air) {
            st.starterViolations++;
        }

        for (const auto& mc : plan.corridors) {
            int cx0 = mc.x0, cz0 = mc.z0;
            int cx1 = mc.alongX ? mc.x1 : (mc.x0 + mc.width - 1);
            int cz1 = mc.alongX ? (mc.z0 + mc.width - 1) : mc.z1;
            int lx0 = std::max(-256, cx0), lx1 = std::min(255, cx1);
            int lz0 = std::max(-256, cz0), lz1 = std::min(255, cz1);
            for (int z = lz0; z <= lz1; ++z) {
                for (int x = lx0; x <= lx1; ++x) {
                    if (res.world.getBlock(x, 1, z) != BlockType::Air ||
                        res.world.getBlock(x, 2, z) != BlockType::Air) {
                        st.blockedCorridorVoxels++;
                    }
                }
            }
        }

        std::vector<AABB> pipeBoxes;
        std::vector<AABB> furnBoxes;
        for (const auto& p : res.world.props()) {
            if (p.box.max.y < 1.05f) continue;
            float sx = p.box.max.x - p.box.min.x;
            float sy = p.box.max.y - p.box.min.y;
            float sz = p.box.max.z - p.box.min.z;
            if (p.material == BlockType::DarkSteel && !p.collidable &&
                sx <= 0.15f && sz <= 0.15f && sy > 0.70f && p.box.min.y >= 1.2f) {
                st.tallHangerPoles++;
            }
            bool isPipe = ((p.material == BlockType::RustPlate || p.material == BlockType::DarkSteel) &&
                           sy >= 0.20f && sy <= 0.45f &&
                           ((sx >= 2.0f && sz <= 0.45f) || (sz >= 2.0f && sx <= 0.45f)));
            if (isPipe) {
                pipeBoxes.push_back(p.box);
                if (p.box.min.y < 3.6f) {
                    bool alongX = (sx >= sz);
                    int iy = static_cast<int>(std::floor(p.box.min.y + 0.1f));
                    int unsupported = 0;
                    if (alongX) {
                        int iz = static_cast<int>(std::floor(0.5f * (p.box.min.z + p.box.max.z)));
                        for (int x = static_cast<int>(std::floor(p.box.min.x + 0.2f));
                             x <= static_cast<int>(std::floor(p.box.max.x - 0.2f)); ++x) {
                            if (res.world.getBlock(x, iy, iz - 1) == BlockType::Air &&
                                res.world.getBlock(x, iy, iz + 1) == BlockType::Air) {
                                unsupported++;
                            }
                        }
                    } else {
                        int ix = static_cast<int>(std::floor(0.5f * (p.box.min.x + p.box.max.x)));
                        for (int z = static_cast<int>(std::floor(p.box.min.z + 0.2f));
                             z <= static_cast<int>(std::floor(p.box.max.z - 0.2f)); ++z) {
                            if (res.world.getBlock(ix - 1, iy, z) == BlockType::Air &&
                                res.world.getBlock(ix + 1, iy, z) == BlockType::Air) {
                                unsupported++;
                            }
                        }
                    }
                    if (unsupported > 0) st.floatingLowPipeProps++;
                }
            } else if (p.collidable && sy >= 0.50f && sx < 2.5f && sz < 2.5f) {
                furnBoxes.push_back(p.box);
            }
        }

        for (size_t i = 0; i < pipeBoxes.size(); ++i) {
            for (size_t j = i + 1; j < pipeBoxes.size(); ++j) {
                if (aabbStrictOverlap(pipeBoxes[i], pipeBoxes[j])) {
                    float ox = std::min(pipeBoxes[i].max.x, pipeBoxes[j].max.x) - std::max(pipeBoxes[i].min.x, pipeBoxes[j].min.x);
                    float oz = std::min(pipeBoxes[i].max.z, pipeBoxes[j].max.z) - std::max(pipeBoxes[i].min.z, pipeBoxes[j].min.z);
                    if (ox > 0.40f || oz > 0.40f) st.pipePipeOverlaps++;
                }
            }
            for (const auto& fb : furnBoxes) {
                if (aabbStrictOverlap(pipeBoxes[i], fb)) st.pipeFurnitureOverlaps++;
            }
        }

        UtilityMacroPlan basePlan = buildUtilityMacroPlan(seed, settings);
        if (!verifyMacroPlanMasterValveReachability(basePlan)) st.unreachableValves++;

        for (const auto& g : plan.checkpointGates) {
            if (g.kind != CheckpointGateKind::GasBlocked || g.gasCircuitId == 0) continue;
            if (g.alongX) st.gasH++; else st.gasV++;
            if (g.masterValveRoomIdx < 0 || g.masterValveRoomIdx >= static_cast<int>(plan.rooms.size())) continue;
            const auto& hall = plan.rooms[g.masterValveRoomIdx];
            float dist = std::hypot(0.5f * (hall.x0 + hall.x1) - g.x, 0.5f * (hall.z0 + hall.z1) - g.z);
            distSum += dist;
            distCount++;
            minDist = std::min(minDist, dist);
            maxDist = std::max(maxDist, dist);
            if (dist > 320.0f) st.farBoilerGates++;
            bool touchesGate = false, touchesHall = false;
            for (const auto& pr : plan.pipeRuns) {
                if (pr.circuitId != g.gasCircuitId || !pr.leaks.empty()) continue;
                if (pr.x0 - 4 <= g.x && pr.x1 + 4 >= g.x && pr.z0 - 4 <= g.z && pr.z1 + 4 >= g.z) touchesGate = true;
                if (pr.x0 <= hall.x1 + 2 && pr.x1 >= hall.x0 - 2 && pr.z0 <= hall.z1 + 2 && pr.z1 >= hall.z0 - 2) touchesHall = true;
            }
            if (!touchesGate || !touchesHall) st.disconnectedGuides++;
        }

        for (int rz = -2; rz <= 1; ++rz) {
            for (int rx = -2; rx <= 1; ++rx) {
                if (rx < 1) {
                    int bx = (rx + 1) * 128, bz = rz * 128 + 63;
                    if (res.world.getBlock(bx - 1, 1, bz) == BlockType::Air &&
                        res.world.getBlock(bx, 1, bz) != BlockType::Air) st.borderDeadEnds++;
                }
                if (rz < 1) {
                    int bx = rx * 128 + 63, bz = (rz + 1) * 128;
                    if (res.world.getBlock(bx, 1, bz - 1) == BlockType::Air &&
                        res.world.getBlock(bx, 1, bz) != BlockType::Air) st.borderDeadEnds++;
                }
            }
        }

        if (checkFar) {
            MegaGenerator::updateInfiniteStream(res, {3840.0f, 1.0f, -1280.0f}, settings);
            for (const auto& p : res.world.props()) {
                if (p.box.min.x < 3500.0f || p.box.max.y < 1.05f) continue;
                float sx = p.box.max.x - p.box.min.x;
                float sy = p.box.max.y - p.box.min.y;
                float sz = p.box.max.z - p.box.min.z;
                if ((p.material == BlockType::RustPlate || p.material == BlockType::DarkSteel) &&
                    sy >= 0.20f && sy <= 0.45f &&
                    ((sx >= 2.0f && sz <= 0.45f) || (sz >= 2.0f && sx <= 0.45f))) {
                    st.farPipeProps++;
                }
            }
        }

        total.roomRoomOverlaps += st.roomRoomOverlaps;
        total.roomCorridorOverlaps += st.roomCorridorOverlaps;
        total.starterViolations += st.starterViolations;
        total.blockedCorridorVoxels += st.blockedCorridorVoxels;
        total.floatingLowPipeProps += st.floatingLowPipeProps;
        total.tallHangerPoles += st.tallHangerPoles;
        total.pipePipeOverlaps += st.pipePipeOverlaps;
        total.pipeFurnitureOverlaps += st.pipeFurnitureOverlaps;
        total.unreachableValves += st.unreachableValves;
        total.disconnectedGuides += st.disconnectedGuides;
        total.farBoilerGates += st.farBoilerGates;
        total.borderDeadEnds += st.borderDeadEnds;
        total.gasH += st.gasH;
        total.gasV += st.gasV;
        total.farPipeProps += st.farPipeProps;
    }

    int hardErrors = total.roomRoomOverlaps + total.roomCorridorOverlaps + total.starterViolations +
                     total.blockedCorridorVoxels + total.floatingLowPipeProps + total.tallHangerPoles +
                     total.pipePipeOverlaps + total.pipeFurnitureOverlaps + total.unreachableValves +
                     total.disconnectedGuides + total.farBoilerGates + total.borderDeadEnds;

    std::printf("=== WORLDGEN AUDIT (%zu seeds, %zu regions) ===\n", seeds.size(), seeds.size() * 16);
    std::printf("  room-room overlaps     : %d\n", total.roomRoomOverlaps);
    std::printf("  room-corridor overlaps : %d\n", total.roomCorridorOverlaps);
    std::printf("  starter violations     : %d\n", total.starterViolations);
    std::printf("  blocked corridor vox   : %d\n", total.blockedCorridorVoxels);
    std::printf("  floating low pipes     : %d\n", total.floatingLowPipeProps);
    std::printf("  tall hanger poles      : %d\n", total.tallHangerPoles);
    std::printf("  pipe-pipe overlaps     : %d\n", total.pipePipeOverlaps);
    std::printf("  pipe-furniture overlaps: %d\n", total.pipeFurnitureOverlaps);
    std::printf("  unreachable valves     : %d\n", total.unreachableValves);
    std::printf("  disconnected guides    : %d\n", total.disconnectedGuides);
    std::printf("  far boiler gates >320m : %d\n", total.farBoilerGates);
    std::printf("  border dead ends       : %d\n", total.borderDeadEnds);
    std::printf("  gas orientation H / V  : %d / %d\n", total.gasH, total.gasV);
    if (distCount > 0) {
        std::printf("  gate->boiler distance  : min=%.1fm avg=%.1fm max=%.1fm\n",
                    minDist, distSum / distCount, maxDist);
    }
    if (checkFar) {
        std::printf("  far (~4km) pipe props  : %d\n", total.farPipeProps);
    }
    return hardErrors == 0 ? 0 : 1;
}
