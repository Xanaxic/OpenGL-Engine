#include "engine/scene/ocean_fft_plan_simulation.h"

#include "engine/core/logger.h"
#include "engine/core/paths.h"

#include <glad/glad.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <random>
#include <sstream>
#include <vector>

namespace engine::scene {

namespace {

std::string readFile(const std::filesystem::path& path) {
    std::ifstream file(path);
    if (!file.is_open()) {
        engine::core::Logger::error("OceanFftPlanSimulation: cannot open shader: " + path.string());
        return "";
    }
    std::ostringstream ss;
    ss << file.rdbuf();
    return ss.str();
}

unsigned int compileCompute(const std::filesystem::path& path) {
    const std::string src = readFile(path);
    if (src.empty()) {
        return 0;
    }
    const unsigned int id = glCreateShader(GL_COMPUTE_SHADER);
    const char* c = src.c_str();
    glShaderSource(id, 1, &c, nullptr);
    glCompileShader(id);

    int ok = 0;
    glGetShaderiv(id, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetShaderInfoLog(id, sizeof(log), nullptr, log);
        engine::core::Logger::error(
            std::string("OceanFftPlanSimulation compute compile error [")
            + path.filename().string() + "]: " + log);
    }
    return id;
}

// CPU mirror of ocean_fft_plan_spectrum.comp::cascadeBandWeight. Phase 8
// uses this to validate the actual design invariant — partition of unity in
// the deliberately shared 10% windows — rather than inferring overlap from
// spectrum centroids, which vary with sea state and JONSWAP peak placement.
double cascadeBandWeightCpu(double kLength,
                            double minimumWavelength,
                            double maximumWavelength) {
    constexpr double kPi = 3.14159265358979323846;
    const double kMin = 2.0 * kPi / maximumWavelength;
    const double kMax = 2.0 * kPi / minimumWavelength;
    const double hLow = 0.1 * kMin;
    const double hHigh = 0.1 * kMax;
    if (kLength < kMin - hLow || kLength > kMax) {
        return 0.0;
    }
    if (kLength < kMin) {
        const double t = (kLength - (kMin - hLow)) / (std::max)(hLow, 1e-12);
        return 0.5 - 0.5 * std::cos(kPi * t);
    }
    if (kLength <= kMax - hHigh) {
        return 1.0;
    }
    const double t = (kLength - (kMax - hHigh)) / (std::max)(hHigh, 1e-12);
    return 0.5 - 0.5 * std::cos(kPi * (1.0 - t));
}

// ---------------------------------------------------------------------------
// Phase 5 CPU reference (plan section 46.5)
// ---------------------------------------------------------------------------
// Naive 2D inverse DFT matching the GPU convention exactly:
//   x[m,n] = (1/N^2) * sum_{k,l} X[k,l] * e^{+i 2*pi*(k*m + l*n)/N}
// where X[k,l] is the texel (k,l) input and x[m,n] is the texel (m,n) output.
// Same texel-index order as the GPU (no zero-centering), so no checkerboard
// factor appears here. O(N^4); used only for the small-size acceptance test.
//
// Layout: row-major (y*N + x) * 4, RGBA = {Re0, Im0, Re1, Im1}.
void cpuReferenceIfft2D(int n, const std::vector<float>& in, std::vector<float>& out) {
    out.assign(static_cast<size_t>(n) * n * 4, 0.0f);
    const double invN2 = 1.0 / (static_cast<double>(n) * n);
    for (int m = 0; m < n; ++m) {
        for (int nn = 0; nn < n; ++nn) {
            double re0 = 0.0, im0 = 0.0;   // complex 0 (RG)
            double re1 = 0.0, im1 = 0.0;   // complex 1 (BA)
            for (int k = 0; k < n; ++k) {
                for (int l = 0; l < n; ++l) {
                    const double angle = 6.283185307179586
                        * (static_cast<double>(k) * m + static_cast<double>(l) * nn)
                        / static_cast<double>(n);
                    const double c = std::cos(angle);
                    const double s = std::sin(angle);
                    const size_t idx = (static_cast<size_t>(l) * n + k) * 4;
                    // X[k,l] * e^{+i*angle}
                    re0 += in[idx + 0] * c - in[idx + 1] * s;
                    im0 += in[idx + 0] * s + in[idx + 1] * c;
                    re1 += in[idx + 2] * c - in[idx + 3] * s;
                    im1 += in[idx + 2] * s + in[idx + 3] * c;
                }
            }
            const size_t oidx = (static_cast<size_t>(nn) * n + m) * 4;
            out[oidx + 0] = static_cast<float>(re0 * invN2);
            out[oidx + 1] = static_cast<float>(im0 * invN2);
            out[oidx + 2] = static_cast<float>(re1 * invN2);
            out[oidx + 3] = static_cast<float>(im1 * invN2);
        }
    }
}

// ---------------------------------------------------------------------------
// Cascade spectrum constants (shared by initialize() and setSwellParams()).
// ---------------------------------------------------------------------------
// Staggered wind directions per cascade (C0 -8 deg, C1 +5 deg, C2 -15 deg,
// C3 +20 deg) so wave crests are never parallel across scales; the swell
// band reuses the SAME per-cascade base direction plus its own offset.
constexpr float kCascadeWindAngle[OceanFftPlanSimulation::kCascadeCount] = {
    -0.1396f,   // C0: -8 deg (long swell crossed)
     0.0873f,   // C1: +5 deg (dominant wind sea, near-aligned)
    -0.2618f,   // C2: -15 deg
     0.3491f};  // C3: +20 deg (chop most dispersed)
// Wind speed (m/s) driving the low-frequency swell band's JONSWAP fetch
// derivation: U_swell = 5 m/s with the inverse formula gives a fetch of
// ~2470 km for a ~300 m peak wavelength.
constexpr float kSwellWindSpeed = 5.0f;

}  // namespace

// ---------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------

void OceanFftPlanSimulation::initialize() {
    if (initialized_) {
        return;
    }

    // Strict-mode hardware capability check (plan section 1).
    {
        int maxInvocations = 0;
        glGetIntegerv(GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS, &maxInvocations);
        if (maxInvocations < 512) {
            engine::core::Logger::error(
                "OceanFftPlanSimulation: GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS="
                + std::to_string(maxInvocations) + " < 512 (plan requires >= 512)");
        }

        int sharedMem = 0;
        glGetIntegerv(GL_MAX_COMPUTE_SHARED_MEMORY_SIZE, &sharedMem);
        if (sharedMem < static_cast<int>(1024 * sizeof(float) * 4)) {
            engine::core::Logger::error(
                "OceanFftPlanSimulation: shared memory insufficient for 1024 vec4 ("
                + std::to_string(sharedMem) + " bytes)");
        }
    }

    createTextures();
    engine::core::Logger::info("OceanFftPlanSimulation: textures created.");
    createSSBOs();
    engine::core::Logger::info("OceanFftPlanSimulation: SSBOs created.");
    uploadParams();
    buildSpectrumProgram();
    buildPackProgram();
    buildUpdateProgram();
    buildPackDisplaceProgram();
    buildAssembleProgram();
    buildFoamProgram();
    buildFoamSourceProgram();
    buildFftProgram();
    buildVisualProgram();
    engine::core::Logger::info("OceanFftPlanSimulation: programs built.");

    // Legacy parameter-buffer values; combined foam does not use these weights.
    constexpr float kFoamWeights[kCascadeCount] = {0.4f, 0.3f, 1.0f, 0.6f};

    // Per-cascade physical coverage (plan section 4).
    for (int c = 0; c < kCascadeCount; ++c) {
        cascades_[c].physicalLength = kDefaultLengths[c];
        // Wavelength bands chosen so adjacent cascades overlap ~10%.
        // lambda_max = L_c, lambda_min = L_c / 8 (one cascade below covers 4x).
        // Wavelength bands per plan section 4 — strictly adjacent, 4x steps:
        //   C0 [256,2048]  C1 [64,256]  C2 [16,64]  C3 [0.5,16] m
        // The old [L_c/8, L_c] bands overlapped by up to 2x (e.g. C1 [64,512]
        // vs C2 [16,128] share [64,128]) and C3 missed the 0.5-4 m micro
        // chop that carries most of the near-field normal detail.
        constexpr float kMaxWavelength[kCascadeCount] = {2048.0f, 256.0f, 64.0f, 16.0f};
        constexpr float kMinWavelength[kCascadeCount] = {256.0f, 64.0f, 16.0f, 0.5f};
        cascades_[c].maxWavelength = kMaxWavelength[c];
        cascades_[c].minWavelength = kMinWavelength[c];
        cascades_[c].displacementWeight = 1.0f;
        cascades_[c].slopeWeight        = 1.0f;
        // Foam contribution weights (plan section 29): large swells must not
        // whiten the whole surface, and small-scale noise must not produce a
        // persistent dense foam.
        cascades_[c].foamWeight = kFoamWeights[c];
        // Distance fade ranges (plan section 35): each cascade fades over its
        // own distance band; finer cascades fade much sooner than long swells.
        //   C0 (2048m): 8192-16384 m — the fade formula is
        //   aDisp = 1 - smoothstep(start, end, dist) in both the vert and
        //   frag shaders; at the mesh boundary 8192 m (kOceanFarPlane) t = 0
        //   -> aDisp = 1.0, so C0 keeps FULL weight across the whole mesh and
        //   the fade only kicks in beyond the horizon (was 4000-6000 m,
        //   which started cutting the swell off inside the view).
        //   C1: 1500-3000 m  C2: 500-1500 m  C3: 100-500 m (unchanged)
        // displacementFadeStart/End AND normalFadeStart/End both read from
        // these arrays (below), so displacement and normals fade in sync —
        // do not split them.
        constexpr float kDispFadeStart[kCascadeCount] = {8192.0f, 1500.0f, 500.0f, 100.0f};
        constexpr float kDispFadeEnd[kCascadeCount]   = {16384.0f, 3000.0f, 1500.0f, 500.0f};
        cascades_[c].displacementFadeStart = kDispFadeStart[c];
        cascades_[c].displacementFadeEnd   = kDispFadeEnd[c];
        cascades_[c].normalFadeStart       = kDispFadeStart[c];
        cascades_[c].normalFadeEnd         = kDispFadeEnd[c];
        // Per-cascade choppy strength (plan 26): long swells fold easily
        // (small lambda), short chop needs strong lambda for sharp crests.
        // Effective lambda = global.lambdaX * cascade.lambdaX (assemble);
        // the global lambda slider (default 1.0, max 2.0) multiplies here
        // at simulation.cpp:1726 (uLambdaX uniform).
        //   C3 1.5 -> 1.8: PRIMARY foam carrier — lambda*Dxx_C3 must push
        //     J below the 0.8 threshold at the default sea state (this is
        //     the cascade that actually folds, so it carries the foam).
        //   C2 1.7 -> 2.0: secondary carrier — partial compression
        //     (J ~0.7) for the storm white bands. AMPLITUDE CEILING:
        //     storm-state C2 weight beyond ~2.2x folds the surface — the
        //     slider multiplies this lambda, so keep the ceiling in mind.
        //   C1 1.6 -> 2.8, C2 2.0 -> 3.0: raised so compression reaches
        //     the 0.8 threshold — C1 J_min 0.696 -> 0.482 (comp 13% -> 40%),
        //     C2 0.414 -> 0.158 (comp 48% -> 80%). Folding pre-verified:
        //     lam*Dxx < 1 at the max effective lambda (also clamped to 4.0
        //     at the uniform site, see dispatchAssembleMaps), so no fold.
        //   C0 1.3: long swell, smallest lambda, never compresses.
        constexpr float kLambdaBase[kCascadeCount] = {1.3f, 2.8f, 3.0f, 1.8f};
        cascades_[c].lambdaX = kLambdaBase[c];
        cascades_[c].lambdaZ = kLambdaBase[c];
    }

    // Eight spectra (plan section 3.6 / 42): primary + secondary per cascade.
    // Primary = main wind sea, secondary = swell (disabled for now; scale
    // <= 0 means disabled).
    //
    // SINGLE SHARED SEA STATE (plan section 8), driven by setSeaState():
    // U and F come from the Sea-State level (default 2 ~ 6 bft, Hs ~3.6 m),
    // and the energy scale is re-derived from the JONSWAP zeroth moment so
    // Hs follows the growth law. The old per-cascade fetch forced a JONSWAP
    // peak inside every band, producing a 412 m fake swell (C0) and
    // starving the real 80-160 m wind sea — removed; one shared spectrum
    // peaks inside C1's band, C0/C2/C3 are populated by the JONSWAP tail
    // and the complementary band weights.
    for (int c = 0; c < kCascadeCount; ++c) {
        SpectrumParams& primary = spectra_[c * 2 + 0];
        // Phase 1 of the "top-down banding" fix (see the banding research):
        // stagger each cascade's wind direction so wave crests are never
        // parallel across scales — C0 long swell crossed -8 deg, the C1
        // main wind sea near-aligned (+5 deg keeps the dominant direction),
        // C2 mid waves and C3 chop spread further. spreadBlend 0.5 (was
        // 0.8: 50/50 wide/narrow lobes -> shorter crests) and swell 0.4
        // (was 0.5, then 0.2: GAME-STYLIZATION — raising the swell term
        // back toward 0.5 narrows the peak lobe for a more directional,
        // "wall-of-water" look; 0.4 keeps ~+/-13 deg half width).
        // Directional spreading is normalized, so total energy / sigma /
        // foam amount are unchanged.
        primary.windAngle     = kCascadeWindAngle[c];
        // Wider directional spread (research D1-lite): breaks the single-
        // direction "整齐" look with crossing-wave texture.
        primary.spreadBlend   = 0.5f;
        primary.swell         = 0.4f;
        primary.gamma         = 5.0f;
        // shortWaveFade 0.05: with the C3 band now extending to 0.5 m
        // (k=12.57), the fade must stay exp(-0.05^2*12.57^2) ~= 0.67 there
        // (plan: fill the 0.5-4 m micro chop) while still killing the
        // Nyquist tail (exp ~ 1e-11 at k=100).
        primary.shortWaveFade = 0.05f;
        // scale / windSpeed / fetch are set by setSeaState() below.

        SpectrumParams& secondary = spectra_[c * 2 + 1];
        // True low-frequency swell band: a long-range JONSWAP swell driven
        // by a slow 5 m/s wind over a ~2470 km fetch (peak ~300 m, inside
        // the C0 256-2048 m band) with a strongly peaked gamma 7 shape
        // (GAME-STYLIZATION: sharper, taller swell peaks), crossing +40 deg
        // from THIS cascade's primary (crests never parallel across the two
        // systems), narrow focused lobe (spreadBlend low + swell high ->
        // swell-like). Intensity is set in setSeaState via swellIntensity_;
        // wind/fetch are owned by setSwellParams() alone.
        secondary.scale        = 0.0f;   // set in setSeaState
        secondary.windAngle    = kCascadeWindAngle[c] + 0.6981f;   // +40 deg
        secondary.spreadBlend  = 0.4f;
        secondary.swell        = 0.8f;
        secondary.gamma        = 7.0f;
        secondary.shortWaveFade = 0.05f;
        spectrumWindSpeed_[c * 2 + 1] = kSwellWindSpeed;   // swell: slow wind
        spectrumFetch_[c * 2 + 1]     = 2.47e6f;           // ~2470 km fetch
    }

    // Apply the default Sea State (sets U/F/scale for the primary spectra).
    setSeaState(seaState_);

    initialized_ = true;
    engine::core::Logger::info("OceanFftPlanSimulation: initialized (1024^2 x 4 cascades).");
}

// Sea State 0-10 (Beaufort-like storminess). Single shared JONSWAP:
//   U  = 10 + 1.5*s  m/s
//   F  = (300 + 60*s) km
//   Hs = min(0.0163*U*sqrt(F_km), 0.21*U^2/g)   (growth law, saturated)
// Energy scale re-derived from the zeroth spectral moment (same JONSWAP
// formulas as spectrum.comp) so sigma_total tracks Hs/4; the calibration
// anchor is the measured 0.22 <-> 3.08 m (sea state ~2).
void OceanFftPlanSimulation::setSeaState(float level) {
    seaState_ = (std::clamp)(level, 0.0f, 10.0f);
    const float g   = global_.gravity;
    const float U   = 10.0f + 1.5f * seaState_;          // m/s
    // Fetch caps at 450 km so the storm peak wavelength stays inside C1's
    // band (64-256 m) instead of escaping into C0, whose choppy lambda is
    // the weakest (research: "风暴主峰逃进 C0").
    const float Fkm = (std::min)(300.0f + 60.0f * seaState_, 450.0f);   // km
    const float F   = Fkm * 1000.0f;                     // m

    const float Hs = (std::min)(0.0163f * U * std::sqrt(Fkm),
                                0.21f * U * U / g);
    lastHs_ = Hs;   // acceptance reference for sigmaTotal_ (see refreshSpectrumMaxAbs)
    const float wp    = 22.0f * std::pow(U * F / (g * g), -0.33f);
    const float alpha = 0.076f * std::pow(g * F / (U * U), -0.22f);
    const float m0    = alpha * g * g / (5.0f * std::pow(wp, 4.0f)) * 1.53f;
    // 1.15 = m0 reference at the calibration point (0.22 <-> 3.08 m).
    const float scale = 0.22f * (Hs / 3.08f) * std::sqrt(1.15f / (std::max)(m0, 1e-6f));

    // Per-cascade energy redistribution — C3/C2 foam-carrier rebalance
    // (plan Todo 1, Metis pre-solved): the gate compares sigmaTotal =
    // sqrt(Σ_c w_c²·m0_c), the m0-WEIGHTED sum of squares (see
    // refreshSpectrumMaxAbs ~2054), against lastHs/4 x globalAmplitude.
    // Measured m0 shares are {7.9, 80.1, 11.5, 0.6}% — C1 holds ~80% of
    // the band m0, so its weight DOMINATES the gate and CANNOT be raised
    // (any C1 boost blows the relErr gate). New weights {1.0, 0.9, 1.1,
    // 1.4} are the pre-solved gate-safe set: expected relErr ≈ -6%
    // (measured value is authoritative; must stay < 0.25).
    // C3 weight 1.4 -> sigma_C3 = 0.056 x 2.46 ≈ 0.138 > 0.13, which
    // OPENS the seaGate(0.13) in assemble.comp -> foam visible at the
    // DEFAULT sea state (the whole point of this phase).
    // Do NOT re-derive the weights from Σw² — that model was falsified
    // (naive long-wave boosting raised total variance faster than Σw²
    // predicted; the old {1.29,1.01,0.65,0.57} measured relErr +0.006).
    // The fetch cap above (min(300+60s, 450) km) keeps the primary storm
    // peak in C1 — do NOT change it. Applied at the SPECTRUM level (not
    // the render-time cascade weight) so slopeData and the normal
    // lighting scale together with the geometry.
    constexpr float kCascadeScaleWeight[kCascadeCount] = {1.0f, 0.9f, 1.1f, 1.4f};
    for (int c = 0; c < kCascadeCount; ++c) {
        spectrumWindSpeed_[c * 2 + 0] = U;
        spectrumFetch_[c * 2 + 0]     = F;
        spectra_[c * 2 + 0].scale     = scale * kCascadeScaleWeight[c];
        // Swell band: swellIntensity_ (persistent member, default 0.3) of
        // the primary's energy per cascade — sigma_total grows
        // ~sqrt(1 + swellIntensity_^2) ~ 4.4% at the default, acceptable;
        // its +40-deg direction breaks the parallel-crest banding that
        // survives at high sea states. The sea-state slider never touches
        // the swell band's wind/fetch (owned by setSwellParams()).
        spectra_[c * 2 + 1].scale     = scale * kCascadeScaleWeight[c] * swellIntensity_;
    }
    markSpectrumDirty();
    engine::core::Logger::info(
        "OceanFftPlanSimulation SeaState " + std::to_string(seaState_)
        + ": U=" + std::to_string(U) + " m/s F=" + std::to_string(Fkm)
        + " km Hs=" + std::to_string(Hs) + " m scale=" + std::to_string(scale));
}

// Swell band (true low-frequency secondary spectrum): rewrites all four
// secondary slots' direction/gamma plus the shared swell wind/fetch derived
// from the target peak wavelength, and persists the intensity across
// sea-state changes (setSeaState only scales the secondary energy by
// swellIntensity_). Idempotent: every call sets the full parameter set.
void OceanFftPlanSimulation::setSwellParams(float intensity,
                                            float directionOffsetDeg,
                                            float gamma,
                                            float wavelengthM) {
    // Gravity: guard non-finite / <= 0 with the 9.81 m/s^2 fallback.
    float g = global_.gravity;
    if (!std::isfinite(g) || g <= 0.0f) {
        g = 9.81f;
    }

    // Wavelength: non-finite or < 150 m -> 300 m default, then clamped to
    // [150, 1500] m so the swell peak stays inside the C0 256-2048 m band.
    if (!std::isfinite(wavelengthM) || wavelengthM < 150.0f) {
        wavelengthM = 300.0f;
    }
    wavelengthM = (std::clamp)(wavelengthM, 150.0f, 1500.0f);

    // Inverse JONSWAP fetch derivation from the peak wavelength:
    //   omega_p = sqrt(2*pi*g / lambda),  F = (g^2 / U_swell) * (22 / omega_p)^(1/0.33)
    // For 300 m at U=5 m/s this yields F ~ 2470 km (matches the initialize()
    // default). Only the fetch is re-derived; U_swell stays kSwellWindSpeed.
    const float omegaP = std::sqrt(2.0f * 3.14159265f * g / wavelengthM);
    const float fetch  = (g * g / kSwellWindSpeed)
                         * std::pow(22.0f / omegaP, 1.0f / 0.33f);

    // Intensity: non-finite -> 0.3 default, clamped to [0, 1].
    if (!std::isfinite(intensity)) {
        intensity = 0.3f;
    }
    swellIntensity_ = (std::clamp)(intensity, 0.0f, 1.0f);

    // Peak-shape gamma: non-finite -> 7.0 default, clamped to [1, 7].
    if (!std::isfinite(gamma)) {
        gamma = 7.0f;
    }
    gamma = (std::clamp)(gamma, 1.0f, 7.0f);

    constexpr float kDegToRad = 3.14159265f / 180.0f;
    for (int c = 0; c < kCascadeCount; ++c) {
        SpectrumParams& secondary = spectra_[c * 2 + 1];
        secondary.windAngle  = kCascadeWindAngle[c] + directionOffsetDeg * kDegToRad;
        secondary.gamma      = gamma;
        spectrumWindSpeed_[c * 2 + 1] = kSwellWindSpeed;
        spectrumFetch_[c * 2 + 1]     = fetch;
    }
    markSpectrumDirty();
}

void OceanFftPlanSimulation::shutdown() {
    if (!initialized_) {
        return;
    }
    destroyTextures();
    destroySSBOs();
    if (spectrumProgram_ != 0) {
        glDeleteProgram(spectrumProgram_);
        spectrumProgram_ = 0;
    }
    if (packProgram_ != 0) {
        glDeleteProgram(packProgram_);
        packProgram_ = 0;
    }
    if (updateProgram_ != 0) {
        glDeleteProgram(updateProgram_);
        updateProgram_ = 0;
    }
    if (packDisplaceProgram_ != 0) {
        glDeleteProgram(packDisplaceProgram_);
        packDisplaceProgram_ = 0;
    }
    if (assembleProgram_ != 0) {
        glDeleteProgram(assembleProgram_);
        assembleProgram_ = 0;
    }
    if (foamSourceProgram_ != 0) {
        glDeleteProgram(foamSourceProgram_);
        foamSourceProgram_ = 0;
    }
    if (foamProgram_ != 0) {
        glDeleteProgram(foamProgram_);
        foamProgram_ = 0;
    }
    if (fftProgram_ != 0) {
        glDeleteProgram(fftProgram_);
        fftProgram_ = 0;
    }
    if (visualProgram_ != 0) {
        glDeleteProgram(visualProgram_);
        visualProgram_ = 0;
    }
    initialized_ = false;
    engine::core::Logger::info("OceanFftPlanSimulation: shutdown complete.");
}

void OceanFftPlanSimulation::update(float time, float deltaTime) {
    if (!initialized_) {
        return;
    }
    // Resource-dirty handling: recreate textures/SSBOs, then force a spectrum
    // rebuild (plan section 43).
    if (resourceDirty_) {
        destroyTextures();
        destroySSBOs();
        createTextures();
        createSSBOs();
        resourceDirty_ = false;
        spectrumDirty_ = true;
    }
    if (spectrumDirty_) {
        uploadParams();
        dispatchInitialSpectrum();      // Pass A: H0(k) into RG
        dispatchPackConjugates();       // Pass B: conj(H0(-k)) into BA
        spectrumDirty_ = false;
    }

    // Phase 6: spectrum time evolution every frame (plan section 24.2,
    // Pass 3 — after the spectrum rebuild, before the FFT passes).
    // `time` is the absolute accumulated time (seconds), so the phase is
    // always derived from an absolute timestamp (plan section 14 forbids
    // incremental phase accumulation).
    dispatchUpdateSpectrum(time, global_.timeScale);

    // Throttled debug readback (~2 Hz): the Sea-State slider rebuilds the
    // spectrum on every move; a 64 MB readback per rebuild would stutter.
    maxAbsReadTimer_ += deltaTime;
    if (maxAbsReadTimer_ >= 0.5f) {
        maxAbsReadTimer_ = 0.0f;
        refreshSpectrumMaxAbs();
    }


    // Phase 7 pipeline (plan section 24.2, Passes 3-6):
    //   pack 8 spectra into fourierData -> 2D IFFT (reuses the Phase 4/5
    //   shader, result in fftWorkB_) -> assemble into displacementFoam and
    //   slopeData -> mipmaps (plan section 30).
    if (packDisplaceProgram_ != 0 && assembleProgram_ != 0 && fftProgram_ != 0
        && foamProgram_ != 0 && foamSourceAreaTex_ != 0
        && foamTex_[0] != 0 && foamTex_[1] != 0) {
        dispatchPackDisplacements();
        runFFT2D(fourierDataTex_, fftWorkB_, kFftSize, kLog2FftSize, kPackedSlices);
        dispatchAssembleMaps();
        glMemoryBarrier(GL_TEXTURE_UPDATE_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
        glGenerateTextureMipmap(displacementFoamTex_);
        glGenerateTextureMipmap(slopeDataTex_);
        glGenerateTextureMipmap(foamDerivativesTex_);
    }

    // Phase 7 acceptance: packing/assemble diagnostics (one-shot). Must run
    // right after the pipeline: the Phase 4/5 tests below overwrite
    // fftWorkB_ with their own FFT scratch data.
    {
        static bool phase7Checked = false;
        if (!phase7Checked && packDisplaceProgram_ != 0 && assembleProgram_ != 0) {
            phase7Checked = true;
            runPhase7Check();
        }
    }

    // Phase 8 acceptance: one-shot by default. The opt-in sweep is used by
    // automated verification to rebuild and inspect every integer Sea State
    // 0..10 without adding readback stalls to normal interactive startup.
    {
        static bool phase8Checked = false;
        static const bool phase8Sweep = std::getenv("OPENGL_ENGINE_PHASE8_SWEEP") != nullptr;
        static int phase8SweepLevel = -1;
        if (phase8Sweep && initialSpectrumTex_ != 0) {
            if (phase8SweepLevel < 0) {
                phase8SweepLevel = 0;
                setSeaState(0.0f);
            } else if (phase8SweepLevel <= 10) {
                runPhase8Acceptance();
                if (phase8SweepLevel == 10) {
                    engine::core::Logger::info(
                        "OceanFftPlanSimulation phase8 SeaState 0..10 sweep complete.");
                    phase8SweepLevel = 11;
                } else {
                    ++phase8SweepLevel;
                    setSeaState(static_cast<float>(phase8SweepLevel));
                }
            }
        } else if (!phase8Checked && initialSpectrumTex_ != 0) {
            phase8Checked = true;
            runPhase8Acceptance();
        }
    }

    // Optional delayed foam readback. Triggered at a FIXED simulation time
    // (20 s), not a frame count: with the same sea state and seed the wave
    // phase at t=20 s is deterministic, so the statistics are reproducible
    // across runs (a frame-count trigger samples different wave phases each
    // run because the startup acceptance tests take variable wall time).
    {
        static const bool foamDiagnostics =
            std::getenv("OPENGL_ENGINE_FOAM_DIAGNOSTICS") != nullptr;
        static bool foamChecked = false;
        static float foamDiagnosticTime = 0.0f;
        if (foamDiagnostics && !foamChecked) {
            foamDiagnosticTime += (std::max)(deltaTime, 0.0f);
            if (foamDiagnosticTime >= 20.0f) {
                foamChecked = true;
                runFoamAcceptance();
            }
        }
    }

    // Phase 4 acceptance: single-frequency inverse-FFT test (one-shot).
    {
        static bool fftTested = false;
        if (!fftTested && fftProgram_ != 0) {
            fftTested = true;
            runSingleFrequencyTest();
        }
    }

    // Phase 5 acceptance: general CPU-vs-GPU 2D IFFT test (one-shot).
    {
        static bool generalTested = false;
        if (!generalTested && fftProgram_ != 0) {
            generalTested = true;
            runGeneralFftTest();
        }
    }

    // Phase 6 acceptance: time-evolution test (one-shot).
    {
        static bool evolutionTested = false;
        if (!evolutionTested && updateProgram_ != 0) {
            evolutionTested = true;
            runTimeEvolutionTest();
        }
    }

    // Phase 1/2 visualization: copy each cascade layer into its own RGBA8 2D
    // visual texture. uMode=4 (jet pseudo-color of sqrt-compressed |h0|)
    // makes the energy ring clearly visible. The gain is normalized per
    // cascade to its peak |H0| (spectrumMaxAbs_, refreshed on every spectrum
    // rebuild): sqrt(|H| * uScale) maps the strongest texel to 1.0 (red) and
    // the empty background to 0, so the ring is visible at any energy scale.
    // Plan section 44 prescribes grayscale log for the official debug modes;
    // the pseudo-color mode is an extra convenience.
    if (visualProgram_ != 0 && initialSpectrumTex_ != 0) {
        glUseProgram(visualProgram_);
        glUniform1i(glGetUniformLocation(visualProgram_, "uSize"), kFftSize);
        glUniform1i(glGetUniformLocation(visualProgram_, "uMode"), 4);
        // Each cascade's wavenumber band is a ring around the texture
        // center; zoom the central region so the energy ring fills the
        // debug view instead of being a single dot. C3's band now reaches
        // k=12.57 (texel radius 64), so it needs a much wider crop.
        glBindImageTexture(0, initialSpectrumTex_, 0, GL_TRUE, 0,
                           GL_READ_ONLY, GL_RGBA32F);
        for (int c = 0; c < kCascadeCount; ++c) {
            if (spectrumVisualTex_[c] == 0) {
                continue;
            }
            glUniform1i(glGetUniformLocation(visualProgram_, "uLayer"), c);
            glUniform1i(glGetUniformLocation(visualProgram_, "uCropHalf"),
                        (c == 3) ? 72 : 16);
            glUniform1f(glGetUniformLocation(visualProgram_, "uScale"),
                        1.0f / (std::max)(spectrumMaxAbs_[c], 1e-12f));
            glBindImageTexture(1, spectrumVisualTex_[c], 0, GL_FALSE, 0,
                               GL_WRITE_ONLY, GL_RGBA8);
            glDispatchCompute(kFftSize / 8, kFftSize / 8, 1);
        }
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
        glUseProgram(0);
    }

    // Phase 6 visualization: the time-evolved spectrum (H(k,t)) copied into
    // its own RGBA8 textures per cascade. H(k,t) is a two-term sum
    // (H0 e^{i phi} + conj(H0(-k)) e^{-i phi}), so its peak can reach ~2x
    // the initial |H0|; the gain is normalized accordingly so the animated
    // ring stays visible as the phase rotates.
    if (visualProgram_ != 0 && animatedSpectrumTex_ != 0) {
        glUseProgram(visualProgram_);
        glUniform1i(glGetUniformLocation(visualProgram_, "uSize"), kFftSize);
        glUniform1i(glGetUniformLocation(visualProgram_, "uMode"), 4);
        glBindImageTexture(0, animatedSpectrumTex_, 0, GL_TRUE, 0,
                           GL_READ_ONLY, GL_RGBA32F);
        for (int c = 0; c < kCascadeCount; ++c) {
            if (animatedVisualTex_[c] == 0) {
                continue;
            }
            glUniform1i(glGetUniformLocation(visualProgram_, "uLayer"), c);
            glUniform1i(glGetUniformLocation(visualProgram_, "uCropHalf"),
                        (c == 3) ? 72 : 16);
            glUniform1f(glGetUniformLocation(visualProgram_, "uScale"),
                        1.0f / (2.0f * (std::max)(spectrumMaxAbs_[c], 1e-12f)));
            glBindImageTexture(1, animatedVisualTex_[c], 0, GL_FALSE, 0,
                               GL_WRITE_ONLY, GL_RGBA8);
            glDispatchCompute(kFftSize / 8, kFftSize / 8, 1);
        }
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
        glUseProgram(0);
    }

    // Phase 7 field visualizations (plan section 45: "每个字段可单独显示").
    // Centered-gray display of one spatial field per RGBA8 texture, for two
    // cascade sets: {cascade 0 (long waves), cascade 3 (short waves)}.
    // Gain = 2/peak: a field's typical 1-sigma range maps to roughly half
    // the gray scale (peak normalization alone compresses the waves into
    // near-flat gray). Dxx/Dzz/Dxz are read straight from the raw IFFT
    // output (fftWorkB_); the rearrangement factor does not change their abs.
    {
        struct FieldViewSpec {
            int   src;       // 0=displacementFoam 1=slopeData 2=fftWorkB_
            int   layerOff;  // layer = cascade*2 + layerOff
            int   channel;
        };
        const FieldViewSpec specs[kFieldCount] = {
            {0, 0, 0},   // Dx
            {0, 0, 1},   // Dy
            {0, 0, 2},   // Dz
            {1, 0, 0},   // Sx
            {1, 0, 1},   // Sz
            {2, 1, 2},   // Dxx
            {2, 1, 3},   // Dzz
            {2, 0, 3},   // Dxz
        };
        const int cascadeSets[kCascadeSetCount] = {0, 3};
        if (visualProgram_ != 0) {
            glUseProgram(visualProgram_);
            glUniform1i(glGetUniformLocation(visualProgram_, "uSize"), kFftSize);
            glUniform1i(glGetUniformLocation(visualProgram_, "uMode"), 3);  // centered gray
            glUniform1i(glGetUniformLocation(visualProgram_, "uCropHalf"), 0);  // full-size field
            for (int cs = 0; cs < kCascadeSetCount; ++cs) {
                const int c = cascadeSets[cs];
                for (int f = 0; f < kFieldCount; ++f) {
                    const unsigned int texId = fieldVisualTex_[cs * kFieldCount + f];
                    if (texId == 0) {
                        continue;
                    }
                    const FieldViewSpec& s = specs[f];
                    const unsigned int srcTex = (s.src == 0) ? displacementFoamTex_
                                                : (s.src == 1) ? slopeDataTex_
                                                               : fftWorkB_;
                    if (srcTex == 0) {
                        continue;
                    }
                    const GLenum fmt = (s.src == 0) ? GL_RGBA16F
                                       : (s.src == 1) ? GL_RG16F
                                                      : GL_RGBA32F;
                    glBindImageTexture(0, srcTex, 0, GL_TRUE, 0,
                                       GL_READ_ONLY, fmt);
                    glUniform1i(glGetUniformLocation(visualProgram_, "uLayer"),
                                (s.src == 1) ? c : c * 2 + s.layerOff);
                    glUniform1i(glGetUniformLocation(visualProgram_, "uChannel"), s.channel);
                    glUniform1f(glGetUniformLocation(visualProgram_, "uScale"),
                                2.0f / (std::max)(fieldMaxAll_[c][f], 1e-12f));
                    glBindImageTexture(1, texId, 0, GL_FALSE, 0,
                                       GL_WRITE_ONLY, GL_RGBA8);
                    glDispatchCompute(kFftSize / 8, kFftSize / 8, 1);
                }
            }
            glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
            glUseProgram(0);
        }
    }
}

// ---------------------------------------------------------------------------
// Resources
// ---------------------------------------------------------------------------

void OceanFftPlanSimulation::createTextures() {
    const int size = kFftSize;

    // --- initialSpectrum: 1024x1024x4 RGBA32F (plan 3.1) -------------------
    glGenTextures(1, &initialSpectrumTex_);
    glBindTexture(GL_TEXTURE_2D_ARRAY, initialSpectrumTex_);
    glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA32F, size, size, kCascadeCount);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);

