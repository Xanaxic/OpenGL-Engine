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
uniform float uFoamMipBias;           // Phase 2 P4: foam mip bias (~-1.0),
                                      // keeps sparse far-field foam from
                                      // averaging faint
// Phase 3 P5: aged-foam tint scale — fresh whitecap color x this = gray
// aged color (aged-foam albedo ~0.22 vs fresh ~0.5, spectrally flat).
uniform float uFoamOldColorScale;     // ~0.55
// Phase 3 P8: foam micro-normal grain (value noise, analytic gradient).
// 0 = off. Only affects the foam's own diffuse term — N, Fresnel,
// reflections and the sun glint stay untouched.
uniform float uFoamNormalStrength;    // ~0.25
uniform float uFoamNormalScale;       // ~3.0 (noise period ~0.33 m)
uniform float uFoamNormalFadeStart;   // ~20 m
uniform float uFoamNormalFadeEnd;     // ~80 m
// Banding fix A: world-space variation for the foam intensity modulation.
// Two aperiodic noise layers: layer 1 wavelength ~1.5x the C3 tile period
// (64 m -> ~96 m), layer 2 ~2x the C2 tile period (128 m -> 256 m, so
// adjacent C2 copies get ~180 deg phase shift = max strength difference).
uniform float uFoamVariationScale;      // layer 1 wavelength (~96 m)
uniform float uFoamVariationScale2;     // layer 2 wavelength (~256 m)
uniform float uFoamVariationStrength;   // +- amplitude (~0.25)
// Emergence modulation: breaks the "all crests foam in sync" breathing
// (foam generation is a deterministic function of the spectrum phases, so
// every location's crest foam appeared/disappeared at the same wave
// period). A world-space noise rolling with time gives each location an
// independent phase, so successive crests foam with varying strength.
uniform float uFoamEmergenceScale;      // spatial scale (~32 m)
uniform float uFoamEmergenceSpeed;      // noise drift (m/s, ~5)
uniform float uFoamEmergenceStrength;   // +- amplitude (~0.3)
uniform float uMaxEnvironmentMip;     // reflection LOD range

// Debug view selector (plan section 44): 0 = final, 1 = normal,
// 2 = fresnel, 3 = specular, 4 = scatter, 5 = env reflection, 6 = foam,
// 7 = LOD level (quadtree), 8 = foam aged share (Phase 3 P5).
uniform int uDebugMode;

// Per-pixel FFT field (moved from the TES).
uniform sampler2DArray uDisplacementFoam;   // layer c: (Dx, Dy, Dz, foam mirror)
uniform sampler2DArray uSlopeData;          // layer c: (Sx, Sz), corrected
uniform sampler2DArray uFoamData;           // layer c: advected foam field
uniform float uCascadeLength[4];            // L_c (m) per cascade
uniform float uCascadeWeight[4];            // displacement weights
uniform float uSlopeWeight[4];              // slope weights
uniform float uFoamWeight[4];               // foam weights (plan 29/31)
uniform float uFoamBias;                    // plan 31: foam offset b_c (~0.15)
uniform int   uCascadeEnabled[4];           // per-cascade switch
uniform float uDispFadeStart[4];
uniform float uDispFadeEnd[4];
uniform float uNormalFadeStart[4];
uniform float uNormalFadeEnd[4];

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

// Phase 3 P8: foam micro-normal grain / variation. Integer hash value
// noise with the ANALYTIC gradient (4 hashes per octave, no central-
// difference overhead; the smoothstep derivative du is exact). Defined
// BEFORE fftField, which uses it for the world-space foam variation
// (banding fix A). The noise is aperiodic in world space, so it breaks
// the GL_REPEAT tile repetition of the foam fields.
float foamHash(ivec2 p) {
    uint n = uint(p.x) * 374761393u + uint(p.y) * 668265263u;
    n = (n ^ (n >> 13)) * 1274126177u;
    return float((n ^ (n >> 16)) & 0xFFFFu) / 65535.0;
}
float foamNoiseGrad(vec2 p, out vec2 grad) {
    const vec2 i = floor(p);
    const vec2 f = p - i;
    const vec2 u = f * f * (3.0 - 2.0 * f);
    const vec2 du = 6.0 * f * (1.0 - f);
    const float h00 = foamHash(ivec2(i));
    const float h10 = foamHash(ivec2(i) + ivec2(1, 0));
    const float h01 = foamHash(ivec2(i) + ivec2(0, 1));
    const float h11 = foamHash(ivec2(i) + ivec2(1, 1));
    grad = vec2(mix(h10 - h00, h11 - h01, u.y) * du.x,
                mix(h01 - h00, h11 - h10, u.x) * du.y);
    return mix(mix(h00, h10, u.x), mix(h01, h11, u.x), u.y);
}

