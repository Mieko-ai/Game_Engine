//
// Created by Konstantin on 18.05.2026.
//

#include "render_drawEntities.h"
#include <optional>
#include <iostream>
#include "../resources/MeshLibary/MeshLibrary.h"
#include "../resources/ShaderLibary/ShaderLibary.h"
#include "../resources/TexturLibary/TextureManager.h"
#include "render/RenderRebase.h"
#include "render/DrawStats.h"

namespace render {


void render_drawEntities::draw(const RenderSnapshot& snap, Camera& camera, const Window& window,
                               const FogParams& fog)
{
    // Camera-relative "floating origin" (see RenderRebase.h): fold +rebase into the view
    // matrix and subtract rebase from each instance's world position below, so distant
    // entities keep float32 precision and stay aligned with the terrain (drawn in the
    // same relative space). Derived from the same snapshot view → same origin as chunks.
    const glm::mat4 view     = camera.GetViewMatrixFromSnapshot();
    const glm::vec3 camPos   = glm::vec3(glm::inverse(view)[3]);
    const glm::vec3 rebase   = renderRebase::originFor(camPos);
    const glm::mat4 viewProj = window.getProjektion() * glm::translate(view, rebase);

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

            // Fog wie im Chunk-Pass (rebase-relative Kameraposition); Shader ohne
            // diese Uniforms ignorieren die Setter (Location -1).
            shader->setVec3("uCamPosRel", camPos - rebase);
            shader->setVec3("uFogColor", fog.color);
            shader->setFloat("uFogStart", fog.start);
            shader->setFloat("uFogEnd", fog.end);
            shader->setVec3("uFogHaze", glm::vec3(fog.hazeStart,
                                        1.f / (fog.hazeEnd - fog.hazeStart), fog.hazeMax));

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

        // Rebase instance world positions to the camera-relative origin so they match
        // the terrain and don't jitter far from the world origin. Copy the batch into a
        // reused scratch buffer (snapshot data is const) and shift worldPos by -rebase.
        const int          cnt = snap.batchCounts()[i];
        const Instance3D*  src = snap.instances() + snap.batchOffsets()[i];
        rebaseScratch_.assign(src, src + cnt);
        for (Instance3D& inst : rebaseScratch_) {
            inst.worldPosX -= rebase.x;
            inst.worldPosY -= rebase.y;
            inst.worldPosZ -= rebase.z;
        }

        uploadAndDraw(
            mesh->vboInstances,
            rebaseScratch_.data(),
            cnt,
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
    ++drawstats::drawCalls;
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
