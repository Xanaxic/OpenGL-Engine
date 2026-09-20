#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <glm/vec3.hpp>

namespace engine::scene {

// FFT ocean simulation — strict-mode implementation of docs/fft-ocean_plan.md.
//
// Fresh implementation: the legacy 512x512 fake-water OceanFFT (used by the
// old "FFT Ocean" scenario) is intentionally NOT reused. This class follows
// the plan's strict constants and does not degrade any feature.
//
// Strict mode constants (plan section 1):
//   FFT_SIZE       = 1024
//   LOG2_FFT_SIZE  = 10
//   CASCADE_COUNT  = 4
//   SPECTRA_COUNT  = 8
//   PACKED_SLICES  = 8
class OceanFftPlanSimulation {
public:
    static constexpr int kFftSize      = 1024;
    static constexpr int kLog2FftSize  = 10;
    static constexpr int kCascadeCount = 4;
    static constexpr int kSpectraCount = 8;    // cascade * 2 + (0|1)
    static constexpr int kPackedSlices = 8;    // fourierData layers
    static constexpr int kFieldCount   = 8;    // Dx Dy Dz Sx Sz Dxx Dzz Dxz

    // ------------------------------------------------------------------
    // GPU-side spectrum parameters (plan section 3.6 / 42).
    // One struct per spectrum slot; layout must match the SSBO definition.
    // ------------------------------------------------------------------
    struct SpectrumParams {
        float scale         = 0.0f;   // energy scale; <=0 disables secondary
        float windAngle     = 0.0f;   // radians
        float spreadBlend   = 0.6f;   // [0,1]
        float swell         = 0.3f;
        float alpha         = 0.0f;   // JONSWAP alpha (derived on GPU)
        float peakOmega     = 0.0f;   // JONSWAP peak angular frequency
        float gamma         = 3.3f;
        float shortWaveFade = 0.25f;
    };

    // ------------------------------------------------------------------
    // Per-cascade physical parameters (plan section 4 / 42).
    // ------------------------------------------------------------------
    struct CascadeParams {
        float physicalLength     = 0.0f;   // L_c (m)
        float minWavelength      = 0.0f;   // lambda_min (m)
        float maxWavelength      = 0.0f;   // lambda_max (m)
        float displacementWeight = 1.0f;
        float slopeWeight        = 1.0f;
        float foamWeight         = 1.0f;   // legacy buffer slot; combined foam has no per-band display weight
        float displacementFadeStart = 0.0f;
        float displacementFadeEnd   = 0.0f;
        float normalFadeStart       = 0.0f;
        float normalFadeEnd         = 0.0f;
        // Per-cascade choppy strength (plan 26): long swells need a small
        // lambda (they fold easily), short chop needs a large one to show
        // sharp crests. Multiplied by the global lambdaX/lambdaZ in the
        // assemble pass. No shader reads this SSBO (CPU-only layout).
        float lambdaX = 1.0f;
        float lambdaZ = 1.0f;
    };

    // ------------------------------------------------------------------
    // Global simulation parameters (plan section 42).
    // ------------------------------------------------------------------
    struct GlobalParams {
        float fftSize      = static_cast<float>(kFftSize);
        float gravity      = 9.81f;
        float waterDepth   = 200.0f;  // m (plan section 7 initial value)
        float repeatTime   = 200.0f;  // s (plan section 14)
        float timeScale    = 1.0f;
        float seed         = 1.0f;
        float lambdaX      = 1.0f;    // plan section 15
        float lambdaZ      = 1.0f;
        float globalAmplitude = 1.0f;
        float _pad0        = 0.0f;
        float _pad1        = 0.0f;
        float _pad2        = 0.0f;
    };

