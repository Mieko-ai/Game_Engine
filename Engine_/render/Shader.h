#ifndef SHADER_H
#define SHADER_H

#include <glad/glad.h>
#include <glm/glm.hpp>

#include <string>
#include <unordered_map>

class Shader
{
public:
    unsigned int ID;

    Shader(const char* vertexPath, const char* fragmentPath);

    void use() const;

    // Uniform setter
    void setBool(const std::string &name, bool value) const;
    void setInt(const std::string &name, int value) const;
    void setFloat(const std::string &name, float value) const;

    void setVec2(const std::string &name, const glm::vec2 &value) const;
    void setVec2(const std::string &name, float x, float y) const;

    void setVec3(const std::string &name, const glm::vec3 &value) const;
    void setVec3(const std::string &name, float x, float y, float z) const;
    // Upload a contiguous vec3 array in a single glUniform3fv call.
    void setVec3Array(const std::string &name, int count, const glm::vec3 *values) const;
    // Upload a contiguous float array in a single glUniform1fv call.
    void setFloatArray(const std::string &name, int count, const float *values) const;

    void setVec4(const std::string &name, const glm::vec4 &value) const;
    void setVec4(const std::string &name, float x, float y, float z, float w) const;

    void setMat2(const std::string &name, const glm::mat2 &mat) const;
    void setMat3(const std::string &name, const glm::mat3 &mat) const;
    void setMat4(const std::string &name, const glm::mat4 &mat) const;

private:
    void checkCompileErrors(GLuint shader, std::string type);

    // Uniform-location cache: glGetUniformLocation is a by-name hash lookup in the
    // driver; calling it for every setter every frame is a real CPU cost in the chunk
    // pass. Cache locations per program (mutable so const setters can fill it).
    mutable std::unordered_map<std::string, GLint> locCache_;
    GLint loc(const std::string& name) const;
};

#endif
