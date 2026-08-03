#version 460 core

// Phase 12 - full water shading model (plan sections 36-41):
//   slope normals + Fresnel + Beckmann specular + Smith masking
//   + environment reflection + wave-peak scatter + foam blending.
//
// Quadtree LOD refactor: the FFT field (displacement/slope/foam) that used
// to be evaluated per-vertex in the TES is now evaluated PER PIXEL with
// texture() (automatic mip selection from screen derivatives), so short
// waves render in full resolution regardless of the vertex density — the
// geometry carries the long waves, the normals and foam carry the detail.

in vec3 vWorldPos;
flat in float vLodLevel;   // quadtree LOD level (debug view 7)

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
// 2 = fresnel, 3 = specular, 4 = scatter, 5 = env reflection, 6 = foam,
// 7 = LOD level (quadtree).
uniform int uDebugMode;

// Per-pixel FFT field (moved from the TES).
uniform sampler2DArray uDisplacementFoam;   // layer c: (Dx, Dy, Dz, foam)
uniform sampler2DArray uSlopeData;          // layer c: (Sx, Sz), corrected
uniform float uCascadeLength[4];            // L_c (m) per cascade
uniform float uCascadeWeight[4];            // displacement weights
uniform float uSlopeWeight[4];              // slope weights
uniform float uFoamWeight[4];               // foam weights (plan 29/31)
uniform float uFoamBias;                    // plan 31: foam offset b_c (~0.15)
uniform float uFoamAdvection;               // foam rides the waves (~0.4)
uniform float uFoamCrestGate;               // total-height crest gate (~0.5)
uniform float uSigmaTotal;                  // total RMS height (crest gate ref)
uniform int   uCascadeEnabled[4];           // per-cascade switch
uniform float uDispFadeStart[4];
uniform float uDispFadeEnd[4];
uniform float uNormalFadeStart[4];
uniform float uNormalFadeEnd[4];

// R6: micro-scale fBm detail normals (added on top of the FFT slope normals
// in slope space; breaks up the clean long-wave crest lines that read as
// regular stripes from a top-down camera). Fades out with distance.
uniform int   uMicroDetail;      // 1 = enabled
uniform int   uMicroOctaves;     // 1..8
uniform float uMicroFrequency;   // base frequency (base wavelength ~1/freq)
uniform float uMicroAmplitude;   // gradient amplitude
uniform float uMicroSpeed;       // drift speed
uniform float uMicroStrength;    // overall strength multiplier
uniform float uMicroFadeStart;   // distance fade start (m)
uniform float uMicroFadeEnd;     // distance fade end (m)

// R8: foam distance fade — kills the white foam stripes that ride the
// long-wave crest lines when seen top-down. Uses TRUE 3D eye distance so a
// high camera suppresses foam over the whole view.
uniform float uFoamFadeStart;
uniform float uFoamFadeEnd;

// R7: altitude-aware distance metric (same expression as the vertex shader).
uniform float uLodAltitudeBlend;

// Debug wave.
uniform int   uDebugWaves;      // 1 = debug sine, 0 = FFT displacement map
uniform float uDebugAmp;
uniform float uDebugFreq;
uniform vec2  uDebugDir;
uniform float uTime;

const float kWaterEta = 1.33;
const float kF0       = 0.020;
const float kMaxLodLevel = 11.0;   // matches kMaxLevel in the engine

// Debug travelling sine wave on the XZ plane.
float debugWaveHeight(vec2 xz, out vec2 grad) {
    float phase = dot(uDebugDir, xz) * uDebugFreq + uTime * 2.0;
    float h = uDebugAmp * sin(phase);
    float c = uDebugAmp * uDebugFreq * cos(phase);
    grad = c * uDebugDir;
    return h;
}

// --- R6: micro-scale fBm detail normals (ported from the legacy ocean.frag
// "detail normal" implementation) ---
// Sine-free integer hash -> 4-corner value noise -> central-difference
// gradient, with a distinct golden-angle travel direction per octave (no
// weave patterns), time drift scaled by freq so ripples actually flow, and
// freq*=2 / amp*=0.45 fractal octaves.

