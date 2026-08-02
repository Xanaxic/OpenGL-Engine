#version 410 core

// Each patch is a quad with 4 control points.
layout (vertices = 4) out;

uniform mat4 uView;
uniform mat4 uProjection;
uniform float uTessLevel;      // base tessellation at max distance
uniform float uMaxTessLevel;   // tessellation right at the camera
uniform float uTessDistance;   // distance over which tessellation falls off

in vec3 vWorldPos[];

out vec3 tcWorldPos[];

void main() {
    // Pass control point positions through unchanged.
    tcWorldPos[gl_InvocationID] = vWorldPos[gl_InvocationID];
    gl_out[gl_InvocationID].gl_Position = gl_in[gl_InvocationID].gl_Position;

    // Only the first invocation computes and sets the tessellation levels.
    if (gl_InvocationID == 0) {
        // Distance-based adaptive tessellation: the midpoint of the patch is
        // a good proxy for the patch's distance to the camera.
        vec4 midView = uView * vec4(0.25 * (vWorldPos[0] + vWorldPos[1] + vWorldPos[2] + vWorldPos[3]), 1.0);
        float dist = length(midView.xyz);

        float t = clamp(1.0 - (dist - uTessDistance) / max(uTessDistance, 1e-4), 0.0, 1.0);
        float level = mix(uTessLevel, uMaxTessLevel, t);
        level = clamp(round(level), 1.0, 64.0);

        gl_TessLevelOuter[0] = level;
        gl_TessLevelOuter[1] = level;
        gl_TessLevelOuter[2] = level;
        gl_TessLevelOuter[3] = level;
        gl_TessLevelInner[0] = level;
        gl_TessLevelInner[1] = level;
    }
}
