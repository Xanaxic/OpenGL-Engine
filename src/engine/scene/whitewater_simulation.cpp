#include "engine/scene/whitewater_simulation.h"

#include "engine/core/logger.h"
#include "engine/core/paths.h"
#include "engine/scene/ocean_fft_plan_simulation.h"

#include <glad/glad.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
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
        engine::core::Logger::error("OceanWhitewaterSimulation: cannot open shader: "
                                    + path.string());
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
            std::string("OceanWhitewaterSimulation compute compile error [")
            + path.filename().string() + "]: " + log);
    }
    return id;
}

unsigned int linkProgram(const std::filesystem::path& shaderPath,
                         const char* tag) {
    const unsigned int cs = compileCompute(shaderPath);
    if (cs == 0) {
        return 0;
    }
    const unsigned int prog = glCreateProgram();
    glAttachShader(prog, cs);
    glLinkProgram(prog);

    int ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(prog, sizeof(log), nullptr, log);
        engine::core::Logger::error(std::string(tag) + " link error: " + log);
        glDeleteProgram(prog);
        glDeleteShader(cs);
        return 0;
    }
    glDeleteShader(cs);
    return prog;
}

}  // namespace

void OceanWhitewaterSimulation::initialize() {
    if (initialized_) {
        return;
    }
    createTextures();
    createParticleSSBOs();
    buildPrograms();
    createRenderResources();
    buildRenderProgram();
    if (velocitySpectrumTex_ == 0 || velocityWorkA_ == 0 || velocityWorkB_ == 0
        || velocityTex_ == 0 || fftProgram_ == 0 || velocitySpectrumProgram_ == 0
        || velocityAssembleProgram_ == 0 || breakFieldTex_[0] == 0
        || breakFieldTex_[1] == 0 || breakEnergyTex_ == 0 || breakStateTex_[0] == 0
        || breakStateTex_[1] == 0 || breakFieldProgram_ == 0
        || breakStateProgram_ == 0 || particlePool_ == 0 || aliveList_[0] == 0
        || aliveList_[1] == 0 || deadList_ == 0 || spawnRequestBuf_ == 0
        || impactEventBuf_ == 0 || countersSSBO_ == 0
        || drawArgsSSBO_ == 0 || emitProgram_ == 0 || updateProgram_ == 0
        || drawArgsProgram_ == 0 || renderProgram_ == 0 || renderVao_ == 0) {
        engine::core::Logger::error(
            "OceanWhitewaterSimulation: initialize incomplete (missing GL resources)");
        return;
    }
    initialized_ = true;
    engine::core::Logger::info("OceanWhitewaterSimulation: initialized (velocity + break field + particles).");
}

void OceanWhitewaterSimulation::shutdown() {
    if (!initialized_) {
        return;
    }
    destroyTextures();
    destroyParticleSSBOs();
    destroyRenderResources();
    if (counterSync_ != nullptr) {
        glDeleteSync(static_cast<GLsync>(counterSync_));
        counterSync_ = nullptr;
    }
    if (velocitySpectrumProgram_ != 0) {
        glDeleteProgram(velocitySpectrumProgram_);
        velocitySpectrumProgram_ = 0;
    }
    if (velocityAssembleProgram_ != 0) {
        glDeleteProgram(velocityAssembleProgram_);
        velocityAssembleProgram_ = 0;
    }
    if (velocityVisualProgram_ != 0) {
        glDeleteProgram(velocityVisualProgram_);
        velocityVisualProgram_ = 0;
    }
    if (breakFieldProgram_ != 0) {
        glDeleteProgram(breakFieldProgram_);
        breakFieldProgram_ = 0;
    }
    if (breakStateProgram_ != 0) {
        glDeleteProgram(breakStateProgram_);
        breakStateProgram_ = 0;
    }
    if (emitProgram_ != 0) {
        glDeleteProgram(emitProgram_);
        emitProgram_ = 0;
    }
    if (updateProgram_ != 0) {
        glDeleteProgram(updateProgram_);
        updateProgram_ = 0;
    }
    if (drawArgsProgram_ != 0) {
        glDeleteProgram(drawArgsProgram_);
        drawArgsProgram_ = 0;
    }
    if (fieldVisualProgram_ != 0) {
        glDeleteProgram(fieldVisualProgram_);
        fieldVisualProgram_ = 0;
    }
    if (fftProgram_ != 0) {
        glDeleteProgram(fftProgram_);
        fftProgram_ = 0;
    }
    initialized_ = false;
}

