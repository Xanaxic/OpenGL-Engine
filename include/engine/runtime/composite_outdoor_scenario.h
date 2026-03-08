#pragma once

#include "engine/renderer/environment_renderer.h"
#include "engine/renderer/passes/bloom_pass.h"
#include "engine/renderer/passes/hdr_pass.h"
#include "engine/renderer/passes/scene_probe_pass.h"
#include "engine/renderer/passes/shadow_pass.h"
#include "engine/renderer/passes/ssao_pass.h"
#include "engine/renderer/render_target.h"
#include "engine/renderer/scene_probe.h"
#include "engine/renderer/sun_renderer.h"
#include "engine/scene/environment_state.h"
#include "engine/runtime/scenario.h"

namespace engine::asset {
class AssetManager;
}

class Shader;

namespace engine::runtime {

class CompositeOutdoorScenario : public IScenario {
public:
    explicit CompositeOutdoorScenario(engine::asset::AssetManager& assetManager);

    const char* getName() const override;
    void onAttach() override;
    void onDetach() override;
    void onUpdate(float deltaTime) override;
    void onRender(engine::renderer::RenderContext& context) override;
    void onResize(int width, int height) override;

private:
    engine::asset::AssetManager& assetManager_;
    engine::scene::EnvironmentState environmentState_;
    engine::renderer::SceneProbe sceneProbe_;
    engine::renderer::EnvironmentRenderer environmentRenderer_;
    engine::renderer::SunRenderer sunRenderer_;
    engine::renderer::SceneProbePass sceneProbePass_;
    engine::renderer::ShadowPass shadowPass_;
    engine::renderer::SsaoPass ssaoPass_;
    engine::renderer::HdrPass hdrPass_;
    engine::renderer::BloomPass bloomPass_;
    engine::renderer::RenderTarget viewportTarget_;
    Shader* compositeShader_ = nullptr;
    int width_ = 1280;
    int height_ = 720;
};

}  // namespace engine::runtime
