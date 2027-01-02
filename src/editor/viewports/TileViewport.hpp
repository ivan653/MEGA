#pragma once

#include "core/ObjLoader.hpp"
#include "editor/core/EditorCommand.hpp"
#include "editor/core/EditorEventBus.hpp"
#include "editor/core/GizmoMath.hpp"
#include "editor/core/RoomAuthoringOps.hpp"
#include "editor/core/RoomBrushTool.hpp"
#include "editor/core/SelectionModel.hpp"
#include "editor/core/TileValidator.hpp"
#include "editor/core/ViewportCamera.hpp"
#include "editor/panels/PlacePalettePanel.hpp"
#include "editor/render/DebugDraw3D.hpp"
#include "editor/render/ViewportFbo.hpp"
#include "render/Shader.hpp"
#include "render/TextureAtlas.hpp"
#include "render/WorldMesher.hpp"
#include "world/gen/TileSetConfig.hpp"
#include <string>
#include <unordered_map>
#include <vector>

namespace mega::editor {

// Modular 3D Tile Authoring Viewport:
// - Real textured WorldMesher + TextureAtlas + translucent glass pass + live .obj model meshes
// - Surface raycast placement (stacking on tables/crates/floor) & 5px deadzone direct drag
// - Group pivot rotation, Floor/Wall Paint Brush + Clear Paint
// - Target Base Tile vs. Active Variant authoring
// - Carver furniture click-to-extract without ghost duplicates
class TileViewport {
public:
    TileViewport() = default;
    ~TileViewport();

    bool init();
    void markTileDirty() { tileMeshDirty_ = true; }

    GizmoMode gizmoMode() const { return gizmoMode_; }
    void setGizmoMode(GizmoMode m) { gizmoMode_ = m; }

    GridSnapMode snapMode() const { return snapMode_; }
    void setSnapMode(GridSnapMode s) { snapMode_ = s; }
    void cycleSnapMode();

    void focusBounds(const AABB& bounds);
    void resetCameraForTile(const TileTypeDef& tile, int preset = 0);

    bool duplicateSelection(TileTypeDef& tile, SelectionModel& selection,
                            CommandStack& commands, EditorEventBus& bus);
    bool deleteSelection(TileTypeDef& tile, SelectionModel& selection,
                         CommandStack& commands, EditorEventBus& bus);
    bool mirrorSelected(TileTypeDef& tile, SelectionModel& selection, MirrorAxis axis,
                        CommandStack& commands, EditorEventBus& bus);
    bool dropSelectedToSupport(TileTypeDef& tile, SelectionModel& selection,
                               CommandStack& commands, EditorEventBus& bus);
    bool alignSelectedToNearestWall(TileTypeDef& tile, SelectionModel& selection,
                                    CommandStack& commands, EditorEventBus& bus);

    bool showClearanceAndScale() const { return showClearanceAndScale_; }
    void setShowClearanceAndScale(bool v) { showClearanceAndScale_ = v; }
    void toggleClearanceAndScale() { showClearanceAndScale_ = !showClearanceAndScale_; }

    bool render(TileTypeDef& tile, const TileSetConfig& cfg,
                SelectionModel& selection, CommandStack& commands,
                EditorEventBus& bus, PlacePalettePanel& placePalette,
                const std::vector<DiagnosticItem>& diagnostics,
                float dt);

    Vec3 cursorWorldPos() const { return cursorWorldPos_; }

private:
    struct CarverPropInfo {
        AABB bounds;
        BlockType material = BlockType::Concrete;
        bool collidable = true;
        bool emissive = false;
    };

    struct ObjGpuMesh {
        GLuint vao = 0;
        GLuint vbo = 0;
        GLuint ebo = 0;
        GLsizei indexCount = 0;
        AABB bounds{};
        bool loaded = false;
    };

    Shader meshShader_;
    Shader objShader_;
    TextureAtlas atlas_;
    WorldMesher mesher_;
    ViewportFbo fbo_;
    DebugDraw3D debugDraw_;
    ViewportCamera camera_;
    std::unordered_map<std::string, ObjGpuMesh> objCache_;

