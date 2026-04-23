#version 410 core

// Each vertex is an XZ position; the Y coordinate is set to 0 here
// and will be displaced in the tessellation evaluation shader.
layout (location = 0) in vec2 aPos;

void main() {
    gl_Position = vec4(aPos.x, 0.0, aPos.y, 1.0);
}
