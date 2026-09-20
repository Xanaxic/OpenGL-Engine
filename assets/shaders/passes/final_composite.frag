#version 330 core

in vec2 vTexCoord;

out vec4 FragColor;

uniform sampler2D uEnvironmentBackground;
uniform sampler2D uSunOverlay;
uniform sampler2D uSceneHdr;
uniform sampler2D uBloomBlur;
uniform bool uEnableHdr;
uniform bool uEnableBloom;
uniform float uExposure;
uniform float uBloomStrength;
uniform bool uLinearSceneColor;

void main() {
    vec4 background = texture(uEnvironmentBackground, vTexCoord);
    vec4 sunOverlay = texture(uSunOverlay, vTexCoord);
    vec4 sceneHdr = texture(uSceneHdr, vTexCoord);
    vec3 bloom = texture(uBloomBlur, vTexCoord).rgb;

    vec3 environmentColor = mix(background.rgb, sunOverlay.rgb, sunOverlay.a);
    vec3 sceneColor = sceneHdr.rgb;
    if (uLinearSceneColor) {
        vec3 skyLinear = mix(environmentColor / 12.92,
            pow((environmentColor + 0.055) / 1.055, vec3(2.4)),
            step(vec3(0.04045), environmentColor));
        sceneColor = mix(skyLinear, sceneColor, clamp(sceneHdr.a, 0.0, 1.0));
    }
    if (uEnableBloom) {
        sceneColor += bloom * uBloomStrength;
    }

    if (uEnableHdr) {
        sceneColor = vec3(1.0) - exp(-sceneColor * uExposure);
    } else {
        sceneColor = clamp(sceneColor, 0.0, 1.0);
    }

    // In a linear scene, sky and water share exposure and the display
    // transform. Legacy scenarios retain their original background path.
    if (uLinearSceneColor) {
        sceneColor = mix(12.92 * sceneColor,
                         1.055 * pow(max(sceneColor, vec3(0.0)), vec3(1.0 / 2.4)) - 0.055,
                         step(vec3(0.0031308), sceneColor));
    }
    vec3 finalColor = uLinearSceneColor ? sceneColor
        : mix(environmentColor, sceneColor, clamp(sceneHdr.a, 0.0, 1.0));
    FragColor = vec4(finalColor, 1.0);
}
