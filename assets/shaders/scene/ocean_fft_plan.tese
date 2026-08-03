#version 450 core

// Phase 11a - Tessellation evaluation shader (plan section 34).
//
// Bilinear interpolation of the 4 quad control points, then displacement.
// Displacement source is switchable:
//   uDebugWaves == 1  -> travelling sine wave (debug, Phase 11a)
//   uDebugWaves == 0  -> FFT displacement map (Phase 11b, wired later)
// The FFT path is intentionally left empty until phases 6-10 fill the
// displacement textures.

layout (quads, fractional_even_spacing, ccw) in;

uniform mat4 uView;
uniform mat4 uProjection;
uniform float uTime;

uniform int   uDebugWaves;   // 1 = debug sine, 0 = FFT displacement map
uniform float uDebugAmp;     // debug sine amplitude (world units)
uniform float uDebugFreq;    // debug sine frequency (rad/unit)
uniform vec2  uDebugDir;     // debug sine travel direction (unit length)

// Phase 8a/8c/8b: FFT field sampling (plan sections 31, 34, 36, 35, 30).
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
uniform vec3  uCameraPos;                   // camera position (distance fade)
// Phase 8b: per-cascade distance fades (plan section 35) and viewport height
// for the screen-texel mip selection (plan section 30).
uniform float uDispFadeStart[4];
uniform float uDispFadeEnd[4];
uniform float uNormalFadeStart[4];
uniform float uNormalFadeEnd[4];
uniform float uViewportHeight;              // pixels

const float kTexelCount = 1024.0;           // plan section 1: FFT_SIZE = 1024

in vec3 tcWorldPos[];

out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vTexCoord;
out float vFoam;   // Phase 10: accumulated foam (fragment blends it)

// Debug travelling sine wave on the XZ plane.
float debugWaveHeight(vec2 xz, out vec2 grad) {
    float phase = dot(uDebugDir, xz) * uDebugFreq + uTime * 2.0;
    float h = uDebugAmp * sin(phase);
    // d/dx = A * cos(phase) * dir.x * freq ; d/dz = A * cos(phase) * dir.y * freq
    float c = uDebugAmp * uDebugFreq * cos(phase);
    grad = c * uDebugDir;
    return h;
}

// Phase 8a/8c: FFT field sampling (plan sections 31, 34, 36). Samples all
// cascades and returns the accumulated 3D displacement AND the accumulated
// slope (Sx = dY/dX, Sz = dY/dZ). Displacement and slope MUST be fetched in
// the same loop with the exact same UV — otherwise the normal would not
// belong to the displaced point and the surface would tear.
//
// Each cascade is sampled with its OWN UV scale (uv = fract(worldXZ / L_c))
// — sharing one scale would tile the same wavelength band over every
// cascade (plan 31: "禁止所有级联使用相同 UV 比例"). textureLod is required:
// the tessellation evaluation stage has no reliable screen-space
// derivatives, so automatic mip selection (texture()) is undefined; lod 0
// for now, distance-based LOD lands in Phase 8b.
// The choppy lambda factor is already baked into Dx/Dz by the assemble pass;
// slopeData already carries the Phase-7 slope correction (plan 28).
//
// Phase 8b: per-cascade distance fade (plan section 35) and mip selection
// (plan section 30). The mip level keeps one texture texel near one screen
// pixel:
//   texelWorld = L_c / 1024                    (one texel in world units)
//   texelPx    = texelWorld * H / (2*d*tan(fov/2))   (texel on screen)
//   lod        = log2(1/texelPx)  for texelPx < 1, else 0
// tan(fov/2) comes from the projection matrix (uProjection[1][1] =
// 1/tan(fov/2)). Displacement and slope use the SAME lod because they are
// fetched in the same loop; both textures have a full mip chain (generated
// every frame by the pipeline).
float mipLod(float dist, float cascadeLength) {
    const float tanHalfFov = 1.0 / uProjection[1][1];
    const float texelWorld = cascadeLength / kTexelCount;
    const float texelPx = texelWorld * max(uViewportHeight, 1.0)
                        / (2.0 * max(dist, 1e-4) * max(tanHalfFov, 1e-4));
    return clamp(log2(1.0 / max(texelPx, 1e-6)), 0.0, 8.0);
}

