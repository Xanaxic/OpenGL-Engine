#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec2 aTexCoords;

uniform mat4 model;

out vec2 TexCoords;
out vec4 WorldPos;

void main()
{
    TexCoords = aTexCoords;
    WorldPos = model * vec4(aPos, 1.0); // 保持不变，传递到GS
    gl_Position = WorldPos;  // 临时，仅供传递
}
