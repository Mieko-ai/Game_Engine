#pragma once
#include <string>

#include "MeshLibrary.h" // Vertex, MeshData

// Reine CPU-Seite: erzeugt Rohdaten (Vertices + Indices) für bekannte
// Mesh-Presets. Kein GL-Call hier drin. Wird sowohl vom Direct-Pfad
// (MeshLibrary::getOrCreateID) als auch vom Async-Pfad
// (MeshLibrary::requestMesh) genutzt.
class MeshGenerator {
public:
    // "quad", "cube" oder "obj,<pfad>". Wirft std::runtime_error bei
    // unbekanntem Preset-Namen.
    static MeshData buildPresetMeshData(const std::string &presetName);

private:
    static MeshData meshData2DQuad();
    static MeshData meshDataCube();

    // TODO (Assimp-Integration): echtes Datei-Laden statt Presets.
    // Geplante Signatur etwa:
    //   static MeshData loadMeshFromFile(const std::string& path);
    // die intern Assimp::Importer benutzt (z.B. mit
    // aiProcess_Triangulate | aiProcess_GenNormals | aiProcess_JoinIdenticalVertices),
    // über aiScene::mMeshes iteriert und in Vertex-/Index-Arrays konvertiert.
    //
    // Achtung beim Umsetzen: Assimp-Meshes können > 65535 Vertices haben —
    // dann reicht MeshData::indices (uint16_t) nicht mehr aus. Mesh::indexType
    // unterstützt zwar schon IndexType::U32, aber MeshLibrary::createMesh()
    // nimmt aktuell hart std::vector<uint16_t> entgegen. Für importierte
    // Meshes müsste createMesh() (bzw. eine Overload) also einen
    // uint32_t-Index-Pfad bekommen, bevor loadMeshFromFile() sinnvoll
    // nutzbar ist.
};