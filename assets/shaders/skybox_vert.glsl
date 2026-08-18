#version 330 core
layout(location = 0) in vec3 aPos;

uniform mat4 uView; // Kamera-View ohne Translation
uniform mat4 uProj;

out vec3 vDir;

void main() {
    vDir = aPos;
    // z = w  =>  nach perspektivischer Division ist die Tiefe immer 1.0 (ganz hinten).
    vec4 pos = uProj * uView * vec4(aPos, 1.0);
    gl_Position = pos.xyww;
}
