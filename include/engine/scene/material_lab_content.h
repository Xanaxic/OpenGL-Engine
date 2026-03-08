#pragma once

#include "engine/scene/scene_content.h"

#include <glm/vec3.hpp>

namespace engine::asset {
struct Texture2D;
}

namespace engine::scene {

class MaterialLabContent : public ISceneContent {
public:
    enum class Mode {
        Normal,
        Parallax,
    };

    void initialize(engine::asset::AssetManager& assetManager) override;
    void shutdown() override;
    void update(float deltaTime) override;
    void render(SceneRenderMode mode, Shader& shader) const override;

    const std::vector<engine::runtime::SceneNodeInfo>& sceneNodes() const override;
    std::vector<engine::runtime::InspectorEntry> inspectorData(int nodeId) const override;
    bool canEditTransform(int nodeId) const override;
    bool getNodeTransform(int nodeId, Transform& transform) const override;
    bool setNodeTransform(int nodeId, const Transform& transform) override;

    void setMode(Mode mode);
    Mode mode() const;
    void setHeightScale(float value);
    float heightScale() const;
    const glm::vec3& lightPosition() const;
    const Transform& quadTransform() const;

private:
    void setupQuad();

    unsigned int quadVao_ = 0;
    unsigned int quadVbo_ = 0;
    engine::asset::Texture2D* normalDiffuse_ = nullptr;
    engine::asset::Texture2D* normalMap_ = nullptr;
    engine::asset::Texture2D* parallaxDiffuse_ = nullptr;
    engine::asset::Texture2D* parallaxNormal_ = nullptr;
    engine::asset::Texture2D* heightMap_ = nullptr;
    Mode mode_ = Mode::Parallax;
    float heightScale_ = 0.1f;
    bool autoRotateQuad_ = true;
    glm::vec3 lightPosition_{0.5f, 1.0f, 0.3f};
    Transform quadTransform_{};
    std::vector<engine::runtime::SceneNodeInfo> nodes_;
};

}  // namespace engine::scene
