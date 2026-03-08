#version 330 core
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aTexCoords;

out vec2 TexCoords;

uniform float sunSize;
uniform mat4 projection;
uniform mat4 view;
uniform mat4 model;

void main()
{
    TexCoords = aTexCoords;
    vec4 pos = projection * view * model *vec4(aPos * sunSize, 0.0, 1.0);
    gl_Position = pos.xyww;
}
