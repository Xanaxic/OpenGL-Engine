#version 410 core

in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vTexCoord;

out vec4 FragColor;

uniform vec3 uSunDirection;
uniform vec3 uSunColor;
uniform vec3 uAmbientColor;
uniform vec3 uCameraPos;

void main() {
    vec3 N = normalize(vNormal);
    vec3 L = normalize(uSunDirection);
    vec3 V = normalize(uCameraPos - vWorldPos);

    float diffuse = max(dot(N, L), 0.0);
    vec3 H = normalize(L + V);
    float specular = pow(max(dot(N, H), 0.0), 96.0);
    float fresnel = pow(1.0 - max(dot(N, V), 0.0), 3.0);

    vec3 deepWater    = vec3(0.02, 0.09, 0.16);
    vec3 shallowWater = vec3(0.06, 0.24, 0.34);
    vec3 waterColor   = mix(deepWater, shallowWater, 0.35 + fresnel * 0.25);

    vec3 litColor = waterColor * (uAmbientColor * 1.6 + uSunColor * (0.20 + diffuse * 0.80));
    vec3 specColor = uSunColor * specular * 0.9;
    vec3 color = litColor + specColor;

    FragColor = vec4(color, 1.0);
}
