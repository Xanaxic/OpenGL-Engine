#version 450 core

// Quadtree LOD ocean vertex shader.
//
// One static tile grid (17x17 or 33x33 vertices) is drawn instanced; each
// instance is one quadtree tile in FIXED world coordinates (no camera-
// following origin — the mesh never moves, only the LOD selection follows
// the camera). The vertex shader maps the local grid position to world
// space, applies CDLOD-style edge morphing (samples near the outer edge on
// the coarser grid so neighbouring LODs join seamlessly), and displaces
// with the FFT map using a screen-texel mip level (textureLod, since the
// vertex stage has no reliable screen derivatives).

layout(location = 0) in vec2 aPos;            // local grid position [0..cells]^2
layout(location = 1) in vec2 aTileOrigin;     // tile lower-left corner (world)
layout(location = 2) in vec2 aTileSizeLevel;  // (tile size, LOD level)
layout(location = 3) in vec2 aTileEdgeMaskX;  // (-X, +X) edges face coarser neighbour
layout(location = 4) in vec2 aTileEdgeMaskZ;  // (-Z, +Z) edges face coarser neighbour

uniform mat4 uView;
uniform mat4 uProjection;
uniform vec3 uCameraPos;

// Phase 8a/8c: FFT displacement sampling (see ocean_fft_plan.tese for the
// original tessellation-evaluation version of this logic).
uniform sampler2DArray uDisplacementFoam;   // layer c: (Dx, Dy, Dz, foam)
uniform float uCascadeLength[4];            // L_c (m) per cascade
uniform float uCascadeWeight[4];            // displacement weights
uniform float uDispFadeStart[4];
uniform float uDispFadeEnd[4];
uniform int   uCascadeEnabled[4];           // per-cascade switch
uniform float uViewportHeight;              // pixels (screen-texel mip)

// Quadtree LOD knobs.
uniform float uLodGridCells;    // 16 or 32 (cells per tile edge)
uniform int   uLodMorphEnabled; // CDLOD edge morph on/off
uniform float uLodMorphRange;   // morph band width in tile-edge multiples
// R7: altitude-aware distance metric, alpha in [0,1]: distEff^2 = d^2 +
// (alpha * camHeight)^2. Must match the CPU visit()/tileLevelAt() predicate
// and the fragment shader's fftField() distance.
uniform float uLodAltitudeBlend;

// Debug wave.
uniform int   uDebugWaves;      // 1 = debug sine, 0 = FFT displacement map
uniform float uDebugAmp;
uniform float uDebugFreq;
uniform vec2  uDebugDir;
uniform float uTime;

// --- Gerstner skeleton swells (real-ocean swell layer, 4 waves) ---
// MUST stay bit-identical with ocean_fft_plan.frag.
uniform float uGerstnerScale;   // 0..3, overall layer multiplier
uniform int   uGerstnerEnabled; // 0 = off (debug sine mode stays pure)
// Distance fade: without it the far field (past the FFT C1 fade) degenerates
// into a few giant sine trains — the "rows" look at huge scale.
uniform float uGerstnerFadeStart;   // 4000
uniform float uGerstnerFadeEnd;     // 8000

