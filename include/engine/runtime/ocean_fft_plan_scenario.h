#pragma once

#include "engine/renderer/environment_renderer.h"
#include "engine/renderer/hdr_scene_buffer.h"
#include "engine/renderer/passes/bloom_pass.h"
#include "engine/renderer/passes/final_composite_pass.h"
#include "engine/renderer/sun_renderer.h"
#include "engine/scene/environment_state.h"
#include "engine/scene/ocean_fft_plan_content.h"
#include "engine/scene/ocean_fft_plan_simulation.h"
#include "engine/runtime/scenario.h"

namespace engine::asset {
class AssetManager;
}

namespace engine::runtime {

// New FFT ocean scenario built strictly following docs/fft-ocean_plan.md.
// This is a fresh start: the legacy fBm fake water (OceanScenario) and the
// half-finished 512x512 OceanFFT are intentionally NOT reused.
//
// Phase 0 (this file): minimal scene skeleton — skybox + flat ocean mesh.
// Later phases fill in the spectrum/FFT/render pipeline module by module.
class OceanFftPlanScenario : public IScenario {
public:
    explicit OceanFftPlanScenario(engine::asset::AssetManager& assetManager);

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
    engine::scene::OceanFftPlanSimulation oceanFft_;
    engine::scene::OceanFftPlanContent   oceanContent_;
    engine::renderer::EnvironmentRenderer environmentRenderer_;
    engine::renderer::SunRenderer        sunRenderer_;
    engine::renderer::HdrSceneBuffer     hdrSceneBuffer_;
    engine::renderer::BloomPass          bloomPass_;
    engine::renderer::FinalCompositePass finalCompositePass_;

    int   width_      = 1280;
    int   height_     = 720;
    float time_       = 0.0f;
    bool  firstFrame_ = true;
    // Phase 8d: uniform scale applied to all cascade fade ranges when
    // syncing into the surface shader (plan section 35 tuning, no rebuild).
    float fadeScale_  = 1.0f;
    // Swell band controls (plan section 24.x): mirrored into the secondary
    // spectrum via OceanFftPlanSimulation::setSwellParams (rebuild-triggering).
    float swellDirDeg_     = 40.0f;
    float swellGamma_      = 6.0f;
    float swellWavelength_ = 700.0f;
};

}  // namespace engine::runtime
