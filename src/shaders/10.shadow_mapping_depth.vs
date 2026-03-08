#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec2 aTexCoords; // 新增纹理坐标输入

uniform mat4 model;

out vec2 TexCoords; // 传递给几何着色器的输出

void main()
{
    TexCoords = aTexCoords; // 传递纹理坐标
    gl_Position = model * vec4(aPos, 1.0);
}