//
// Created by Konstantin on 18.05.2026.
//

#include "render_drawEntities.h"
#include <algorithm>
#include <iostream>
#include "../resources/MeshLibary/MeshLibrary.h"
#include "../resources/ShaderLibary/ShaderLibary.h"
#include "../resources/TexturLibary/TextureManager.h"
#include "render/RenderRebase.h"
#include "render/ReverseZ.h"
#include "render/DrawStats.h"

namespace render {

render_drawEntities::~render_drawEntities() {
    if (bonePaletteBuffer_)
        glDeleteBuffers(1, &bonePaletteBuffer_);
}

void render_drawEntities::uploadBoneMatrices(const RenderSnapshot& snap) {
    const GLsizeiptr bytes = static_cast<GLsizeiptr>(snap.boneMatrixCount()) *
                             sizeof(RenderSnapshot::BoneMatrix);
    if (bytes <= 0) return;

    if (!bonePaletteBuffer_)
        glGenBuffers(1, &bonePaletteBuffer_);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, bonePaletteBuffer_);
    if (static_cast<size_t>(bytes) > bonePaletteBufferBytes_) {
        bonePaletteBufferBytes_ = static_cast<size_t>(bytes) + static_cast<size_t>(bytes) / 2;
        glBufferData(GL_SHADER_STORAGE_BUFFER, static_cast<GLsizeiptr>(bonePaletteBufferBytes_),
                     nullptr, GL_STREAM_DRAW);
    } else {
        glBufferData(GL_SHADER_STORAGE_BUFFER, static_cast<GLsizeiptr>(bonePaletteBufferBytes_),
                     nullptr, GL_STREAM_DRAW);
    }
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, bytes, snap.boneMatrices());
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, bonePaletteBuffer_);
}

