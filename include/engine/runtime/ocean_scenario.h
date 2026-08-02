#pragma once

#include "engine/renderer/environment_renderer.h"
#include "engine/renderer/hdr_scene_buffer.h"
#include "engine/renderer/passes/bloom_pass.h"
#include "engine/renderer/passes/final_composite_pass.h"
#include "engine/renderer/sun_renderer.h"
#include "engine/scene/environment_state.h"
#include "engine/scene/ocean_fft.h"
#include "engine/scene/ocean_scene_content.h"
#include "engine/runtime/scenario.h"

namespace engine::asset {
class AssetManager;
}

namespace engine::runtime {

// Minimal scenario that renders a tessellated ocean plane with a skybox.
// The render pipeline is intentionally simple (forward pass + bloom + composite)
// so there is no coupling to the deferred GBuffer stack.
// Extend this as the FFT simulation matures.
class OceanScenario : public IScenario {
public:
    explicit OceanScenario(engine::asset::AssetManager& assetManager);

    const char* getName() const override;
    void onAttach() override;
    void onDetach() override;
    void onUpdate(float deltaTime) override;
    void onRender(engine::renderer::RenderContext& context) override;
    void onResize(int width, int height) override;

    const std::vector<SceneNodeInfo>& sceneNodes() const override;
    std::vector<InspectorEntry> inspectorData(int nodeId) const override;
    bool canEditTransform(int nodeId) const override;
    bool getNodeTransform(int nodeId, engine::scene::Transform& transform) const override;
    bool setNodeTransform(int nodeId, const engine::scene::Transform& transform) override;
    void buildControls(ScenarioControlsBuilder& builder) const override;
    void applyControlChange(const ScenarioControlChange& change) override;

private:
    engine::asset::AssetManager&         assetManager_;
    engine::scene::EnvironmentState      environmentState_;
    engine::scene::OceanFFT              oceanFFT_;
    engine::scene::OceanSceneContent     oceanContent_;
    engine::renderer::EnvironmentRenderer environmentRenderer_;
    engine::renderer::SunRenderer        sunRenderer_;
    engine::renderer::HdrSceneBuffer     hdrSceneBuffer_;
    engine::renderer::BloomPass          bloomPass_;
    engine::renderer::FinalCompositePass finalCompositePass_;

    int   width_      = 1280;
    int   height_     = 720;
    float time_       = 0.0f;
    bool  firstFrame_ = true;
};

}  // namespace engine::runtime
