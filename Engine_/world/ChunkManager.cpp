#include "ChunkManager.h"
#include "ChunkMeshData.h"
#include "../resources/MeshLibary/MeshLibrary.h"
#include "../resources/MeshLibary/ChunkMeshLibrary.h"
#include "../resources/ShaderLibary/ShaderLibary.h"
#include "../resources/TexturLibary/TextureManager.h"
#include "core/Camera.h"
#ifdef GAME_DEV_LOD_COLORS
#include "core/DevelopmentTools.h"
#endif
#include "../render/Window.h"
#include <limits>

#include "render/RenderRebase.h"
#include "render/DrawStats.h"
#include "render/RegionMeshStore.h"
#include "render/ReverseZ.h"
#include <glad/glad.h>
#define GLFW_INCLUDE_NONE   // nur glfwGetTime für die Cross-Fade-Uhr
#include <GLFW/glfw3.h>
#include <string>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <vector>

// EXT_texture_filter_anisotropic — glad exposes neither enum; values are universal.
#ifndef GL_TEXTURE_MAX_ANISOTROPY
#define GL_TEXTURE_MAX_ANISOTROPY     0x84FE
#define GL_MAX_TEXTURE_MAX_ANISOTROPY 0x84FF
#endif

static constexpr int kLodHysteresisChunks = 4;

namespace {
constexpr std::array<int, 6> kChunkLodLevels{0, 1, 3, 4, 5, 6};

int lodHysteresisAt(int boundaryIndex, const std::array<int, 5>& bands) {
    int width = boundaryIndex == 0
        ? std::max(0, bands[0])
        : std::max(0, bands[boundaryIndex] - bands[boundaryIndex - 1]);
    if (boundaryIndex + 1 < static_cast<int>(bands.size()))
        width = std::min(width,
            std::max(0, bands[boundaryIndex + 1] - bands[boundaryIndex]));
    // Keep a stable distance interval for every intermediate LOD. Using half
    // the adjacent band width on both sides made those hysteresis zones meet;
    // a chunk could then enter the same LOD from either neighbor at nearly the
    // same distance, although its morph target only points in one direction.
    return std::min(kLodHysteresisChunks, width / 4);
}

int lodWithDistanceHysteresis(int dist, int currentLod,
                              const std::array<int, 5>& bands) {
    auto current = std::find(kChunkLodLevels.begin(), kChunkLodLevels.end(), currentLod);
    if (current == kChunkLodLevels.end()) {
        // Erstes Mesh: Es gibt noch keine vorhandene LOD, die gehalten werden kann.
        if (dist <= bands[0]) return 0;
        if (dist <= bands[1]) return 1;
        if (dist <= bands[2]) return 3;
        if (dist <= bands[3]) return 4;
        if (dist <= bands[4]) return 5;
        return 6;
    }

    int index = static_cast<int>(current - kChunkLodLevels.begin());

    // Beim Entfernen wird erst hinter der Grenze plus Hysterese gröber;
    // beim Annähern erst unterhalb der Grenze minus Hysterese wieder feiner.
    while (index + 1 < static_cast<int>(kChunkLodLevels.size())) {
        const int boundary = bands[index];
        if (dist <= boundary + lodHysteresisAt(index, bands)) break;
        ++index;
    }
    while (index > 0) {
        const int boundaryIndex = index - 1;
        const int boundary = bands[boundaryIndex];
        if (dist > boundary - lodHysteresisAt(boundaryIndex, bands)) break;
        --index;
    }
    return kChunkLodLevels[index];
}
} // namespace

namespace {
// Six frustum planes (Gribb–Hartmann) extracted from a view-projection matrix,
// stored as vec4(a,b,c,d) with the plane equation a*x+b*y+c*z+d = 0 and the
// normal pointing into the frustum. Used for per-chunk AABB culling.
struct Frustum {
    glm::vec4 planes[6];
};

Frustum extractFrustum(const glm::mat4& m) {
    Frustum f{};
    // rows of m (glm is column-major: m[col][row])
    const glm::vec4 r0(m[0][0], m[1][0], m[2][0], m[3][0]);
    const glm::vec4 r1(m[0][1], m[1][1], m[2][1], m[3][1]);
    const glm::vec4 r2(m[0][2], m[1][2], m[2][2], m[3][2]);
    const glm::vec4 r3(m[0][3], m[1][3], m[2][3], m[3][3]);
    f.planes[0] = r3 + r0; // left
    f.planes[1] = r3 - r0; // right
    f.planes[2] = r3 + r1; // bottom
    f.planes[3] = r3 - r1; // top
    f.planes[4] = r3 + r2; // near
    f.planes[5] = r3 - r2; // far
    for (auto& p : f.planes) {
        float len = glm::length(glm::vec3(p));
        if (len > 0.0f) p /= len;
    }
    return f;
}

// True if the AABB [mn, mx] is at least partially inside the frustum.
// Marge: der Kamera-Cull-Snapshot kann dem Render-Frame einen Update-Tick
// hinterherlaufen — 16 Blöcke (1 Chunk) Toleranz maskieren die Restlatenz
// (kein Pop-in am Bildrand beim Schwenken). Ebenen sind normalisiert (s. o.),
// die Marge ist also eine echte Weltdistanz. Kosten: schmaler Ring mehr subDraws.
bool aabbInFrustum(const Frustum& f, const glm::vec3& mn, const glm::vec3& mx) {
    constexpr float kFrustumMarginBlocks = 16.0f;
    for (const glm::vec4& p : f.planes) {
        // Positive vertex: the AABB corner furthest along the plane normal.
        glm::vec3 pv(p.x >= 0 ? mx.x : mn.x,
                     p.y >= 0 ? mx.y : mn.y,
                     p.z >= 0 ? mx.z : mn.z);
        if (glm::dot(glm::vec3(p), pv) + p.w < -kFrustumMarginBlocks)
            return false; // fully outside this plane (inkl. Marge)
    }
    return true;
}

// True, wenn die AABB KOMPLETT im Frustum liegt (inkl. derselben Marge). Dann
// liegt auch jede Teil-AABB darin — der Per-Slot-Test einer Region kann komplett
// entfallen. Genau EIN Test pro Region ersetzt so bis zu 64 Tests pro Bucket;
// bei ein paar hundert sichtbaren Regionen sind das ~100k Ebenen-Tests weniger
// pro Frame, und der Normalfall (Region mitten im Bild) trifft immer zu.
bool aabbFullyInFrustum(const Frustum& f, const glm::vec3& mn, const glm::vec3& mx) {
    constexpr float kFrustumMarginBlocks = 16.0f;
    for (const glm::vec4& p : f.planes) {
        // Negative vertex: die AABB-Ecke am weitesten GEGEN die Ebenennormale.
        // Liegt die noch drin, liegt die ganze Box drin.
        glm::vec3 nv(p.x >= 0 ? mn.x : mx.x,
                     p.y >= 0 ? mn.y : mx.y,
                     p.z >= 0 ? mn.z : mx.z);
        if (glm::dot(glm::vec3(p), nv) + p.w < -kFrustumMarginBlocks)
            return false;
    }
    return true;
}

// The shader's bend grows quadratically from the camera and is normalized to
// the diagonal of the visible square, so changing render distance preserves the
// same relative horizon shape.
float terrainCurvatureRangeBlocks(int visibleRadiusChunks) {
    const float radiusBlocks = static_cast<float>(std::max(1, visibleRadiusChunks) + 1) *
                               static_cast<float>(CHUNK_SIZE);
    return radiusBlocks * 1.41421356237f;
}

// Expand a CPU culling box down far enough to contain every curved vertex in it.
void expandBoundsForTerrainCurvature(glm::vec3& mn, const glm::vec3& mx,
                                     const glm::vec3& camPos, float rangeBlocks,
                                     float strength) {
    if (strength <= 0.f || rangeBlocks <= 0.f) return;
    const float dx = std::max(std::abs(camPos.x - mn.x), std::abs(camPos.x - mx.x));
    const float dz = std::max(std::abs(camPos.z - mn.z), std::abs(camPos.z - mx.z));
    mn.y -= strength * (dx * dx + dz * dz) / rangeBlocks;
}

// ---------------------------------------------------------------------------
// Hardware occlusion culling (render thread only).
//
// Per chunk we keep one occlusion query and its last visibility result. Each frame
// runs two passes: (A) draw the chunks that were visible last frame (front-to-back,
// so nearer chunks fill the depth buffer first), then (B) re-test every candidate's
// bounding box with an occlusion query against that depth buffer, colour/depth
// writes disabled. Results are read back on the NEXT frame (1-frame latency) to
// avoid GPU stalls. New chunks default to visible → no first-frame pop-in.
// ---------------------------------------------------------------------------
struct OcclState {
    GLuint   query    = 0;
    bool     visible  = true;  // result of the last resolved query (drawn this frame?)
    bool     pending  = false; // a query was issued and not yet read back
    unsigned occludedResults = 0; // consecutive zero-sample results
    unsigned lastSeen = 0;     // frame index this chunk was last a frustum candidate
};

struct OcclusionGL {
    GLuint program = 0, vao = 0, vbo = 0, ebo = 0;
    GLint  uViewProj = -1, uBoxMin = -1, uBoxMax = -1;
    bool   ready = false;
};

GLuint compileOcclShader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    return s;
}

// Lazily build the unit-cube program + VAO used to rasterise chunk AABBs.
// Cube corners are 0/1; the shader lerps them between uBoxMin/uBoxMax.
OcclusionGL& occlusionGL() {
    static OcclusionGL o;
    if (o.ready) return o;

    const char* vs =
        "#version 330 core\n"
        "layout(location=0) in vec3 aCorner;\n"
        "uniform mat4 uViewProj; uniform vec3 uBoxMin; uniform vec3 uBoxMax;\n"
        "void main(){ vec3 p = mix(uBoxMin, uBoxMax, aCorner);\n"
        "             gl_Position = uViewProj * vec4(p, 1.0); }\n";
    const char* fs =
        "#version 330 core\n"
        "void main(){}\n";

    GLuint v = compileOcclShader(GL_VERTEX_SHADER, vs);
    GLuint f = compileOcclShader(GL_FRAGMENT_SHADER, fs);
    o.program = glCreateProgram();
    glAttachShader(o.program, v);
    glAttachShader(o.program, f);
    glLinkProgram(o.program);
    glDeleteShader(v);
    glDeleteShader(f);
    o.uViewProj = glGetUniformLocation(o.program, "uViewProj");
    o.uBoxMin   = glGetUniformLocation(o.program, "uBoxMin");
    o.uBoxMax   = glGetUniformLocation(o.program, "uBoxMax");

    static const float corners[24] = {
        0,0,0,  1,0,0,  1,1,0,  0,1,0,
        0,0,1,  1,0,1,  1,1,1,  0,1,1
    };
    static const unsigned idx[36] = {
        0,1,2, 0,2,3,   4,6,5, 4,7,6,   0,3,7, 0,7,4,
        1,5,6, 1,6,2,   0,4,5, 0,5,1,   3,2,6, 3,6,7
    };
    glGenVertexArrays(1, &o.vao);
    glBindVertexArray(o.vao);
    glGenBuffers(1, &o.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, o.vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(corners), corners, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
    glGenBuffers(1, &o.ebo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, o.ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(idx), idx, GL_STATIC_DRAW);
    glBindVertexArray(0);

    o.ready = true;
    return o;
}

// Mip-LOD-Bias des Nahband-Samplers (game.json chunkTextureLodBias). Wird pro Frame
// auf den Sampler angewandt (drawChunksRegions) → live wirksam + world-switch-fest,
// ohne GL-Aufruf aus dem Setup-Thread. Nur-Wert-Setter (setChunkTextureLodBias).
static float s_chunkLodBias = 1.0f;
// Anteil der Renderdistanz, der gezeichnet wird (s. setDrawDistanceFactor).
static float s_drawDistanceFactor = 0.95f;
// Startpunkt der Textur→Flat-Überblendung als Anteil der LOD3→LOD4-Bandgrenze
// (s. setTextureFadePct). Oberseiten enden im getönten Ferntexturpfad, Seiten in
// der Palette. >= 1 = aus.
static float s_texFadePct = 0.55f;

// Dedicated sampler for the chunk passes: trilinear mipmaps + LINEAR + anisotropy +
// REPEAT (per-block tiling). Fixes distant texture shimmer; isolated via a sampler
// object so entity/video textures keep their own filtering.
GLuint chunkSampler() {
    static GLuint sampler = 0;
    if (!sampler) {
        glGenSamplers(1, &sampler);
        glSamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glSamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glSamplerParameteri(sampler, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glSamplerParameteri(sampler, GL_TEXTURE_WRAP_T, GL_REPEAT);
        GLfloat maxAniso = 1.0f;
        glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &maxAniso);
        // Volle Hardware-Anisotropie (vorher hart auf 8 gedeckelt): auf flachen
        // Fern-Flächen bei streifendem Blick ist die Textur in Blickrichtung extrem
        // gestaucht (Anisotropie ≫ 8:1) → Cap 8 ließ dort Moiré/Aliasing stehen.
        glSamplerParameterf(sampler, GL_TEXTURE_MAX_ANISOTROPY, maxAniso);
        glSamplerParameterf(sampler, GL_TEXTURE_LOD_BIAS, s_chunkLodBias);
    }
    return sampler;
}

// 16×64-Block-Palette als 1024×1-RGBA-Textur (Unit 1): Index = (renderLayer<<6)
// | texId. Ersetzt das uBlockColors[64]-Uniform-Array — pro Render-Layer eine
// eigene 64er-Bank (bis 1024 Flat-Looks, keine texId-Kollisionen mehr); Alpha
// trägt die Deckkraft für den TRANSPARENT-Pass. Rebuild nur bei geänderter Palette.
GLuint blockPaletteTex(const BlockLib& blockLib) {
    static GLuint tex = 0;
    const int count = blockLib.blockCount();
    // TerrainWorld besitzt je Welt eine BlockLib. Nur nach blockCount zu cachen
    // zeigte nach einem Weltwechsel mit gleich vielen Blocktypen gelegentlich
    // noch die Flat-Farben der vorherigen Welt (besonders sichtbar beim LOD-Swap).
    // Der kleine Palette-Vergleich ist exakt und erkennt auch wiederverwendete
    // BlockLib-Adressen; hochgeladen wird weiterhin nur bei tatsächlicher Änderung.
    static std::array<uint8_t, 1024 * 4> builtPixels{};
    static bool built = false;
    std::array<uint8_t, 1024 * 4> px{};
    for (int id = 1; id < count; ++id) {
        const BlockDef& def = blockLib.getBlockDef(id);
        for (int f = 0; f < 6; ++f) {
            // Layer-Maske MUSS zu safeTexId/packVertex passen (2-bit Layer-Feld),
            // sonst liest der Shader eine andere Palette-Bank als hier geschrieben wird.
            const int idx = ((def.renderLayer & 0x3) << 6) | (def.textureID[f] & 0x3F);
            px[static_cast<size_t>(idx) * 4 + 0] = static_cast<uint8_t>(def.color[0] * 255.0f);
            px[static_cast<size_t>(idx) * 4 + 1] = static_cast<uint8_t>(def.color[1] * 255.0f);
            px[static_cast<size_t>(idx) * 4 + 2] = static_cast<uint8_t>(def.color[2] * 255.0f);
            px[static_cast<size_t>(idx) * 4 + 3] = static_cast<uint8_t>(def.alpha    * 255.0f);
        }
    }
    if (tex && built && px == builtPixels) return tex;
    builtPixels = px;
    built = true;
    if (!tex) glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1024, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    return tex;
}

// Overlay-LUT (Unit 2), Aufbau exakt wie blockPaletteTex: 1024×1 RGBA, Index =
// (renderLayer<<6) | texId. R trägt den Array-Layer der Rand-Overlay-Textur,
// A = 255 heißt „dieser Look hat ein Overlay".
// Warum eine LUT und kein Vertex-Feld: der 32-bit-Chunk-Vertex ist voll belegt.
// Da der Layer hier als BYTE kommt, ist er nicht auf die 6 texId-Bits begrenzt.
// Erbt die bekannte Palette-Eigenschaft: zwei Blöcke mit identischer Basistextur
// UND Render-Layer teilen sich den Eintrag — wie heute schon bei der Flat-Farbe.
GLuint blockOverlayLutTex(const BlockLib& blockLib) {
    static GLuint tex = 0;
    static std::array<uint8_t, 1024 * 4> builtPixels{};
    static bool built = false;
    const int count = blockLib.blockCount();
    std::array<uint8_t, 1024 * 4> px{};
    for (int id = 1; id < count; ++id) {
        const BlockDef& def = blockLib.getBlockDef(id);
        if (!def.hasOverlay) continue;
        for (int f = 0; f < 6; ++f) {
            if (def.overlayTextureID[f] < 0) continue;
            const int idx = ((def.renderLayer & 0x3) << 6) | (def.textureID[f] & 0x3F);
            px[static_cast<size_t>(idx) * 4 + 0] =
                static_cast<uint8_t>(def.overlayTextureID[f]);
            px[static_cast<size_t>(idx) * 4 + 3] = 255;
        }
    }
    if (tex && built && px == builtPixels) return tex;
    builtPixels = px;
    built = true;
    if (!tex) glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1024, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    return tex;
}
} // namespace