    // --- fourierData: 1024x1024x8 RGBA32F (plan 3.2) -----------------------
    glGenTextures(1, &fourierDataTex_);
    glBindTexture(GL_TEXTURE_2D_ARRAY, fourierDataTex_);
    glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA32F, size, size, kPackedSlices);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);

    // --- displacementFoam: 1024x1024x4 RGBA16F + mip chain (plan 3.3) ------
    glGenTextures(1, &displacementFoamTex_);
    glBindTexture(GL_TEXTURE_2D_ARRAY, displacementFoamTex_);
    const int mipLevels = 1 + static_cast<int>(std::floor(std::log2(static_cast<double>(size))));
    glTexStorage3D(GL_TEXTURE_2D_ARRAY, mipLevels, GL_RGBA16F, size, size, kCascadeCount);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);

    // --- slopeData: 1024x1024x4 RG16F + mip chain (plan 3.4) ---------------
    glGenTextures(1, &slopeDataTex_);
    glBindTexture(GL_TEXTURE_2D_ARRAY, slopeDataTex_);
    glTexStorage3D(GL_TEXTURE_2D_ARRAY, mipLevels, GL_RG16F, size, size, kCascadeCount);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);

    // Birth source and 3D surface area, written once before foam substeps.
    glGenTextures(1, &foamSourceAreaTex_);
    glBindTexture(GL_TEXTURE_2D_ARRAY, foamSourceAreaTex_);
    glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA16F, size, size, kCascadeCount);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);

    // --- foam ping-pong: RGBA32F retains small deposits during substeps ---
    // Nested non-periodic grids. R=active density, G=surface area, B=residual age moment,
    // A=residual. Render samples mips; foam integration reads level 0 only.
    auto createFoamTex = [&](unsigned int& tex) {
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D_ARRAY, tex);
        glTexStorage3D(GL_TEXTURE_2D_ARRAY, mipLevels, GL_RGBA32F, size, size, kCascadeCount);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
    };
    createFoamTex(foamTex_[0]);
    createFoamTex(foamTex_[1]);
    foamIndex_ = 0;

    constexpr float gridLengths[4] = {4096.0f, 1024.0f, 256.0f, 64.0f};
    for (int c = 0; c < 4; ++c) {
        foamGrids_[c] = glm::vec3(-0.5f * gridLengths[c], -0.5f * gridLengths[c], gridLengths[c]);
        previousFoamGrids_[c] = foamGrids_[c];
    }

    // --- combined-foam derivative bands: 1024x1024x4 RGBA16F (plan 3.5) -------------------------
    glGenTextures(1, &foamDerivativesTex_);
    glBindTexture(GL_TEXTURE_2D_ARRAY, foamDerivativesTex_);
    glTexStorage3D(GL_TEXTURE_2D_ARRAY, mipLevels, GL_RGBA16F, size, size, kCascadeCount);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);

    // --- animatedSpectrum: 1024x1024x4 RGBA32F (Phase 6, H(k,t)) -----------
    // Intermediate output of the time-evolution pass (plan section 24.2
    // Pass 3). One layer per cascade; RG = H(k,t), BA unused (0).
    glGenTextures(1, &animatedSpectrumTex_);
    glBindTexture(GL_TEXTURE_2D_ARRAY, animatedSpectrumTex_);
    glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA32F, size, size, kCascadeCount);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);

    // --- spectrumVisual: one RGBA8 2D copy per cascade for the debug view ---
    auto createVisualTex = [&](unsigned int& tex) {
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, size, size);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);
    };
    for (int c = 0; c < kCascadeCount; ++c) {
        createVisualTex(spectrumVisualTex_[c]);
        createVisualTex(animatedVisualTex_[c]);
    }
    // Phase 7: one RGBA8 debug texture per packed spatial field per cascade
    // set (8 fields x {cascade 0, cascade 3}).
    for (int f = 0; f < kFieldCount * kCascadeSetCount; ++f) {
        createVisualTex(fieldVisualTex_[f]);
    }

    // Zero-fill the array textures so the first frame is well-defined before
    // Phase 2's spectrum generation writes into them. The upload buffers must
    // be large enough for the deepest array:
    //   - zeros   (GL_RGBA upload):  texels * 4 * kPackedSlices (8 layers)
    //   - zerosRg (GL_RG upload):    texels * 2 * kCascadeCount (4 layers)
    // A too-small buffer makes glTexSubImage3D read out of bounds -> crash.
    {
        const size_t texelsPerLayer = static_cast<size_t>(size) * size;
        const std::vector<float> zeros(texelsPerLayer * 4 * kPackedSlices, 0.0f);
        const std::vector<float> zerosRg(texelsPerLayer * 2 * kCascadeCount, 0.0f);

        auto zeroFill = [&](unsigned int tex, int layers) {
            glBindTexture(GL_TEXTURE_2D_ARRAY, tex);
            glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, 0, size, size, layers,
                            GL_RGBA, GL_FLOAT, zeros.data());
        };

        zeroFill(initialSpectrumTex_, kCascadeCount);
        zeroFill(fourierDataTex_, kPackedSlices);
        zeroFill(animatedSpectrumTex_, kCascadeCount);
        zeroFill(displacementFoamTex_, kCascadeCount);
        zeroFill(foamDerivativesTex_, kCascadeCount);

        glBindTexture(GL_TEXTURE_2D_ARRAY, slopeDataTex_);
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, 0, size, size, kCascadeCount,
                        GL_RG, GL_FLOAT, zerosRg.data());
        // Mandatory zero-fill: glTexStorage3D leaves texture content
        // undefined; NaN foam on frame 1 would poison the advection
        // feedback loop. RGBA upload (zeros buffer) — the foam texture
        // carries foam + displacement in texels.
        glBindTexture(GL_TEXTURE_2D_ARRAY, foamTex_[0]);
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, 0, size, size, kCascadeCount,
                        GL_RGBA, GL_FLOAT, zeros.data());
        glBindTexture(GL_TEXTURE_2D_ARRAY, foamTex_[1]);
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, 0, size, size, kCascadeCount,
                        GL_RGBA, GL_FLOAT, zeros.data());
        glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
    }

    // --- Phase 4/5 FFT work area: two 8-layer RGBA32F buffers ---------------
    // The 2D FFT runs over all 8 packed layers at once (plan section 19:
    // dispatch z = 8). Small-size acceptance tests (N=8/16/32) reuse the
    // top-left NxN region of the same textures with layers = kPackedSlices.
    auto createFftWork = [&](unsigned int& tex) {
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D_ARRAY, tex);
        glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA32F, size, size, kPackedSlices);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
    };
    createFftWork(fftWorkA_);
    createFftWork(fftWorkB_);

    checkResources();
}