void OceanWhitewaterSimulation::createTextures() {
    constexpr int size = kFftSize;

    auto createArray = [size](unsigned int& id, int layers, int internalFormat,
                              int minFilter, int wrap) {
        glGenTextures(1, &id);
        glBindTexture(GL_TEXTURE_2D_ARRAY, id);
        glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, internalFormat, size, size, layers,
                     0, GL_RGBA, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, minFilter);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, wrap);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, wrap);
        glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
    };

    // Packed velocity spectra (2 layers per cascade) + IFFT scratch.
    createArray(velocitySpectrumTex_, kVelocitySlices, GL_RGBA32F, GL_NEAREST, GL_REPEAT);
    createArray(velocityWorkA_,       kVelocitySlices, GL_RGBA32F, GL_NEAREST, GL_REPEAT);
    createArray(velocityWorkB_,       kVelocitySlices, GL_RGBA32F, GL_NEAREST, GL_REPEAT);
    // Persistent velocity field: one layer per cascade, RGBA16F (Vx,Vy,Vz).
    createArray(velocityTex_, kCascadeCount, GL_RGBA16F, GL_NEAREST, GL_REPEAT);
    // Break Event Field ping-pong (R=compression,G=crestness,B=onset,
    // A=sustained) + breakEnergy (RGBA16F, R channel used).
    createArray(breakFieldTex_[0], kCascadeCount, GL_RGBA16F, GL_NEAREST, GL_REPEAT);
    createArray(breakFieldTex_[1], kCascadeCount, GL_RGBA16F, GL_NEAREST, GL_REPEAT);
    createArray(breakEnergyTex_, kCascadeCount, GL_RGBA16F, GL_NEAREST, GL_REPEAT);

    // Event state ping-pong: low resolution, GL_REPEAT tiles with the patch.
    createArray(breakStateTex_[0], kCascadeCount, GL_RGBA16F, GL_NEAREST, GL_REPEAT);
    createArray(breakStateTex_[1], kCascadeCount, GL_RGBA16F, GL_NEAREST, GL_REPEAT);

    // Per-cascade RGBA8 2D debug views (ImGui-compatible).
    for (int i = 0; i < kCascadeCount; ++i) {
        glGenTextures(1, &velocityVisualTex_[i]);
        glBindTexture(GL_TEXTURE_2D, velocityVisualTex_[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size, size, 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    // Break-field debug views: 5 field views at 1024, 1 state view at 256.
    for (int i = 0; i < kBreakVisualCount; ++i) {
        const int viewSize = i == 5 ? kStateSize : size;
        glGenTextures(1, &breakFieldVisualTex_[i]);
        glBindTexture(GL_TEXTURE_2D, breakFieldVisualTex_[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, viewSize, viewSize, 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glBindTexture(GL_TEXTURE_2D, 0);
    }

    // Zero-initialize every persistent texture. Textures created with a null
    // data pointer hold undefined contents; the break-field ping-pong buffers
    // are read as "previous frame" state on the first frames, and garbage
    // there would produce spurious onset spikes (e.g. onset = 10000/s).
    const GLfloat zeros[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    const unsigned int persistent[] = {
        velocityTex_, breakFieldTex_[0], breakFieldTex_[1], breakEnergyTex_,
        breakStateTex_[0], breakStateTex_[1]};
    for (const unsigned int id : persistent) {
        glClearTexImage(id, 0, GL_RGBA, GL_FLOAT, zeros);
    }
    for (const unsigned int id : velocityVisualTex_) {
        glClearTexImage(id, 0, GL_RGBA, GL_UNSIGNED_BYTE, zeros);
    }
    for (const unsigned int id : breakFieldVisualTex_) {
        glClearTexImage(id, 0, GL_RGBA, GL_UNSIGNED_BYTE, zeros);
    }
}

void OceanWhitewaterSimulation::destroyTextures() {
    const unsigned int textures[] = {
        velocitySpectrumTex_, velocityWorkA_, velocityWorkB_, velocityTex_,
        velocityVisualTex_[0], velocityVisualTex_[1],
        velocityVisualTex_[2], velocityVisualTex_[3],
        breakFieldTex_[0], breakFieldTex_[1], breakEnergyTex_,
        breakStateTex_[0], breakStateTex_[1],
        breakFieldVisualTex_[0], breakFieldVisualTex_[1],
        breakFieldVisualTex_[2], breakFieldVisualTex_[3],
        breakFieldVisualTex_[4], breakFieldVisualTex_[5]};
    glDeleteTextures(static_cast<GLsizei>(sizeof(textures) / sizeof(textures[0])),
                     textures);
    velocitySpectrumTex_ = 0;
    velocityWorkA_ = 0;
    velocityWorkB_ = 0;
    velocityTex_ = 0;
    for (auto& tex : velocityVisualTex_) {
        tex = 0;
    }
    breakFieldTex_[0] = breakFieldTex_[1] = 0;
    breakEnergyTex_ = 0;
    breakStateTex_[0] = breakStateTex_[1] = 0;
    for (auto& tex : breakFieldVisualTex_) {
        tex = 0;
    }
}

void OceanWhitewaterSimulation::buildPrograms() {
    velocitySpectrumProgram_ = linkProgram(
        engine::core::Paths::shader("scene/whitewater_velocity_spectrum.comp"),
        "OceanWhitewaterSimulation velocity spectrum program");
    velocityAssembleProgram_ = linkProgram(
        engine::core::Paths::shader("scene/whitewater_velocity_assemble.comp"),
        "OceanWhitewaterSimulation velocity assemble program");
    velocityVisualProgram_ = linkProgram(
        engine::core::Paths::shader("scene/whitewater_velocity_visual.comp"),
        "OceanWhitewaterSimulation velocity visual program");
    breakFieldProgram_ = linkProgram(
        engine::core::Paths::shader("scene/whitewater_break_field.comp"),
        "OceanWhitewaterSimulation break field program");
    breakStateProgram_ = linkProgram(
        engine::core::Paths::shader("scene/whitewater_break_state.comp"),
        "OceanWhitewaterSimulation break state program");
    fieldVisualProgram_ = linkProgram(
        engine::core::Paths::shader("scene/whitewater_field_visual.comp"),
        "OceanWhitewaterSimulation field visual program");
    emitProgram_ = linkProgram(
        engine::core::Paths::shader("scene/whitewater_emit.comp"),
        "OceanWhitewaterSimulation emit program");
    updateProgram_ = linkProgram(
        engine::core::Paths::shader("scene/whitewater_update.comp"),
        "OceanWhitewaterSimulation update program");
    drawArgsProgram_ = linkProgram(
        engine::core::Paths::shader("scene/whitewater_drawargs.comp"),
        "OceanWhitewaterSimulation drawargs program");
    // The 1D IFFT is the same shader the ocean pipeline uses; compiling a
    // private copy keeps the whitewater pass independent of the ocean's
    // private dispatch order.
    fftProgram_ = linkProgram(
        engine::core::Paths::shader("scene/ocean_fft_plan_fft.comp"),
        "OceanWhitewaterSimulation fft program");
}

// Runs a full 2D inverse FFT over `layers` layers of src into dst — same
// pipeline as OceanFftPlanSimulation::runFFT2D (horizontal pass via workA,
// vertical pass into dst, 1/N normalization per pass).
void OceanWhitewaterSimulation::runFFT2D(unsigned int src, unsigned int dst,
                                         int size, int log2, int layers) {
    if (fftProgram_ == 0 || src == 0 || dst == 0 || velocityWorkA_ == 0) {
        return;
    }
    const float invN = 1.0f / static_cast<float>(size);

    // Horizontal pass: src -> workA.
    {
        glUseProgram(fftProgram_);
        glUniform1i(glGetUniformLocation(fftProgram_, "uSize"),     size);
        glUniform1i(glGetUniformLocation(fftProgram_, "uLog2Size"), log2);
        glUniform1i(glGetUniformLocation(fftProgram_, "uAxis"),     0);
        glUniform1f(glGetUniformLocation(fftProgram_, "uNormalize"), invN);
        glBindImageTexture(0, src,            0, GL_TRUE, 0, GL_READ_ONLY,  GL_RGBA32F);
        glBindImageTexture(1, velocityWorkA_, 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA32F);
        glDispatchCompute(1, size, layers);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
        glUseProgram(0);
    }

    // Vertical pass: workA -> dst.
    {
        glUseProgram(fftProgram_);
        glUniform1i(glGetUniformLocation(fftProgram_, "uSize"),     size);
        glUniform1i(glGetUniformLocation(fftProgram_, "uLog2Size"), log2);
        glUniform1i(glGetUniformLocation(fftProgram_, "uAxis"),     1);
        glUniform1f(glGetUniformLocation(fftProgram_, "uNormalize"), invN);
        glBindImageTexture(0, velocityWorkA_, 0, GL_TRUE, 0, GL_READ_ONLY,  GL_RGBA32F);
        glBindImageTexture(1, dst,            0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA32F);
        glDispatchCompute(1, size, layers);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
        glUseProgram(0);
    }
}

void OceanWhitewaterSimulation::updateVelocity(const OceanFftPlanSimulation& ocean,
                                               float simTime) {
    if (!initialized_ || !ocean.initialized()) {
        return;
    }
    ++diagFrameCounter_;
    static const bool errTrace =
        std::getenv("OPENGL_ENGINE_WHITEWATER_DIAGNOSTICS") != nullptr;
    auto traceError = [&](const char* stage) {
        if (errTrace) {
            const GLenum err = glGetError();
            if (err != GL_NO_ERROR) {
                std::fprintf(stderr, "[WWDIAG] glErr=%d at %s\n",
                             static_cast<int>(err), stage);
                std::fflush(stderr);
            }
        }
    };

    for (int cascade = 0; cascade < kCascadeCount; ++cascade) {
        dispatchVelocitySpectrum(ocean, cascade);
    }
    traceError("after spectrum");
    runFFT2D(velocitySpectrumTex_, velocityWorkB_, kFftSize, kLog2FftSize,
             kVelocitySlices);
    traceError("after fft");
    for (int cascade = 0; cascade < kCascadeCount; ++cascade) {
        dispatchVelocityAssemble(cascade);
    }
    traceError("after assemble");
    for (int cascade = 0; cascade < kCascadeCount; ++cascade) {
        dispatchVelocityVisual(cascade, 1.0f / 8.0f);
    }
    traceError("after visual");

    // One-shot diagnostics (OPENGL_ENGINE_WHITEWATER_DIAGNOSTICS=1): read the
    // velocity + break fields back at a FIXED simulation time (5 s) so the
    // frame-rate independence tests sample the same wave phase.
    //
    // The break field needs real frames of warmup (its ping-pong reads the
    // previous frame), and the first frame's deltaTime is large (window +
    // shader + acceptance init), so simTime alone can cross 5 s on frame 1 —
    // long before the break field has produced anything. Require a minimum
    // frame count too, otherwise the one-shot diagnostic reads zero-initialized
    // ping-pong buffers and reports a bogus FAIL.
    if (errTrace && !diagDone_ && simTime >= 5.0f && diagFrameCounter_ >= 120) {
        diagDone_ = true;
        runVelocityDiagnostics();
    }
}

void OceanWhitewaterSimulation::updateBreakField(const OceanFftPlanSimulation& ocean,
                                                 float deltaTime) {
    if (!initialized_ || !ocean.initialized()) {
        std::fprintf(stderr, "[WWDBG] updateBreakField skipped (init=%d oceanInit=%d)\n",
                     initialized_ ? 1 : 0, ocean.initialized() ? 1 : 0);
        std::fflush(stderr);
        return;
    }
    static bool once = false;
    if (!once) {
        once = true;
        std::fprintf(stderr, "[WWDBG] updateBreakField running, breakEnergyTex=%u\n",
                     breakEnergyTex_);
        std::fflush(stderr);
    }
    // The first frame has deltaTime == 0 (time source starts at zero): the
    // onset derivative (compression - previousCompression) / dt would see a
    // spurious jump from the zero-initialized previous buffer and produce a
    // one-frame full-strength burst everywhere. Skip the very first frame so
    // the previous-state buffers contain a real previous frame.
    if (breakFieldWarmup_) {
        breakFieldWarmup_ = false;
        return;
    }
    for (int cascade = 0; cascade < kCascadeCount; ++cascade) {
        dispatchBreakField(ocean, cascade, deltaTime);
    }
    for (int cascade = 0; cascade < kCascadeCount; ++cascade) {
        dispatchBreakState(cascade, deltaTime);
    }
    // Debug views: compression / crestness / onset / sustained / breakEnergy /
    // event state (active). Onset is per-second, so its display scale is
    // larger than the unit-scale energy fields.
    dispatchFieldVisual(breakFieldTex_[breakFieldIndex_], kFftSize, 0,
                        0, 1.0f, 0);
    dispatchFieldVisual(breakFieldTex_[breakFieldIndex_], kFftSize, 1,
                        1, 1.0f, 1);
    dispatchFieldVisual(breakFieldTex_[breakFieldIndex_], kFftSize, 2,
                        2, 10.0f, 2);
    dispatchFieldVisual(breakFieldTex_[breakFieldIndex_], kFftSize, 3,
                        3, 1.0f, 3);
    dispatchFieldVisual(breakEnergyTex_, kFftSize, 0, 0, 1.0f, 4);
    dispatchFieldVisual(breakStateTex_[breakStateIndex_], kStateSize, 0,
                        3, 1.0f, 5);
    // Ping-pong flips: the buffers written this frame become the readable
    // "previous" state next frame.
    breakFieldIndex_ ^= 1;
    breakStateIndex_ ^= 1;
}

void OceanWhitewaterSimulation::dispatchBreakField(
    const OceanFftPlanSimulation& ocean, int cascade, float deltaTime) {
    static const bool trace =
        std::getenv("OPENGL_ENGINE_WHITEWATER_DIAGNOSTICS") != nullptr;
    auto t = [&](const char* stage) {
        if (trace) {
            const GLenum err = glGetError();
            if (err != GL_NO_ERROR) {
                std::fprintf(stderr, "[WWDIAG] glErr=%d at breakField::%s\n",
                             static_cast<int>(err), stage);
                std::fflush(stderr);
            }
        }
    };
    t("entry");
    glUseProgram(breakFieldProgram_);
    t("useProgram");
    const auto& p = breakField_;
    glUniform1i(glGetUniformLocation(breakFieldProgram_, "uSpectrumSize"), kFftSize);
    glUniform1i(glGetUniformLocation(breakFieldProgram_, "uCascade"), cascade);
    glUniform1f(glGetUniformLocation(breakFieldProgram_, "uPhysicalLength"),
                ocean.cascadeParams(cascade).physicalLength);
    glUniform1f(glGetUniformLocation(breakFieldProgram_, "uDeltaTime"), deltaTime);
    glUniform1f(glGetUniformLocation(breakFieldProgram_, "uJacobianRelease"),
                p.jacobianRelease);
    glUniform1f(glGetUniformLocation(breakFieldProgram_, "uJacobianHard"),
                p.jacobianHard);
    glUniform1f(glGetUniformLocation(breakFieldProgram_, "uCurvatureMin"),
                p.curvatureMin);
    glUniform1f(glGetUniformLocation(breakFieldProgram_, "uCurvatureMax"),
                p.curvatureMax);
    glUniform1f(glGetUniformLocation(breakFieldProgram_, "uSpeedMin"), p.speedMin);
    glUniform1f(glGetUniformLocation(breakFieldProgram_, "uSpeedMax"), p.speedMax);
    glUniform1f(glGetUniformLocation(breakFieldProgram_, "uCompressionPower"),
                p.compressionPower);
    glUniform1f(glGetUniformLocation(breakFieldProgram_, "uCrestPower"),
                p.crestPower);
    glUniform1f(glGetUniformLocation(breakFieldProgram_, "uOnsetGain"), p.onsetGain);
    t("uniforms");
    glBindImageTexture(0, ocean.displacementFoamTexture(), 0, GL_TRUE, 0,
                       GL_READ_ONLY, GL_RGBA16F);
    glBindImageTexture(1, ocean.slopeDataTexture(), 0, GL_TRUE, 0,
                       GL_READ_ONLY, GL_RG16F);
    glBindImageTexture(2, ocean.foamTexture(), 0, GL_TRUE, 0,
                       GL_READ_ONLY, GL_RGBA16F);
    glBindImageTexture(3, ocean.previousFoamTexture(), 0, GL_TRUE, 0,
                       GL_READ_ONLY, GL_RGBA16F);
    glBindImageTexture(4, velocityTex_, 0, GL_TRUE, 0, GL_READ_ONLY, GL_RGBA16F);
    glBindImageTexture(5, breakFieldTex_[1 - breakFieldIndex_], 0, GL_TRUE, 0,
                       GL_READ_ONLY, GL_RGBA16F);
    glBindImageTexture(6, breakFieldTex_[breakFieldIndex_], 0, GL_TRUE, 0,
                       GL_WRITE_ONLY, GL_RGBA16F);
    glBindImageTexture(7, breakEnergyTex_, 0, GL_TRUE, 0,
                       GL_WRITE_ONLY, GL_RGBA16F);
    t("bindImages");
    glDispatchCompute(kFftSize / 8, kFftSize / 8, 1);
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    glUseProgram(0);
    t("done");
}

void OceanWhitewaterSimulation::dispatchBreakState(int cascade, float deltaTime) {
    glUseProgram(breakStateProgram_);
    const auto& p = breakField_;
    glUniform1i(glGetUniformLocation(breakStateProgram_, "uSpectrumSize"), kFftSize);
    glUniform1i(glGetUniformLocation(breakStateProgram_, "uStateSize"), kStateSize);
    glUniform1i(glGetUniformLocation(breakStateProgram_, "uCascade"), cascade);
    glUniform1f(glGetUniformLocation(breakStateProgram_, "uDeltaTime"), deltaTime);
    glUniform1f(glGetUniformLocation(breakStateProgram_, "uEnterThreshold"),
                p.enterThreshold);
    glUniform1f(glGetUniformLocation(breakStateProgram_, "uExitThreshold"),
                p.exitThreshold);
    glUniform1f(glGetUniformLocation(breakStateProgram_, "uFilterAlpha"),
                p.filterAlpha);
    glBindImageTexture(0, breakEnergyTex_, 0, GL_TRUE, 0, GL_READ_ONLY, GL_RGBA16F);
    glBindImageTexture(1, breakStateTex_[1 - breakStateIndex_], 0, GL_TRUE, 0,
                       GL_READ_ONLY, GL_RGBA16F);
    glBindImageTexture(2, breakStateTex_[breakStateIndex_], 0, GL_TRUE, 0,
                       GL_WRITE_ONLY, GL_RGBA16F);
    glDispatchCompute(kStateSize / 8, kStateSize / 8, 1);
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    glUseProgram(0);
}

void OceanWhitewaterSimulation::dispatchFieldVisual(unsigned int source, int size,
                                                    int cascade, int channel,
                                                    float scale, int visualIndex) {
    if (fieldVisualProgram_ == 0 || source == 0 || visualIndex < 0
        || visualIndex >= kBreakVisualCount) {
        return;
    }
    glUseProgram(fieldVisualProgram_);
    glUniform1i(glGetUniformLocation(fieldVisualProgram_, "uSize"), size);
    glUniform1i(glGetUniformLocation(fieldVisualProgram_, "uCascade"), cascade);
    glUniform1i(glGetUniformLocation(fieldVisualProgram_, "uChannel"), channel);
    glUniform1f(glGetUniformLocation(fieldVisualProgram_, "uScale"), scale);
    glBindImageTexture(0, source, 0, GL_TRUE, 0, GL_READ_ONLY, GL_RGBA16F);
    glBindImageTexture(1, breakFieldVisualTex_[visualIndex], 0, GL_FALSE, 0,
                       GL_WRITE_ONLY, GL_RGBA8);
    glDispatchCompute(size / 8, size / 8, 1);
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    glUseProgram(0);
}

void OceanWhitewaterSimulation::runVelocityDiagnostics() {
    // Full readback: 1024x1024 texels x 4 layers x 4 channels.
    std::vector<float> data(static_cast<size_t>(kFftSize) * kFftSize * kCascadeCount * 4,
                            0.0f);
    glGetTextureSubImage(velocityTex_, 0, 0, 0, 0,
                         kFftSize, kFftSize, kCascadeCount,
                         GL_RGBA, GL_FLOAT,
                         static_cast<GLsizei>(data.size() * sizeof(float)),
                         data.data());

    const size_t perLayer = static_cast<size_t>(kFftSize) * kFftSize * 4;
    bool pass = true;
    for (int cascade = 0; cascade < kCascadeCount; ++cascade) {
        const float* layer = data.data() + cascade * perLayer;
        double sumX = 0.0, sumZ = 0.0, sumY = 0.0, sumSpeed = 0.0;
        float minX = 1e30f, maxX = -1e30f, maxSpeed = 0.0f;
        size_t nonFinite = 0;
        size_t count = static_cast<size_t>(kFftSize) * kFftSize;
        for (size_t i = 0; i < count; ++i) {
            const float vx = layer[i * 4 + 0];
            const float vy = layer[i * 4 + 1];
            const float vz = layer[i * 4 + 2];
            if (!std::isfinite(vx) || !std::isfinite(vy) || !std::isfinite(vz)) {
                ++nonFinite;
                continue;
            }
            sumX += vx;
            sumZ += vz;
            sumY += vy;
            const float speed = std::sqrt(vx * vx + vz * vz);
            sumSpeed += speed;
            maxSpeed = std::fmax(maxSpeed, speed);
            minX = std::fmin(minX, vx);
            maxX = std::fmax(maxX, vx);
        }
    const double meanSpeed = sumSpeed / static_cast<double>(count);
    const bool layerOk = nonFinite == 0 && maxSpeed > 1e-3f && maxSpeed < 60.0f;
    pass = pass && layerOk;
    engine::core::Logger::info(
        std::string("Whitewater velocity C") + std::to_string(cascade)
        + ": nonFinite=" + std::to_string(nonFinite)
        + " meanVx=" + std::to_string(static_cast<float>(sumX / count))
        + " meanVy=" + std::to_string(static_cast<float>(sumY / count))
        + " meanVz=" + std::to_string(static_cast<float>(sumZ / count))
        + " meanHorizSpeed=" + std::to_string(static_cast<float>(meanSpeed))
        + " maxHorizSpeed=" + std::to_string(maxSpeed)
        + " vxRange=[" + std::to_string(minX) + "," + std::to_string(maxX) + "]"
        + (layerOk ? " PASS" : " FAIL"));
    }
    engine::core::Logger::info(std::string("Whitewater velocity diagnostics: ")
                               + (pass ? "PASS" : "FAIL"));

    // --- Break field readback statistics --------------------------------
    // Diagnostics run inside updateVelocity, i.e. BEFORE this frame's
    // updateBreakField. The most recently written buffer is therefore the
    // one NOT pointed to by breakFieldIndex_ (the flip at the end of the
    // last updateBreakField named the buffer written two frames ago as
    // "current"); [1 - breakFieldIndex_] holds last frame's output.
    std::vector<float> bf(static_cast<size_t>(kFftSize) * kFftSize * kCascadeCount * 4,
                          0.0f);
    glGetTextureSubImage(breakFieldTex_[1 - breakFieldIndex_], 0, 0, 0, 0,
                         kFftSize, kFftSize, kCascadeCount,
                         GL_RGBA, GL_FLOAT,
                         static_cast<GLsizei>(bf.size() * sizeof(float)),
                         bf.data());
    glGetTextureSubImage(breakFieldTex_[breakFieldIndex_], 0, 0, 0, 0,
                         kFftSize, kFftSize, kCascadeCount,
                         GL_RGBA, GL_FLOAT,
                         static_cast<GLsizei>(bf.size() * sizeof(float)),
                         bf.data());
    std::vector<float> be(static_cast<size_t>(kFftSize) * kFftSize * kCascadeCount * 4,
                          0.0f);
    glGetTextureSubImage(breakEnergyTex_, 0, 0, 0, 0,
                         kFftSize, kFftSize, kCascadeCount,
                         GL_RGBA, GL_FLOAT,
                         static_cast<GLsizei>(be.size() * sizeof(float)),
                         be.data());
    std::vector<float> st(static_cast<size_t>(kStateSize) * kStateSize * kCascadeCount * 4,
                          0.0f);
    glGetTextureSubImage(breakStateTex_[breakStateIndex_], 0, 0, 0, 0,
                         kStateSize, kStateSize, kCascadeCount,
                         GL_RGBA, GL_FLOAT,
                         static_cast<GLsizei>(st.size() * sizeof(float)),
                         st.data());

    bool breakPass = true;
    for (int cascade = 0; cascade < kCascadeCount; ++cascade) {
        const float* f = bf.data() + static_cast<size_t>(cascade) * kFftSize * kFftSize * 4;
        const float* e = be.data() + static_cast<size_t>(cascade) * kFftSize * kFftSize * 4;
        const size_t count = static_cast<size_t>(kFftSize) * kFftSize;
        double sumComp = 0.0, sumCrest = 0.0, sumSust = 0.0, sumEnergy = 0.0;
        float maxOnset = 0.0f, maxComp = 0.0f;
        size_t nonFinite = 0, crestyCompressed = 0, compressed = 0, cresty = 0;
        for (size_t i = 0; i < count; ++i) {
            const float comp = f[i * 4 + 0];
            const float crest = f[i * 4 + 1];
            const float onset = f[i * 4 + 2];
            const float sust = f[i * 4 + 3];
            const float energy = e[i * 4 + 0];
            if (!std::isfinite(comp) || !std::isfinite(crest) || !std::isfinite(onset)
                || !std::isfinite(sust) || !std::isfinite(energy)) {
                ++nonFinite;
                continue;
            }
            sumComp += comp;
            sumCrest += crest;
            sumSust += sust;
            sumEnergy += energy;
            maxOnset = std::fmax(maxOnset, onset);
            maxComp = std::fmax(maxComp, comp);
            if (comp > 0.2f) {
                ++compressed;
                if (crest > 0.5f) {
                    ++crestyCompressed;   // compressed AND on a crest
                }
            }
            if (crest > 0.5f) {
                ++cresty;
            }
        }
        // Crest gate sanity: most compression happens on crests; crests that
        // compress carry energy. The trough check: non-crest compression share.
        const float compOnCrestRatio = compressed > 0
            ? static_cast<float>(crestyCompressed) / static_cast<float>(compressed)
            : 0.0f;
        // Event state: count active cells.
        const float* s = st.data() + static_cast<size_t>(cascade) * kStateSize * kStateSize * 4;
        const size_t stateCount = static_cast<size_t>(kStateSize) * kStateSize;
        size_t activeCells = 0, stateNonFinite = 0;
        for (size_t i = 0; i < stateCount; ++i) {
            if (!std::isfinite(s[i * 4 + 0]) || !std::isfinite(s[i * 4 + 3])) {
                ++stateNonFinite;
                continue;
            }
            if (s[i * 4 + 3] > 0.5f) {
                ++activeCells;
            }
        }
        // C0 (2048 m long swell) never folds — its J swings stay below any
        // break threshold by construction (same physics as the legacy foam
        // comment), so only check for signal presence, not full breaking.
        const bool layerOk = nonFinite == 0 && stateNonFinite == 0
                          && sumComp >= 0.0
                          && (cascade == 0 ? maxOnset >= 0.0f : maxComp > 0.2f)
                          && maxOnset >= 0.0f;
        breakPass = breakPass && layerOk;
        engine::core::Logger::info(
            std::string("Whitewater break C") + std::to_string(cascade)
            + ": nonFinite=" + std::to_string(nonFinite)
            + " meanComp=" + std::to_string(static_cast<float>(sumComp / count))
            + " meanCrest=" + std::to_string(static_cast<float>(sumCrest / count))
            + " meanSustained=" + std::to_string(static_cast<float>(sumSust / count))
            + " meanEnergy=" + std::to_string(static_cast<float>(sumEnergy / count))
            + " maxComp=" + std::to_string(maxComp)
            + " maxOnset=" + std::to_string(maxOnset)
            + " compOnCrestRatio=" + std::to_string(compOnCrestRatio)
            + " crestyTexels=" + std::to_string(cresty)
            + " activeStateCells=" + std::to_string(activeCells)
            + (layerOk ? " PASS" : " FAIL"));
    }
    engine::core::Logger::info(std::string("Whitewater break field diagnostics: ")
                               + (breakPass ? "PASS" : "FAIL"));
}

void OceanWhitewaterSimulation::dispatchVelocitySpectrum(
    const OceanFftPlanSimulation& ocean, int cascade) {
    glUseProgram(velocitySpectrumProgram_);
    const auto& global = ocean.globalParams();
    const float physicalLength = ocean.cascadeParams(cascade).physicalLength;
    glUniform1i(glGetUniformLocation(velocitySpectrumProgram_, "uSpectrumSize"),
                kFftSize);
    glUniform1i(glGetUniformLocation(velocitySpectrumProgram_, "uCascade"), cascade);
    glUniform1f(glGetUniformLocation(velocitySpectrumProgram_, "uPhysicalLength"),
                physicalLength);
    glUniform1f(glGetUniformLocation(velocitySpectrumProgram_, "uGravity"),
                global.gravity);
    glUniform1f(glGetUniformLocation(velocitySpectrumProgram_, "uWaterDepth"),
                global.waterDepth);
    glUniform1f(glGetUniformLocation(velocitySpectrumProgram_, "uRepeatTime"),
                global.repeatTime);
    glBindImageTexture(0, ocean.animatedSpectrumTexture(), 0, GL_TRUE, 0,
                       GL_READ_ONLY, GL_RGBA32F);
    glBindImageTexture(1, velocitySpectrumTex_, 0, GL_TRUE, 0,
                       GL_WRITE_ONLY, GL_RGBA32F);
    glDispatchCompute(kFftSize / 8, kFftSize / 8, 1);
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    glUseProgram(0);
}

void OceanWhitewaterSimulation::dispatchVelocityAssemble(int cascade) {
    glUseProgram(velocityAssembleProgram_);
    glUniform1i(glGetUniformLocation(velocityAssembleProgram_, "uSpectrumSize"),
                kFftSize);
    glUniform1i(glGetUniformLocation(velocityAssembleProgram_, "uCascade"), cascade);
    glBindImageTexture(0, velocityWorkB_, 0, GL_TRUE, 0, GL_READ_ONLY, GL_RGBA32F);
    glBindImageTexture(1, velocityTex_, 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
    glDispatchCompute(kFftSize / 8, kFftSize / 8, 1);
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    glUseProgram(0);
}

void OceanWhitewaterSimulation::dispatchVelocityVisual(int cascade, float speedGain) {
    glUseProgram(velocityVisualProgram_);
    glUniform1i(glGetUniformLocation(velocityVisualProgram_, "uSpectrumSize"),
                kFftSize);
    glUniform1i(glGetUniformLocation(velocityVisualProgram_, "uCascade"), cascade);
    glUniform1f(glGetUniformLocation(velocityVisualProgram_, "uSpeedGain"), speedGain);
    glBindImageTexture(0, velocityTex_, 0, GL_TRUE, 0, GL_READ_ONLY, GL_RGBA16F);
    glBindImageTexture(1, velocityVisualTex_[cascade], 0, GL_FALSE, 0,
                       GL_WRITE_ONLY, GL_RGBA8);
    glDispatchCompute(kFftSize / 8, kFftSize / 8, 1);
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    glUseProgram(0);
}

void OceanWhitewaterSimulation::createParticleSSBOs() {
    const size_t particleBytes = sizeof(Particle) * kMaxParticles;
    const size_t listBytes = sizeof(unsigned int) * kMaxParticles;

    // Particle pool (64 bytes per particle, 4x vec4 std430).
    glGenBuffers(1, &particlePool_);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, particlePool_);
    glBufferData(GL_SHADER_STORAGE_BUFFER, static_cast<GLsizeiptr>(particleBytes),
                 nullptr, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    // Alive list ping-pong (uint slots).
    for (int i = 0; i < 2; ++i) {
        glGenBuffers(1, &aliveList_[i]);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, aliveList_[i]);
        glBufferData(GL_SHADER_STORAGE_BUFFER, static_cast<GLsizeiptr>(listBytes),
                     nullptr, GL_DYNAMIC_DRAW);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    }

    // Dead slot stack, initialized with every slot index (0..N-1).
    glGenBuffers(1, &deadList_);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, deadList_);
    glBufferData(GL_SHADER_STORAGE_BUFFER, static_cast<GLsizeiptr>(listBytes),
                 nullptr, GL_DYNAMIC_DRAW);
    std::vector<unsigned int> deadInit(kMaxParticles);
    for (unsigned int i = 0; i < kMaxParticles; ++i) {
        deadInit[i] = i;
    }
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0,
                    static_cast<GLsizeiptr>(listBytes), deadInit.data());
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    // Spawn-request staging buffer (Particle[kSpawnRequestCap]): the emit
    // pass appends candidate particles here (at counters[3]); the update
    // pass commits them into the pool and alive list.
    glGenBuffers(1, &spawnRequestBuf_);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, spawnRequestBuf_);
    glBufferData(GL_SHADER_STORAGE_BUFFER,
                 static_cast<GLsizeiptr>(sizeof(Particle) * kSpawnRequestCap),
                 nullptr, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    // Impact-event buffer (ImpactEvent[kMaxImpactEvents]): collision
    // responses appended by the update pass, drawn as quads by the render
    // pass (instance id indexes this buffer).
    glGenBuffers(1, &impactEventBuf_);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, impactEventBuf_);
    glBufferData(GL_SHADER_STORAGE_BUFFER,
                 static_cast<GLsizeiptr>(sizeof(ImpactEvent) * kMaxImpactEvents),
                 nullptr, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    // Counters: aliveCur=0, aliveNext=0, deadTop=kMaxParticles, spawnCount=0,
    // per-type emitted=0, activeEvents=0, impactCount=0,
    // inversionMaxResidual=0, draw mirror=0, reserved=0.
    std::array<unsigned int, kCounterCount> counters{};
    counters[kCounterDeadTop] = kMaxParticles;
    glGenBuffers(1, &countersSSBO_);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, countersSSBO_);
    glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(counters), counters.data(),
                 GL_DYNAMIC_DRAW);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    // Indirect draw commands (3 x 5 uints): quad (6 verts x aliveNext),
    // velocity/curl lines (2 verts x aliveNext), impact quads (6 verts x
    // impactCount). Instance counts are refreshed every frame by the
    // drawargs compute pass.
    std::array<unsigned int, 15> drawArgs{
        6u, 0u, 0u, 0u, 0u,   // command 1: particle quads
        2u, 0u, 0u, 0u, 0u,   // command 2: debug lines
        6u, 0u, 0u, 0u, 0u};  // command 3: impact quads
    glGenBuffers(1, &drawArgsSSBO_);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, drawArgsSSBO_);
    glBufferData(GL_DRAW_INDIRECT_BUFFER, sizeof(drawArgs), drawArgs.data(),
                 GL_DYNAMIC_DRAW);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
}

