#version 330 core

uniform sampler2D texture1;   // Textur-Sampler
uniform bool useTexture;      // Wird vom Host gesetzt, wenn Textur gebunden
uniform vec4 baseColor;       // Eingefärbter Wert; kann auch vom Vertex kommen

in vec2 texCoords;            // Texturkoordinaten vom Vertex-Shader

out vec4 FragColor;

void main()
{
    vec4 finalColor = baseColor;

    // Prüfen, ob eine Textur aktiv ist
    if (useTexture) {
        vec4 texColor = texture(texture1, texCoords);
        finalColor *= texColor;
    }

    // Optional: Wenn Farbe transparent ist, nichts ausgeben
    if (finalColor.a <= 0.0) {
        discard;   // Pixel wird verworfen
    }

    FragColor = finalColor;
}
