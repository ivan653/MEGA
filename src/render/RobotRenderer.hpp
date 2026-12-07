#pragma once

#include "core/Config.hpp"
#include "core/Math3D.hpp"
#include "game/Inventory3D.hpp"
#include "game/RenderStates.hpp"
#include "render/Shader.hpp"
#include <epoxy/gl.h>
#include <vector>

namespace mega {

class RobotRenderer {
public:
    RobotRenderer() = default;
    ~RobotRenderer();

    bool init();
    void render(const Mat4& view, const Mat4& proj, const Vec3& camPos,
                const std::vector<RobotRenderState>& robots,
                const GameSettings& settings = GameSettings{},
                const BiomeFogConfig* fogOverride = nullptr);
    void renderInteractables(const Shader& worldShader, const Mat4& view, const Mat4& proj,
                             const Vec3& camPos,
                             const std::vector<DoorRenderState>& doors,
                             const std::vector<ItemRenderState>& items,
                             const BackpackRenderState& backpackState = {},
                             const GhostPreviewState& ghost = {},
                             bool hasHeldItem = false,
                             ItemType heldType = ItemType::Food,
                             const ItemOrientation& heldOrient = {},
                             const Mat4& heldMatrix = Mat4::identity(),
                             const ConsumableVisualState& heldConsumable = {},
                             const std::vector<MossRenderState>& mossPatches = {});

private:
    GLuint vao_ = 0;
    GLuint vbo_ = 0;
    GLuint ebo_ = 0;
    Shader robotShader_;

    void drawPart(const Mat4& model, const Vec3& partScale, float texLayer, float emissive,
                  const Vec3& emissiveColor = {1.0f, 1.0f, 1.0f});
};

} // namespace mega
