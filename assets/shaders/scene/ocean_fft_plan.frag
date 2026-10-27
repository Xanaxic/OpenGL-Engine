#version 460 core

// FFT ocean: filtered dielectric sun glints, absorbing/scattering water, and
// material-attached whitecaps. See docs/ocean-surface-material.md for the
// optical approximations and the sources used to derive this model.
in vec3 vWorldPos;
in vec2 vRestXZ;
flat in float vLodLevel;
layout(location = 0) out vec4 FragColor;
layout(location = 1) out vec4 BrightColor;

uniform vec3 uSunDirection;
uniform vec3 uSunColor;
uniform vec3 uCameraPos;
uniform samplerCube uEnvironment;
uniform samplerCube uEnvironmentNext;
uniform float uEnvironmentBlend;
uniform float uMaxEnvironmentMip;
uniform float uNormalStrength;
uniform float uRoughness;
uniform float uSunGlintSharpness;
uniform float uEnvironmentStrength;
uniform float uFogDensity;
uniform float uViewScatterStrength;
uniform float uLightScatterStrength;
uniform vec3 uWaterScatterColor; // scattering coefficient, per metre
uniform vec3 uAbsorption;       // absorption coefficient, per metre
uniform float uWaterDepth;      // view-ray integration reach, not a seabed distance
uniform float uTransmissionStrength;
uniform float uBubbleDensity;
uniform vec3 uBubbleColor;
uniform float uFoamStrength;
uniform sampler2D uFoamDetail;
uniform vec3 uFoamColor;
uniform float uFoamMipBias;
uniform float uFoamOldColorScale;
uniform float uFoamNormalStrength;
uniform float uFoamNormalFadeStart;
uniform float uFoamNormalFadeEnd;
uniform float uFoamVariationScale;
uniform float uFoamVariationScale2;
uniform float uFoamVariationStrength;
uniform int uDebugMode;
uniform sampler2DArray uDisplacementFoam;
uniform sampler2DArray uSlopeData;
uniform sampler2DArray uFoamData;
uniform vec3 uFoamGrid[4];
uniform float uCascadeLength[4];
uniform float uCascadeWeight[4];
uniform float uSlopeWeight[4];
uniform float uDisplacementScale;
uniform float uFoamBias;
uniform int uCascadeEnabled[4];
uniform float uDispFadeStart[4];
uniform float uDispFadeEnd[4];
uniform float uNormalFadeStart[4];
uniform float uNormalFadeEnd[4];
uniform float uLodAltitudeBlend;
uniform int uDebugWaves;
uniform float uDebugAmp;
uniform float uDebugFreq;
uniform vec2 uDebugDir;
uniform float uTime;

const float kPi = 3.14159265;
const float kWaterEta = 1.333;
const float kF0 = 0.02037;
const float kMaxLodLevel = 11.0;

// Debug travelling sine wave on the XZ plane.
float debugWaveHeight(vec2 xz, out vec2 grad) {
    float phase = dot(uDebugDir, xz) * uDebugFreq + uTime * 2.0;
    float h = uDebugAmp * sin(phase);
    float c = uDebugAmp * uDebugFreq * cos(phase);
    grad = c * uDebugDir;
    return h;
}

// Material-space value noise and its analytic gradient, used for broad
// density variation and local residual-detail drift.
float foamHash(ivec2 p) {
    uint n = uint(p.x) * 374761393u + uint(p.y) * 668265263u;
    n = (n ^ (n >> 13)) * 1274126177u;
    return float((n ^ (n >> 16)) & 0xFFFFu) / 65535.0;
}
float foamNoiseGrad(vec2 p, out vec2 grad) {
    const vec2 i = floor(p);
    const vec2 f = p - i;
    const vec2 u = f * f * (3.0 - 2.0 * f);
    const vec2 du = 6.0 * f * (1.0 - f);
    const float h00 = foamHash(ivec2(i));
    const float h10 = foamHash(ivec2(i) + ivec2(1, 0));
    const float h01 = foamHash(ivec2(i) + ivec2(0, 1));
    const float h11 = foamHash(ivec2(i) + ivec2(1, 1));
    grad = vec2(mix(h10 - h00, h11 - h01, u.y) * du.x,
                mix(h01 - h00, h11 - h10, u.x) * du.y);
    return mix(mix(h00, h10, u.x), mix(h01, h11, u.x), u.y);
}