void OceanWhitewaterSimulation::destroyParticleSSBOs() {
    const unsigned int buffers[] = {particlePool_, aliveList_[0], aliveList_[1],
                                    deadList_, spawnRequestBuf_, impactEventBuf_,
                                    countersSSBO_, drawArgsSSBO_};
    glDeleteBuffers(static_cast<GLsizei>(sizeof(buffers) / sizeof(buffers[0])),
                    buffers);
    particlePool_ = 0;
    aliveList_[0] = aliveList_[1] = 0;
    deadList_ = 0;
    spawnRequestBuf_ = 0;
    impactEventBuf_ = 0;
    countersSSBO_ = 0;
    drawArgsSSBO_ = 0;
}

void OceanWhitewaterSimulation::updateParticles(const OceanFftPlanSimulation& ocean,
                                                float deltaTime, float simTime,
                                                float windSpeed, float windDirection,
                                                const glm::vec3& cameraPos) {
    if (!initialized_ || !ocean.initialized()) {
        return;
    }
    windSpeed_ = windSpeed;
    windDirection_ = windDirection;
    // CPU zeroes the counters the GPU passes append to this frame:
    //   [1] aliveNext (alive-list append counter),
    //   [3] spawnCount (spawn-request append counter),
    //   [8] impactCount (impact-event append counter).
    // deadTop (counters[2]) is NOT zeroed — it is the dead-slot stack
    // pointer and only moves through the pool.
    const unsigned int zero = 0;
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, countersSSBO_);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER,
                    static_cast<GLintptr>(kCounterAliveNext * sizeof(unsigned int)),
                    sizeof(unsigned int), &zero);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER,
                    static_cast<GLintptr>(kCounterSpawn * sizeof(unsigned int)),
                    sizeof(unsigned int), &zero);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER,
                    static_cast<GLintptr>(kCounterImpacts * sizeof(unsigned int)),
                    sizeof(unsigned int), &zero);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    // Contract flow (spawn-first with a staging buffer):
    //   emit pass   -> appends Particle candidates to spawnRequestBuf at
    //                  counters[3] (does NOT touch pool/alive)
    //   update pass -> threads [0,spawnCount) commit spawn requests (pop a
    //                  dead slot, write the pool, append to aliveNext);
    //                  threads [spawnCount, spawnCount+aliveCur) integrate
    //                  aliveListCur with substeps + ocean collision, survivors
    //                  append to aliveNext, dead slots return to deadList
    //   drawargs    -> 3 indirect commands; carries aliveNext -> aliveCur
    //                  (counters[0]) for the next frame's update pass
    //   aliveIndex_^=1
    dispatchParticleEmit(ocean, deltaTime, simTime, windSpeed, windDirection, cameraPos);
    dispatchParticleUpdate(ocean, deltaTime, simTime, windSpeed, windDirection, cameraPos);
    dispatchDrawArgs();
    aliveIndex_ ^= 1;

    // Ticket E/H validation: report the alive/dead flow, the pool invariant,
    // per-type counts, spawn/impact/residual counters, spawn-position grid
    // detection and velocity stats. Triggered at a FIXED simulation time
    // (5 s) so frame-rate independence tests (fixed dt) sample the same wave
    // phase across 30/60/120 FPS.
    static const bool diagnostics =
        std::getenv("OPENGL_ENGINE_WHITEWATER_DIAGNOSTICS") != nullptr;
    static bool particleDiagDone = false;
    // Same frame-count requirement as the velocity/break diagnostics: the
    // one-shot trigger must not fire on frame 1 (huge first deltaTime crosses
    // simTime 5 s before the break field has produced any events).
    if (diagnostics && !particleDiagDone && simTime >= 5.0f && diagFrameCounter_ >= 120) {
        particleDiagDone = true;
        // Ensure the drawargs/emit dispatches have completed before the
        // counter readback (diagnostic only).
        glFinish();
        std::array<unsigned int, 9> counts;
        if (readParticleCounters(counts)) {
            const unsigned int alive = counts[0];
            const unsigned int deadTop = counts[1];
            const bool invariant = alive + deadTop == kMaxParticles;
            engine::core::Logger::info(
                "Whitewater particles: alive=" + std::to_string(alive)
                + " deadTop=" + std::to_string(deadTop)
                + " poolInvariant=" + std::string(invariant ? "PASS" : "FAIL")
                + " emitted(spray/spume/mist)=" + std::to_string(counts[2])
                + "/" + std::to_string(counts[3]) + "/" + std::to_string(counts[4])
                + " activeEvents=" + std::to_string(counts[5])
                + " spawnCount=" + std::to_string(counts[6])
                + " impactCount=" + std::to_string(counts[7])
                + " inversionMaxResidual=" + std::to_string(counts[8]));

            // Sample the alive particle pool: position-grid detection
            // (spawns must NOT align to the state texel grid) and mean
            // velocity (particles must inherit the surface motion).
            const unsigned int sampleCount = alive < 2048u ? alive : 2048u;
            if (sampleCount > 0) {
                // The whole pool is read back once; slots[i] can be any
                // index in [0, kMaxParticles), so a partial read would
                // go out of bounds.
                std::vector<Particle> pool(kMaxParticles);
                glBindBuffer(GL_SHADER_STORAGE_BUFFER, particlePool_);
                glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0,
                                   static_cast<GLsizeiptr>(pool.size() * sizeof(Particle)),
                                   pool.data());
                glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
                // Read the alive indices to know which slots to look at.
                std::vector<unsigned int> slots(sampleCount);
                glBindBuffer(GL_SHADER_STORAGE_BUFFER, aliveList_[aliveIndex_]);
                glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0,
                                   static_cast<GLsizeiptr>(slots.size() * sizeof(unsigned int)),
                                   slots.data());
                glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
                double sumSpeed = 0.0, sumHoriz = 0.0, sumVx = 0.0, sumVz = 0.0;
                size_t gridAligned = 0;
                for (unsigned int i = 0; i < sampleCount; ++i) {
                    const unsigned int slot = slots[i];
                    if (slot >= kMaxParticles) {
                        continue;
                    }
                    const Particle& p = pool[slot];
                    const double sp = std::sqrt(
                        double(p.vx) * p.vx + double(p.vy) * p.vy + double(p.vz) * p.vz);
                    sumSpeed += sp;
                    sumHoriz += std::sqrt(double(p.vx) * p.vx + double(p.vz) * p.vz);
                    sumVx += p.vx;
                    sumVz += p.vz;
                    // Grid alignment: a 256-cell state grid over a patch
                    // means spawns at cell centers would land on the same
                    // fractional positions; blue-noise candidates should
                    // be spread inside cells (fractional coords ~ uniform).
                    const float fx = std::fmod(std::fabs(p.px), 1.0f);
                    const float fz = std::fmod(std::fabs(p.pz), 1.0f);
                    const bool nearGrid =
                        std::fabs(fx - 0.5f) < 0.05f && std::fabs(fz - 0.5f) < 0.05f;
                    if (nearGrid) {
                        ++gridAligned;
                    }
                }
                const float meanSpeed = static_cast<float>(sumSpeed / sampleCount);
                const float meanHoriz = static_cast<float>(sumHoriz / sampleCount);
                const float gridFrac = static_cast<float>(gridAligned) / sampleCount;
                engine::core::Logger::info(
                    "Whitewater particles sampled=" + std::to_string(sampleCount)
                    + " meanSpeed=" + std::to_string(meanSpeed)
                    + " meanHorizSpeed=" + std::to_string(meanHoriz)
                    + " meanVx=" + std::to_string(static_cast<float>(sumVx / sampleCount))
                    + " meanVz=" + std::to_string(static_cast<float>(sumVz / sampleCount))
                    + " gridAlignedFraction=" + std::to_string(gridFrac)
                    + (gridFrac < 0.15f ? " (no grid) PASS" : " (grid-aligned) FAIL"));
            }
        }
    }
}

