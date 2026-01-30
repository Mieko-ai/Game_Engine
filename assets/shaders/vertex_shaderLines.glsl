#version 330 core

// --- Mesh-Attribute (pro Vertex, aus deinem statischen Mesh-VBO) ---
layout(location = 0) in vec3 position; // 3D-Vertex-Position im Modellraum



// --- Uniforms ---
uniform mat4 uViewProj;

void main()
{


    gl_Position = uViewProj * vec4(position, 1.0);

}