    // ------------------------------------------------------------------
    // Foam parameters (plan section 29 / 42).
    // ------------------------------------------------------------------
    struct FoamParams {
        // compression = max((threshold - J) / threshold, 0). Raising the
        // threshold admits weaker compression. Curvature and height still
        // restrict birth to crests; long waves do not create broad foam slabs.
        float jacobianThreshold  = 0.88f;
        // Squared-compression floor. 0.03 admits more of the breaker shoulder;
        // the signed curvature and positive-height gates still reject the
        // broad compressed face and all troughs.
        float minimumCompression = 0.03f;
        float foamAddRate        = 20.0f;
        bool generateFoam        = true;
        // Base rates for the 32 m reference band. The foam update scales
        // lifetimes by sqrt(wavelength); short-wave residue fades sooner.
        // Birth additionally depends on local crest relief and drive^2.
        float foamFreshDecayRate   = 4.0f;
        float foamOldDecayRate     = 0.4f;
        float foamAgingTransferRate = 1.25f;
        // Render-time displacement scale, shared with the birth/area maps.
        float waveScale             = 1.0f;
        // Sum signed band curvature after multiplying by wavelength/(2*pi).
        // The dimensionless gate treats equal-steepness waves consistently.
        float foamCurvStart        = 0.025f;
        float foamCurvFull         = 0.35f;
        float _reservedCrestGate   = 0.0f; // retain the unused parameter-buffer layout
        // Approximate linear whitecap reflectance; brightening is supplied
        // by scene illumination rather than an emissive-looking base color.
        float foamColorR         = 0.42f;
        float foamColorG         = 0.44f;
        float foamColorB         = 0.43f;
        float foamRoughnessAdd   = 0.4f;
        // Residual mass diffusion in the material grid, in square meters/s.
        float diffusion          = 0.04f;
    };

    // ------------------------------------------------------------------
    // Render params (plan section 42).
    // ------------------------------------------------------------------
    struct RenderParams {
        float normalStrength      = 1.0f;
        float roughness           = 0.2f;
        float environmentStrength = 1.0f;
        float wavePeakStrength    = 1.0f;
        float viewScatterStrength = 1.0f;
        float lightScatterStrength = 1.0f;
        float bubbleDensity       = 0.0f;
        float sunIrradiance       = 1.0f;
        float waterScatterR       = 0.02f;
        float waterScatterG       = 0.35f;
        float waterScatterB       = 0.45f;
        float bubbleR             = 0.8f;
        float bubbleG             = 0.9f;
        float bubbleB             = 1.0f;
    };

    // Periodic physical coverage of each FFT cascade. Stochastic foam detail
    // removes the texture repeat, but does not make these wave fields aperiodic.
    // At L=64 the shortest 0.5 m wave still has eight texels per wavelength.
    static constexpr float kDefaultLengths[kCascadeCount] = {2048.0f, 512.0f, 128.0f, 64.0f};

    // ------------------------------------------------------------------
    // Lifecycle
    // ------------------------------------------------------------------
    void initialize();
    void shutdown();
    void update(float time, float deltaTime);
    // Once per simulation frame after the viewing position is known.
    void updateFoam(float deltaTime, const glm::vec3& camera, const bool enabled[4],
                    float fadeScale, float altitudeBlend);
    const glm::vec3* foamGrids() const { return foamGrids_; }

    // GL object handles (registered into render context debug views).
    unsigned int initialSpectrumTexture()  const { return initialSpectrumTex_; }
    unsigned int fourierDataTexture()      const { return fourierDataTex_; }
    unsigned int animatedSpectrumTexture() const { return animatedSpectrumTex_; }
    unsigned int displacementFoamTexture() const { return displacementFoamTex_; }
    unsigned int slopeDataTexture()        const { return slopeDataTex_; }
    // Current foam field after all integration substeps.
    unsigned int foamTexture() const { return foamTex_[foamIndex_]; }
    unsigned int foamSourceTexture() const { return foamSourceAreaTex_; }
    // One per-cascade visualization (RGBA8 2D) so each level can be inspected.
    unsigned int spectrumVisualTexture(int cascade) const {
        return cascade >= 0 && cascade < kCascadeCount ? spectrumVisualTex_[cascade] : 0;
    }
    // Phase 6: time-evolved spectrum visualization (per cascade).
    unsigned int animatedSpectrumVisualTexture(int cascade) const {
        return cascade >= 0 && cascade < kCascadeCount ? animatedVisualTex_[cascade] : 0;
    }
    // Phase 7: one RGBA8 visualization per packed spatial field per cascade
    // set: cascadeSet 0 = cascade 0 (long waves), cascadeSet 1 = cascade 3
    // (short waves, dense detail). Field order 0=Dx 1=Dy 2=Dz 3=Sx 4=Sz
    // 5=Dxx 6=Dzz 7=Dxz (plan section 45 acceptance: "每个字段可单独显示").
    static constexpr int kCascadeSetCount = 2;   // {cascade 0, cascade 3}
    unsigned int fieldVisualTexture(int field, int cascadeSet = 0) const {
        return field >= 0 && field < kFieldCount && cascadeSet >= 0 && cascadeSet < kCascadeSetCount
                   ? fieldVisualTex_[cascadeSet * kFieldCount + field]
                   : 0;
    }

