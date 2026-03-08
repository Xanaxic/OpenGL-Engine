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

void main() {
    vec4 background = texture(uEnvironmentBackground, vTexCoord);
    vec4 sunOverlay = texture(uSunOverlay, vTexCoord);
    vec4 sceneHdr = texture(uSceneHdr, vTexCoord);
    vec3 bloom = texture(uBloomBlur, vTexCoord).rgb;

    vec3 sceneColor = sceneHdr.rgb;
    if (uEnableBloom) {
        sceneColor += bloom * uBloomStrength;
    }

    if (uEnableHdr) {
        sceneColor = vec3(1.0) - exp(-sceneColor * uExposure);
    } else {
        sceneColor = clamp(sceneColor, 0.0, 1.0);
    }

    vec3 environmentColor = mix(background.rgb, sunOverlay.rgb, sunOverlay.a);
    vec3 finalColor = mix(environmentColor, sceneColor, clamp(sceneHdr.a, 0.0, 1.0));
    FragColor = vec4(finalColor, 1.0);
}
