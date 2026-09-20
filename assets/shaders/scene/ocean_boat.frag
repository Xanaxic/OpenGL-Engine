#version 460 core

in vec3 vWorldPosition;
in vec3 vWorldNormal;

layout(location = 0) out vec4 FragColor;
layout(location = 1) out vec4 BrightColor;

uniform vec3 uAlbedo;
uniform vec3 uSunDirection;
uniform vec3 uSunColor;
uniform vec3 uCameraPosition;

void main() {
    const vec3 N = normalize(vWorldNormal);
    const vec3 L = normalize(uSunDirection);
    const vec3 V = normalize(uCameraPosition - vWorldPosition);
    const vec3 H = normalize(L + V);
    const float diffuse = 0.22 + 0.78 * max(dot(N, L), 0.0);
    const float specular = pow(max(dot(N, H), 0.0), 48.0) * 0.35;
    const vec3 color = uAlbedo * diffuse * uSunColor
                     + specular * uSunColor
                     + uAlbedo * vec3(0.06, 0.08, 0.10);
    FragColor = vec4(color, 1.0);
    BrightColor = vec4(0.0);
}