// Phase 8a/8c: FFT field sampling (plan sections 31, 34, 36, 35, 30), moved
// from the TES to per-pixel evaluation. texture() selects the mip level
// from screen derivatives automatically, which is more accurate here than
// the old distance-based textureLod. Displacement and slope are fetched in
// the same loop with the exact same UV so the normal belongs to the
// displaced point.
//
// Foam is advected IN THE FIELD (temporal semi-Lagrangian, assemble pass):
// the foam texture moves with the water parcels every frame, so the render
// samples it at the SAME undisplaced position as the displacement — no
// render-side re-offset and no render-side crest gate (the spawn gate in
// the assemble pass is the only one; a re-gate here defeated the temporal
// decay and made foam breathe with the long swell).
void fftField(vec2 worldXZ, out vec3 disp, out vec2 slope,
              out float foam, out float foamOld) {
    disp  = vec3(0.0);
    slope = vec2(0.0);
    foam  = 0.0;
    foamOld = 0.0;
    // R7: effective eye distance, VERBATIM the vertex-shader expression so
    // geometry density, texture mip and cascade fades stay consistent.
    const vec2 dXZ = worldXZ - uCameraPos.xz;
    const float dist = sqrt(dot(dXZ, dXZ)
                          + uLodAltitudeBlend * uLodAltitudeBlend * uCameraPos.y * uCameraPos.y);
    // Per-cascade synthesized horizontal displacement — the foam field of
    // cascade c lives in cascade c's REST grid, so the render must invert
    // the choppy map with cascade c's OWN displacement.
    vec2 dispCxz[4];
    for (int c = 0; c < 4; ++c) {
        if (uCascadeEnabled[c] == 0) {
            dispCxz[c] = vec2(0.0);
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
        const vec3 dC = uCascadeWeight[c] * aDisp * d.xyz;
        disp  += dC;
        dispCxz[c] = dC.xz;
        slope += uSlopeWeight[c] * aNorm * s;
    }

    for (int c = 0; c < 4; ++c) {
        if (uCascadeEnabled[c] == 0) {
            continue;
        }
        // Inverse choppy mapping: the water parcel now at worldXZ sits at
        // the rest position (worldXZ - disp_c) in cascade c's grid, and the
        // foam field is stored in the rest grid — sample it there so the
        // foam lands ON the crest instead of lagging a full displacement
        // behind it. No fract (REPEAT + auto mip).
        const vec2 uvF = (worldXZ - dispCxz[c]) / max(uCascadeLength[c], 1e-4);
        // Phase 2 P4: negative bias selects a finer-than-automatic mip so
        // the sparse far-field foam does not dilute to a faint average.
        // GLSL clamps negative LOD to level 0, so the near field is
        // unaffected.
        // Phase 3 P5: R = fresh foam, A = aged foam (same bilinear fetch).
        const vec2 fc = texture(uFoamData, vec3(uvF, float(c)), uFoamMipBias).ra;
        const float aDisp = 1.0 - smoothstep(uDispFadeStart[c], uDispFadeEnd[c], dist);
        foam    += uFoamWeight[c] * aDisp * fc.x;
        foamOld += uFoamWeight[c] * aDisp * fc.y;
    }
    // Banding fix A2: the foam fields tile at their cascade lengths (C3
    // 64 m, C2 128 m); two aperiodic world-space hash noise layers modulate
    // the foam intensity so adjacent tile copies differ in strength and the
    // eye cannot lock the repetition (perception research: discrete
    // high-contrast blobs are locked in ~3x3 repeats). Layer 1 (96 m)
    // covers the C3 period, layer 2 (256 m, 180 deg phase across a C2
    // copy) covers the C2 period; 60/40 mix.
    // Emergence modulation (same spot): a world-space noise drifting with
    // time (~5 m/s, 32 m scale -> ~6 s fluctuation per location) gives each
    // location an independent phase, so successive wave crests foam with
    // varying strength instead of all breathing in sync at the wave period.
    // Both factors apply to both channels (aged ratio unaffected), before
    // the bias clamp so the modulation is not truncated. Uses uTime (the
    // scaled scene time), so pausing freezes the emergence like the waves.
    vec2 vg1, vg2, eg;
    const float n1 = foamNoiseGrad(worldXZ / uFoamVariationScale, vg1);
    const float n2 = foamNoiseGrad(worldXZ / uFoamVariationScale2 + 37.7, vg2);
    const float noiseMix = 0.6 * n1 + 0.4 * n2;
    const float emergence = 1.0 + uFoamEmergenceStrength
        * (2.0 * foamNoiseGrad(worldXZ / uFoamEmergenceScale
                               + vec2(uTime * uFoamEmergenceSpeed), eg) - 1.0);
    const float variation = (1.0 + uFoamVariationStrength * (2.0 * noiseMix - 1.0))
                          * emergence;
    foam *= variation;
    foamOld *= variation;
    // Total coverage keeps the old semantics (foamStrength / glint / mip
    // bias chain unchanged); the aged share is computed from the raw
    // (pre-bias) pair for the color grading.
    foam = clamp(foam - uFoamBias, 0.0, 1.0);
    foamOld = clamp(foamOld - uFoamBias, 0.0, 1.0);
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
    float rawFoamOld;   // Phase 3 P5: aged channel, for the color grading
    if (uDebugWaves == 1) {
        vec2 grad;
        float h = debugWaveHeight(vWorldPos.xz, grad);
        N = normalize(vec3(-grad.x, 1.0, -grad.y));
        rawFoam = 0.0;
        rawFoamOld = 0.0;
    } else {
        vec3 disp;
        vec2 slope;
        fftField(vWorldPos.xz, disp, slope, rawFoam, rawFoamOld);
        // N = normalize(-Sx, 1, -Sz); normalStrength applied once here.
        N = normalize(vec3(-slope.x, 1.0, -slope.y));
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
    // Phase 2 P3: foam adds roughness to BOTH the sun-glint NDF and the
    // environment reflection LOD (Sea of Thieves-style: foam surfaces are
    // diffuse, the glint broadens and the sky blurs over whitecaps).
    const float alphaFoam = max(uRoughness + foam * uFoamRoughnessAdd, 0.01);
    const vec3 Nspec = normalize(vec3(N.x * uSpecNormalStrength, N.y,
                                      N.z * uSpecNormalStrength));
    const float ndhS = max(dot(Nspec, H), 0.0);
    const float alphaSun = 0.015 + foam * (0.3 + uFoamRoughnessAdd);
    const float Ds = beckmannD(ndhS, alphaSun);
    const float Gs = 1.0 / (1.0 + smithLambda(hdv, alphaSun)
                                + smithLambda(hdl, alphaSun));
    const float denom = max(4.0 * ndv * ndl, 1e-4);
    vec3 specular = vec3(F, F, F) * Ds * Gs / denom * uSunColor;
    const float glint = smoothstep(0.999, 1.0, ndhS * ndhS);
    specular *= (0.35 + 0.65 * glint);

    // --- Environment reflection (plan section 39) ---
    vec3 R = reflect(-V, N);
    float lod = alphaFoam * uMaxEnvironmentMip;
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
    // Phase 3 P5: the aged share drives the fresh-bright -> aged-gray mix
    // (fresh albedo ~0.5 vs aged ~0.22, both spectrally flat -> a gray tint
    // derived by scaling the fresh color rather than a separate rgb).
    const float agedRatio = rawFoamOld / max(rawFoam, 1e-4);
    // Phase 3 P8: foam micro-normal grain — value noise, 2 octaves with
    // analytic gradients, gated by foam and faded over 20-80 m (program
    // noise shimmers far away). Only perturbs the foam's OWN diffuse term:
    // N, Fresnel, reflections and the sun glint stay untouched. Division
    // of labor with P3: P3 roughness = macro "foam is diffuse" (broadened
    // glint + blurred sky LOD), P8 grain = micro luminance variation.
    const float distF = length(vWorldPos.xz - uCameraPos.xz);
    const float nearMask = 1.0 - smoothstep(uFoamNormalFadeStart, uFoamNormalFadeEnd, distF);
    vec2 g1, g2;
    const vec2 rot = vec2(-0.8372, 0.5472);   // cos/sin of ~147 deg, breaks axial lattice
    foamNoiseGrad(vWorldPos.xz * uFoamNormalScale, g1);
    foamNoiseGrad(vec2(dot(rot, vWorldPos.xz) * 2.1,
                       dot(vec2(rot.y, -rot.x), vWorldPos.xz) * 2.1), g2);
    const vec2 grain = (g1 * 0.55 + g2 * 0.45) * (foam * uFoamNormalStrength * nearMask);
    const vec3 Nfoam = normalize(vec3(N.x + grain.x, N.y, N.z + grain.y));
    const float ndlF = max(dot(Nfoam, L), 0.0);
    vec3 foamLit = mix(uFoamColor, uFoamColor * uFoamOldColorScale, agedRatio)
                 * (0.35 + 0.65 * (0.5 + 0.5 * ndlF));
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
        // Phase 3 P5: aged share of the foam — steady state should read
        // ~1/3 (gray); >50% means the aging balance is off (gray ocean).
        color = vec3(agedRatio);
    }

    FragColor = vec4(color, 1.0);
}
