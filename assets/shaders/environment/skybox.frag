#version 330 core

in vec3 vTexCoord;

out vec4 FragColor;

uniform samplerCube uSkyboxA;
uniform samplerCube uSkyboxB;
uniform float uBlendFactor;

void main() {
    vec3 direction = normalize(vTexCoord);
    vec3 a = texture(uSkyboxA, direction).rgb;
    vec3 b = texture(uSkyboxB, direction).rgb;
    FragColor = vec4(mix(a, b, uBlendFactor), 1.0);
}