Chunk* ChunkManager::getChunk(int cx, int cz) {
    auto it = chunks_.find(key(cx, cz));
    return it != chunks_.end() ? it->second.get() : nullptr;
}

void ChunkManager::setDrawDistanceFactor(float f) {
    s_drawDistanceFactor = std::clamp(f, 0.1f, 1.0f);
}

void ChunkManager::setTextureFadePct(float pct) {
    s_texFadePct = std::clamp(pct, 0.0f, 1.0f);
}

glm::vec2 ChunkManager::texFadeParams() const {
    // Ende = Bandgrenze LOD3→LOD4 in Blöcken: genau dort wandert der Chunk in den
    // Flat-Bucket, also muss die Überblendung dort FERTIG sein. Die Shader-Fade-Ziele
    // entsprechen dabei den getönten Fernoberseiten bzw. den Flat-Seitenflächen.
    const float end = static_cast<float>(lodBands_[2] * CHUNK_SIZE);
    if (s_texFadePct >= 1.0f || end <= 0.0f) return glm::vec2(0.0f); // y = 0 ⇒ Gewicht 0
    const float start = end * s_texFadePct;
    return glm::vec2(start, 1.0f / std::max(1.0f, end - start));
}

void ChunkManager::setChunkTextureLodBias(float bias) {
    s_chunkLodBias = bias; // nur Wert — Anwendung pro Frame im Draw (Render-Thread, GL-Kontext)
}

int ChunkManager::getBlockWorld(int wx, int wy, int wz) {
    if (wy < 0 || wy >= CHUNK_HEIGHT) return 0;
    Chunk* c = getChunk(wx >> 4, wz >> 4);
    if (!c) return 0; // nicht geladen (Fernband) → wie Luft behandeln
    return c->getBlock(wx & 0xF, wy, wz & 0xF);
}

uint8_t ChunkManager::getBlockVolumeWorld(int wx, int wy, int wz) {
    if (wy < 0 || wy >= CHUNK_HEIGHT) return 0;
    Chunk* c = getChunk(wx >> 4, wz >> 4);
    if (!c) return 0;
    return c->getBlockVolume(wx & 0xF, wy, wz & 0xF);
}

void ChunkManager::collectColliderDebugBoxes(const glm::vec3& center, int radius,
                                             std::vector<ColliderDebugBox>& out) {
    out.clear();
    radius = std::clamp(radius, 1, 16);

    const int cx = static_cast<int>(std::floor(center.x));
    const int cy = static_cast<int>(std::floor(center.y));
    const int cz = static_cast<int>(std::floor(center.z));
    const int minY = std::max(0, cy - radius);
    const int maxY = std::min(CHUNK_HEIGHT - 1, cy + radius);

    constexpr std::size_t kMaxDebugBoxes = 12000;
    for (int by = minY; by <= maxY && out.size() < kMaxDebugBoxes; ++by) {
        for (int bz = cz - radius; bz <= cz + radius && out.size() < kMaxDebugBoxes; ++bz) {
            for (int bx = cx - radius; bx <= cx + radius && out.size() < kMaxDebugBoxes; ++bx) {
                if (getBlockWorld(bx, by, bz) == 0) continue;
                const uint8_t volume = getBlockVolumeWorld(bx, by, bz);
                if (volume == 0xFF) {
                    ColliderDebugBox box;
                    box.center = glm::vec3(bx + 0.5f, by + 0.5f, bz + 0.5f);
                    box.size = glm::vec3(1.0f);
                    box.category = ColliderDebugCategory::Terrain;
                    out.push_back(box);
                    continue;
                }
                if (volume == 0x0F || volume == 0xF0) {
                    ColliderDebugBox box;
                    box.center = glm::vec3(bx + 0.5f, by + (volume == 0x0F ? 0.25f : 0.75f), bz + 0.5f);
                    box.size = glm::vec3(1.0f, 0.5f, 1.0f);
                    box.category = ColliderDebugCategory::Terrain;
                    out.push_back(box);
                    continue;
                }
                for (int hy = 0; hy < 2 && out.size() < kMaxDebugBoxes; ++hy) {
                    for (int hz = 0; hz < 2 && out.size() < kMaxDebugBoxes; ++hz) {
                        for (int hx = 0; hx < 2 && out.size() < kMaxDebugBoxes; ++hx) {
                            const unsigned bit = static_cast<unsigned>(hx + 2 * hz + 4 * hy);
                            if ((volume & (1u << bit)) == 0) continue;

                            ColliderDebugBox box;
                            box.center = glm::vec3(static_cast<float>(bx), static_cast<float>(by),
                                                   static_cast<float>(bz)) +
                                         glm::vec3((hx + 0.5f) * 0.5f,
                                                   (hy + 0.5f) * 0.5f,
                                                   (hz + 0.5f) * 0.5f);
                            box.size = glm::vec3(0.5f);
                            box.category = ColliderDebugCategory::Terrain;
                            out.push_back(box);
                        }
                    }
                }
            }
        }
    }
}

bool ChunkManager::raycastBlock(const glm::vec3& origin, const glm::vec3& dir, float maxDist,
                                int& outX, int& outY, int& outZ,
                                int& outNX, int& outNY, int& outNZ,
                                float* outDistance) {
    // Amanatides-Woo auf dem halben Blockraster. So trifft der Raycast nur
    // belegte 0,5³-Teilwürfel und kann durch die leere Hälfte eines Slabs laufen.
    glm::vec3 d = dir;
    const float len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    if (len < 1e-6f) return false;
    d /= len;

    int x2 = static_cast<int>(std::floor(origin.x * 2.0f));
    int y2 = static_cast<int>(std::floor(origin.y * 2.0f));
    int z2 = static_cast<int>(std::floor(origin.z * 2.0f));

    const int stepX = d.x > 0.f ? 1 : (d.x < 0.f ? -1 : 0);
    const int stepY = d.y > 0.f ? 1 : (d.y < 0.f ? -1 : 0);
    const int stepZ = d.z > 0.f ? 1 : (d.z < 0.f ? -1 : 0);

    constexpr float kInf = std::numeric_limits<float>::infinity();
    auto firstCross = [&](float o, int step) {
        if (step == 0) return kInf;
        const float cell = std::floor(o);
        return step > 0 ? (cell + 1.f - o) : (cell - o); // Vorzeichen kürzt sich mit d
    };
    const float ox2 = origin.x * 2.0f;
    const float oy2 = origin.y * 2.0f;
    const float oz2 = origin.z * 2.0f;
    const float dx2 = d.x * 2.0f;
    const float dy2 = d.y * 2.0f;
    const float dz2 = d.z * 2.0f;
    float tMaxX = stepX ? firstCross(ox2, stepX) / dx2 : kInf;
    float tMaxY = stepY ? firstCross(oy2, stepY) / dy2 : kInf;
    float tMaxZ = stepZ ? firstCross(oz2, stepZ) / dz2 : kInf;
    const float tDeltaX = stepX ? std::fabs(1.f / dx2) : kInf;
    const float tDeltaY = stepY ? std::fabs(1.f / dy2) : kInf;
    const float tDeltaZ = stepZ ? std::fabs(1.f / dz2) : kInf;

    outNX = outNY = outNZ = 0; // Start im Teilwürfel ⇒ keine Trefferfläche
    float t = 0.f;
    while (t <= maxDist) {
        const int bx = static_cast<int>(std::floor(x2 * 0.5f));
        const int by = static_cast<int>(std::floor(y2 * 0.5f));
        const int bz = static_cast<int>(std::floor(z2 * 0.5f));
        if (getBlockWorld(bx, by, bz) != 0) {
            const int hx = x2 - bx * 2;
            const int hy = y2 - by * 2;
            const int hz = z2 - bz * 2;
            const unsigned bit = static_cast<unsigned>(hx + 2 * hz + 4 * hy);
            if (getBlockVolumeWorld(bx, by, bz) & (1u << bit)) {
                outX = bx; outY = by; outZ = bz;
                if (outDistance) *outDistance = t;
                return true;
            }
        }
        if (tMaxX < tMaxY) {
            if (tMaxX < tMaxZ) { x2 += stepX; t = tMaxX; tMaxX += tDeltaX;
                                 outNX = -stepX; outNY = 0; outNZ = 0; }
            else               { z2 += stepZ; t = tMaxZ; tMaxZ += tDeltaZ;
                                 outNZ = -stepZ; outNX = 0; outNY = 0; }
        } else {
            if (tMaxY < tMaxZ) { y2 += stepY; t = tMaxY; tMaxY += tDeltaY;
                                 outNY = -stepY; outNX = 0; outNZ = 0; }
            else               { z2 += stepZ; t = tMaxZ; tMaxZ += tDeltaZ;
                                 outNZ = -stepZ; outNX = 0; outNY = 0; }
        }
    }
    return false;
}

NeighborMasks ChunkManager::gatherNeighborMasks(int cx, int cz) {
    // Kopiert die gecachten Randflächen der 4 Nachbarn (lazy in Chunk aufgebaut)
    // statt pro Request ~8K Nachbarblöcke neu zu scannen. Bit-identisch zum alten
    // getBlock-Scan; leerer Vektor = Nachbar fehlt → als Luft behandelt.
    NeighborMasks m;
    Chunk* nPX = getChunk(cx + 1, cz);
    Chunk* nNX = getChunk(cx - 1, cz);
    Chunk* nPZ = getChunk(cx, cz + 1);
    Chunk* nNZ = getChunk(cx, cz - 1);
    if (nPX) m.pX = nPX->boundaryPlane(Chunk::BoundaryFace::Xmin);
    if (nNX) m.nX = nNX->boundaryPlane(Chunk::BoundaryFace::Xmax);
    if (nPZ) m.pZ = nPZ->boundaryPlane(Chunk::BoundaryFace::Zmin);
    if (nNZ) m.nZ = nNZ->boundaryPlane(Chunk::BoundaryFace::Zmax);

    // Rand-Overlay verbindet nur gleiche Blocktypen und braucht über der
    // Chunkgrenze deshalb die ID, nicht nur die Solidität der Masken oben. Das
    // ist bewusst KEIN zweiter Cache in Chunk: die vier Ebenen kosten pro
    // Request 4 × 16 × 255 Lesezugriffe (gedeckelt durch streamBudgetPerTick)
    // statt dauerhaft ~16 KiB je residentem Chunk.
    const BlockLib* lib = Loaderloop::blockLib();
    if (!lib || !lib->anyOverlay()) return m;

    constexpr int CS = CHUNK_SIZE, CH = CHUNK_HEIGHT;
    auto fillPlane = [](std::vector<BlockId>& dst, Chunk* n, bool xFace, int fixed) {
        if (!n) return;                       // leer = Nachbar fehlt → Luft
        dst.resize(static_cast<size_t>(CS) * CH);
        for (int y = 0; y < CH; ++y)
            for (int i = 0; i < CS; ++i)      // i = z bei X-Flächen, sonst x
                dst[static_cast<size_t>(y) * CS + i] =
                    xFace ? n->getBlock(fixed, y, i) : n->getBlock(i, y, fixed);
    };
    fillPlane(m.idPX, nPX, true,  0);
    fillPlane(m.idNX, nNX, true,  CS - 1);
    fillPlane(m.idPZ, nPZ, false, 0);
    fillPlane(m.idNZ, nNZ, false, CS - 1);
    return m;
}

uint8_t ChunkManager::gatherTerrainTransitionMask(int cx, int cz, int lod) {
    if (lod != 3) return 0;

    uint8_t mask = 0;
    auto bordersFinerVoxelLod = [&](int nx, int nz) {
        Chunk* neighbor = getChunk(nx, nz);
        return neighbor && neighbor->uploadedLod >= 0 && neighbor->uploadedLod < 3;
    };
    if (bordersFinerVoxelLod(cx - 1, cz)) mask |= TERRAIN_TRANSITION_NX;
    if (bordersFinerVoxelLod(cx + 1, cz)) mask |= TERRAIN_TRANSITION_PX;
    if (bordersFinerVoxelLod(cx, cz - 1)) mask |= TERRAIN_TRANSITION_NZ;
    if (bordersFinerVoxelLod(cx, cz + 1)) mask |= TERRAIN_TRANSITION_PZ;
    return mask;
}

void ChunkManager::markNeighborsDirty(int cx, int cz) {
    if (Chunk* n = getChunk(cx + 1, cz)) n->markDirty();
    if (Chunk* n = getChunk(cx - 1, cz)) n->markDirty();
    if (Chunk* n = getChunk(cx, cz + 1)) n->markDirty();
    if (Chunk* n = getChunk(cx, cz - 1)) n->markDirty();
}

bool ChunkManager::requestMeshRebuild(int cx, int cz, int lod, bool highPriority) {
    int64_t k = key(cx, cz);
    Chunk* chunk = getChunk(cx, cz);
    if (!chunk) return false;
    if (inFlight_.count(k)) return false;

    LoadRequest req;
    req.chunkRequest = ChunkLoadRequest{
        cx, cz, lod, highPriority,
        chunk->blocks
    };
    // Remesh snapshots also carry edit locations: the LOD surface filter must
    // leave player-modified cells sharp instead of treating them as terrain.
    req.chunkRequest->edits = editStore_.snapshotChunk(cx, cz);
    req.chunkRequest->genLattice = densityLattice_;
    // 191 KiB pro Chunk (65280 × 3 B; die frühere 96-KB-Angabe hier stammte noch
    // von CHUNK_HEIGHT 128) — nur mitschicken, wenn dieses LOD den Sub-Block-
    // Mesher überhaupt benutzt. Für alle gröberen LODs war das ein reiner Kopier-
    // und Allokations-Aufwand ohne Wirkung.
    // Offen: ist blockData materialisiert, wird hier das VOLLE Array kopiert,
    // obwohl nur die Oberflächen-Voxel vom Default abweichen. Eine spärliche
    // Darstellung (Index → Block_Data) würde daraus ~2 KiB machen.
    if (lod <= ChunkMesher::volumeMaxLod())
        req.chunkRequest->blockDataCopy = chunk->blockData;
    req.chunkRequest->neighbors = gatherNeighborMasks(cx, cz);
    req.chunkRequest->terrainTransitionMask = gatherTerrainTransitionMask(cx, cz, lod);
    if (Loaderloop::enqueue_request(req)) {
        inFlight_.insert(k);
        chunk->clearDirty(); // dirty consumed at enqueue; commit only clears inFlight
        return true;
    }
    return false;
}

