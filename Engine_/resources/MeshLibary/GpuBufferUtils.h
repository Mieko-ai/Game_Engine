#pragma once
#include <cstddef>
#include <glad/glad.h>

// Gemeinsame, triviale GL-Helfer für VAO/VBO/EBO-Erstellung. Wird sowohl von
// MeshLibrary (normale Meshes) als auch von ChunkMeshLibrary (Terrain-Chunks)
// benutzt, damit dieser Code nicht zweimal existiert. Bewusst header-only
// (inline) - für drei Zeilen GL-Boilerplate lohnt sich kein eigenes .cpp.
class GpuBufferUtils {
public:
    static unsigned int createVAO() {
        GLuint vao;
        glGenVertexArrays(1, &vao);
        return vao;
    }

    static unsigned int createVBO(const void *data, size_t sizeBytes, bool isDynamic) {
        GLuint vbo;
        glGenBuffers(1, &vbo);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBufferData(GL_ARRAY_BUFFER, sizeBytes, data,
                     isDynamic ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
        return vbo;
    }

    static unsigned int createEBO(const void *data, size_t sizeBytes) {
        GLuint ebo;
        glGenBuffers(1, &ebo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeBytes, data, GL_STATIC_DRAW);
        return ebo;
    }
};