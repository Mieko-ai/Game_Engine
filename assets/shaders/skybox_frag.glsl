#version 330 core
in vec3 vDir;
out vec4 FragColor;

uniform samplerCube uSkybox;

void main() {
    // Alpha forcieren: Skybox ist opak, unabhängig vom Alpha der Quelltexturen.
    FragColor = vec4(texture(uSkybox, vDir).rgb, 1.0);
}
