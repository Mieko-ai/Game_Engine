//
// Created by Konstantin on 18.05.2026.
//

#include "render_drawEntities.h"
#include <optional>
#include <iostream>
#include "Resources/MeshLibrary.h"
#include "Resources/ShaderLibary.h"
#include "Resources/TextureManager.h"

namespace render {


void render_drawEntities::draw(const RenderSnapshot& snap, Camera& camera, const Window& window)
{
    const glm::mat4 viewProj = window.getProjektion() * camera.GetViewMatrixFromSnapshot();

    ShaderType           activeShader = ShaderType::NONE;
    std::optional<Shader> shader;
    const Mesh*          activeMesh   = nullptr;

    for (int i = 0, n = snap.batchCount(); i < n; ++i) {
        const ShaderType shaderId = snap.batchShaders()[i];
        if (shaderId == ShaderType::NONE) continue;

        if (shaderId != activeShader) {
            shader.emplace(ShaderLibrary::get(shaderId));
            shader->use();

            if (shaderId == lightShader_.targetType ||
                shaderId == ShaderType::GLOWING_2D_SHADER ||
                shaderId == lightShader_.targetType2) {
                lightShader_.setLights(*shader);
            }

            glUniform1i(glGetUniformLocation(shader->ID, "uTexArray"), 0);
            shader->setMat4("uViewProj", viewProj);
            shader->setVec3("outlineColorIN", {1.0f, 1.0f, 1.0f});

            activeShader = shaderId;
            activeMesh   = nullptr;
        }

        const Mesh* mesh = MeshLibrary::getMesh(snap.batchMeshIDs()[i]);
        if (!mesh) continue;

        if (mesh != activeMesh) {
            glBindVertexArray(mesh->vao);
            activeMesh = mesh;
        }

        const TextureHandle tex = snap.batchTextures()[i];
        const bool textureReady = tex >= 0 && TextureManager::isTextureReady(tex);
        shader->setBool("uUseTexture", textureReady);
        if (textureReady)
            TextureManager::bindFromHandle(tex, 0);

        if (snap.batchLayerMapCounts()[i] > 0) {
            GLint loc = glGetUniformLocation(shader->ID, "uLayerMap");
            glUniform1iv(loc, snap.batchLayerMapCounts()[i], &snap.batchLayerMaps()[i * 32]);
        }

        uploadAndDraw(
            mesh->vboInstances,
            snap.instances() + snap.batchOffsets()[i],
            snap.batchCounts()[i],
            mesh->indexCount);
    }
}

void render_drawEntities::uploadInstances(GLuint vbo, const Instance3D* data, int count)
{
    const GLsizeiptr bytes = static_cast<GLsizeiptr>(count) * sizeof(Instance3D);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);

    GLint curSize = 0;
    glGetBufferParameteriv(GL_ARRAY_BUFFER, GL_BUFFER_SIZE, &curSize);

    if (bytes > curSize)
        glBufferData(GL_ARRAY_BUFFER, bytes + bytes / 2, nullptr, GL_STREAM_DRAW);
    if (bytes > 0)
        glBufferSubData(GL_ARRAY_BUFFER, 0, bytes, data);
}

void render_drawEntities::uploadAndDraw(GLuint vboInstances, const Instance3D* data, int count, int indexCount)
{
    if (count == 0) {
        glDrawElements(GL_TRIANGLES, indexCount, GL_UNSIGNED_SHORT, nullptr);
        return;
    }
    uploadInstances(vboInstances, data, count);
    if (count == 1)
        glDrawElements(GL_TRIANGLES, indexCount, GL_UNSIGNED_SHORT, nullptr);
    else
        glDrawElementsInstanced(GL_TRIANGLES, indexCount, GL_UNSIGNED_SHORT, nullptr, count);
}

} // render
