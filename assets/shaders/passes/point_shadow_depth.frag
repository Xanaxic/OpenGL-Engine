#version 330 core

in vec4 vFragPos;

uniform vec3 uLightPos;
uniform float uFarPlane;

void main() {
    float lightDistance = length(vFragPos.xyz - uLightPos);
    gl_FragDepth = lightDistance / uFarPlane;
}