// Worker-Generierung (Density-Pyramide): leichter Request ohne Fill auf dem
// Update-Thread — der Loader-Worker füllt selbst aus der Dichtefunktion
// (densityFillBlocks) und mesht; commitChunkResults übernimmt die Blöcke.
// highPriority: Nahband-Terrain ist sofort sichtbar und überholt die teuren
// Fern-Region-Builds (~150k Dichte-Evals) in der Worker-Queue.
bool ChunkManager::requestChunkGenerate(int cx, int cz, int lod, int lattice) {
    int64_t k = key(cx, cz);
    if (inFlight_.count(k)) return false;
    // Billiger Vorab-Check, bevor Nachbar-Masken gebaut werden (Cap voll ⇒
    // der Enqueue schlüge ohnehin fehl).
    if (!Loaderloop::can_accept_request()) return false;

    const bool existed = chunks_.count(k) != 0;
    if (!existed)
        chunks_[k] = std::make_unique<Chunk>(cx, cz);

    LoadRequest req;
    ChunkLoadRequest cr;
    cr.chunkX       = cx;
    cr.chunkZ       = cz;
    cr.lodLevel     = lod;
    cr.highPriority = true;
    cr.generate     = true;
    cr.genLattice   = lattice;
    cr.neighbors    = gatherNeighborMasks(cx, cz);
    cr.terrainTransitionMask = gatherTerrainTransitionMask(cx, cz, lod);
    // Spieler-Deltas mitschicken: der Worker legt sie nach densityFillBlocks über
    // das prozedurale Terrain, sonst käme der Chunk in seiner Rohform zurück.
    cr.edits        = editStore_.snapshotChunk(cx, cz);
    req.chunkRequest = std::move(cr);
    // KEIN markNeighborsDirty hier — die Blöcke sind noch Luft; das Re-Cullen
    // der Nachbarn passiert beim Commit, wenn die echten Blöcke da sind.
    if (!Loaderloop::enqueue_request(req)) {
        // Cap zwischenzeitlich voll: frisch angelegten Luft-Chunk wieder
        // entfernen, sonst gälte er als „präsent" und würde nie generiert
        // (streamAroundGenerate dedupt über chunks_ → Dauerloch).
        if (!existed) chunks_.erase(k);
        return false;
    }
    inFlight_.insert(k);
    chunks_[k]->clearDirty();
    return true;
}

// Ring-Streaming wie streamAround, aber über Generate-Requests (Worker-Fill).
// Bricht beim ersten Enqueue-Fehlschlag ab: der ist nur mit vollem Loader-Cap
// möglich (Dedup läuft vorher über chunks_), weiterscannen wäre vergebens.
// Mit Blickrichtung (fwdX/fwdZ != 0): fehlende Zellen außerhalb des Blickkegels
// werden aufgeschoben und erst NACH dem kompletten Kegel angefordert — das
// Sichtfeld füllt sich zuerst, der Rücken folgt in Distanz-Reihenfolge. Bei
// Budget-/Kapazitätsabbruch verfallen die aufgeschobenen Zellen ersatzlos; der
// Scan läuft jeden 2. Tick erneut und holt sie idempotent nach.
int ChunkManager::streamAroundGenerate(int camCX, int camCZ, int radius,
                                       int maxNewPerCall, int lattice,
                                       float fwdX, float fwdZ) {
    const bool directional = (fwdX * fwdX + fwdZ * fwdZ) > 0.25f;
    // Kegelbreite cos ~65°: etwas weiter als das halbe FOV, damit Chunks am
    // Bildrand nicht nachhängen. Der Nahring lädt immer richtungsunabhängig
    // (direkt unter/neben der Kamera zählt jede Richtung).
    constexpr float kCosCone = 0.42f;
    constexpr int   kAlwaysR = 4;

    struct Cell { int cx, cz; };
    std::vector<Cell> deferred; // Rücken-Zellen DIESES Rings (meist wenige)

    int created = 0;
    for (int r = 0; r <= radius && created < maxNewPerCall; ++r) {
        const int lod = desiredLodForDistance(r);
        deferred.clear();
        for (int dz = -r; dz <= r && created < maxNewPerCall; ++dz) {
            for (int dx = -r; dx <= r && created < maxNewPerCall; ++dx) {
                if (std::max(std::abs(dx), std::abs(dz)) != r) continue; // nur Ring r
                int cx = camCX + dx, cz = camCZ + dz;
                const int64_t chunkKey = key(cx, cz);
                const auto existing = chunks_.find(chunkKey);
                if (existing != chunks_.end() &&
                    (existing->second->uploadedLod >= 0 || inFlight_.count(chunkKey)))
                    continue; // bereits geladen oder gerade in Arbeit
                // Ein Chunk ohne Mesh und ohne laufenden Auftrag ist ein liegen
                // gebliebener Platzhalter. Er muss erneut generiert werden.
                if (directional && r > kAlwaysR) {
                    const float len = std::sqrt(static_cast<float>(dx * dx + dz * dz));
                    if (static_cast<float>(dx) * fwdX + static_cast<float>(dz) * fwdZ
                            < kCosCone * len) {
                        deferred.push_back({cx, cz});
                        continue;
                    }
                }
                if (!requestChunkGenerate(cx, cz, lod, lattice))
                    return created;
                ++created;
            }
        }
        // Rücken-Zellen NOCH IN DIESEM RING nachholen, bevor Ring r+1 beginnt.
        // Früher liefen sie erst nach ALLEN Ringen — dann entstanden Chunks weit
        // vorne, während direkt neben der Kamera noch Löcher waren, was von innen
        // wie zufällige Spawns aussieht. Die Blickrichtung priorisiert jetzt nur
        // noch INNERHALB eines Rings, die Distanz-Reihenfolge bleibt strikt.
        for (const Cell& c : deferred) {
            if (created >= maxNewPerCall) return created;
            if (!requestChunkGenerate(c.cx, c.cz, lod, lattice))
                return created;
            ++created;
        }
    }
    return created;
}

void ChunkManager::commitChunkResults(std::vector<LoadResult>& results,
                                      int camCX, int camCZ, int fullRadius) {
    for (auto& data : results) {
        if (!data.chunkResult.has_value()) continue;
        ChunkMeshResult& res = *data.chunkResult; // non-const: genBlocks wird gemoved
        int64_t k = key(res.chunkX, res.chunkZ);

        if (!res.valid) {
            // Auch ein verworfenes Ergebnis beendet seinen Auftrag. Sonst bleibt
            // der Slot dauerhaft in-flight und der Streamer kann ihn nie erneut
            // generieren.
            if (res.regionTile) {
                auto it = farRegionState_.find(key(res.chunkX >> 3, res.chunkZ >> 3));
                if (it != farRegionState_.end()) {
                    it->second.inFlight = false;
                    it->second.dirty = true;
                }
            } else if (res.farTile) {
                auto it = farState_.find(k);
                if (it != farState_.end()) {
                    it->second.inFlight = false;
                    it->second.lod = -1;
                }
            } else {
                inFlight_.erase(k);
                if (Chunk* chunk = getChunk(res.chunkX, res.chunkZ);
                    chunk && chunk->uploadedLod >= 0)
                    chunk->markDirty(); // vorhandenes Mesh erneut aufbauen
            }
            continue;
        }

        if (res.regionTile) {
            // Fern-Region-Ergebnis (Phase 3): nur einspielen, wenn die Region noch
            // region-owned ist — ein spätes Tile darf frische Chunk-Tiles nie
            // überschreiben (D3). Existiert nur im RegionMeshStore-Pfad (D6).
            auto it = farRegionState_.find(key(res.chunkX >> 3, res.chunkZ >> 3));
            if (it == farRegionState_.end()) continue;
            it->second.inFlight = false;
            const int regionDist = std::max(std::abs((res.chunkX >> 3) - (camCX >> 3)),
                                            std::abs((res.chunkZ >> 3) - (camCZ >> 3)));
            if (it->second.takeover || regionDist < farRegionInnerRadius(fullRadius)) {
                it->second.takeover = true;
                it->second.dirty = true; // bei erneutem Herausfliegen neu anfordern
                continue;
            }
            if (!render::RegionMeshStore::enabled()) continue;
        } else if (res.farTile) {
            // Fernband-Ergebnis: nur einspielen, wenn das Tile noch fern-owned ist.
            auto it = farState_.find(k);
            if (it == farState_.end()) continue; // inzwischen entladen → verwerfen
            it->second.inFlight = false;
            if (chunks_.count(k)) continue;      // Nahband besitzt den Slot inzwischen
            const int dist = std::max(std::abs(res.chunkX - camCX),
                                      std::abs(res.chunkZ - camCZ));
            const int rawWantedLod = desiredFarLodForDistance(dist, fullRadius);
            const int wantedLod = rawWantedLod <= 6 && res.lodLevel >= 4 && res.lodLevel <= 6
                ? lodWithDistanceHysteresis(dist, res.lodLevel, lodBands_)
                : rawWantedLod;
            if (res.lodLevel != wantedLod) {
                // Flug während des Worker-Meshings: veraltete Tile nicht erst
                // hochladen, sondern direkt mit der aktuellen Distanz neu bauen.
                it->second.lod = -1;
                if (enqueueFarRequest(res.chunkX, res.chunkZ, wantedLod)) {
                    it->second.inFlight = true;
                    it->second.lod = static_cast<int8_t>(wantedLod);
                }
                continue;
            }
            it->second.lod = static_cast<int8_t>(res.lodLevel);
        } else {
            // Vor dem Empty-Check: auch ein leeres Ergebnis beendet den Flug — sonst
            // bleibt der Chunk für immer als in-flight markiert (Leak, kein Re-Mesh mehr).
            inFlight_.erase(k);

            Chunk* chunk = getChunk(res.chunkX, res.chunkZ);
            if (!chunk) continue; // während des Builds entladen → Ergebnis verwerfen
            if (!res.genBlocks.empty()) {
                // Worker-generierte Blöcke übernehmen (friend-Zugriff). Nachbarn
                // erst JETZT re-cullen — bis hierhin war der Chunk Luft, ein
                // früheres markNeighborsDirty hätte gegen Luft geculled.
                chunk->blocks = std::move(res.genBlocks);
                chunk->blockData = std::move(res.genBlockData);
                chunk->inventories.clear();
                // Edits nachtragen, die zwischen Enqueue-Snapshot und Commit
                // eingetroffen sind — genBlocks kennt sie nicht. Der Store ist die
                // Wahrheit, damit konvergiert der Chunk immer auf den Bauzustand.
                editStore_.applyToChunk(chunk->blocks, chunk->blockData,
                                        res.chunkX, res.chunkZ);
                chunk->invalidateBoundaryPlanes(); // Blöcke ersetzt (umgeht setBlock)
                markNeighborsDirty(res.chunkX, res.chunkZ);
            }
            const int dist = std::max(std::abs(res.chunkX - camCX),
                                      std::abs(res.chunkZ - camCZ));
            const int wantedLod = chunk->uploadedLod >= 0
                ? lodWithDistanceHysteresis(dist, chunk->uploadedLod, lodBands_)
                : desiredLodForDistance(dist);
            if (res.lodLevel != wantedLod) {
                // Ergebnisse eines bereits überholten LOD-Auftrags nicht kurz
                // sichtbar machen. Den alten Upload behalten und direkt das
                // aktuelle Ziel meshen; bei vollem Loader bleibt der Chunk dirty.
                if (chunk->uploadedLod != wantedLod || chunk->isDirty()) {
                    chunk->markDirty();
                    requestMeshRebuild(res.chunkX, res.chunkZ, wantedLod, true);
                }
                continue;
            }
            const int previousLod = chunk->uploadedLod;
            chunk->uploadedLod = res.lodLevel;
            if (previousLod >= 0 && (previousLod < 3) != (res.lodLevel < 3))
                markNeighborsDirty(res.chunkX, res.chunkZ);
            // Do NOT clearDirty() here: dirty is cleared at enqueue time. A chunk
            // marked dirty by a neighbour while in-flight must stay dirty to re-mesh.
        }

        // MOVE, nicht kopieren: res.meshData gehört diesem Ergebnis und wird
        // danach nicht mehr gelesen. Vorher lag hier pro fertigem Chunk eine
        // komplette Heap-Allokation + memcpy des Meshes auf dem Update-Thread —
        // beim Startladen zehntausendfach. Das trifft den globalen Allocator, den
        // sich Update- und Render-Thread teilen, also stottert der Render-Thread
        // mit, obwohl das Meshing längst auf den Workern lief.
        ChunkMeshUploadRequest upload{
            res.chunkX, res.chunkZ, res.lodLevel,
            res.meshData.minY, res.meshData.maxY,
            std::move(res.meshData.vertices),
            std::move(res.meshData.indices)
        };
        upload.verticesT  = std::move(res.meshData.verticesT); // Transparent (Pass T)
        upload.indicesT   = std::move(res.meshData.indicesT);
        upload.morphY2    = std::move(res.meshData.morphY2);
        upload.morphY2T   = std::move(res.meshData.morphY2T);
        upload.edgeMask   = std::move(res.meshData.edgeMask);   // Rand-Overlay
        upload.edgeMaskT  = std::move(res.meshData.edgeMaskT);
        upload.minYT      = res.meshData.minYT;
        upload.maxYT      = res.meshData.maxYT;
        upload.regionTile = res.regionTile;
        upload.farTile    = res.farTile; // Fernband-Übernahme überblenden (s. SlotAlloc)
        if (render::RegionMeshStore::enabled())
            render::RegionMeshStore::enqueue(std::move(upload));
        else
            ChunkMeshLibrary::enqueueChunkMeshUpload(std::move(upload));
    }
}

bool ChunkManager::areStreamedChunksReady() const {
    for (const auto& [chunkKey, chunk] : chunks_) {
        if (chunk->uploadedLod < 0 || chunk->isDirty() || inFlight_.count(chunkKey))
            return false;
    }

    for (const auto& [tileKey, tile] : farState_) {
        (void)tileKey;
        if (tile.inFlight || tile.lod < 0) return false;
    }

    for (const auto& [regionKey, region] : farRegionState_) {
        (void)regionKey;
        if (region.inFlight || region.dirty) return false;
    }

    const size_t pendingUploads = render::RegionMeshStore::enabled()
        ? render::RegionMeshStore::pendingUploadCount()
        : ChunkMeshLibrary::pendingUploadCount();
    return pendingUploads == 0;
}

bool ChunkManager::enqueueFarRequest(int cx, int cz, int lod) {
    // Fern = niedrige Priorität: nur annehmen, solange die Nahband-Hälfte der
    // Loader-Kapazität frei bleibt (sonst nächsten Tick erneut versuchen).
    if (!Loaderloop::hasLowPrioCapacity()) return false;
    LoadRequest req;
    req.chunkRequest = ChunkLoadRequest{cx, cz, lod, false, {}, {}, true};
    req.chunkRequest->genLattice = densityLattice_;
    // Spieler-Edits dieses Chunks mitschicken, sonst blieben Bauten im Fernband
    // unsichtbar (das Fernband baut aus der Dichte, nicht aus Voxeln).
    req.chunkRequest->areaEdits = editStore_.snapshotArea(cx, cz, cx, cz);
    return Loaderloop::enqueue_request(req);
}

int ChunkManager::desiredFarLodForDistance(int dist, int fullRadius) const {
    // Fern-Chunk-Tiles folgen den konfigurierten Stufen statt direkt vom LOD des
    // Nahband-Rands auf LOD 7 zu springen. So wird LOD 6 als echte Zwischenstufe
    // bis zur region-ausgerichteten Außenkante genutzt. Erst danach übernehmen
    // die gebündelten Region-Tiles; dadurch gibt es keinen frühen LOD-5→7-Sprung.
    const int lastChunkTileDist = (farRegionInnerRadius(fullRadius) - 1) * 8 + 7;
    if (dist > lastChunkTileDist) return 7;
    return std::clamp(desiredLodForDistance(dist), 4, 6);
}