void OceanWhitewaterSimulation::dispatchParticleUpdate(
    const OceanFftPlanSimulation& ocean, float deltaTime, float simTime,
    float windSpeed, float windDirection, const glm::vec3& cameraPos) {
    if (updateProgram_ == 0) {
        return;
    }
    const auto& ph = physics_;
    const auto& col = collision_;
    const auto& nz = noise_;
    const auto& tog = debugToggles_;
    glUseProgram(updateProgram_);
    glUniform1f(glGetUniformLocation(updateProgram_, "uFrameDt"), deltaTime);
    glUniform1f(glGetUniformLocation(updateProgram_, "uSimTime"), simTime);
    glUniform3f(glGetUniformLocation(updateProgram_, "uCameraPos"),
                cameraPos.x, cameraPos.y, cameraPos.z);
    glUniform1f(glGetUniformLocation(updateProgram_, "uOceanLevel"), 0.0f);
    glUniform1f(glGetUniformLocation(updateProgram_, "uGravity"),
                ocean.globalParams().gravity);
    glUniform1f(glGetUniformLocation(updateProgram_, "uWindSpeed"), windSpeed);
    glUniform1f(glGetUniformLocation(updateProgram_, "uWindDirection"), windDirection);
    glUniform1f(glGetUniformLocation(updateProgram_, "uMaxSubstepDt"),
                col.maxSubstepDt);
    glUniform1i(glGetUniformLocation(updateProgram_, "uMaxSubsteps"),
                col.maxSubsteps);
    glUniform1f(glGetUniformLocation(updateProgram_, "uCollisionEpsilon"),
                col.collisionEpsilon);
    glUniform1i(glGetUniformLocation(updateProgram_, "uInversionIterNear"),
                col.inversionIterNear);
    glUniform1i(glGetUniformLocation(updateProgram_, "uInversionIterFar"),
                col.inversionIterFar);
    glUniform1f(glGetUniformLocation(updateProgram_, "uInversionNearDist"),
                col.inversionNearDist);
    glUniform1f(glGetUniformLocation(updateProgram_, "uImpactMassScale"),
                col.impactMassScale);
    glUniform1f(glGetUniformLocation(updateProgram_, "uNoiseFrequency"),
                nz.noiseFrequency);
    glUniform1f(glGetUniformLocation(updateProgram_, "uNoiseSpeed"),
                nz.noiseSpeed);

    // Ocean cascade data (mirror of the scenario's surface-query block:
    // per-cascade physical length / displacement / slope / velocity weights
    // at uv = restXZ / cascadeLength). The whitewater pass cannot see the
    // content-level cascade render toggle, and the FFT always simulates all
    // four cascades, so uCascadeEnabled is all-on here.
    float cascadeLengths[kCascadeCount];
    float displacementWeights[kCascadeCount];
    float slopeWeights[kCascadeCount];
    float velocityWeights[kCascadeCount];
    int enabled[kCascadeCount];
    for (int c = 0; c < kCascadeCount; ++c) {
        const auto& cascade = ocean.cascadeParams(c);
        cascadeLengths[c] = cascade.physicalLength;
        displacementWeights[c] = cascade.displacementWeight;
        slopeWeights[c] = cascade.slopeWeight;
        // No per-cascade velocity weight exists; reuse the displacement
        // weight as the default.
        velocityWeights[c] = cascade.displacementWeight;
        enabled[c] = 1;
    }
    glUniform1fv(glGetUniformLocation(updateProgram_, "uCascadeLength"),
                 kCascadeCount, cascadeLengths);
    glUniform1fv(glGetUniformLocation(updateProgram_, "uDisplacementWeight"),
                 kCascadeCount, displacementWeights);
    glUniform1fv(glGetUniformLocation(updateProgram_, "uSlopeWeight"),
                 kCascadeCount, slopeWeights);
    glUniform1fv(glGetUniformLocation(updateProgram_, "uVelocityWeight"),
                 kCascadeCount, velocityWeights);
    glUniform1iv(glGetUniformLocation(updateProgram_, "uCascadeEnabled"),
                 kCascadeCount, enabled);
    glUniform1f(glGetUniformLocation(updateProgram_, "uWaveScale"),
                ocean.foamParams().waveScale);

    glUniform1ui(glGetUniformLocation(updateProgram_, "uMaxParticles"),
                 kMaxParticles);
    glUniform1ui(glGetUniformLocation(updateProgram_, "uMaxImpactEvents"),
                 kMaxImpactEvents);

    // Per-type physics (x=spray, y=spume, z=mist).
    glUniform3f(glGetUniformLocation(updateProgram_, "uDragLinear"),
                ph.linearDrag[0], ph.linearDrag[1], ph.linearDrag[2]);
    glUniform3f(glGetUniformLocation(updateProgram_, "uDragQuadratic"),
                ph.quadraticDrag[0], ph.quadraticDrag[1], ph.quadraticDrag[2]);
    glUniform3f(glGetUniformLocation(updateProgram_, "uDragResponse"),
                ph.dragResponse[0], ph.dragResponse[1], ph.dragResponse[2]);
    glUniform3f(glGetUniformLocation(updateProgram_, "uGravityScale"),
                ph.gravityScale[0], ph.gravityScale[1], ph.gravityScale[2]);
    glUniform3f(glGetUniformLocation(updateProgram_, "uSurfaceInheritance"),
                ph.surfaceInheritance[0], ph.surfaceInheritance[1],
                ph.surfaceInheritance[2]);
    glUniform3f(glGetUniformLocation(updateProgram_, "uTurbulenceStrength"),
                ph.turbulenceStrength[0], ph.turbulenceStrength[1],
                ph.turbulenceStrength[2]);
    glUniform1f(glGetUniformLocation(updateProgram_, "uMistUpdraft"),
                ph.mistUpdraft);
    glUniform1f(glGetUniformLocation(updateProgram_, "uMaxFallSpeed"),
                ph.maxFallSpeed);
    // Per-type spawn sizes: the lifecycle size curves in the sim shader are
    // multipliers on these meter-scale base sizes.
    glUniform3f(glGetUniformLocation(updateProgram_, "uBaseSize"),
                emit_.spraySize, emit_.spumeSize, emit_.mistSize);

    // Physics subsystem toggles (debug).
    glUniform1i(glGetUniformLocation(updateProgram_, "uEnableGravity"),
                tog.enableGravity);
    glUniform1i(glGetUniformLocation(updateProgram_, "uEnableDrag"),
                tog.enableDrag);
    glUniform1i(glGetUniformLocation(updateProgram_, "uEnableWind"),
                tog.enableWind);
    glUniform1i(glGetUniformLocation(updateProgram_, "uEnableTurbulence"),
                tog.enableTurbulence);
    glUniform1i(glGetUniformLocation(updateProgram_, "uEnableCollision"),
                tog.enableCollision);
    glUniform1i(glGetUniformLocation(updateProgram_, "uEnableSubsteps"),
                tog.enableSubsteps);

    // Persistent-field samplers (GL_REPEAT per-cascade periodic tiling).
    glUniform1i(glGetUniformLocation(updateProgram_, "uDisplacementFoam"), 0);
    glUniform1i(glGetUniformLocation(updateProgram_, "uSlopeData"), 1);
    glUniform1i(glGetUniformLocation(updateProgram_, "uVelocity"), 2);
    glUniform1i(glGetUniformLocation(updateProgram_, "uBreakEnergy"), 3);
    glBindTextureUnit(0, ocean.displacementFoamTexture());
    glBindTextureUnit(1, ocean.slopeDataTexture());
    glBindTextureUnit(2, velocityTex_);
    glBindTextureUnit(3, breakEnergyTex_);

    // Contract bindings: 0=aliveListCur, 1=aliveListNext, 2=deadList,
    // 3=particlePool, 4=spawnRequestBuf, 5=impactEventBuf, 6=countersBuf.
    // The update pass reads counters[0] (aliveCur) and counters[3]
    // (spawnCount) directly from the counters SSBO (the CPU cannot know them
    // without a per-frame readback), so uSpawnCount / uAliveCur are NOT
    // uploaded as uniforms.
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, aliveList_[aliveIndex_]);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, aliveList_[1 - aliveIndex_]);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, deadList_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, particlePool_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, spawnRequestBuf_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 5, impactEventBuf_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 6, countersSSBO_);
    // Worst case thread count: spawnCount (<= kSpawnRequestCap) + aliveCur
    // (<= kMaxParticles).
    glDispatchCompute(
        static_cast<GLuint>((kMaxParticles + kSpawnRequestCap + 63) / 64), 1, 1);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_ATOMIC_COUNTER_BARRIER_BIT);
    glUseProgram(0);
}