void OceanFftPlanSimulation::destroyTextures() {
    for (unsigned int tex : spectrumVisualTex_) {
        if (tex != 0) {
            glDeleteTextures(1, &tex);
        }
    }
    for (unsigned int tex : animatedVisualTex_) {
        if (tex != 0) {
            glDeleteTextures(1, &tex);
        }
    }
    for (unsigned int tex : fieldVisualTex_) {
        if (tex != 0) {
            glDeleteTextures(1, &tex);
        }
    }
    const unsigned int textures[] = {
        initialSpectrumTex_, fourierDataTex_, animatedSpectrumTex_,
        displacementFoamTex_, slopeDataTex_, foamDerivativesTex_, fftWorkA_, fftWorkB_,
        foamTex_[0], foamTex_[1], foamSourceAreaTex_};
    for (const unsigned int tex : textures) {
        if (tex != 0) {
            glDeleteTextures(1, &tex);
        }
    }
    initialSpectrumTex_  = 0;
    fourierDataTex_      = 0;
    animatedSpectrumTex_ = 0;
    displacementFoamTex_ = 0;
    slopeDataTex_        = 0;
    foamDerivativesTex_        = 0;
    fftWorkA_            = 0;
    fftWorkB_            = 0;
    foamSourceAreaTex_   = 0;
    foamTex_[0]          = 0;
    foamTex_[1]          = 0;
    foamIndex_           = 0;
    for (unsigned int& tex : spectrumVisualTex_) {
        tex = 0;
    }
    for (unsigned int& tex : animatedVisualTex_) {
        tex = 0;
    }
    for (unsigned int& tex : fieldVisualTex_) {
        tex = 0;
    }
}

void OceanFftPlanSimulation::createSSBOs() {
    // --- Spectrum params SSBO: 8 * 32 bytes (plan 3.6) ---------------------
    glGenBuffers(1, &paramsSSBO_);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, paramsSSBO_);
    glBufferData(GL_SHADER_STORAGE_BUFFER,
                 static_cast<GLsizeiptr>(kSpectraCount * sizeof(SpectrumParams)),
                 spectra_, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    // --- Global params SSBO -------------------------------------------------
    glGenBuffers(1, &globalSSBO_);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, globalSSBO_);
    glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(GlobalParams), &global_, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    // --- Cascade params SSBO ------------------------------------------------
    glGenBuffers(1, &cascadeSSBO_);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, cascadeSSBO_);
    glBufferData(GL_SHADER_STORAGE_BUFFER,
                 static_cast<GLsizeiptr>(kCascadeCount * sizeof(CascadeParams)),
                 cascades_, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    // --- Foam params SSBO ---------------------------------------------------
    glGenBuffers(1, &foamSSBO_);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, foamSSBO_);
    glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(FoamParams), &foam_, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    // --- Render params SSBO --------------------------------------------------
    glGenBuffers(1, &renderSSBO_);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, renderSSBO_);
    glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(RenderParams), &render_, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
}

void OceanFftPlanSimulation::destroySSBOs() {
    const unsigned int buffers[] = {
        paramsSSBO_, globalSSBO_, cascadeSSBO_, foamSSBO_, renderSSBO_};
    for (const unsigned int buf : buffers) {
        if (buf != 0) {
            glDeleteBuffers(1, &buf);
        }
    }
    paramsSSBO_  = 0;
    globalSSBO_  = 0;
    cascadeSSBO_ = 0;
    foamSSBO_    = 0;
    renderSSBO_  = 0;
}

void OceanFftPlanSimulation::uploadParams() {
    if (paramsSSBO_ == 0) {
        return;
    }
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, paramsSSBO_);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0,
                    static_cast<GLsizeiptr>(kSpectraCount * sizeof(SpectrumParams)),
                    spectra_);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, globalSSBO_);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof(GlobalParams), &global_);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, cascadeSSBO_);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0,
                    static_cast<GLsizeiptr>(kCascadeCount * sizeof(CascadeParams)),
                    cascades_);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, foamSSBO_);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof(FoamParams), &foam_);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, renderSSBO_);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof(RenderParams), &render_);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
}