int ChunkManager::streamFarAround(int camCX, int camCZ, int fullRadius, int farRadius,
                                  int maxNewPerCall) {
    // Kamera-Chunk gewechselt → Scan von der Bandinnenkante neu beginnen.
    if (camCX != farScanCamCX_ || camCZ != farScanCamCZ_) {
        farScanCamCX_ = camCX;
        farScanCamCZ_ = camCZ;
        farScanRing_  = fullRadius + 1;
    }

    // Phase 3: Chunk-Tile-Zone endet region-aligned vor der Region-Tile-Zone.
    // (Ring-Cap allein reicht nicht — je nach Kameraposition innerhalb ihrer Region
    // können Chunks am Zonenrand trotzdem in einer dR>=innerR-Region liegen →
    // zusätzlicher per-Tile-Check unten.)
    const int innerRegionR = farRegionInnerRadius(fullRadius);
    const int scanMax = regionFarActive_
        ? std::min(farRadius, (innerRegionR - 1) * 8 + 7) // äußerster Chunk der letzten chunk-granularen Region-Schale
        : farRadius;

    int created = 0;
    bool outOfCapacity = false;
    int ringsScanned = 0;
    constexpr int maxRingsPerCall = 24;

    while (farScanRing_ <= scanMax && ringsScanned < maxRingsPerCall &&
           created < maxNewPerCall && !outOfCapacity) {
        const int r = farScanRing_;
        const int lod = desiredFarLodForDistance(r, fullRadius);

        auto tryTile = [&](int cx, int cz) {
            if (created >= maxNewPerCall || outOfCapacity) return;
            if (regionFarActive_) {
                const int dR = std::max(std::abs((cx >> 3) - (camCX >> 3)),
                                        std::abs((cz >> 3) - (camCZ >> 3)));
                if (dR >= innerRegionR) return; // Region-Tile-Zone (Phase 3)
            }
            const int64_t k = key(cx, cz);
            if (chunks_.count(k) || farState_.count(k)) return; // nah-owned oder vorhanden
            if (enqueueFarRequest(cx, cz, lod)) {
                farState_[k] = FarTile{static_cast<int8_t>(lod), true};
                ++created;
                // Übernahme-Härtung: ab dem ERSTEN Chunk-Tile der Region späte
                // Region-Tiles im Commit droppen — das takeover-Flag aus
                // updateFarRegions käme bis zu 4 Ticks später (Wettlauf-Fenster,
                // in dem ein Region-Tile-Upload frische Chunk-Tiles wegwischte).
                if (regionFarActive_) {
                    auto rit = farRegionState_.find(key(cx >> 3, cz >> 3));
                    if (rit != farRegionState_.end()) rit->second.takeover = true;
                }
            } else {
                outOfCapacity = true; // Loader voll → Abbruch, Ring bleibt stehen
            }
        };

        // Chebyshev-Ring r: obere/untere Kante inkl. Ecken, dann linke/rechte Kante.
        for (int dx = -r; dx <= r; ++dx) { tryTile(camCX + dx, camCZ - r); tryTile(camCX + dx, camCZ + r); }
        for (int dz = -r + 1; dz <= r - 1; ++dz) { tryTile(camCX - r, camCZ + dz); tryTile(camCX + r, camCZ + dz); }

        // Ring nur weiterschalten, wenn er vollständig durchlaufen wurde: bei
        // Budget-/Kapazitätsabbruch wird er nächsten Tick idempotent nachgeholt
        // (vorhandene farState_-Einträge werden übersprungen — billig).
        if (created >= maxNewPerCall || outOfCapacity) break;
        ++farScanRing_;
        ++ringsScanned;
    }

    statFarTiles_.store(static_cast<int>(farState_.size()), std::memory_order_relaxed);
    return created;
}

void ChunkManager::updateFarTiles(int camCX, int camCZ, int fullRadius, int farRadius, int budget) {
    const int innerRegionR = farRegionInnerRadius(fullRadius);
    struct LodCandidate {
        int64_t k;
        int cx;
        int cz;
        int dist;
    };
    std::vector<LodCandidate> candidates;

    for (auto it = farState_.begin(); it != farState_.end(); ) {
        const int cx = static_cast<int>(it->first >> 32);
        const int cz = static_cast<int>(static_cast<int32_t>(it->first & 0xFFFFFFFFll));
        const int dist = std::max(std::abs(cx - camCX), std::abs(cz - camCZ));

        // Vom Nahband übernommen ODER hinter der Release-Marge (rd+2, ausgerichtet
        // auf die Region-Freigabe in drawChunksRegions) → Eintrag entfernen.
        if (chunks_.count(it->first) || dist > farRadius + 2) {
            it = farState_.erase(it);
            continue;
        }

        // Phase 3: Zone gehört jetzt den Region-Tiles → SOFORT weg, ohne Marge (D4).
        // Eine Marge erzeugte Zombie-State (Eintrag lebt, Slot vom Region-Tile-Upload
        // gewiped → unsichtbare Chunks beim Wiedereintritt). Re-Entry ist sicher:
        // der Ring-Cursor resettet bei jedem Kamera-Chunk-Wechsel.
        if (regionFarActive_) {
            const int dR = std::max(std::abs((cx >> 3) - (camCX >> 3)),
                                    std::abs((cz >> 3) - (camCZ >> 3)));
            if (dR >= innerRegionR) {
                it = farState_.erase(it);
                continue;
            }
        }

        FarTile& ft = it->second;
        if (!ft.inFlight && budget > 0) {
            const int rawWant = desiredFarLodForDistance(dist, fullRadius);
            const int want = rawWant <= 6 && ft.lod >= 4 && ft.lod <= 6
                ? lodWithDistanceHysteresis(dist, ft.lod, lodBands_)
                : rawWant;
            if (want != ft.lod) candidates.push_back({it->first, cx, cz, dist});
        }
        ++it;
    }

    // Far tiles are stored in a hash map too. Queue the nearest LOD corrections
    // first so a fast flight cannot spend the per-tick budget on distant tiles
    // while stale meshes remain around the camera.
    std::sort(candidates.begin(), candidates.end(), [](const LodCandidate& a,
                                                        const LodCandidate& b) {
        return a.dist < b.dist;
    });
    for (const LodCandidate& candidate : candidates) {
        if (budget <= 0) break;
        auto it = farState_.find(candidate.k);
        if (it == farState_.end() || it->second.inFlight) continue;

        FarTile& ft = it->second;
        const int rawWant = desiredFarLodForDistance(candidate.dist, fullRadius);
        const int want = rawWant <= 6 && ft.lod >= 4 && ft.lod <= 6
            ? lodWithDistanceHysteresis(candidate.dist, ft.lod, lodBands_)
            : rawWant;
        if (want == ft.lod) continue;
        if (!enqueueFarRequest(candidate.cx, candidate.cz, want)) break;
        ft.inFlight = true;
        ft.lod = static_cast<int8_t>(want);
        --budget;
    }

    statNearChunks_.store(static_cast<int>(chunks_.size()), std::memory_order_relaxed);
    statFarTiles_.store(static_cast<int>(farState_.size()), std::memory_order_relaxed);
}

bool ChunkManager::enqueueFarRegionRequest(int rx, int rz) {
    // Wie enqueueFarRequest: niedrige Priorität, Nahband darf nie verhungern.
    if (!Loaderloop::hasLowPrioCapacity()) return false;
    LoadRequest req;
    ChunkLoadRequest cr;
    cr.chunkX     = rx * 8; // Region-Eck-Chunk (D1): regionKeyFor/Distanz-Sort laufen unverändert
    cr.chunkZ     = rz * 8;
    cr.lodLevel   = 7;
    cr.regionTile = true;
    // Edits der GANZEN 8×8-Region mitschicken (Fernband kennt keine Voxel).
    cr.areaEdits  = editStore_.snapshotArea(rx * 8, rz * 8, rx * 8 + 7, rz * 8 + 7);
    req.chunkRequest = std::move(cr);
    return Loaderloop::enqueue_request(req);
}

int ChunkManager::streamFarRegionsAround(int camCX, int camCZ, int fullRadius,
                                         int renderDistance, int maxNewPerCall) {
    // Spiegel von streamFarAround, aber in REGION-Koordinaten: Ringe sind 8× kürzer,
    // der Cursor resettet bei Kamera-REGION-Wechsel (nicht pro Chunk — sonst würde
    // der Scan beim Durchfliegen einer Region 8× neu starten).
    const int camRX = camCX >> 3, camRZ = camCZ >> 3;
    const int innerR = farRegionInnerRadius(fullRadius);
    const int outerR = (renderDistance + 7) / 8 + 1; // Regionen, die den rd-Kreis noch schneiden

    if (camRX != farRegionScanCamRX_ || camRZ != farRegionScanCamRZ_) {
        farRegionScanCamRX_ = camRX;
        farRegionScanCamRZ_ = camRZ;
        farRegionScanRing_  = innerR;
    }

    // Distanz Kamera-Chunk → nächster Chunk der Region (identisch zum Release-
    // Prädikat in drawChunksRegions, damit Streaming und Freigabe zusammenpassen).
    auto minChunkDist = [&](int rx, int rz) {
        const int nearCX = std::clamp(camCX, rx * 8, rx * 8 + 7);
        const int nearCZ = std::clamp(camCZ, rz * 8, rz * 8 + 7);
        return std::max(std::abs(nearCX - camCX), std::abs(nearCZ - camCZ));
    };

    int created = 0;
    bool outOfCapacity = false;
    int ringsScanned = 0;
    constexpr int maxRingsPerCall = 8;

    while (farRegionScanRing_ <= outerR && ringsScanned < maxRingsPerCall &&
           created < maxNewPerCall && !outOfCapacity) {
        const int r = farRegionScanRing_;

        auto tryRegion = [&](int rx, int rz) {
            if (created >= maxNewPerCall || outOfCapacity) return;
            if (minChunkDist(rx, rz) > renderDistance) return; // Ecken-Region außerhalb
            const int64_t k = key(rx, rz);
            if (farRegionState_.count(k)) return;
            if (enqueueFarRegionRequest(rx, rz)) {
                FarRegionTile t;
                t.inFlight = true;
                farRegionState_[k] = t;
                ++created;
            } else {
                outOfCapacity = true; // Loader voll → Abbruch, Ring bleibt stehen
            }
        };

        for (int dx = -r; dx <= r; ++dx) { tryRegion(camRX + dx, camRZ - r); tryRegion(camRX + dx, camRZ + r); }
        for (int dz = -r + 1; dz <= r - 1; ++dz) { tryRegion(camRX - r, camRZ + dz); tryRegion(camRX + r, camRZ + dz); }

        if (created >= maxNewPerCall || outOfCapacity) break;
        ++farRegionScanRing_;
        ++ringsScanned;
    }

    statFarRegions_.store(static_cast<int>(farRegionState_.size()), std::memory_order_relaxed);
    return created;
}

void ChunkManager::updateFarRegions(int camCX, int camCZ, int fullRadius,
                                    int renderDistance, int budget) {
    const int camRX = camCX >> 3, camRZ = camCZ >> 3;
    const int innerR = farRegionInnerRadius(fullRadius);

    for (auto it = farRegionState_.begin(); it != farRegionState_.end(); ) {
        const int rx = static_cast<int>(it->first >> 32);
        const int rz = static_cast<int>(static_cast<int32_t>(it->first & 0xFFFFFFFFll));
        const int dR = std::max(std::abs(rx - camRX), std::abs(rz - camRZ));
        const int nearCX = std::clamp(camCX, rx * 8, rx * 8 + 7);
        const int nearCZ = std::clamp(camCZ, rz * 8, rz * 8 + 7);
        const int minDist = std::max(std::abs(nearCX - camCX), std::abs(nearCZ - camCZ));
        FarRegionTile& t = it->second;

        // Hinter der Release-Marge (rd+2 — EXAKT das Draw-Release-Prädikat in
        // drawChunksRegions) → Eintrag weg; die GPU-Buffer räumt der Draw-Pfad.
        if (minDist > renderDistance + 2) {
            it = farRegionState_.erase(it);
            continue;
        }

        // Region in die chunk-granulare Zone gerückt → Übernahme (D2/D3): das
        // Region-Tile bleibt sichtbar (Überlappung ist bit-identisch), bis alle
        // 64 Chunk-Keys committed sind, plus kurze Karenz für die GPU-Uploads.
        if (dR < innerR) {
            t.takeover = true;
            bool complete = true;
            for (int s = 0; s < 64 && complete; ++s) {
                const int cx = rx * 8 + (s & 7), cz = rz * 8 + (s >> 3);
                const int64_t ck = key(cx, cz);
                if (Chunk* c = getChunk(cx, cz)) {
                    if (c->uploadedLod < 0) complete = false; // Voxel-Mesh noch nicht committed
                } else {
                    auto ft = farState_.find(ck);
                    if (ft == farState_.end() || ft->second.inFlight) complete = false;
                }
            }
            if (!complete) {
                t.releaseDelay = 0;
            } else {
                if (t.releaseDelay < 3) ++t.releaseDelay; // ~12 Ticks Karenz, ohne uint8-Wrap
                // Freigabe erst bei KOMPLETT leerer Upload-Queue: der Zähler ist
                // global — bei Teil-Backlog (<= 64) könnten genau die eigenen 64
                // Ersatz-Tiles noch ausstehen (Region verschwände vor dem Ersatz →
                // Blink-Loch beim Flug). Die Überlappung ist dank Polygon-Offset
                // unsichtbar, spätes Freigeben kostet nichts Sichtbares.
                if (t.releaseDelay >= 3 &&
                    render::RegionMeshStore::pendingUploadCount() == 0) {
                    if (render::RegionMeshStore::enabled()) {
                        ChunkMeshUploadRequest rel;
                        rel.chunkX     = rx * 8;
                        rel.chunkZ     = rz * 8;
                        rel.regionTile = true; // leer = FarRegion-Slot + GL freigeben
                        render::RegionMeshStore::enqueue(std::move(rel));
                    }
                    it = farRegionState_.erase(it);
                    continue;
                }
            }
            ++it;
            continue;
        }
        t.takeover     = false; // wieder rausgeflogen (Kamera zurückgewichen)
        t.releaseDelay = 0;

        // rebuildAll-Support: budgetierter Re-Request.
        if (!t.inFlight && t.dirty && budget > 0) {
            if (enqueueFarRegionRequest(rx, rz)) {
                t.inFlight = true;
                t.dirty    = false;
                --budget;
            }
        }
        ++it;
    }
    statFarRegions_.store(static_cast<int>(farRegionState_.size()), std::memory_order_relaxed);
}

int ChunkManager::desiredLodForDistance(int dist) const {
    // Bänder aus game.json (setLodBands), Defaults: 2/5/9/15/21. Näher = feiner;
    // LOD 4–6 nutzen in Terrain-Welten die adaptive, gefilterte Höhenfläche.
    //   <= b0 → LOD 0 (full greedy, textured)
    //   <= b1 → LOD 1 (greedy, skip buried slices, textured)
    //   <= b2 → LOD 3 (textured adaptive terrain surface)
    //   <= b3 → LOD 4 (flat adaptive terrain surface, same geometry)
    //   <= b4 → LOD 5 (4-block grid)
    //   sonst → LOD 6 (8-block grid)
    if (dist <= lodBands_[0]) return 0;
    if (dist <= lodBands_[1]) return 1;
    if (dist <= lodBands_[2]) return 3;
    if (dist <= lodBands_[3]) return 4;
    if (dist <= lodBands_[4]) return 5;
    return 6;
}

glm::vec2 ChunkManager::lodMorphRangeChunks(int boundaryIndex) const {
    if (boundaryIndex < 1 || boundaryIndex >= static_cast<int>(lodBands_.size()))
        return {0.f, 0.f};

    // LOD choice uses integer distance from the chunk origin, while the shader
    // morphs each vertex by its continuous world distance (up to one chunk
    // nearer/farther than that origin). Start only after this LOD can be entered
    // from the finer band; finish before it can be re-entered from the coarser
    // band. This keeps a newly selected mesh at the same endpoint as the mesh it
    // replaces, including while hysteresis delays the rebuild.
    const float morphStart = static_cast<float>(
        lodBands_[boundaryIndex - 1] +
        lodHysteresisAt(boundaryIndex - 1, lodBands_) + 2);
    const float morphEnd = static_cast<float>(
        lodBands_[boundaryIndex] -
        lodHysteresisAt(boundaryIndex, lodBands_) - 1);
    return {morphStart, std::max(morphStart + 0.001f, morphEnd)};
}