// Phase 8a/8c: FFT field sampling (plan sections 31, 34, 36, 35, 30), moved
// from the TES to per-pixel evaluation. texture() selects the mip level
// from screen derivatives automatically, which is more accurate here than
// the old distance-based textureLod. Displacement and slope are fetched in
// the same loop with the exact same UV so the normal belongs to the
// displaced point.
//
// The caller supplies the exact material/rest coordinate interpolated from
// the displaced mesh. Every cascade samples displacement, slope and foam at
// that same coordinate; no approximate inverse-choppy reconstruction is
// needed, so active foam stays registered to the rendered crest.
void fftField(vec2 restXZ, out vec3 disp, out vec2 slope,
              out float foam, out float foamOld, out float foamAge) {
    disp  = vec3(0.0);
    slope = vec2(0.0);
    foam  = 0.0;
    foamOld = 0.0;
    foamAge = 0.0;
    // R7: effective eye distance, VERBATIM the vertex-shader expression so
    // geometry density, texture mip and cascade fades stay consistent.
    const vec2 dXZ = restXZ - uCameraPos.xz;
    const float dist = sqrt(dot(dXZ, dXZ)
                          + uLodAltitudeBlend * uLodAltitudeBlend * uCameraPos.y * uCameraPos.y);
    for (int c = 0; c < 4; ++c) {
        if (uCascadeEnabled[c] == 0) {
            continue;
        }
        // NO fract() here: the textures use GL_REPEAT, and fract would make
        // the UV jump at every wrap line, exploding the screen derivatives
        // that automatic mip selection relies on (LOD would spike to the
        // coarsest mip on a 1-2px band — the visible "tile grid" seams).
        const vec2 uv = restXZ / max(uCascadeLength[c], 1e-4);
        const vec4 d = texture(uDisplacementFoam, vec3(uv, float(c)));
        const vec2 s = texture(uSlopeData, vec3(uv, float(c))).rg;

        const float aDisp = 1.0 - smoothstep(uDispFadeStart[c], uDispFadeEnd[c], dist);
        const float aNorm = 1.0 - smoothstep(uNormalFadeStart[c], uNormalFadeEnd[c], dist);
        const vec3 dC = uCascadeWeight[c] * aDisp * d.xyz;
        disp  += dC;
        slope += uDisplacementScale * (uSlopeWeight[c] * aNorm * s);
    }
    // Each level contains the combined surface, not a separate wave band.
    // Blend nested world-space histories; summing them would count foam four times.
    vec4 material = vec4(0.0);
    vec2 foamDx = dFdx(restXZ) * exp2(uFoamMipBias);
    vec2 foamDy = dFdy(restXZ) * exp2(uFoamMipBias);
    for (int level = 0; level < 4; ++level) {
        vec2 uv = (restXZ - uFoamGrid[level].xy) / uFoamGrid[level].z;
        float edge = max(abs(uv.x - 0.5), abs(uv.y - 0.5));
        float blend = 1.0 - smoothstep(0.32, 0.46, edge);
        if (blend <= 0.0) continue;
        vec4 state = textureGrad(uFoamData, vec3(uv, level),
                                foamDx / uFoamGrid[level].z, foamDy / uFoamGrid[level].z);
        material = mix(material, state, blend);
    }
    foam = material.r;
    foamOld = material.a;
    foamAge = material.b;
    foamAge /= max(foamOld, 1e-5);
    // Broad, stable variation changes patch strength. This does not remove
    // the FFT field's periodicity; stochastic sampling below removes the
    // separate, much shorter repeat of the photographic detail texture.
    vec2 vg1, vg2;
    const float n1 = foamNoiseGrad(restXZ / uFoamVariationScale, vg1);
    const float n2 = foamNoiseGrad(restXZ / uFoamVariationScale2 + 37.7, vg2);
    const float noiseMix = 0.6 * n1 + 0.4 * n2;
    const float variation = 1.0 + uFoamVariationStrength * (2.0 * noiseMix - 1.0);
    foam *= variation;
    foamOld *= variation;
    // Residual is already diffuse and spatially thin, so it uses a smaller
    // bias than the dense active breaker channel.
    foam = max(foam - uFoamBias, 0.0);
    foamOld = max(foamOld - 0.35 * uFoamBias, 0.0);
}


vec3 srgbToLinear(vec3 color) {
    return mix(color / 12.92, pow((color + 0.055) / 1.055, vec3(2.4)),
               step(vec3(0.04045), color));
}

