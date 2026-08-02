#pragma once

#include <cstdint>

namespace engine::scene {

// GPU FFT ocean simulation following the Tessendorf / Acerola pipeline.
//
// Stage 1: JONSWAP oceanographic spectrum generation (compute shader).
// Stage 2: spectrum time evolution -> displacement/slope spectra.
// Stage 3: 2D inverse FFT (butterfly texture + horizontal/vertical passes).
// Stage 4: checkerboard permute -> displacement map / slope map.
//
// The spectrum textures are RGBA16F; each texel stores two complex values
// (RG and BA) so one FFT pass transforms two real spectra at once.
class OceanFFT {
public:
    static constexpr int kSpectrumSize = 512;   // power of two FFT domain
    static constexpr int kLocalSize     = 8;    // compute shader workgroup

    void initialize();
    void shutdown();
    // Full pipeline per frame: spectrum -> time -> IFFT -> permute.
    void update(float time, float deltaTime);

    // GL object handles (registered into the render context debug views).
    unsigned int initialSpectrumTexture() const { return initialSpectrumTex_; }
    unsigned int spectrumVisualTexture() const { return spectrumVisualTex_; }
    unsigned int displacementSpectrumTexture() const { return displacementSpectrumTex_; }
    unsigned int slopeSpectrumTexture() const { return slopeSpectrumTex_; }
    unsigned int displacementMapTexture() const { return displacementMapTex_; }
    unsigned int displacementMapVisualTexture() const { return displacementMapVisualTex_; }
    unsigned int slopeMapTexture() const { return slopeMapTex_; }

    // --- Spectrum parameters (Tessendorf model) ---
    float windSpeed    = 12.0f;   // m/s at 10m above sea level
    float windDirection = 0.0f;   // radians, primary wave travel direction
    float fetch        = 2000.0f; // wind fetch (m)
    float depth        = 50.0f;   // ocean depth (m), used by TMA correction
    float lengthScale  = 1000.0f; // simulation domain size (m)
    float repeatTime   = 20.0f;   // how quickly the waves animate
    float gamma        = 3.3f;    // JONSWAP peak enhancement factor
    float swell        = 0.3f;    // wave elongation control [0..1]
    float shortWavesFade = 0.25f; // suppress high-frequency waves (anti-aliasing)
    float spreadBlend  = 0.6f;    // blend agitated motion vs wind direction

private:
    void buildProgram();
    void createTextures();
    void buildButterflyTexture();
    void runFFT(unsigned int inputTex, unsigned int outputTex);

    // GL resources
    unsigned int spectrumProgram_      = 0;
    unsigned int timeProgram_          = 0;
    unsigned int fftProgram_           = 0;
    unsigned int permuteProgram_       = 0;
    unsigned int visualProgram_        = 0;
    unsigned int initialSpectrumTex_   = 0;
    unsigned int displacementSpectrumTex_ = 0;
    unsigned int slopeSpectrumTex_     = 0;
    // FFT intermediates use RGBA32F (full precision): the unnormalized IFFT
    // output reaches O(N²) magnitude, which overflows RGBA16F (max 65504).
    unsigned int pingPongTexA_         = 0;   // FFT scratch buffer A (RGBA32F)
    unsigned int pingPongTexB_         = 0;   // FFT scratch buffer B (RGBA32F)
    unsigned int butterflyTex_         = 0;   // log2(N) x N twiddle/index table
    unsigned int fftResultDispTex_     = 0;   // IFFT output (RGBA32F)
    unsigned int fftResultSlopeTex_    = 0;   // IFFT output (RGBA32F)
    unsigned int displacementMapTex_   = 0;   // final spatial-domain map
    unsigned int slopeMapTex_          = 0;   // final slope map
    unsigned int spectrumVisualTex_    = 0;
    unsigned int displacementMapVisualTex_ = 0;  // tonemapped for debug view

    bool initialized_ = false;
};

}  // namespace engine::scene
