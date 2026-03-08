#version 330 core
out vec4 FragColor;
in vec2 TexCoords;
in vec3 WorldPos;
in vec3 Normal;

uniform vec3 camPos;

uniform vec3  albedo;
uniform float metallic;
uniform float roughness;
uniform float ao;

void main()
{
   vec N = normalize(Normal);
   vec V = normalize(camPos - WorldPos);
   vec Lo = vec3(0.0);
   for(int i = 0; i < 4; ++i)
   {
       vec3 L = normalize(lightPosition[i] - WorldPos);
       vec3 H = normalize(V + L)
   }
}