vec3 environmentRadiance(vec3 direction, float lod) {
    // The shared JPEG cubemaps are stored without hardware sRGB decoding.
    // Decode both probes before interpolating their radiance.
    return mix(srgbToLinear(textureLod(uEnvironment, direction, lod).rgb),
               srgbToLinear(textureLod(uEnvironmentNext, direction, lod).rgb), uEnvironmentBlend);
}

float fresnelWater(float cosine) {
    return kF0 + (1.0 - kF0) * pow(1.0 - clamp(cosine, 0.0, 1.0), 5.0);
}

float beckmannLambda(float cosine, vec2 tangent, vec3 spread) {
    float variance = spread.x * tangent.x * tangent.x
        + 2.0 * spread.y * tangent.x * tangent.y + spread.z * tangent.y * tangent.y;
    float a = cosine / sqrt(max(variance, 1e-12));
    if (a >= 1.6) return 0.0;
    return (1.0 - 1.259 * a + 0.396 * a * a) / max(3.535 * a + 2.181 * a * a, 1e-6);
}

float sunGlint(vec3 N, vec3 L, vec3 V) {
    vec3 H = normalize(L + V + vec3(0.0, 1e-6, 0.0));
    vec3 T = normalize(vec3(N.y, -N.x, 0.0));
    vec3 B = cross(N, T);
    float nh = max(dot(N, H), 0.01);
    vec2 slope = vec2(dot(H, T), dot(H, B)) / nh;
    vec3 nx = dFdx(N), ny = dFdy(N);
    vec2 dx = vec2(dot(nx, T), dot(nx, B));
    vec2 dy = vec2(dot(ny, T), dot(ny, B));
    float alpha = 0.018 / max(uSunGlintSharpness, 0.25);
    // Twice the slope covariance: a linear pixel footprint has variance
    // (dx*dx' + dy*dy')/12. Preserve its directions instead of adding the
    // largest variation to BOTH axes and smearing isolated sun glints.
    vec3 spread = vec3(alpha * alpha) * vec3(1, 0, 1)
        + vec3(dx.x * dx.x + dy.x * dy.x,
               dx.x * dx.y + dy.x * dy.y,
               dx.y * dx.y + dy.y * dy.y) / 6.0;
    float det = max(spread.x * spread.z - spread.y * spread.y, 1e-12);
    float exponent = (spread.z * slope.x * slope.x - 2.0 * spread.y * slope.x * slope.y
                      + spread.x * slope.y * slope.y) / det;
    float D = exp(-max(exponent, 0.0)) / (kPi * sqrt(det) * nh * nh * nh * nh);
    float nv = max(dot(N, V), 1e-4), nl = max(dot(N, L), 1e-4);
    float G = 1.0 / (1.0 + beckmannLambda(nv, vec2(dot(V, T), dot(V, B)), spread)
                       + beckmannLambda(nl, vec2(dot(L, T), dot(L, B)), spread));
    // The incident cosine cancels NoL in the BRDF denominator. All terms
    // share the actual wave normal; no specular-only slope amplification.
    return dot(N, V) > 0.0 && dot(N, L) > 0.0 && dot(N, H) > 0.0
        ? fresnelWater(max(dot(V, H), 0.0)) * D * G / (4.0 * nv) : 0.0;
}

// A local quadratic surface fitted to the displaced FFT geometry. Metre-
// scale filtering keeps capillary normals out of the volume boundary.
// This is a local height-field approximation, not an overhanging wave mesh.
struct WaterSurface {
    vec2 gradient;
    mat2 curvature;
    float radius;
};

vec3 opticalSurfacePosition(vec2 rest, float footprint, float distanceToEye) {
    if (uDebugWaves == 1) {
        vec2 gradient;
        return vec3(rest.x, debugWaveHeight(rest, gradient), rest.y);
    }
    vec3 displacement = vec3(0.0);
    for (int c = 0; c < 4; ++c) {
        if (uCascadeEnabled[c] == 0) continue;
        float lod = max(log2(footprint * 1024.0 / uCascadeLength[c]), 0.0);
        float fade = 1.0 - smoothstep(uDispFadeStart[c], uDispFadeEnd[c], distanceToEye);
        displacement += uCascadeWeight[c] * fade * textureLod(uDisplacementFoam,
            vec3(rest / uCascadeLength[c], float(c)), lod).xyz;
    }
    return vec3(rest.x, 0.0, rest.y) + uDisplacementScale * displacement;
}