bool OceanFftPlanSimulation::checkResources() const {
    bool ok = true;

    auto checkTexture = [&ok](const char* name, unsigned int tex, int width, int height, int layers, GLenum internalFormat) {
        if (tex == 0) {
            engine::core::Logger::error(std::string("OceanFftPlanSimulation: ") + name + " is 0");
            ok = false;
            return;
        }
        GLint w = 0, h = 0, l = 0, f = 0;
        glBindTexture(GL_TEXTURE_2D_ARRAY, tex);
        glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY, 0, GL_TEXTURE_WIDTH, &w);
        glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY, 0, GL_TEXTURE_HEIGHT, &h);
        glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY, 0, GL_TEXTURE_DEPTH, &l);
        glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY, 0, GL_TEXTURE_INTERNAL_FORMAT, &f);
        glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
        if (w != width || h != height || l != layers || f != static_cast<GLint>(internalFormat)) {
            engine::core::Logger::error(
                std::string("OceanFftPlanSimulation: ") + name + " mismatch (got "
                + std::to_string(w) + "x" + std::to_string(h) + "x" + std::to_string(l)
                + " fmt=" + std::to_string(f) + ")");
            ok = false;
        }
    };

    checkTexture("initialSpectrum", initialSpectrumTex_, kFftSize, kFftSize, kCascadeCount, GL_RGBA32F);
    checkTexture("fourierData",     fourierDataTex_,     kFftSize, kFftSize, kPackedSlices, GL_RGBA32F);
    checkTexture("animatedSpectrum", animatedSpectrumTex_, kFftSize, kFftSize, kCascadeCount, GL_RGBA32F);
    checkTexture("displacementFoam", displacementFoamTex_, kFftSize, kFftSize, kCascadeCount, GL_RGBA16F);
    checkTexture("slopeData",       slopeDataTex_,       kFftSize, kFftSize, kCascadeCount, GL_RG16F);
    checkTexture("foamA",           foamTex_[0],         kFftSize, kFftSize, kCascadeCount, GL_RGBA32F);
    checkTexture("foamB",           foamTex_[1],         kFftSize, kFftSize, kCascadeCount, GL_RGBA32F);
    checkTexture("foamSourceArea", foamSourceAreaTex_, kFftSize, kFftSize, kCascadeCount, GL_RGBA16F);
    checkTexture("foamDerivatives", foamDerivativesTex_,       kFftSize, kFftSize, kCascadeCount, GL_RGBA16F);

    const GLenum err = glGetError();
    if (err != GL_NO_ERROR) {
        engine::core::Logger::error("OceanFftPlanSimulation: GL error 0x" + std::to_string(err));
        ok = false;
    }
    return ok;
}

void OceanFftPlanSimulation::buildVisualProgram() {
    // Debug visualization compute shader: copies a spectrum layer into the
    // RGBA8 spectrumVisual texture using a log scale (plan section 44).
    const auto visPath = engine::core::Paths::shader("scene/ocean_fft_visual.comp");
    const unsigned int cs = compileCompute(visPath);
    if (cs == 0) {
        return;
    }
    visualProgram_ = glCreateProgram();
    glAttachShader(visualProgram_, cs);
    glLinkProgram(visualProgram_);

    int ok = 0;
    glGetProgramiv(visualProgram_, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(visualProgram_, sizeof(log), nullptr, log);
        engine::core::Logger::error(std::string("OceanFftPlanSimulation visual program link error: ") + log);
        glDeleteProgram(visualProgram_);
        visualProgram_ = 0;
    }
    glDeleteShader(cs);
}

void OceanFftPlanSimulation::buildSpectrumProgram() {
    // Phase 2: initial JONSWAP spectrum generation (Pass A).
    const auto path = engine::core::Paths::shader("scene/ocean_fft_plan_spectrum.comp");
    const unsigned int cs = compileCompute(path);
    if (cs == 0) {
        return;
    }
    spectrumProgram_ = glCreateProgram();
    glAttachShader(spectrumProgram_, cs);
    glLinkProgram(spectrumProgram_);

    int ok = 0;
    glGetProgramiv(spectrumProgram_, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(spectrumProgram_, sizeof(log), nullptr, log);
        engine::core::Logger::error(std::string("OceanFftPlanSimulation spectrum program link error: ") + log);
        glDeleteProgram(spectrumProgram_);
        spectrumProgram_ = 0;
    }
    glDeleteShader(cs);
}

void OceanFftPlanSimulation::buildPackProgram() {
    // Phase 3: Hermitian conjugate packing (Pass B).
    const auto path = engine::core::Paths::shader("scene/ocean_fft_plan_pack.comp");
    const unsigned int cs = compileCompute(path);
    if (cs == 0) {
        return;
    }
    packProgram_ = glCreateProgram();
    glAttachShader(packProgram_, cs);
    glLinkProgram(packProgram_);

    int ok = 0;
    glGetProgramiv(packProgram_, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(packProgram_, sizeof(log), nullptr, log);
        engine::core::Logger::error(std::string("OceanFftPlanSimulation pack program link error: ") + log);
        glDeleteProgram(packProgram_);
        packProgram_ = 0;
    }
    glDeleteShader(cs);
}

void OceanFftPlanSimulation::buildUpdateProgram() {
    // Phase 6: spectrum time evolution (Pass 3, plan section 14).
    const auto path = engine::core::Paths::shader("scene/ocean_fft_plan_update.comp");
    const unsigned int cs = compileCompute(path);
    if (cs == 0) {
        return;
    }
    updateProgram_ = glCreateProgram();
    glAttachShader(updateProgram_, cs);
    glLinkProgram(updateProgram_);

    int ok = 0;
    glGetProgramiv(updateProgram_, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(updateProgram_, sizeof(log), nullptr, log);
        engine::core::Logger::error(std::string("OceanFftPlanSimulation update program link error: ") + log);
        glDeleteProgram(updateProgram_);
        updateProgram_ = 0;
    }
    glDeleteShader(cs);
}

void OceanFftPlanSimulation::buildPackDisplaceProgram() {
    // Phase 7: pack displacement/slope/derivative spectra into fourierData
    // (plan sections 15-18).
    const auto path = engine::core::Paths::shader("scene/ocean_fft_plan_packdisplace.comp");
    const unsigned int cs = compileCompute(path);
    if (cs == 0) {
        return;
    }
    packDisplaceProgram_ = glCreateProgram();
    glAttachShader(packDisplaceProgram_, cs);
    glLinkProgram(packDisplaceProgram_);

    int ok = 0;
    glGetProgramiv(packDisplaceProgram_, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(packDisplaceProgram_, sizeof(log), nullptr, log);
        engine::core::Logger::error(std::string("OceanFftPlanSimulation packDisplace program link error: ") + log);
        glDeleteProgram(packDisplaceProgram_);
        packDisplaceProgram_ = 0;
    }
    glDeleteShader(cs);
}

void OceanFftPlanSimulation::buildAssembleProgram() {
    // Phase 7: decode the IFFT output into displacementFoam + slopeData
    // (plan sections 23, 25-28).
    const auto path = engine::core::Paths::shader("scene/ocean_fft_plan_assemble.comp");
    const unsigned int cs = compileCompute(path);
    if (cs == 0) {
        return;
    }
    assembleProgram_ = glCreateProgram();
    glAttachShader(assembleProgram_, cs);
    glLinkProgram(assembleProgram_);

    int ok = 0;
    glGetProgramiv(assembleProgram_, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(assembleProgram_, sizeof(log), nullptr, log);
        engine::core::Logger::error(std::string("OceanFftPlanSimulation assemble program link error: ") + log);
        glDeleteProgram(assembleProgram_);
        assembleProgram_ = 0;
    }
    glDeleteShader(cs);
}

void OceanFftPlanSimulation::buildFoamProgram() {
    // Material foam birth, aging and conservative spatial spread.
    const auto path = engine::core::Paths::shader("scene/ocean_fft_plan_foam.comp");
    const unsigned int cs = compileCompute(path);
    if (cs == 0) {
        return;
    }
    foamProgram_ = glCreateProgram();
    glAttachShader(foamProgram_, cs);
    glLinkProgram(foamProgram_);

    int ok = 0;
    glGetProgramiv(foamProgram_, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(foamProgram_, sizeof(log), nullptr, log);
        engine::core::Logger::error(std::string("OceanFftPlanSimulation foam program link error: ") + log);
        glDeleteProgram(foamProgram_);
        foamProgram_ = 0;
    }
    glDeleteShader(cs);
}

void OceanFftPlanSimulation::buildFoamSourceProgram() {
    // Material foam birth, aging and conservative spatial spread.
    const auto path = engine::core::Paths::shader("scene/ocean_fft_plan_foam_source.comp");
    const unsigned int cs = compileCompute(path);
    if (cs == 0) {
        return;
    }
    foamSourceProgram_ = glCreateProgram();
    glAttachShader(foamSourceProgram_, cs);
    glLinkProgram(foamSourceProgram_);

    int ok = 0;
    glGetProgramiv(foamSourceProgram_, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(foamSourceProgram_, sizeof(log), nullptr, log);
        engine::core::Logger::error(std::string("OceanFftPlanSimulation foam source program link error: ") + log);
        glDeleteProgram(foamSourceProgram_);
        foamSourceProgram_ = 0;
    }
    glDeleteShader(cs);
}

void OceanFftPlanSimulation::buildFftProgram() {
    // Phase 4: one-dimensional inverse FFT (plan sections 19-21).
    const auto path = engine::core::Paths::shader("scene/ocean_fft_plan_fft.comp");
    const unsigned int cs = compileCompute(path);
    if (cs == 0) {
        return;
    }
    fftProgram_ = glCreateProgram();
    glAttachShader(fftProgram_, cs);
    glLinkProgram(fftProgram_);

    int ok = 0;
    glGetProgramiv(fftProgram_, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(fftProgram_, sizeof(log), nullptr, log);
        engine::core::Logger::error(std::string("OceanFftPlanSimulation fft program link error: ") + log);
        glDeleteProgram(fftProgram_);
        fftProgram_ = 0;
    }
    glDeleteShader(cs);
}

// Run a full 2D inverse FFT over `layers` layers of src into dst.
// Pipeline: horizontal pass (all rows), then vertical pass (all columns).
// Both passes use uNormalize = 1/N, so the total scale is 1/N^2 (plan §22).
// size must be a power of two in [8, 1024]; the shader keeps shared memory at
// the full 1024 so any smaller N uses the same compiled program.
void OceanFftPlanSimulation::runFFT2D(unsigned int src, unsigned int dst,
                                      int size, int log2, int layers) {
    if (fftProgram_ == 0 || src == 0 || dst == 0 || fftWorkA_ == 0 || fftWorkB_ == 0) {
        return;
    }
    if (size < 8 || size > kFftSize || (size & (size - 1)) != 0) {
        engine::core::Logger::error(
            "OceanFftPlanSimulation runFFT2D: invalid size " + std::to_string(size));
        return;
    }
    const float invN = 1.0f / static_cast<float>(size);

    // Horizontal pass: src -> workA (normalize by 1/N).
    {
        glUseProgram(fftProgram_);
        glUniform1i(glGetUniformLocation(fftProgram_, "uSize"),     size);
        glUniform1i(glGetUniformLocation(fftProgram_, "uLog2Size"), log2);
        glUniform1i(glGetUniformLocation(fftProgram_, "uAxis"),     0);
        glUniform1f(glGetUniformLocation(fftProgram_, "uNormalize"), invN);
        glBindImageTexture(0, src,      0, GL_TRUE, 0, GL_READ_ONLY,  GL_RGBA32F);
        glBindImageTexture(1, fftWorkA_, 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA32F);
        glDispatchCompute(1, size, layers);   // one row per workgroup
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
        glUseProgram(0);
    }

    // Vertical pass: workA -> dst (normalize by 1/N).
    {
        glUseProgram(fftProgram_);
        glUniform1i(glGetUniformLocation(fftProgram_, "uSize"),     size);
        glUniform1i(glGetUniformLocation(fftProgram_, "uLog2Size"), log2);
        glUniform1i(glGetUniformLocation(fftProgram_, "uAxis"),     1);
        glUniform1f(glGetUniformLocation(fftProgram_, "uNormalize"), invN);
        glBindImageTexture(0, fftWorkA_, 0, GL_TRUE, 0, GL_READ_ONLY,  GL_RGBA32F);
        glBindImageTexture(1, dst,       0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA32F);
        glDispatchCompute(1, size, layers);   // one column per workgroup
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
        glUseProgram(0);
    }
}

// Phase 4 acceptance test (plan §45): write a single Hermitian frequency
// mode, run the 2D inverse FFT, and verify the result is a regular sine wave
// along the mode's direction with no checkerboard, no transpose, and correct
// amplitude (1/N^2 normalization).
void OceanFftPlanSimulation::runSingleFrequencyTest() {
    if (fftProgram_ == 0 || fftWorkA_ == 0 || fftWorkB_ == 0) {
        return;
    }

    engine::core::Logger::info("OceanFftPlanSimulation: single-frequency FFT test begin.");

    // Mode (kx, ky) with a Hermitian pair so the spatial result is real.
    // Using kx=5, ky=3 (diagonal direction) verifies transpose correctness.
    const int kx = 5;
    const int ky = 3;

    // --- Set up the frequency-domain input in fftWorkA_ (layer 0) ----------
    {
        std::vector<float> data(static_cast<size_t>(kFftSize) * kFftSize * 4, 0.0f);
        const int half = kFftSize / 2;

        auto index = [&](int x, int y) -> size_t {
            return (static_cast<size_t>(y) * kFftSize + x) * 4;
        };

        // H(k) = 1 at (+kx,+ky), H(-k) = 1 (real Hermitian) at the mirror.
        // With the zero-centered frequency grid, texel(x,y) holds k=(x-half, y-half).
        const int x0 = (kx + half) % kFftSize;
        const int y0 = (ky + half) % kFftSize;
        const int x1 = (-kx + half + kFftSize) % kFftSize;
        const int y1 = (-ky + half + kFftSize) % kFftSize;

        data[index(x0, y0) + 0] = 1.0f;   // Re
        data[index(x0, y0) + 1] = 0.0f;   // Im
        data[index(x1, y1) + 0] = 1.0f;   // Re (mirror)
        data[index(x1, y1) + 1] = 0.0f;   // Im

        glBindTexture(GL_TEXTURE_2D_ARRAY, fftWorkA_);
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, 0,
                        kFftSize, kFftSize, 1,
                        GL_RGBA, GL_FLOAT, data.data());
        glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
    }

    // --- Run the 2D inverse FFT: workA -> workB -----------------------------
    runFFT2D(fftWorkA_, fftWorkB_, kFftSize, kLog2FftSize, 1);

    // --- Read back and verify -------------------------------------------------
    {
        std::vector<float> out(static_cast<size_t>(kFftSize) * kFftSize * 4, 0.0f);
        glGetTextureSubImage(fftWorkB_, 0, 0, 0, 0,
                             kFftSize, kFftSize, 1,
                             GL_RGBA, GL_FLOAT,
                             static_cast<GLsizei>(out.size() * sizeof(float)),
                             out.data());

        // Expected: h(x,y) = (1/N^2) * [e^{i(kx*x+ky*y)} + e^{-i(kx*x+ky*y)}]
        //          = (2/N^2) * cos(2pi*(kx*x+ky*y)/N).
        // The spectrum is zero-centered (texel N/2 holds k=0), so the raw
        // IFFT output carries the checkerboard factor (-1)^(x+y) (plan §23).
        // It is cancelled later in AssembleMaps, so the test verifies against
        // the actual raw IFFT output including that factor.
        double maxErr = 0.0;
        double maxAmp = 0.0;
        double maxImag = 0.0;
        for (int y = 0; y < kFftSize; ++y) {
            for (int x = 0; x < kFftSize; ++x) {
                const size_t i = (static_cast<size_t>(y) * kFftSize + x) * 4;
                const float re = out[i + 0];
                const float im = out[i + 1];
                const float angle = 6.283185307179586
                                  * (static_cast<float>(kx) * x + static_cast<float>(ky) * y)
                                  / static_cast<float>(kFftSize);
                const int checker = ((x + y) & 1) ? -1 : 1;
                const float expected = checker * 2.0f / static_cast<float>(kFftSize * kFftSize)
                                     * std::cos(angle);
                maxErr  = (std::max)(maxErr, std::abs(static_cast<double>(re - expected)));
                maxAmp  = (std::max)(maxAmp, std::abs(static_cast<double>(re)));
                maxImag = (std::max)(maxImag, std::abs(static_cast<double>(im)));
            }
        }

        // Dispatch-execution guard: if the compute dispatch silently failed
        // (e.g. invalid program, GL error), the buffer stays all-zero. That
        // would trivially pass the maxErr check (|0 - expected| ~ 2/N^2), so
        // also require the measured peak amplitude to reach at least half of
        // the expected 2/N^2. maxAmp == 0 then reports FAIL instead of PASS.
        const double ampRef = 2.0 / (static_cast<double>(kFftSize) * kFftSize);
        const bool ampOk = maxAmp >= 0.5 * ampRef;

        engine::core::Logger::info(
            "OceanFftPlanSimulation single-freq: maxAmp=" + std::to_string(maxAmp)
            + " maxImag=" + std::to_string(maxImag)
            + " maxErr=" + std::to_string(maxErr)
            + (maxErr < 1e-3 && ampOk ? " PASS" : " FAIL")
            + (ampOk ? "" : " (dispatch-check: maxAmp too small)"));
    }
}

