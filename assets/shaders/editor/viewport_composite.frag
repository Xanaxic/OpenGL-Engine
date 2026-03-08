#version 330 core

in vec2 TexCoords;

out vec4 FragColor;

uniform sampler2D uSceneTexture;
uniform mat4 uInverseView;
uniform mat4 uInverseProjection;
uniform vec3 uCameraPosition;
uniform bool uEnableGrid;
uniform float uMinorSpacing;
uniform float uMajorSpacing;
uniform float uLineOpacity;
uniform float uFadeDistance;

vec3 worldRay(vec2 uv) {
    vec4 clip = vec4(uv * 2.0 - 1.0, 1.0, 1.0);
    vec4 view = uInverseProjection * clip;
    view = vec4(view.xyz / max(view.w, 0.0001), 1.0);
    vec4 world = uInverseView * vec4(normalize(view.xyz), 0.0);
    return normalize(world.xyz);
}

float gridLine(vec2 worldXZ, float spacing) {
    vec2 coord = worldXZ / max(spacing, 0.0001);
    vec2 derivative = max(fwidth(coord), vec2(0.0001));
    vec2 grid = abs(fract(coord - 0.5) - 0.5) / derivative;
    return 1.0 - min(min(grid.x, grid.y), 1.0);
}

void main() {
    vec4 sceneColor = texture(uSceneTexture, TexCoords);
    if (!uEnableGrid) {
        FragColor = sceneColor;
        return;
    }

    vec3 ray = worldRay(TexCoords);
    float rayY = ray.y;
    if (abs(rayY) < 0.0001) {
        FragColor = sceneColor;
        return;
    }

    float hitDistance = -uCameraPosition.y / rayY;
    if (hitDistance <= 0.0) {
        FragColor = sceneColor;
        return;
    }

    vec3 hitPoint = uCameraPosition + ray * hitDistance;
    float fade = clamp(1.0 - length(hitPoint.xz - uCameraPosition.xz) / max(uFadeDistance, 1.0), 0.0, 1.0);
    float minor = gridLine(hitPoint.xz, uMinorSpacing);
    float major = gridLine(hitPoint.xz, uMajorSpacing);

    vec3 gridColor = mix(vec3(0.20, 0.26, 0.31), vec3(0.43, 0.52, 0.60), major);
    if (abs(hitPoint.x) < uMinorSpacing * 0.18) {
        gridColor = vec3(0.86, 0.28, 0.30);
    }
    if (abs(hitPoint.z) < uMinorSpacing * 0.18) {
        gridColor = vec3(0.27, 0.45, 0.88);
    }

    float alpha = clamp((minor * 0.45 + major * 0.85) * fade * uLineOpacity, 0.0, 1.0);
    vec3 color = mix(sceneColor.rgb, sceneColor.rgb + gridColor * 0.75, alpha);
    FragColor = vec4(color, 1.0);
}
