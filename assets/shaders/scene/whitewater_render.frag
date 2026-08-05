#version 460 core

// ---------------------------------------------------------------------------
// Whitewater F - Particle fragment shader.
// ---------------------------------------------------------------------------

in vec3 vColor;
in float vAlpha;
in float vSize;
in vec2 vUV;

out vec4 fragColor;

void main() {
    // Soft round sprite: radial falloff from the quad center.
    const vec2 d = vUV * 2.0 - 1.0;
    const float dist = length(d);
    const float soft = 1.0 - smoothstep(0.55, 1.0, dist);
    fragColor = vec4(vColor, vAlpha * soft);
}