    // Parameter access (edit before the spectrum is rebuilt).
    GlobalParams&   globalParams()   { return global_; }
    const GlobalParams& globalParams() const { return global_; }
    FoamParams&     foamParams()     { return foam_; }
    const FoamParams& foamParams() const { return foam_; }
    RenderParams&   renderParams()   { return render_; }
    const RenderParams& renderParams() const { return render_; }

    CascadeParams&  cascadeParams(int index) { return cascades_[index]; }
    const CascadeParams& cascadeParams(int index) const { return cascades_[index]; }

    SpectrumParams& spectrumParams(int index) { return spectra_[index]; }
    const SpectrumParams& spectrumParams(int index) const { return spectra_[index]; }

    // JONSWAP derivation inputs (plan section 8): windSpeed and fetch are
    // used by the CPU to derive alpha / peakOmega before uploading the SSBO.
    float& spectrumWindSpeed(int index) { return spectrumWindSpeed_[index]; }
    float spectrumWindSpeed(int index) const { return spectrumWindSpeed_[index]; }
    float& spectrumFetch(int index) { return spectrumFetch_[index]; }
    float spectrumFetch(int index) const { return spectrumFetch_[index]; }

    // Dirty flags (plan section 43).
    void markSpectrumDirty() { spectrumDirty_ = true; }
    void markResourceDirty() { resourceDirty_ = true; }
    bool spectrumDirty() const { return spectrumDirty_; }
    bool resourceDirty() const { return resourceDirty_; }
    bool initialized() const { return initialized_; }

    // Sea State 0-10 (Beaufort-like storminess). Maps level -> shared
    // wind/fetch (U = 10+1.5*s m/s, F = (300+60*s) km) and re-derives the
    // energy scale from the JONSWAP zeroth moment so the significant wave
    // height follows the growth law:
    //   s=2 (default) ~ 6 bft, Hs ~ 3.6 m;  s=7 ~ 9 bft storm, Hs ~ 9 m.
    // Marks the spectrum dirty (plan section 24.1: wind/fetch/scale change
    // requires a rebuild).
    void setSeaState(float level);
    float seaState() const { return seaState_; }
    // Swell band (true low-frequency secondary spectrum): intensity 0..1,
    // directionOffsetDeg relative to each cascade's primary wind angle,
    // JONSWAP peak-shape gamma (1..7), and peak wavelength in meters
    // (150..1500). Re-derives the swell fetch from the wavelength, rewrites
    // all four secondary slots, and marks the spectrum dirty. The intensity
    // persists across setSeaState() calls.
    void setSwellParams(float intensity, float directionOffsetDeg,
                        float gamma, float wavelengthM);
    float swellIntensity() const { return swellIntensity_; }
    // Total RMS wave height (foam crest gate reference).
    float sigmaTotal() const { return sigmaTotal_; }

