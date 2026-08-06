#pragma once

#include "engine/renderer/environment_renderer.h"
#include "engine/renderer/hdr_scene_buffer.h"
#include "engine/renderer/passes/bloom_pass.h"
#include "engine/renderer/passes/final_composite_pass.h"
#include "engine/renderer/sun_renderer.h"
#include "engine/scene/environment_state.h"
#include "engine/scene/ocean_boat.h"
#include "engine/scene/ocean_fft_plan_content.h"
#include "engine/scene/ocean_fft_plan_simulation.h"
#include "engine/scene/ocean_surface_query.h"
#include "engine/scene/whitewater_simulation.h"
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
    void onInput(const engine::core::Input& input, float deltaTime) override;
    bool capturesSceneCamera() const override;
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
    engine::scene::OceanSurfaceQuery     surfaceQuery_;
    engine::scene::OceanBoat             boat_;
    engine::scene::OceanWhitewaterSimulation whitewater_;
    engine::renderer::EnvironmentRenderer environmentRenderer_;
    engine::renderer::SunRenderer        sunRenderer_;
    engine::renderer::HdrSceneBuffer     hdrSceneBuffer_;
    engine::renderer::BloomPass          bloomPass_;
    engine::renderer::FinalCompositePass finalCompositePass_;

    int   width_      = 1280;
    int   height_     = 720;
    float time_       = 0.0f;
    float lastDeltaTime_ = 0.0f;
    bool  firstFrame_ = true;
    bool  boatControlEnabled_ = true;
    bool  previousResetKey_ = false;
    bool  previousCameraKey_ = false;
    glm::vec3 chaseHeading_{0.0f, 0.0f, -1.0f};
    int   boatWaveSettleFrames_ = 0;
    std::vector<SceneNodeInfo> sceneNodes_;
    // Phase 8d: uniform scale applied to all cascade fade ranges when
    // syncing into the surface shader (plan section 35 tuning, no rebuild).
    float fadeScale_  = 1.0f;
    // Phase 2 dramatization (A): Wave Scale slider value — a render-time
    // displacement scale (written to OceanFftPlanContent::displacementScale,
    // no spectrum rebuild), NOT a spectrum amplitude multiplier.
    float waveScale_  = 1.0f;
    // Swell band controls (plan section 24.x): mirrored into the secondary
    // spectrum via OceanFftPlanSimulation::setSwellParams (rebuild-triggering).
    float swellDirDeg_     = 40.0f;
    float swellGamma_      = 7.0f;
    float swellWavelength_ = 300.0f;
    // Whitewater particle debug render flags (ticket F/G + ticket 2).
    bool  showParticleLines_       = false;
    bool  showParticleDebugColors_ = true;
    float particleLineScale_       = 0.5f;
    bool  showParticleCurlLines_   = false;   // curl-noise flow lines
    int   particleColorMode_       = 0;       // 0=type 1=inversion residual 2=LOD class
    bool  showParticleImpacts_     = false;   // impact event quads
    // Cached camera position for the GPU particle passes (onUpdate runs
    // before onRender, so the previous frame's position is used).
    glm::vec3 cameraPos_{0.0f, 18.0f, 60.0f};
};

}  // namespace engine::runtime