// Giant swell base: two kilometre-scale waves (4000/2500 m, non-integer ratio
// -> combined period ~20000 m, spanning the whole world without tiling) sit
// UNDER everything — the sea surface is part of their slope. The wave-train
// rows (1300/800/300 m, all along the wind 0/8 deg) ride on top and read as
// parallel crest lines from a 45-degree aerial view; the shorter waves cross
// them for texture. Steepness of the existing waves is rescaled by 8/6 so
// their Q*A*k (steep/N) is unchanged after adding the two base waves.
const int   kGerstnerCount = 8;
const float kGerstnerLambda[kGerstnerCount] = float[8](1500.0, 900.0, 1300.0, 800.0, 300.0, 180.0, 110.0, 60.0);
const float kGerstnerAmp[kGerstnerCount]    = float[8](100.0,   70.0,    7.0,   5.5,   6.0,   4.5,   3.0,   2.0);
const float kGerstnerSteep[kGerstnerCount]  = float[8](  0.20,   0.25,   0.40,  0.47,  2.8,   3.4,   4.2,   3.0); // Q*A*k = steep/N
const float kGerstnerOmega[kGerstnerCount]  = float[8](0.2027, 0.2617, 0.2178, 0.2776, 0.4532, 0.5852, 0.7485, 1.0135); // sqrt(9.81*2pi/lambda)
const vec2  kGerstnerDir[kGerstnerCount]    = vec2[8](vec2(1.0000, 0.0000), vec2(0.9903, 0.1392),
                                                      vec2(1.0000, 0.0000), vec2(0.9962, 0.0872),
                                                      vec2(1.0000, 0.0000), vec2(0.9659, 0.2588),
                                                      vec2(0.5736, 0.8192), vec2(0.7071, -0.7071));
const float kGerstnerPhase0[kGerstnerCount] = float[8](2.2, 5.1, 0.4, 3.1, 0.0, 0.7, 1.4, 2.6);

// Trochoid sign convention matches the FFT choppy layer (packdisplace.comp):
//   h = A*sin(phase), disp.xz = +Q*A*dir*cos(phase)
// horizontal displacement LEADS height by 90 deg -> crests compress
// (d(x+disp)/dx = 1 - Q*A*k*sin < 1 at the crest). The MINUS variant would
// flatten crests and sharpen troughs (the old bug documented there).
void gerstner(vec2 xz, float time, out vec3 disp, out vec2 slope) {
    disp  = vec3(0.0);
    slope = vec2(0.0);
    if (uGerstnerEnabled == 0) {
        return;
    }
    for (int i = 0; i < kGerstnerCount; ++i) {
        const float k = 6.2831853 / kGerstnerLambda[i];
        const float phase = k * dot(kGerstnerDir[i], xz)
                          - kGerstnerOmega[i] * time + kGerstnerPhase0[i];
        const float c = cos(phase);
        const float qa = kGerstnerSteep[i] / (k * float(kGerstnerCount)); // Q*A = steepness/(k*N)
        const float amp = kGerstnerAmp[i];
        disp.x  += qa * kGerstnerDir[i].x * c;
        disp.z  += qa * kGerstnerDir[i].y * c;
        disp.y  += amp * sin(phase);
        slope.x += amp * k * kGerstnerDir[i].x * c;   // dY/dX
        slope.y += amp * k * kGerstnerDir[i].y * c;   // dY/dZ
    }
    const float fade = 1.0 - smoothstep(uGerstnerFadeStart, uGerstnerFadeEnd,
                                        length(xz - uCameraPos.xz));
    disp  *= uGerstnerScale * fade;   // geometry AND slope must scale together
    slope *= uGerstnerScale * fade;
}

out vec3 vWorldPos;
flat out float vLodLevel;

const float kTexelCount = 1024.0;   // FFT_SIZE = 1024

// One texture texel near one screen pixel:
//   texelWorld = L_c / 1024, texelPx = texelWorld * H / (2*d*tan(fov/2))
//   lod = log2(1/texelPx) for texelPx < 1, else 0
// tan(fov/2) = 1 / uProjection[1][1].
float mipLod(float dist, float cascadeLength) {
    const float tanHalfFov = 1.0 / uProjection[1][1];
    const float texelWorld = cascadeLength / kTexelCount;
    const float texelPx = texelWorld * max(uViewportHeight, 1.0)
                        / (2.0 * max(dist, 1e-4) * max(tanHalfFov, 1e-4));
    return clamp(log2(1.0 / max(texelPx, 1e-6)), 0.0, 8.0);
}