    // Returns a human-readable diagnostics string (texture sizes, formats,
    // GL error state) for the Inspector panel.
    std::vector<std::string> resourceReport() const;

private:
    void createTextures();
    void destroyTextures();
    void createSSBOs();
    void destroySSBOs();
    void uploadParams();
    bool checkResources() const;
    void buildSpectrumProgram();
    void buildPackProgram();
    void buildFftProgram();
    void buildUpdateProgram();
    void buildPackDisplaceProgram();
    void buildAssembleProgram();
    void buildFoamProgram();
    void buildFoamSourceProgram();
    void buildVisualProgram();
    void dispatchInitialSpectrum();
    void dispatchPackConjugates();
    // Throttled per-cascade |H0| readback for the debug views (4x16 MB; the
    // spectrum rebuild runs on every Sea-State slider move, so the readback
    // must not run per rebuild).
    void refreshSpectrumMaxAbs();
    // Phase 6: time evolution of the spectrum (plan section 14). The
    // timeScale parameter is passed explicitly so the acceptance test can
    // verify "changing timeScale only changes the speed" without touching
    // the global parameter.
    void dispatchUpdateSpectrum(float time, float timeScale);
    // Phase 7: pack the 8 displacement/slope/derivative spectra into
    // fourierData (plan sections 15-18).
    void dispatchPackDisplacements();
    // Decode periodic waves, then evolve combined foam on nested material grids.
    void dispatchAssembleMaps();
    void dispatchFoam(float deltaTime);

    // Phase 4/5: run the 2D inverse FFT over `layers` layers of src into dst.
    // size must be a power of two (8..1024); log2 = log2(size). Both passes
    // normalize by 1/size, so the total scale is 1/size^2 (plan section 22).
    void runFFT2D(unsigned int src, unsigned int dst,
                  int size, int log2, int layers);
    // Phase 4: one-shot single-frequency acceptance test.
    void runSingleFrequencyTest();
    // Phase 5: one-shot CPU-vs-GPU general 2D IFFT acceptance test (N=8/16/32,
    // then N=1024 with an analytic check). Plan sections 45 & 46.5.
    void runGeneralFftTest();
    // Phase 6: one-shot time-evolution acceptance test (plan section 45 /
    // 46.3): t=0 vs t=T_repeat repeatability, continuity for a small dt, and
    // timeScale-only-changes-speed equivalence.
    void runTimeEvolutionTest();
    // Phase 7: one-shot packing/assemble diagnostics — no NaN/Inf, non-zero
    // fields, foam alpha still 0, and per-field peaks for the debug views.
    void runPhase7Check();
    // Phase 8: one-shot cascade-synthesis acceptance (plan section 45):
    // energy-weighted mean wavelength per cascade — non-empty bands, clearly
    // distinct scales, no overlap/duplication, peaks inside their bands.
    void runPhase8Acceptance();
    // Optional GPU readback enabled by OPENGL_ENGINE_FOAM_DIAGNOSTICS=1.
    // Confirms both lifecycle channels contain finite data after warm-up.
    void runFoamAcceptance();

    // GL resources (plan section 3)
    unsigned int initialSpectrumTex_  = 0;   // 1024x1024x4 RGBA32F
    unsigned int fourierDataTex_      = 0;   // 1024x1024x8 RGBA32F
    unsigned int animatedSpectrumTex_ = 0;   // 1024x1024x4 RGBA32F (Phase 6: H(k,t))
    unsigned int displacementFoamTex_ = 0;   // 1024x1024x4 RGBA16F
    unsigned int slopeDataTex_        = 0;   // 1024x1024x4 RG16F
    // Non-periodic nested grids, 4096/1024/256/64 m (1024x1024x4 RGBA32F, +mips).
    // R=active density, G=surface area, B=residual age moment, A=residual density.
    // foamIndex_ always names the current readable/renderable field.
    unsigned int foamTex_[2] = {0, 0};
    unsigned int foamSourceAreaTex_ = 0;
    glm::vec3 foamGrids_[4]{};
    glm::vec3 previousFoamGrids_[4]{};
    int foamIndex_ = 0;
    unsigned int foamDerivativesTex_  = 0;   // horizontal derivatives / height Laplacian, +mips
    unsigned int spectrumVisualTex_[kCascadeCount] = {0, 0, 0, 0}; // RGBA8 per cascade
    unsigned int animatedVisualTex_[kCascadeCount] = {0, 0, 0, 0}; // Phase 6: H(k,t) per cascade
    // Phase 7: 8 fields x 2 cascade sets {cascade 0, cascade 3}.
    unsigned int fieldVisualTex_[kFieldCount * kCascadeSetCount] = {};

