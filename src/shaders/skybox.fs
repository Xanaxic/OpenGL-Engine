#version 410 core
out vec4 FragColor;

in vec3 TexCoords;

uniform samplerCube cubemap1;
uniform samplerCube cubemap2;
uniform float blendFactor;

void main()
{    
    vec4 color1 = texture(cubemap1, TexCoords);
    vec4 color2 = texture(cubemap2, TexCoords);
    FragColor = mix(color1, color2, blendFactor);
}
