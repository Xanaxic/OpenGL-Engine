#include "engine/scene/outdoor_scene_content.h"

#include "engine/asset/asset_manager.h"
#include "engine/core/paths.h"
#include "engine/renderer/primitives.h"

#include "model.h"
#include "shader.h"

#include <glad/glad.h>

#include <sstream>

namespace engine::scene {

namespace {

void setObjectState(const SceneRenderMode mode, Shader& shader, const glm::mat4& transform, const glm::vec3& albedo) {
    shader.setMat4("uModel", transform);
    if (mode == SceneRenderMode::GBuffer || mode == SceneRenderMode::ForwardOpaque || mode == SceneRenderMode::ForwardTransparent) {
        shader.setVec3("uAlbedo", albedo);
    }
    if (mode == SceneRenderMode::ForwardOpaque || mode == SceneRenderMode::ForwardTransparent) {
        shader.setVec3("uColor", albedo);
    }
}

void setSelectionState(Shader& shader, const glm::mat4& transform, const int objectId) {
    shader.setMat4("uModel", transform);
    shader.setInt("uObjectId", objectId);
}

std::string formatVec3(const glm::vec3& value) {
    std::ostringstream stream;
    stream.setf(std::ios::fixed);
    stream.precision(2);
    stream << value.x << ", " << value.y << ", " << value.z;
    return stream.str();
}

}  // namespace

void OutdoorSceneContent::initialize(engine::asset::AssetManager& assetManager) {
    if (planeVao_ != 0) {
        return;
    }

    constexpr float planeVertices[] = {
        -18.0f, 0.0f, -18.0f, 0.0f, 1.0f, 0.0f,
         18.0f, 0.0f, -18.0f, 0.0f, 1.0f, 0.0f,
         18.0f, 0.0f,  18.0f, 0.0f, 1.0f, 0.0f,
        -18.0f, 0.0f, -18.0f, 0.0f, 1.0f, 0.0f,
         18.0f, 0.0f,  18.0f, 0.0f, 1.0f, 0.0f,
        -18.0f, 0.0f,  18.0f, 0.0f, 1.0f, 0.0f,
    };

    glGenVertexArrays(1, &planeVao_);
    glGenBuffers(1, &planeVbo_);
    glBindVertexArray(planeVao_);
    glBindBuffer(GL_ARRAY_BUFFER, planeVbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(planeVertices), planeVertices, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), static_cast<void*>(nullptr));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), reinterpret_cast<void*>(3 * sizeof(float)));
    glBindVertexArray(0);

    treeModel_ = &assetManager.loadModel("outdoor.tree", {engine::core::Paths::model("Tree/Tree.obj")});
    shrubModel_ = &assetManager.loadModel("outdoor.shrub", {engine::core::Paths::model("tropical_pack_1/t_trop_shrub1/obj__trops1.obj")});

    blocks_ = {
        {100, "HeroBlock_01", "Primary opaque landmark", {{-2.5f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {1.2f, 1.2f, 1.2f}}, {0.78f, 0.45f, 0.21f}},
        {101, "HeroBlock_02", "Secondary opaque block", {{1.6f, 0.65f, -1.5f}, {0.0f, 0.0f, 0.0f}, {0.7f, 0.7f, 0.7f}}, {0.22f, 0.57f, 0.76f}},
        {102, "HeroBlock_03", "Vertical accent block", {{0.0f, 0.38f, 2.0f}, {0.0f, 0.0f, 0.0f}, {0.45f, 0.75f, 0.45f}}, {0.45f, 0.74f, 0.32f}},
    };

    windows_ = {
        {110, "GlassPanel_A", "Thin forward fixture", {{-0.8f, 0.8f, -2.8f}, {0.0f, 0.0f, 0.0f}, {0.15f, 0.9f, 1.4f}}, {0.34f, 0.48f, 0.58f}},
        {111, "GlassPanel_B", "Wide side fixture", {{2.8f, 0.7f, 1.9f}, {0.0f, 0.0f, 0.0f}, {1.25f, 0.12f, 0.85f}}, {0.28f, 0.44f, 0.52f}},
    };

    trees_ = {
        {120, "Tree_A", "Background vegetation anchor", {{-6.0f, 0.0f, -4.0f}, {0.0f, 0.0f, 0.0f}, {0.35f, 0.35f, 0.35f}}, {0.36f, 0.30f, 0.22f}},
        {121, "Tree_B", "Secondary vegetation anchor", {{5.2f, 0.0f, -5.5f}, {0.0f, 18.0f, 0.0f}, {0.32f, 0.32f, 0.32f}}, {0.34f, 0.29f, 0.20f}},
    };

    shrubs_ = {
        {130, "Shrub_A", "Foreground foliage cluster", {{-1.7f, 0.0f, 4.5f}, {0.0f, 0.0f, 0.0f}, {0.018f, 0.018f, 0.018f}}, {0.31f, 0.54f, 0.22f}},
        {131, "Shrub_B", "Mid-ground foliage cluster", {{3.9f, 0.0f, 3.6f}, {0.0f, 24.0f, 0.0f}, {0.022f, 0.022f, 0.022f}}, {0.29f, 0.52f, 0.20f}},
        {132, "Shrub_C", "Silhouette breaker", {{-4.2f, 0.0f, 2.9f}, {0.0f, -14.0f, 0.0f}, {0.020f, 0.020f, 0.020f}}, {0.27f, 0.48f, 0.18f}},
    };

    nodes_ = {
        {1, "Camera", "Runtime fly camera", false},
        {2, "Directional Sun", "Day-night lighting rig", false},
        {3, "Skybox / Environment", "Blended cubemap background", false},
    };

    for (const auto& block : blocks_) {
        nodes_.push_back({block.nodeId, block.label, block.description, true});
    }
    for (const auto& window : windows_) {
        nodes_.push_back({window.nodeId, window.label, window.description, true});
    }
    for (const auto& tree : trees_) {
        nodes_.push_back({tree.nodeId, tree.label, tree.description, true});
    }
    for (const auto& shrub : shrubs_) {
        nodes_.push_back({shrub.nodeId, shrub.label, shrub.description, true});
    }
}

