#version 330 core

layout(location = 0) out vec4 FragColor;
layout(location = 1) out vec4 BrightColor;

in vec3 vWorldPosition;
in vec3 vWorldNormal;

uniform vec3 uColor;
uniform vec3 uLightPos;
uniform vec3 uViewPos;
uniform samplerCube uPointShadowMap;
uniform float uFarPlane;

vec3 gridSamplingDisk[20] = vec3[](
    vec3(1, 1, 1), vec3(1, -1, 1), vec3(-1, -1, 1), vec3(-1, 1, 1),
    vec3(1, 1, -1), vec3(1, -1, -1), vec3(-1, -1, -1), vec3(-1, 1, -1),
    vec3(1, 1, 0), vec3(1, -1, 0), vec3(-1, -1, 0), vec3(-1, 1, 0),
    vec3(1, 0, 1), vec3(-1, 0, 1), vec3(1, 0, -1), vec3(-1, 0, -1),
    vec3(0, 1, 1), vec3(0, -1, 1), vec3(0, -1, -1), vec3(0, 1, -1)
);

float calculateShadow(vec3 fragPos) {
    vec3 fragToLight = fragPos - uLightPos;
    float currentDepth = length(fragToLight);
    float shadow = 0.0;
    float bias = 0.12;
    float viewDistance = length(uViewPos - fragPos);
    float diskRadius = (1.0 + (viewDistance / uFarPlane)) / 25.0;
    for (int i = 0; i < 20; ++i) {
        float closestDepth = texture(uPointShadowMap, fragToLight + gridSamplingDisk[i] * diskRadius).r;
        closestDepth *= uFarPlane;
        if (currentDepth - bias > closestDepth) {
            shadow += 1.0;
        }
    }
    return shadow / 20.0;
}

void main() {
    vec3 normal = normalize(vWorldNormal);
    vec3 lightDir = normalize(uLightPos - vWorldPosition);
    vec3 viewDir = normalize(uViewPos - vWorldPosition);
    vec3 halfwayDir = normalize(lightDir + viewDir);

    float diffuse = max(dot(normal, lightDir), 0.0);
    float specular = pow(max(dot(normal, halfwayDir), 0.0), 32.0);
    float shadow = calculateShadow(vWorldPosition);

    vec3 lightColor = vec3(4.0, 3.6, 3.2);
    vec3 ambient = uColor * 0.12;
    vec3 lighting = ambient + (1.0 - shadow) * (uColor * diffuse * lightColor + specular * lightColor * 0.18);
    FragColor = vec4(lighting, 1.0);

    float luminance = dot(lighting, vec3(0.2126, 0.7152, 0.0722));
    BrightColor = luminance > 1.0 ? vec4(lighting, 1.0) : vec4(0.0, 0.0, 0.0, 1.0);
}
