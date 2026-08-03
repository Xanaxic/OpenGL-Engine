#version 460 core

// Phase 12 - full water shading model (plan sections 36-41):
//   slope normals + Fresnel + Beckmann specular + Smith masking
//   + environment reflection + wave-peak scatter + foam blending.
//
// Foam note: the dynamic foam field is produced by Phase 10 (not yet
// implemented). The blend is driven by the explicit uFoamStrength uniform
// (default 0) so no fake foam texture is introduced (plan section 48).

in vec3 vWorldPos;
in vec3 vNormal;
in float vFoam;   // Phase 10: accumulated Jacobian foam from the TES

out vec4 FragColor;

uniform vec3 uSunDirection;
uniform vec3 uSunColor;
uniform vec3 uCameraPos;
uniform samplerCube uEnvironment;

// Render params (plan section 42).
uniform float uNormalStrength;        // 1.0
uniform float uRoughness;             // 0.2
uniform float uEnvironmentStrength;   // 1.0
uniform float uSpecNormalStrength;    // 2.5: specular-only normal boost (sun glint)
uniform float uFogDensity;            // 0.0015: distance fog density
uniform float uViewScatterStrength;   // 1.0
uniform float uLightScatterStrength;  // 1.0
uniform float uBubbleDensity;         // 0.0
uniform vec3  uBubbleColor;           // (0.8, 0.9, 1.0)
uniform vec3  uWaterScatterColor;     // (0.02, 0.35, 0.45)
// Backlight transmission (research P1): Beer-Lambert absorption, red
// absorbed most -> backlit crests glow green-cyan.
uniform vec3  uAbsorption;            // (0.35, 0.12, 0.06)
uniform float uTransmissionStrength;  // 1.0
uniform float uFoamStrength;          // global foam intensity multiplier (>=1 amplifies)
uniform vec3  uFoamColor;             // (0.65, 0.68, 0.65)
uniform float uFoamRoughnessAdd;      // 0.4
uniform float uMaxEnvironmentMip;     // reflection LOD range

// Debug view selector (plan section 44): 0 = final, 1 = normal,
// 2 = fresnel, 3 = specular, 4 = scatter, 5 = env reflection, 6 = foam.
uniform int uDebugMode;

const float kWaterEta = 1.33;
const float kF0       = 0.020;

// Beckmann normal distribution (plan section 38).
float beckmannD(float ndh, float alpha) {
    float mu = max(ndh, 1e-4);
    float a2 = alpha * alpha;
    float exponent = (mu * mu - 1.0) / (a2 * mu * mu);
    return exp(exponent) / (3.14159265 * a2 * mu * mu * mu * mu);
}

// Smith-Beckmann lambda (plan section 38).
// Numerical guard: a -> 0 makes the denominator ~0, which would produce
// Inf/NaN black blocks. Clamp x away from 0 and floor the denominator.
float smithLambda(float x, float alpha) {
    float xc = clamp(x, 1e-4, 1.0);
    float a = xc / (alpha * sqrt(max(1.0 - xc * xc, 1e-4)));
    if (a >= 1.6) {
        return 0.0;
    }
    float denom = 3.535 * a + 2.181 * a * a;
    return (1.0 - 1.259 * a + 0.396 * a * a) / max(denom, 1e-4);
}