WaterSurface waterSurface(vec2 rest) {
    float distanceToEye = length(vWorldPos - uCameraPos);
    float radius = clamp(max(length(dFdx(rest)), length(dFdy(rest))) * 2.0, 1.5, 12.0);
    float footprint = radius * 0.5;
    vec3 p = opticalSurfacePosition(rest, footprint, distanceToEye);
    vec3 xp = opticalSurfacePosition(rest + vec2(radius, 0), footprint, distanceToEye) - p;
    vec3 xm = opticalSurfacePosition(rest - vec2(radius, 0), footprint, distanceToEye) - p;
    vec3 zp = opticalSurfacePosition(rest + vec2(0, radius), footprint, distanceToEye) - p;
    vec3 zm = opticalSurfacePosition(rest - vec2(0, radius), footprint, distanceToEye) - p;
    vec3 pp = opticalSurfacePosition(rest + vec2(radius), footprint, distanceToEye) - p;
    vec3 mm = opticalSurfacePosition(rest - vec2(radius), footprint, distanceToEye) - p;
    vec3 tx = (xp - xm) / (2.0 * radius), tz = (zp - zm) / (2.0 * radius);
    mat2 jacobian = mat2(tx.xz, tz.xz);
    // Folding patches are not single-valued height fields. Regularize only
    // this optical fit; leave displacement, foam and glint normals intact.
    float validity = smoothstep(0.12, 0.45, determinant(jacobian));
    jacobian = mat2(1.0) * (1.0 - validity) + jacobian * validity;
    mat2 invJ = inverse(jacobian);
    WaterSurface surface;
    surface.radius = radius;
    surface.gradient = transpose(invJ) * vec2(tx.y, tz.y);
    surface.gradient /= max(1.0, length(surface.gradient) / 3.0);
    vec3 xx = (xp + xm) / (radius * radius);
    vec3 zz = (zp + zm) / (radius * radius);
    vec3 xz = (pp + mm - xp - xm - zp - zm) / (2.0 * radius * radius);
    vec3 h = vec3(xx.y - dot(surface.gradient, xx.xz),
                  xz.y - dot(surface.gradient, xz.xz),
                  zz.y - dot(surface.gradient, zz.xz));
    surface.curvature = transpose(invJ) * mat2(h.x, h.y, h.y, h.z) * invJ;
    float magnitude = max(length(surface.curvature[0]), length(surface.curvature[1]));
    surface.curvature *= validity / max(1.0, magnitude / 0.8);
    return surface;
}

vec3 displacedSurfaceNormal(vec2 rest) {
    vec3 tx = vec3(1, 0, 0), tz = vec3(0, 0, 1);
    vec2 restDx = dFdx(rest), restDy = dFdy(rest);
    float footprint = max(length(restDx), length(restDy));
    float distanceToEye = length(vWorldPos - uCameraPos);
    for (int c = 0; c < 4; ++c) {
        if (uCascadeEnabled[c] == 0) continue;
        float cascadeLength = uCascadeLength[c];
        // At least one source texel, rather than screen derivatives of a
        // half-float height: sub-texel differencing amplified quantization.
        float spacing = max(cascadeLength / 1024.0, footprint);
        vec2 uv = rest / cascadeLength, dx = restDx / cascadeLength, dy = restDy / cascadeLength;
        vec2 x = vec2(spacing / cascadeLength, 0), z = x.yx;
        vec3 px = textureGrad(uDisplacementFoam, vec3(uv + x, c), dx, dy).xyz
                - textureGrad(uDisplacementFoam, vec3(uv - x, c), dx, dy).xyz;
        vec3 pz = textureGrad(uDisplacementFoam, vec3(uv + z, c), dx, dy).xyz
                - textureGrad(uDisplacementFoam, vec3(uv - z, c), dx, dy).xyz;
        float fade = 1.0 - smoothstep(uDispFadeStart[c], uDispFadeEnd[c], distanceToEye);
        float normalFade = 1.0 - smoothstep(uNormalFadeStart[c], uNormalFadeEnd[c], distanceToEye);
        float weight = uDisplacementScale * uCascadeWeight[c] * min(fade, normalFade) / (2.0 * spacing);
        tx += px * weight;
        tz += pz * weight;
    }
    vec3 normal = cross(tz, tx);
    return length(normal) > 1e-6 ? normalize(normal) : vec3(0, 1, 0);
}