void ChunkManager::updateChunkLods(int camCX, int camCZ) {
    // Kleine, budgetierte Batches verhindern einen Loader-Burst nach einem
    // großen Kamerasprung. Die Kandidaten werden nach Kameranähe sortiert, damit
    // der feste Batch nicht von der zufälligen unordered_map-Reihenfolge abhängt.
    int budget = 48;
    struct LodCandidate {
        int cx;
        int cz;
        int dist;
        int lodDelta;
    };
    std::vector<LodCandidate> candidates;

    for (auto& [k, chunk] : chunks_) {
        if (chunk->uploadedLod < 0 || inFlight_.count(k)) continue;

        const int dist = std::max(std::abs(chunk->getChunkX() - camCX),
                                  std::abs(chunk->getChunkZ() - camCZ));
        const int wantedLod = lodWithDistanceHysteresis(dist, chunk->uploadedLod, lodBands_);
        if (wantedLod == chunk->uploadedLod) continue;
        candidates.push_back({chunk->getChunkX(), chunk->getChunkZ(), dist,
                              std::abs(wantedLod - chunk->uploadedLod)});
    }

    std::sort(candidates.begin(), candidates.end(), [](const LodCandidate& a,
                                                        const LodCandidate& b) {
        if (a.dist != b.dist) return a.dist < b.dist;
        return a.lodDelta > b.lodDelta;
    });

    for (const LodCandidate& candidate : candidates) {
        if (budget <= 0) break;
        // Re-evaluate from the uploaded LOD: the candidate may be in a hysteresis
        // band, so its actual target is not always the stateless distance LOD.
        Chunk* chunk = getChunk(candidate.cx, candidate.cz);
        if (!chunk || chunk->uploadedLod < 0 || inFlight_.count(key(candidate.cx, candidate.cz)))
            continue;
        const int currentTarget = lodWithDistanceHysteresis(
            candidate.dist, chunk->uploadedLod, lodBands_);
        if (currentTarget == chunk->uploadedLod) continue;

        // These meshes are already visible and their morph window is bounded.
        // Keep the re-mesh in the camera-sorted high-priority queue so a steady
        // stream of new chunks cannot delay it until after that window has passed.
        if (!requestMeshRebuild(candidate.cx, candidate.cz, currentTarget, true)) break;
        --budget;
    }
}

void ChunkManager::checkDirtyChunks(int camCX, int camCZ, int budget) {
    for (auto& [k, chunk] : chunks_) {
        if (budget == 0) break; // erschöpft (budget<0 bleibt negativ → nie 0 → unbegrenzt)
        if (chunk->isDirty() && !inFlight_.count(k)) {
            int dist = std::max(std::abs(chunk->getChunkX() - camCX),
                                std::abs(chunk->getChunkZ() - camCZ));
            // Jeder Enqueue baut Nachbar-Masken → nur erfolgreiche zählen gegen das
            // Budget; nicht enqueuete (Cap voll) bleiben dirty und kommen wieder.
            // Geometrie-Edits remeshen auf der vorhandenen Stufe; nur ein Chunk
            // ohne erstes GPU-Mesh erhält seine Stufe aus der aktuellen Distanz.
            const int lod = chunk->uploadedLod >= 0
                ? chunk->uploadedLod : desiredLodForDistance(dist);
            if (requestMeshRebuild(chunk->getChunkX(), chunk->getChunkZ(), lod, true) && budget > 0) {
                --budget;
            }
        }
    }
}

void ChunkManager::drawChunks(Camera& cam, const Window& win, const BlockLib& blockLib, int renderDistance,
                              int occlusionRadius, const render::FogParams& fog) {
    // Region-Batching aktiv → eigener Pfad (ein MultiDraw pro Region-Bucket).
    if (render::RegionMeshStore::enabled()) {
        drawChunksRegions(cam, win, blockLib, renderDistance, occlusionRadius, fog);
        return;
    }

    // Iterates MeshLibrary::chunkMeshes_ (render-thread-only) — no access to chunks_.
    // Render style + primitive are derived per chunk from its built LOD
    // (gpuMesh.lodLevel), which was set by the global LOD at load time.
    const auto& meshMap = ChunkMeshLibrary::getChunkMeshMap();
    if (meshMap.empty()) return;

    Shader& shader = ShaderLibrary::get(ShaderType::CHUNK_SHADER);
    shader.use();
#ifdef GAME_DEV_LOD_COLORS
    const bool showLodColors = development::chunkLodColorsEnabled;
    shader.setBool("uShowLodColors", showLodColors);
#endif

    glm::mat4 proj     = win.getProjektion();
    glm::mat4 view     = cam.GetViewMatrixFromSnapshot();
    // Frustum aus der STANDARD-Projektion (nicht proj — das ist unter Reverse-Z
    // invertiert und liefert falsche Near/Far-Ebenen). Sichtkörper ist identisch.
    glm::mat4 viewProj = win.getFrustumProjektion() * view; // nur Frustum + Kamera
    shader.setInt("uTexArray", 0);

    // Camera world position + forward from the snapshot view matrix (thread-safe).
    // Position → render-distance test; forward → rotation detection for occlusion.
    glm::mat4 invView = glm::inverse(view);
    glm::vec3 camPos  = glm::vec3(invView[3]);
    glm::vec3 camFwd  = -glm::normalize(glm::vec3(invView[2]));
    int camCX = static_cast<int>(std::floor(camPos.x / CHUNK_SIZE));
    int camCZ = static_cast<int>(std::floor(camPos.z / CHUNK_SIZE));
    const int curveRadiusChunks = std::max(1, static_cast<int>(
        static_cast<float>(renderDistance) * s_drawDistanceFactor));
    const float curveRangeBlocks = terrainCurvatureRangeBlocks(curveRadiusChunks);
    Frustum frustum = extractFrustum(viewProj);

    // Camera-relative "floating origin" (see RenderRebase.h): draw all chunk geometry
    // relative to a coarse origin that tracks the camera so float32 positions stay small
    // and don't jitter at km distances. uChunkOrigin and the occlusion boxes are shifted
    // by -rebase; the +rebase folded into the view matrix cancels it, so the world
    // positions the GPU computes are exact. Frustum/camPos above stay in absolute space
    // (cull is translation-invariant; a chunk-granularity test needs no extra precision).
    glm::vec3 rebase      = renderRebase::originFor(camPos);
    glm::mat4 viewProjRel = proj * glm::translate(view, rebase);
    shader.setMat4("uViewProj", viewProjRel);

    // Fog: Distanz wird im Shader gegen die rebase-relative Kameraposition gemessen.
    shader.setVec3("uCamPosRel", camPos - rebase);
    shader.setVec2("uTerrainCurveParams", glm::vec2(curveRangeBlocks, terrainCurvature_));
    shader.setVec2("uFarMorphRangeChunks", farMorphRangeChunks(camPos));
    shader.setVec2("uLod4MorphRangeChunks", lodMorphRangeChunks(3));
    shader.setVec2("uLod5MorphRangeChunks", lodMorphRangeChunks(4));
    shader.setVec3("uFogColor", fog.color);
    shader.setFloat("uFogStart", fog.start);
    shader.setFloat("uFogEnd", fog.end);
    shader.setVec3("uFogHaze", glm::vec3(fog.hazeStart,
                                         1.f / (fog.hazeEnd - fog.hazeStart), fog.hazeMax));
    shader.setVec2("uTexFade", texFadeParams()); // s. setTextureFadePct

    // Texture-Array (Unit 0) + Block-Palette als Textur (Unit 1, 16×64 RGBA).
    int count = blockLib.blockCount();
    int boundTexArray = -1;
    for (int id = 1; id < count && boundTexArray < 0; ++id)
        if (blockLib.getBlockDef(id).textureManagerID >= 0)
            boundTexArray = blockLib.getBlockDef(id).textureManagerID;
    if (boundTexArray >= 0)
        TextureManager::bindTextureArray(boundTexArray, 0);
    shader.setBool("uAdaptiveTerrainTexture", boundTexArray >= 0);

    glBindSampler(0, chunkSampler());


    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, blockPaletteTex(blockLib));
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, blockOverlayLutTex(blockLib));
    // Overlay-Kachelblatt (Unit 3): eigenes Array, damit seine Aufloesung nicht
    // an die der Blocktexturen gebunden ist. Gleicher Sampler wie die Basis.
    if (const int overlayTex = blockLib.overlayManagerID(); overlayTex >= 0)
        TextureManager::bindTextureArray(overlayTex, 3);
    glBindSampler(3, chunkSampler());
    glActiveTexture(GL_TEXTURE0);
    shader.setInt("uPalette", 1);
    shader.setInt("uOverlayLut", 2);
    shader.setInt("uOverlayArray", 3);
    // Rand-Overlay global schaltbar (ImGui) — rein im Fragment-Shader, also
    // ohne Remesh wirksam.
    shader.setBool("uBlockOverlay", development::blockOverlayEnabled);

    // Persistent per-chunk occlusion state (render thread only). Keyed by chunk key.
    static std::unordered_map<int64_t, OcclState> occl;

    static unsigned frameCounter = 0;
    ++frameCounter;

    // While the camera is rotating, the set of occluders changes every frame, so
    // chunks coming out from behind others (disocclusion) would pop in one query
    // round-trip late. Detect rotation (forward vector changed beyond ~1.3°) and, on
    // those frames, force-draw all candidates — occlusion culling resumes its full
    // effect once the view settles. Errs toward drawing → no missing chunks on turns.
    static glm::vec3 prevFwd(0.0f);
    static bool      havePrevFwd = false;
    bool rotating = havePrevFwd && glm::dot(camFwd, prevFwd) < 0.99973f; // cos(~1.33°)
    prevFwd = camFwd;
    havePrevFwd = true;

    // --- Gather draw candidates: distance + frustum cull; collect far meshes to free.
    struct DrawItem {
        int64_t k;
        const ChunkGpuMesh* mesh;
        glm::vec3 origin, mn, mx;
        int  dist;
        bool camInside;
    };
    std::vector<DrawItem> items;
    items.reserve(meshMap.size());
    std::vector<std::pair<int,int>> toRelease;

    for (const auto& [k, gpuMesh] : meshMap) {
        if (!gpuMesh.valid) continue;

        // Render distance (Chebyshev, in chunks): too far → release its GPU mesh.
        int dist = std::max(std::abs(gpuMesh.chunkX - camCX),
                            std::abs(gpuMesh.chunkZ - camCZ));
        if (dist > std::max(1, static_cast<int>(
                static_cast<float>(renderDistance) * s_drawDistanceFactor))) {
            toRelease.emplace_back(gpuMesh.chunkX, gpuMesh.chunkZ);
            continue;
        }

        // Frustum culling: skip chunks outside the view cone. Origin stays at chunk
        // Y=0 (vertex Y is absolute 0..511 chunk-local); the cull AABB uses the mesh's
        // tight [minY, maxY] band so chunks above/below the cone are rejected.
        glm::vec3 origin(gpuMesh.chunkX * CHUNK_SIZE, 0.0f, gpuMesh.chunkZ * CHUNK_SIZE);
        glm::vec3 mn(origin.x, static_cast<float>(gpuMesh.minY), origin.z);
        glm::vec3 mx(origin.x + CHUNK_SIZE,
                     static_cast<float>(gpuMesh.maxY) + 1.0f,
                     origin.z + CHUNK_SIZE);
        expandBoundsForTerrainCurvature(mn, mx, camPos, curveRangeBlocks, terrainCurvature_);
        if (!aabbInFrustum(frustum, mn, mx)) continue;

        // Camera inside the (slightly expanded) AABB → the box would be clipped by the
        // near plane, making the occlusion test unreliable. Force-draw such chunks.
        bool camInside = camPos.x >= mn.x - 1.0f && camPos.x <= mx.x + 1.0f &&
                         camPos.y >= mn.y - 1.0f && camPos.y <= mx.y + 1.0f &&
                         camPos.z >= mn.z - 1.0f && camPos.z <= mx.z + 1.0f;

        items.push_back({k, &gpuMesh, origin, mn, mx, dist, camInside});
    }

    // Front-to-back: nearer chunks rasterise first so they occlude the rest.
    std::sort(items.begin(), items.end(),
              [](const DrawItem& a, const DrawItem& b){ return a.dist < b.dist; });

    // --- Resolve last frame's occlusion queries (no stall: skip if not yet ready).
    for (const DrawItem& it : items) {
        OcclState& st = occl[it.k];

        // A chunk that was NOT a frustum candidate last frame just rotated/moved into
        // view; its stored visibility is stale. Also, while the camera is rotating we
        // force-draw every candidate (see `rotating` above). Either way: draw now and
        // discard the stale query — otherwise it would pop in 1+ frames late on turns.
        bool justEntered = (st.lastSeen != frameCounter - 1);
        st.lastSeen = frameCounter;
        if (justEntered || rotating) {
            st.visible = true;
            st.occludedResults = 0;
            st.pending = false;   // discard the stale query result
            continue;
        }

        if (st.pending && st.query) {
            GLuint avail = 0;
            glGetQueryObjectuiv(st.query, GL_QUERY_RESULT_AVAILABLE, &avail);
            if (avail) {
                GLuint res = 0;
                glGetQueryObjectuiv(st.query, GL_QUERY_RESULT, &res);
                if (res != 0) {
                    st.visible = true;
                    st.occludedResults = 0;
                } else {
                    // Einzelne Nullresultate entstehen bei bewegter Kamera und
                    // an LOD-/Chunkkanten. Erst mehrere stabile Resultate dürfen
                    // einen Chunk ausblenden.
                    ++st.occludedResults;
                    if (st.occludedResults >= 2) st.visible = false;
                }
                st.pending = false;
            }
        }
    }

    // --- Pass A: draw the chunks marked visible (writes colour + depth).
    // Backface culling for the chunk pass only: the mesher winds quads CW as seen from
    // outside, so the visible outer side is GL_BACK → cull GL_FRONT. Restored below.
    glEnable(GL_CULL_FACE);
    glCullFace(GL_FRONT);

    int lastRenderMode = -1; // set uRenderMode only when it actually changes
    // Einblenden neu erschienener Chunks (Pendant zum Region-Pfad). Fadende
    // Chunks überspringt der Hauptdurchgang und zeichnet sie danach geblendet.
    const double nowT      = glfwGetTime();
    const double appearDur = std::max(0.0001,
                                      static_cast<double>(render::RegionMeshStore::appearFadeSeconds()));
    std::vector<const DrawItem*> fadingItems;
    for (const DrawItem& it : items) {
        OcclState& st = occl[it.k];
        if (it.camInside) st.visible = true; // never cull the chunk we're standing in
        if (!st.visible) continue;

        const ChunkGpuMesh& gm = *it.mesh;
        shader.setVec3("uChunkOrigin", it.origin - rebase);
        shader.setInt("uDebugLod", gm.lodLevel); // shader also uses it for far morphing
        int renderMode = gm.lodLevel <= CHUNK_TEXTURE_MAX_LOD ? 0 : 1;
        if (renderMode != lastRenderMode) {
            shader.setInt("uRenderMode", renderMode);
            lastRenderMode = renderMode;
        }
        // Points-LOD bleibt außen vor: kein Index-Buffer, glDrawElements zöge
        // nichts — und im Fernband erledigt der Fog das Auftauchen ohnehin.
        if (gm.lodLevel < CHUNK_POINT_LOD && gm.appearStart > 0.0 &&
            (nowT - gm.appearStart) < appearDur) { fadingItems.push_back(&it); continue; }

        glBindVertexArray(gm.vao);
        if (gm.lodLevel >= CHUNK_POINT_LOD) {
            glPointSize(4.0f);
            glDrawArrays(GL_POINTS, 0, gm.vertexCount);
        } else {
            glDrawElements(GL_TRIANGLES, gm.indexCount, GL_UNSIGNED_INT, nullptr);
        }
        ++drawstats::drawCalls;
        ++drawstats::subDraws;
    }
    // Einblendende Chunks danach mit echtem Alpha darüber (wie Pass A2 im
    // Region-Pfad): Blending an, Depth-Write aus, Depth-Test bleibt.
    if (!fadingItems.empty()) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        for (const DrawItem* fi : fadingItems) {
            const ChunkGpuMesh& gm = *fi->mesh;
            const float fade = 1.0f - static_cast<float>(
                std::clamp((nowT - gm.appearStart) / appearDur, 0.0, 1.0));
            shader.setVec3("uChunkOrigin", fi->origin - rebase);
            shader.setFloat("uFadeScalar", fade);
            shader.setInt("uDebugLod", gm.lodLevel);
            const int renderMode = gm.lodLevel <= CHUNK_TEXTURE_MAX_LOD ? 0 : 1;
            if (renderMode != lastRenderMode) {
                shader.setInt("uRenderMode", renderMode);
                lastRenderMode = renderMode;
            }
            glBindVertexArray(gm.vao);
            glDrawElements(GL_TRIANGLES, gm.indexCount, GL_UNSIGNED_INT, nullptr);
            ++drawstats::drawCalls;
            ++drawstats::subDraws;
        }
        // Noch mit gebundenem Chunk-Programm zurücksetzen (glUniform1f trifft
        // immer das AKTUELLE Programm; Pass B bindet gleich das Occlusion-Programm).
        shader.setFloat("uFadeScalar", 0.0f);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }

    // --- Pass B: re-test every candidate's bounding box for next frame. Depth test
    // on, colour/depth writes off, no face culling → "any sample passed" tells us
    // whether the box is visible against the depth filled in pass A.
    OcclusionGL& occGL = occlusionGL();
    glDisable(GL_CULL_FACE);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask(GL_FALSE);
    glUseProgram(occGL.program);
    glUniformMatrix4fv(occGL.uViewProj, 1, GL_FALSE, &viewProjRel[0][0]);
    glBindVertexArray(occGL.vao);

    for (const DrawItem& it : items) {
        OcclState& st = occl[it.k];
        if (it.camInside) {
            st.visible = true;
            st.occludedResults = 0;
            st.pending = false;
            continue; // tested as always-visible
        }
        if (!st.query) glGenQueries(1, &st.query);
        // Same camera-relative origin as the geometry drawn in pass A (see rebase above).
        glm::vec3 bmn = it.mn - rebase;
        glm::vec3 bmx = it.mx - rebase;
        glUniform3f(occGL.uBoxMin, bmn.x, bmn.y, bmn.z);
        glUniform3f(occGL.uBoxMax, bmx.x, bmx.y, bmx.z);
        glBeginQuery(GL_ANY_SAMPLES_PASSED, st.query);
        glDrawElements(GL_TRIANGLES, 36, GL_UNSIGNED_INT, nullptr);
        glEndQuery(GL_ANY_SAMPLES_PASSED);
        st.pending = true;
        ++drawstats::occlQueries;
    }

    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);

    // --- Free far meshes and their occlusion queries.
    for (const auto& [cx, cz] : toRelease) {
        int64_t rk = key(cx, cz);
        auto qit = occl.find(rk);
        if (qit != occl.end()) {
            if (qit->second.query) glDeleteQueries(1, &qit->second.query);
            occl.erase(qit);
        }
        ChunkMeshLibrary::releaseChunkMesh(cx, cz);
    }

    glBindVertexArray(0);
    glBindSampler(0, 0);
    glBindSampler(3, 0);
    glCullFace(GL_BACK);      // restore GL defaults for the next pass
    glDisable(GL_CULL_FACE);
}

