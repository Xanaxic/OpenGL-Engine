#version 410 core

// Each patch is a quad with 4 control points.
layout (vertices = 4) out;

uniform float uTessLevel;

void main() {
    // Pass control point positions through unchanged.
    gl_out[gl_InvocationID].gl_Position = gl_in[gl_InvocationID].gl_Position;

    // Only the first invocation sets the tessellation levels.
    if (gl_InvocationID == 0) {
        gl_TessLevelOuter[0] = uTessLevel;
        gl_TessLevelOuter[1] = uTessLevel;
        gl_TessLevelOuter[2] = uTessLevel;
        gl_TessLevelOuter[3] = uTessLevel;
        gl_TessLevelInner[0] = uTessLevel;
        gl_TessLevelInner[1] = uTessLevel;
    }
}
