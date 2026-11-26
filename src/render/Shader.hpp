#pragma once

#include "core/Math3D.hpp"
#include <epoxy/gl.h>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace mega {

struct ShaderStrHash {
    using is_transparent = void;
    size_t operator()(std::string_view sv) const noexcept {
        return std::hash<std::string_view>{}(sv);
    }
};

class Shader {
public:
    Shader() = default;
    ~Shader();

    Shader(const Shader&) = delete;
    Shader& operator=(const Shader&) = delete;
    Shader(Shader&& o) noexcept;
    Shader& operator=(Shader&& o) noexcept;

    bool compile(const std::string& vertexSrc, const std::string& fragmentSrc);
    void use() const;

    GLint loc(const char* name) const;
    void setInt(const char* name, int v) const;
    void setFloat(const char* name, float v) const;
    void setVec3(const char* name, const Vec3& v) const;
    void setMat4(const char* name, const Mat4& m) const;

    GLuint id() const { return program_; }

private:
    GLuint program_ = 0;
    mutable std::unordered_map<std::string, GLint, ShaderStrHash, std::equal_to<>> uniformCache_;
    static GLuint compileStage(GLenum type, const std::string& src);
};

} // namespace mega
