#version 330 core

in vec3 vNormal;

uniform vec3 uColor;
uniform vec3 uLightDir;

out vec4 FragColor;

void main() {
    vec3 normal = normalize(vNormal);
    float diffuse = max(dot(normal, normalize(-uLightDir)), 0.0);
    vec3 color = uColor * (0.25 + diffuse * 0.75);
    FragColor = vec4(color, 1.0);
}
