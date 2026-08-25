#include "render/Skybox.h"

#include <iostream>
#include <algorithm>
#include <vector>
#include <glm/gtc/matrix_transform.hpp>

#include "../resources/ShaderLibary/ShaderLibary.h"
#include "render/ReverseZ.h"

namespace {
    // Unit-Cube, nur Positionen (36 Vertices, CCW von außen ist hier egal — kein Face-Culling).
    constexpr float kCubeVertices[] = {
        -1, -1, -1, -1, -1, 1, -1, 1, 1, -1, 1, 1, -1, 1, -1, -1, -1, -1, // -X
        1, -1, -1, 1, 1, -1, 1, 1, 1, 1, 1, 1, 1, -1, 1, 1, -1, -1, // +X
        -1, -1, -1, -1, 1, -1, 1, 1, -1, 1, 1, -1, 1, -1, -1, -1, -1, -1, // -Z
        -1, -1, 1, 1, -1, 1, 1, 1, 1, 1, 1, 1, -1, 1, 1, -1, -1, 1, // +Z
        -1, 1, -1, -1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, -1, -1, 1, -1, // +Y
        -1, -1, -1, 1, -1, -1, 1, -1, 1, 1, -1, 1, -1, -1, 1, -1, -1, -1, // -Y
    };

    // Reihenfolge der SkyboxFaces (+X,-X,+Y,-Y,+Z,-Z) -> GL-Cubemap-Targets.
    constexpr GLenum kFaceTargets[6] = {
        GL_TEXTURE_CUBE_MAP_POSITIVE_X, GL_TEXTURE_CUBE_MAP_NEGATIVE_X,
        GL_TEXTURE_CUBE_MAP_POSITIVE_Y, GL_TEXTURE_CUBE_MAP_NEGATIVE_Y,
        GL_TEXTURE_CUBE_MAP_POSITIVE_Z, GL_TEXTURE_CUBE_MAP_NEGATIVE_Z,
    };

    // Einfaches Nearest-Neighbor-Resampling von RGBA8 (src wxh -> dst dwxdh).
    std::vector<unsigned char> resizeNearest(const std::vector<unsigned char> &src,
                                             int sw, int sh, int dw, int dh) {
        std::vector<unsigned char> dst((size_t) dw * dh * 4);
        for (int y = 0; y < dh; ++y) {
            int sy = (int) ((long long) y * sh / dh);
            for (int x = 0; x < dw; ++x) {
                int sx = (int) ((long long) x * sw / dw);
                const unsigned char *s = &src[((size_t) sy * sw + sx) * 4];
                unsigned char *d = &dst[((size_t) y * dw + x) * 4];
                d[0] = s[0];
                d[1] = s[1];
                d[2] = s[2];
                d[3] = s[3];
            }
        }
        return dst;
    }
} // namespace

Skybox::~Skybox() { release(); }

void Skybox::release() {
    if (cubemap_) {
        glDeleteTextures(1, &cubemap_);
        cubemap_ = 0;
    }
    if (vbo_) {
        glDeleteBuffers(1, &vbo_);
        vbo_ = 0;
    }
    if (vao_) {
        glDeleteVertexArrays(1, &vao_);
        vao_ = 0;
    }
}

void Skybox::init(SkyboxSource &src) {
    release();

    SkyboxFaces faces = src.load();

    // Eine Cubemap ist nur *complete*, wenn ALLE 6 Faces dieselbe Größe haben — sonst
    // liefert texture() überall Schwarz (ohne GL-Fehler). Quell-PNGs können aber
    // unterschiedlich groß sein (z. B. ein 8x8-Platzhalter für unten). Darum alle Faces
    // per Nearest-Neighbor auf eine gemeinsame, quadratische Zielgröße bringen.
    int target = 0;
    int loaded = 0;
    for (int i = 0; i < 6; ++i) {
        const CubeFaceImage &img = faces.f[i];
        if (img.w > 0 && img.h > 0 && !img.pixels.empty()) {
            ++loaded;
            target = std::max(target, std::max(img.w, img.h));
        }
    }
    if (target <= 0) target = 1; // alles fehlgeschlagen -> 1x1

    glGenTextures(1, &cubemap_);
    glBindTexture(GL_TEXTURE_CUBE_MAP, cubemap_);

    for (int i = 0; i < 6; ++i) {
        const CubeFaceImage &img = faces.f[i];
        std::vector<unsigned char> scaled;
        const unsigned char *pixels;

        if (img.w > 0 && img.h > 0 && !img.pixels.empty()) {
            if (img.w == target && img.h == target) {
                pixels = img.pixels.data();
            } else {
                scaled = resizeNearest(img.pixels, img.w, img.h, target, target);
                pixels = scaled.data();
            }
        } else {
            // Fail-soft: fehlende Face -> schwarz in Zielgröße (hält die Cubemap komplett).
            scaled.assign((size_t) target * target * 4, 0);
            for (size_t p = 3; p < scaled.size(); p += 4) scaled[p] = 255; // Alpha
            pixels = scaled.data();
        }

        glTexImage2D(kFaceTargets[i], 0, GL_RGBA8, target, target, 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    }

    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);

    if (loaded < 6)
        std::cerr << "[Skybox] init: " << loaded << "/6 Faces geladen, Zielgröße "
                << target << "x" << target
                << (loaded == 0 ? " -> komplett schwarzer Fallback!" : "") << std::endl;
    else
        std::cout << "[Skybox] init: " << loaded << "/6 Faces geladen, Zielgröße "
                << target << "x" << target
                << (loaded == 0 ? " -> komplett schwarzer Fallback!" : "") << std::endl;

    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kCubeVertices), kCubeVertices, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void *) 0);
    glBindVertexArray(0);
}

void Skybox::draw(const glm::mat4 &view, const glm::mat4 &proj) {
    if (!cubemap_ || !vao_) return;

    // Skybox wird zuerst gezeichnet und füllt den Hintergrund: Tiefentest komplett aus
    // (unabhängig von Clear-Wert/Func), kein Tiefen-Schreiben (Geometrie überschreibt sie).
    // Blending aus, da die Skybox opak ist.
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_BLEND);

    Shader &shader = ShaderLibrary::get(ShaderType::SKYBOX_SHADER);
    shader.use();
    shader.setMat4("uView", glm::mat4(glm::mat3(view))); // Translation entfernen
    shader.setMat4("uProj", proj);
    shader.setInt("uSkybox", 0);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, cubemap_);

    glBindVertexArray(vao_);
    glDrawArrays(GL_TRIANGLES, 0, 36);
    glBindVertexArray(0);

    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);

    // GL-Defaults für die folgenden Pässe wiederherstellen. Unter Reverse-Z ist der
    // Tiefen-Vergleich invertiert (GL_GREATER), sonst Standard (GL_LESS).
    glEnable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(render::reverseZ() ? GL_GREATER : GL_LESS);
}
