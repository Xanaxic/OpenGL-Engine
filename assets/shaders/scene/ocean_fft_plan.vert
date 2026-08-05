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
uniform float uDisplacementScale;           // render-time height scale (wave scale)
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

out vec3 vWorldPos;
// Exact morphed material/rest coordinate used to sample every FFT field in
// the fragment shader. Passing it explicitly avoids trying to invert four
// different choppy-displacement maps from the final displaced position.
out vec2 vRestXZ;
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
    // Wave Scale: render-time displacement scaling (Dx/Dy/Dz together), so
    // the geometry amplitude follows the slider without rebuilding the
    // spectrum (which previously over-amplified slope + foam too).
    return disp * uDisplacementScale;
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
    vRestXZ = worldXZ;
    vLodLevel = aTileSizeLevel.y;
    gl_Position = uProjection * uView * vec4(worldPos, 1.0);
}
