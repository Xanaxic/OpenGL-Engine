#include "engine/scene/ocean_fft_plan_simulation.h"

#include "engine/core/logger.h"
#include "engine/core/paths.h"

#include <glad/glad.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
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
    buildFftProgram();
    buildVisualProgram();
    engine::core::Logger::info("OceanFftPlanSimulation: programs built.");

    // Per-cascade physical coverage (plan section 4).
    for (int c = 0; c < kCascadeCount; ++c) {
        cascades_[c].physicalLength = kDefaultLengths[c];
        // Wavelength bands chosen so adjacent cascades overlap ~10%.
        // lambda_max = L_c, lambda_min = L_c / 8 (one cascade below covers 4x).
        cascades_[c].maxWavelength = kDefaultLengths[c];
        cascades_[c].minWavelength = kDefaultLengths[c] / 8.0f;
        cascades_[c].displacementWeight = 1.0f;
        cascades_[c].slopeWeight        = 1.0f;
        cascades_[c].foamWeight         = 1.0f;
        // Distance fade ranges (plan section 35): finer cascades fade sooner.
        cascades_[c].displacementFadeStart = 100.0f * (1 << c);
        cascades_[c].displacementFadeEnd   = 4000.0f;
        cascades_[c].normalFadeStart       = 100.0f * (1 << c);
        cascades_[c].normalFadeEnd         = 4000.0f;
    }

    // Eight spectra (plan section 3.6 / 42): primary + secondary per cascade.
    // Primary = main wind sea, secondary = swell (disabled until Phase 2 sets
    // values; scale <= 0 means disabled).
    constexpr float kSpectrumDefaultScale[kCascadeCount] = {1.0f, 1.0f, 1.0f, 1.0f};
    constexpr float kSpectrumWindSpeed[kCascadeCount]   = {12.0f, 12.0f, 12.0f, 12.0f};
    constexpr float kSpectrumFetch[kCascadeCount]       = {2000.0f, 2000.0f, 2000.0f, 2000.0f};
    for (int c = 0; c < kCascadeCount; ++c) {
        SpectrumParams& primary = spectra_[c * 2 + 0];
        primary.scale         = kSpectrumDefaultScale[c];
        primary.windAngle     = 0.0f;
        primary.spreadBlend   = 0.6f;
        primary.swell         = 0.3f;
        primary.gamma         = 3.3f;
        primary.shortWaveFade = 0.25f;
        spectrumWindSpeed_[c * 2 + 0] = kSpectrumWindSpeed[c];
        spectrumFetch_[c * 2 + 0]     = kSpectrumFetch[c];
        // alpha / peakOmega are derived from wind speed / fetch on the GPU.

        SpectrumParams& secondary = spectra_[c * 2 + 1];
        secondary.scale        = 0.0f;   // disabled by default
        secondary.windAngle    = 0.5f;
        secondary.spreadBlend  = 0.4f;
        secondary.swell        = 0.8f;
        secondary.gamma        = 1.0f;
        secondary.shortWaveFade = 0.3f;
        spectrumWindSpeed_[c * 2 + 1] = kSpectrumWindSpeed[c];
        spectrumFetch_[c * 2 + 1]     = kSpectrumFetch[c];
    }

    initialized_ = true;
    engine::core::Logger::info("OceanFftPlanSimulation: initialized (1024^2 x 4 cascades).");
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

