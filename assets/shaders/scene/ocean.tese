#version 410 core

// ---------------------------------------------------------------------------
// Fake water — Sum of Sines (GPU Gems ch.1 / Acerola "How Games Fake Water").
//
// The height field is a sum of travelling sine waves, each with its own
// amplitude, frequency, speed and travel direction. Normals are computed
// analytically from the partial derivatives of the height function
// (d(sin)/dx = cos), which is exact and cheaper than central differences.
// ---------------------------------------------------------------------------

layout (quads, fractional_even_spacing, ccw) in;

uniform mat4 uView;
uniform mat4 uProjection;
uniform float uTime;

// One wave per element: x=amplitude, y=frequency (rad/unit), z=speed (rad/s),
// w=direction angle (rad). Up to 8 waves.
#define MAX_WAVES 8
uniform int   uWaveCount;
uniform vec4  uWaves[MAX_WAVES];

in vec3 tcWorldPos[];

out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vTexCoord;

// Height at XZ and its analytic gradient (dH/dx, dH/dz).
float waveHeight(vec2 xz, out vec2 grad) {
    float h = 0.0;
    grad = vec2(0.0);
    for (int i = 0; i < MAX_WAVES; ++i) {
        if (i >= uWaveCount) {
            break;
        }
        vec4 w = uWaves[i];
        vec2 dir = vec2(cos(w.w), sin(w.w));
        float phase = dot(dir, xz) * w.y + uTime * w.z;
        h += w.x * sin(phase);
        // d/dx of A*sin(phase) = A*cos(phase)*dir.x*w.y
        float c = w.x * w.y * cos(phase);
        grad += c * dir;
    }
    return h;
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

    // Bilinear interpolation across the quad patch (XZ plane, Y=0).
    vec3 pos = mix(mix(p0, p1, u), mix(p3, p2, u), v);

    // Sum of sines displacement (vertical only for now; horizontal choppiness
    // comes later with domain warping).
    vec2 grad;
    pos.y = waveHeight(pos.xz, grad);

    vWorldPos = pos;
    vNormal   = normalize(vec3(-grad.x, 1.0, -grad.y));
    vTexCoord = pos.xz;

    gl_Position = uProjection * uView * vec4(pos, 1.0);
}
