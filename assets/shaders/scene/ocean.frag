#version 410 core

in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vTexCoord;

out vec4 FragColor;

uniform vec3 uSunDirection;
uniform vec3 uSunColor;
uniform vec3 uAmbientColor;
uniform vec3 uCameraPos;

float gridMask(vec2 uv, float cellSize) {
    vec2 cell = uv / cellSize;
    vec2 width = fwidth(cell);
    vec2 line = abs(fract(cell - 0.5) - 0.5) / max(width, vec2(0.0001));
    return 1.0 - clamp(min(line.x, line.y), 0.0, 1.0);
}

void main() {
    vec3 N = normalize(vNormal);
    vec3 L = normalize(uSunDirection);
    vec3 V = normalize(uCameraPos - vWorldPos);

    float diffuse = max(dot(N, L), 0.0);
    vec3 H = normalize(L + V);
    float specular = pow(max(dot(N, H), 0.0), 96.0);
    float fresnel = pow(1.0 - max(dot(N, V), 0.0), 3.0);

    // Make the scaffold obvious: a darker water base with visible debug grid.
    vec3 deepWater = vec3(0.02, 0.09, 0.16);
    vec3 shallowWater = vec3(0.06, 0.24, 0.34);
    vec3 waterColor = mix(deepWater, shallowWater, 0.35 + fresnel * 0.25);

    float majorGrid = gridMask(vWorldPos.xz, 16.0);
    float minorGrid = gridMask(vWorldPos.xz, 4.0) * 0.35;
    float grid = max(majorGrid, minorGrid);

    vec3 litColor = waterColor * (uAmbientColor * 1.6 + uSunColor * (0.20 + diffuse * 0.80));
    vec3 specColor = uSunColor * specular * 0.9;
    vec3 gridColor = mix(vec3(0.08, 0.28, 0.40), vec3(0.55, 0.85, 0.95), majorGrid);
    vec3 color = litColor + specColor;
    color = mix(color, gridColor, grid * 0.65);

    // Keep the ocean fully opaque so it does not visually disappear into the skybox.
    FragColor = vec4(color, 1.0);
}