void ChunkManager::drawChunksRegions(Camera& cam, const Window& win, const BlockLib& blockLib,
                                     int renderDistance, int occlusionRadius,
                                     const render::FogParams& fog) {
    // Spiegelt drawChunks, arbeitet aber auf RegionMeshStore::regions() (render-thread-
    // only): ein glMultiDrawElementsBaseVertex pro Region-Bucket statt ein Draw pro
    // Chunk, und eine Occlusion-Query pro Region statt pro Chunk.
    using render::Region;
    using render::RegionBucket;
    using render::BucketKind;
    using render::RegionMeshStore;

    // glMultiDrawElementsBaseVertex ist core seit GL 3.2 → im 3.3-Context garantiert.
    // Defensiver Einmal-Check gegen kaputte Treiber/Loader.
    static bool mdChecked = false;
    if (!mdChecked) {
        mdChecked = true;
        if (!glMultiDrawElementsBaseVertex || !glMultiDrawArrays)
            std::cerr << "[ChunkManager] glMultiDrawElementsBaseVertex/glMultiDrawArrays "
                         "nicht geladen — Region-Rendering wird nichts zeichnen!" << std::endl;
    }

    auto& regionMap = RegionMeshStore::regions();
    if (regionMap.empty()) return;

    // LOD-Cross-Fade: laufende Fades altern lassen (fertige freigeben/stabilisieren);
    // pro noch fadendem Slot leiten wir unten den Alpha-Anteil ab.
    const double fadeNow = glfwGetTime();
    const double fadeDur = std::max(0.0001, static_cast<double>(RegionMeshStore::lodFadeSeconds()));
    const bool   doFade  = RegionMeshStore::lodCrossFade();
    // Einblenden neuer Chunks per Alpha, unabhängig vom LOD-Cross-Fade.
    const double appearDur = std::max(0.0001,
                                      static_cast<double>(RegionMeshStore::appearFadeSeconds()));
    RegionMeshStore::advanceFades(fadeNow);

    Shader& shader = ShaderLibrary::get(ShaderType::CHUNK_REGION_SHADER);
    shader.use();
#ifdef GAME_DEV_LOD_COLORS
    const bool showLodColors = development::chunkLodColorsEnabled;
    shader.setBool("uShowLodColors", showLodColors);
#endif

    glm::mat4 proj     = win.getProjektion();
    glm::mat4 view     = cam.GetViewMatrixFromSnapshot();
    // Frustum aus der STANDARD-Projektion (nicht proj — das ist unter Reverse-Z
    // invertiert und liefert falsche Near/Far-Ebenen). Sichtkörper ist identisch.
    glm::mat4 viewProj = win.getFrustumProjektion() * view; // nur Frustum + Kamera
    shader.setInt("uTexArray", 0);

    glm::mat4 invView = glm::inverse(view);
    glm::vec3 camPos  = glm::vec3(invView[3]);
    glm::vec3 camFwd  = -glm::normalize(glm::vec3(invView[2]));
    int camCX = static_cast<int>(std::floor(camPos.x / CHUNK_SIZE));
    int camCZ = static_cast<int>(std::floor(camPos.z / CHUNK_SIZE));
    const int curveRadiusChunks = std::max(1, static_cast<int>(
        static_cast<float>(renderDistance) * s_drawDistanceFactor));
    const float curveRangeBlocks = terrainCurvatureRangeBlocks(curveRadiusChunks);
    Frustum frustum = extractFrustum(viewProj);

    // Camera-relative "floating origin" — identisch zum per-Chunk-Pfad (s. drawChunks).
    glm::vec3 rebase      = renderRebase::originFor(camPos);
    glm::mat4 viewProjRel = proj * glm::translate(view, rebase);
    shader.setMat4("uViewProj", viewProjRel);

    shader.setVec3("uCamPosRel", camPos - rebase);
    shader.setVec2("uTerrainCurveParams", glm::vec2(curveRangeBlocks, terrainCurvature_));
    shader.setVec2("uFarMorphRangeChunks", farMorphRangeChunks(camPos));
    shader.setVec2("uLod4MorphRangeChunks", lodMorphRangeChunks(3));
    shader.setVec2("uLod5MorphRangeChunks", lodMorphRangeChunks(4));
    shader.setVec3("uFogColor", fog.color);
    shader.setFloat("uFogStart", fog.start);
    shader.setFloat("uFogEnd", fog.end);
    shader.setVec3("uFogHaze", glm::vec3(fog.hazeStart,
                                         1.f / (fog.hazeEnd - fog.hazeStart), fog.hazeMax));
    shader.setVec2("uTexFade", texFadeParams()); // s. setTextureFadePct
    // GLSL-Uniforms defaulten auf 0 — ohne explizites Set kollabiert alle Geometrie auf x=z=0.
    shader.setFloat("uCoordScaleXZ", 1.0f);

    // Texture-Array (Unit 0) + Block-Palette als Textur (Unit 1, 16×64 RGBA).
    int count = blockLib.blockCount();
    int boundTexArray = -1;
    for (int id = 1; id < count && boundTexArray < 0; ++id)
        if (blockLib.getBlockDef(id).textureManagerID >= 0)
            boundTexArray = blockLib.getBlockDef(id).textureManagerID;
    if (boundTexArray >= 0)
        TextureManager::bindTextureArray(boundTexArray, 0);
    shader.setBool("uAdaptiveTerrainTexture", boundTexArray >= 0);
    glBindSampler(0, chunkSampler());
    // Mip-LOD-Bias pro Frame anwenden → game.json-Regler live wirksam + robust
    // gegen Sampler-Erzeugungs-Reihenfolge/World-Switch (Render-Thread hat GL).
    glSamplerParameterf(chunkSampler(), GL_TEXTURE_LOD_BIAS, s_chunkLodBias);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, blockPaletteTex(blockLib));
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, blockOverlayLutTex(blockLib));
    // Overlay-Kachelblatt (Unit 3): eigenes Array, damit seine Aufloesung nicht
    // an die der Blocktexturen gebunden ist. Gleicher Sampler wie die Basis.
    if (const int overlayTex = blockLib.overlayManagerID(); overlayTex >= 0)
        TextureManager::bindTextureArray(overlayTex, 3);
    glBindSampler(3, chunkSampler());
    glActiveTexture(GL_TEXTURE0);
    shader.setInt("uPalette", 1);
    shader.setInt("uOverlayLut", 2);
    shader.setInt("uOverlayArray", 3);
    // Rand-Overlay global schaltbar (ImGui) — rein im Fragment-Shader, also
    // ohne Remesh wirksam.
    shader.setBool("uBlockOverlay", development::blockOverlayEnabled);

    static unsigned frameCounter = 0;
    ++frameCounter;

    // Rotations-Erkennung wie im per-Chunk-Pfad: beim Drehen alle Kandidaten zeichnen,
    // sonst poppen disoccludete Regionen eine Query-Latenz zu spät auf.
    static glm::vec3 prevFwd(0.0f);
    static bool      havePrevFwd = false;
    bool rotating = havePrevFwd && glm::dot(camFwd, prevFwd) < 0.99973f; // cos(~1.33°)
    prevFwd = camFwd;
    havePrevFwd = true;

    // Translations-Erkennung: Rotation allein reicht nicht — beim geraden
    // Vorwärtsflug klebte eine als verdeckt markierte Region sonst unsichtbar
    // fest, bis man rotiert oder sie das Frustum verlässt. Jeder Kamera-Chunk-
    // Wechsel erzwingt eine Neubewertung (gleiches Muster wie `rotating`).
    static int prevCamCX = INT_MIN, prevCamCZ = INT_MIN;
    bool movedChunk = prevCamCX != INT_MIN && (camCX != prevCamCX || camCZ != prevCamCZ);
    prevCamCX = camCX;
    prevCamCZ = camCZ;

    constexpr int   RS = render::REGION_SIZE_CHUNKS;                 // 8 Chunks
    constexpr float RW = static_cast<float>(RS * CHUNK_SIZE);        // 128 Blöcke

    // Gezeichnet wird etwas näher als geladen (s. setDrawDistanceFactor).
    const int drawDistance = std::max(1, static_cast<int>(
        static_cast<float>(renderDistance) * s_drawDistanceFactor));

    struct DrawItem {
        Region*   region;
        glm::vec3 mn, mx;
        int       dist;
        bool      camInside;
        bool      noQuery;   // keine Occlusion-Query: Fernband oder O-Toggle aus
        bool      allIn;     // Region komplett im Frustum ⇒ Per-Slot-Test entfällt
    };
    // Render-Thread-only Scratch (wie frameCounter/prevFwd): static, damit der
    // Heap nicht jeden Frame ~20 KB neu holt und wieder freigibt.
    static std::vector<DrawItem> items;
    static std::vector<int64_t>  toRelease;
    items.clear();
    toRelease.clear();
    items.reserve(regionMap.size());

    for (auto& [rk, region] : regionMap) {
        // Leergeräumte Regionen (alle Slots released) aufräumen.
        if (region.chunkCount <= 0) {
            toRelease.push_back(rk);
            continue;
        }

        // Distanz = Chebyshev vom Kamera-Chunk zum NÄCHSTEN Chunk der Region
        // (Kamera-Chunk aufs Region-Rechteck geklemmt).
        int nearCX = std::clamp(camCX, region.regionX * RS, region.regionX * RS + RS - 1);
        int nearCZ = std::clamp(camCZ, region.regionZ * RS, region.regionZ * RS + RS - 1);
        int dist = std::max(std::abs(nearCX - camCX), std::abs(nearCZ - camCZ));
        // Zeichen-Radius < Lade-Radius (s. setDrawDistanceFactor): der äußerste
        // geladene Ring bleibt auf der GPU, wird aber noch nicht gezeichnet. Beim
        // Vorwärtsfliegen ist er dadurch schon fertig, wenn er sichtbar wird —
        // statt genau an der Sichtgrenze aufzutauchen. GELÖST wird weiterhin erst
        // ab dem vollen Lade-Radius, sonst würde der Ring dauernd neu hochgeladen.
        if (dist > drawDistance) {
            // Release-Marge +2: ausgerichtet auf die farState_-Erase-Marge, sonst
            // reißen beim Zurückfliegen Loch-Ringe (Tile-State weg, Slot auch weg,
            // aber kein Re-Stream, weil der Cursor schon drüber hinaus ist).
            if (dist > renderDistance + 2)
                toRelease.push_back(rk);
            continue;
        }

        glm::vec3 mn(region.regionX * RW, static_cast<float>(region.minY), region.regionZ * RW);
        glm::vec3 mx(mn.x + RW, static_cast<float>(region.maxY) + 1.0f, mn.z + RW);
        expandBoundsForTerrainCurvature(mn, mx, camPos, curveRangeBlocks, terrainCurvature_);
        if (!aabbInFrustum(frustum, mn, mx)) continue;
        const bool allIn = aabbFullyInFrustum(frustum, mn, mx);

        bool camInside = camPos.x >= mn.x - 1.0f && camPos.x <= mx.x + 1.0f &&
                         camPos.y >= mn.y - 1.0f && camPos.y <= mx.y + 1.0f &&
                         camPos.z >= mn.z - 1.0f && camPos.z <= mx.z + 1.0f;

        // Queries nur fürs teure Nahband (dist <= occlusionRadius; < 0 = O-Toggle
        // aus). Mid-/Fernband wird IMMER gezeichnet: die flache LOD-Geometrie ist
        // billiger zu zeichnen als zu testen, und Queries gegen die groben (zu
        // hohen) LOD-Meshes davor erzeugen dauerhafte Silhouetten-Löcher.
        const bool noQuery = occlusionRadius < 0 || dist > occlusionRadius;

        items.push_back({&region, mn, mx, dist, camInside, noQuery, allIn});
    }

    // Front-to-back: nähere Regionen füllen den Depth-Buffer zuerst.
    std::sort(items.begin(), items.end(),
              [](const DrawItem& a, const DrawItem& b){ return a.dist < b.dist; });

    // --- Letzte Occlusion-Queries auflösen (1-Frame-Latenz, kein Stall).
    for (const DrawItem& it : items) {
        Region& r = *it.region;
        bool justEntered = (r.lastSeen != frameCounter - 1);
        r.lastSeen = frameCounter;
        // Query-freie Regionen: immer sichtbar, nie eine Query offen lassen (deckt
        // auch stale pending-Queries ehemals gemischter/naher Regionen ab).
        if (it.noQuery) {
            r.visible = true;
            r.occludedResults = 0;
            r.pending = false;
            continue;
        }
        if (justEntered || rotating || movedChunk) {
            r.visible = true;
            r.occludedResults = 0;
            r.pending = false;
            continue;
        }
        if (r.pending && r.query) {
            GLuint avail = 0;
            glGetQueryObjectuiv(r.query, GL_QUERY_RESULT_AVAILABLE, &avail);
            if (avail) {
                GLuint res = 0;
                glGetQueryObjectuiv(r.query, GL_QUERY_RESULT, &res);
                if (res != 0) {
                    r.visible = true;
                    r.occludedResults = 0;
                } else {
                    ++r.occludedResults;
                    if (r.occludedResults >= 2) r.visible = false;
                }
                r.pending = false;
            }
        }
    }

    // --- Pass A: sichtbare Regionen zeichnen (ein MultiDraw pro Bucket).
    glEnable(GL_CULL_FACE);
    glCullFace(GL_FRONT); // Mesher windet CW von außen gesehen (s. drawChunks)

    // Der neue Mesh wird eingeblendet, während sein Vorgänger voll deckend
    // darunter liegen bleibt. Neue Chunks verwenden denselben Alpha-Pass.
    auto fadeOf = [&](const render::SlotAlloc& sa) {
        float f = 0.f;
        if (sa.appearStart > 0.0)
            f = 1.0f - static_cast<float>(
                std::clamp((fadeNow - sa.appearStart) / appearDur, 0.0, 1.0));
        if (doFade && sa.fadeDir > 0)
            f = std::max(f, 1.0f - static_cast<float>(
                std::clamp((fadeNow - sa.fadeStart) / fadeDur, 0.0, 1.0)));
        return f;
    };
    // Billiger Vorab-Test: zwei Feld-Vergleiche statt der clamp-Rechnerei in
    // fadeOf. Läuft pro Slot und Frame (~135k mal bei 529 Regionen), deshalb
    // muss der Normalfall "fadet nicht" ohne Arithmetik durchkommen.
    auto maybeFading = [&](const render::SlotAlloc& sa) {
        return sa.appearStart > 0.0 || (doFade && sa.fadeDir > 0);
    };
    // Fadende Slots brauchen den zweiten Pass (Blending, Depth-Write aus), aber
    // keinen eigenen Draw-Call: Alpha kommt pro Slot aus einem Uniform-Array.
    std::array<float, render::REGION_SLOT_COUNT> fadeArr{};
    // Spiegelt den Uniform-Zustand des Programms: ein Null-Array muss nur
    // hochgeladen werden, wenn vorher ein Nicht-Null-Array drin stand. MUSS
    // static sein (Render-Thread-only wie frameCounter/prevFwd unten) — der
    // Uniform-Zustand überlebt den Frame, eine frame-lokale Variable hielte ihn
    // beim nächsten Frame fälschlich für null und überschriebe ein
    // stehengebliebenes Array nie.
    static bool fadeArrSet = false;
    // Hotpath (Pass A/T ohne fadende Slots): O(1), kein Uniform-Upload, keine
    // Schleife — nur wenn zuletzt ein Nicht-Null-Array drinstand, wird einmal
    // genullt. Das hier lief vorher als 64er-Schleife vor JEDEM Bucket-Draw.
    auto clearFadeUniform = [&]() {
        if (!fadeArrSet) return;
        fadeArr.fill(0.f);
        shader.setFloatArray("uSlotFade", render::REGION_SLOT_COUNT, fadeArr.data());
        fadeArrSet = false;
    };
    auto uploadFadeArr = [&](const RegionBucket& b) {
        bool any = false;
        for (int s = 0; s < render::REGION_SLOT_COUNT; ++s) {
            const float f = b.slots[s].live ? fadeOf(b.slots[s]) : 0.f;
            fadeArr[s] = f;
            any = any || f > 0.f;
        }
        if (!any) { clearFadeUniform(); return; }
        shader.setFloatArray("uSlotFade", render::REGION_SLOT_COUNT, fadeArr.data());
        fadeArrSet = true;
    };

    // Buckets mit fadenden Slots, in Pass A eingesammelt — Pass A2 läuft NUR
    // über diese. Sonst wäre er ein zweiter Vollscan über alle Regionen und
    // Slots und würde die Frame-Zeit im Leerlauf glatt verdoppeln.
    struct FadeBucket { Region* region; int bi; bool allIn; };
    static std::vector<FadeBucket> fadeBuckets;
    fadeBuckets.clear();

    int lastRenderMode = -1;
    for (const DrawItem& it : items) {
        Region& r = *it.region;
        if (it.camInside) r.visible = true;
        if (!r.visible) continue;

        glm::vec3 regionOrigin(r.regionX * RW, 0.0f, r.regionZ * RW);
        shader.setVec3("uRegionOrigin", regionOrigin - rebase);

        for (int bi = 0; bi < static_cast<int>(BucketKind::COUNT); ++bi) {
            // TransparentTri läuft im eigenen Blending-Pass (Pass T, nach Pass B).
            if (bi == static_cast<int>(BucketKind::TransparentTri)) continue;
            RegionBucket& b = r.buckets[bi];
            if (b.liveCount == 0 || !b.vao) continue;
            const bool isPoints   = bi == static_cast<int>(BucketKind::Points);
            const int  bucketMode = bi == static_cast<int>(BucketKind::TexturedTri) ? 0 : 1;

            // Per-Slot-Frustum-Trim: 64 billige AABB-Tests sparen Sub-Draws an den
            // Sichtkegel-Rändern (eine Region ist 128 m breit).
            bool bucketFades = false; // fadende Slots → dieser Bucket kommt in Pass A2
            b.counts.clear(); b.idxOffsets.clear(); b.baseVerts.clear(); b.firsts.clear();
            for (int s = 0; s < render::REGION_SLOT_COUNT; ++s) {
                const render::SlotAlloc& sa = b.slots[s];
                if (!sa.live || sa.usedVerts == 0) continue;
                if (!it.allIn) { // Region komplett im Bild ⇒ Slot-Test überflüssig
                    glm::vec3 cmn(regionOrigin.x + (s & 7) * static_cast<float>(CHUNK_SIZE),
                                  static_cast<float>(sa.minY),
                                  regionOrigin.z + (s >> 3) * static_cast<float>(CHUNK_SIZE));
                    glm::vec3 cmx(cmn.x + CHUNK_SIZE, static_cast<float>(sa.maxY) + 1.0f,
                                  cmn.z + CHUNK_SIZE);
                    expandBoundsForTerrainCurvature(cmn, cmx, camPos,
                                                    curveRangeBlocks, terrainCurvature_);
                    if (!aabbInFrustum(frustum, cmn, cmx)) continue;
                }

                // Einblendende Slots übernimmt Pass A2 (Blending, kein Depth-
                // Write). Ausblendende bleiben hier voll deckend sichtbar.
                if (!isPoints && maybeFading(sa) && fadeOf(sa) > 0.f) {
                    if (!bucketFades) {
                        bucketFades = true;
                        fadeBuckets.push_back({&r, bi, it.allIn});
                    }
                    continue;
                }

                if (sa.farTile) ++drawstats::subDrawsFar; // Diagnose, s. DrawStats.h
                if (isPoints) {
                    b.firsts.push_back(sa.verts.first);
                    b.counts.push_back(sa.usedVerts);
                } else {
                    b.counts.push_back(sa.usedIdx);
                    b.idxOffsets.push_back(reinterpret_cast<const void*>(
                        static_cast<intptr_t>(sa.idx.first) * static_cast<intptr_t>(sizeof(uint32_t))));
                    b.baseVerts.push_back(sa.verts.first);
                }
            }

            // Same-Bucket-Vorgänger bleiben voll deckend sichtbar und bilden
            // den Untergrund für den neuen Mesh.
            for (const render::OutgoingSlot& os : b.outgoing) {
                if (isPoints || os.usedIdx == 0) continue;
                if (!it.allIn) {
                    glm::vec3 omn(regionOrigin.x + (os.slot & 7) * static_cast<float>(CHUNK_SIZE),
                                  static_cast<float>(os.minY),
                                  regionOrigin.z + (os.slot >> 3) * static_cast<float>(CHUNK_SIZE));
                    glm::vec3 omx(omn.x + CHUNK_SIZE, static_cast<float>(os.maxY) + 1.0f,
                                  omn.z + CHUNK_SIZE);
                    expandBoundsForTerrainCurvature(omn, omx, camPos,
                                                    curveRangeBlocks, terrainCurvature_);
                    if (!aabbInFrustum(frustum, omn, omx)) continue;
                }
                b.counts.push_back(os.usedIdx);
                b.idxOffsets.push_back(reinterpret_cast<const void*>(
                    static_cast<intptr_t>(os.idx.first) * static_cast<intptr_t>(sizeof(uint32_t))));
                b.baseVerts.push_back(os.verts.first);
            }
            if (b.counts.empty()) continue;

            if (bucketMode != lastRenderMode) {
                shader.setInt("uRenderMode", bucketMode);
                lastRenderMode = bucketMode;
            }
            clearFadeUniform(); // Batch-Hotpath ist immer voll deckend (O(1))

            glBindVertexArray(b.vao);
            if (isPoints) {
                glPointSize(4.0f);
                glMultiDrawArrays(GL_POINTS, b.firsts.data(), b.counts.data(),
                                  static_cast<GLsizei>(b.counts.size()));
            } else {
                glMultiDrawElementsBaseVertex(GL_TRIANGLES, b.counts.data(), GL_UNSIGNED_INT,
                                              b.idxOffsets.data(),
                                              static_cast<GLsizei>(b.counts.size()),
                                              b.baseVerts.data());
            }
            ++drawstats::drawCalls;
            drawstats::subDraws += static_cast<int>(b.counts.size());
        }
    }

    // --- Pass A2: einblendende Slots mit Alpha über Pass A legen.
    // Depth-Write AUS, Depth-Test an — verdeckte Chunks bleiben verdeckt.
    // Struktur spiegelt Pass A, nur mit umgekehrtem Slot-Filter, damit auch hier
    // ein MultiDraw pro Region-Bucket rausfällt statt eines Draws pro Chunk.
    if (!fadeBuckets.empty()) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);

        for (const FadeBucket& fb : fadeBuckets) {
            Region& r = *fb.region;
            RegionBucket& b = r.buckets[fb.bi];
            if (b.liveCount == 0 || !b.vao) continue;
            const int bucketMode = fb.bi == static_cast<int>(BucketKind::TexturedTri) ? 0 : 1;
            glm::vec3 regionOrigin(r.regionX * RW, 0.0f, r.regionZ * RW);

            b.counts.clear(); b.idxOffsets.clear(); b.baseVerts.clear();
            for (int s = 0; s < render::REGION_SLOT_COUNT; ++s) {
                const render::SlotAlloc& sa = b.slots[s];
                if (!sa.live || sa.usedVerts == 0) continue;
                if (!maybeFading(sa) || fadeOf(sa) <= 0.f) continue; // in Pass A gezeichnet
                if (!fb.allIn) {
                    glm::vec3 cmn(regionOrigin.x + (s & 7) * static_cast<float>(CHUNK_SIZE),
                                  static_cast<float>(sa.minY),
                                  regionOrigin.z + (s >> 3) * static_cast<float>(CHUNK_SIZE));
                    glm::vec3 cmx(cmn.x + CHUNK_SIZE, static_cast<float>(sa.maxY) + 1.0f,
                                  cmn.z + CHUNK_SIZE);
                    expandBoundsForTerrainCurvature(cmn, cmx, camPos,
                                                    curveRangeBlocks, terrainCurvature_);
                    if (!aabbInFrustum(frustum, cmn, cmx)) continue;
                }
                b.counts.push_back(sa.usedIdx);
                b.idxOffsets.push_back(reinterpret_cast<const void*>(
                    static_cast<intptr_t>(sa.idx.first) * static_cast<intptr_t>(sizeof(uint32_t))));
                b.baseVerts.push_back(sa.verts.first);
            }
            if (b.counts.empty()) continue;

            shader.setVec3("uRegionOrigin", regionOrigin - rebase);
            if (bucketMode != lastRenderMode) {
                shader.setInt("uRenderMode", bucketMode);
                lastRenderMode = bucketMode;
            }
            uploadFadeArr(b);

            glBindVertexArray(b.vao);
            glMultiDrawElementsBaseVertex(GL_TRIANGLES, b.counts.data(), GL_UNSIGNED_INT,
                                          b.idxOffsets.data(),
                                          static_cast<GLsizei>(b.counts.size()),
                                          b.baseVerts.data());
            ++drawstats::drawCalls;
            drawstats::subDraws += static_cast<int>(b.counts.size());
        }

        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }

    // --- Fern-Region-Pool: EIN glMultiDrawElementsIndirect für ALLE sichtbaren
    // Region-Tiles (Phase 7 light). Origin kommt pro Command über das divisor-1-
    // Attribut, adressiert via baseInstance. Keine Occlusion-Queries (noQuery-Zone).
    {
        auto& pool = RegionMeshStore::farPoolEntries();
        if (!pool.empty()) {
            struct DrawElementsIndirectCommand {
                GLuint count, instanceCount, firstIndex; // firstIndex in ELEMENTEN!
                GLint  baseVertex;
                GLuint baseInstance;
            };
            static std::vector<DrawElementsIndirectCommand> cmds;
            static std::vector<glm::vec3> poolOrigins;
            static std::vector<int64_t>   poolRelease;
            cmds.clear(); poolOrigins.clear(); poolRelease.clear();

            for (auto& [prk, e] : pool) {
                if (!e.live || e.usedIdx == 0) continue;
                const int nearCX = std::clamp(camCX, e.regionX * RS, e.regionX * RS + RS - 1);
                const int nearCZ = std::clamp(camCZ, e.regionZ * RS, e.regionZ * RS + RS - 1);
                const int dist = std::max(std::abs(nearCX - camCX), std::abs(nearCZ - camCZ));
                if (dist > renderDistance) {
                    // Marge +2: ausgerichtet auf updateFarRegions (Zombie-Schutz).
                    if (dist > renderDistance + 2) poolRelease.push_back(prk);
                    continue;
                }
                glm::vec3 pmn(e.regionX * RW, static_cast<float>(e.minY), e.regionZ * RW);
                glm::vec3 pmx(pmn.x + RW, static_cast<float>(e.maxY) + 1.0f, pmn.z + RW);
                expandBoundsForTerrainCurvature(pmn, pmx, camPos,
                                                curveRangeBlocks, terrainCurvature_);
                if (!aabbInFrustum(frustum, pmn, pmx)) continue;

                cmds.push_back({static_cast<GLuint>(e.usedIdx), 1u,
                                static_cast<GLuint>(e.idx.first),
                                static_cast<GLint>(e.verts.first),
                                static_cast<GLuint>(poolOrigins.size())});
                poolOrigins.push_back(glm::vec3(pmn.x, 0.0f, pmn.z) - rebase);
            }
            for (int64_t prk : poolRelease) RegionMeshStore::farPoolRelease(prk);

            if (!cmds.empty()) {
                Shader& farShader = ShaderLibrary::get(ShaderType::CHUNK_FARREGION_SHADER);
                farShader.use();
#ifdef GAME_DEV_LOD_COLORS
                farShader.setBool("uShowLodColors", development::chunkLodColorsEnabled);
#endif
                farShader.setMat4("uViewProj", viewProjRel);
                farShader.setVec3("uCamPosRel", camPos - rebase);
                farShader.setVec2("uTerrainCurveParams",
                                  glm::vec2(curveRangeBlocks, terrainCurvature_));
                farShader.setFloat("uCoordScaleXZ", 8.0f);
                farShader.setInt("uRenderMode", 1);
                farShader.setInt("uTexArray", 0);
                farShader.setBool("uAdaptiveTerrainTexture", boundTexArray >= 0);
                glBindSampler(0, chunkSampler());
                farShader.setInt("uPalette", 1); // Palette-Textur hängt schon auf Unit 1
                // Fernband zeichnet Flat-Farben, also nie einen Rand. Der Sampler
                // wird trotzdem auf Unit 2 gesetzt: sonst zeigte er auf Unit 0, wo
                // als sampler2DArray gebunden ist — zwei Sampler-Typen auf einer
                // Unit sind undefiniert und manche Treiber verweigern das Programm.
                farShader.setInt("uOverlayLut", 2);
                farShader.setInt("uOverlayArray", 3);
                farShader.setBool("uBlockOverlay", false);
                farShader.setVec3("uFogColor", fog.color);
                farShader.setFloat("uFogStart", fog.start);
                farShader.setFloat("uFogEnd", fog.end);
                farShader.setVec3("uFogHaze", glm::vec3(fog.hazeStart,
                                              1.f / (fog.hazeEnd - fog.hazeStart), fog.hazeMax));

                // Depth-Bias in beiden Pfaden: Während der Übernahme überlappen
                // Pool-Tile und Chunk-Tiles; die Tiefen sind nicht bit-identisch
                // (eigener Shader-Pfad) → ohne Offset Z-Fighting. Positiv = nach
                // hinten: Chunk-Daten gewinnen; auf Fern-Distanz unsichtbar.
                glEnable(GL_POLYGON_OFFSET_FILL);
                // Positiv = nach hinten unter GL_LESS; unter Reverse-Z (GL_GREATER)
                // ist die Tiefe invertiert → Vorzeichen umdrehen, damit die Chunk-
                // Tiles weiterhin gewinnen.
                if (render::reverseZ()) glPolygonOffset(-1.0f, -2.0f);
                else                    glPolygonOffset(1.0f, 2.0f);

                if (RegionMeshStore::farPoolMDI() && glMultiDrawElementsIndirect) {
                    RegionMeshStore::farPoolStream(poolOrigins.data(), cmds.data(),
                                                   static_cast<int>(cmds.size()));
                    RegionMeshStore::farPoolBind();
                    glMultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_INT, nullptr,
                                                static_cast<GLsizei>(cmds.size()), 0);
                    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
                    ++drawstats::drawCalls;
                } else {
                    // Fallback (kUseFarPoolMDI=false oder MDI fehlt): gleiche
                    // Commands, aber Einzel-Draws mit Current-Value-Origin —
                    // kein Instanz-Attribut, kein Indirect-Buffer (Diagnose-A/B
                    // gegen Treiber-Eigenheiten; kostet ~200 Calls).
                    RegionMeshStore::farPoolBind();
                    for (size_t i = 0; i < cmds.size(); ++i) {
                        const glm::vec3& o = poolOrigins[cmds[i].baseInstance];
                        glVertexAttrib3f(1, o.x, o.y, o.z);
                        glDrawElementsBaseVertex(GL_TRIANGLES,
                            static_cast<GLsizei>(cmds[i].count), GL_UNSIGNED_INT,
                            reinterpret_cast<const void*>(
                                static_cast<intptr_t>(cmds[i].firstIndex) *
                                static_cast<intptr_t>(sizeof(uint32_t))),
                            cmds[i].baseVertex);
                    }
                    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
                    drawstats::drawCalls += static_cast<int>(cmds.size());
                }

                glPolygonOffset(0.0f, 0.0f);
                glDisable(GL_POLYGON_OFFSET_FILL);

                // Einmal-Probe: GL-Fehler des Pool-Pfads sichtbar machen (Treiber-
                // Eigenheiten bei baseInstance/Indirect wären sonst stumm).
                static bool glErrLogged = false;
                if (!glErrLogged) {
                    if (GLenum err = glGetError(); err != GL_NO_ERROR) {
                        glErrLogged = true;
                        std::cerr << "[ChunkManager] GL-Fehler nach Pool-Draw: 0x"
                                  << std::hex << err << std::dec << std::endl;
                    }
                }

                drawstats::subDraws       += static_cast<int>(cmds.size());
                drawstats::farRegionDraws += static_cast<int>(cmds.size());
            }
        }
    }

    // --- Pass B: EINE Occlusion-Box-Query pro Region (statt pro Chunk).
    OcclusionGL& occGL = occlusionGL();
    glDisable(GL_CULL_FACE);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask(GL_FALSE);
    glUseProgram(occGL.program);
    glUniformMatrix4fv(occGL.uViewProj, 1, GL_FALSE, &viewProjRel[0][0]);
    glBindVertexArray(occGL.vao);

    for (const DrawItem& it : items) {
        Region& r = *it.region;
        if (it.camInside) { r.pending = false; continue; }
        // Fernband/farOnly/Toggle-aus: keine Query (Phase 3 + Löcher-Fix).
        if (it.noQuery)   { r.pending = false; continue; }
        if (!r.query) glGenQueries(1, &r.query);
        // Box leicht aufblasen: Chunk-/Regionsgrenz-Flächen liegen EXAKT auf den
        // Box-Ebenen — koplanare Tiefen plus grobe Depth-Präzision auf km-Distanz
        // ließen den Selbsttest einer gerade gezeichneten Region sporadisch
        // durchfallen → Region blinkte beim Bewegen. 2 Blöcke Marge stellen die
        // Box-Front strikt VOR das eigene Terrain (echte Verdecker müssen die
        // Box ohnehin großflächig abdecken — Kosten: keine).
        constexpr float kBoxInflate = 2.0f;
        glm::vec3 bmn = it.mn - rebase - glm::vec3(kBoxInflate);
        glm::vec3 bmx = it.mx - rebase + glm::vec3(kBoxInflate);
        glUniform3f(occGL.uBoxMin, bmn.x, bmn.y, bmn.z);
        glUniform3f(occGL.uBoxMax, bmx.x, bmx.y, bmx.z);
        glBeginQuery(GL_ANY_SAMPLES_PASSED, r.query);
        glDrawElements(GL_TRIANGLES, 36, GL_UNSIGNED_INT, nullptr);
        glEndQuery(GL_ANY_SAMPLES_PASSED);
        r.pending = true;
        ++drawstats::occlQueries;
    }

    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);

    // --- Pass T: Transparent-Buckets (Render-Layer TRANSPARENT). Regionen
    // back-to-front (items sind front-to-back sortiert → rückwärts iterieren),
    // Depth-Test AN aber KEIN Depth-Write, Standard-Alpha-Blending. Kein
    // per-Quad-Sorting (v1): Region-Sortierung + Depth-Test reichen für
    // Wasserflächen; Artefakte nur bei verschachtelten Transparenzen.
    {
        bool anyT = false;
        for (const DrawItem& it : items)
            if (it.region->buckets[static_cast<int>(BucketKind::TransparentTri)].liveCount > 0) {
                anyT = true;
                break;
            }
        if (anyT) {
            shader.use(); // Pass B hat das Occlusion-Programm gebunden
            shader.setInt("uRenderMode", 2); // flat MIT Palette-Alpha
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);
            glEnable(GL_CULL_FACE);
            glCullFace(GL_FRONT); // Mesher-Winding wie in Pass A

            for (auto rit = items.rbegin(); rit != items.rend(); ++rit) {
                Region& r = *rit->region;
                if (!r.visible) continue;
                RegionBucket& b = r.buckets[static_cast<int>(BucketKind::TransparentTri)];
                if (b.liveCount == 0 || !b.vao) continue;

                glm::vec3 regionOrigin(r.regionX * RW, 0.0f, r.regionZ * RW);
                shader.setVec3("uRegionOrigin", regionOrigin - rebase);

                bool bucketFadesT = false;
                b.counts.clear(); b.idxOffsets.clear(); b.baseVerts.clear();
                for (int s = 0; s < render::REGION_SLOT_COUNT; ++s) {
                    const render::SlotAlloc& sa = b.slots[s];
                    if (!sa.live || sa.usedVerts == 0) continue;
                    if (!rit->allIn) {
                        glm::vec3 cmn(regionOrigin.x + (s & 7) * static_cast<float>(CHUNK_SIZE),
                                      static_cast<float>(sa.minY),
                                      regionOrigin.z + (s >> 3) * static_cast<float>(CHUNK_SIZE));
                        glm::vec3 cmx(cmn.x + CHUNK_SIZE, static_cast<float>(sa.maxY) + 1.0f,
                                      cmn.z + CHUNK_SIZE);
                        expandBoundsForTerrainCurvature(cmn, cmx, camPos,
                                                        curveRangeBlocks, terrainCurvature_);
                        if (!aabbInFrustum(frustum, cmn, cmx)) continue;
                    }
                    bucketFadesT = bucketFadesT || maybeFading(sa);
                    b.counts.push_back(sa.usedIdx);
                    b.idxOffsets.push_back(reinterpret_cast<const void*>(
                        static_cast<intptr_t>(sa.idx.first) * static_cast<intptr_t>(sizeof(uint32_t))));
                    b.baseVerts.push_back(sa.verts.first);
                }
                if (b.counts.empty()) continue;
                // Wasser blendet mit seinem Chunk ein (Pass T blendet ohnehin
                // schon). Die 64er-Schleife nur, wenn hier wirklich etwas fadet.
                if (bucketFadesT) uploadFadeArr(b); else clearFadeUniform();

                glBindVertexArray(b.vao);
                glMultiDrawElementsBaseVertex(GL_TRIANGLES, b.counts.data(), GL_UNSIGNED_INT,
                                              b.idxOffsets.data(),
                                              static_cast<GLsizei>(b.counts.size()),
                                              b.baseVerts.data());
                ++drawstats::drawCalls;
                drawstats::subDraws += static_cast<int>(b.counts.size());
            }

            glDepthMask(GL_TRUE);
            glDisable(GL_CULL_FACE);
        }
    }

    // --- Ferne/leere Regionen freigeben (löscht Buffer + Query).
    for (int64_t rk : toRelease)
        RegionMeshStore::releaseRegion(rk);

    glBindVertexArray(0);
    glBindSampler(0, 0);
    glBindSampler(3, 0);
    glCullFace(GL_BACK);      // restore GL defaults for the next pass
    glDisable(GL_CULL_FACE);
}

