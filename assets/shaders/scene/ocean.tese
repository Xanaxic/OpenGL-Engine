#version 410 core

layout (quads, fractional_even_spacing, ccw) in;

uniform mat4 uView;
uniform mat4 uProjection;
uniform float uTime;

out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vTexCoord;

void main() {
    float u = gl_TessCoord.x;
    float v = gl_TessCoord.y;

    // Control point ordering (matches index buffer):
    //   p0 = bottom-left   (u=0, v=0)
    //   p1 = bottom-right  (u=1, v=0)
    //   p2 = top-right     (u=1, v=1)
    //   p3 = top-left      (u=0, v=1)
    vec4 p0 = gl_in[0].gl_Position;
    vec4 p1 = gl_in[1].gl_Position;
    vec4 p2 = gl_in[2].gl_Position;
    vec4 p3 = gl_in[3].gl_Position;

    // Bilinear interpolation across the quad patch.
    vec4 pos = mix(mix(p0, p1, u), mix(p3, p2, u), v);

    // ---------------------------------------------------------------
    // FFT ocean displacement goes here.
    // Replace the two lines below with your IFFT-sampled heightfield.
    //   pos.y = SampleDisplacementY(pos.xz, uTime);
    // ---------------------------------------------------------------
    pos.y = 0.0;

    vWorldPos = pos.xyz;
    vNormal   = vec3(0.0, 1.0, 0.0);   // flat normal; replace with gradient-derived normal
    vTexCoord = vec2(u, v);

    gl_Position = uProjection * uView * pos;
}
