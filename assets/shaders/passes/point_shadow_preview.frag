#version 330 core

in vec2 vTexCoord;

out vec4 FragColor;

uniform samplerCube uDepthCubemap;
uniform float uFarPlane;

void main() {
    vec2 uv = vTexCoord * 2.0 - 1.0;
    vec3 direction = normalize(vec3(uv.x, uv.y, 1.0));
    float depth = texture(uDepthCubemap, direction).r;
    FragColor = vec4(vec3(depth), 1.0);
}
