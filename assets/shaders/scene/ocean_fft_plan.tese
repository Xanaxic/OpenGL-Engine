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

in vec3 tcWorldPos[];

out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vTexCoord;

// Debug travelling sine wave on the XZ plane.
float debugWaveHeight(vec2 xz, out vec2 grad) {
    float phase = dot(uDebugDir, xz) * uDebugFreq + uTime * 2.0;
    float h = uDebugAmp * sin(phase);
    // d/dx = A * cos(phase) * dir.x * freq ; d/dz = A * cos(phase) * dir.y * freq
    float c = uDebugAmp * uDebugFreq * cos(phase);
    grad = c * uDebugDir;
    return h;
}

// FFT displacement map path (Phase 11b). Returns 3D displacement.
vec3 fftDisplacement(vec2 worldXZ) {
    // Phases 6-10 fill displacementFoam; wired up in Phase 11b.
    return vec3(0.0, 0.0, 0.0);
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
    } else {
        disp = fftDisplacement(pos.xz);
    }

    pos += disp;

    vWorldPos = pos;
    vNormal   = normalize(vec3(-grad.x, 1.0, -grad.y));
    vTexCoord = pos.xz;

    gl_Position = uProjection * uView * vec4(pos, 1.0);
}