void ChunkManager::setBlock(int wx, int wy, int wz, int blockId, uint8_t blockVolume) {
    if (wy < 0 || wy >= CHUNK_HEIGHT) return;
    const int cx = wx >> 4;
    const int cz = wz >> 4;
    const int lx = wx & 0xF;
    const int lz = wz & 0xF;

    // 1) Delta IMMER festhalten — unabhängig davon, ob hier gerade ein Chunk lebt.
    //    Damit überlebt der Edit Unload/Neugenerierung UND funktioniert außerhalb
    //    des Nahbands, wo es überhaupt kein Chunk-Objekt gibt.
    editStore_.set(wx, wy, wz, static_cast<BlockId>(blockId), blockVolume);

    // 1b) Fernband invalidieren, damit der Bau auch auf Distanz erscheint. Gleiches
    //     Muster wie rebuildAll(): lod = -1 bzw. dirty setzen, updateFarTiles/
    //     updateFarRegions bauen budgetiert neu.
    if (auto ft = farState_.find(key(cx, cz)); ft != farState_.end()) {
        ft->second.lod = -1;
    }
    if (auto fr = farRegionState_.find(key(cx >> 3, cz >> 3)); fr != farRegionState_.end())
        fr->second.dirty = true;

    // 2) Lebt der Chunk bereits, sofort anwenden + re-meshen. Chunks mitten in der
    //    Worker-Generierung (uploadedLod < 0) bleiben unangetastet: ihre ankommenden
    //    genBlocks würden den Edit überschreiben — commitChunkResults trägt ihn
    //    stattdessen aus dem Store nach.
    Chunk* chunk = getChunk(cx, cz);
    if (!chunk) return;
    if (chunk->uploadedLod < 0) {
        // Der laufende Worker hat nur einen Store-Snapshot. Der Commit zieht den
        // neuesten Edit nach; dieses Dirty-Flag sorgt danach für ein Mesh damit.
        chunk->markDirty();
        return;
    }

    chunk->setBlock(lx, wy, lz, blockId);
    chunk->setBlockVolume(lx, wy, lz, blockVolume);
    chunk->markDirty();

    // Boundary block changed → the adjacent neighbour must re-cull as well.
    if (lx == 0)              { if (Chunk* n = getChunk(cx - 1, cz)) n->markDirty(); }
    if (lx == CHUNK_SIZE - 1) { if (Chunk* n = getChunk(cx + 1, cz)) n->markDirty(); }
    if (lz == 0)              { if (Chunk* n = getChunk(cx, cz - 1)) n->markDirty(); }
    if (lz == CHUNK_SIZE - 1) { if (Chunk* n = getChunk(cx, cz + 1)) n->markDirty(); }
}

