#pragma once
#include <atomic>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/ThreadSafeQueue.h"
#include "glm/glm.hpp"

// Chunk-Mesh-Typen/-Logik: siehe ChunkMeshLibrary.h (eigenständiges System,
// läuft nicht über MeshID/MeshHandle).
// Preset-Geometrie ("quad"/"cube"/später Assimp-Import): siehe MeshGenerator.h.

enum class IndexType : uint8_t { U16, U32 };

struct Mesh {
    unsigned int vao = 0;
    unsigned int vbo = 0;
    unsigned int ebo = 0;
    unsigned int vboInstances = 0;

    size_t vboSizeBytes = 0;
    size_t eboSizeBytes = 0;
    size_t instanceVboSizeBytes = 0; // aktuell allozierte Kapazität in Bytes

    IndexType indexType = IndexType::U16; // Standard
    int indexCount = 0;
};

struct Vertex {
    glm::vec3 position;
    glm::vec2 uv;
    int textureSlot = -1;  // -1 = Fallback auf Instanz-Layer
    glm::vec3 normal{0.0f, 1.0f, 0.0f};
    glm::uvec4 boneIndices{0};
    glm::vec4 boneWeights{0.0f};
};

struct MeshData {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
};

struct Instance3D {
    float worldPosX;
    float worldPosY;
    float worldPosZ;
    float scaleX;
    float scaleY;
    float scaleZ;
    float quatX;
    float quatY;
    float quatZ;
    float quatW;
    float tintR;
    float tintG;
    float tintB;
    float tintA;
    int textureLayer;
    int useTexture;
    int bonePaletteOffset = 0;
    int bonePaletteCount = 0;
    // Lage im VORIGEN Update-Tick. Der Render-Thread laeuft frei (ohne VSync
    // ~1000 FPS) und bekommt denselben 120-Hz-Snapshot acht bis neun Frames
    // lang; ohne eine zweite Lage kann er nicht interpolieren und die Bewegung
    // zeigt harte Tick-Stufen. Instanz-Indizes taugen nicht zur Zuordnung, weil
    // submitBatches jeden Frame neu sortiert — darum reist der Vorzustand mit.
    float prevWorldPosX = 0.0f;
    float prevWorldPosY = 0.0f;
    float prevWorldPosZ = 0.0f;
    float prevQuatX = 0.0f;
    float prevQuatY = 0.0f;
    float prevQuatZ = 0.0f;
    float prevQuatW = 0.0f;
};


using MeshID = uint32_t;
constexpr MeshID kInvalidMesh = static_cast<MeshID>(-1);

// MeshHandle: "sicherer" Verweis fürs ECS. Bleibt gültig, auch solange das
// zugehörige Mesh noch nicht fertig geladen ist (siehe requestMesh()).
//
// MeshID: direkter Index in MeshLibrary::meshes. Erst sinnvoll, sobald das
// Mesh wirklich auf der GPU liegt.
//
// -> Im ECS-Component IMMER MeshHandle speichern.
// -> Beim Bauen des RenderSnapshots (pro Frame): getMeshIDFromHandle(handle)
//    auflösen und NUR die resultierende MeshID weiterreichen. kInvalidMesh
//    heißt "noch nicht bereit" -> Entity in diesem Frame überspringen.
using MeshHandle = uint32_t;

struct MeshRuntimeInfo {
    std::atomic<MeshID> meshID{0};
    std::atomic<bool> ready{false};
};

struct loadMeshRequest {
    MeshID meshID = 0;
    MeshData meshData;
};


// Storage + Handle-Verwaltung für normale (nicht-Chunk-) Meshes.
class MeshLibrary {
public:
    // ============================================================================
    // 1) DIREKTE API — nur vom Render-Thread aufrufen (gültiger GL-Context nötig).
    //    Mesh ist direkt nach dem Aufruf fertig, kein Warten/Handle nötig.
    // ============================================================================

    // Baut ein Mesh aus Rohdaten und lädt es sofort auf die GPU.
    // meshID optional: schreibt in einen bereits reservierten Slot (z.B. aus
    // requestMesh()) statt einen neuen anzuhängen — nur intern von
    // handleMeshLoadRequest() genutzt, im Normalfall einfach weglassen.
    static MeshID createMesh(
        const std::vector<Vertex> &vertices,
        const std::vector<uint16_t> &indices,
        bool isDynamic = false,
        std::optional<MeshID> meshID = std::nullopt
    );