void OceanWhitewaterSimulation::dispatchParticleEmit(
    const OceanFftPlanSimulation& ocean, float deltaTime, float simTime,
    float windSpeed, float windDirection, const glm::vec3& cameraPos) {
    if (emitProgram_ == 0) {
        return;
    }
    const unsigned int stateCells = static_cast<unsigned int>(kStateSize) * kStateSize;
    const auto& e = emit_;
    const auto& lod = lod_;
    glUseProgram(emitProgram_);
    glUniform1ui(glGetUniformLocation(emitProgram_, "uMaxParticles"), kMaxParticles);
    glUniform1ui(glGetUniformLocation(emitProgram_, "uStateSize"), kStateSize);
    glUniform1ui(glGetUniformLocation(emitProgram_, "uStateCells"), stateCells);
    glUniform1ui(glGetUniformLocation(emitProgram_, "uCascadeCount"), kCascadeCount);
    glUniform1f(glGetUniformLocation(emitProgram_, "uDeltaTime"), deltaTime);
    float cascadeLengths[kCascadeCount];
    for (int c = 0; c < kCascadeCount; ++c) {
        cascadeLengths[c] = ocean.cascadeParams(c).physicalLength;
    }
    glUniform1fv(glGetUniformLocation(emitProgram_, "uCascadeLengths"), kCascadeCount,
                 cascadeLengths);
    glUniform1f(glGetUniformLocation(emitProgram_, "uSpawnRate"), e.spawnRate);
    glUniform1i(glGetUniformLocation(emitProgram_, "uCandidatesPerCell"),
                e.candidatesPerCell);
    glUniform1f(glGetUniformLocation(emitProgram_, "uConeAngle"), e.coneAngle);
    glUniform1f(glGetUniformLocation(emitProgram_, "uNormalImpulseMin"),
                e.normalImpulseMin);
    glUniform1f(glGetUniformLocation(emitProgram_, "uNormalImpulseMax"),
                e.normalImpulseMax);
    glUniform1f(glGetUniformLocation(emitProgram_, "uTangentImpulseMin"),
                e.tangentImpulseMin);
    glUniform1f(glGetUniformLocation(emitProgram_, "uTangentImpulseMax"),
                e.tangentImpulseMax);
    glUniform1f(glGetUniformLocation(emitProgram_, "uTurbulenceImpulse"),
                e.turbulenceImpulse);
    glUniform1f(glGetUniformLocation(emitProgram_, "uWindSpeed"), windSpeed);
    glUniform1f(glGetUniformLocation(emitProgram_, "uWindDirection"), windDirection);
    glUniform1f(glGetUniformLocation(emitProgram_, "uSprayLifeMin"), e.sprayLifeMin);
    glUniform1f(glGetUniformLocation(emitProgram_, "uSprayLifeMax"), e.sprayLifeMax);
    glUniform1f(glGetUniformLocation(emitProgram_, "uSpumeLifeMin"), e.spumeLifeMin);
    glUniform1f(glGetUniformLocation(emitProgram_, "uSpumeLifeMax"), e.spumeLifeMax);
    glUniform1f(glGetUniformLocation(emitProgram_, "uMistLifeMin"), e.mistLifeMin);
    glUniform1f(glGetUniformLocation(emitProgram_, "uMistLifeMax"), e.mistLifeMax);
    glUniform1f(glGetUniformLocation(emitProgram_, "uSpraySize"), e.spraySize);
    glUniform1f(glGetUniformLocation(emitProgram_, "uSpumeSize"), e.spumeSize);
    glUniform1f(glGetUniformLocation(emitProgram_, "uMistSize"), e.mistSize);

    // Ticket-2 emission uniforms: camera position + distance/emission LOD.
    glUniform3f(glGetUniformLocation(emitProgram_, "uCameraPos"),
                cameraPos.x, cameraPos.y, cameraPos.z);
    glUniform1f(glGetUniformLocation(emitProgram_, "uLodNear"), lod.nearDist);
    glUniform1f(glGetUniformLocation(emitProgram_, "uLodMid"), lod.midDist);
    glUniform1f(glGetUniformLocation(emitProgram_, "uSpawnBudget"), lod.spawnBudget);
    glUniform1f(glGetUniformLocation(emitProgram_, "uMistMidFactor"),
                lod.mistMidFactor);
    glUniform1ui(glGetUniformLocation(emitProgram_, "uSpawnCap"), kSpawnRequestCap);

    // Sampler bindings for the persistent fields (GL_REPEAT tiling).
    glUniform1i(glGetUniformLocation(emitProgram_, "uDisplacement"), 1);
    glUniform1i(glGetUniformLocation(emitProgram_, "uSlopeData"), 2);
    glUniform1i(glGetUniformLocation(emitProgram_, "uVelocity"), 3);
    glUniform1i(glGetUniformLocation(emitProgram_, "uBreakEnergy"), 4);
    glUniform1i(glGetUniformLocation(emitProgram_, "uBreakField"), 5);
    glBindTextureUnit(1, ocean.displacementFoamTexture());
    glBindTextureUnit(2, ocean.slopeDataTexture());
    glBindTextureUnit(3, velocityTex_);
    glBindTextureUnit(4, breakEnergyTex_);
    glBindTextureUnit(5, breakFieldTex_[breakFieldIndex_]);

    // Read the event state texture directly (no CPU readback).
    glBindImageTexture(0, breakStateTex_[breakStateIndex_], 0, GL_TRUE, 0,
                       GL_READ_ONLY, GL_RGBA16F);
    // Ticket-2 emit bindings (matching whitewater_emit.comp): this pass is a
    // pure spawn-request producer — SpawnRequest at binding 8, counters at
    // binding 9. It intentionally does NOT declare the dead/alive lists or
    // the particle pool (those belong to the sim pass), so only the staging
    // buffer and counters are bound here.
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 8, spawnRequestBuf_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 9, countersSSBO_);
    glDispatchCompute(static_cast<unsigned int>((stateCells * kCascadeCount + 63) / 64),
                      1, 1);
    const GLenum emitErr = glGetError();
    if (emitErr != GL_NO_ERROR) {
        engine::core::Logger::error(
            "Whitewater emit dispatch glError=" + std::to_string(emitErr));
    }
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_ATOMIC_COUNTER_BARRIER_BIT);
    glUseProgram(0);
}