void main() {
    // --- Geometry (plan section 36): slope normals from the TES ---
    vec3 N = normalize(vNormal);
    N = normalize(vec3(N.x * uNormalStrength, N.y, N.z * uNormalStrength));

    vec3 L = normalize(uSunDirection);
    vec3 V = normalize(uCameraPos - vWorldPos);
    vec3 H = normalize(L + V);

    float ndl = max(dot(N, L), 0.0);
    float ndv = max(dot(N, V), 0.0);
    float ndh = max(dot(N, H), 0.0);

    // --- Fresnel (plan section 37) ---
    float F = kF0 + (1.0 - kF0) * pow(1.0 - ndv, 5.0);

    // --- Sun glint specular (plan section 38, research P0) ---
    // The highlight uses a specular-only amplified normal (sharp, discrete
    // glints instead of a wide soft patch) and its own LOW roughness
    // (0.025 + foam*0.3: foam widens the highlight into white diffuse). The
    // sparkle term thresholds ndh to break the sun streak into glints like
    // a real sea; the base weight 0.5 keeps non-sparkle regions dim so the
    // glints read as small discrete dots, not big heavy discs. The surface
    // roughness (uRoughness) still drives the environment reflection LOD.
    const float foam = clamp(vFoam * uFoamStrength, 0.0, 1.0);
    const float hdv = max(dot(H, V), 0.0);
    const float hdl = max(dot(H, L), 0.0);
    const float alpha = max(uRoughness, 0.01);
    const vec3 Nspec = normalize(vec3(N.x * uSpecNormalStrength, N.y,
                                      N.z * uSpecNormalStrength));
    const float ndhS = max(dot(Nspec, H), 0.0);
    // Very low roughness shrinks the highlight angular width, and the
    // strict sparkle threshold (0.999) keeps only near-perfect half-angle
    // alignments bright, so each glint is a small discrete dot instead of a
    // big disc.
    const float alphaSun = 0.015 + foam * 0.3;
    const float Ds = beckmannD(ndhS, alphaSun);
    const float Gs = 1.0 / (1.0 + smithLambda(hdv, alphaSun)
                                + smithLambda(hdl, alphaSun));
    const float denom = max(4.0 * ndv * ndl, 1e-4);
    vec3 specular = vec3(F, F, F) * Ds * Gs / denom * uSunColor;
    const float glint = smoothstep(0.999, 1.0, ndhS * ndhS);
    specular *= (0.35 + 0.65 * glint);

    // --- Environment reflection (plan section 39) ---
    vec3 R = reflect(-V, N);
    float lod = alpha * uMaxEnvironmentMip;
    vec3 envColor = textureLod(uEnvironment, R, lod).rgb;
    vec3 reflection = F * envColor * uEnvironmentStrength;

    // --- Wave-peak + view/light scatter (plan section 40) ---
    float hPeak = max(vWorldPos.y, 0.0);
    float backlight = pow(max(dot(L, -V), 0.0), 4.0);
    // Plan: P = (0.5 - 0.5 L.N)^3. Clamp the base to >= 0 so floating-point
    // L.N slightly above 1 cannot produce NaN via pow(negative, 3).
    float peakBack = pow(max(0.5 - 0.5 * dot(L, N), 0.0), 3.0);
    float k2 = uViewScatterStrength * ndv * ndv;
    float k3 = uLightScatterStrength * ndl;
    vec3 scatter = (k2 + k3) * uWaterScatterColor * uSunColor;

    // --- Backlight transmission (research P1): crest thin-water scatter ---
    // Sunlight passing through the crest water: Beer-Lambert absorption with
    // red absorbed most, so backlit crests glow green-cyan. The gates are
    // deliberately LOOSE — measured visibility: backlight^4 * peakBack^3
    // shrank the term to ~0.01 at the default camera. Now linear backlight
    // (visible within ~60 deg of looking away from the sun) and a squared
    // peak gate with threshold 0.35 keep the effect clearly visible.
    const float backlightSoft = max(dot(L, -V), 0.0);
    // STRICT back-facing gate: transmission only on surfaces whose normal
    // points AWAY from the sun (L.N < 0). The old (0.35 - 0.5*L.N)^2 leaked
    // onto mid-lit sun-facing slopes (L.N in 0..0.7), which the user saw as
    // "朝光斑的一侧也有变化".
    const float peakSoft = pow(max(-dot(L, N), 0.0), 2.0);
    vec3 transmit = uSunColor * backlightSoft * peakSoft
                  * exp(-uAbsorption * 3.0) * uTransmissionStrength;
    scatter += transmit;

    // Plan: C_bubble = bubbleDensity * bubbleColor (no sun term).
    scatter += uBubbleDensity * uBubbleColor;

    // --- Foam blend (plan section 41): foam mixes in a white color; the
    // roughness increase is already inside the sun glint (alphaSun) ---
    // Plan: C_waterFinal = (1 - F) * C_scatter + C_specular + C_reflection,
    // where F is the Fresnel term (section 37), NOT the foam value.
    // Foam is LIT (self-audit P1-5): the raw 0.65 foam color was DARKER than
    // the bright Fresnel-reflected water at grazing angles — "dirty grey
    // patches". Simple lambert response keeps foam brighter than water.
    vec3 waterFinal = (1.0 - F) * scatter + specular + reflection;
    vec3 foamLit = uFoamColor * (0.35 + 0.65 * (0.5 + 0.5 * ndl));
    vec3 color = mix(waterFinal, foamLit, foam);

    // --- Distance fog / atmospheric perspective (research P0) ---
    // Exponential fog blended toward the horizon sky color; removes the hard
    // horizon edge and gives the view depth. Applied BEFORE the debug views
    // so the diagnostic modes stay fog-free.
    const float dist = length(vWorldPos.xz - uCameraPos.xz);
    const float fogFactor = 1.0 - exp(-uFogDensity * dist);
    const vec3 horizonColor = textureLod(uEnvironment,
                                         normalize(vec3(V.x, 0.0, V.z)), 2.0).rgb;
    color = mix(color, horizonColor, fogFactor);

    // --- Debug views (plan section 44) ---
    if (uDebugMode == 1) {
        color = N * 0.5 + vec3(0.5);
    } else if (uDebugMode == 2) {
        color = vec3(F);
    } else if (uDebugMode == 3) {
        color = specular;
    } else if (uDebugMode == 4) {
        color = scatter;
    } else if (uDebugMode == 5) {
        color = reflection;
    } else if (uDebugMode == 6) {
        color = vec3(foam);
    }

    FragColor = vec4(color, 1.0);
}
