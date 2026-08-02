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

out vec4 FragColor;

uniform vec3 uSunDirection;
uniform vec3 uSunColor;
uniform vec3 uCameraPos;
uniform samplerCube uEnvironment;

// Render params (plan section 42).
uniform float uNormalStrength;        // 1.0
uniform float uRoughness;             // 0.2
uniform float uEnvironmentStrength;   // 1.0
uniform float uWavePeakStrength;      // 1.0
uniform float uViewScatterStrength;   // 1.0
uniform float uLightScatterStrength;  // 1.0
uniform float uBubbleDensity;         // 0.0
uniform vec3  uBubbleColor;           // (0.8, 0.9, 1.0)
uniform vec3  uWaterScatterColor;     // (0.02, 0.35, 0.45)
uniform float uFoamStrength;          // 0.0 until Phase 10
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

    // --- Beckmann + Smith specular (plan section 38) ---
    // Plan: a = (H.S) / (alpha * sqrt(1-(H.S)^2)), S is V or L.
    float hdv = max(dot(H, V), 0.0);
    float hdl = max(dot(H, L), 0.0);
    float alpha = max(uRoughness, 0.01);
    float D  = beckmannD(ndh, alpha);
    float G  = 1.0 / (1.0 + smithLambda(hdv, alpha) + smithLambda(hdl, alpha));
    float denom = max(4.0 * ndv * ndl, 1e-4);
    vec3 specular = vec3(F, F, F) * D * G / denom * uSunColor;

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
    float k1 = uWavePeakStrength * hPeak * backlight * peakBack;
    float k2 = uViewScatterStrength * ndv * ndv;
    float k3 = uLightScatterStrength * ndl;
    vec3 scatter = (k1 + k2 + k3) * uWaterScatterColor * uSunColor;
    // Plan: C_bubble = bubbleDensity * bubbleColor (no sun term).
    scatter += uBubbleDensity * uBubbleColor;

    // --- Foam blend (plan section 41): foam raises roughness ---
    float foam = clamp(uFoamStrength, 0.0, 1.0);
    float alphaEff = alpha + foam * uFoamRoughnessAdd;
    float Deff = beckmannD(ndh, alphaEff);
    float Geff = 1.0 / (1.0 + smithLambda(hdv, alphaEff) + smithLambda(hdl, alphaEff));
    vec3 specEff = vec3(F, F, F) * Deff * Geff / denom * uSunColor;

    // Plan: C_waterFinal = (1 - F) * C_scatter + C_specular + C_reflection,
    // where F is the Fresnel term (section 37), NOT the foam value.
    vec3 waterFinal = (1.0 - F) * scatter + specEff + reflection;
    vec3 color = mix(waterFinal, uFoamColor, foam);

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
