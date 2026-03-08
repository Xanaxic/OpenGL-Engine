#version 330 core

in vec2 vTexCoord;

out vec4 FragColor;

uniform vec2 uSunScreenPos;
uniform vec3 uSunColor;
uniform float uVisibility;
uniform float uRadius;

void main() {
    vec2 offset = vTexCoord - uSunScreenPos;
    float dist = length(offset);
    float disc = smoothstep(uRadius, uRadius * 0.15, dist);
    float glow = smoothstep(uRadius * 3.0, uRadius * 0.2, dist) * 0.35;
    float alpha = clamp((disc + glow) * uVisibility, 0.0, 1.0);
    FragColor = vec4(uSunColor * (disc + glow), alpha);
}