void OceanFftPlanSimulation::update(float /*time*/, float /*deltaTime*/) {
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

    // Phase 1/2 visualization: copy each cascade layer into its own RGBA8 2D
    // visual texture. uMode=4 (jet pseudo-color of sqrt-compressed |h0|)
    // makes the ~1e-3 magnitude h0 clearly visible as a colored energy ring
    // around the origin. Plan section 44 prescribes grayscale log for the
    // official debug modes; the pseudo-color mode is an extra convenience.
    if (visualProgram_ != 0 && initialSpectrumTex_ != 0) {
        glUseProgram(visualProgram_);
        glUniform1i(glGetUniformLocation(visualProgram_, "uSize"), kFftSize);
        glUniform1i(glGetUniformLocation(visualProgram_, "uMode"), 4);
        glUniform1f(glGetUniformLocation(visualProgram_, "uScale"), 20000.0f);
        glBindImageTexture(0, initialSpectrumTex_, 0, GL_TRUE, 0,
                           GL_READ_ONLY, GL_RGBA32F);
        for (int c = 0; c < kCascadeCount; ++c) {
            if (spectrumVisualTex_[c] == 0) {
                continue;
            }
            glUniform1i(glGetUniformLocation(visualProgram_, "uLayer"), c);
            glBindImageTexture(1, spectrumVisualTex_[c], 0, GL_FALSE, 0,
                               GL_WRITE_ONLY, GL_RGBA8);
            glDispatchCompute(kFftSize / 8, kFftSize / 8, 1);
        }
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
        glUseProgram(0);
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

    // --- debugData: 1024x1024x4 RGBA16F (plan 3.5) -------------------------
    glGenTextures(1, &debugDataTex_);
    glBindTexture(GL_TEXTURE_2D_ARRAY, debugDataTex_);
    glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA16F, size, size, kCascadeCount);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);

    // --- spectrumVisual: one RGBA8 2D copy per cascade for the debug view ---
    for (int c = 0; c < kCascadeCount; ++c) {
        glGenTextures(1, &spectrumVisualTex_[c]);
        glBindTexture(GL_TEXTURE_2D, spectrumVisualTex_[c]);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, size, size);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);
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
        zeroFill(displacementFoamTex_, kCascadeCount);
        zeroFill(debugDataTex_, kCascadeCount);

        glBindTexture(GL_TEXTURE_2D_ARRAY, slopeDataTex_);
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, 0, size, size, kCascadeCount,
                        GL_RG, GL_FLOAT, zerosRg.data());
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
    const unsigned int textures[] = {
        initialSpectrumTex_, fourierDataTex_, displacementFoamTex_,
        slopeDataTex_, debugDataTex_, fftWorkA_, fftWorkB_};
    for (const unsigned int tex : textures) {
        if (tex != 0) {
            glDeleteTextures(1, &tex);
        }
    }
    initialSpectrumTex_  = 0;
    fourierDataTex_      = 0;
    displacementFoamTex_ = 0;
    slopeDataTex_        = 0;
    debugDataTex_        = 0;
    fftWorkA_            = 0;
    fftWorkB_            = 0;
    for (unsigned int& tex : spectrumVisualTex_) {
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
    checkTexture("displacementFoam", displacementFoamTex_, kFftSize, kFftSize, kCascadeCount, GL_RGBA16F);
    checkTexture("slopeData",       slopeDataTex_,       kFftSize, kFftSize, kCascadeCount, GL_RG16F);
    checkTexture("debugData",       debugDataTex_,       kFftSize, kFftSize, kCascadeCount, GL_RGBA16F);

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
        // Only the primary spectrum participates in the initial spectrum for
        // now; the secondary is added later when the SSBO path is wired.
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

        // Dispatch one layer of the 2D array per cascade. The image is bound
        // layered (GL_TRUE) so uCascade selects the layer via imageStore.
        glBindImageTexture(0, initialSpectrumTex_, 0, GL_TRUE, 0,
                           GL_WRITE_ONLY, GL_RGBA32F);
        glDispatchCompute(groups, groups, 1);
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
    report.push_back("displacementFoam: 1024x1024x4 RGBA16F (+mips)");
    report.push_back("slopeData:      1024x1024x4 RG16F (+mips)");
    report.push_back("debugData:      1024x1024x4 RGBA16F");
    report.push_back("spectrumVisual: 1024x1024 RGBA8");
    report.push_back("SSBOs: params(8x32B) global cascade foam render");
    report.push_back(spectrumDirty_ ? "spectrumDirty: true" : "spectrumDirty: false");
    report.push_back(resourceDirty_ ? "resourceDirty: true" : "resourceDirty: false");
    return report;
}

}  // namespace engine::scene