void ChunkManager::rebuildAll() {
    for (auto& [k, chunk] : chunks_)
        chunk->markDirty();
    // Fern-Tiles invalidieren → updateFarTiles re-requestet sie budgetiert.
    for (auto& [k, ft] : farState_) ft.lod = -1;
    // Fern-Regionen: dirty → updateFarRegions re-requestet budgetiert.
    for (auto& [k, frt] : farRegionState_)
        frt.dirty = true;
}

void ChunkManager::clearAll() {
    chunks_.clear();
    inFlight_.clear();
    farState_.clear();
    farScanCamCX_ = INT_MIN; // Ring-Scan neu beginnen
    farScanCamCZ_ = INT_MIN;
    farRegionState_.clear();
    farRegionScanCamRX_ = INT_MIN;
    farRegionScanCamRZ_ = INT_MIN;
}

ChunkManager::LoadStatus ChunkManager::loadStatus(int camCX, int camCZ, int radius) const {
    LoadStatus s;
    s.radius = radius;
    for (int dz = -radius; dz <= radius; ++dz) {
        for (int dx = -radius; dx <= radius; ++dx) {
            ++s.expected;
            const int64_t k = key(camCX + dx, camCZ + dz);
            const auto it = chunks_.find(k);
            if (it == chunks_.end()) { ++s.missing; continue; }  // noch nicht angefordert
            if (inFlight_.count(k))  { ++s.inFlight; continue; } // Worker baut gerade

            const Chunk& c = *it->second;
            // uploadedLod < 0 ohne laufenden Request: Chunk-Objekt existiert, aber
            // es kam nie ein Mesh-Ergebnis (z.B. Enqueue am Loader-Cap gescheitert).
            if (c.uploadedLod < 0) { ++s.missing; continue; }
            if (c.isDirty())       { ++s.dirty;   continue; }

            // Bereits geladene Chunks gelten innerhalb der LOD-Hysterese als
            // bereit, auch wenn die Kameradistanz gerade die Gegenbandgrenze kreuzt.
            const int dist = std::max(std::abs(dx), std::abs(dz));
            const int wantedLod = lodWithDistanceHysteresis(dist, c.uploadedLod, lodBands_);
            const bool lodSettled = wantedLod == c.uploadedLod;
            if (!lodSettled) { ++s.wrongLod; continue; }

            ++s.ready;
        }
    }

    s.pendingUploads = render::RegionMeshStore::enabled()
        ? render::RegionMeshStore::pendingUploadCount()
        : ChunkMeshLibrary::pendingUploadCount();

    for (const auto& [k, tile] : farState_)
        if (tile.inFlight) ++s.farTilesInFlight;
    for (const auto& [k, tile] : farRegionState_)
        if (tile.inFlight) ++s.farRegionsInFlight;

    return s;
}

void ChunkManager::unloadDistantChunks(int camCX, int camCZ, int renderDistance) {
    // Update thread: free block data + bookkeeping for chunks beyond the render
    // distance (Chebyshev). GPU meshes are released separately on the render thread
    // in drawChunks(). Once dropped, a chunk is only restored by a fresh load.
    for (auto it = chunks_.begin(); it != chunks_.end(); ) {
        const Chunk& chunk = *it->second;
        int dist = std::max(std::abs(chunk.getChunkX() - camCX),
                            std::abs(chunk.getChunkZ() - camCZ));
        if (dist > renderDistance) {
            inFlight_.erase(it->first);
            it = chunks_.erase(it);
        } else {
            ++it;
        }
    }
    statNearChunks_.store(static_cast<int>(chunks_.size()), std::memory_order_relaxed);
}

