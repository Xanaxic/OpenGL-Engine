#pragma once

#include "engine/scene/scene_content.h"

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

namespace engine::scene {

// Tessellated flat-grid ocean mesh.
// Subdivide into NxN quad patches; tessellation levels are driven by uTessLevel.
// Designed as the geometry scaffold for an FFT-based ocean simulation —
// displace vertices in ocean.tese once the FFT pipeline is ready.
class OceanSceneContent : public ISceneContent {
public:
    // Configurable at construction time.
    static constexpr int   kDefaultGridN    = 64;
    static constexpr float kDefaultSize     = 512.0f;
    static constexpr float kDefaultTessLevel = 32.0f;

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

    // Direct draw call used by OceanScenario — bypasses the ISceneContent shader routing.
    void renderOcean() const;

    float tessLevel = kDefaultTessLevel;

private:
    void buildMesh();
    void buildProgram();

    // GL resources
    unsigned int vao_      = 0;
    unsigned int vbo_      = 0;
    unsigned int ebo_      = 0;
    unsigned int program_  = 0;
    int          indexCount_ = 0;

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
