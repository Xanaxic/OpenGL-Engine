#version 410 core

// ---------------------------------------------------------------------------
// Fake water — Acerola "How Games Fake Water" (strictly following the video).
//
// Single fractional-Brownian-motion loop (the video's core):
//   - every octave is an exponential wave  h = e^(k*sin)  (sharp peaks)
//   - each octave gets a NEW random direction
//   - per octave: freq *= 1.18, amp *= 0.82 (video's exact numbers)
//   - every layer is domain-warped by the accumulated gradient
//
// Normals are analytic derivatives (chain rule), exact and cheap.
// ---------------------------------------------------------------------------

layout (location = 0) in vec2 aPos;

uniform mat4 uView;
uniform mat4 uProjection;
uniform float uTime;

// Sharpness k of the exponential wave (video step 2):
//   h = A * e^(k*sin(phase)) - A*e^-k
//   k = 0 -> pure sine; larger k -> sharper peaks / wider troughs.
uniform float uWaveSharpness;

// --- fBm (fractional Brownian motion) octaves (video step 3) ---
uniform int   uFbmOctaves;     // number of octaves (video: until amp ~ 0)
uniform float uFbmAmplitude;   // amplitude of the first (largest) octave
uniform float uFbmFrequency;   // frequency of the first (largest) octave
uniform float uFbmFreqScale;   // freq multiplier per octave (video: 1.18)
uniform float uFbmAmpScale;    // amp multiplier per octave (video: 0.82)
uniform float uFbmSpeed;       // phase speed of the waves
uniform float uFbmDirection;   // seed for the per-octave random directions

// --- Domain warping (video step 4) ---
// Each octave samples at a position pushed by the accumulated gradient, so
// waves "push each other around" and the surface never looks striped.
uniform float uWarpStrength;

out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vTexCoord;

// New random direction per octave (video: "a new random direction").
vec2 hashDir(float i) {
    float h = fract(sin(i * 127.1 + uFbmDirection * 311.7) * 43758.5453);
    float a = h * 6.2831853;
    return vec2(cos(a), sin(a));
}

// Modified Bessel I0(x) — the mean of e^(x*sin) over one period.
// Subtracting I0(k) centers the exponential wave so it has BOTH peaks and
// troughs (symmetric), instead of only upward spikes.
float besselI0(float x) {
    float x2 = 0.25 * x * x;
    float sum = 1.0;
    float term = 1.0;
    for (int n = 1; n < 10; ++n) {
        term *= x2 / (float(n) * float(n));
        sum += term;
    }
    return sum;
}

float waveField(vec2 xz, out vec2 grad) {
    float h = 0.0;
    grad = vec2(0.0);
    vec2 p = xz;

    // fBm (video step 3), adapted to OUR world scale. The video starts at
    // freq=1 on its own small grid; our grid is 512 units with 384 cells
    // (vertex spacing ~1.33, Nyquist ~2.36 rad/unit). So we start lower and
    // cap the top octave below Nyquist to avoid aliasing:
    //   freq0 = 0.10 (wavelength ~63 units), scale 1.18, 16 octaves
    //   -> top 0.10*1.18^16 ≈ 1.18 rad/unit (wavelength 5.3 units), safe.
    float amp  = uFbmAmplitude;
    float freq = uFbmFrequency;
    float k    = uWaveSharpness;
    float i0   = besselI0(k);   // correct centering constant for this k

    for (int i = 0; i < 32; ++i) {
        if (i >= uFbmOctaves) {
            break;
        }
        vec2 dir = hashDir(float(i));          // new random direction
        vec2 sp  = p + grad * uWarpStrength;   // domain warp
        float phase = dot(dir, sp) * freq + uTime * uFbmSpeed;

        // Exponential wave, centered by its true mean I0(k):
        //   peak: e^(+k) - I0(k)  (> 0)
        //   trough: e^(-k) - I0(k) (< 0)
        float e = exp(k * sin(phase));
        h    += amp * (e - i0);
        grad += amp * k * freq * cos(phase) * e * dir;     // chain rule

        freq *= uFbmFreqScale;   // 1.18
        amp  *= uFbmAmpScale;    // 0.82
    }

    return h;
}

void main() {
    vec3 pos = vec3(aPos.x, 0.0, aPos.y);

    vec2 grad;
    pos.y = waveField(pos.xz, grad);

    vWorldPos = pos;
    vNormal   = normalize(vec3(-grad.x, 1.0, -grad.y));
    vTexCoord = pos.xz;

    gl_Position = uProjection * uView * vec4(pos, 1.0);
}
