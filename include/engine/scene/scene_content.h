#pragma once

#include "engine/runtime/scenario.h"
#include "engine/scene/transform.h"

#include <vector>

class Shader;

namespace engine::asset {
class AssetManager;
}

namespace engine::scene {

enum class SceneRenderMode {
    GBuffer,
    Selection,
    DirectionalShadow,
    PointShadow,
    ForwardOpaque,
    ForwardTransparent,
};

class ISceneContent {
public:
    virtual ~ISceneContent() = default;

    virtual void initialize(engine::asset::AssetManager& assetManager) = 0;
    virtual void shutdown() = 0;
    virtual void update(float deltaTime) = 0;
    virtual void render(SceneRenderMode mode, Shader& shader) const = 0;

    virtual const std::vector<engine::runtime::SceneNodeInfo>& sceneNodes() const = 0;
    virtual std::vector<engine::runtime::InspectorEntry> inspectorData(int nodeId) const = 0;
    virtual bool canEditTransform(int) const { return false; }
    virtual bool getNodeTransform(int, Transform&) const { return false; }
    virtual bool setNodeTransform(int, const Transform&) { return false; }
};

}  // namespace engine::scene
