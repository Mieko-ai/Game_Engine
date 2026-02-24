#version 330 core

uniform sampler2DArray uTexArray; // Texture-Array an TEXTURE0 binden
uniform bool uUseTexture;         // Host schaltet Texturpfad an/aus

in vec2 vUV;

out vec4 FragColor;

void main(){
    FragColor = vec4(1,1,1,1);
}