// First exit of a ray through y = gradient.x*x + gradient.y*z + xz'Hxz/2.
// Distances are measured from a point inside the water, in metres. Stable
// roots matter at almost-flat crests, where the quadratic term tends to zero.
float waterExitDistance(vec3 point, vec3 direction, vec2 gradient, mat2 curvature) {
    float a = -0.5 * dot(direction.xz, curvature * direction.xz);
    float b = direction.y - dot(gradient, direction.xz)
        - dot(point.xz, curvature * direction.xz);
    float c = point.y - dot(gradient, point.xz) - 0.5 * dot(point.xz, curvature * point.xz);
    if (c >= 0.0) return 0.0;
    if (abs(a) < 1e-5) return b > 1e-5 ? min(-c / b, 80.0) : 80.0;
    float discriminant = b * b - 4.0 * a * c;
    if (discriminant <= 0.0) return 80.0;
    float root = sqrt(discriminant);
    float q = -0.5 * (b + (b >= 0.0 ? root : -root));
    float t0 = q / a, t1 = abs(q) > 1e-8 ? c / q : 80.0;
    float distance = min(t0 > 0.0 ? t0 : 80.0, min(t1 > 0.0 ? t1 : 80.0, 80.0));
    // A tangential intersection of an extrapolated concave fit is unstable:
    // tiny wave changes can switch a short path to no exit. Fade that uncertain
    // root instead of painting a hard moving boundary into the water body.
    float confidence = a < 0.0
        ? smoothstep(0.0, 0.2, discriminant / max(b * b + abs(4.0 * a * c), 1e-6)) : 1.0;
    return mix(80.0, distance, confidence);
}

float waterPhase(float cosine) {
    const float g = 0.5;
    float denominator = 1.0 + g * g - 2.0 * g * clamp(cosine, -1.0, 1.0);
    return (1.0 - g * g) / (4.0 * kPi * denominator * sqrt(denominator));
}

float localWaterExitDistance(vec3 point, vec3 direction, WaterSurface surface) {
    float localPath = waterExitDistance(point, direction, surface.gradient, surface.curvature);
    vec2 exitPosition = point.xz + direction.xz * localPath;
    float confidence = 1.0 - smoothstep(surface.radius, surface.radius * 2.0, length(exitPosition));
    // A local ripple cannot bend the boundary of the entire water column.
    // Outside the measured patch, use the mean horizontal surface instead
    // of extrapolating a parabola into an imaginary mountain or bowl.
    float deepPath = direction.y > 1e-4 ? clamp(-point.y / direction.y, 0.0, 80.0) : 80.0;
    return mix(deepPath, localPath, confidence);
}

vec3 waterScattering(WaterSurface surface, vec3 V, vec3 L, vec3 sun, vec3 sky,
                     out float lightPath, out vec3 directScatter) {
    vec3 sigmaS = max(uWaterScatterColor, vec3(0.0));
    vec3 sigmaT = max(uAbsorption + sigmaS, vec3(1e-4));
    vec3 macroNormal = normalize(vec3(-surface.gradient.x, 1.0, -surface.gradient.y));
    // Face the visible water boundary before entering the medium. Detail
    // normals still drive surface glints; they cannot carve the water volume.
    if (dot(macroNormal, V) < 0.05) macroNormal = normalize(macroNormal + V * (0.05 - dot(macroNormal, V)));
    vec3 viewRay = refract(-V, macroNormal, 1.0 / kWaterEta);
    float viewLimit = localWaterExitDistance(-macroNormal * 0.02, viewRay, surface);
    float reach = min(max(uWaterDepth, 1.0), viewLimit);
    vec3 scatter = vec3(0.0);
    directScatter = vec3(0.0);
    lightPath = 0.0;
    // Quadratic spacing resolves thin near-surface paths. View attenuation
    // is integrated exactly per segment; incident light is sampled at its midpoint.
    for (int i = 0; i < 6; ++i) {
        float a = float(i) / 6.0, b = float(i + 1) / 6.0;
        float begin = reach * a * a, end = reach * b * b;
        vec3 point = viewRay * (0.5 * (begin + end)) - macroNormal * 0.02;
        float airEstimate = localWaterExitDistance(point, L, surface);
        vec2 entryXZ = point.xz + L.xz * airEstimate;
        float entryConfidence = 1.0 - smoothstep(surface.radius, surface.radius * 2.0, length(entryXZ));
        vec2 entryGradient = (surface.gradient + surface.curvature * entryXZ) * entryConfidence;
        vec3 entryNormal = normalize(vec3(-entryGradient.x, 1.0, -entryGradient.y));
        float incidence = max(dot(entryNormal, L), 0.0);
        vec3 toLight = -refract(-L, entryNormal, 1.0 / kWaterEta);
        float distance = localWaterExitDistance(point, toLight, surface);
        if (i == 1) lightPath = distance;
        vec3 weight = sigmaS / sigmaT * (exp(-sigmaT * begin) - exp(-sigmaT * end));
        float phase = waterPhase(dot(viewRay, toLight));
        // The transfer is already inside the volume integral: no separate
        // height-masked emissive crest is added over the surface.
        vec3 direct = sun * (1.0 - fresnelWater(incidence)) * phase * exp(-sigmaT * distance);
        directScatter += weight * direct * uLightScatterStrength;
        float skyDepth = max(dot(-point, macroNormal), 0.0);
        scatter += weight * sky * exp(-sigmaT * skyDepth) * uViewScatterStrength * 0.5;
    }
    return scatter + directScatter * uTransmissionStrength;
}

