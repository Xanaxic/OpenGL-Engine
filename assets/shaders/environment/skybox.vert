#version 330 core

layout(location = 0) in vec3 aPosition;

out vec3 vTexCoord;

uniform mat4 uProjection;
uniform mat4 uView;

void main() {
    vTexCoord = aPosition;
    vec4 position = uProjection * uView * vec4(aPosition, 1.0);
    gl_Position = position.xyww;
}
