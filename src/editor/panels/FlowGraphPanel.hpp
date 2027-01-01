#pragma once

#include "editor/core/EditorCommand.hpp"
#include "editor/core/EditorEventBus.hpp"
#include "world/gen/TileSetConfig.hpp"

namespace mega::editor {

// Visual Node-Graph & Hierarchical Rules Editor for BiomeFlowGraph:
// Main Spine Tunnel -> Branch Rules (% chance, Left/Right, Sub-Tunnel) -> Clusters
// (Strict Sequence, Semi-Structured, Organic/Chaotic, or Prefab Cluster).
class FlowGraphPanel {
public:
    // Renders the visual flow diagram + selected node editor.
    // Returns true whenever the user modifies the flow graph (triggers live regeneration).
    bool render(TileSetConfig& cfg, CommandStack& commands, EditorEventBus& bus);

private:
    enum class NodeSelection : int { Spine = 0, Branch = 1, Cluster = 2 };
    NodeSelection selKind_ = NodeSelection::Spine;
    int selIndex_ = 0;
};

} // namespace mega::editor