    unsigned int paramsSSBO_ = 0;            // spectrum params (8 * 32 bytes)
    unsigned int globalSSBO_ = 0;            // global params
    unsigned int cascadeSSBO_ = 0;           // cascade params (4 * 40 bytes)
    unsigned int foamSSBO_   = 0;            // foam params
    unsigned int renderSSBO_ = 0;            // render params

    unsigned int visualProgram_ = 0;         // debug visualization compute
    unsigned int spectrumProgram_ = 0;       // Pass A: initial JONSWAP spectrum
    unsigned int packProgram_ = 0;           // Pass B: Hermitian conjugate pack
    unsigned int updateProgram_ = 0;         // Phase 6: time evolution (Pass 3)
    unsigned int packDisplaceProgram_ = 0;   // Phase 7: pack 8 spectra -> fourierData
    unsigned int foamProgram_ = 0;
    unsigned int foamSourceProgram_ = 0;
    unsigned int assembleProgram_ = 0;       // Phase 7: IFFT result -> displacementFoam/slopeData
    unsigned int fftProgram_ = 0;            // Phase 4/5: 1D inverse FFT

    // Phase 4/5 scratch textures (1024x1024x8 RGBA32F, work area for the 2D
    // FFT). 8 layers match the planned fourierData layout (plan section 19:
    // dispatch z = 8). Small-size acceptance tests reuse the top-left NxN
    // region of the same textures.
    unsigned int fftWorkA_ = 0;
    unsigned int fftWorkB_ = 0;

    // Parameters
    GlobalParams   global_;
    FoamParams     foam_;
    RenderParams   render_;
    CascadeParams  cascades_[kCascadeCount];
    SpectrumParams spectra_[kSpectraCount];
    float spectrumWindSpeed_[kSpectraCount];
    float spectrumFetch_[kSpectraCount];
    // Per-cascade peak |H0| measured after the last spectrum rebuild; the
    // debug visualization normalizes its display gain to this (see update()).
    float spectrumMaxAbs_[kCascadeCount] = {0.0f, 0.0f, 0.0f, 0.0f};
    // Per-cascade RMS height sigma_c = sqrt(sum|H0|^2 / (2*N^4)), refreshed
    // with the throttled readback; drives the foam crest gate.
    float cascadeSigma_[kCascadeCount] = {1.0f, 1.0f, 1.0f, 1.0f};
    // Total RMS height sqrt(sum sigma_c^2); the TES foam crest gate uses it
    // so whitecaps land on the TOTAL wave crests (P1-4).
    float sigmaTotal_ = 1.0f;
    // Hs (significant wave height, m) from the last setSeaState(); the
    // acceptance reference for sigmaTotal_ (target = lastHs_/4 * globalAmplitude).
    float lastHs_ = 0.0f;
    // Phase 7: per-field peak per cascade (centered-gray debug view gains).
    float fieldMaxAll_[kCascadeCount][kFieldCount] = {};
    float fieldMax_[kFieldCount] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};

    bool initialized_   = false;
    bool spectrumDirty_ = true;
    bool resourceDirty_ = false;
    // Sea State 0-10 (Beaufort-like). Default 2 ~ current 6-bft calibration.
    float seaState_ = 2.0f;
    // Swell-band intensity (0..1): the secondary low-frequency spectrum's
    // share of each cascade's primary energy. Persists across setSeaState()
    // so a sea-state change never swallows the swell.
    float swellIntensity_ = 0.3f;
    // Throttle timer for the debug readback (see refreshSpectrumMaxAbs).
    float maxAbsReadTimer_ = 0.0f;
};

}  // namespace engine::scene
