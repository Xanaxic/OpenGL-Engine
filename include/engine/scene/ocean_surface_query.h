#pragma once

#include <array>

#include <glad/glad.h>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

namespace engine::scene {

// A tiny asynchronous bridge from the GPU FFT surface to gameplay physics.
// It samples only the boat's nine buoyancy probes and never reads an ocean
// texture back to the CPU.
class OceanSurfaceQuery {
public:
    static constexpr int kProbeCount = 9;

    struct Sample {
        float height = 0.0f;
        glm::vec3 normal{0.0f, 1.0f, 0.0f};
        float verticalVelocity = 0.0f;
        bool valid = false;
    };

    void initialize();
    void shutdown();

    // Polls completed work without blocking, then submits a query into any
    // free slot. Results normally arrive one frame later.
    void update(
        float simulationTime,
        unsigned int displacementTexture,
        unsigned int slopeTexture,
        const std::array<float, 4>& cascadeLengths,
        const std::array<float, 4>& displacementWeights,
        const std::array<float, 4>& slopeWeights,
        const std::array<int, 4>& cascadeEnabled,
        float waveScale,
        const std::array<glm::vec3, kProbeCount>& probePositions);

    const std::array<Sample, kProbeCount>& samples() const { return samples_; }
    bool hasValidSamples() const { return hasValidSamples_; }

private:
    struct alignas(16) GpuProbeResult {
        glm::vec4 surface;
        glm::vec4 normal;
    };

    struct Slot {
        unsigned int inputBuffer = 0;
        unsigned int outputBuffer = 0;
        GLsync fence = nullptr;
        float sampleTime = 0.0f;
    };

    void pollCompletedSlots();
    int findFreeSlot() const;

    unsigned int program_ = 0;
    std::array<Slot, 2> slots_{};
    std::array<Sample, kProbeCount> samples_{};
    std::array<float, kProbeCount> previousHeights_{};
    float previousSampleTime_ = 0.0f;
    bool hasPreviousHeights_ = false;
    bool hasValidSamples_ = false;
    int nextSlot_ = 0;
};

}  // namespace engine::scene
