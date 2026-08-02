#include "engine/scene/ocean_fft.h"

#include "engine/core/logger.h"
#include "engine/core/paths.h"

#include <glad/glad.h>
#include <glm/glm.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace engine::scene {

namespace {

std::string readFile(const std::filesystem::path& path) {
    std::ifstream file(path);
    if (!file.is_open()) {
        engine::core::Logger::error("OceanFFT: cannot open shader: " + path.string());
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
    unsigned int id = glCreateShader(GL_COMPUTE_SHADER);
    const char* c   = src.c_str();
    glShaderSource(id, 1, &c, nullptr);
    glCompileShader(id);

    int ok = 0;
    glGetShaderiv(id, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(id, sizeof(log), nullptr, log);
        engine::core::Logger::error(
            std::string("OceanFFT compute compile error [") + path.filename().string() + "]: " + log);
    }
    return id;
}

}  // namespace

void OceanFFT::initialize() {
    if (initialized_) {
        return;
    }
    createTextures();
    buildProgram();
    initialized_ = true;
}

void OceanFFT::shutdown() {
    if (spectrumProgram_ != 0) {
        glDeleteProgram(spectrumProgram_);
        spectrumProgram_ = 0;
    }
    if (timeProgram_ != 0) {
        glDeleteProgram(timeProgram_);
        timeProgram_ = 0;
    }
    if (fftProgram_ != 0) {
        glDeleteProgram(fftProgram_);
        fftProgram_ = 0;
    }
    if (permuteProgram_ != 0) {
        glDeleteProgram(permuteProgram_);
        permuteProgram_ = 0;
    }
    if (visualProgram_ != 0) {
        glDeleteProgram(visualProgram_);
        visualProgram_ = 0;
    }
    const unsigned int textures[] = {
        initialSpectrumTex_, displacementSpectrumTex_, slopeSpectrumTex_,
        pingPongTexA_, pingPongTexB_, butterflyTex_,
        fftResultDispTex_, fftResultSlopeTex_,
        displacementMapTex_, slopeMapTex_, spectrumVisualTex_, displacementMapVisualTex_};
    for (const unsigned int tex : textures) {
        if (tex != 0) {
            glDeleteTextures(1, &tex);
        }
    }
    initialSpectrumTex_ = 0;
    displacementSpectrumTex_ = 0;
    slopeSpectrumTex_ = 0;
    pingPongTexA_ = 0;
    pingPongTexB_ = 0;
    butterflyTex_ = 0;
    fftResultDispTex_ = 0;
    fftResultSlopeTex_ = 0;
    displacementMapTex_ = 0;
    slopeMapTex_ = 0;
    spectrumVisualTex_ = 0;
    displacementMapVisualTex_ = 0;
    initialized_ = false;
}

void OceanFFT::update(float time, float /*deltaTime*/) {
    if (!initialized_) {
        return;
    }

    const int groups = kSpectrumSize / kLocalSize;

    // --- Stage 1: initial spectrum (h0) --------------------------------------
    glUseProgram(spectrumProgram_);

    glUniform1i(glGetUniformLocation(spectrumProgram_, "uSpectrumSize"),   kSpectrumSize);
    glUniform1f(glGetUniformLocation(spectrumProgram_, "uWindSpeed"),      windSpeed);
    glUniform1f(glGetUniformLocation(spectrumProgram_, "uWindDirection"),  windDirection);
    glUniform1f(glGetUniformLocation(spectrumProgram_, "uFetch"),          fetch);
    glUniform1f(glGetUniformLocation(spectrumProgram_, "uDepth"),          depth);
    glUniform1f(glGetUniformLocation(spectrumProgram_, "uLengthScale"),    lengthScale);
    glUniform1f(glGetUniformLocation(spectrumProgram_, "uGamma"),          gamma);
    glUniform1f(glGetUniformLocation(spectrumProgram_, "uSwell"),          swell);
    glUniform1f(glGetUniformLocation(spectrumProgram_, "uShortWavesFade"), shortWavesFade);
    glUniform1f(glGetUniformLocation(spectrumProgram_, "uSpreadBlend"),    spreadBlend);

    glBindImageTexture(0, initialSpectrumTex_, 0, GL_FALSE, 0,
                       GL_WRITE_ONLY, GL_RGBA16F);

    glDispatchCompute(groups, groups, 1);
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    glUseProgram(0);

    // --- Stage 2: time evolution → displacement/slope spectra ---------------
    if (timeProgram_ != 0 && displacementSpectrumTex_ != 0 && slopeSpectrumTex_ != 0) {
        glUseProgram(timeProgram_);

        glUniform1i(glGetUniformLocation(timeProgram_, "uSpectrumSize"),  kSpectrumSize);
        glUniform1f(glGetUniformLocation(timeProgram_, "uTime"),          time);
        glUniform1f(glGetUniformLocation(timeProgram_, "uRepeatTime"),    repeatTime);
        glUniform1f(glGetUniformLocation(timeProgram_, "uLengthScale"),   lengthScale);

        glBindImageTexture(0, initialSpectrumTex_,          0, GL_FALSE, 0, GL_READ_ONLY,  GL_RGBA16F);
        glBindImageTexture(1, displacementSpectrumTex_,     0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA16F);
        glBindImageTexture(2, slopeSpectrumTex_,            0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA16F);

        glDispatchCompute(groups, groups, 1);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
        glUseProgram(0);
    }

    // --- Stage 3: 2D IFFT on displacement + slope spectra --------------------
    if (fftProgram_ != 0) {
        runFFT(displacementSpectrumTex_, fftResultDispTex_);
        runFFT(slopeSpectrumTex_, fftResultSlopeTex_);
    }

    // --- Stage 4: permute + extract final maps --------------------------------
    if (permuteProgram_ != 0 && fftResultDispTex_ != 0 && fftResultSlopeTex_ != 0
        && displacementMapTex_ != 0 && slopeMapTex_ != 0) {
        glUseProgram(permuteProgram_);

        glUniform1i(glGetUniformLocation(permuteProgram_, "uSize"), kSpectrumSize);
        // The h0 spectrum already carries the correct amplitude scale; the
        // unnormalized IFFT sums N² random-phase terms which yields a wave
        // height on the order of the intended meters. Do NOT divide by N².
        glUniform1f(glGetUniformLocation(permuteProgram_, "uScale"), 1.0f);
        glUniform2f(glGetUniformLocation(permuteProgram_, "uLambda"), 1.0f, 1.0f);

        glBindImageTexture(0, fftResultDispTex_,    0, GL_FALSE, 0, GL_READ_ONLY,  GL_RGBA16F);
        glBindImageTexture(1, fftResultSlopeTex_,   0, GL_FALSE, 0, GL_READ_ONLY,  GL_RGBA16F);
        glBindImageTexture(2, displacementMapTex_,  0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA16F);
        glBindImageTexture(3, slopeMapTex_,         0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA16F);

        glDispatchCompute(groups, groups, 1);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
        glUseProgram(0);
    }

    // --- One-shot pipeline diagnostic: verify every stage actually produced data
    {
        static bool diagnosed = false;
        if (!diagnosed) {
            diagnosed = true;
            auto readMax = [](unsigned int tex, const char* name) {
                std::vector<glm::vec4> px(static_cast<size_t>(kSpectrumSize * kSpectrumSize));
                glBindTexture(GL_TEXTURE_2D, tex);
                glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_FLOAT, px.data());
                glBindTexture(GL_TEXTURE_2D, 0);
                float maxAbs = 0.0f;
                for (const auto& p : px) {
                    maxAbs = std::max(maxAbs, std::max(std::abs(p.r), std::abs(p.g)));
                }
                engine::core::Logger::info(
                    std::string("OceanFFT diag[") + name + "] max=" + std::to_string(maxAbs));
            };
            readMax(initialSpectrumTex_, "h0");
            readMax(displacementSpectrumTex_, "dispSpec");
            readMax(slopeSpectrumTex_, "slopeSpec");
            readMax(fftResultDispTex_, "fftDisp");
            readMax(fftResultSlopeTex_, "fftSlope");
            readMax(displacementMapTex_, "dispMap");
            readMax(slopeMapTex_, "slopeMap");
        }
    }

