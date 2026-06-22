#version 330 core

layout(location = 0) in vec3 Position; // 3D-Vertex-Position im Modellraum
layout(location = 1) in vec2 inLocalUV;       // UV im Mesh


// --- Uniforms ---
uniform mat4 uViewProj;

out vec2 vUV;


void main(){

    gl_Position = uViewProj * vec4(Position, 1.0);
    vUV    = inLocalUV;
}