    static MeshID createMesh(
        const std::vector<Vertex> &vertices,
        const std::vector<uint32_t> &indices,
        bool isDynamic = false,
        std::optional<MeshID> meshID = std::nullopt
    );

    // Lädt ein 32-Bit-indiziertes Mesh mit Instanzlayout direkt auf dem Renderthread.
    static MeshID createInstancedMesh(const MeshData& data);

    // Aktualisiert VBO/EBO eines existierenden Mesh (z.B. prozedurale Geometrie).
    static void modifyMesh(
        MeshID meshID,
        std::optional<std::vector<Vertex> > vertices = std::nullopt,
        std::optional<std::vector<uint16_t> > indices = std::nullopt
    );

    // Bekanntes Preset ("quad"/"cube"/"obj,<pfad>", siehe MeshGenerator) direkt
    // + synchron erstellen bzw. vorhandenes zurückgeben. Gegenstück zu
    // requestMesh() für den Fall, dass du eh schon im Render-Thread bist und
    // nicht auf den Loader warten willst.
    static MeshID getOrCreateID(const std::string &meshName);

    // ⚠️ Kein Ready-Check! Nur für Meshes, die garantiert schon fertig gebaut
    // sind (z.B. direkt nach createMesh()/getOrCreateID()). Für über
    // requestMesh() geladene Meshes stattdessen getMeshFromHandle() nutzen —
    // sonst kann das hier noch der leere Platzhalter sein.
    static Mesh *getMesh(MeshID id);
    static Mesh *getMesh(const std::string &meshName);

    // Nur Render-Thread, kein eigenes Lock — für synchrone Iteration über alle
    // Meshes (z.B. Debug-Ansicht), nicht für Cross-Thread-Zugriff.
    static std::deque<Mesh> &getMeshes();

    // ============================================================================
    // 2) ASYNC API — von JEDEM Thread aufrufbar (z.B. Update-/Loader-Thread beim
    //    Spawnen eines Entities). Reserviert sofort einen Slot + liefert ein
    //    MeshHandle zurück; das eigentliche Mesh wird erst später im
    //    Render-Thread gebaut (siehe handleMeshLoadRequest()).
    // ============================================================================
    static MeshHandle requestMesh(const std::string &meshName);
    static bool isMeshReady(MeshHandle handle);
    static MeshID getMeshIDFromHandle(MeshHandle handle); // kInvalidMesh = (noch) nicht bereit
    static Mesh *getMeshFromHandle(MeshHandle handle);    // nullptr = (noch) nicht bereit

    // Im Render-Thread jeden Frame aufrufen: baut alle in der Zwischenzeit
    // angefragten Meshes tatsächlich auf der GPU und markiert ihre Handles ready.
    static void handleMeshLoadRequest();

private:
    // deque statt vector: push_back/emplace_back invalidieren KEINE Zeiger/
    // Referenzen auf bestehende Elemente (bei vector via Reallocation schon) —
    // wichtig, weil getMesh()/getMeshFromHandle() rohe Mesh*-Zeiger rausgeben,
    // während parallel von einem anderen Thread aus Meshes reserviert werden
    // können (requestMesh()).
    static std::deque<Mesh> meshes;
    static std::unordered_map<std::string, MeshID> names;

    // Hängt den Instance-VBO an ein bereits existierendes Mesh an. Einzige
    // Stelle, die das tut.
    static void attachInstanceLayout(MeshID meshID);

    static std::deque<MeshRuntimeInfo> runtimeInfo;
    static std::unordered_map<std::string, MeshHandle> handleCache;
    static std::mutex meshMutex;

    static ThreadSafeQueue<loadMeshRequest> meshLoadRequestQueue;

    // Vertex-/Instanz-Layout + Buffer-Update sind spezifisch für normale
    // Meshes (Vertex/Instance3D-Layout) - deshalb hier und nicht in
    // GpuBufferUtils. VAO/VBO/EBO-Erstellung selbst kommt aus GpuBufferUtils.h.
    static void setupVertexLayout();
    static void setupInstanceLayout();
    static void updateBuffer(unsigned int target, unsigned int buffer,
                              const void *data, size_t newSize, size_t oldSize);
};