// Phase 5 acceptance test (plan section 45 / 46.5): compare the GPU 2D
// inverse FFT against a CPU naive IDFT reference on small sizes first
// (N = 8, 16, 32), then verify N = 1024 against an analytic multi-mode
// signal. All 8 packed layers are exercised so layer indexing is covered.
void OceanFftPlanSimulation::runGeneralFftTest() {
    if (fftProgram_ == 0 || fftWorkA_ == 0 || fftWorkB_ == 0) {
        return;
    }

    engine::core::Logger::info("OceanFftPlanSimulation: general 2D IFFT test begin.");

    constexpr int kTestSizes[] = {8, 16, 32};
    bool allSmallPass = true;

    std::mt19937 rng(20260803u);
    auto uniform = [&rng]() -> float {
        return static_cast<float>(static_cast<double>(rng() & 0xFFFFu) / 65535.0) * 2.0f - 1.0f;
    };

    auto runSize = [&](int n, const std::vector<float>& refIn,
                       std::vector<float>& refOut, int layers) {
        // Upload the NxN input (all requested layers) into fftWorkA_.
        const size_t texels = static_cast<size_t>(n) * n;
        std::vector<float> upload(texels * 4 * kPackedSlices, 0.0f);
        for (int l = 0; l < layers; ++l) {
            for (int i = 0; i < static_cast<int>(texels); ++i) {
                const size_t src = static_cast<size_t>(i) * 4;
                const size_t dst = (static_cast<size_t>(i) * 4) + static_cast<size_t>(l) * texels * 4;
                upload[dst + 0] = refIn[src + 0];
                upload[dst + 1] = refIn[src + 1];
                upload[dst + 2] = refIn[src + 2];
                upload[dst + 3] = refIn[src + 3];
            }
        }
        glBindTexture(GL_TEXTURE_2D_ARRAY, fftWorkA_);
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, 0, n, n, layers,
                        GL_RGBA, GL_FLOAT, upload.data());
        glBindTexture(GL_TEXTURE_2D_ARRAY, 0);

        int lg = 0;
        {
            int tmp = n;
            while (tmp > 1) { tmp >>= 1; ++lg; }
        }

        runFFT2D(fftWorkA_, fftWorkB_, n, lg, layers);

        std::vector<float> out(texels * 4 * kPackedSlices, 0.0f);
        glGetTextureSubImage(fftWorkB_, 0, 0, 0, 0,
                             n, n, layers,
                             GL_RGBA, GL_FLOAT,
                             static_cast<GLsizei>(out.size() * sizeof(float)),
                             out.data());

        double maxErr = 0.0;
        double maxAmp = 0.0;
        for (int l = 0; l < layers; ++l) {
            const size_t layerOff = static_cast<size_t>(l) * texels * 4;
            for (int i = 0; i < static_cast<int>(texels); ++i) {
                const size_t idx = layerOff + static_cast<size_t>(i) * 4;
                for (int c = 0; c < 4; ++c) {
                    const double g = out[idx + c];
                    const double r = refOut[idx + c];
                    maxErr = (std::max)(maxErr, std::abs(g - r));
                    maxAmp = (std::max)(maxAmp, std::abs(g));
                }
            }
        }
        return std::make_pair(maxErr, maxAmp);
    };

    for (const int n : kTestSizes) {
        const int layers = kPackedSlices;
        const size_t texels = static_cast<size_t>(n) * n;
        std::vector<float> refIn(texels * 4, 0.0f);
        std::vector<float> refOut(texels * 4 * kPackedSlices, 0.0f);
        // Random complex input (non-Hermitian, exercises both RG and BA).
        for (int i = 0; i < static_cast<int>(texels); ++i) {
            refIn[i * 4 + 0] = uniform();
            refIn[i * 4 + 1] = uniform();
            refIn[i * 4 + 2] = uniform();
            refIn[i * 4 + 3] = uniform();
        }
        for (int l = 0; l < layers; ++l) {
            std::vector<float> layerOut;
            cpuReferenceIfft2D(n, refIn, layerOut);
            for (size_t i = 0; i < layerOut.size(); ++i) {
                refOut[l * texels * 4 + i] = layerOut[i];
            }
        }
        const auto [maxErr, maxAmp] = runSize(n, refIn, refOut, layers);
        // Dispatch-execution guard: random inputs give O(1) amplitudes, so a
        // zero output (dispatch silently failed) must never be reported PASS.
        const bool pass = maxErr < 1e-4 && maxAmp > 1e-6;
        allSmallPass = allSmallPass && pass;
        engine::core::Logger::info(
            "OceanFftPlanSimulation general-fft N=" + std::to_string(n)
            + " layers=" + std::to_string(layers)
            + " maxErr=" + std::to_string(maxErr)
            + " maxAmp=" + std::to_string(maxAmp)
            + (pass ? " PASS (<1e-4)" : " FAIL"));
    }

    // N = 1024: analytic multi-mode check (CPU naive IDFT is O(N^4) and far
    // too slow at this size; a handful of delta modes give an exact closed
    // form: h[m,n] = (1/N^2) * sum A_k * e^{+i*2*pi*(kx*m+ky*n)/N}).
    if (allSmallPass) {
        const int n = kFftSize;
        const int layers = kPackedSlices;
        const size_t texels = static_cast<size_t>(n) * n;

        const int modes[][2] = {{0, 1}, {1, 0}, {3, 5}, {-7, 2}, {11, -4}};
        const int modeCount = static_cast<int>(sizeof(modes) / sizeof(modes[0]));

        std::vector<float> refIn(texels * 4, 0.0f);
        for (int m = 0; m < modeCount; ++m) {
            const int kx = modes[m][0];
            const int ky = modes[m][1];
            const int x = (kx + n) % n;
            const int y = (ky + n) % n;
            const size_t idx = (static_cast<size_t>(y) * n + x) * 4;
            refIn[idx + 0] = 0.7f + 0.3f * static_cast<float>(m);   // Re
            refIn[idx + 1] = -0.2f + 0.1f * static_cast<float>(m);  // Im
            refIn[idx + 2] = 0.5f;                                  // second complex
            refIn[idx + 3] = 0.4f;
        }

        // Expected output (same for every layer; BA holds the same signal).
        std::vector<float> refOut(texels * 4 * kPackedSlices, 0.0f);
        const double invN2 = 1.0 / (static_cast<double>(n) * n);
        for (int yy = 0; yy < n; ++yy) {
            for (int xx = 0; xx < n; ++xx) {
                double re0 = 0.0, im0 = 0.0, re1 = 0.0, im1 = 0.0;
                for (int m = 0; m < modeCount; ++m) {
                    const int kx = modes[m][0];
                    const int ky = modes[m][1];
                    const double angle = 6.283185307179586
                        * (static_cast<double>(kx) * xx + static_cast<double>(ky) * yy)
                        / static_cast<double>(n);
                    const double c = std::cos(angle);
                    const double s = std::sin(angle);
                    const size_t idx = (static_cast<size_t>(ky + n) % n) * n
                                     + static_cast<size_t>((kx + n) % n);
                    const size_t base = idx * 4;
                    const double a0r = refIn[base + 0];
                    const double a0i = refIn[base + 1];
                    const double a1r = refIn[base + 2];
                    const double a1i = refIn[base + 3];
                    re0 += a0r * c - a0i * s;
                    im0 += a0r * s + a0i * c;
                    re1 += a1r * c - a1i * s;
                    im1 += a1r * s + a1i * c;
                }
                const size_t o = (static_cast<size_t>(yy) * n + xx) * 4;
                const double v0 = re0 * invN2, v1 = im0 * invN2;
                const double v2 = re1 * invN2, v3 = im1 * invN2;
                for (int l = 0; l < kPackedSlices; ++l) {
                    const size_t oo = o + static_cast<size_t>(l) * texels * 4;
                    refOut[oo + 0] = static_cast<float>(v0);
                    refOut[oo + 1] = static_cast<float>(v1);
                    refOut[oo + 2] = static_cast<float>(v2);
                    refOut[oo + 3] = static_cast<float>(v3);
                }
            }
        }

        const auto [maxErr1024, maxAmp1024] = runSize(n, refIn, refOut, layers);
        // The analytic signal has amplitude ~1/N^2 ~ 1e-6, so require the
        // measured output to be non-zero as well (dispatch may have failed).
        const bool pass = maxErr1024 < 1e-3 && maxAmp1024 > 1e-9;
        engine::core::Logger::info(
            std::string("OceanFftPlanSimulation general-fft N=1024")
            + " layers=" + std::to_string(layers)
            + " maxErr=" + std::to_string(maxErr1024)
            + " maxAmp=" + std::to_string(maxAmp1024)
            + (pass ? " PASS (<1e-3)" : " FAIL"));
    } else {
        engine::core::Logger::error(
            "OceanFftPlanSimulation general-fft: small-size tests failed; "
            "N=1024 check skipped.");
    }
}

// Phase 6: H(k,t) = H0(k)e^{+i phi} + conj(H0(-k))e^{-i phi} (plan section 14).
// The phase is computed from the absolute time in the shader; timeScale is
// passed explicitly so the acceptance test can verify it only scales speed.
void OceanFftPlanSimulation::dispatchUpdateSpectrum(float time, float timeScale) {
    if (updateProgram_ == 0 || initialSpectrumTex_ == 0 || animatedSpectrumTex_ == 0) {
        return;
    }
    glUseProgram(updateProgram_);
    glUniform1i(glGetUniformLocation(updateProgram_, "uSpectrumSize"), kFftSize);
    glUniform1f(glGetUniformLocation(updateProgram_, "uGravity"),    global_.gravity);
    glUniform1f(glGetUniformLocation(updateProgram_, "uWaterDepth"), global_.waterDepth);
    glUniform1f(glGetUniformLocation(updateProgram_, "uTime"),       time);
    glUniform1f(glGetUniformLocation(updateProgram_, "uTimeScale"),  timeScale);
    glUniform1f(glGetUniformLocation(updateProgram_, "uRepeatTime"), global_.repeatTime);

    glBindImageTexture(0, initialSpectrumTex_, 0, GL_TRUE, 0,
                       GL_READ_ONLY, GL_RGBA32F);
    glBindImageTexture(1, animatedSpectrumTex_, 0, GL_TRUE, 0,
                       GL_WRITE_ONLY, GL_RGBA32F);

    const int groups = kFftSize / 8;
    for (int c = 0; c < kCascadeCount; ++c) {
        glUniform1i(glGetUniformLocation(updateProgram_, "uCascade"), c);
        glUniform1f(glGetUniformLocation(updateProgram_, "uPhysicalLength"),
                    cascades_[c].physicalLength);
        glDispatchCompute(groups, groups, 1);
    }
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    glUseProgram(0);
}

// Phase 6 acceptance test (plan section 45 / 46.3): time evolution of the
// spectrum H(k,t) = H0 e^{+i phi} + conj(H0(-k)) e^{-i phi}, with the
// quantized phase phi = round(omega/omega0)*omega0 * t * timeScale.
//   * repeatability: H(0) == H(T_repeat)   (maxErr < 1e-3, RGBA32F)
//   * evolution:     H(0) != H(T/4)        (the field actually moves)
//   * continuity:    H(t) ~ H(t+0.0005)    (no jumps; relative threshold)
//   * timeScale:     H(ts=2, t=1) == H(ts=1, t=2)  (only changes the speed)
void OceanFftPlanSimulation::runTimeEvolutionTest() {
    if (updateProgram_ == 0 || animatedSpectrumTex_ == 0) {
        return;
    }
    engine::core::Logger::info("OceanFftPlanSimulation: time evolution test begin.");

    const float ts     = global_.timeScale;
    const float repeat = global_.repeatTime;
    const size_t count = static_cast<size_t>(kFftSize) * kFftSize * 4;
    std::vector<float> px(count, 0.0f);

    auto readLayer = [&](int layer) {
        glGetTextureSubImage(animatedSpectrumTex_, 0, 0, 0, layer,
                             kFftSize, kFftSize, 1,
                             GL_RGBA, GL_FLOAT,
                             static_cast<GLsizei>(count * sizeof(float)),
                             px.data());
    };

    double maxAbs       = 0.0;   // peak |H| for relative thresholds
    double maxRepeatErr = 0.0;   // |H(0) - H(T)|
    double maxEvolDiff  = 0.0;   // |H(0) - H(T/4)|
    double maxContErr   = 0.0;   // |H(0.5) - H(0.5005)|
    double maxScaleErr  = 0.0;   // |H(ts=2,t=1) - H(ts=1,t=2)|

    for (int layer = 0; layer < kCascadeCount; ++layer) {
        std::vector<float> a(count), b(count), c(count), d(count), e(count), f(count);

        auto snap = [&](float t, float timeScale, std::vector<float>& out) {
            dispatchUpdateSpectrum(t, timeScale);
            readLayer(layer);
            out = px;
        };

        snap(0.0f,           ts,  a);   // H(0)
        snap(repeat,         ts,  b);   // H(T)
        snap(repeat * 0.25f, ts,  c);   // H(T/4)
        snap(0.5f,           ts,  d);   // H(0.5)
        snap(0.5005f,        ts,  e);   // H(0.5005) — small dt continuity
        snap(2.0f,           ts,  f);   // H(ts=1, t=2)
        std::vector<float> g(count);
        snap(1.0f, 2.0f * ts, g);       // H(ts=2, t=1) — same phase, scaled speed

        for (size_t i = 0; i < count; i += 4) {
            const double ar = a[i], ai = a[i + 1];
            maxAbs = (std::max)(maxAbs, std::hypot(ar, ai));
            maxRepeatErr = (std::max)(maxRepeatErr,
                std::hypot(static_cast<double>(a[i] - b[i]),
                           static_cast<double>(a[i + 1] - b[i + 1])));
            maxEvolDiff = (std::max)(maxEvolDiff,
                std::hypot(static_cast<double>(a[i] - c[i]),
                           static_cast<double>(a[i + 1] - c[i + 1])));
            maxContErr = (std::max)(maxContErr,
                std::hypot(static_cast<double>(d[i] - e[i]),
                           static_cast<double>(d[i + 1] - e[i + 1])));
            maxScaleErr = (std::max)(maxScaleErr,
                std::hypot(static_cast<double>(f[i] - g[i]),
                           static_cast<double>(f[i + 1] - g[i + 1])));
        }
    }

    const double ref = (std::max)(maxAbs, 1e-9);
    // The errors are measured in the frequency domain, where H now carries
    // the N^2 factor (see spectrum.comp amplitude). Plan section 46.3 quotes
    // 1e-3 for the SPATIAL displacement error (meters), so convert: spatial
    // error = frequency error / N^2.
    const double invN2 = 1.0 / (static_cast<double>(kFftSize) * kFftSize);
    const double repeatSpatial = maxRepeatErr * invN2;
    const double evolSpatial   = maxEvolDiff * invN2;
    const double contSpatial   = maxContErr * invN2;
    const double scaleSpatial  = maxScaleErr * invN2;
    const double refSpatial    = ref * invN2;

    const bool repeatPass = repeatSpatial < 1e-3;                      // plan 46.3
    const bool evolveOk   = evolSpatial > 1e-3;                        // field moves
    const bool contPass   = contSpatial < 1e-2 * refSpatial;           // no jumps
    const bool scalePass  = scaleSpatial < 1e-2 * refSpatial;          // speed only

    engine::core::Logger::info(
        "OceanFftPlanSimulation time-evolution: maxAbs=" + std::to_string(maxAbs)
        + " repeatErr(space)=" + std::to_string(repeatSpatial)
        + " evolDiff(space)=" + std::to_string(evolSpatial)
        + " contErr(space)=" + std::to_string(contSpatial)
        + " scaleErr(space)=" + std::to_string(scaleSpatial));
    engine::core::Logger::info(
        std::string("OceanFftPlanSimulation time-evolution: repeatability(t=0 vs T) ")
        + (repeatPass ? "PASS (<1e-3 m)" : "FAIL (>=1e-3 m)")
        + "; evolution-visible " + (evolveOk ? "PASS" : "FAIL (no motion)")
        + "; continuity " + (contPass ? "PASS" : "FAIL")
        + "; timeScale-only-speed " + (scalePass ? "PASS" : "FAIL"));
}

