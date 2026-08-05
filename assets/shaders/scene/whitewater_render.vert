#version 460 core

// ---------------------------------------------------------------------------
// Whitewater F - Particle render (instanced quad billboard).
//
// Each instance is one particle: the instance id indexes the alive list,
// which holds the particle's slot in the pool. The quad corners are expanded
// along the camera right/up vectors (billboard). Debug colors: Spray = blue,
// Spume = white, Mist = yellow. A speed-line variant (uDrawLines = 1) draws
// position -> position + velocity*scale as GL_LINES.
// ---------------------------------------------------------------------------

layout(std430, binding = 0) readonly buffer AliveList { uint aliveIds[]; };

struct Particle {
    vec4  position;    // xyz = world position, w = pad
    vec4  velocity;    // xyz = world velocity (m/s), w = pad
    float life;
    float maxLife;
    uint  type;        // 0=spray 1=spume 2=mist
    uint  seed;
    float size;
    float _pad;
};
layout(std430, binding = 1) readonly buffer Particles { Particle particles[]; };

uniform mat4  uViewProj;
uniform vec3  uCameraRight;
uniform vec3  uCameraUp;
uniform float uTime;
uniform int   uDrawLines;    // 1 = velocity lines instead of quads
uniform float uLineScale;    // seconds of velocity to draw
uniform int   uDebugTypeColor;  // 1 = per-type debug colors

// Quad corners (2 triangles, 6 vertices).
const vec2 kCorners[6] = vec2[](
    vec2(-1.0, -1.0), vec2( 1.0, -1.0), vec2( 1.0,  1.0),
    vec2(-1.0, -1.0), vec2( 1.0,  1.0), vec2(-1.0,  1.0)
);

out vec3 vColor;
out float vAlpha;
out float vSize;
out vec2 vUV;

void main() {
    const uint slot = aliveIds[gl_InstanceID];
    const Particle p = particles[slot];

    if (uDrawLines == 1) {
        // Line from the particle position along its velocity.
        vec2 corner = kCorners[gl_VertexID];
        vec3 start = p.position.xyz;
        vec3 end = start + p.velocity.xyz * uLineScale;
        vec3 pos = corner.x > 0.0 ? end : start;   // use the corner x as pick
        pos += (uCameraRight * corner.y * 0.03 + uCameraUp * corner.x * 0.03);
        gl_Position = uViewProj * vec4(pos, 1.0);
        vColor = vec3(0.3, 1.0, 0.3);
        vAlpha = 1.0;
        vSize = 0.0;
        vUV = vec2(0.5);
        return;
    }

    // Billboard quad around the particle position.
    const vec2 corner = kCorners[gl_VertexID];
    const vec3 pos = p.position.xyz
                   + uCameraRight * corner.x * p.size
                   + uCameraUp * corner.y * p.size;
    gl_Position = uViewProj * vec4(pos, 1.0);
    vUV = corner * 0.5 + 0.5;   // [-1,1] -> [0,1]

    // Type colors (debug) or physical tint.
    if (uDebugTypeColor == 1) {
        vColor = p.type == 0u ? vec3(0.2, 0.5, 1.0)      // spray = blue
               : p.type == 1u ? vec3(1.0, 1.0, 1.0)      // spume = white
                              : vec3(1.0, 1.0, 0.3);     // mist = yellow
    } else {
        vColor = p.type == 0u ? vec3(0.7, 0.85, 1.0)
               : p.type == 1u ? vec3(0.95, 0.96, 0.97)
                              : vec3(0.9, 0.9, 0.85);
    }
    // Alpha: mist is nearly transparent, spume solid, spray mid.
    vAlpha = p.type == 0u ? 0.85 : p.type == 1u ? 0.95 : 0.25;
    vSize = p.size;
}