float microHash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float microValueNoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);   // smoothstep
    float a = microHash21(i);
    float b = microHash21(i + vec2(1.0, 0.0));
    float c = microHash21(i + vec2(0.0, 1.0));
    float d = microHash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

void microDetailNormal(vec2 xz, float time, out vec2 grad) {
    grad = vec2(0.0);
    float freq = uMicroFrequency;
    float amp  = uMicroAmplitude;
    for (int i = 0; i < 8; ++i) {
        if (i >= uMicroOctaves) {
            break;
        }
        // Distinct travel direction per octave (no weave patterns).
        float a = float(i) * 2.399963 + 1.3;
        vec2 d = vec2(cos(a), sin(a));

        // Time term scaled by freq so the drift has the same magnitude as
        // the spatial term -> the ripples actually flow across the surface.
        vec2 p = (xz + d * time * uMicroSpeed) * freq;

        // Fixed half-lattice-cell step in noise space: each octave samples
        // its own lattice (freq scales p), so the gradient stays correct at
        // every frequency without aliasing.
        float e = 0.5;
        float hL = microValueNoise(p - vec2(e, 0.0));
        float hR = microValueNoise(p + vec2(e, 0.0));
        float hD = microValueNoise(p - vec2(0.0, e));
        float hU = microValueNoise(p + vec2(0.0, e));

        // dh/dp = (hR-hL)/(2e), then chain rule: dh/dx = dh/dp * freq.
        // amp decays fast (0.45) so high-frequency octaves stay subtle.
        grad += vec2(hR - hL, hU - hD) * amp * freq * 0.5;

        freq *= 2.0;   // clearly separated wave sizes: swells + fine ripples
        amp  *= 0.45;
    }
}