    // --- Visualize the initial spectrum (tonemapped) for the debug view ------
    // The raw h0 magnitude is ~1e-3, so it must be amplified before display.
    if (visualProgram_ != 0 && spectrumVisualTex_ != 0) {
        glUseProgram(visualProgram_);

        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, initialSpectrumTex_);
        glUniform1i(glGetUniformLocation(visualProgram_, "uSpectrum"), 0);
        glUniform1f(glGetUniformLocation(visualProgram_, "uScale"), 20000.0f);
        glUniform1f(glGetUniformLocation(visualProgram_, "uGamma"), 0.5f);
        glUniform1i(glGetUniformLocation(visualProgram_, "uMode"), 0);  // spectrum mag

        glBindImageTexture(1, spectrumVisualTex_, 0, GL_FALSE, 0,
                           GL_WRITE_ONLY, GL_RGBA8);

        glDispatchCompute(groups, groups, 1);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);

        glUseProgram(0);
        glBindTexture(GL_TEXTURE_2D, 0);
    }

    // --- Visualize displacement map (tonemapped) for the debug view -----------
    if (visualProgram_ != 0 && displacementMapVisualTex_ != 0) {
        glUseProgram(visualProgram_);

        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, displacementMapTex_);
        glUniform1i(glGetUniformLocation(visualProgram_, "uSpectrum"), 0);
        // Amplify the height so the ~0.5m waves are clearly visible in [0,1].
        glUniform1f(glGetUniformLocation(visualProgram_, "uScale"), 4.0f);
        glUniform1f(glGetUniformLocation(visualProgram_, "uGamma"), 1.0f);
        glUniform1i(glGetUniformLocation(visualProgram_, "uMode"), 1);  // height (G)

        glBindImageTexture(1, displacementMapVisualTex_, 0, GL_FALSE, 0,
                           GL_WRITE_ONLY, GL_RGBA8);

        glDispatchCompute(groups, groups, 1);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);

        glUseProgram(0);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
}