// Stochastic triangular tiling. Each vertex owns a stable offset/rotation;
// adjacent triangles share those samples, so there are no random tile seams.
vec3 foamHash(vec2 p) {
    vec3 q = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    q += dot(q, q.yxz + 33.33);
    return fract((q.xxy + q.yzz) * q.zyx);
}

float foamTile(vec2 p, vec2 cell, vec2 dx, vec2 dy, float seed) {
    vec3 random = foamHash(cell + seed);
    float angle = random.z * 6.2831853;
    mat2 rotation = mat2(cos(angle), sin(angle), -sin(angle), cos(angle));
    return textureGrad(uFoamDetail, rotation * p + random.xy * 11.7,
                       rotation * dx, rotation * dy).r;
}

float foamTexture(vec2 position, float scale, float seed, float blur) {
    vec2 p = position / scale;
    vec2 dx = dFdx(p) * blur, dy = dFdy(p) * blur;
    vec2 grid = vec2(p.x - 0.57735027 * p.y, 1.15470054 * p.y) * 0.45;
    vec2 cell = floor(grid), f = fract(grid);
    vec2 c0, c1, c2;
    vec3 w;
    if (f.x + f.y < 1.0) {
        c0 = cell; c1 = cell + vec2(1, 0); c2 = cell + vec2(0, 1);
        w = vec3(1.0 - f.x - f.y, f.x, f.y);
    } else {
        c0 = cell + vec2(1, 1); c1 = cell + vec2(0, 1); c2 = cell + vec2(1, 0);
        w = vec3(f.x + f.y - 1.0, 1.0 - f.x, 1.0 - f.y);
    }
    w *= w;
    w /= dot(w, vec3(1.0));
    vec3 samples = vec3(foamTile(p, c0, dx, dy, seed),
                        foamTile(p, c1, dx, dy, seed),
                        foamTile(p, c2, dx, dy, seed));
    // Preserve variance through the blend instead of creating faint triangle
    // boundaries. The source texture's measured red-channel mean is 0.411.
    return clamp(0.411 + dot(w, samples - 0.411) / sqrt(dot(w, w)), 0.0, 1.0);
}

float freshFoamCoverage(float amount, float detail) {
    float core = amount / (amount + 1.0);
    // Keep thin foam unchanged. As fresh foam packs into a dense crest,
    // lower the texture's black point until the small water gaps close.
    // Opacity still follows core; the texture continues to shape the normal.
    float packing = smoothstep(1.0, 5.0, amount);
    float blackPoint = 0.30 * core + 0.42 * packing;
    return core * smoothstep(0.26 - blackPoint, 0.72 - blackPoint, detail);
}

