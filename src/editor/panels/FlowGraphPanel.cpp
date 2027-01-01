#include "editor/panels/FlowGraphPanel.hpp"
#include "editor/EditorTheme.hpp"
#include "imgui.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace mega::editor {

namespace {

void drawBezierLink(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 col, float thick = 2.2f) {
    float dx = std::max(45.0f, std::abs(b.x - a.x) * 0.45f);
    dl->AddBezierCubic(a, {a.x + dx, a.y}, {b.x - dx, b.y}, b, col, thick);
    dl->AddCircleFilled(a, 4.0f, col);
    dl->AddCircleFilled(b, 4.0f, col);
}

ImU32 rgbToU32(float r, float g, float b, int a = 255) {
    return IM_COL32(static_cast<int>(std::clamp(r, 0.0f, 1.0f) * 255.0f),
                    static_cast<int>(std::clamp(g, 0.0f, 1.0f) * 255.0f),
                    static_cast<int>(std::clamp(b, 0.0f, 1.0f) * 255.0f), a);
}

} // namespace

bool FlowGraphPanel::render(TileSetConfig& cfg, CommandStack& commands, EditorEventBus& bus) {
    bool changed = false;
    auto& fg = cfg.flowGraph;

    // Top control strip
    if (ImGui::Checkbox("Enable Flow Graph Generator", &fg.enabled)) {
        cfg.regionGeneratorId.clear();
        changed = true;
    }
    ImGui::SameLine(0.0f, 12.0f);
    if (ImGui::SmallButton("+ Branch Rule")) {
        TileSetConfig before = cfg;
        SpineBranchRule nr;
        nr.name = "Branch #" + std::to_string(fg.branchRules.size() + 1);
        nr.chance = 0.40f;
        if (!fg.clusters.empty()) nr.targetClusterId = fg.clusters.front().id;
        fg.branchRules.push_back(nr);
        selKind_ = NodeSelection::Branch;
        selIndex_ = static_cast<int>(fg.branchRules.size()) - 1;
        commands.pushApplied(std::make_unique<SnapshotCommand<TileSetConfig>>(
            "Add Branch Rule", &cfg, std::move(before), cfg,
            [&bus]() { bus.publish(TileMutatedEvent{true}); }));
        changed = true;
    }
    ImGui::SameLine(0.0f, 4.0f);
    if (ImGui::SmallButton("+ Cluster")) {
        TileSetConfig before = cfg;
        ClusterDef nc;
        nc.id = "cluster_" + std::to_string(fg.clusters.size() + 1);
        nc.name = "Cluster " + std::to_string(fg.clusters.size() + 1);
        nc.mode = ClusterStructureMode::StrictSequence;
        if (!cfg.tiles.empty()) {
            nc.stages.push_back({"1. Entry Room", {cfg.tiles.front().id}, 1, 1, {}, 0.0f});
            nc.organicRoomPool.push_back(cfg.tiles.front().id);
        }
        fg.clusters.push_back(std::move(nc));
        selKind_ = NodeSelection::Cluster;
        selIndex_ = static_cast<int>(fg.clusters.size()) - 1;
        commands.pushApplied(std::make_unique<SnapshotCommand<TileSetConfig>>(
            "Add Cluster", &cfg, std::move(before), cfg,
            [&bus]() { bus.publish(TileMutatedEvent{true}); }));
        changed = true;
    }
    ImGui::SameLine(0.0f, 12.0f);
    ImGui::TextDisabled("Click any node below to edit its structure, randomness & room chain");
    ImGui::Separator();

    // =========================================================================
    // TOP HALF: VISUAL NODE FLOW DIAGRAM (Spine -> Branch Rules -> Clusters)
    // =========================================================================
    float canvasH = std::max(210.0f, ImGui::GetContentRegionAvail().y * 0.50f);
    ImGui::BeginChild("FlowGraphCanvas", ImVec2(0.0f, canvasH), ImGuiChildFlags_Borders);
    ImVec2 cPos = ImGui::GetCursorScreenPos();
    ImVec2 cSize = ImGui::GetContentRegionAvail();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // Subtle studio dot-grid background
    dl->AddRectFilled(cPos, {cPos.x + cSize.x, cPos.y + cSize.y}, IM_COL32(15, 18, 24, 255));
    for (float gx = 16.0f; gx < cSize.x; gx += 24.0f) {
        for (float gy = 16.0f; gy < cSize.y; gy += 24.0f) {
            dl->AddCircleFilled({cPos.x + gx, cPos.y + gy}, 1.2f, IM_COL32(48, 56, 70, 140));
        }
    }

    float col1X = cPos.x + 18.0f;
    float col2X = cPos.x + std::max(225.0f, cSize.x * 0.30f);
    float col3X = cPos.x + std::max(460.0f, cSize.x * 0.63f);

    // Column 1: MAIN SPINE NODE
    ImVec2 spineP0{col1X, cPos.y + 32.0f};
    ImVec2 spineSz{185.0f, 108.0f};
    ImVec2 spineOut{spineP0.x + spineSz.x, spineP0.y + spineSz.y * 0.5f};
    {
        bool sel = (selKind_ == NodeSelection::Spine);
        dl->AddRectFilled(spineP0, {spineP0.x + spineSz.x, spineP0.y + spineSz.y}, IM_COL32(28, 38, 56, 240), 6.0f);
        dl->AddRectFilled(spineP0, {spineP0.x + spineSz.x, spineP0.y + 24.0f}, IM_COL32(37, 99, 235, 240), 6.0f, ImDrawFlags_RoundCornersTop);
        dl->AddRect(spineP0, {spineP0.x + spineSz.x, spineP0.y + spineSz.y},
                    sel ? IM_COL32(250, 210, 60, 255) : IM_COL32(95, 130, 180, 200), 6.0f, 0, sel ? 2.4f : 1.2f);
        dl->AddText({spineP0.x + 8.0f, spineP0.y + 5.0f}, IM_COL32(255, 255, 255, 255), "MAIN TUNNEL SPINE");
        char info[128];
        std::snprintf(info, sizeof(info), "Len: %d x %dm\nSize: %dm W x %dm H\nTurns: %.0f%%",
                      fg.spineLength, fg.spineSegmentMeters, fg.spineWidth, fg.spineHeight, fg.spineTurnChance * 100.0f);
        dl->AddText({spineP0.x + 10.0f, spineP0.y + 34.0f}, IM_COL32(215, 225, 240, 245), info);
        ImGui::SetCursorScreenPos(spineP0);
        if (ImGui::InvisibleButton("##SpineNodeBtn", spineSz)) {
            selKind_ = NodeSelection::Spine;
            selIndex_ = 0;
        }
    }

    // Column 3: CLUSTER NODES (compute positions first so Branch links know targets)
    std::vector<ImVec2> clusterInPts;
    float clY = cPos.y + 18.0f;
    float clW = std::max(210.0f, cSize.x - (col3X - cPos.x) - 18.0f);
    for (int ci = 0; ci < static_cast<int>(fg.clusters.size()); ++ci) {
        const auto& cl = fg.clusters[ci];
        float cardH = 68.0f;
        ImVec2 p0{col3X, clY};
        clusterInPts.push_back({p0.x, p0.y + cardH * 0.5f});

        bool sel = (selKind_ == NodeSelection::Cluster && selIndex_ == ci);
        ImU32 hdrCol = rgbToU32(cl.colorR, cl.colorG, cl.colorB, 235);
        dl->AddRectFilled(p0, {p0.x + clW, p0.y + cardH}, IM_COL32(24, 28, 36, 240), 6.0f);
        dl->AddRectFilled(p0, {p0.x + clW, p0.y + 22.0f}, hdrCol, 6.0f, ImDrawFlags_RoundCornersTop);
        dl->AddRect(p0, {p0.x + clW, p0.y + cardH},
                    sel ? IM_COL32(250, 210, 60, 255) : IM_COL32(75, 86, 104, 200), 6.0f, 0, sel ? 2.4f : 1.2f);

        char hdr[96];
        std::snprintf(hdr, sizeof(hdr), "%s  [%s]", cl.name.c_str(), clusterModeName(cl.mode));
        dl->AddText({p0.x + 8.0f, p0.y + 4.0f}, IM_COL32(15, 18, 22, 255), hdr);

        std::string summary;
        if (cl.mode == ClusterStructureMode::OrganicChaotic) {
            summary = "Pool: " + std::to_string(cl.organicRoomPool.size()) + " rooms | Budget: " + std::to_string(cl.organicRoomBudget);
        } else if (cl.mode == ClusterStructureMode::PrefabCluster) {
            summary = "Prefab: " + std::to_string(cl.prefabRooms.size()) + " fixed rooms";
        } else {
            for (size_t si = 0; si < cl.stages.size(); ++si) {
                if (si > 0) summary += " -> ";
                summary += cl.stages[si].name;
            }
            if (summary.empty()) summary = "(no stages yet)";
        }
        dl->PushClipRect(p0, {p0.x + clW - 4.0f, p0.y + cardH}, true);
        dl->AddText({p0.x + 8.0f, p0.y + 28.0f}, IM_COL32(215, 224, 238, 235), summary.c_str());
        char chaosTxt[48];
        std::snprintf(chaosTxt, sizeof(chaosTxt), "Chaos: %.0f%%", cl.chaos * 100.0f);
        dl->AddText({p0.x + 8.0f, p0.y + 47.0f}, IM_COL32(140, 155, 175, 220), chaosTxt);
        dl->PopClipRect();

        ImGui::SetCursorScreenPos(p0);
        char btnId[32];
        std::snprintf(btnId, sizeof(btnId), "##ClNode_%d", ci);
        if (ImGui::InvisibleButton(btnId, {clW, cardH})) {
            selKind_ = NodeSelection::Cluster;
            selIndex_ = ci;
        }
        clY += cardH + 10.0f;
    }

    // Column 2: BRANCH RULE NODES + Bezier Connections
    float brY = cPos.y + 18.0f;
    float brW = std::max(190.0f, col3X - col2X - 42.0f);
    for (int bi = 0; bi < static_cast<int>(fg.branchRules.size()); ++bi) {
        const auto& br = fg.branchRules[bi];
        float cardH = 54.0f;
        ImVec2 p0{col2X, brY};
        ImVec2 inPt{p0.x, p0.y + cardH * 0.5f};
        ImVec2 outPt{p0.x + brW, p0.y + cardH * 0.5f};

        ImU32 linkCol = br.enabled ? IM_COL32(96, 175, 250, 210) : IM_COL32(90, 96, 108, 120);
        drawBezierLink(dl, spineOut, inPt, linkCol, 2.0f);

        for (int ci = 0; ci < static_cast<int>(fg.clusters.size()); ++ci) {
            if (fg.clusters[ci].id == br.targetClusterId) {
                ImU32 clCol = rgbToU32(fg.clusters[ci].colorR, fg.clusters[ci].colorG, fg.clusters[ci].colorB, br.enabled ? 225 : 90);
                drawBezierLink(dl, outPt, clusterInPts[ci], clCol, 2.2f);
                break;
            }
        }

        bool sel = (selKind_ == NodeSelection::Branch && selIndex_ == bi);
        dl->AddRectFilled(p0, {p0.x + brW, p0.y + cardH}, br.enabled ? IM_COL32(26, 32, 44, 240) : IM_COL32(22, 24, 28, 180), 5.0f);
        dl->AddRect(p0, {p0.x + brW, p0.y + cardH},
                    sel ? IM_COL32(250, 210, 60, 255) : IM_COL32(72, 92, 122, 210), 5.0f, 0, sel ? 2.4f : 1.2f);

        char bLine1[96];
        std::snprintf(bLine1, sizeof(bLine1), "%s  (%.0f%%)", br.name.c_str(), br.chance * 100.0f);
        dl->AddText({p0.x + 8.0f, p0.y + 7.0f}, br.enabled ? IM_COL32(240, 246, 255, 255) : IM_COL32(130, 138, 150, 200), bLine1);

        char bLine2[96];
        std::snprintf(bLine2, sizeof(bLine2), "%s | %s",
                      branchSideName(br.side),
                      br.viaSubTunnel ? ("Sub-Tunnel " + std::to_string(br.subTunnelLength) + "m").c_str() : "Direct Entry");
        dl->AddText({p0.x + 8.0f, p0.y + 28.0f}, IM_COL32(145, 165, 190, 230), bLine2);

        ImGui::SetCursorScreenPos(p0);
        char btnId[32];
        std::snprintf(btnId, sizeof(btnId), "##BrNode_%d", bi);
        if (ImGui::InvisibleButton(btnId, {brW, cardH})) {
            selKind_ = NodeSelection::Branch;
            selIndex_ = bi;
        }
        brY += cardH + 10.0f;
    }

    ImGui::EndChild();

    // =========================================================================
    // BOTTOM HALF: CLEAN PROPERTIES EDITOR FOR SELECTED NODE (with Undo/Redo & Dirty!)
    // =========================================================================
    TileSetConfig beforeInspector = cfg;
    ImGui::BeginChild("FlowNodeInspector", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders);
    if (selKind_ == NodeSelection::Spine) {
        ImGui::TextColored(ImVec4(0.45f, 0.78f, 1.0f, 1.0f), "MAIN TUNNEL SPINE SETTINGS");
        ImGui::Separator();
        // Starter / Root Room selector (including None -> start directly inside the tunnel!)
        const char* curRootLabel = "(None - Start in Tunnel)";
        if (cfg.rootTileId != "__none__") {
            if (const TileTypeDef* rt = cfg.findTile(cfg.rootTileId)) curRootLabel = rt->name.c_str();
            else curRootLabel = cfg.rootTileId.c_str();
        }
        if (ImGui::BeginCombo("Starter Root Room", curRootLabel)) {
            if (ImGui::Selectable("(None - Start in Tunnel)", cfg.rootTileId == "__none__")) {
                cfg.rootTileId = "__none__";
                changed = true;
            }
            for (const auto& t : cfg.tiles) {
                if (ImGui::Selectable(t.name.c_str(), cfg.rootTileId == t.id)) {
                    cfg.rootTileId = t.id;
                    changed = true;
                }
            }
            ImGui::EndCombo();
        }
        changed |= ImGui::SliderInt("Spine Segments", &fg.spineLength, 2, 28);
        changed |= ImGui::SliderInt("Segment Length (m)", &fg.spineSegmentMeters, 6, 20);
        changed |= ImGui::SliderInt("Tunnel Width (m)", &fg.spineWidth, 3, 8);
        changed |= ImGui::SliderInt("Tunnel Height (m)", &fg.spineHeight, 3, 7);
        float turnPct = fg.spineTurnChance * 100.0f;
        if (ImGui::SliderFloat("Turn / Meander Chaos", &turnPct, 0.0f, 75.0f, "%.0f%%")) {
            fg.spineTurnChance = turnPct / 100.0f;
            changed = true;
        }
    } else if (selKind_ == NodeSelection::Branch && selIndex_ >= 0 && selIndex_ < static_cast<int>(fg.branchRules.size())) {
        auto& br = fg.branchRules[selIndex_];
        ImGui::TextColored(ImVec4(0.45f, 0.85f, 1.0f, 1.0f), "BRANCH RULE: %s", br.name.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Delete Rule")) {
            fg.branchRules.erase(fg.branchRules.begin() + selIndex_);
            selKind_ = NodeSelection::Spine;
            commands.pushApplied(std::make_unique<SnapshotCommand<TileSetConfig>>(
                "Delete Branch Rule", &cfg, std::move(beforeInspector), cfg,
                [&bus]() { bus.publish(TileMutatedEvent{true}); }));
            changed = true;
            ImGui::EndChild();
            return changed;
        }
        ImGui::Separator();
        char nbuf[96];
        std::strncpy(nbuf, br.name.c_str(), sizeof(nbuf) - 1); nbuf[sizeof(nbuf) - 1] = '\0';
        if (ImGui::InputText("Rule Name", nbuf, sizeof(nbuf))) { br.name = nbuf; changed = true; }
        changed |= ImGui::Checkbox("Enabled", &br.enabled);
        float pct = br.chance * 100.0f;
        if (ImGui::SliderFloat("Branch Chance", &pct, 0.0f, 100.0f, "%.0f%%")) { br.chance = pct / 100.0f; changed = true; }
        int sideInt = static_cast<int>(br.side);
        if (ImGui::Combo("Branch Side", &sideInt, "Left & Right\0Left Only\0Right Only\0")) { br.side = static_cast<BranchSideMode>(sideInt); changed = true; }
        changed |= ImGui::SliderInt("Min Spacing (segments)", &br.minSpacing, 1, 8);
        changed |= ImGui::SliderInt("Max Instances", &br.maxInstances, 1, 10);
        changed |= ImGui::Checkbox("Connect via Sub-Tunnel", &br.viaSubTunnel);
        if (br.viaSubTunnel) {
            changed |= ImGui::SliderInt("Sub-Tunnel Length (m)", &br.subTunnelLength, 4, 24);
            changed |= ImGui::SliderInt("Sub-Tunnel Width (m)", &br.subTunnelWidth, 3, 6);
        }
        // Target Cluster dropdown
        const char* curCl = br.targetClusterId.empty() ? "(Single Room)" : br.targetClusterId.c_str();
        if (ImGui::BeginCombo("Target Cluster", curCl)) {
            if (ImGui::Selectable("(Single Room)", br.targetClusterId.empty())) { br.targetClusterId.clear(); changed = true; }
            for (const auto& cl : fg.clusters) {
                if (ImGui::Selectable(cl.name.c_str(), br.targetClusterId == cl.id)) {
                    br.targetClusterId = cl.id;
                    changed = true;
                }
            }
            ImGui::EndCombo();
        }
        if (br.targetClusterId.empty()) {
            const char* curT = br.targetTileId.empty() ? "(Pick Room)" : br.targetTileId.c_str();
            if (ImGui::BeginCombo("Single Room Tile", curT)) {
                for (const auto& t : cfg.tiles) {
                    if (ImGui::Selectable(t.name.c_str(), br.targetTileId == t.id)) { br.targetTileId = t.id; changed = true; }
                }
                ImGui::EndCombo();
            }
        }
    } else if (selKind_ == NodeSelection::Cluster && selIndex_ >= 0 && selIndex_ < static_cast<int>(fg.clusters.size())) {
        auto& cl = fg.clusters[selIndex_];
        ImGui::TextColored(ImVec4(cl.colorR, cl.colorG, cl.colorB, 1.0f), "CLUSTER: %s", cl.name.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Delete Cluster")) {
            fg.clusters.erase(fg.clusters.begin() + selIndex_);
            selKind_ = NodeSelection::Spine;
            commands.pushApplied(std::make_unique<SnapshotCommand<TileSetConfig>>(
                "Delete Cluster", &cfg, std::move(beforeInspector), cfg,
                [&bus]() { bus.publish(TileMutatedEvent{true}); }));
            changed = true;
            ImGui::EndChild();
            return changed;
        }
        ImGui::Separator();
        char cbuf[96];
        std::strncpy(cbuf, cl.name.c_str(), sizeof(cbuf) - 1); cbuf[sizeof(cbuf) - 1] = '\0';
        if (ImGui::InputText("Cluster Name", cbuf, sizeof(cbuf))) { cl.name = cbuf; changed = true; }
        int mInt = static_cast<int>(cl.mode);
        if (ImGui::Combo("Structure Mode", &mInt, "Strict Sequence\0Semi-Structured\0Organic / Chaotic\0Prefab Cluster\0")) {
            cl.mode = static_cast<ClusterStructureMode>(mInt);
            changed = true;
        }
        float chPct = cl.chaos * 100.0f;
        if (ImGui::SliderFloat("Randomness / Chaos", &chPct, 0.0f, 100.0f, "%.0f%%")) { cl.chaos = chPct / 100.0f; changed = true; }

        if (cl.mode == ClusterStructureMode::StrictSequence || cl.mode == ClusterStructureMode::SemiStructured) {
            ImGui::Separator();
            ImGui::TextUnformatted("ORDERED ROOM STAGES (Entry -> Deep):");
            ImGui::SameLine();
            if (ImGui::SmallButton("+ Add Stage")) {
                ClusterStageDef ns;
                ns.name = std::to_string(cl.stages.size() + 1) + ". Stage";
                if (!cfg.tiles.empty()) ns.allowedTileIds.push_back(cfg.tiles.front().id);
                cl.stages.push_back(std::move(ns));
                changed = true;
            }
            for (int si = 0; si < static_cast<int>(cl.stages.size()); ++si) {
                ImGui::PushID(si);
                auto& st = cl.stages[si];
                char sn[64];
                std::strncpy(sn, st.name.c_str(), sizeof(sn) - 1); sn[sizeof(sn) - 1] = '\0';
                ImGui::SetNextItemWidth(150.0f);
                if (ImGui::InputText("##StNm", sn, sizeof(sn))) { st.name = sn; changed = true; }
                ImGui::SameLine(0.0f, 4.0f);
                std::string curTileLabel = "(None)";
                if (!st.allowedTileIds.empty()) {
                    if (const TileTypeDef* td = cfg.findTile(st.allowedTileIds.front())) curTileLabel = td->name;
                    else curTileLabel = st.allowedTileIds.front();
                }
                ImGui::SetNextItemWidth(175.0f);
                if (ImGui::BeginCombo("##StTile", curTileLabel.c_str())) {
                    for (const auto& t : cfg.tiles) {
                        bool isCur = (!st.allowedTileIds.empty() && st.allowedTileIds.front() == t.id);
                        if (ImGui::Selectable(t.name.c_str(), isCur)) {
                            st.allowedTileIds = {t.id};
                            changed = true;
                        }
                    }
                    ImGui::EndCombo();
                }
                ImGui::SameLine(0.0f, 4.0f);
                ImGui::SetNextItemWidth(64.0f);
                if (ImGui::DragInt("##StMin", &st.minCount, 0.1f, 1, 6, "min %d")) {
                    if (st.maxCount < st.minCount) st.maxCount = st.minCount;
                    changed = true;
                }
                ImGui::SameLine(0.0f, 3.0f);
                ImGui::SetNextItemWidth(64.0f);
                if (ImGui::DragInt("##StMax", &st.maxCount, 0.1f, st.minCount, 6, "max %d")) {
                    changed = true;
                }
                if (cl.mode == ClusterStructureMode::SemiStructured) {
                    ImGui::SameLine(0.0f, 4.0f);
                    float sp = st.sideBranchChance * 100.0f;
                    ImGui::SetNextItemWidth(75.0f);
                    if (ImGui::SliderFloat("##SideP", &sp, 0.0f, 100.0f, "Side %.0f%%")) {
                        st.sideBranchChance = sp / 100.0f;
                        changed = true;
                    }
                }
                if (si > 0) {
                    ImGui::SameLine(0.0f, 3.0f);
                    if (ImGui::SmallButton("^")) { std::swap(cl.stages[si], cl.stages[si - 1]); changed = true; }
                }
                ImGui::SameLine(0.0f, 3.0f);
                if (ImGui::SmallButton("X")) {
                    cl.stages.erase(cl.stages.begin() + si);
                    changed = true;
                    ImGui::PopID();
                    break;
                }
                ImGui::PopID();
            }
        } else if (cl.mode == ClusterStructureMode::OrganicChaotic) {
            changed |= ImGui::SliderInt("Room Budget", &cl.organicRoomBudget, 1, 14);
            ImGui::TextUnformatted("Allowed Rooms in Organic Pool:");
            for (const auto& t : cfg.tiles) {
                auto it = std::find(cl.organicRoomPool.begin(), cl.organicRoomPool.end(), t.id);
                bool has = (it != cl.organicRoomPool.end());
                if (ImGui::Checkbox(t.name.c_str(), &has)) {
                    if (has) cl.organicRoomPool.push_back(t.id);
                    else cl.organicRoomPool.erase(it);
                    changed = true;
                }
            }
        } else {
            ImGui::TextUnformatted("PREFAB CLUSTER LAYOUT (Relative X, Z in meters):");
            ImGui::SameLine();
            if (ImGui::SmallButton("+ Add Prefab Room") && !cfg.tiles.empty()) {
                cl.prefabRooms.push_back({cfg.tiles.front().id, static_cast<int>(cl.prefabRooms.size()) * 8, 0, 0});
                changed = true;
            }
            for (int pi = 0; pi < static_cast<int>(cl.prefabRooms.size()); ++pi) {
                ImGui::PushID(pi);
                auto& pr = cl.prefabRooms[pi];
                ImGui::SetNextItemWidth(160.0f);
                if (ImGui::BeginCombo("##PrT", pr.tileTypeId.c_str())) {
                    for (const auto& t : cfg.tiles) {
                        if (ImGui::Selectable(t.name.c_str(), pr.tileTypeId == t.id)) { pr.tileTypeId = t.id; changed = true; }
                    }
                    ImGui::EndCombo();
                }
                ImGui::SameLine(0.0f, 4.0f);
                ImGui::SetNextItemWidth(65.0f); changed |= ImGui::DragInt("X##PrX", &pr.relX, 0.5f, -40, 40);
                ImGui::SameLine(0.0f, 4.0f);
                ImGui::SetNextItemWidth(65.0f); changed |= ImGui::DragInt("Z##PrZ", &pr.relZ, 0.5f, -40, 40);
                ImGui::SameLine(0.0f, 4.0f);
                if (ImGui::SmallButton("X")) { cl.prefabRooms.erase(cl.prefabRooms.begin() + pi); changed = true; ImGui::PopID(); break; }
                ImGui::PopID();
            }
        }
    }
    ImGui::EndChild();

    if (changed) {
        commands.pushApplied(std::make_unique<SnapshotCommand<TileSetConfig>>(
            "Edit Flow Graph", &cfg, std::move(beforeInspector), cfg,
            [&bus]() { bus.publish(TileMutatedEvent{true}); }));
    }

    return changed;
}

} // namespace mega::editor