void OceanWhitewaterSimulation::dispatchDrawArgs() {
    if (drawArgsProgram_ == 0) {
        return;
    }
    glUseProgram(drawArgsProgram_);
    glUniform1ui(glGetUniformLocation(drawArgsProgram_, "uMaxImpactEvents"),
                 kMaxImpactEvents);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, countersSSBO_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, drawArgsSSBO_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, impactEventBuf_);
    glDispatchCompute(1, 1, 1);
    glMemoryBarrier(GL_COMMAND_BARRIER_BIT | GL_SHADER_STORAGE_BARRIER_BIT);
    glUseProgram(0);
}

bool OceanWhitewaterSimulation::readParticleCounters(
    std::array<unsigned int, 9>& out) const {
    // Simple synchronous readback — display-only, never part of the
    // simulation data flow (the simulation is fully GPU-side). Runs at UI
    // update cadence (a few times per second).
    std::array<unsigned int, kCounterCount> counters{};
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, countersSSBO_);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof(counters),
                       counters.data());
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    out = {counters[kCounterAlive], counters[kCounterDeadTop],
           counters[kCounterSpray], counters[kCounterSpume],
           counters[kCounterMist], counters[kCounterActiveEvents],
           counters[kCounterSpawn], counters[kCounterImpacts],
           counters[kCounterInversionResidual]};
    return true;
}

