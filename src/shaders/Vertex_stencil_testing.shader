#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;
layout (location = 2) in vec2 aTexCoords;

uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;
uniform float outlineWidth;

out vec2 TexCoords;
out vec3 Normal;
out vec3 FragPos;

void main()
{
    vec4 worldPosition = model * vec4(aPos, 1.0);
    vec3 worldNormal = normalize(mat3(transpose(inverse(model))) * aNormal);
    FragPos = vec3(worldPosition); // 世界空间中的位置

    // 应用轮廓宽度和世界空间法线来扩展顶点位置
    //float outlineWidth = 0.01f;
    vec4 offsetPosition = worldPosition + vec4(worldNormal * outlineWidth, 0.0);

    // 转换顶点位置到裁剪空间
    gl_Position = projection * view * offsetPosition;

    TexCoords = aTexCoords;
    Normal = worldNormal; // 将已经变换到世界空间中的法线传递到片段着色器
}
