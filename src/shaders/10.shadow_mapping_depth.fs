#version 410 core

in vec2 GS_TexCoords; // 接收几何着色器传递的纹理坐标
uniform sampler2D texture_diffuse1; // 纹理采样器

void main()
{
    vec4 texColor = texture(texture_diffuse1, GS_TexCoords); // 采样纹理
    if(texColor.a < 0.1) // 透明度测试
        discard; // 丢弃片段
}
