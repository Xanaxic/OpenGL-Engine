#version 460 core

// Phase 0 ocean patch vertex shader — flat XZ grid, no displacement yet.
// Phase 11 replaces this with a camera-following tessellated patch whose
// displacement is sampled from the FFT displacement map (worldXZ -> cascade UV).

layout(location = 0) in vec2 aPos;   // XZ grid position

uniform mat4 uView;
uniform mat4 uProjection;

out vec3 vWorldPos;
out vec2 vTexCoord;

void main() {
    // Grid is built centered on origin in XZ; Y = 0 (sea level).
    vec3 worldPos = vec3(aPos.x, 0.0, aPos.y);

    vWorldPos = worldPos;
    vTexCoord = aPos / 512.0;   // patch size 512 -> UV in [0,1]

    gl_Position = uProjection * uView * vec4(worldPos, 1.0);
}
