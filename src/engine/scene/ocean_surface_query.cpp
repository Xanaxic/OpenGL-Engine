#include "engine/scene/ocean_surface_query.h"

#include "engine/core/logger.h"
#include "engine/core/paths.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include <glm/geometric.hpp>

namespace engine::scene {
namespace {

std::string readTextFile(const std::filesystem::path& path) {
    std::ifstream file(path);
    if (!file) {
        engine::core::Logger::error("OceanSurfaceQuery cannot read shader: " + path.string());
        return {};
    }
    std::ostringstream stream;
    stream << file.rdbuf();
    return stream.str();
}

unsigned int buildComputeProgram() {
    const auto path = engine::core::Paths::shader("scene/ocean_surface_query.comp");
    const std::string source = readTextFile(path);
    if (source.empty()) {
        return 0;
    }

    const char* sourcePointer = source.c_str();
    const unsigned int shader = glCreateShader(GL_COMPUTE_SHADER);
    glShaderSource(shader, 1, &sourcePointer, nullptr);
    glCompileShader(shader);

    int compiled = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (!compiled) {
        char log[2048]{};
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        engine::core::Logger::error("OceanSurfaceQuery shader compile error: " + std::string(log));
        glDeleteShader(shader);
        return 0;
    }

    const unsigned int program = glCreateProgram();
    glAttachShader(program, shader);
    glLinkProgram(program);
    glDeleteShader(shader);

    int linked = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[2048]{};
        glGetProgramInfoLog(program, sizeof(log), nullptr, log);
        engine::core::Logger::error("OceanSurfaceQuery program link error: " + std::string(log));
        glDeleteProgram(program);
        return 0;
    }
    return program;
}

}  // namespace

void OceanSurfaceQuery::initialize() {
    if (program_ != 0) {
        return;
    }
    program_ = buildComputeProgram();
    if (program_ == 0) {
        return;
    }

    for (Slot& slot : slots_) {
        glGenBuffers(1, &slot.inputBuffer);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, slot.inputBuffer);
        glBufferData(GL_SHADER_STORAGE_BUFFER,
                     sizeof(glm::vec4) * kProbeCount, nullptr, GL_STREAM_DRAW);

        glGenBuffers(1, &slot.outputBuffer);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, slot.outputBuffer);
        glBufferData(GL_SHADER_STORAGE_BUFFER,
                     sizeof(GpuProbeResult) * kProbeCount, nullptr, GL_STREAM_READ);
    }
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
}

void OceanSurfaceQuery::shutdown() {
    for (Slot& slot : slots_) {
        if (slot.fence != nullptr) {
            glDeleteSync(slot.fence);
            slot.fence = nullptr;
        }
        if (slot.inputBuffer != 0) {
            glDeleteBuffers(1, &slot.inputBuffer);
            slot.inputBuffer = 0;
        }
        if (slot.outputBuffer != 0) {
            glDeleteBuffers(1, &slot.outputBuffer);
            slot.outputBuffer = 0;
        }
    }
    if (program_ != 0) {
        glDeleteProgram(program_);
        program_ = 0;
    }
    samples_ = {};
    hasPreviousHeights_ = false;
    hasValidSamples_ = false;
}

void OceanSurfaceQuery::pollCompletedSlots() {
    for (Slot& slot : slots_) {
        if (slot.fence == nullptr) {
            continue;
        }
        const GLenum status = glClientWaitSync(slot.fence, 0, 0);
        if (status != GL_ALREADY_SIGNALED && status != GL_CONDITION_SATISFIED) {
            continue;
        }

        std::array<GpuProbeResult, kProbeCount> results{};
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, slot.outputBuffer);
        glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof(results), results.data());
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

        const float elapsed = slot.sampleTime - previousSampleTime_;
        for (int i = 0; i < kProbeCount; ++i) {
            const float height = results[i].surface.y;
            const glm::vec3 normal = glm::normalize(glm::vec3(results[i].normal));
            const bool normalFinite = std::isfinite(normal.x)
                                   && std::isfinite(normal.y)
                                   && std::isfinite(normal.z);
            samples_[i].height = std::isfinite(height) ? height : 0.0f;
            samples_[i].normal = normalFinite
                ? normal
                : glm::vec3(0.0f, 1.0f, 0.0f);
            samples_[i].verticalVelocity =
                hasPreviousHeights_ && elapsed > 1e-4f
                    ? (samples_[i].height - previousHeights_[i]) / elapsed
                    : 0.0f;
            samples_[i].valid = std::isfinite(height);
            previousHeights_[i] = samples_[i].height;
        }
        previousSampleTime_ = slot.sampleTime;
        hasPreviousHeights_ = true;
        if (!hasValidSamples_) {
            engine::core::Logger::info(
                "OceanSurfaceQuery: asynchronous 9-probe GPU samples valid.");
        }
        hasValidSamples_ = true;

        glDeleteSync(slot.fence);
        slot.fence = nullptr;
    }
}

int OceanSurfaceQuery::findFreeSlot() const {
    for (int offset = 0; offset < static_cast<int>(slots_.size()); ++offset) {
        const int index = (nextSlot_ + offset) % static_cast<int>(slots_.size());
        if (slots_[index].fence == nullptr) {
            return index;
        }
    }
    return -1;
}

void OceanSurfaceQuery::update(
    const float simulationTime,
    const unsigned int displacementTexture,
    const unsigned int slopeTexture,
    const std::array<float, 4>& cascadeLengths,
    const std::array<float, 4>& displacementWeights,
    const std::array<float, 4>& slopeWeights,
    const std::array<int, 4>& cascadeEnabled,
    const float waveScale,
    const std::array<glm::vec3, kProbeCount>& probePositions) {
    if (program_ == 0 || displacementTexture == 0 || slopeTexture == 0) {
        return;
    }

    pollCompletedSlots();
    const int slotIndex = findFreeSlot();
    if (slotIndex < 0) {
        return;
    }
    Slot& slot = slots_[slotIndex];

    std::array<glm::vec4, kProbeCount> input{};
    for (int i = 0; i < kProbeCount; ++i) {
        input[i] = glm::vec4(probePositions[i], 1.0f);
    }
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, slot.inputBuffer);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof(input), input.data());
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    glUseProgram(program_);
    glBindTextureUnit(0, displacementTexture);
    glBindTextureUnit(1, slopeTexture);
    glUniform1i(glGetUniformLocation(program_, "uDisplacementFoam"), 0);
    glUniform1i(glGetUniformLocation(program_, "uSlopeData"), 1);
    glUniform1fv(glGetUniformLocation(program_, "uCascadeLength"), 4, cascadeLengths.data());
    glUniform1fv(glGetUniformLocation(program_, "uDisplacementWeight"), 4, displacementWeights.data());
    glUniform1fv(glGetUniformLocation(program_, "uSlopeWeight"), 4, slopeWeights.data());
    glUniform1iv(glGetUniformLocation(program_, "uCascadeEnabled"), 4, cascadeEnabled.data());
    glUniform1f(glGetUniformLocation(program_, "uWaveScale"),
                std::clamp(waveScale, 0.0f, 3.0f));
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, slot.inputBuffer);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, slot.outputBuffer);
    glDispatchCompute(1, 1, 1);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);

    slot.sampleTime = simulationTime;
    slot.fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    nextSlot_ = (slotIndex + 1) % static_cast<int>(slots_.size());
}

}  // namespace engine::scene
