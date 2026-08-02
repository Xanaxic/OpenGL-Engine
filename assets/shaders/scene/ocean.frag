#version 410 core

// ---------------------------------------------------------------------------
// Fake water shading — Acerola "How Games Fake Water" (Phase 3).
// Step 5: cubemap reflection + Schlick fresnel.
// Step 5b: per-pixel normal detail — a high-frequency fBm perturbed normal
//          evaluated in the fragment shader. Geometry stays low-frequency
//          (so the mesh is cheap) while the surface gets fine pixel-scale
//          ripples, which is what makes the water look "wet" and detailed
//          instead of jelly-like.
// ---------------------------------------------------------------------------

in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vTexCoord;

out vec4 FragColor;

uniform vec3 uSunDirection;
uniform vec3 uSunColor;
uniform vec3 uAmbientColor;
uniform vec3 uCameraPos;
uniform float uTime;

// Environment cubemap for image-based reflection.
uniform samplerCube uEnvironment;

// --- Distance fog (step 6) ---
uniform float uFogDensity;      // fog strength (larger = foggier)
uniform float uFogHeightFactor; // height denominator (larger = weaker fog)
uniform vec3  uFogColor;        // usually the horizon/sky color

// --- Per-pixel detail (step 5b) ---
// Multi-scale animated value-noise fBm. Each octave uses its OWN central
// difference step (half a lattice cell), so high-frequency octaves never
// alias into black/white specks, and the field drifts over time.
uniform int   uDetailOctaves;    // number of detail octaves
uniform float uDetailFrequency;  // base frequency of the largest detail wave
uniform float uDetailAmplitude;  // normal-space bump strength
uniform float uDetailSpeed;      // how fast the ripples move

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float valueNoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);   // smoothstep
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

void detailNormal(vec2 xz, float time, out vec2 grad) {
    grad = vec2(0.0);
    float freq = uDetailFrequency;
    float amp  = uDetailAmplitude;
    for (int i = 0; i < 8; ++i) {
        if (i >= uDetailOctaves) {
            break;
        }
        // Distinct travel direction per octave (no weave patterns).
        float a = float(i) * 2.399963 + 1.3;
        vec2 d = vec2(cos(a), sin(a));

        // Time term is scaled by freq so the drift has the same magnitude as
        // the spatial term -> the ripples actually flow across the surface.
        vec2 p = (xz + d * time * uDetailSpeed) * freq;

        // Fixed half-lattice-cell step in noise space: each octave samples
        // its own lattice (freq scales p), so the gradient stays correct at
        // every frequency without aliasing.
        float e = 0.5;
        float hL = valueNoise(p - vec2(e, 0.0));
        float hR = valueNoise(p + vec2(e, 0.0));
        float hD = valueNoise(p - vec2(0.0, e));
        float hU = valueNoise(p + vec2(0.0, e));

        // dh/dp = (hR-hL)/(2e), then chain rule: dh/dx = dh/dp * freq.
        // amp decays fast (0.45) so high-frequency octaves stay subtle.
        grad += vec2(hR - hL, hU - hD) * amp * freq * 0.5;

        freq *= 2.0;   // clearly separated wave sizes: swells + fine ripples
        amp  *= 0.45;
    }
}

void main() {
    vec3 N = normalize(vNormal);
    vec3 L = normalize(uSunDirection);
    vec3 V = normalize(uCameraPos - vWorldPos);

    // --- Per-pixel normal perturbation (step 5b) ---
    // The animated fBm noise is a height field; its gradient tilts the surface
    // normal in world space. Big swells and tiny ripples mix at once.
    vec2 dGrad;
    detailNormal(vWorldPos.xz, uTime, dGrad);
    N = normalize(vec3(N.x - dGrad.x, N.y, N.z - dGrad.y));

    // --- Diffuse + specular (steps 1-2, existing) ---
    float diffuse = max(dot(N, L), 0.0);
    vec3 H = normalize(L + V);
    float ndh = max(dot(N, H), 0.0);

    // --- Schlick fresnel: strong at grazing angles (step 5) ---
    float F0 = 0.02;                       // water reflectivity at normal incidence
    float fresnel = F0 + (1.0 - F0) * pow(1.0 - max(dot(N, V), 0.0), 5.0);

    // --- Cubemap reflection (step 5) ---
    vec3 R = reflect(-V, N);
    vec3 reflectionColor = texture(uEnvironment, R).rgb;

    vec3 deepWater    = vec3(0.02, 0.09, 0.16);
    vec3 shallowWater = vec3(0.06, 0.24, 0.34);
    vec3 waterColor   = mix(deepWater, shallowWater, 0.35 + fresnel * 0.25);

    // Lit water body + specular highlight.
    vec3 litColor = waterColor * (uAmbientColor * 1.6 + uSunColor * (0.20 + diffuse * 0.80));

    // Specular: two lobes for natural water sparkle. Fading with fresnel is
    // correct for reflections but would kill the highlight at straight-down
    // views (fresnel ~0.02). So we mix a floor into the fresnel term: the
    // glint stays visible everywhere, but is brightest at grazing angles.
    float specWide  = pow(ndh, 24.0);    // broad sheen on the wave faces
    float specTight = pow(ndh, 256.0);   // bright sun glint at the crest
    float fresnelSpec = mix(0.35, 1.0, fresnel);
    vec3 specColor = uSunColor * (specWide * 0.35 + specTight * 1.2) * fresnelSpec;

    // Blend reflection in by fresnel: flat far water reflects the sky,
    // steep near water shows the body color.
    vec3 color = mix(litColor + specColor, reflectionColor, fresnel * 0.9);

    // --- Distance fog (step 6) ---
    // Smooth exponential-of-square fog: continuous everywhere (no banding).
    //   fog = 1 - exp(-(dist*density / heightFactor)^2)
    // Near water: dist small -> fog ~0 (crystal clear).
    // Far water:  dist large -> fog ->1 (blends into the sky).
    // Height: the denominator grows with camera height above water, so fog
    // is weaker from high viewpoints and strongest at the horizon.
    float dist = length(vWorldPos - uCameraPos);
    float heightTerm = max(4.0, (uCameraPos.y - vWorldPos.y) / uFogHeightFactor);
    float fog = 1.0 - exp(-(dist * uFogDensity / heightTerm) * (dist * uFogDensity / heightTerm));
    fog = clamp(fog, 0.0, 1.0);
    color = mix(color, uFogColor, fog);

    FragColor = vec4(color, 1.0);
}