void foamCoverage(vec2 p, float activeAmount, float residualAmount, float age,
                  out float activeCoverage, out float residualCoverage,
                  out float submergedCoverage, out float relief) {
    float freshTexture = foamTexture(p, 2.8, 0.0, 1.0);
    float ageBlend = smoothstep(0.25, 3.5, age);
    vec2 gradient;
    foamNoiseGrad(p * 0.18, gradient);
    // Divergence-free local detail drift. This animates breakup, not foam
    // transport: the material field still determines where foam exists.
    vec2 flow = vec2(-gradient.y, gradient.x) * 0.13;
    float phase = fract(uTime / 6.0), phase2 = fract(uTime / 6.0 + 0.5);
    float blend = abs(2.0 * phase - 1.0);
    vec2 distortion = flow * mix(0.4, 1.8, ageBlend);
    float oldTexture = mix(
        foamTexture(p - distortion * phase * 6.0, 5.0, 17.0, 1.0 + 3.0 * ageBlend),
        foamTexture(p - distortion * phase2 * 6.0, 5.0, 17.0, 1.0 + 3.0 * ageBlend), blend);
    activeCoverage = freshFoamCoverage(activeAmount, freshTexture);
    float sheet = residualAmount / (residualAmount + 3.0);
    float breakup = smoothstep(0.24 + 0.16 * ageBlend, 0.78, oldTexture);
    residualCoverage = sheet * breakup * mix(0.75, 0.35, ageBlend);
    submergedCoverage = (1.0 - exp(-0.3 * residualAmount)) * ageBlend;
    relief = (freshTexture * activeCoverage + oldTexture * residualCoverage) * 0.014;
}

vec3 foamNormal(vec3 normal, float height) {
    // Surface-gradient bump from the same density texture, so the lighting
    // relief matches the visible foam instead of unrelated procedural grain.
    vec3 px = dFdx(vWorldPos), py = dFdy(vWorldPos);
    vec3 tx = cross(py, normal), ty = cross(normal, px);
    float determinant = dot(px, tx);
    float inverseDet = sign(determinant) / max(abs(determinant), 1e-6);
    vec3 gradient = (dFdx(height) * tx + dFdy(height) * ty) * inverseDet;
    gradient /= max(1.0, length(gradient) / 0.6);
    return normalize(normal - gradient * uFoamNormalStrength * 4.0);
}

