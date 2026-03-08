#pragma once

#include "engine/scene/scene_content.h"

#include <glm/vec3.hpp>

#include <string>
#include <vector>

class Model;

namespace engine::scene {

class OutdoorSceneContent : public ISceneContent {
public:
    void initialize(engine::asset::AssetManager& assetManager) override;
    void shutdown() override;
    void update(float deltaTime) override;
    void render(SceneRenderMode mode, Shader& shader) const override;

    const std::vector<engine::runtime::SceneNodeInfo>& sceneNodes() const override;
    std::vector<engine::runtime::InspectorEntry> inspectorData(int nodeId) const override;
    bool canEditTransform(int nodeId) const override;
    bool getNodeTransform(int nodeId, Transform& transform) const override;
    bool setNodeTransform(int nodeId, const Transform& transform) override;

private:
    struct Instance {
        int nodeId = -1;
        std::string label;
        std::string description;
        Transform transform;
        glm::vec3 albedo{1.0f};
    };

    void renderPrimitiveSet(SceneRenderMode mode, Shader& shader) const;
    const Instance* findInstance(int nodeId) const;
    Instance* findInstance(int nodeId);

    unsigned int planeVao_ = 0;
    unsigned int planeVbo_ = 0;
    Model* treeModel_ = nullptr;
    Model* shrubModel_ = nullptr;
    std::vector<Instance> blocks_;
    std::vector<Instance> windows_;
    std::vector<Instance> trees_;
    std::vector<Instance> shrubs_;
    std::vector<engine::runtime::SceneNodeInfo> nodes_;
};

}  // namespace engine::scene