    bool tileMeshDirty_ = true;
    std::string lastTileId_;
    int previewVariantIdx_ = 0;
    bool editVariantMode_ = false;
    std::vector<CarverPropInfo> carverProps_;

    GizmoMode gizmoMode_ = GizmoMode::Translate;
    GridSnapMode snapMode_ = GridSnapMode::Snap5cm;
    bool wireframe_ = false;
    bool hideCeiling_ = true;
    bool showGrid_ = true;
    bool showPorts3D_ = true;
    bool showClearanceAndScale_ = false;

    // Floor / Wall Voxel Paint Brush & Escapists 2 / RimWorld Room Brush state
    enum class PaintToolMode : uint8_t { Off = 0, Floor = 1, Wall = 2, RoomBrush = 3 };
    PaintToolMode paintMode_ = PaintToolMode::Off;
    BlockType paintBlock_ = BlockType::GreyTile;
    bool paintingStroke_ = false;
    TileTypeDef paintBeforeSnapshot_;

    RoomBrushSettings roomBrush_;
    bool roomDragging_ = false;
    Vec3 roomDragStart_{};
    Vec3 roomDragEnd_{};

    // Zone Copy / Paste with live 3D ghost silhouette
    ZoneClipboard clipboard_;
    bool pasteGhostMode_ = false;

    // Marquee screen-space box selection
    bool marqueeActive_ = false;
    Vec2 marqueeStart_{};
    Vec2 marqueeEnd_{};
    float pulseTime_ = 0.0f;

    // Interactive hover, deadzone direct-drag & gizmo drag state
    ObjectRef hoveredObj_{};
    int hoveredCarverPropIdx_ = -1;
    GizmoAxis hoveredAxis_ = GizmoAxis::None;
    GizmoAxis activeAxis_ = GizmoAxis::None;
    bool draggingGizmo_ = false;
    bool pendingDirectDrag_ = false;
    float pendingDragMouseX_ = 0.0f;
    float pendingDragMouseY_ = 0.0f;
    Vec3 dragStartRayOrigin_{};
    Vec3 dragStartRayDir_{};
    Vec3 dragGizmoOrigin_{};
    TileTypeDef dragBeforeSnapshot_;
    std::string dragDeltaText_;
    Vec3 cursorWorldPos_{};

    void rebuildTileMesh(const TileTypeDef& tile, const TileSetConfig& cfg);
    const ObjGpuMesh* getOrLoadObjMesh(const std::string& path);
    void renderObjModels(const TileTypeDef& tile, const Mat4& vp);
    bool renderViewportToolbar(TileTypeDef& tile, SelectionModel& selection,
                               CommandStack& commands, EditorEventBus& bus, PlacePalettePanel& placePalette);
    bool placeCatalogItemAt(TileTypeDef& tile, const PlaceCatalogItem& item, const Vec3& worldPos,
                            SelectionModel& selection, CommandStack& commands, EditorEventBus& bus);
    bool extractCarverPropToBox(TileTypeDef& tile, int carverPropIdx,
                                SelectionModel& selection, CommandStack& commands, EditorEventBus& bus);
    ObjectRef raycastTileObjects(const TileTypeDef& tile, const Vec3& rayO, const Vec3& rayD, int& outCarverPropIdx) const;
    Vec3 raycastPlacementSurface(const TileTypeDef& tile, const Vec3& rayO, const Vec3& rayD) const;

    static Vec3 propTileLocalPos(const TileTypeDef& tile, const TilePropSpawnDef& pr);
    static AABB propWorldAABB(const TileTypeDef& tile, const TilePropSpawnDef& pr);
    static AABB boxWorldAABB(const TileTypeDef& tile, const TileWallBoxDef& bx);
    static AABB portWorldAABB(const TileTypeDef& tile, const TilePort& p);
    static bool computeSelectionCenterAndBounds(const TileTypeDef& tile, const SelectionModel& selection,
                                                Vec3& outCenter, AABB& outBounds);
};

} // namespace mega::editor
