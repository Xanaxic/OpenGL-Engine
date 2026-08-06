#version 460 core

// ---------------------------------------------------------------------------
// Whitewater F2 - Particle render (instanced quad billboard).
//
// Each instance is one particle: the instance id indexes the alive list,
// which holds the particle's slot in the pool (Particle = 4x vec4 std430,
// 64 bytes, must match the C++ mirror exactly). The quad corners are
// expanded along the camera right/up vectors (billboard), rotated by
// sizeRotationType.y.
//
// Draw modes:
//   * uDrawLines = 1: GL_LINES from position -> position + velocity*scale.
//   * uCurlLines = 1: GL_LINES along the world-space curl noise field
//     sampled at position*noiseFrequency + windVec*time*noiseSpeed.
//   * uShowImpacts = 1: instanced quads indexed directly into the impact
//     event buffer (its own indirect command); colored by impact energy
//     when uImpactEnergyColor = 1, else white.
//
// Coloring (uColorMode): 0 = per-type (debug type colors when
// uDebugTypeColor = 1, physical tint otherwise), 1 = inversion residual
// heatmap on auxiliary.x * uResidualScale, 2 = LOD class (near/mid/far).
// ---------------------------------------------------------------------------

struct Particle {
    vec4  positionLife;     // xyz = world position, w = remaining life (s)
    vec4  velocityMaxLife;  // xyz = world velocity (m/s), w = initial life (s)
    vec4  sizeRotationType; // x = half-size (m), y = rotation, z = type, w = seed
    vec4  auxiliary;        // x = inversion residual, y = per-type state
};

struct ImpactEvent {
    vec4  positionEnergy;   // xyz = world position, w = impact energy
    vec4  velocityType;     // xyz = velocity, w = type
};

layout(std430, binding = 0) readonly buffer Particles { Particle particles[]; };
layout(std430, binding = 1) readonly buffer AliveList  { uint aliveIds[]; };
layout(std430, binding = 5) readonly buffer ImpactBuf  { ImpactEvent events[]; };

uniform mat4  uViewProj;
uniform vec3  uCameraRight;
uniform vec3  uCameraUp;
uniform vec3  uCameraPos;
uniform float uTime;
uniform int   uDrawLines;       // 1 = velocity lines instead of quads
uniform int   uCurlLines;       // 1 = curl-noise lines instead of quads
uniform float uLineScale;       // seconds of velocity (or noise units) to draw
uniform int   uDebugTypeColor;  // 1 = per-type debug colors (type mode)
uniform int   uColorMode;       // 0=type 1=inversion residual 2=LOD class
uniform float uResidualScale;   // residual heatmap gain
uniform int   uShowImpacts;     // 1 = impact point quads (own indirect command)
uniform int   uImpactEnergyColor; // 1 = heatmap by impact energy, 0 = white
uniform float uLodNear;
uniform float uLodMid;
uniform float uNoiseFrequency;
uniform float uNoiseSpeed;
uniform float uWindSpeed;
uniform float uWindDirection;

// Quad corners (2 triangles, 6 vertices).
const vec2 kCorners[6] = vec2[](
    vec2(-1.0, -1.0), vec2( 1.0, -1.0), vec2( 1.0,  1.0),
    vec2(-1.0, -1.0), vec2( 1.0,  1.0), vec2(-1.0,  1.0)
);

out vec3  vColor;
out float vSize;
out vec2  vUV;
out float vType;   // 0=spray 1=spume 2=mist; <0 = line/impact vertex
out float vAge;    // normalized age 0..1 (1 - life/maxLife)

// ---------------------------------------------------------------------------
// World-space stable hash-gradient value noise (curl noise field).
// ---------------------------------------------------------------------------
float wwHash(vec3 p) {
    p = fract(p * 0.31830988618379 + vec3(0.1, 0.2, 0.3));
    p *= 17.0;
    return fract(p.x * p.y * p.z * (p.x + p.y + p.z));
}

float wwNoise(vec3 p) {
    const vec3 i = floor(p);
    const vec3 f = fract(p);
    const vec3 u = f * f * (3.0 - 2.0 * f);
    return mix(
        mix(mix(wwHash(i),                    wwHash(i + vec3(1.0, 0.0, 0.0)), u.x),
            mix(wwHash(i + vec3(0.0, 1.0, 0.0)), wwHash(i + vec3(1.0, 1.0, 0.0)), u.x), u.y),
        mix(mix(wwHash(i + vec3(0.0, 0.0, 1.0)), wwHash(i + vec3(1.0, 0.0, 1.0)), u.x),
            mix(wwHash(i + vec3(0.0, 1.0, 1.0)), wwHash(i + vec3(1.0, 1.0, 1.0)), u.x), u.y),
        u.z);
}

// Curl of a pseudo-potential field via central differences of wwNoise. The
// resulting 3D flow is divergence-free-ish and stable in world space (the
// hash depends only on the lattice point).
vec3 curlNoise(vec3 p) {
    const float e = 0.1;
    const float n1 = wwNoise(p + vec3(0.0,  e, 0.0));
    const float n2 = wwNoise(p - vec3(0.0,  e, 0.0));
    const float n3 = wwNoise(p + vec3(0.0, 0.0,  e));
    const float n4 = wwNoise(p - vec3(0.0, 0.0,  e));
    const float n5 = wwNoise(p + vec3( e, 0.0, 0.0));
    const float n6 = wwNoise(p - vec3( e, 0.0, 0.0));
    return vec3((n3 - n4) - (n2 - n1),
                (n5 - n6) - (n3 - n4),
                (n1 - n2) - (n5 - n6)) / (2.0 * e);
}