// Phase 8a/8c: FFT field sampling (plan sections 31, 34, 36, 35, 30), moved
// from the TES to per-pixel evaluation. texture() selects the mip level
// from screen derivatives automatically, which is more accurate here than
// the old distance-based textureLod. Displacement and slope are fetched in
// the same loop with the exact same UV so the normal belongs to the
// displaced point.
//
// Foam is ADVECTED: the foam field is sampled at the water-parcel grid
// position (worldXZ - advection*disp.xz) so the foam rides the waves.
void fftField(vec2 worldXZ, out vec3 disp, out vec2 slope, out float foam) {
    disp  = vec3(0.0);
    slope = vec2(0.0);
    foam  = 0.0;
    // R7: effective eye distance, VERBATIM the vertex-shader expression so
    // geometry density, texture mip and cascade fades stay consistent.
    const vec2 dXZ = worldXZ - uCameraPos.xz;
    const float dist = sqrt(dot(dXZ, dXZ)
                          + uLodAltitudeBlend * uLodAltitudeBlend * uCameraPos.y * uCameraPos.y);
    for (int c = 0; c < 4; ++c) {
        if (uCascadeEnabled[c] == 0) {
            continue;
        }
        // NO fract() here: the textures use GL_REPEAT, and fract would make
        // the UV jump at every wrap line, exploding the screen derivatives
        // that automatic mip selection relies on (LOD would spike to the
        // coarsest mip on a 1-2px band — the visible "tile grid" seams).
        const vec2 uv = worldXZ / max(uCascadeLength[c], 1e-4);
        const vec4 d = texture(uDisplacementFoam, vec3(uv, float(c)));
        const vec2 s = texture(uSlopeData, vec3(uv, float(c))).rg;

        const float aDisp = 1.0 - smoothstep(uDispFadeStart[c], uDispFadeEnd[c], dist);
        const float aNorm = 1.0 - smoothstep(uNormalFadeStart[c], uNormalFadeEnd[c], dist);
        disp  += uCascadeWeight[c] * aDisp * d.xyz;
        slope += uSlopeWeight[c] * aNorm * s;
    }

    const vec2 advXZ = worldXZ - uFoamAdvection * disp.xz;
    for (int c = 0; c < 4; ++c) {
        if (uCascadeEnabled[c] == 0) {
            continue;
        }
        const vec2 uvF = advXZ / max(uCascadeLength[c], 1e-4);  // no fract (REPEAT + auto mip)
        const float f  = texture(uDisplacementFoam, vec3(uvF, float(c))).a;
        const float aDisp = 1.0 - smoothstep(uDispFadeStart[c], uDispFadeEnd[c], dist);
        foam += uFoamWeight[c] * aDisp * f;
    }
    foam = clamp(foam - uFoamBias, 0.0, 1.0);
    foam *= smoothstep(0.0, uFoamCrestGate * max(uSigmaTotal, 1e-4), disp.y);
    // R8: distance fade on true 3D eye distance (top-down stripe suppression).
    foam *= 1.0 - smoothstep(uFoamFadeStart, uFoamFadeEnd,
                             length(vec3(worldXZ.x, 0.0, worldXZ.y) - uCameraPos));
}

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
    // --- Per-pixel surface (plan section 36): slope normals + foam ---
    vec3 N;
    float rawFoam;
    if (uDebugWaves == 1) {
        vec2 grad;
        float h = debugWaveHeight(vWorldPos.xz, grad);
        N = normalize(vec3(-grad.x, 1.0, -grad.y));
        rawFoam = 0.0;
    } else {
        vec3 disp;
        vec2 slope;
        fftField(vWorldPos.xz, disp, slope, rawFoam);
        // N = normalize(-Sx, 1, -Sz); normalStrength applied once here.
        N = normalize(vec3(-slope.x, 1.0, -slope.y));
    }

    // R6: micro-scale fBm detail layer, added in slope space (N - grad*k)
    // BEFORE the uNormalStrength scale so the detail inherits it. True 3D
    // eye distance: fades out past uMicroFadeEnd and is skipped entirely
    // beyond it (cheap early-out; most of the screen is far away).
    vec2 microGrad = vec2(0.0);
    const float microDist = length(vWorldPos - uCameraPos);
    if (uMicroDetail == 1 && microDist <= uMicroFadeEnd) {
        microDetailNormal(vWorldPos.xz, uTime, microGrad);
        const float aMicro = 1.0 - smoothstep(uMicroFadeStart, uMicroFadeEnd, microDist);
        N = normalize(vec3(N.x - microGrad.x * aMicro * uMicroStrength,
                           N.y,
                           N.z - microGrad.y * aMicro * uMicroStrength));
    }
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
    const float foam = clamp(rawFoam * uFoamStrength, 0.0, 1.0);
    const float hdv = max(dot(H, V), 0.0);
    const float hdl = max(dot(H, L), 0.0);
    const float alpha = max(uRoughness, 0.01);
    const vec3 Nspec = normalize(vec3(N.x * uSpecNormalStrength, N.y,
                                      N.z * uSpecNormalStrength));
    const float ndhS = max(dot(Nspec, H), 0.0);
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
    float peakBack = pow(max(0.5 - 0.5 * dot(L, N), 0.0), 3.0);
    float k2 = uViewScatterStrength * ndv * ndv;
    float k3 = uLightScatterStrength * ndl;
    vec3 scatter = (k2 + k3) * uWaterScatterColor * uSunColor;

    // --- Backlight transmission (research P1): crest thin-water scatter ---
    const float backlightSoft = max(dot(L, -V), 0.0);
    const float peakSoft = pow(max(-dot(L, N), 0.0), 2.0);
    vec3 transmit = uSunColor * backlightSoft * peakSoft
                  * exp(-uAbsorption * 3.0) * uTransmissionStrength;
    scatter += transmit;

    // Plan: C_bubble = bubbleDensity * bubbleColor (no sun term).
    scatter += uBubbleDensity * uBubbleColor;

    // --- Foam blend (plan section 41) ---
    vec3 waterFinal = (1.0 - F) * scatter + specular + reflection;
    vec3 foamLit = uFoamColor * (0.35 + 0.65 * (0.5 + 0.5 * ndl));
    vec3 color = mix(waterFinal, foamLit, foam);

    // --- Distance fog / atmospheric perspective (research P0) ---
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
    } else if (uDebugMode == 7) {
        color = mix(vec3(0.2, 0.4, 1.0), vec3(1.0, 0.3, 0.2), vLodLevel / kMaxLodLevel);
    } else if (uDebugMode == 8) {
        color = vec3(microGrad.x, 0.0, microGrad.y) * 0.5 + vec3(0.5);
    }

    FragColor = vec4(color, 1.0);
}
