//
// Created by Konstantin on 18.05.2026.
//

#ifndef GAME_ENGINE_RENDER_DRAWENTITIES_H
#define GAME_ENGINE_RENDER_DRAWENTITIES_H

#include <cstdint>
#include <vector>

#include "renderSnapshot.h"
#include "core/Camera.h"
#include "Window.h"
#include "resources/ShaderLibary/LightShader.h"
#include "render/FogParams.h"

namespace render {

class render_drawEntities {
public:
    render_drawEntities() = default;
    ~render_drawEntities();
    render_drawEntities(const render_drawEntities&) = delete;
    render_drawEntities& operator=(const render_drawEntities&) = delete;

    void draw(const RenderSnapshot& snap, Camera& camera, const Window& window,
              const FogParams& fog);

private:
    struct BlendBatchOrder {
        int batch = 0;
        float viewDepth = 0.0f;
    };

    LightShader lightShader_;
    // Bitmaske ueber ShaderType: schon einmal wegen fehlendem uRebaseOrigin gewarnt?
    uint32_t warnedNoRebaseMask_ = 0;
    GLuint bonePaletteBuffer_ = 0;
    size_t bonePaletteBufferBytes_ = 0;
    std::vector<BlendBatchOrder> blendBatchOrder_;

    void uploadBoneMatrices(const RenderSnapshot& snap);
    static void uploadInstances(GLuint vbo, const Instance3D* data, int count);
    static void uploadAndDraw(GLuint vboInstances, const Instance3D* data, int count,
                              int indexCount, IndexType indexType);
};

} // render

#endif //GAME_ENGINE_RENDER_DRAWENTITIES_H
