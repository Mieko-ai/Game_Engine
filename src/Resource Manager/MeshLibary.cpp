#include <stdexcept>
#include <string>
#include <unordered_map>

#include "../../include/Resource Manager/MeshLibrary.h"
//std::unordered_map<std::string, Mesh> MeshLibrary::meshes;

std::vector<Mesh> MeshLibrary::meshes;
std::unordered_map<std::string, int> MeshLibrary::names;

MeshID MeshLibrary::getOrCreateID(const std::string &mesh_name) {

    // 1) Schon vorhanden? -> direkt ID zurückgeben
    if (auto it = names.find(mesh_name); it != names.end())
        return it->second;

    // 2) Mesh erzeugen (noch NICHT in names eintragen!)
    Mesh created_mesh;
    if (mesh_name == "quad") {
        created_mesh = create2DQuadMesh();
    } else if (mesh_name.rfind("obj,", 0) == 0) {
        // "obj,<pfad-zum-obj>"
        const std::string obj_path = mesh_name.substr(4);
        // TODO: hier könntest du später .obj/.glb ladn
        // //   created_mesh = loadObjMesh(obj_path);
    } else {
        // Unbekannter Name -> KEIN Eintrag in names hinterlassen
        throw std::runtime_error("Mesh preset unbekannt: " + mesh_name);
    }

    // 3) Konsistent eintragen: erst Mesh anhängen, dann Name->ID mappen
    int new_id = static_cast<int>(meshes.size());
    meshes.emplace_back(std::move(created_mesh));
    names.emplace(mesh_name, new_id);

    return new_id;
}


const Mesh *MeshLibrary::get(int id) {
    if (id < 0 || static_cast<size_t>(id) >= meshes.size()) return nullptr;
    return &meshes[id];
}

const Mesh *MeshLibrary::get(const std::string &mesh_name) {
    if (auto it = names.find(mesh_name); it != names.end())
        return &meshes[it->second];
    return nullptr;
}

std::vector<Mesh>& MeshLibrary::getMeshes() {
    return meshes;
}



Mesh MeshLibrary::create2DQuadMesh() {
    Mesh mesh;

    // --- Mesh-VBO (statisch): Quad mit 6 Indizes ---
    const QuadVertex quadVertices[4] = {
        {-0.5f,-0.5f, 0.0f, 0.f,0.f},
        { 0.5f,-0.5f,0.0f, 1.f,0.f},
        { 0.5f, 0.5f,0.0f, 1.f,1.f},
        {-0.5f, 0.5f, 0.0f,0.f,1.f}
    };
    const uint16_t quadIndices[6] = {0,1,2, 0,2,3};

    //Generate VBO VAO EBO
    glGenVertexArrays(1, &mesh.vao);
    glGenBuffers(1, &mesh.vbo);
    glGenBuffers(1, &mesh.ebo);

    //first bind vao (ein bauplan dass sich merkt wie die vertexdata organisiert sind)
    glBindVertexArray(mesh.vao);

    glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quadVertices), quadVertices, GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(quadIndices), quadIndices, GL_STATIC_DRAW);

    // Position
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(QuadVertex), (void*)offsetof(QuadVertex, localPositionX));
    // UV
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE,     sizeof(QuadVertex), (void*)offsetof(QuadVertex, localUVx));

    // --- Instance-VBO (dynamisch): pro Sprite unterschiedliche Werte ---
    glGenBuffers(1, &mesh.vboInstances);
    glBindBuffer(GL_ARRAY_BUFFER, mesh.vboInstances);
    glBufferData(GL_ARRAY_BUFFER, 100000 * sizeof(Instance3D), nullptr, GL_STREAM_DRAW); //Todo maxInstanceCount

    // Per-Instance Attribute an das VAO binden:
    // location 2: worldPos (vec3)
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(Instance3D), (void*)offsetof(Instance3D, worldPosX));
    glVertexAttribDivisor(2, 1);

    // location 3: scale (vec3)
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, sizeof(Instance3D), (void*)offsetof(Instance3D, scaleX));
    glVertexAttribDivisor(3, 1);

    // location 4: rotation (vec3)
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, sizeof(Instance3D), (void*)offsetof(Instance3D, quatX));
    glVertexAttribDivisor(4, 1);

    // location 5: tint (vec4)
    glEnableVertexAttribArray(5);
    glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, sizeof(Instance3D), (void*)offsetof(Instance3D, tintR));
    glVertexAttribDivisor(5, 1);

    // location 6: textureLayer (int)
    glEnableVertexAttribArray(6);
    glVertexAttribIPointer(6, 1, GL_INT, sizeof(Instance3D), (void*)offsetof(Instance3D, textureLayer));
    glVertexAttribDivisor(6, 1);


    glBindVertexArray(0);

    mesh.indexCount = 6;
    return mesh;
}

void MeshLibrary::changeCapcity(int newCapacity) {
    /*
    // einmalig oder wenn Kapazität geändert:
    glBindBuffer(GL_ARRAY_BUFFER, meshRef.vboInstances);
    glBufferData(GL_ARRAY_BUFFER, capacityInBytes, nullptr, GL_STREAM_DRAW); // orphan

    // pro Frame, solange byteSize <= capacityInBytes:
    glBufferSubData(GL_ARRAY_BUFFER, 0, byteSize, instanceStagingBuffer.data());
*/
}
