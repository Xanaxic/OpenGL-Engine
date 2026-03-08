#pragma once

#include "engine/renderer/hdr_scene_buffer.h"
#include "engine/renderer/passes/bloom_pass.h"
#include "engine/renderer/passes/final_composite_pass.h"
#include "engine/renderer/passes/selection_pass.h"
#include "engine/scene/environment_state.h"
#include "engine/scene/post_process_content.h"
#include "engine/runtime/scenario.h"

namespace engine::asset {
class AssetManager;
}

class Shader;

namespace engine::runtime {

class PostProcessScenario : public IScenario {
public:
    explicit PostProcessScenario(engine::asset::AssetManager& assetManager);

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
    engine::asset::AssetManager& assetManager_;
    engine::scene::EnvironmentState environmentState_;
    engine::scene::PostProcessContent sceneContent_;
    engine::renderer::HdrSceneBuffer hdrSceneBuffer_;
    engine::renderer::SelectionPass selectionPass_;
    engine::renderer::BloomPass bloomPass_;
    engine::renderer::FinalCompositePass finalCompositePass_;
    Shader* forwardShader_ = nullptr;
    int width_ = 1280;
    int height_ = 720;
};

}  // namespace engine::runtime
