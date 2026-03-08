#version 330 core

in vec2 vTexCoord;

out float FragColor;

uniform sampler2D uPosition;
uniform sampler2D uNormal;
uniform sampler2D uNoise;
uniform vec3 uSamples[64];
uniform mat4 uProjection;
uniform vec2 uNoiseScale;

void main() {
    vec3 fragPos = texture(uPosition, vTexCoord).xyz;
    vec3 normal = normalize(texture(uNormal, vTexCoord).xyz);
    vec3 randomVec = normalize(texture(uNoise, vTexCoord * uNoiseScale).xyz);

    vec3 tangent = normalize(randomVec - normal * dot(randomVec, normal));
    vec3 bitangent = cross(normal, tangent);
    mat3 tbn = mat3(tangent, bitangent, normal);

    float occlusion = 0.0;
    const float radius = 1.0;
    const float bias = 0.025;

    for (int i = 0; i < 64; ++i) {
        vec3 samplePos = tbn * uSamples[i];
        samplePos = fragPos + samplePos * radius;

        vec4 offset = uProjection * vec4(samplePos, 1.0);
        offset.xyz /= max(offset.w, 0.0001);
        offset.xyz = offset.xyz * 0.5 + 0.5;

        float sampleDepth = texture(uPosition, offset.xy).z;
        float rangeCheck = smoothstep(0.0, 1.0, radius / abs(fragPos.z - sampleDepth));
        occlusion += (sampleDepth >= samplePos.z + bias ? 1.0 : 0.0) * rangeCheck;
    }

    occlusion = 1.0 - (occlusion / 64.0);
    FragColor = occlusion;
}
