//
// Created by Konstantin on 18.05.2026.
//

#ifndef GAME_ENGINE_RENDER_DRAWENTITIES_H
#define GAME_ENGINE_RENDER_DRAWENTITIES_H

#include "renderSnapshot.h"
#include "core/Camera.h"
#include "Render/Window.h"
#include "Shader/LightShader.h"

namespace render {

class render_drawEntities {
public:
    render_drawEntities() = default;

    void draw(const RenderSnapshot& snap, Camera& camera, const Window& window);

private:
    LightShader lightShader_;

    static void uploadInstances(GLuint vbo, const Instance3D* data, int count);
    static void uploadAndDraw(GLuint vboInstances, const Instance3D* data, int count, int indexCount);
};

} // render

#endif //GAME_ENGINE_RENDER_DRAWENTITIES_H