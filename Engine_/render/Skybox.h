// Cubemap-Skybox: zeichnet den Hintergrund als unendlich weit entfernte Würfel-Box.
// Quelle der 6 Faces ist austauschbar (siehe SkyboxSource.h).
#pragma once
#include <glad/glad.h>
#include <glm/glm.hpp>

#include "render/SkyboxSource.h"

class Skybox {
public:
    Skybox() = default;
    ~Skybox();

    // GL-Thread: lädt die 6 Faces aus der Quelle, baut Cubemap + Cube-VAO.
    // Mehrfachaufruf ersetzt die bestehenden GL-Ressourcen.
    void init(SkyboxSource& src);

    // Render-Thread: zeichnet die Skybox. view sollte die Kamera-View sein
    // (Translation wird intern entfernt). Setzt Tiefen-State danach zurück.
    void draw(const glm::mat4& view, const glm::mat4& proj);

    bool isReady() const { return cubemap_ != 0; }

private:
    void release();

    GLuint cubemap_ = 0;
    GLuint vao_     = 0;
    GLuint vbo_     = 0;
};
