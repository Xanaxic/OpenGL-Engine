#version 460 core

// ---------------------------------------------------------------------------
// Whitewater F2 - Particle fragment shader.
//
// Lifecycle alpha over normalizedAge = 1 - life/maxLife (computed in the
// vertex shader):
//   * spray: fade in over the first 10%, hold, fade out over the last 20%
//   * spume: fade in over the first 15%, fade out over the last 30%
//   * mist:  continuous linear decrease from 0.35 to 0.05
//   * vType < 0 (debug lines / impact quads): no lifecycle curve
// The lifecycle alpha multiplies the existing soft-sprite radial falloff.
// ---------------------------------------------------------------------------

in vec3  vColor;
in float vSize;
in vec2  vUV;
in float vType;   // 0=spray 1=spume 2=mist; <0 = line/impact vertex
in float vAge;    // normalized age 0..1

out vec4 fragColor;

float lifecycleAlpha(const float age, const float type) {
    if (type < 0.0) {
        return 1.0;   // debug lines / impact quads stay fully opaque
    }
    if (type < 0.5) {
        // Spray: fade in over [0, 0.1], hold, fade out over [0.8, 1.0].
        const float fadeIn = smoothstep(0.0, 0.1, age);
        const float fadeOut = 1.0 - smoothstep(0.8, 1.0, age);
        return 0.85 * fadeIn * fadeOut;
    }
    if (type < 1.5) {
        // Spume: fade in over [0, 0.15], fade out over [0.7, 1.0].
        const float fadeIn = smoothstep(0.0, 0.15, age);
        const float fadeOut = 1.0 - smoothstep(0.7, 1.0, age);
        return 0.95 * fadeIn * fadeOut;
    }
    // Mist: continuous linear decrease from 0.35 to 0.05.
    return mix(0.35, 0.05, age);
}

void main() {
    // Soft round sprite: radial falloff from the quad center.
    const vec2 d = vUV * 2.0 - 1.0;
    const float dist = length(d);
    const float soft = 1.0 - smoothstep(0.55, 1.0, dist);
    const float alpha = lifecycleAlpha(vAge, vType);
    fragColor = vec4(vColor, alpha * soft);
}
