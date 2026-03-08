#version 330 core
in vec4 FragPos;
in vec2 TexCoords; // 需要从顶点着色器传递纹理坐标

uniform vec3 lightPos;
uniform float far_plane;
uniform sampler2D texture_diffuse1; // 纹理单元
uniform float alphaThreshold = 0.0f; // Alpha阈值
in vec2 GS_TexCoords;

void main()
{
    vec4 texColor = texture(texture_diffuse1, GS_TexCoords);

    if (texColor.a < alphaThreshold) {
        discard; // 如果Alpha值低于阈值，则丢弃此片元，不写入深度
    }

    float lightDistance = length(FragPos.xyz - lightPos);
    lightDistance = lightDistance / far_plane; // 归一化距离
    //float adjustedDepth = mix(1.0, lightDistance, texColor.a);
    gl_FragDepth = lightDistance;
}
