#include "engine/scene/post_process_content.h"

#include "engine/asset/asset_manager.h"
#include "engine/core/paths.h"
#include "engine/renderer/primitives.h"

#include "shader.h"

#include <glad/glad.h>

#include <sstream>

namespace engine::scene {

namespace {

std::string formatVec3(const glm::vec3& value) {
    std::ostringstream stream;
    stream.setf(std::ios::fixed);
    stream.precision(2);
    stream << value.x << ", " << value.y << ", " << value.z;
    return stream.str();
}

}  // namespace

void PostProcessContent::initialize(engine::asset::AssetManager& assetManager) {
    if (planeVao_ != 0) {
        return;
    }

    constexpr float planeVertices[] = {
        -14.0f, 0.0f, -14.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f,
         14.0f, 0.0f, -14.0f, 0.0f, 1.0f, 0.0f, 4.0f, 0.0f,
         14.0f, 0.0f,  14.0f, 0.0f, 1.0f, 0.0f, 4.0f, 4.0f,
        -14.0f, 0.0f, -14.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f,
         14.0f, 0.0f,  14.0f, 0.0f, 1.0f, 0.0f, 4.0f, 4.0f,
        -14.0f, 0.0f,  14.0f, 0.0f, 1.0f, 0.0f, 0.0f, 4.0f,
    };

    glGenVertexArrays(1, &planeVao_);
    glGenBuffers(1, &planeVbo_);
    glBindVertexArray(planeVao_);
    glBindBuffer(GL_ARRAY_BUFFER, planeVbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(planeVertices), planeVertices, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), static_cast<void*>(nullptr));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), reinterpret_cast<void*>(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), reinterpret_cast<void*>(6 * sizeof(float)));
    glBindVertexArray(0);

    woodTexture_ = &assetManager.loadTexture("post_process.wood", {engine::core::Paths::texture("wood.png"), true});

    floorTransform_.translation = glm::vec3(0.0f);
    floorTransform_.setRotationEulerDegrees(glm::vec3(0.0f));
    floorTransform_.scale = glm::vec3(1.0f);

    cubes_ = {
        {100, "HdrCube_A", {{0.0f, 1.6f, 0.0f}, {0.0f, 0.0f, 0.0f}, {1.1f, 1.1f, 1.1f}}},
        {101, "HdrCube_B", {{2.6f, 0.6f, 1.4f}, {0.0f, 0.0f, 0.0f}, {0.6f, 0.6f, 0.6f}}},
        {102, "HdrCube_C", {{-2.8f, 0.9f, -1.7f}, {32.0f, 7.0f, 32.0f}, {0.9f, 0.9f, 0.9f}}},
    };

    lightPositions_ = {
        glm::vec3(0.0f, 4.0f, 0.0f),
        glm::vec3(-4.5f, 2.0f, -1.0f),
        glm::vec3(4.0f, 1.6f, 2.0f),
        glm::vec3(0.0f, 1.5f, 5.5f),
    };
    lightColors_ = {
        glm::vec3(12.0f, 10.0f, 8.0f),
        glm::vec3(8.0f, 2.5f, 2.5f),
        glm::vec3(2.5f, 6.0f, 8.0f),
        glm::vec3(6.0f, 5.5f, 2.0f),
    };

    nodes_ = {
        {1, "Camera", "HDR / bloom inspection camera", false},
        {2, "Floor", "Textured HDR receiver", true},
        {100, "HdrCube_A", "Large emissive proxy", true},
        {101, "HdrCube_B", "Secondary bloom proxy", true},
        {102, "HdrCube_C", "Tilted test proxy", true},
        {3, "Light Cluster", "High intensity bloom drivers", false},
    };
}

void PostProcessContent::shutdown() {
    if (planeVao_ != 0) {
        glDeleteVertexArrays(1, &planeVao_);
        glDeleteBuffers(1, &planeVbo_);
        planeVao_ = 0;
        planeVbo_ = 0;
    }
}

void PostProcessContent::update(float) {}

void PostProcessContent::render(const SceneRenderMode mode, Shader& shader) const {
    if (mode == SceneRenderMode::Selection) {
        shader.setMat4("uModel", floorTransform_.matrix());
        shader.setInt("uObjectId", 2);
        glBindVertexArray(planeVao_);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glBindVertexArray(0);

        for (const auto& cube : cubes_) {
            shader.setMat4("uModel", cube.transform.matrix());
            shader.setInt("uObjectId", cube.nodeId);
            engine::renderer::Primitives::renderCube();
        }
        return;
    }

    if (mode != SceneRenderMode::ForwardOpaque) {
        return;
    }

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, woodTexture_ != nullptr ? woodTexture_->id : 0);
    shader.setInt("uDiffuseTexture", 0);

    shader.setMat4("uModel", floorTransform_.matrix());
    glBindVertexArray(planeVao_);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);

    for (const auto& cube : cubes_) {
        shader.setMat4("uModel", cube.transform.matrix());
        engine::renderer::Primitives::renderCube();
    }

    glActiveTexture(GL_TEXTURE0);
}

const std::vector<engine::runtime::SceneNodeInfo>& PostProcessContent::sceneNodes() const {
    return nodes_;
}

std::vector<engine::runtime::InspectorEntry> PostProcessContent::inspectorData(const int nodeId) const {
    if (nodeId == 2) {
        return {{"Position", formatVec3(floorTransform_.translation)}, {"Scale", formatVec3(floorTransform_.scale)}};
    }
    if (const Instance* cube = findInstance(nodeId); cube != nullptr) {
        return {
            {"Node", cube->label},
            {"Position", formatVec3(cube->transform.translation)},
            {"Rotation", formatVec3(cube->transform.rotationEulerDegrees())},
            {"Scale", formatVec3(cube->transform.scale)},
        };
    }

    switch (nodeId) {
        case 1:
            return {{"Purpose", "Exposure and bloom preview"}};
        case 3:
            return {{"Lights", std::to_string(lightPositions_.size())}, {"Peak Intensity", "12.0"}};
        default:
            return {};
    }
}

bool PostProcessContent::canEditTransform(const int nodeId) const {
    return nodeId == 2 || findInstance(nodeId) != nullptr;
}

bool PostProcessContent::getNodeTransform(const int nodeId, Transform& transform) const {
    if (nodeId == 2) {
        transform = floorTransform_;
        return true;
    }
    if (const Instance* cube = findInstance(nodeId); cube != nullptr) {
        transform = cube->transform;
        return true;
    }
    return false;
}

bool PostProcessContent::setNodeTransform(const int nodeId, const Transform& transform) {
    if (nodeId == 2) {
        floorTransform_ = transform;
        return true;
    }
    if (Instance* cube = findInstance(nodeId); cube != nullptr) {
        cube->transform = transform;
        return true;
    }
    return false;
}

const std::vector<glm::vec3>& PostProcessContent::lightPositions() const {
    return lightPositions_;
}

const std::vector<glm::vec3>& PostProcessContent::lightColors() const {
    return lightColors_;
}

const PostProcessContent::Instance* PostProcessContent::findInstance(const int nodeId) const {
    for (const auto& cube : cubes_) {
        if (cube.nodeId == nodeId) {
            return &cube;
        }
    }

    return nullptr;
}

PostProcessContent::Instance* PostProcessContent::findInstance(const int nodeId) {
    return const_cast<Instance*>(static_cast<const PostProcessContent*>(this)->findInstance(nodeId));
}

}  // namespace engine::scene
