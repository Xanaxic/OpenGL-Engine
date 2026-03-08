#version 330 core

in vec2 vTexCoord;

layout(location = 0) out vec4 FragColor;
layout(location = 1) out vec4 BrightColor;

uniform sampler2D uPosition;
uniform sampler2D uNormal;
uniform sampler2D uAlbedo;
uniform sampler2D uShadowMap;
uniform sampler2D uSsao;

uniform vec3 uCameraPos;
uniform vec3 uLightDirection;
uniform vec3 uLightColor;
uniform vec3 uAmbientColor;
uniform mat4 uLightSpaceMatrix;

float calculateShadow(vec3 worldPosition, vec3 normal) {
    vec4 lightSpacePosition = uLightSpaceMatrix * vec4(worldPosition, 1.0);
    vec3 projected = lightSpacePosition.xyz / max(lightSpacePosition.w, 0.0001);
    projected = projected * 0.5 + 0.5;

    if (projected.z > 1.0 || projected.x < 0.0 || projected.x > 1.0 || projected.y < 0.0 || projected.y > 1.0) {
        return 0.0;
    }

    float currentDepth = projected.z;
    float closestDepth = texture(uShadowMap, projected.xy).r;
    float bias = max(0.0025 * (1.0 - dot(normal, normalize(-uLightDirection))), 0.00075);
    return currentDepth - bias > closestDepth ? 1.0 : 0.0;
}

void main() {
    vec3 position = texture(uPosition, vTexCoord).xyz;
    vec3 normal = normalize(texture(uNormal, vTexCoord).xyz);
    vec3 albedo = texture(uAlbedo, vTexCoord).rgb;
    float ssao = texture(uSsao, vTexCoord).r;

    float normalLength = length(normal);
    if (normalLength < 0.01) {
        FragColor = vec4(0.0);
        BrightColor = vec4(0.0);
        return;
    }

    vec3 lightDir = normalize(-uLightDirection);
    float diffuse = max(dot(normal, lightDir), 0.0);
    vec3 viewDir = normalize(uCameraPos - position);
    vec3 halfDir = normalize(lightDir + viewDir);
    float specular = pow(max(dot(normal, halfDir), 0.0), 32.0);
    float shadow = calculateShadow(position, normal);

    vec3 ambient = albedo * uAmbientColor * ssao;
    vec3 lighting = ambient + (1.0 - shadow) * (albedo * diffuse * uLightColor + specular * uLightColor * 0.25);
    FragColor = vec4(lighting, 1.0);

    float luminance = dot(lighting, vec3(0.2126, 0.7152, 0.0722));
    BrightColor = luminance > 1.0 ? vec4(lighting, 1.0) : vec4(0.0, 0.0, 0.0, 1.0);
}
