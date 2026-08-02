#version 450 core

// Phase 11a ocean patch vertex shader.
//
// The mesh is a quad grid of GL_PATCHES (4 control points per patch).
// Vertex position is local XZ (Y=0); the scenario adds the camera-following
// ocean origin so the patch can be recentered each frame (plan section 32).

layout(location = 0) in vec2 aPos;   // local XZ grid position

uniform vec3 uOceanOrigin;   // camera-following patch origin (plan section 32)
uniform mat4 uView;
uniform mat4 uProjection;

out vec3 vWorldPos;

void main() {
    vec3 worldPos = vec3(aPos.x + uOceanOrigin.x, 0.0, aPos.y + uOceanOrigin.z);
    vWorldPos = worldPos;
    gl_Position = uProjection * uView * vec4(worldPos, 1.0);
}