vec3 heatmap(const float t) {
    const float x = clamp(t, 0.0, 1.0);
    return mix(vec3(0.0, 0.0, 0.5),
           mix(vec3(0.0, 0.7, 1.0),
           mix(vec3(0.2, 1.0, 0.2),
           mix(vec3(1.0, 0.9, 0.1), vec3(0.8, 0.1, 0.0),
               smoothstep(0.6, 1.0, x)),
               smoothstep(0.35, 0.65, x)),
               smoothstep(0.15, 0.35, x)),
               smoothstep(0.0, 0.15, x));
}

vec3 lodColor(const vec3 pos) {
    const float dist = length(pos - uCameraPos);
    if (dist < uLodNear) {
        return vec3(0.2, 1.0, 0.2);   // near = green
    }
    if (dist < uLodMid) {
        return vec3(1.0, 0.6, 0.1);   // mid = orange
    }
    return vec3(1.0, 0.2, 0.2);       // far = red
}

vec3 typeColor(const float type) {
    return type < 0.5 ? vec3(0.2, 0.5, 1.0)   // spray = blue
         : type < 1.5 ? vec3(1.0, 1.0, 1.0)   // spume = white
                      : vec3(1.0, 1.0, 0.3);  // mist = yellow
}

vec3 physicalTint(const float type) {
    return type < 0.5 ? vec3(0.7, 0.85, 1.0)
         : type < 1.5 ? vec3(0.95, 0.96, 0.97)
                      : vec3(0.9, 0.9, 0.85);
}

vec3 particleColor(const Particle p) {
    if (uColorMode == 1) {
        return heatmap(p.auxiliary.x * uResidualScale);
    }
    if (uColorMode == 2) {
        return lodColor(p.positionLife.xyz);
    }
    if (uDebugTypeColor == 1) {
        return typeColor(p.sizeRotationType.z);
    }
    return physicalTint(p.sizeRotationType.z);
}

void main() {
    // ------------------------------------------------------------------
    // Impact point quads: the instance id indexes the impact buffer
    // directly (own indirect command; uShowImpacts set only for that draw).
    // ------------------------------------------------------------------
    if (uShowImpacts == 1) {
        const ImpactEvent ev = events[gl_InstanceID];
        const vec2 corner = kCorners[gl_VertexID];
        const vec3 pos = ev.positionEnergy.xyz
                       + uCameraRight * corner.x * 0.25
                       + uCameraUp * corner.y * 0.25;
        gl_Position = uViewProj * vec4(pos, 1.0);
        vUV = corner * 0.5 + 0.5;
        vSize = 0.25;
        vColor = uImpactEnergyColor == 1 ? heatmap(ev.positionEnergy.w) : vec3(1.0);
        vType = -1.0;
        vAge = 0.0;
        return;
    }

    const uint slot = aliveIds[gl_InstanceID];
    const Particle p = particles[slot];
    const float maxLife = max(p.velocityMaxLife.w, 1e-5);
    vAge = clamp(1.0 - p.positionLife.w / maxLife, 0.0, 1.0);

    // ------------------------------------------------------------------
    // Debug lines (velocity or curl): position -> position + direction.
    // GL_LINES consumes 2 vertices per instance (gl_VertexID 0,1); corner.x
    // picks the line endpoint.
    // ------------------------------------------------------------------
    if (uDrawLines == 1 || uCurlLines == 1) {
        const vec2 corner = kCorners[gl_VertexID];
        vec3 end;
        if (uCurlLines == 1) {
            const vec3 windVec =
                vec3(cos(uWindDirection), 0.0, sin(uWindDirection)) * uWindSpeed;
            const vec3 samplePos = p.positionLife.xyz * uNoiseFrequency
                                 + windVec * uTime * uNoiseSpeed;
            end = p.positionLife.xyz + normalize(curlNoise(samplePos)) * uLineScale;
        } else {
            end = p.positionLife.xyz + p.velocityMaxLife.xyz * uLineScale;
        }
        const vec3 start = p.positionLife.xyz;
        vec3 pos = corner.x > 0.0 ? end : start;
        pos += (uCameraRight * corner.y * 0.03 + uCameraUp * corner.x * 0.03);
        gl_Position = uViewProj * vec4(pos, 1.0);
        vColor = uCurlLines == 1 ? vec3(0.3, 0.8, 1.0) : vec3(0.3, 1.0, 0.3);
        vSize = 0.0;
        vUV = vec2(0.5);
        vType = -1.0;
        return;
    }

    // ------------------------------------------------------------------
    // Billboard quad around the particle position (rotated by the
    // particle's stored rotation around the view axis).
    // ------------------------------------------------------------------
    const vec2 corner = kCorners[gl_VertexID];
    const float c = cos(p.sizeRotationType.y);
    const float s = sin(p.sizeRotationType.y);
    const vec2 rCorner = vec2(corner.x * c - corner.y * s,
                              corner.x * s + corner.y * c);
    const float halfSize = max(p.sizeRotationType.x, 1e-4);
    const vec3 pos = p.positionLife.xyz
                   + uCameraRight * rCorner.x * halfSize
                   + uCameraUp * rCorner.y * halfSize;
    gl_Position = uViewProj * vec4(pos, 1.0);
    vUV = corner * 0.5 + 0.5;   // [-1,1] -> [0,1]
    vSize = halfSize;
    vColor = particleColor(p);
    vType = float(p.sizeRotationType.z);
}
