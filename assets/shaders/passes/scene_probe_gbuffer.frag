#version 330 core

layout(location = 0) out vec4 gPosition;
layout(location = 1) out vec4 gNormal;
layout(location = 2) out vec4 gAlbedo;

in vec3 vWorldPosition;
in vec3 vWorldNormal;

uniform vec3 uAlbedo;

void main() {
    gPosition = vec4(vWorldPosition, 1.0);
    gNormal = vec4(normalize(vWorldNormal), 1.0);
    gAlbedo = vec4(uAlbedo, 1.0);
}
