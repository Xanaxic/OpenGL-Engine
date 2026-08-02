#pragma once

#include "engine/scene/scene_content.h"

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

namespace engine::scene {

// Vertex-displaced ocean mesh.
// Builds a dense XZ grid and applies wave displacement in ocean.vert.
class OceanSceneContent : public ISceneContent {
public:
    // Configurable at construction time.
    static constexpr int   kDefaultGridN    = 384;
    static constexpr float kDefaultSize     = 512.0f;

    void initialize(engine::asset::AssetManager& assetManager) override;
    void shutdown() override;
    void update(float deltaTime) override;
    void render(SceneRenderMode mode, Shader& shader) const override;

    const std::vector<engine::runtime::SceneNodeInfo>& sceneNodes() const override;
    std::vector<engine::runtime::InspectorEntry> inspectorData(int nodeId) const override;

    // Called by OceanScenario each frame before renderOcean().
    void setFrameData(const glm::mat4& view,
                      const glm::mat4& projection,
                      const glm::vec3& cameraPos,
                      const glm::vec3& sunDirection,
                      const glm::vec3& sunColor,
                      const glm::vec3& ambientColor,
                      float time);

    // Binds the FFT-generated displacement/slope maps (owned by OceanFFT)
    // so renderOcean() can sample them in the vertex shader. (Unused while
    // the Sum-of-Sines fake water is active; kept for the FFT phase.)
    void setFFTTextures(unsigned int displacementMap, unsigned int slopeMap);

    // Direct draw call used by OceanScenario — bypasses the ISceneContent shader routing.
    void renderOcean() const;

    // Binds the environment cubemap used for water reflections (step 5).
    void setEnvironmentCubemap(unsigned int cubemapId);

    // --- fBm wave configuration (video steps 1-4) ---
    // One continuous fBm loop: every octave is an exponential wave
    // (h = A*e^(k*sin)), each with a NEW random direction, and per octave
    // freq *= 1.18 / amp *= 0.82 (video's exact numbers), adapted to the
    // 512-unit world (Nyquist ~2.36): 0.06*1.18^20 ≈ 1.64 stays safe.
    int   fbmOctaves      = 16;    // 0.10*1.18^16 ≈ 1.18 rad/unit (safe)
    float fbmAmplitude    = 0.5f;  // amplitude of the first (largest) wave
    float fbmFrequency    = 0.1f;  // frequency of the first (largest) wave
    float fbmFreqScale    = 1.18f; // freq multiplier per octave (video)
    float fbmAmpScale     = 0.82f; // amp multiplier per octave (video)
    float fbmSpeed        = 3.0f;  // phase speed
    float fbmDirection    = 1.0f;  // seed for per-octave random directions
    float waveSharpness   = 1.5f;  // k in e^(k*sin): sharper peaks when > 1

    // --- Domain warping (step 4) ---
    float warpStrength = 0.8f;

    // --- Per-pixel detail (step 5b) ---
    int   detailOctaves   = 6;
    float detailFrequency = 1.5f;
    float detailAmplitude = 0.05f;
    float detailSpeed     = 0.8f;

    // --- Distance fog (step 6) ---
    float fogDensity      = 0.004f;
    float fogHeightFactor = 18.0f;
    glm::vec3 fogColor    = glm::vec3(0.65f, 0.75f, 0.85f);

    // Tessellation (unused while the non-tess path is not active).
    float tessLevel = 8.0f;    // base tessellation level

private:
    void buildMesh();
    void buildProgram();

    // GL resources
    unsigned int vao_      = 0;
    unsigned int vbo_      = 0;
    unsigned int ebo_      = 0;
    unsigned int program_  = 0;
    int          indexCount_ = 0;

    // FFT displacement/slope maps (bound before renderOcean each frame).
    unsigned int fftDisplacementMap_ = 0;
    unsigned int fftSlopeMap_        = 0;

    // Environment cubemap for water reflections (step 5).
    unsigned int environmentCubemap_ = 0;

    // Per-frame data set by the scenario
    glm::mat4 view_{1.0f};
    glm::mat4 projection_{1.0f};
    glm::vec3 cameraPos_{0.0f};
    glm::vec3 sunDirection_{0.0f, 1.0f, 0.0f};
    glm::vec3 sunColor_{1.0f};
    glm::vec3 ambientColor_{0.08f, 0.09f, 0.12f};
    float time_ = 0.0f;

    bool initialized_ = false;

    std::vector<engine::runtime::SceneNodeInfo> nodes_;
};

}  // namespace engine::scene