void OceanFFT::runFFT(unsigned int inputTex, unsigned int outputTex) {
    // 2D IFFT: horizontal passes then vertical passes, ping-ponging between
    // pingPongTexA_ / pingPongTexB_. Result lands in outputTex.
    const int log2N = 9;
    const int groups = kSpectrumSize / kLocalSize;

    // Copy input into buffer A.
    glBindTexture(GL_TEXTURE_2D, pingPongTexA_);
    glCopyImageSubData(inputTex, GL_TEXTURE_2D, 0, 0, 0, 0,
                       pingPongTexA_, GL_TEXTURE_2D, 0, 0, 0, 0,
                       kSpectrumSize, kSpectrumSize, 1);
    glBindTexture(GL_TEXTURE_2D, 0);

    unsigned int cur = pingPongTexA_;
    for (int step = 0; step < log2N; ++step) {
        unsigned int dst = (step % 2 == 0) ? pingPongTexB_ : pingPongTexA_;
        glUseProgram(fftProgram_);
        glUniform1i(glGetUniformLocation(fftProgram_, "uStep"), step);
        glUniform1i(glGetUniformLocation(fftProgram_, "uHorizontal"), 1);
        glBindImageTexture(0, cur, 0, GL_FALSE, 0, GL_READ_ONLY,  GL_RGBA16F);
        glBindImageTexture(1, dst, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA16F);
        glBindImageTexture(2, butterflyTex_, 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA16F);
        glDispatchCompute(groups, groups, 1);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
        glUseProgram(0);
        cur = dst;
    }
    for (int step = 0; step < log2N; ++step) {
        unsigned int dst = (step % 2 == 0) ? pingPongTexA_ : pingPongTexB_;
        if (dst == cur) {
            dst = (dst == pingPongTexA_) ? pingPongTexB_ : pingPongTexA_;
        }
        glUseProgram(fftProgram_);
        glUniform1i(glGetUniformLocation(fftProgram_, "uStep"), step);
        glUniform1i(glGetUniformLocation(fftProgram_, "uHorizontal"), 0);
        glBindImageTexture(0, cur, 0, GL_FALSE, 0, GL_READ_ONLY,  GL_RGBA16F);
        glBindImageTexture(1, dst, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA16F);
        glBindImageTexture(2, butterflyTex_, 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA16F);
        glDispatchCompute(groups, groups, 1);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
        glUseProgram(0);
        cur = dst;
    }

    // Copy final result to output.
    glCopyImageSubData(cur, GL_TEXTURE_2D, 0, 0, 0, 0,
                       outputTex, GL_TEXTURE_2D, 0, 0, 0, 0,
                       kSpectrumSize, kSpectrumSize, 1);
}

