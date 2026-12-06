#pragma once

#include "core/Math3D.hpp"
#include "game/RenderStates.hpp"
#include <epoxy/gl.h>
#include <vector>

namespace mega {

class BillboardRenderer {
public:
    BillboardRenderer() = default;
    ~BillboardRenderer();

    bool init();
    void render(const Mat4& view, const Mat4& proj, const Vec3& camPos,
                const std::vector<BillboardInstance>& instances);

private:
    GLuint texArray_ = 0;
    GLuint vao_ = 0;
    GLuint vbo_ = 0;
    GLuint program_ = 0;
};

} // namespace mega
