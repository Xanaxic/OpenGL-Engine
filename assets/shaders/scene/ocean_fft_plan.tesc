#version 450 core

// Phase 11a - Tessellation control shader (plan section 33).
//
// Each patch is a quad with 4 control points. Tessellation level is computed
// PER OUTER EDGE from that edge's midpoint distance to the camera:
//   level = clamp(t, 1, 32), t = mix(uTessLevel, uMaxTessLevel, falloff)
//
// Per-edge levels are required to avoid cracks (T-junctions): two adjacent
// patches share an edge, and that shared edge has ONE midpoint, so both
// patches compute the SAME level for it. A single patch-level value would
// differ between neighbours and produce visible filament cracks (plan 33:
// "无裂缝").

layout (vertices = 4) out;

uniform mat4 uView;
uniform mat4 uProjection;
uniform float uTessLevel;      // base tessellation at max distance
uniform float uMaxTessLevel;   // tessellation right at the camera
uniform float uTessDistance;   // distance over which tessellation falls off

in vec3 vWorldPos[];

out vec3 tcWorldPos[];

float edgeLevel(vec3 a, vec3 b) {
    vec3 mid = 0.5 * (a + b);
    vec4 midView = uView * vec4(mid, 1.0);
    float dist = length(midView.xyz);

    float t = clamp(1.0 - (dist - uTessDistance) / max(uTessDistance, 1e-4), 0.0, 1.0);
    float level = mix(uTessLevel, uMaxTessLevel, t);
    // Plan section 33: tessellation max = 32, do not use the hardware max 64
    // unless GPU performance is verified.
    return clamp(round(level), 1.0, 32.0);
}

void main() {
    // Pass control point positions through unchanged.
    tcWorldPos[gl_InvocationID] = vWorldPos[gl_InvocationID];
    gl_out[gl_InvocationID].gl_Position = gl_in[gl_InvocationID].gl_Position;

    if (gl_InvocationID == 0) {
        // One level per outer edge (plan 33). Inner levels are interpolated
        // from the outer ones; they never cross patch boundaries.
        gl_TessLevelOuter[0] = edgeLevel(vWorldPos[0], vWorldPos[1]);
        gl_TessLevelOuter[1] = edgeLevel(vWorldPos[1], vWorldPos[2]);
        gl_TessLevelOuter[2] = edgeLevel(vWorldPos[2], vWorldPos[3]);
        gl_TessLevelOuter[3] = edgeLevel(vWorldPos[3], vWorldPos[0]);

        gl_TessLevelInner[0] = 0.5 * (gl_TessLevelOuter[1] + gl_TessLevelOuter[3]);
        gl_TessLevelInner[1] = 0.5 * (gl_TessLevelOuter[0] + gl_TessLevelOuter[2]);
    }
}
