#version 330 core
out vec4 FragColor;

in vec2 TexCoords;

uniform sampler2D sunTexture;
uniform vec3 sunColor;

void main()
{
    vec4 texColor = texture(sunTexture, TexCoords);
    FragColor = texColor * vec4(sunColor, 1.0);
}

