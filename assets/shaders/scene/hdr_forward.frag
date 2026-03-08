#version 330 core

layout(location = 0) out vec4 FragColor;
layout(location = 1) out vec4 BrightColor;

in vec3 vWorldPosition;
in vec3 vWorldNormal;
in vec2 vTexCoord;

struct Light {
    vec3 position;
    vec3 color;
};

uniform Light uLights[8];
uniform int uLightCount;
uniform vec3 uViewPos;
uniform sampler2D uDiffuseTexture;

void main() {
    vec3 albedo = texture(uDiffuseTexture, vTexCoord).rgb;
    vec3 normal = normalize(vWorldNormal);
    vec3 viewDir = normalize(uViewPos - vWorldPosition);

    vec3 lighting = albedo * 0.04;
    for (int index = 0; index < uLightCount; ++index) {
        vec3 lightDir = normalize(uLights[index].position - vWorldPosition);
        float diffuse = max(dot(normal, lightDir), 0.0);
        vec3 halfwayDir = normalize(lightDir + viewDir);
        float specular = pow(max(dot(normal, halfwayDir), 0.0), 32.0);
        float distance = length(uLights[index].position - vWorldPosition);
        float attenuation = 1.0 / max(distance * distance, 0.01);
        lighting += (albedo * diffuse + specular * 0.1) * uLights[index].color * attenuation;
    }

    FragColor = vec4(lighting, 1.0);
    float luminance = dot(lighting, vec3(0.2126, 0.7152, 0.0722));
    BrightColor = luminance > 1.0 ? vec4(lighting, 1.0) : vec4(0.0, 0.0, 0.0, 1.0);
}
