//
// Created by Konstantin on 18.05.2026.
//

#ifndef GAME_ENGINE_RENDER_DRAWENTITIES_H
#define GAME_ENGINE_RENDER_DRAWENTITIES_H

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

    void draw(const RenderSnapshot& snap, Camera& camera, const Window& window,
              const FogParams& fog);

private:
    LightShader lightShader_;
    std::vector<Instance3D> rebaseScratch_; // per-batch camera-relative instance copy

    static void uploadInstances(GLuint vbo, const Instance3D* data, int count);
    static void uploadAndDraw(GLuint vboInstances, const Instance3D* data, int count, int indexCount);
};

} // render

#endif //GAME_ENGINE_RENDER_DRAWENTITIES_H