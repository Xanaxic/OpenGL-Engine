#version 330 core
out vec4 FragColor;

in vec3 FragPos;
in vec2 TexCoords;

uniform sampler2D texture1;

void main()
{
    // Opacity check
    vec4 textureColour = texture(texture1, TexCoords);
    if (textureColour.a < 0.5) {
        discard;
    }
}