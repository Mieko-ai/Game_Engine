#pragma once
#include <string>

#include "MeshLibrary.h" // Vertex, MeshData

// Reine CPU-Seite: erzeugt Rohdaten (Vertices + Indices) für bekannte
// Mesh-Presets. Kein GL-Call hier drin. Wird sowohl vom Direct-Pfad
// (MeshLibrary::getOrCreateID) als auch vom Async-Pfad
// (MeshLibrary::requestMesh) genutzt.
class MeshGenerator {
public:
    // "quad" oder "cube". Wirft std::runtime_error bei
    // unbekanntem Preset-Namen.
    static MeshData buildPresetMeshData(const std::string &presetName);

private:
    static MeshData meshData2DQuad();
    static MeshData meshDataCube();

    // Modell-Dateien inklusive Skinning werden über ModelLibrary/GltfModelImporter
    // geladen. MeshGenerator bleibt für kleine CPU-Presets zuständig.
};