// Phase 7: compute the 8 displacement/slope/derivative spectra from H(k,t)
// and pack them into fourierData (plan sections 15-18). The wavenumber grid
// and cascade lengths match the spectrum/update passes exactly.
void OceanFftPlanSimulation::dispatchPackDisplacements() {
    if (packDisplaceProgram_ == 0 || animatedSpectrumTex_ == 0 || fourierDataTex_ == 0) {
        return;
    }
    glUseProgram(packDisplaceProgram_);
    glUniform1i(glGetUniformLocation(packDisplaceProgram_, "uSpectrumSize"), kFftSize);

    glBindImageTexture(0, animatedSpectrumTex_, 0, GL_TRUE, 0,
                       GL_READ_ONLY, GL_RGBA32F);
    glBindImageTexture(1, fourierDataTex_, 0, GL_TRUE, 0,
                       GL_WRITE_ONLY, GL_RGBA32F);

    const int groups = kFftSize / 8;
    for (int c = 0; c < kCascadeCount; ++c) {
        glUniform1i(glGetUniformLocation(packDisplaceProgram_, "uCascade"), c);
        glUniform1f(glGetUniformLocation(packDisplaceProgram_, "uPhysicalLength"),
                    cascades_[c].physicalLength);
        glDispatchCompute(groups, groups, 1);
    }
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    glUseProgram(0);
}

