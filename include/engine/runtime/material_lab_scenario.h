#pragma once

#include "engine/renderer/passes/selection_pass.h"
#include "engine/renderer/render_target.h"
#include "engine/scene/material_lab_content.h"
#include "engine/runtime/scenario.h"

namespace engine::asset {
class AssetManager;
}

class Shader;

namespace engine::runtime {

class MaterialLabScenario : public IScenario {
public:
    explicit MaterialLabScenario(engine::asset::AssetManager& assetManager);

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
    engine::scene::MaterialLabContent sceneContent_;
    engine::renderer::RenderTarget viewportTarget_;
    engine::renderer::SelectionPass selectionPass_;
    Shader* normalShader_ = nullptr;
    Shader* parallaxShader_ = nullptr;
    int width_ = 1280;
    int height_ = 720;
};

}  // namespace engine::runtime