void OceanFFT::buildProgram() {
    const auto compPath = engine::core::Paths::shader("scene/ocean_spectrum.comp");
    const unsigned int cs = compileCompute(compPath);

    spectrumProgram_ = glCreateProgram();
    if (cs) {
        glAttachShader(spectrumProgram_, cs);
    }
    glLinkProgram(spectrumProgram_);

    int ok = 0;
    glGetProgramiv(spectrumProgram_, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(spectrumProgram_, sizeof(log), nullptr, log);
        engine::core::Logger::error(std::string("OceanFFT program link error: ") + log);
    }

    if (cs) {
        glDeleteShader(cs);
    }

    // --- Time evolution program (h̃ → displacement/slope spectra) ------------
    const auto timePath = engine::core::Paths::shader("scene/ocean_spectrum_time.comp");
    const unsigned int tcs = compileCompute(timePath);

    timeProgram_ = glCreateProgram();
    if (tcs) {
        glAttachShader(timeProgram_, tcs);
    }
    glLinkProgram(timeProgram_);

    glGetProgramiv(timeProgram_, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(timeProgram_, sizeof(log), nullptr, log);
        engine::core::Logger::error(std::string("OceanFFT time program link error: ") + log);
    }

    if (tcs) {
        glDeleteShader(tcs);
    }

    // --- FFT program (butterfly stage) ---------------------------------------
    const auto fftPath = engine::core::Paths::shader("scene/ocean_fft.comp");
    const unsigned int fcs = compileCompute(fftPath);

    fftProgram_ = glCreateProgram();
    if (fcs) {
        glAttachShader(fftProgram_, fcs);
    }
    glLinkProgram(fftProgram_);

    glGetProgramiv(fftProgram_, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(fftProgram_, sizeof(log), nullptr, log);
        engine::core::Logger::error(std::string("OceanFFT fft program link error: ") + log);
    }

    if (fcs) {
        glDeleteShader(fcs);
    }

    // --- Permute program (IFFT result → displacement/slope maps) --------------
    const auto permPath = engine::core::Paths::shader("scene/ocean_permute.comp");
    const unsigned int pcs = compileCompute(permPath);

    permuteProgram_ = glCreateProgram();
    if (pcs) {
        glAttachShader(permuteProgram_, pcs);
    }
    glLinkProgram(permuteProgram_);

    glGetProgramiv(permuteProgram_, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(permuteProgram_, sizeof(log), nullptr, log);
        engine::core::Logger::error(std::string("OceanFFT permute program link error: ") + log);
    }

    if (pcs) {
        glDeleteShader(pcs);
    }

    // --- Visualization program (tonemaps the spectrum for the debug view) -----
    const auto visPath = engine::core::Paths::shader("scene/ocean_spectrum_visual.comp");
    const unsigned int vcs = compileCompute(visPath);

    visualProgram_ = glCreateProgram();
    if (vcs) {
        glAttachShader(visualProgram_, vcs);
    }
    glLinkProgram(visualProgram_);

    glGetProgramiv(visualProgram_, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(visualProgram_, sizeof(log), nullptr, log);
        engine::core::Logger::error(std::string("OceanFFT visual program link error: ") + log);
    }

    if (vcs) {
        glDeleteShader(vcs);
    }
}