// Phase 7/10: decode the inverse-FFT output into displacementFoam +
// slopeData (plan sections 23, 25-28) and evolve the dynamic foam (plan
// 29). Called after runFFT2D(fourierData -> fftWorkB_). The foam channel is
// a per-texel read-modify-write, so displacementFoam binds GL_READ_WRITE.
void OceanFftPlanSimulation::dispatchAssembleMaps() {
    glUseProgram(assembleProgram_);
    glUniform1i(glGetUniformLocation(assembleProgram_, "uSpectrumSize"), kFftSize);
    glBindImageTexture(0, fftWorkB_, 0, GL_TRUE, 0, GL_READ_ONLY, GL_RGBA32F);
    glBindImageTexture(1, displacementFoamTex_, 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
    glBindImageTexture(2, slopeDataTex_, 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RG16F);
    glBindImageTexture(3, foamDerivativesTex_, 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
    for (int c = 0; c < kCascadeCount; ++c) {
        const auto& cascade = cascades_[c];
        glUniform1i(glGetUniformLocation(assembleProgram_, "uCascade"), c);
        glUniform1f(glGetUniformLocation(assembleProgram_, "uLambdaX"),
                    (std::min)(global_.lambdaX * cascade.lambdaX, 4.0f));
        glUniform1f(glGetUniformLocation(assembleProgram_, "uLambdaZ"),
                    (std::min)(global_.lambdaZ * cascade.lambdaZ, 4.0f));
        glUniform1f(glGetUniformLocation(assembleProgram_, "uPhysicalLength"), cascade.physicalLength);
        glDispatchCompute(kFftSize / 8, kFftSize / 8, 1);
    }
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    glUseProgram(0);
}

void OceanFftPlanSimulation::updateFoam(float deltaTime, const glm::vec3& camera, const bool enabled[4],
                                       float fadeScale, float altitudeBlend) {
    if (!initialized_ || foamSourceProgram_ == 0 || foamProgram_ == 0) return;
    float lengths[4], wavelengths[4], weights[4], choppiness[8];
    float fadeStart[4], fadeEnd[4];
    int active[4];
    for (int c = 0; c < 4; ++c) {
        const auto& band = cascades_[c];
        lengths[c] = band.physicalLength;
        wavelengths[c] = std::sqrt(band.minWavelength * band.maxWavelength);
        weights[c] = band.displacementWeight;
        fadeStart[c] = fadeScale * band.displacementFadeStart;
        fadeEnd[c] = fadeScale * band.displacementFadeEnd;
        choppiness[2 * c] = (std::min)(global_.lambdaX * band.lambdaX, 4.0f);
        choppiness[2 * c + 1] = (std::min)(global_.lambdaZ * band.lambdaZ, 4.0f);
        active[c] = enabled[c] ? 1 : 0;
        previousFoamGrids_[c] = foamGrids_[c];
        const float length = foamGrids_[c].z;
        const float snap = 16.0f * length / kFftSize;
        foamGrids_[c].x = std::floor(camera.x / snap) * snap - length * 0.5f;
        foamGrids_[c].y = std::floor(camera.z / snap) * snap - length * 0.5f;
    }
    glUseProgram(foamSourceProgram_);
    auto scalar = [&](const char* name, float value) {
        glUniform1f(glGetUniformLocation(foamSourceProgram_, name), value);
    };
    glUniform1i(glGetUniformLocation(foamSourceProgram_, "uSpectrumSize"), kFftSize);
    glUniform1fv(glGetUniformLocation(foamSourceProgram_, "uCascadeLength"), 4, lengths);
    glUniform1fv(glGetUniformLocation(foamSourceProgram_, "uWavelength"), 4, wavelengths);
    glUniform1fv(glGetUniformLocation(foamSourceProgram_, "uWeight"), 4, weights);
    glUniform1fv(glGetUniformLocation(foamSourceProgram_, "uFadeStart"), 4, fadeStart);
    glUniform1fv(glGetUniformLocation(foamSourceProgram_, "uFadeEnd"), 4, fadeEnd);
    glUniform3fv(glGetUniformLocation(foamSourceProgram_, "uCamera"), 1, &camera.x);
    scalar("uAltitudeBlend", altitudeBlend);
    glUniform2fv(glGetUniformLocation(foamSourceProgram_, "uChoppiness"), 4, choppiness);
    glUniform1iv(glGetUniformLocation(foamSourceProgram_, "uEnabled"), 4, active);
    scalar("uWaveScale", foam_.waveScale);
    scalar("uJacobianThreshold", foam_.jacobianThreshold);
    scalar("uMinimumCompression", foam_.minimumCompression);
    scalar("uFoamAddRate", foam_.generateFoam ? foam_.foamAddRate : 0.0f);
    scalar("uFoamCurvStart", foam_.foamCurvStart);
    scalar("uFoamCurvFull", foam_.foamCurvFull);
    glBindTextureUnit(0, displacementFoamTex_);
    glBindTextureUnit(1, foamDerivativesTex_);
    glUniform1i(glGetUniformLocation(foamSourceProgram_, "uDisplacement"), 0);
    glUniform1i(glGetUniformLocation(foamSourceProgram_, "uDerivatives"), 1);
    glBindImageTexture(0, foamSourceAreaTex_, 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
    for (int c = 0; c < 4; ++c) {
        glUniform1i(glGetUniformLocation(foamSourceProgram_, "uCascade"), c);
        glUniform3fv(glGetUniformLocation(foamSourceProgram_, "uFoamGrid"), 1, &foamGrids_[c].x);
        glDispatchCompute(kFftSize / 8, kFftSize / 8, 1);
    }
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    dispatchFoam(deltaTime * global_.timeScale);
    glMemoryBarrier(GL_TEXTURE_UPDATE_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
    glGenerateTextureMipmap(foamTex_[foamIndex_]);
}

void OceanFftPlanSimulation::dispatchFoam(float deltaTime) {
    const float dt = (std::max)(deltaTime, 0.0f);
    const float diffusion = (std::max)(foam_.diffusion, 0.0f);
    const float minTexel = foamGrids_[3].z / kFftSize;
    const int steps = (std::max)(1, static_cast<int>(std::ceil(
        diffusion * dt / (0.24f * minTexel * minTexel))));
    const float stepTime = dt / steps;
    glUseProgram(foamProgram_);
    glUniform1i(glGetUniformLocation(foamProgram_, "uSpectrumSize"), kFftSize);
    glUniform1f(glGetUniformLocation(foamProgram_, "uDeltaTime"), stepTime);
    glUniform1f(glGetUniformLocation(foamProgram_, "uFreshDecay"), foam_.foamFreshDecayRate);
    glUniform1f(glGetUniformLocation(foamProgram_, "uOldDecay"), foam_.foamOldDecayRate);
    glUniform1f(glGetUniformLocation(foamProgram_, "uTransferRate"), foam_.foamAgingTransferRate);
    glBindImageTexture(0, foamSourceAreaTex_, 0, GL_TRUE, 0, GL_READ_ONLY, GL_RGBA16F);
    for (int step = 0; step < steps; ++step) {
        const auto* previous = step == 0 ? previousFoamGrids_ : foamGrids_;
        glUniform3fv(glGetUniformLocation(foamProgram_, "uPreviousGrid"), 4, &previous[0].x);
        glBindImageTexture(1, foamTex_[foamIndex_], 0, GL_TRUE, 0, GL_READ_ONLY, GL_RGBA32F);
        glBindImageTexture(2, foamTex_[1 - foamIndex_], 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA32F);
        for (int c = 0; c < 4; ++c) {
            const float texel = foamGrids_[c].z / kFftSize;
            glUniform1i(glGetUniformLocation(foamProgram_, "uCascade"), c);
            glUniform3fv(glGetUniformLocation(foamProgram_, "uCurrentGrid"), 1, &foamGrids_[c].x);
            glUniform2i(glGetUniformLocation(foamProgram_, "uHistoryShift"),
                        static_cast<int>(std::lround((foamGrids_[c].x - previous[c].x) / texel)),
                        static_cast<int>(std::lround((foamGrids_[c].y - previous[c].y) / texel)));
            glUniform1f(glGetUniformLocation(foamProgram_, "uDiffusionWeight"),
                        diffusion * stepTime / (texel * texel));
            glDispatchCompute(kFftSize / 8, kFftSize / 8, 1);
        }
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
        foamIndex_ ^= 1;
    }
    glUseProgram(0);
}

// Phase 7 acceptance diagnostics: wave fields must remain finite. The spare
// displacement alpha is zero; combined foam is checked independently in
// runFoamAcceptance(). Also refresh field peaks for the debug views.
// Reads are one-shot (startup), like the other acceptance tests.
void OceanFftPlanSimulation::runPhase7Check() {
    if (displacementFoamTex_ == 0 || slopeDataTex_ == 0 || fftWorkB_ == 0) {
        return;
    }
    engine::core::Logger::info("OceanFftPlanSimulation: phase 7 field check begin.");

    const size_t count = static_cast<size_t>(kFftSize) * kFftSize * 4;
    std::vector<float> px(count, 0.0f);
    const size_t count2 = static_cast<size_t>(kFftSize) * kFftSize * 2;
    std::vector<float> px2(count2, 0.0f);

    const char* names[kFieldCount] = {"Dx", "Dy", "Dz", "Sx", "Sz", "Dxx", "Dzz", "Dxz"};
    double fieldMaxAll[kCascadeCount][kFieldCount] = {};
    size_t nanInf = 0;

    for (int c = 0; c < kCascadeCount; ++c) {
        double fieldMax[kFieldCount] = {0.0};

        auto updateMax = [&](int field, const float v) {
            const double a = std::abs(static_cast<double>(v));
            fieldMax[field] = (std::max)(fieldMax[field], a);
        };

        // displacementFoam layer c: (Dx, Dy, Dz, foam).
        glGetTextureSubImage(displacementFoamTex_, 0, 0, 0, c,
                             kFftSize, kFftSize, 1,
                             GL_RGBA, GL_FLOAT,
                             static_cast<GLsizei>(count * sizeof(float)),
                             px.data());
        double dySum = 0.0, dySumSq = 0.0;
        size_t dyCount = 0;
        for (size_t i = 0; i < count; i += 4) {
            if (std::isnan(px[i]) || std::isinf(px[i]) || std::isnan(px[i + 1])
                || std::isinf(px[i + 1]) || std::isnan(px[i + 2]) || std::isinf(px[i + 2])
                || std::isnan(px[i + 3]) || std::isinf(px[i + 3])) {
                ++nanInf;
                continue;
            }
            updateMax(0, px[i]);      // Dx
            updateMax(1, px[i + 1]);  // Dy
            updateMax(2, px[i + 2]);  // Dz
            dySum += px[i + 1];
            dySumSq += static_cast<double>(px[i + 1]) * px[i + 1];
            ++dyCount;
        }
        // Per-cascade std of Dy: energy-calibration target for the scale
        // tuning (sigma_total = sqrt(sum sigma_c^2) should reach Hs/4).
        {
            const double n = static_cast<double>(dyCount > 0 ? dyCount : 1);
            const double mean = dySum / n;
            const double variance = (std::max)(dySumSq / n - mean * mean, 0.0);
            const double dyStd = std::sqrt(variance);
            engine::core::Logger::info(
                "OceanFftPlanSimulation phase7 Dy std (cascade " + std::to_string(c)
                + "): " + std::to_string(dyStd) + " m");
        }

        // slopeData layer c: (Sx, Sz) — after the slope correction.
        glGetTextureSubImage(slopeDataTex_, 0, 0, 0, c,
                             kFftSize, kFftSize, 1,
                             GL_RG, GL_FLOAT,
                             static_cast<GLsizei>(count2 * sizeof(float)),
                             px2.data());
        for (size_t i = 0; i < count2; i += 2) {
            if (std::isnan(px2[i]) || std::isinf(px2[i])
                || std::isnan(px2[i + 1]) || std::isinf(px2[i + 1])) {
                ++nanInf;
                continue;
            }
            updateMax(3, px2[i]);      // Sx
            updateMax(4, px2[i + 1]);  // Sz
        }

        // fftWorkB_ layer c*2+1 (B=Dxx, A=Dzz) and layer c*2 (A=Dxz).
        // The values carry the (-1)^(x+y) rearrangement factor; its abs is 1,
        // so the peaks are unaffected.
        std::vector<float> pxL1(count, 0.0f);
        glGetTextureSubImage(fftWorkB_, 0, 0, 0, c * 2 + 1,
                             kFftSize, kFftSize, 1,
                             GL_RGBA, GL_FLOAT,
                             static_cast<GLsizei>(count * sizeof(float)),
                             pxL1.data());
        std::vector<float> pxL0(count, 0.0f);
        glGetTextureSubImage(fftWorkB_, 0, 0, 0, c * 2,
                             kFftSize, kFftSize, 1,
                             GL_RGBA, GL_FLOAT,
                             static_cast<GLsizei>(count * sizeof(float)),
                             pxL0.data());
        for (size_t i = 0; i < count; i += 4) {
            if (std::isnan(pxL1[i + 2]) || std::isinf(pxL1[i + 2])
                || std::isnan(pxL1[i + 3]) || std::isinf(pxL1[i + 3])
                || std::isnan(pxL0[i + 3]) || std::isinf(pxL0[i + 3])) {
                ++nanInf;
                continue;
            }
            updateMax(5, pxL1[i + 2]);  // Dxx
            updateMax(6, pxL1[i + 3]);  // Dzz
            updateMax(7, pxL0[i + 3]);  // Dxz
        }

        for (int f = 0; f < kFieldCount; ++f) {
            fieldMaxAll[c][f] = fieldMax[f];
        }
        std::string report;
        for (int f = 0; f < kFieldCount; ++f) {
            report += std::string(names[f]) + "=" + std::to_string(fieldMax[f]) + " ";
        }
        engine::core::Logger::info(
            "OceanFftPlanSimulation phase7 fields (cascade " + std::to_string(c)
            + "): " + report + " nanInf=" + std::to_string(nanInf));
    }

    // Debug views display cascade 0 and cascade 3; keep the per-cascade peaks
    // for the centered-gray gains (cascade 0 set + cascade 3 set).
    for (int c = 0; c < kCascadeCount; ++c) {
        for (int f = 0; f < kFieldCount; ++f) {
            fieldMaxAll_[c][f] = static_cast<float>(fieldMaxAll[c][f]);
        }
    }
    for (int f = 0; f < kFieldCount; ++f) {
        fieldMax_[f] = fieldMaxAll_[0][f];
    }

    // Half-field energy split of the horizontal displacement (cascade 0):
    // a zero-centered spatial field has a ~50/50 split. A strongly lopsided
    // result would indicate a pipeline bug (FFT or rearrangement); a
    // balanced split confirms that "waves on one side, flat gray on the
    // other" is just the long-wave look of cascade 0, not a defect.
    {
        double leftSum = 0.0, rightSum = 0.0;
        glGetTextureSubImage(displacementFoamTex_, 0, 0, 0, 0,
                             kFftSize, kFftSize, 1,
                             GL_RGBA, GL_FLOAT,
                             static_cast<GLsizei>(count * sizeof(float)),
                             px.data());
        for (int y = 0; y < kFftSize; ++y) {
            for (int x = 0; x < kFftSize; ++x) {
                const size_t i = (static_cast<size_t>(y) * kFftSize + x) * 4;
                const double v = std::abs(static_cast<double>(px[i]));
                if (x < kFftSize / 2) {
                    leftSum += v;
                } else {
                    rightSum += v;
                }
            }
        }
        const double total = leftSum + rightSum;
        const double leftFrac = (total > 0.0) ? leftSum / total : 0.5;
        engine::core::Logger::info(
            "OceanFftPlanSimulation phase7 Dx half-field: left="
            + std::to_string(leftFrac) + " right=" + std::to_string(1.0 - leftFrac)
            + (leftFrac > 0.35 && leftFrac < 0.65 ? " (balanced) PASS"
                                                   : " (lopsided) CHECK"));
    }

    bool allNonZero = true;
    for (int c = 0; c < kCascadeCount; ++c) {
        for (int f = 0; f < kFieldCount; ++f) {
            if (fieldMaxAll[c][f] <= 0.0) {
                allNonZero = false;
            }
        }
    }
    engine::core::Logger::info(
        std::string("OceanFftPlanSimulation phase7: all-fields-nonzero(4 cascades) ")
        + (allNonZero ? "PASS" : "FAIL")
        + "; no-NaN-Inf " + (nanInf == 0 ? "PASS" : "FAIL"));

    // The acceptance output must reach the console/file immediately: when
    // redirected, std::cout is block-buffered and the engine is typically
    // force-killed before the 4 KB buffer fills.
    std::cout << std::flush;
}

// Phase 8 acceptance (plan section 45): cascades form adjacent wavelength
// bands with complementary 10% overlap windows. Reads the initial spectrum
// back once and computes the energy-weighted mean wavenumber per cascade:
//   k_bar = sum(|H|^2 * k) / sum(|H|^2),  lambda_bar = 2*PI / k_bar
// Spectral centroids establish non-empty/ordered/in-band energy. Overlap is
// checked directly from the raised-cosine weights: sum(w)=1 throughout the
// covered k range and at most two adjacent cascades are non-zero. A centroid
// ratio cannot prove overlap and is therefore informational only.
void OceanFftPlanSimulation::runPhase8Acceptance() {
    if (initialSpectrumTex_ == 0) {
        return;
    }
    engine::core::Logger::info("OceanFftPlanSimulation: phase 8 cascade acceptance begin.");

    const size_t count = static_cast<size_t>(kFftSize) * kFftSize * 4;
    std::vector<float> px(count, 0.0f);

    double lambdaBar[kCascadeCount] = {};
    double energy[kCascadeCount]    = {};
    size_t nanInf = 0;

    for (int c = 0; c < kCascadeCount; ++c) {
        glGetTextureSubImage(initialSpectrumTex_, 0, 0, 0, c,
                             kFftSize, kFftSize, 1,
                             GL_RGBA, GL_FLOAT,
                             static_cast<GLsizei>(count * sizeof(float)),
                             px.data());

        const double deltaK = 2.0 * 3.141592653589793 / cascades_[c].physicalLength;
        const double halfN  = kFftSize * 0.5;
        double energySum = 0.0;
        double kWeighted = 0.0;
        for (int y = 0; y < kFftSize; ++y) {
            for (int x = 0; x < kFftSize; ++x) {
                const size_t i = (static_cast<size_t>(y) * kFftSize + x) * 4;
                const double hr = px[i], hi = px[i + 1];
                if (std::isnan(hr) || std::isinf(hr) || std::isnan(hi) || std::isinf(hi)) {
                    ++nanInf;
                    continue;
                }
                const double kx = (static_cast<double>(x) - halfN) * deltaK;
                const double ky = (static_cast<double>(y) - halfN) * deltaK;
                const double k = std::sqrt(kx * kx + ky * ky);
                if (k < 1e-6) {
                    continue;   // plan 5: zero frequency stays zero
                }
                const double e = hr * hr + hi * hi;
                energySum += e;
                kWeighted += e * k;
            }
        }
        energy[c]    = energySum;
        lambdaBar[c] = (kWeighted > 0.0) ? 2.0 * 3.141592653589793 / (kWeighted / energySum)
                                         : 0.0;
        engine::core::Logger::info(
            "OceanFftPlanSimulation phase8 cascade " + std::to_string(c)
            + ": energy=" + std::to_string(energySum)
            + " lambdaBar=" + std::to_string(lambdaBar[c])
            + " (band " + std::to_string(cascades_[c].minWavelength)
            + ".." + std::to_string(cascades_[c].maxWavelength) + " m)");
    }

    bool noHoles = true, monotonic = true, inBand = true;
    double minimumCentroidRatio = std::numeric_limits<double>::infinity();
    for (int c = 0; c < kCascadeCount; ++c) {
        if (energy[c] <= 0.0) {
            noHoles = false;
        }
        if (c > 0 && lambdaBar[c - 1] <= lambdaBar[c]) {
            monotonic = false;   // longer waves must belong to lower cascades
        }
        if (c > 0 && lambdaBar[c] > 0.0) {
            minimumCentroidRatio = (std::min)(
                minimumCentroidRatio, lambdaBar[c - 1] / lambdaBar[c]);
        }
        const double lo = cascades_[c].minWavelength;
        const double hi = cascades_[c].maxWavelength;
        if (lambdaBar[c] < lo || lambdaBar[c] > hi) {
            inBand = false;
        }
    }

    // Validate the complete covered k-domain on a dense logarithmic grid.
    // Log spacing gives equal attention to C0's kilometre swell and C3's
    // sub-metre chop despite their very different absolute wavenumbers.
    constexpr int kPartitionSamples = 65536;
    constexpr double kPi = 3.14159265358979323846;
    const double kDomainMin = 2.0 * kPi / cascades_[0].maxWavelength;
    // C3's final 10% is the intentional outer short-wave fade and has no
    // neighbour to complement it, so partition-of-unity covers the interior
    // core through kMax-hHigh rather than that exterior envelope.
    const double kDomainMax = 0.9 * 2.0 * kPi
                            / cascades_[kCascadeCount - 1].minWavelength;
    bool partitionUnity = true;
    bool overlapBounded = true;
    double maximumPartitionError = 0.0;
    int maximumActiveBands = 0;
    for (int sample = 0; sample <= kPartitionSamples; ++sample) {
        const double t = static_cast<double>(sample) / kPartitionSamples;
        const double k = std::exp(std::log(kDomainMin)
                                + t * (std::log(kDomainMax) - std::log(kDomainMin)));
        double weightSum = 0.0;
        int activeCount = 0;
        int previousActive = -1;
        for (int c = 0; c < kCascadeCount; ++c) {
            const double weight = cascadeBandWeightCpu(
                k, cascades_[c].minWavelength, cascades_[c].maxWavelength);
            weightSum += weight;
            if (weight > 1e-7) {
                if (previousActive >= 0 && c != previousActive + 1) {
                    overlapBounded = false;
                }
                previousActive = c;
                ++activeCount;
            }
        }
        maximumActiveBands = (std::max)(maximumActiveBands, activeCount);
        const double error = std::abs(weightSum - 1.0);
        maximumPartitionError = (std::max)(maximumPartitionError, error);
        partitionUnity = partitionUnity && error <= 1e-6;
        overlapBounded = overlapBounded && activeCount <= 2;
    }

    engine::core::Logger::info(
        std::string("OceanFftPlanSimulation phase8: no-spectral-holes ")
        + (noHoles ? "PASS" : "FAIL")
        + "; centroids-monotonic " + (monotonic ? "PASS" : "FAIL")
        + "; partition-of-unity " + (partitionUnity ? "PASS" : "FAIL")
        + " (maxError=" + std::to_string(maximumPartitionError) + ")"
        + "; overlap-window-bounded " + (overlapBounded ? "PASS" : "FAIL")
        + " (maxActive=" + std::to_string(maximumActiveBands) + ")"
        + "; centroids-in-band " + (inBand ? "PASS" : "FAIL")
        + "; no-NaN-Inf " + (nanInf == 0 ? "PASS" : "FAIL")
        + "; centroid-min-ratio=" + std::to_string(minimumCentroidRatio)
        + " INFO");

    std::cout << std::flush;
}

void OceanFftPlanSimulation::runFoamAcceptance() {
    if (foamTex_[foamIndex_] == 0) {
        return;
    }
    engine::core::Logger::info(
        "OceanFftPlanSimulation: foam active/residual GPU acceptance begin.");

    const size_t count = static_cast<size_t>(kFftSize) * kFftSize * 4;
    std::vector<float> px(count, 0.0f);
    size_t totalActive = 0;
    size_t totalResidual = 0;
    size_t totalNanInf = 0;
    double totalActiveEnergy = 0.0;
    double totalResidualEnergy = 0.0;
    double totalAgeMoment = 0.0;

    for (int c = 0; c < kCascadeCount; ++c) {
        glGetTextureSubImage(foamTex_[foamIndex_], 0, 0, 0, c,
                             kFftSize, kFftSize, 1,
                             GL_RGBA, GL_FLOAT,
                             static_cast<GLsizei>(count * sizeof(float)),
                             px.data());

        size_t active = 0;
        size_t residual = 0;
        size_t nanInf = 0;
        double activeEnergy = 0.0;
        double residualEnergy = 0.0;
        double ageMoment = 0.0;
        float activeMax = 0.0f;
        float residualMax = 0.0f;
        for (size_t i = 0; i < count; i += 4) {
            const float activeValue = px[i + 0];
            const float surfaceArea = px[i + 1];
            const float ageValue = px[i + 2];
            const float residualValue = px[i + 3];
            if (!std::isfinite(activeValue) || !std::isfinite(surfaceArea)
                || !std::isfinite(ageValue) || !std::isfinite(residualValue)) {
                ++nanInf;
                continue;
            }
            if (activeValue > 1e-4f) {
                ++active;
            }
            if (residualValue > 1e-4f) {
                ++residual;
            }
            activeEnergy += activeValue;
            residualEnergy += residualValue;
            ageMoment += ageValue;
            activeMax = (std::max)(activeMax, activeValue);
            residualMax = (std::max)(residualMax, residualValue);
        }
        std::vector<float> sourceArea(count / 2);
        glGetTextureSubImage(foamSourceAreaTex_, 0, 0, 0, c, kFftSize, kFftSize, 1,
                             GL_RG, GL_FLOAT, static_cast<GLsizei>(sourceArea.size() * sizeof(float)), sourceArea.data());
        double sourceSum = 0.0;
        size_t emitting = 0;
        for (size_t i = 0; i < sourceArea.size(); i += 2) {
            sourceSum += sourceArea[i];
            if (sourceArea[i] > 0.01f) ++emitting;
        }
        engine::core::Logger::info("Foam birth grid " + std::to_string(c)
            + ": fraction=" + std::to_string(double(emitting) / (count / 4))
            + " meanSource=" + std::to_string(sourceSum / (count / 4))
            + " sigma=" + std::to_string(cascadeSigma_[c]));
        totalActive += active;
        totalResidual += residual;
        totalNanInf += nanInf;
        totalActiveEnergy += activeEnergy;
        totalResidualEnergy += residualEnergy;
        totalAgeMoment += ageMoment;
        engine::core::Logger::info(
            "OceanFftPlanSimulation foam cascade " + std::to_string(c)
            + ": active=" + std::to_string(active)
            + " residual=" + std::to_string(residual)
            + " activeMax=" + std::to_string(activeMax)
            + " residualMax=" + std::to_string(residualMax)
            + " meanResidualAge="
            + std::to_string(ageMoment / (std::max)(residualEnergy, 1e-12))
            + " nanInf=" + std::to_string(nanInf));
    }

    const bool activePresent = totalActive > 0 && totalActiveEnergy > 0.0;
    const bool residualPresent = totalResidual > 0 && totalResidualEnergy > 0.0;

    engine::core::Logger::info(
        std::string("OceanFftPlanSimulation foam GPU: active-present ")
        + (activePresent ? "PASS" : "FAIL")
        + "; residual-present " + (residualPresent ? "PASS" : "FAIL")
        + "; no-NaN-Inf " + (totalNanInf == 0 ? "PASS" : "FAIL")
        + "; mean-residual-age="
        + std::to_string(totalAgeMoment / (std::max)(totalResidualEnergy, 1e-12))
        + " INFO");
    std::cout << std::flush;
}

// Per-cascade max |H0| for the debug visualization, throttled from update().
// The read-back is 4 x 16 MB, so it must NOT run on every spectrum rebuild
// (the Sea-State slider rebuilds on every move); ~2 Hz is plenty for a
// display gain.
void OceanFftPlanSimulation::refreshSpectrumMaxAbs() {
    if (initialSpectrumTex_ == 0) {
        return;
    }
    const size_t count = static_cast<size_t>(kFftSize) * kFftSize * 4;
    std::vector<float> px(count, 0.0f);
    const double invN4 = 1.0 / (static_cast<double>(kFftSize) * kFftSize
                                * kFftSize * kFftSize);
    for (int c = 0; c < kCascadeCount; ++c) {
        glGetTextureSubImage(initialSpectrumTex_, 0, 0, 0, c,
                             kFftSize, kFftSize, 1,
                             GL_RGBA, GL_FLOAT,
                             static_cast<GLsizei>(count * sizeof(float)),
                             px.data());
        float maxAbs = 0.0f;
        double energySum = 0.0;
        for (size_t i = 0; i < count; i += 4) {
            const float m = std::hypot(px[i], px[i + 1]);
            maxAbs = (std::max)(maxAbs, m);
            energySum += static_cast<double>(m) * m;
        }
        spectrumMaxAbs_[c] = maxAbs;
        // sigma_c^2 = sum|H0|^2 / N^4: H0 = N^2*xi*sqrt(2E_k) (spectrum.comp),
        // so E[|H0|^2] = N^4*2E_k and the spatial variance E[y^2] =
        // sum E[|H0|^2]/N^4 = 2*sum E_k. The 0.5 factor previously applied
        // was WRONG (measured sigma was ~2x below the phase7 Dy std, which
        // over-tightened the foam crest gate and suppressed foam).
        cascadeSigma_[c] = static_cast<float>(std::sqrt(energySum * invN4));
    }
    double sigmaSq = 0.0;
    for (int c = 0; c < kCascadeCount; ++c) {
        sigmaSq += static_cast<double>(cascadeSigma_[c]) * cascadeSigma_[c];
    }
    sigmaTotal_ = static_cast<float>(std::sqrt(sigmaSq));
    // Acceptance reference: globalAmplitude multiplies the spectrum amplitude
    // (spectrum.comp:234-236), so sigmaTotal_ scales linearly with it.
    // target = lastHs_/4 x globalAmplitude; relErr must stay < 25% (plan Todo 6).
    const float target = lastHs_ * 0.25f * global_.globalAmplitude;
    const float relErr = (sigmaTotal_ - target) / (std::max)(target, 1e-6f);
    engine::core::Logger::info("OceanFftPlanSimulation sigmaTotal=" + std::to_string(sigmaTotal_)
                               + " target=" + std::to_string(target)
                               + " relErr=" + std::to_string(relErr));
}

void OceanFftPlanSimulation::dispatchPackConjugates() {
    if (packProgram_ == 0 || initialSpectrumTex_ == 0) {
        return;
    }
    glUseProgram(packProgram_);
    glUniform1i(glGetUniformLocation(packProgram_, "uSpectrumSize"), kFftSize);
    glUniform1i(glGetUniformLocation(packProgram_, "uLayerCount"),   kCascadeCount);

    glBindImageTexture(0, initialSpectrumTex_, 0, GL_TRUE, 0,
                       GL_READ_WRITE, GL_RGBA32F);
    glDispatchCompute(kFftSize / 8, kFftSize / 8, kCascadeCount);
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    glUseProgram(0);
    engine::core::Logger::info("OceanFftPlanSimulation: Hermitian conjugate packed (4 layers).");

    // One-shot Phase 3 acceptance test (plan section 46.4): randomly sample
    // >= 1024 frequency points per layer and check
    //   |H(-k) - H*(k)| < 1e-5  (RGBA32F)
    // We read the full layer once and verify the *BA* field (H0*(-k)) against
    // the mirrored texel's RG field (H0(-k)): BA should equal conj(mirror.RG).
    {
        static bool diagnosed = false;
        if (!diagnosed) {
            diagnosed = true;
            const size_t count = static_cast<size_t>(kFftSize) * kFftSize * 4;
            std::vector<float> px(count, 0.0f);

            for (int layer = 0; layer < kCascadeCount; ++layer) {
                glGetTextureSubImage(initialSpectrumTex_, 0, 0, 0, layer,
                                     kFftSize, kFftSize, 1,
                                     GL_RGBA, GL_FLOAT,
                                     static_cast<GLsizei>(count * sizeof(float)),
                                     px.data());

                // Deterministic PRNG for reproducible samples.
                uint32_t rng = 0x12345678u + static_cast<uint32_t>(layer * 999983u);
                auto nextRand = [&rng]() {
                    rng ^= rng << 13;
                    rng ^= rng >> 17;
                    rng ^= rng << 5;
                    return rng;
                };

                const int kSamples = 1024;
                double maxErr = 0.0;
                for (int s = 0; s < kSamples; ++s) {
                    const int x = static_cast<int>(nextRand() % static_cast<uint32_t>(kFftSize));
                    const int y = static_cast<int>(nextRand() % static_cast<uint32_t>(kFftSize));
                    const int mx = (kFftSize - x) % kFftSize;
                    const int my = (kFftSize - y) % kFftSize;

                    const size_t selfIdx = (static_cast<size_t>(y) * kFftSize + x) * 4;
                    const size_t mirIdx = (static_cast<size_t>(my) * kFftSize + mx) * 4;

                    // Self texel: RG = H0(k), BA = conj(H0(-k)).
                    const float selfBA_r = px[selfIdx + 2];
                    const float selfBA_g = px[selfIdx + 3];
                    // Mirror texel RG = H0(-k).
                    const float mir_r = px[mirIdx + 0];
                    const float mir_g = px[mirIdx + 1];

                    // BA should equal conj(mirror RG) = (mir_r, -mir_g).
                    const double err = std::hypot(
                        static_cast<double>(selfBA_r - mir_r),
                        static_cast<double>(selfBA_g + mir_g));
                    maxErr = (std::max)(maxErr, err);
                }
                engine::core::Logger::info(
                    "OceanFftPlanSimulation Hermitian check layer " + std::to_string(layer)
                    + ": samples=" + std::to_string(kSamples)
                    + " maxErr=" + std::to_string(maxErr)
                    + (maxErr < 1e-5 ? " PASS (<1e-5)" : " FAIL (>=1e-5)"));
            }
        }
    }
}

void OceanFftPlanSimulation::dispatchInitialSpectrum() {
    if (spectrumProgram_ == 0 || initialSpectrumTex_ == 0) {
        return;
    }
    glUseProgram(spectrumProgram_);

    // Clear any sticky GL error from earlier passes so the per-cascade check
    // below reports errors of THIS dispatch only.
    while (glGetError() != GL_NO_ERROR) {}

    // Diagnostic: verify every uniform location resolves (plan: no silent
    // failures). A -1 means the uniform was optimized out or misspelled.
    {
        const char* names[] = {
            "uSpectrumSize", "uGravity", "uWaterDepth", "uGlobalAmplitude",
            "uCascade", "uPhysicalLength", "uMinWavelength", "uMaxWavelength",
            "uWindSpeed", "uWindAngle", "uFetch", "uSpreadBlend", "uSwell",
            "uGamma", "uShortWaveFade", "uScale"};
        std::string report;
        for (const char* n : names) {
            const int loc = glGetUniformLocation(spectrumProgram_, n);
            if (loc < 0) {
                report += std::string(n) + "=-1 ";
            }
        }
        if (!report.empty()) {
            engine::core::Logger::error(
                "OceanFftPlanSimulation: missing spectrum uniforms: " + report);
        } else {
            engine::core::Logger::info(
                "OceanFftPlanSimulation: all spectrum uniforms resolved.");
        }
    }

    glUniform1i(glGetUniformLocation(spectrumProgram_, "uSpectrumSize"), kFftSize);
    glUniform1f(glGetUniformLocation(spectrumProgram_, "uGravity"),      global_.gravity);
    glUniform1f(glGetUniformLocation(spectrumProgram_, "uWaterDepth"),   global_.waterDepth);
    glUniform1f(glGetUniformLocation(spectrumProgram_, "uGlobalAmplitude"), global_.globalAmplitude);
    glUniform1f(glGetUniformLocation(spectrumProgram_, "uSeed"),         global_.seed);

    const int groups = kFftSize / 8;

    for (int c = 0; c < kCascadeCount; ++c) {
        const SpectrumParams& sp = spectra_[c * 2 + 0];
        const CascadeParams&  cp = cascades_[c];

        glUniform1i(glGetUniformLocation(spectrumProgram_, "uCascade"), c);
        glUniform1f(glGetUniformLocation(spectrumProgram_, "uPhysicalLength"), cp.physicalLength);
        glUniform1f(glGetUniformLocation(spectrumProgram_, "uMinWavelength"),  cp.minWavelength);
        glUniform1f(glGetUniformLocation(spectrumProgram_, "uMaxWavelength"),  cp.maxWavelength);
        glUniform1f(glGetUniformLocation(spectrumProgram_, "uWindSpeed"),      spectrumWindSpeed_[c * 2 + 0]);
        glUniform1f(glGetUniformLocation(spectrumProgram_, "uWindAngle"),      sp.windAngle);
        glUniform1f(glGetUniformLocation(spectrumProgram_, "uFetch"),          spectrumFetch_[c * 2 + 0]);
        glUniform1f(glGetUniformLocation(spectrumProgram_, "uSpreadBlend"),    sp.spreadBlend);
        glUniform1f(glGetUniformLocation(spectrumProgram_, "uSwell"),          sp.swell);
        glUniform1f(glGetUniformLocation(spectrumProgram_, "uGamma"),          sp.gamma);
        glUniform1f(glGetUniformLocation(spectrumProgram_, "uShortWaveFade"),  sp.shortWaveFade);
        glUniform1f(glGetUniformLocation(spectrumProgram_, "uScale"),          sp.scale);
        glUniform1i(glGetUniformLocation(spectrumProgram_, "uAccumulate"), 0);

        // Dispatch one layer of the 2D array per cascade. The image is bound
        // layered (GL_TRUE) so uCascade selects the layer via imageStore.
        // READ_WRITE: the secondary (crossing swell) dispatch reads the
        // primary's H0 back and accumulates.
        glBindImageTexture(0, initialSpectrumTex_, 0, GL_TRUE, 0,
                           GL_READ_WRITE, GL_RGBA32F);
        glDispatchCompute(groups, groups, 1);

        // Crossing swell (banding fix Phase 2): secondary spectrum at
        // +40 deg from the primary, accumulated on top. Different uSeed
        // offset (99991) -> independent random phases (the seed formula
        // mixes in floatBitsToUint(uSeed)); swell parameters set in
        // initialize(), energy in setSeaState().
        const SpectrumParams& sec = spectra_[c * 2 + 1];
        if (sec.scale > 0.0f) {
            glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
            glUniform1f(glGetUniformLocation(spectrumProgram_, "uSeed"), global_.seed + 99991.0f);
            glUniform1f(glGetUniformLocation(spectrumProgram_, "uWindSpeed"), spectrumWindSpeed_[c * 2 + 1]);
            glUniform1f(glGetUniformLocation(spectrumProgram_, "uWindAngle"), sec.windAngle);
            glUniform1f(glGetUniformLocation(spectrumProgram_, "uFetch"),     spectrumFetch_[c * 2 + 1]);
            glUniform1f(glGetUniformLocation(spectrumProgram_, "uSpreadBlend"), sec.spreadBlend);
            glUniform1f(glGetUniformLocation(spectrumProgram_, "uSwell"),     sec.swell);
            glUniform1f(glGetUniformLocation(spectrumProgram_, "uGamma"),     sec.gamma);
            glUniform1f(glGetUniformLocation(spectrumProgram_, "uShortWaveFade"), sec.shortWaveFade);
            glUniform1f(glGetUniformLocation(spectrumProgram_, "uScale"),     sec.scale);
            glUniform1i(glGetUniformLocation(spectrumProgram_, "uAccumulate"), 1);
            glDispatchCompute(groups, groups, 1);
        }

        const GLenum err = glGetError();
        if (err != GL_NO_ERROR) {
            engine::core::Logger::error(
                "OceanFftPlanSimulation: GL error 0x" + std::to_string(err)
                + " after spectrum dispatch cascade " + std::to_string(c));
        }
    }
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    glUseProgram(0);
    engine::core::Logger::info("OceanFftPlanSimulation: initial spectrum generated (4 cascades).");

    // One-shot Phase 2 acceptance diagnostics (plan section 45):
    //   * spectrum is not all-zero
    //   * zero frequency is zero
    //   * no NaN / Inf
    //   * different seed -> different spectrum (determinism contrast)
    //
    // Reads ALL cascade layers (not just layer 0): with a short-wave JONSWAP
    // peak, low cascades may legitimately be near-zero while high cascades
    // carry the energy.
    {
        static bool diagnosed = false;
        if (!diagnosed) {
            diagnosed = true;

            auto readLayer = [this](int layer, std::vector<float>& out) {
                const size_t count = static_cast<size_t>(kFftSize) * kFftSize * 4;
                out.assign(count, 0.0f);
                glGetTextureSubImage(initialSpectrumTex_, 0, 0, 0, layer,
                                     kFftSize, kFftSize, 1,
                                     GL_RGBA, GL_FLOAT,
                                     static_cast<GLsizei>(count * sizeof(float)),
                                     out.data());
            };

            // FNV-1a hash over the RG channels so different random fields are
            // reliably distinguished.
            auto hashRg = [](const std::vector<float>& px) -> uint64_t {
                uint64_t h = 14695981039346656037ull;
                for (size_t i = 0; i < px.size(); i += 4) {
                    for (int ch = 0; ch < 2; ++ch) {
                        uint32_t bits = 0;
                        std::memcpy(&bits, &px[i + static_cast<size_t>(ch)], sizeof(bits));
                        h ^= bits;
                        h *= 1099511628211ull;
                    }
                }
                return h;
            };

            // Pass A: stats + hash with the current seed.
            std::vector<uint64_t> hashA(kCascadeCount, 0);
            const size_t count = static_cast<size_t>(kFftSize) * kFftSize * 4;
            for (int layer = 0; layer < kCascadeCount; ++layer) {
                std::vector<float> px;
                readLayer(layer, px);
                hashA[layer] = hashRg(px);

                double sumAbs = 0.0;
                double maxAbs = 0.0;
                size_t nonzero = 0;
                size_t nanInf = 0;
                for (const float v : px) {
                    if (std::isnan(v) || std::isinf(v)) {
                        ++nanInf;
                        continue;
                    }
                    const double a = std::abs(static_cast<double>(v));
                    sumAbs += a;
                    maxAbs = (std::max)(maxAbs, a);
                    if (a > 1e-12) {
                        ++nonzero;
                    }
                }
                const size_t zeroFreqIdx = (static_cast<size_t>(kFftSize) / 2) * kFftSize
                                         + (static_cast<size_t>(kFftSize) / 2);
                const float zeroFreqMag = std::abs(px[zeroFreqIdx * 4])
                                        + std::abs(px[zeroFreqIdx * 4 + 1]);
                const double meanAbs = sumAbs / static_cast<double>(count);

                engine::core::Logger::info(
                    "OceanFftPlanSimulation spectrum check layer " + std::to_string(layer)
                    + ": nonzero=" + std::to_string(nonzero) + "/" + std::to_string(count)
                    + " maxAbs=" + std::to_string(maxAbs)
                    + " meanAbs=" + std::to_string(meanAbs)
                    + " nanInf=" + std::to_string(nanInf)
                    + " zeroFreqMag=" + std::to_string(zeroFreqMag));
            }

            // Pass B: re-dispatch with a different seed and compare hashes.
            // (dispatchInitialSpectrum reads global_.seed at dispatch time.)
            const float originalSeed = global_.seed;
            global_.seed += 7.0f;
            uploadParams();
            dispatchInitialSpectrum();

            bool allDifferent = true;
            for (int layer = 0; layer < kCascadeCount; ++layer) {
                std::vector<float> px;
                readLayer(layer, px);
                const uint64_t h = hashRg(px);
                const bool differs = (h != hashA[layer]);
                allDifferent = allDifferent && differs;
                engine::core::Logger::info(
                    "OceanFftPlanSimulation seed-change layer " + std::to_string(layer)
                    + ": hashA=" + std::to_string(hashA[layer])
                    + " hashB=" + std::to_string(h)
                    + (differs ? " (different)" : " (SAME!)"));
            }
            engine::core::Logger::info(
                std::string("OceanFftPlanSimulation different-seed-differs: ")
                + (allDifferent ? "PASS" : "FAIL"));

            // Restore the original seed and regenerate the visible spectrum.
            global_.seed = originalSeed;
            uploadParams();
            dispatchInitialSpectrum();
        }
    }
}

// ---------------------------------------------------------------------------
// Diagnostics
// ---------------------------------------------------------------------------

std::vector<std::string> OceanFftPlanSimulation::resourceReport() const {
    std::vector<std::string> report;
    report.push_back("FFT size: 1024 x 1024");
    report.push_back("Cascades: 4");
    report.push_back("Spectra: 8 (primary+secondary per cascade)");
    report.push_back("initialSpectrum: 1024x1024x4 RGBA32F");
    report.push_back("fourierData:    1024x1024x8 RGBA32F");
    report.push_back("animatedSpectrum: 1024x1024x4 RGBA32F (Phase 6 H(k,t))");
    report.push_back("displacementFoam: 1024x1024x4 RGBA16F (+mips)");
    report.push_back("slopeData:      1024x1024x4 RG16F (+mips)");
    report.push_back("foam:           1024x1024x4 RGBA32F x2 (ping-pong, +mips)");
    report.push_back("foamSourceArea: 1024x1024x4 RG16F");
    report.push_back("debugData:      1024x1024x4 RGBA16F");
    report.push_back("spectrumVisual: 1024x1024 RGBA8");
    report.push_back("fieldVisual:    1024x1024 RGBA8 x8 (Dx Dy Dz Sx Sz Dxx Dzz Dxz)");
    report.push_back("SSBOs: params(8x32B) global cascade foam render");
    report.push_back(spectrumDirty_ ? "spectrumDirty: true" : "spectrumDirty: false");
    report.push_back(resourceDirty_ ? "resourceDirty: true" : "resourceDirty: false");
    return report;
}

}  // namespace engine::scene
