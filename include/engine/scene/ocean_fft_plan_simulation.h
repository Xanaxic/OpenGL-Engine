#pragma once

#include <cstdint>
#include <string>
#include <vector>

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
        float foamWeight         = 1.0f;
        float displacementFadeStart = 0.0f;
        float displacementFadeEnd   = 0.0f;
        float normalFadeStart       = 0.0f;
        float normalFadeEnd         = 0.0f;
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
        float jacobianThreshold  = 0.75f;
        float minimumCompression = 0.02f;
        float foamAddRate        = 1.5f;
        float foamDecayRate      = 0.35f;
        float foamColorR         = 0.65f;
        float foamColorG         = 0.68f;
        float foamColorB         = 0.65f;
        float foamRoughnessAdd   = 0.4f;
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

    // Default physical coverage lengths (plan section 4).
    static constexpr float kDefaultLengths[kCascadeCount] = {2048.0f, 512.0f, 128.0f, 32.0f};

    // ------------------------------------------------------------------
    // Lifecycle
    // ------------------------------------------------------------------
    void initialize();
    void shutdown();
    void update(float time, float deltaTime);

    // GL object handles (registered into render context debug views).
    unsigned int initialSpectrumTexture()  const { return initialSpectrumTex_; }
    unsigned int fourierDataTexture()      const { return fourierDataTex_; }
    unsigned int displacementFoamTexture() const { return displacementFoamTex_; }
    unsigned int slopeDataTexture()        const { return slopeDataTex_; }
    unsigned int debugDataTexture()        const { return debugDataTex_; }
    // One per-cascade visualization (RGBA8 2D) so each level can be inspected.
    unsigned int spectrumVisualTexture(int cascade) const {
        return cascade >= 0 && cascade < kCascadeCount ? spectrumVisualTex_[cascade] : 0;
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
    void buildVisualProgram();
    void dispatchInitialSpectrum();
    void dispatchPackConjugates();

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

    // GL resources (plan section 3)
    unsigned int initialSpectrumTex_  = 0;   // 1024x1024x4 RGBA32F
    unsigned int fourierDataTex_      = 0;   // 1024x1024x8 RGBA32F
    unsigned int displacementFoamTex_ = 0;   // 1024x1024x4 RGBA16F
    unsigned int slopeDataTex_        = 0;   // 1024x1024x4 RG16F
    unsigned int debugDataTex_        = 0;   // 1024x1024x4 RGBA16F
    unsigned int spectrumVisualTex_[kCascadeCount] = {0, 0, 0, 0}; // RGBA8 per cascade

    unsigned int paramsSSBO_ = 0;            // spectrum params (8 * 32 bytes)
    unsigned int globalSSBO_ = 0;            // global params
    unsigned int cascadeSSBO_ = 0;           // cascade params (4 * 40 bytes)
    unsigned int foamSSBO_   = 0;            // foam params
    unsigned int renderSSBO_ = 0;            // render params

    unsigned int visualProgram_ = 0;         // debug visualization compute
    unsigned int spectrumProgram_ = 0;       // Pass A: initial JONSWAP spectrum
    unsigned int packProgram_ = 0;           // Pass B: Hermitian conjugate pack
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

    bool initialized_   = false;
    bool spectrumDirty_ = true;
    bool resourceDirty_ = false;
};

}  // namespace engine::scene
