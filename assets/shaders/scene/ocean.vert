#version 410 core

layout (location = 0) in vec2 aPos;

uniform mat4 uView;
uniform mat4 uProjection;
uniform float uTime;

// Wave: f(x, t) = alpha * sin(x * omega + t * phi)
uniform float uWaveAmplitude;
uniform float uWaveOmega;
uniform float uWavePhi;

out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vTexCoord;

// Single sine wave: f(x, t) = alpha * sin(x * omega + t * phi)
// We displace along Y based on XZ plane coordinate.
float waveHeight(vec2 xz) {
    float phi = xz.x * uWaveOmega + uTime * uWavePhi;
    return uWaveAmplitude * sin(phi);
}

// Normal from heightfield gradient: N = normalize(-dh/dx, 1, -dh/dz)
// For h(x,z) = A * sin(x * w + t * p), dh/dx = A * w * cos(x * w + t * p), dh/dz = 0
vec3 waveNormal(vec2 xz) {
    float phi = xz.x * uWaveOmega + uTime * uWavePhi;
    float dh_dx = uWaveAmplitude * uWaveOmega * cos(phi);
    return normalize(vec3(-dh_dx, 1.0, 0.0));
}

void main() {
    vec3 pos = vec3(aPos.x, waveHeight(aPos), aPos.y);

    vWorldPos = pos;
    vNormal   = waveNormal(aPos);
    vTexCoord = aPos;

    gl_Position = uProjection * uView * vec4(pos, 1.0);
}