void render_drawEntities::draw(const RenderSnapshot& snap, Camera& camera, const Window& window,
                               const FogParams& fog)
{
    uploadBoneMatrices(snap);
    const GLboolean oldFramebufferSrgb = glIsEnabled(GL_FRAMEBUFFER_SRGB);
    // Only glTF's physically encoded color textures use sRGB decoding/encoding.
    // Legacy world and sprite batches preserve their existing byte-space output.
    const bool srgbTarget = render::reverseZ() || window.hasSrgbDefaultFramebuffer();
    // Camera-relative "floating origin" (see RenderRebase.h): fold +rebase into the view
    // matrix; das Gegenstueck (-rebase auf die Instanz-Weltposition) macht der
    // Vertex-Shader per uRebaseOrigin. So behalten weit entfernte Entities
    // float32-Praezision und bleiben deckungsgleich mit dem Terrain, das im selben
    // relativen Raum zeichnet. Gleicher Snapshot-View → gleicher Origin wie Chunks.
    const glm::mat4 view     = camera.GetViewMatrixFromSnapshot();
    const glm::vec3 camPos   = glm::vec3(glm::inverse(view)[3]);
    const glm::vec3 rebase   = renderRebase::originFor(camPos);
    const glm::mat4 viewProj = window.getProjektion() * glm::translate(view, rebase);

    // Interpolationsgewicht fuer die Entity-Lagen. Der Update-Thread laeuft mit
    // festem Takt (120 Hz), der Render-Thread frei — ohne das hier zeigt er
    // denselben Snapshot acht bis neun Frames und springt dann weiter.
    // uPrevBlend = 1 heisst "noch ganz beim vorigen Tick", 0 "beim aktuellen".
    // Preis: ein Tick Latenz, der uebliche Handel bei Snapshot-Interpolation.
    float prevBlend = 0.0f;
    if (snap.publishDt() > 1e-6f) {
        const double age = glfwGetTime() - snap.publishTime();
        const float  progressed =
            std::clamp(static_cast<float>(age / snap.publishDt()), 0.0f, 1.0f);
        prevBlend = 1.0f - progressed;
    }

    GLboolean oldBlend = glIsEnabled(GL_BLEND);
    GLboolean oldCull = glIsEnabled(GL_CULL_FACE);
    GLboolean oldDepthMask = GL_TRUE;
    GLint oldCullFace = GL_BACK;
    GLint oldBlendSrcRgb = GL_ONE, oldBlendDstRgb = GL_ZERO;
    GLint oldBlendSrcAlpha = GL_ONE, oldBlendDstAlpha = GL_ZERO;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &oldDepthMask);
    glGetIntegerv(GL_CULL_FACE_MODE, &oldCullFace);
    glGetIntegerv(GL_BLEND_SRC_RGB, &oldBlendSrcRgb);
    glGetIntegerv(GL_BLEND_DST_RGB, &oldBlendDstRgb);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &oldBlendSrcAlpha);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &oldBlendDstAlpha);

    ShaderType   activeShader      = ShaderType::NONE;
    bool         activeShaderValid = false;
    Shader*      shader            = nullptr;
    const Mesh*  activeMesh        = nullptr;

    const auto drawBatch = [&](int i) {
        const ShaderType shaderId = snap.batchShaders()[i];
        if (shaderId == ShaderType::NONE) return;

        const bool isGltfModel = shaderId == ShaderType::SKINNED_ENTITY_SHADER;
        if (isGltfModel && srgbTarget)
            glEnable(GL_FRAMEBUFFER_SRGB);
        else
            glDisable(GL_FRAMEBUFFER_SRGB);

        if (shaderId != activeShader) {
            // Zeiger statt Kopie: eine Kopie des Shader-Objekts warf bei JEDEM
            // Wechsel dessen Uniform-Location-Cache weg -> der Cache war hier wirkungslos.
            shader            = &ShaderLibrary::get(shaderId);
            activeShader      = shaderId;
            activeShaderValid = shader->valid();
            activeMesh        = nullptr;

            if (activeShaderValid) {
                shader->use();
                if (shaderId == ShaderType::SKINNED_ENTITY_SHADER)
                    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, bonePaletteBuffer_);

                if (shaderId == lightShader_.targetType ||
                    shaderId == ShaderType::GLOWING_2D_SHADER ||
                    shaderId == lightShader_.targetType2) {
                    lightShader_.setLights(*shader);
                }

                shader->setInt("uTexArray", 0);
                shader->setBool("uManualSrgbOutput", isGltfModel && !srgbTarget);
                shader->setMat4("uViewProj", viewProj);
                shader->setVec3("outlineColorIN", {1.0f, 1.0f, 1.0f});

                // Rebase-Origin: die Instanz-Weltpositionen liegen ABSOLUT im Buffer,
                // der Vertex-Shader zieht das hier ab. Fehlt die Uniform, waere der
                // Setter ein stilles No-Op und die Entities landen bei doppelter
                // Weltposition -> einmal pro Shader-Typ warnen.
                shader->setVec3("uRebaseOrigin", rebase);
                const uint32_t bit = 1u << static_cast<int>(shaderId);
                if (!(warnedNoRebaseMask_ & bit) && !shader->hasUniform("uRebaseOrigin")) {
                    warnedNoRebaseMask_ |= bit;
                    std::cout << "[render_drawEntities] WARNUNG: Shader "
                              << static_cast<int>(shaderId)
                              << " hat kein uRebaseOrigin -> Entities zeichnen falsch.\n";
                }

                shader->setFloat("uPrevBlend", prevBlend);
                shader->setVec3("uCamPosRel", camPos - rebase);
                shader->setVec3("uFogColor", fog.color);
                shader->setFloat("uFogStart", fog.start);
                shader->setFloat("uFogEnd", fog.end);
                shader->setVec3("uFogHaze", glm::vec3(fog.hazeStart,
                                            1.f / (fog.hazeEnd - fog.hazeStart), fog.hazeMax));
            }
        }

        if (!activeShaderValid) return;

        const Mesh* mesh = MeshLibrary::getMesh(snap.batchMeshIDs()[i]);
        if (!mesh) return;

        if (mesh != activeMesh) {
            glBindVertexArray(mesh->vao);
            activeMesh = mesh;
        }

        const RenderBatchState& state = snap.batchStates()[i];
        const TextureHandle tex = snap.batchTextures()[i];
        const bool textureReady = tex >= 0 && TextureManager::isTextureReady(tex);
        shader->setBool("uUseTexture", textureReady);
        if (textureReady)
            TextureManager::bindFromHandle(tex, 0);

        if (snap.batchLayerMapCounts()[i] > 0) {
            shader->setIntArray("uLayerMap", snap.batchLayerMapCounts()[i],
                                &snap.batchLayerMaps()[i * 32]);
        }

        int alphaMode = -1;
        switch (state.alphaMode) {
            case RenderAlphaMode::Opaque: alphaMode = 0; break;
            case RenderAlphaMode::Mask: alphaMode = 1; break;
            case RenderAlphaMode::Blend: alphaMode = 2; break;
            case RenderAlphaMode::Legacy: break;
        }
        shader->setInt("uMaterialAlphaMode", alphaMode);
        shader->setFloat("uAlphaCutoff", state.alphaCutoff);

        uploadAndDraw(
            mesh->vboInstances,
            snap.instances() + snap.batchOffsets()[i],
            snap.batchCounts()[i],
            mesh->indexCount,
            mesh->indexType);
    };

    const auto setCullForMaterial = [](const RenderBatchState& state) {
        if (state.doubleSided) {
            glDisable(GL_CULL_FACE);
        } else {
            glEnable(GL_CULL_FACE);
            glCullFace(GL_BACK);
        }
    };

    // Legacy sprite/mesh batches keep the old global blend and depth-write behavior.
    for (int i = 0; i < snap.batchCount(); ++i)
        if (snap.batchStates()[i].alphaMode == RenderAlphaMode::Legacy)
            drawBatch(i);

    // Outline is not a glTF material feature. For assets that ship expanded black
    // outline shells, draw them first as a color underlay without touching depth.
    // The actual opaque/masked material meshes are drawn afterwards and cover the
    // shell over the whole model surface, leaving only the expanded silhouette.
    // Drawing shells after the material pass can paint large black patches when
    // the exporter uses a different winding convention for its shell geometry.
    glDisable(GL_BLEND);
    glDepthMask(GL_FALSE);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    for (int i = 0; i < snap.batchCount(); ++i)
        if (snap.batchStates()[i].outline)
            drawBatch(i);

    // Standard glTF OPAQUE and MASK materials write depth and do not blend.
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    for (int i = 0; i < snap.batchCount(); ++i) {
        const RenderBatchState& state = snap.batchStates()[i];
        if (state.alphaMode != RenderAlphaMode::Opaque && state.alphaMode != RenderAlphaMode::Mask)
            continue;
        if (state.outline) continue;
        setCullForMaterial(state);
        drawBatch(i);
    }

    // BLEND materials are emitted as one-instance batches by the update snapshot,
    // which allows transparent geometry from different models to sort together.
    blendBatchOrder_.clear();
    for (int i = 0; i < snap.batchCount(); ++i) {
        if (snap.batchStates()[i].alphaMode == RenderAlphaMode::Blend &&
            !snap.batchStates()[i].outline) {
            const Instance3D& instance = snap.instances()[snap.batchOffsets()[i]];
            const glm::vec4 viewPos = view * glm::vec4(instance.worldPosX,
                instance.worldPosY, instance.worldPosZ, 1.0f);
            blendBatchOrder_.push_back({i, -viewPos.z});
        }
    }

    std::stable_sort(blendBatchOrder_.begin(), blendBatchOrder_.end(),
        [](const BlendBatchOrder& a, const BlendBatchOrder& b) {
            return a.viewDepth > b.viewDepth;
        });

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    for (const BlendBatchOrder& batch : blendBatchOrder_) {
        setCullForMaterial(snap.batchStates()[batch.batch]);
        drawBatch(batch.batch);
    }

    if (oldBlend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    glBlendFuncSeparate(static_cast<GLenum>(oldBlendSrcRgb), static_cast<GLenum>(oldBlendDstRgb),
                        static_cast<GLenum>(oldBlendSrcAlpha), static_cast<GLenum>(oldBlendDstAlpha));
    glDepthMask(oldDepthMask);
    if (oldCull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
    glCullFace(static_cast<GLenum>(oldCullFace));
    if (oldFramebufferSrgb) glEnable(GL_FRAMEBUFFER_SRGB);
    else glDisable(GL_FRAMEBUFFER_SRGB);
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

void render_drawEntities::uploadAndDraw(GLuint vboInstances, const Instance3D* data, int count,
                                        int indexCount, IndexType indexType)
{
    const GLenum glIndexType = indexType == IndexType::U32 ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT;
    ++drawstats::drawCalls;
    if (count == 0) {
        glDrawElements(GL_TRIANGLES, indexCount, glIndexType, nullptr);
        return;
    }
    uploadInstances(vboInstances, data, count);
    if (count == 1)
        glDrawElements(GL_TRIANGLES, indexCount, glIndexType, nullptr);
    else
        glDrawElementsInstanced(GL_TRIANGLES, indexCount, glIndexType, nullptr, count);
}

} // render