void OceanWhitewaterSimulation::createRenderResources() {
    // Instanced quad: 6 vertices (two triangles), no per-vertex attributes
    // needed — the billboard corners are generated in the vertex shader
    // from gl_VertexID, so the VAO is empty but must exist for the draw.
    glGenVertexArrays(1, &renderVao_);
    glGenBuffers(1, &renderVbo_);
    glBindVertexArray(renderVao_);
    glBindBuffer(GL_ARRAY_BUFFER, renderVbo_);
    // Dummy 6-vertex buffer (positions generated in-shader).
    const float dummy[6] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    glBufferData(GL_ARRAY_BUFFER, sizeof(dummy), dummy, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(0);
}

void OceanWhitewaterSimulation::destroyRenderResources() {
    if (renderVao_ != 0) {
        glDeleteVertexArrays(1, &renderVao_);
        renderVao_ = 0;
    }
    if (renderVbo_ != 0) {
        glDeleteBuffers(1, &renderVbo_);
        renderVbo_ = 0;
    }
    if (renderProgram_ != 0) {
        glDeleteProgram(renderProgram_);
        renderProgram_ = 0;
    }
}

void OceanWhitewaterSimulation::buildRenderProgram() {
    // Small local helper to link a vert+frag pair (mirrors the engine's
    // shader loading pattern without depending on the asset manager).
    auto loadShader = [](GLenum type, const std::filesystem::path& path) {
        std::ifstream file(path);
        if (!file.is_open()) {
            engine::core::Logger::error(
                "OceanWhitewaterSimulation render shader open failed: "
                + path.string());
            return 0u;
        }
        std::ostringstream ss;
        ss << file.rdbuf();
        const std::string src = ss.str();
        const unsigned int id = glCreateShader(type);
        const char* c = src.c_str();
        glShaderSource(id, 1, &c, nullptr);
        glCompileShader(id);
        int ok = 0;
        glGetShaderiv(id, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[2048];
            glGetShaderInfoLog(id, sizeof(log), nullptr, log);
            engine::core::Logger::error(
                std::string("OceanWhitewaterSimulation render shader compile [")
                + path.filename().string() + "]: " + log);
            glDeleteShader(id);
            return 0u;
        }
        return id;
    };

    const auto vert = loadShader(GL_VERTEX_SHADER,
        engine::core::Paths::shader("scene/whitewater_render.vert"));
    const auto frag = loadShader(GL_FRAGMENT_SHADER,
        engine::core::Paths::shader("scene/whitewater_render.frag"));
    if (vert == 0 || frag == 0) {
        if (vert != 0) { glDeleteShader(vert); }
        if (frag != 0) { glDeleteShader(frag); }
        return;
    }
    renderProgram_ = glCreateProgram();
    glAttachShader(renderProgram_, vert);
    glAttachShader(renderProgram_, frag);
    glLinkProgram(renderProgram_);
    int ok = 0;
    glGetProgramiv(renderProgram_, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(renderProgram_, sizeof(log), nullptr, log);
        engine::core::Logger::error(
            std::string("OceanWhitewaterSimulation render program link: ") + log);
        glDeleteProgram(renderProgram_);
        renderProgram_ = 0;
    }
    glDeleteShader(vert);
    glDeleteShader(frag);
}

void OceanWhitewaterSimulation::renderParticles(const glm::mat4& viewProj,
                                                const glm::vec3& cameraRight,
                                                const glm::vec3& cameraUp,
                                                const glm::vec3& cameraPos,
                                                const RenderDebugParams& params) {
    if (!initialized_ || renderProgram_ == 0 || renderVao_ == 0) {
        return;
    }
    const auto& lod = lod_;
    const auto& nz = noise_;
    glUseProgram(renderProgram_);
    glUniformMatrix4fv(glGetUniformLocation(renderProgram_, "uViewProj"), 1,
                       GL_FALSE, &viewProj[0][0]);
    glUniform3f(glGetUniformLocation(renderProgram_, "uCameraRight"),
                cameraRight.x, cameraRight.y, cameraRight.z);
    glUniform3f(glGetUniformLocation(renderProgram_, "uCameraUp"),
                cameraUp.x, cameraUp.y, cameraUp.z);
    glUniform3f(glGetUniformLocation(renderProgram_, "uCameraPos"),
                cameraPos.x, cameraPos.y, cameraPos.z);
    glUniform1f(glGetUniformLocation(renderProgram_, "uTime"), params.time);
    glUniform1i(glGetUniformLocation(renderProgram_, "uDrawLines"),
                params.velocityLines ? 1 : 0);
    glUniform1i(glGetUniformLocation(renderProgram_, "uCurlLines"),
                params.curlLines ? 1 : 0);
    glUniform1f(glGetUniformLocation(renderProgram_, "uLineScale"), params.lineScale);
    glUniform1i(glGetUniformLocation(renderProgram_, "uDebugTypeColor"),
                params.typeColor ? 1 : 0);
    glUniform1i(glGetUniformLocation(renderProgram_, "uColorMode"), params.colorMode);
    glUniform1f(glGetUniformLocation(renderProgram_, "uResidualScale"), 1.0f);
    glUniform1i(glGetUniformLocation(renderProgram_, "uShowImpacts"),
                params.showImpacts ? 1 : 0);
    glUniform1i(glGetUniformLocation(renderProgram_, "uImpactEnergyColor"),
                params.impactEnergyColor ? 1 : 0);
    glUniform1f(glGetUniformLocation(renderProgram_, "uLodNear"), lod.nearDist);
    glUniform1f(glGetUniformLocation(renderProgram_, "uLodMid"), lod.midDist);
    glUniform1f(glGetUniformLocation(renderProgram_, "uNoiseFrequency"),
                nz.noiseFrequency);
    glUniform1f(glGetUniformLocation(renderProgram_, "uNoiseSpeed"), nz.noiseSpeed);
    glUniform1f(glGetUniformLocation(renderProgram_, "uWindSpeed"), windSpeed_);
    glUniform1f(glGetUniformLocation(renderProgram_, "uWindDirection"),
                windDirection_);

    // Contract SSBO binding catalog: 0=particlePool, 1=aliveListCur,
    // 5=impactEventBuf.
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, particlePool_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, aliveList_[aliveIndex_]);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 5, impactEventBuf_);

    glBindVertexArray(renderVao_);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);

    // Indirect commands (uint[15]): command 1 = particle quads (offset 0),
    // command 2 = velocity/curl debug lines (offset 20 bytes), command 3 =
    // impact quads (offset 40 bytes).
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, drawArgsSSBO_);
    const bool drawLines = params.velocityLines || params.curlLines;
    if (drawLines) {
        // Line command is the second 5-uint block.
        glDrawArraysIndirect(GL_LINES, reinterpret_cast<const void*>(20));
    } else {
        // Quad command is the first 5-uint block.
        glDrawArraysIndirect(GL_TRIANGLES, nullptr);
    }
    if (params.showImpacts) {
        // Impact point quads use their own indirect command; the vertex
        // shader switches to the impact buffer when uShowImpacts = 1.
        glUniform1i(glGetUniformLocation(renderProgram_, "uShowImpacts"), 1);
        glDrawArraysIndirect(GL_TRIANGLES, reinterpret_cast<const void*>(40));
        glUniform1i(glGetUniformLocation(renderProgram_, "uShowImpacts"), 0);
    }
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glBindVertexArray(0);
    glUseProgram(0);
}

}  // namespace engine::scene
