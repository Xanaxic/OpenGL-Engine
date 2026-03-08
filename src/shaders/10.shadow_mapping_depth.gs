#version 410 core

layout(triangles, invocations = 5) in;
layout(triangle_strip, max_vertices = 3) out;

layout (std140) uniform LightSpaceMatrices
{
    mat4 lightSpaceMatrices[16];
};
/*
uniform mat4 lightSpaceMatrices[16];
*/

in vec2 TexCoords[]; // 接收顶点着色器传递的纹理坐标

out vec2 GS_TexCoords; // 传递给片段着色器的输出

void main()
{          
	for (int i = 0; i < 3; ++i)
	{
		gl_Position = lightSpaceMatrices[gl_InvocationID] * gl_in[i].gl_Position;
		GS_TexCoords = TexCoords[i]; // 传递纹理坐标
		gl_Layer = gl_InvocationID;
		EmitVertex();
	}
	EndPrimitive();
}  