void fftField(vec2 worldXZ, out vec3 disp, out vec2 slope, out float foam) {
    disp  = vec3(0.0);
    slope = vec2(0.0);
    foam  = 0.0;
    const float dist = length(worldXZ - uCameraPos.xz);
    for (int c = 0; c < 4; ++c) {
        if (uCascadeEnabled[c] == 0) {
            continue;
        }
        const vec2 uv = fract(worldXZ / max(uCascadeLength[c], 1e-4));
        const float lod = mipLod(dist, uCascadeLength[c]);
        const vec4 d = textureLod(uDisplacementFoam, vec3(uv, float(c)), lod);
        const vec2 s = textureLod(uSlopeData, vec3(uv, float(c)), lod).rg;

        // Distance fade (plan section 35): 1 inside, smoothstep to 0 outside.
        // Foam fades with the displacement so no white patches survive where
        // the waves themselves have faded out.
        const float aDisp = 1.0 - smoothstep(uDispFadeStart[c], uDispFadeEnd[c], dist);
        const float aNorm = 1.0 - smoothstep(uNormalFadeStart[c], uNormalFadeEnd[c], dist);
        disp  += uCascadeWeight[c] * aDisp * d.xyz;
        slope += uSlopeWeight[c] * aNorm * s;
    }

    // Phase 10 foam, ADVECTED: sample the foam field at the water-parcel
    // grid position (worldXZ - advection*disp.xz) so the foam rides the
    // waves instead of painting static, equally spaced bands on the fixed
    // grid (the "整齐划一" look). Short-wave foam then trails behind the
    // crests of the long waves it rides on.
    const vec2 advXZ = worldXZ - uFoamAdvection * disp.xz;
    for (int c = 0; c < 4; ++c) {
        if (uCascadeEnabled[c] == 0) {
            continue;
        }
        const vec2 uvF = fract(advXZ / max(uCascadeLength[c], 1e-4));
        const float f  = textureLod(uDisplacementFoam, vec3(uvF, float(c)),
                                    mipLod(dist, uCascadeLength[c])).a;
        const float aDisp = 1.0 - smoothstep(uDispFadeStart[c], uDispFadeEnd[c], dist);
        foam += uFoamWeight[c] * aDisp * f;
    }
    // Plan section 31: per-cascade foam offsets b_c — only a strong single
    // cascade contribution passes the bias, so foam forms clusters instead
    // of having a value everywhere.
    foam = clamp(foam - uFoamBias, 0.0, 1.0);
    // Total-height crest gate (self-audit P1-4): gate the final foam by the
    // TOTAL synthesized height disp.y, so whitecaps sit on the long-wave
    // crests instead of foaming in short-wave troughs (the old per-cascade
    // Dy gate let short-wave crests inside short-wave troughs foam).
    foam *= smoothstep(0.0, uFoamCrestGate * max(uSigmaTotal, 1e-4), disp.y);
}

void main() {
    float u = gl_TessCoord.x;
    float v = gl_TessCoord.y;

    // Control point ordering (matches index buffer):
    //   p0 = bottom-left   (u=0, v=0)
    //   p1 = bottom-right  (u=1, v=0)
    //   p2 = top-right     (u=1, v=1)
    //   p3 = top-left      (u=0, v=1)
    vec3 p0 = tcWorldPos[0];
    vec3 p1 = tcWorldPos[1];
    vec3 p2 = tcWorldPos[2];
    vec3 p3 = tcWorldPos[3];

    // Bilinear interpolation across the quad patch.
    vec3 pos = mix(mix(p0, p1, u), mix(p3, p2, u), v);

    vec3 disp = vec3(0.0);
    vec2 grad = vec2(0.0);

    if (uDebugWaves == 1) {
        float h = debugWaveHeight(pos.xz, grad);
        disp.y = h;
        pos += disp;
        vNormal = normalize(vec3(-grad.x, 1.0, -grad.y));
        vFoam = 0.0;
    } else {
        // Phase 8c: slope normal from the FFT slopeData (plan section 36):
        //   N = normalize(-Sx, 1, -Sz)
        // normalStrength is applied once in the fragment shader (shared
        // uniform), NOT here, to avoid double amplification.
        // Phase 10: foam accumulates the displacementFoam alpha channel.
        vec2 slope;
        float foam;
        fftField(pos.xz, disp, slope, foam);
        pos += disp;
        vNormal = normalize(vec3(-slope.x, 1.0, -slope.y));
        vFoam = foam;
    }

    vWorldPos = pos;
    vTexCoord = pos.xz;

    gl_Position = uProjection * uView * vec4(pos, 1.0);
}