void OutdoorSceneContent::shutdown() {
    if (planeVao_ != 0) {
        glDeleteVertexArrays(1, &planeVao_);
        glDeleteBuffers(1, &planeVbo_);
        planeVao_ = 0;
        planeVbo_ = 0;
    }
}

void OutdoorSceneContent::update(float) {}

void OutdoorSceneContent::render(SceneRenderMode mode, Shader& shader) const {
    if (mode == SceneRenderMode::Selection) {
        for (const auto& instance : blocks_) {
            setSelectionState(shader, instance.transform.matrix(), instance.nodeId);
            engine::renderer::Primitives::renderCube();
        }

        for (const auto& instance : windows_) {
            setSelectionState(shader, instance.transform.matrix(), instance.nodeId);
            engine::renderer::Primitives::renderCube();
        }

        for (const auto& instance : trees_) {
            setSelectionState(shader, instance.transform.matrix(), instance.nodeId);
            if (treeModel_ != nullptr) {
                treeModel_->Draw(shader);
            }
        }

        for (const auto& instance : shrubs_) {
            setSelectionState(shader, instance.transform.matrix(), instance.nodeId);
            if (shrubModel_ != nullptr) {
                shrubModel_->Draw(shader);
            }
        }
        return;
    }

    renderPrimitiveSet(mode, shader);

    for (const auto& instance : trees_) {
        setObjectState(mode, shader, instance.transform.matrix(), instance.albedo);
        if (treeModel_ != nullptr) {
            treeModel_->Draw(shader);
        }
    }

    for (const auto& instance : shrubs_) {
        setObjectState(mode, shader, instance.transform.matrix(), instance.albedo);
        if (shrubModel_ != nullptr) {
            shrubModel_->Draw(shader);
        }
    }
}

const std::vector<engine::runtime::SceneNodeInfo>& OutdoorSceneContent::sceneNodes() const {
    return nodes_;
}

std::vector<engine::runtime::InspectorEntry> OutdoorSceneContent::inspectorData(const int nodeId) const {
    if (const Instance* instance = findInstance(nodeId); instance != nullptr) {
        return {
            {"Node", instance->label},
            {"Position", formatVec3(instance->transform.translation)},
            {"Rotation", formatVec3(instance->transform.rotationEulerDegrees())},
            {"Scale", formatVec3(instance->transform.scale)},
        };
    }

    switch (nodeId) {
        case 1:
            return {{"Type", "Perspective camera"}, {"Input", "RMB fly camera"}};
        case 2:
            return {{"Type", "Directional light"}, {"Animation", "Driven by time of day"}};
        case 3:
            return {{"Skyboxes", "6 blended cubemap phases"}, {"Overlay", "Analytic sun disc"}};
        default:
            return {};
    }
}

bool OutdoorSceneContent::canEditTransform(const int nodeId) const {
    return findInstance(nodeId) != nullptr;
}

bool OutdoorSceneContent::getNodeTransform(const int nodeId, Transform& transform) const {
    if (const Instance* instance = findInstance(nodeId); instance != nullptr) {
        transform = instance->transform;
        return true;
    }

    return false;
}

bool OutdoorSceneContent::setNodeTransform(const int nodeId, const Transform& transform) {
    if (Instance* instance = findInstance(nodeId); instance != nullptr) {
        instance->transform = transform;
        return true;
    }

    return false;
}

void OutdoorSceneContent::renderPrimitiveSet(const SceneRenderMode mode, Shader& shader) const {
    setObjectState(mode, shader, glm::mat4(1.0f), glm::vec3(0.24f, 0.31f, 0.20f));
    glBindVertexArray(planeVao_);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);

    for (const auto& instance : blocks_) {
        setObjectState(mode, shader, instance.transform.matrix(), instance.albedo);
        engine::renderer::Primitives::renderCube();
    }

    for (const auto& instance : windows_) {
        setObjectState(mode, shader, instance.transform.matrix(), instance.albedo);
        engine::renderer::Primitives::renderCube();
    }
}

const OutdoorSceneContent::Instance* OutdoorSceneContent::findInstance(const int nodeId) const {
    const auto findById = [nodeId](const std::vector<Instance>& instances) -> const Instance* {
        for (const auto& instance : instances) {
            if (instance.nodeId == nodeId) {
                return &instance;
            }
        }
        return nullptr;
    };

    if (const Instance* instance = findById(blocks_); instance != nullptr) {
        return instance;
    }
    if (const Instance* instance = findById(windows_); instance != nullptr) {
        return instance;
    }
    if (const Instance* instance = findById(trees_); instance != nullptr) {
        return instance;
    }
    return findById(shrubs_);
}

OutdoorSceneContent::Instance* OutdoorSceneContent::findInstance(const int nodeId) {
    return const_cast<Instance*>(static_cast<const OutdoorSceneContent*>(this)->findInstance(nodeId));
}

}  // namespace engine::scene