void main() {
    vec3 N;
    float rawFoam = 0.0, rawFoamOld = 0.0, foamAge = 0.0;
    if (uDebugWaves == 1) {
        vec2 grad;
        debugWaveHeight(vWorldPos.xz, grad);
        N = normalize(vec3(-grad.x, 1.0, -grad.y));
    } else {
        vec3 disp;
        vec2 slope;
        fftField(vRestXZ, disp, slope, rawFoam, rawFoamOld, foamAge);
        // Differentiate the complete displaced surface. Summing slopes that
        // were already divided by each band's choppy Jacobian is not the
        // normal of their combined geometry, especially at large wave scales.
        N = displacedSurfaceNormal(vRestXZ);
    }
    N = normalize(vec3(N.x * uNormalStrength, N.y, N.z * uNormalStrength));
    vec3 L = normalize(uSunDirection);
    vec3 V = normalize(uCameraPos - vWorldPos);
    N = faceforward(N, -V, N);
    float ndv = max(dot(N, V), 1e-4);
    float F = fresnelWater(ndv);
    // A below-horizon sun cannot light either the sea or its foam.
    vec3 sun = uSunColor * smoothstep(-0.015, 0.035, L.y);

    float activeFoam = max(rawFoam * uFoamStrength, 0.0);
    float residualFoam = max(rawFoamOld * uFoamStrength, 0.0);
    vec2 foamUV = vRestXZ;
    float activeCoverage, residualCoverage, submergedCoverage, foamRelief;
    foamCoverage(foamUV, activeFoam, residualFoam, foamAge,
                  activeCoverage, residualCoverage, submergedCoverage, foamRelief);
    if (uDebugMode == 11) { residualCoverage = 0.0; submergedCoverage = 0.0; }
    if (uDebugMode == 12) activeCoverage = 0.0;
    float foam = 1.0 - (1.0 - activeCoverage) * (1.0 - residualCoverage);

    // The LDR sky probe still uses a broad mip approximation. Direct sun
    // reflection has its own narrow, footprint-filtered distribution.
    vec3 dnX = dFdx(N), dnY = dFdy(N);
    float variance = min(0.04, 0.25 * (dot(dnX, dnX) + dot(dnY, dnY)));
    float alpha = max(uRoughness * uRoughness, 0.025);
    float alpha2 = clamp(alpha * alpha + variance, 0.000625, 1.0);
    vec3 specular = sun * sunGlint(N, L, V);
    vec3 R = reflect(-V, N);
    float reflectionMip = pow(alpha2, 0.25) * uMaxEnvironmentMip;
    vec3 skyIrradiance = environmentRadiance(vec3(0.0, 1.0, 0.0), 3.0);
    WaterSurface surface = waterSurface(vRestXZ);
    float lightPath;
    vec3 directScatter;
    vec3 scatter = waterScattering(surface, V, L, sun, skyIrradiance, lightPath, directScatter);
    // Rays below the ocean horizon see nearby water, not an arbitrarily
    // flattened sky direction. Approximate unresolved water reflection by
    // the attenuated local body radiance; no scene-reflection buffer exists.
    float skyVisibility = smoothstep(-0.04, 0.10, R.y);
    vec3 reflection = F * mix(scatter * 0.5, environmentRadiance(R, reflectionMip), skyVisibility)
        * uEnvironmentStrength;
    // Entrained bubbles lighten the water under a breaking patch before the
    // white surface layer closes over it, giving the thin edges some depth.
    float bubbleCoverage = submergedCoverage + 0.15 * (1.0 - exp(-activeFoam));
    scatter += (sun * 0.15 + skyIrradiance * 0.3)
        * (bubbleCoverage * 0.32 + uBubbleDensity) * uBubbleColor;
    vec3 waterFinal = (1.0 - F) * scatter + specular + reflection;

    float agedRatio = residualCoverage / max(activeCoverage + residualCoverage, 1e-4);
    float reliefFade = 1.0 - smoothstep(uFoamNormalFadeStart, uFoamNormalFadeEnd,
                                      length(vWorldPos - uCameraPos));
    vec3 Nfoam = foamNormal(N, foamRelief * reliefFade);
    float ageTint = mix(0.85, uFoamOldColorScale, smoothstep(0.0, 3.0, foamAge));
    vec3 foamAlbedo = uFoamColor * mix(1.0, ageTint, agedRatio);
    // Broad sky sampling gives diffuse foam light instead of tinting every
    // face with just the blue zenith texel. These are coarse ambient samples,
    // not a replacement for a preconvolved irradiance cubemap.
    vec3 foamSky = 0.4 * skyIrradiance
        + 0.15 * (environmentRadiance(normalize(vec3(1.0, 0.5, 0.0)), 5.0)
                + environmentRadiance(normalize(vec3(-1.0, 0.5, 0.0)), 5.0)
                + environmentRadiance(normalize(vec3(0.0, 0.5, 1.0)), 5.0)
                + environmentRadiance(normalize(vec3(0.0, 0.5, -1.0)), 5.0));
    vec3 foamLit = foamAlbedo * (foamSky * uEnvironmentStrength
                    + sun * max(dot(Nfoam, L), 0.0) / kPi);
    vec3 color = mix(waterFinal, foamLit, foam);

    float distanceToEye = length(vWorldPos.xz - uCameraPos.xz);
    float fog = 1.0 - exp(-uFogDensity * distanceToEye);
    vec3 horizon = environmentRadiance(normalize(vec3(-V.x, 0.015, -V.z)), 2.0);
    color = mix(color, horizon, fog);
    if (uDebugMode == 1) color = N * 0.5 + 0.5;
    else if (uDebugMode == 2) color = vec3(F);
    else if (uDebugMode == 3) color = specular;
    else if (uDebugMode == 4) color = scatter;
    else if (uDebugMode == 5) color = reflection;
    else if (uDebugMode == 6) color = vec3(foam);
    else if (uDebugMode == 7) color = mix(vec3(0.2, 0.4, 1.0), vec3(1.0, 0.3, 0.2), vLodLevel / kMaxLodLevel);
    else if (uDebugMode == 8) color = vec3(agedRatio);
    else if (uDebugMode == 9) color = vec3(rawFoam);
    else if (uDebugMode == 10) color = vec3(rawFoamOld);
    else if (uDebugMode == 13) color = vec3(activeFoam / (activeFoam + 1.0));
    else if (uDebugMode == 14) color = vec3(foamTexture(vRestXZ, 5.0, 17.0, 1.0));
    else if (uDebugMode == 15) color = vec3(foamAge / 5.0);
    else if (uDebugMode == 16) color = vec3(lightPath / 12.0);
    else if (uDebugMode == 17) color = directScatter;
    else if (uDebugMode == 18) color = vec3(skyVisibility);
    FragColor = vec4(max(color, vec3(0.0)), 1.0);
    float luminance = dot(color, vec3(0.2126, 0.7152, 0.0722));
    BrightColor = vec4(uDebugMode == 0
        ? color * max(luminance - 1.0, 0.0) / max(luminance, 1e-4) : vec3(0.0), 1.0);
}
