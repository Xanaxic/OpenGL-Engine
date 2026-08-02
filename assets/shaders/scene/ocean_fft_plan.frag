#version 460 core

// Phase 0 ocean patch fragment shader — minimal placeholder water shading.
// Phase 12 replaces this with the plan's full model:
//   slope normals + Fresnel + Beckmann specular + Smith masking
//   + environment reflection + wave-peak scatter + foam blending.

in vec3 vWorldPos;
in vec2 vTexCoord;

out vec4 FragColor;

uniform vec3 uSunDirection;
uniform vec3 uSunColor;
uniform vec3 uAmbientColor;
uniform vec3 uCameraPos;
uniform samplerCube uEnvironment;

void main() {
    vec3 N = vec3(0.0, 1.0, 0.0);
    vec3 L = normalize(uSunDirection);
    vec3 V = normalize(uCameraPos - vWorldPos);
    vec3 H = normalize(L + V);

    float ndl = max(dot(N, L), 0.0);
    float ndv = max(dot(N, V), 0.0);
    float ndh = max(dot(N, H), 0.0);

    // Simple Schlick fresnel for the placeholder pass.
    float F0 = 0.02;
    float fresnel = F0 + (1.0 - F0) * pow(1.0 - ndv, 5.0);

    vec3 R = reflect(-V, N);
    vec3 reflectionColor = texture(uEnvironment, R).rgb;

    vec3 waterColor = vec3(0.02, 0.35, 0.45);
    vec3 diffuse = waterColor * (uAmbientColor + uSunColor * ndl);
    vec3 specular = uSunColor * pow(ndh, 32.0);

    vec3 color = mix(diffuse, reflectionColor, fresnel) + specular * fresnel;

    FragColor = vec4(color, 1.0);
}
