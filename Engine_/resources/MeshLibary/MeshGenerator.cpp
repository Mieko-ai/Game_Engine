#include <iostream>
#include <stdexcept>

#include "MeshGenerator.h"

// TODO (Assimp-Integration): sobald loadMeshFromFile() implementiert wird,
// hier einbinden:
//   #include <assimp/Importer.hpp>
//   #include <assimp/scene.h>
//   #include <assimp/postprocess.h>
// (vcpkg: "assimp" Paket)


MeshData MeshGenerator::meshData2DQuad() {
    const std::vector<Vertex> vertices = {
        {glm::vec3(-0.5f, -0.5f, 0.0f), glm::vec2(0.0f, 0.0f), -1},
        {glm::vec3( 0.5f, -0.5f, 0.0f), glm::vec2(1.0f, 0.0f), -1},
        {glm::vec3( 0.5f,  0.5f, 0.0f), glm::vec2(1.0f, 1.0f), -1},
        {glm::vec3(-0.5f,  0.5f, 0.0f), glm::vec2(0.0f, 1.0f), -1},
    };
    const std::vector<uint16_t> indices = {0, 1, 2, 0, 2, 3};
    MeshData mesh_data;
    mesh_data.vertices = vertices;
    mesh_data.indices = indices;
    return mesh_data;
}

MeshData MeshGenerator::meshDataCube() {
    const std::vector<Vertex> vertices = {
        // Front (+Z) → Slot 0
        {glm::vec3(-0.5f, -0.5f,  0.5f), glm::vec2(0.0f, 0.0f), 0},
        {glm::vec3( 0.5f, -0.5f,  0.5f), glm::vec2(1.0f, 0.0f), 0},
        {glm::vec3( 0.5f,  0.5f,  0.5f), glm::vec2(1.0f, 1.0f), 0},
        {glm::vec3(-0.5f,  0.5f,  0.5f), glm::vec2(0.0f, 1.0f), 0},

        // Back (-Z) → Slot 1
        {glm::vec3( 0.5f, -0.5f, -0.5f), glm::vec2(0.0f, 0.0f), 1},
        {glm::vec3(-0.5f, -0.5f, -0.5f), glm::vec2(1.0f, 0.0f), 1},
        {glm::vec3(-0.5f,  0.5f, -0.5f), glm::vec2(1.0f, 1.0f), 1},
        {glm::vec3( 0.5f,  0.5f, -0.5f), glm::vec2(0.0f, 1.0f), 1},

        // Left (-X) → Slot 2
        {glm::vec3(-0.5f, -0.5f, -0.5f), glm::vec2(0.0f, 0.0f), 2},
        {glm::vec3(-0.5f, -0.5f,  0.5f), glm::vec2(1.0f, 0.0f), 2},
        {glm::vec3(-0.5f,  0.5f,  0.5f), glm::vec2(1.0f, 1.0f), 2},
        {glm::vec3(-0.5f,  0.5f, -0.5f), glm::vec2(0.0f, 1.0f), 2},

        // Right (+X) → Slot 3
        {glm::vec3( 0.5f, -0.5f,  0.5f), glm::vec2(0.0f, 0.0f), 3},
        {glm::vec3( 0.5f, -0.5f, -0.5f), glm::vec2(1.0f, 0.0f), 3},
        {glm::vec3( 0.5f,  0.5f, -0.5f), glm::vec2(1.0f, 1.0f), 3},
        {glm::vec3( 0.5f,  0.5f,  0.5f), glm::vec2(0.0f, 1.0f), 3},

        // Top (+Y) → Slot 4
        {glm::vec3(-0.5f,  0.5f,  0.5f), glm::vec2(0.0f, 0.0f), 4},
        {glm::vec3( 0.5f,  0.5f,  0.5f), glm::vec2(1.0f, 0.0f), 4},
        {glm::vec3( 0.5f,  0.5f, -0.5f), glm::vec2(1.0f, 1.0f), 4},
        {glm::vec3(-0.5f,  0.5f, -0.5f), glm::vec2(0.0f, 1.0f), 4},

        // Bottom (-Y) → Slot 5
        {glm::vec3(-0.5f, -0.5f, -0.5f), glm::vec2(0.0f, 0.0f), 5},
        {glm::vec3( 0.5f, -0.5f, -0.5f), glm::vec2(1.0f, 0.0f), 5},
        {glm::vec3( 0.5f, -0.5f,  0.5f), glm::vec2(1.0f, 1.0f), 5},
        {glm::vec3(-0.5f, -0.5f,  0.5f), glm::vec2(0.0f, 1.0f), 5},
    };

    const std::vector<uint16_t> indices = {
         0,  1,  2,  0,  2,  3,   // Front
         4,  5,  6,  4,  6,  7,   // Back
         8,  9, 10,  8, 10, 11,   // Left
        12, 13, 14, 12, 14, 15,   // Right
        16, 17, 18, 16, 18, 19,   // Top
        20, 21, 22, 20, 22, 23,   // Bottom
    };

    MeshData mesh_data;
    mesh_data.vertices = vertices;
    mesh_data.indices = indices;
    return mesh_data;
}

MeshData MeshGenerator::buildPresetMeshData(const std::string &presetName) {
    if (presetName == "quad") return meshData2DQuad();
    if (presetName == "cube") return meshDataCube();
    if (presetName.rfind("obj,", 0) == 0) {
        // "obj,<pfad-zum-obj>"
        const std::string objPath = presetName.substr(4);
        // TODO (Assimp-Integration): objPath hier über loadMeshFromFile()
        // (Assimp) laden, sobald implementiert - siehe TODO im Header.
        // Aktuell Platzhalter, damit requestMesh()/getOrCreateID() nicht
        // crasht, sondern (sichtbar) ein leeres Mesh liefert.
        std::cerr << "[MeshGenerator] WARNUNG: Datei-Loading noch nicht implementiert (" << objPath << ")\n";
        return {};
    }
    throw std::runtime_error("Mesh preset unbekannt: " + presetName);
}