// Accumulated 3D displacement over the cascades, each sampled with its own
// UV scale (uv = fract(worldXZ / L_c)) and a per-cascade distance fade.
// R7: distance is the effective eye distance distEff = sqrt(d^2 +
// (alpha*h)^2) — a high camera then stops over-sampling the mip chain and
// fading cascades too early near the ground below it.
vec3 sampleDisplacement(vec2 worldXZ) {
    vec3 disp = vec3(0.0);
    const vec2 dXZ = worldXZ - uCameraPos.xz;
    const float dist = sqrt(dot(dXZ, dXZ)
                          + uLodAltitudeBlend * uLodAltitudeBlend * uCameraPos.y * uCameraPos.y);
    for (int c = 0; c < 4; ++c) {
        if (uCascadeEnabled[c] == 0) {
            continue;
        }
        // No fract(): the textures use GL_REPEAT, so wrapping is handled by
        // the hardware and textureLod's explicit LOD is unaffected either way.
        const vec2 uv = worldXZ / max(uCascadeLength[c], 1e-4);
        const vec4 d = textureLod(uDisplacementFoam, vec3(uv, float(c)),
                                  mipLod(dist, uCascadeLength[c]));
        const float aDisp = 1.0 - smoothstep(uDispFadeStart[c], uDispFadeEnd[c], dist);
        disp += uCascadeWeight[c] * aDisp * d.xyz;
    }
    // Gerstner skeleton swells on top of the FFT field (SoT-style big waves).
    // Pure function of (worldXZ, uTime): no texture, no mip, no LOD seams —
    // evaluated at the morphed position so shared LOD boundaries coincide
    // bit-exactly. The frag shader applies the identical function.
    vec3 gDisp; vec2 gSlope;
    gerstner(worldXZ, uTime, gDisp, gSlope);
    disp += gDisp;
    return disp;
}

// Debug travelling sine wave on the XZ plane.
float debugWaveHeight(vec2 xz) {
    const float phase = dot(uDebugDir, xz) * uDebugFreq + uTime * 2.0;
    return uDebugAmp * sin(phase);
}

void main() {
    const float size    = aTileSizeLevel.x;
    const float spacing = size / uLodGridCells;
    vec2 worldXZ = aTileOrigin + aPos * spacing;

    // CDLOD edge morph: ONLY the edges that face a coarser neighbour
    // (marked per-instance by the CPU, aTileEdgeMask*) morph. The vertex
    // GEOMETRY snaps toward the coarser grid (2x spacing, anchored at the
    // world origin) and the displacement is then sampled at the morphed
    // position — so shared-boundary vertices coincide bit-exactly with the
    // coarse tile's vertices and no crack OR seam line appears. Same-level
    // shared edges have mask 0 on both sides and stay seamless on the fine
    // grid. The band fades toward the tile interior; the edge itself gets
    // morph = 1.
    float morph = 0.0;
    if (uLodMorphEnabled == 1) {
        const vec2 uv = aPos / uLodGridCells;
        const float mw = uLodMorphRange;
        morph = max(morph, aTileEdgeMaskX.x * smoothstep(1.0 - mw, 1.0, 1.0 - uv.x));  // -X
        morph = max(morph, aTileEdgeMaskX.y * smoothstep(1.0 - mw, 1.0, uv.x));        // +X
        morph = max(morph, aTileEdgeMaskZ.x * smoothstep(1.0 - mw, 1.0, 1.0 - uv.y));  // -Z
        morph = max(morph, aTileEdgeMaskZ.y * smoothstep(1.0 - mw, 1.0, uv.y));        // +Z
    }
    if (morph > 0.0) {
        const vec2 coarseSpacing = vec2(2.0 * spacing);
        const vec2 snappedXZ = floor(worldXZ / coarseSpacing + 0.5) * coarseSpacing;
        worldXZ = mix(worldXZ, snappedXZ, morph);
    }

    vec3 disp = vec3(0.0);
    if (uDebugWaves == 1) {
        disp.y = debugWaveHeight(worldXZ);
    } else {
        disp = sampleDisplacement(worldXZ);
    }

    const vec3 worldPos = vec3(worldXZ.x + disp.x, disp.y, worldXZ.y + disp.z);
    vWorldPos = worldPos;
    vLodLevel = aTileSizeLevel.y;
    gl_Position = uProjection * uView * vec4(worldPos, 1.0);
}