void OceanFFT::createTextures() {
    auto createRgba16f = [](unsigned int& tex, int size, GLint wrap) {
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA16F, size, size);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
        glBindTexture(GL_TEXTURE_2D, 0);
    };
    // FFT intermediates and IFFT results: RGBA32F (full precision). The
    // unnormalized 2D IFFT output magnitude grows toward O(N), so RGBA16F
    // (max 65504) would overflow for large wave amplitudes.
    auto createRgba32f = [](unsigned int& tex, int size, GLint wrap) {
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA32F, size, size);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
        glBindTexture(GL_TEXTURE_2D, 0);
    };

    createRgba16f(initialSpectrumTex_, kSpectrumSize, GL_REPEAT);
    createRgba16f(displacementSpectrumTex_, kSpectrumSize, GL_REPEAT);
    createRgba16f(slopeSpectrumTex_, kSpectrumSize, GL_REPEAT);
    createRgba16f(pingPongTexA_, kSpectrumSize, GL_REPEAT);
    createRgba16f(pingPongTexB_, kSpectrumSize, GL_REPEAT);
    createRgba16f(fftResultDispTex_, kSpectrumSize, GL_REPEAT);
    createRgba16f(fftResultSlopeTex_, kSpectrumSize, GL_REPEAT);
    // Displacement/slope maps are periodic (FFT output); tile with GL_REPEAT
    // so the tessellated ocean plane samples a repeated wave field.
    createRgba16f(displacementMapTex_, kSpectrumSize, GL_REPEAT);
    createRgba16f(slopeMapTex_, kSpectrumSize, GL_REPEAT);

    // Butterfly texture: log2(N) columns x N rows (RGBA16F).
    const int log2N = 9;  // 512
    glGenTextures(1, &butterflyTex_);
    glBindTexture(GL_TEXTURE_2D, butterflyTex_);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA16F, log2N, kSpectrumSize);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    buildButterflyTexture();
    glBindTexture(GL_TEXTURE_2D, 0);

    // Visualization textures (RGBA8).
    auto createRgba8 = [](unsigned int& tex, int size) {
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, size, size);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);
    };
    createRgba8(spectrumVisualTex_, kSpectrumSize);
    createRgba8(displacementMapVisualTex_, kSpectrumSize);
}

void OceanFFT::buildButterflyTexture() {
    const int N = kSpectrumSize;
    const int log2N = 9;
    const float PI = 3.141592653589793f;

    // Butterfly texture: width=log2(N), height=N (texel(step, k)).
    // Stored row-major with k as row and step as column.
    std::vector<glm::vec4> data(static_cast<size_t>(N) * log2N);

    for (int step = 0; step < log2N; ++step) {
        const int b = N >> (step + 1);
        for (int k = 0; k < N / 2; ++k) {
            // i = (2*b*(k/b) + k%b) % N ; W = e^{-2πi·((k/b)·b)/N}
            const int i = (2 * b * (k / b) + k % b) % N;
            const float angle = -2.0f * PI * static_cast<float>((k / b) * b) / static_cast<float>(N);
            const glm::vec2 W(std::cos(angle), std::sin(angle));

            // texel(step, k) = ( W, i, i+b)
            data[static_cast<size_t>(k) * log2N + step] =
                glm::vec4(W.x, W.y, static_cast<float>(i), static_cast<float>(i + b));
            // texel(step, k + N/2) = (-W, i, i+b)
            data[static_cast<size_t>(k + N / 2) * log2N + step] =
                glm::vec4(-W.x, -W.y, static_cast<float>(i), static_cast<float>(i + b));
        }
    }

    glBindTexture(GL_TEXTURE_2D, butterflyTex_);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, log2N, N, GL_RGBA, GL_FLOAT, data.data());
    glBindTexture(GL_TEXTURE_2D, 0);
}

}  // namespace engine::scene
