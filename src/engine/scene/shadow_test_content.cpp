#include "engine/scene/shadow_test_content.h"

#include "engine/renderer/primitives.h"

#include "shader.h"

#include <glad/glad.h>

#include <sstream>

namespace engine::scene {

namespace {

void setShadowObjectState(const SceneRenderMode mode, Shader& shader, const glm::mat4& transform, const glm::vec3& albedo) {
    shader.setMat4("uModel", transform);
    if (mode == SceneRenderMode::GBuffer || mode == SceneRenderMode::ForwardOpaque) {
        shader.setVec3("uAlbedo", albedo);
        shader.setVec3("uColor", albedo);
    }
}

std::string formatVec3(const glm::vec3& value) {
    std::ostringstream stream;
    stream.setf(std::ios::fixed);
    stream.precision(2);
    stream << value.x << ", " << value.y << ", " << value.z;
    return stream.str();
}

}  // namespace

void ShadowTestContent::initialize(engine::asset::AssetManager&) {
    if (planeVao_ != 0) {
        return;
    }

    constexpr float planeVertices[] = {
        -12.0f, 0.0f, -12.0f, 0.0f, 1.0f, 0.0f,
         12.0f, 0.0f, -12.0f, 0.0f, 1.0f, 0.0f,
         12.0f, 0.0f,  12.0f, 0.0f, 1.0f, 0.0f,
        -12.0f, 0.0f, -12.0f, 0.0f, 1.0f, 0.0f,
         12.0f, 0.0f,  12.0f, 0.0f, 1.0f, 0.0f,
        -12.0f, 0.0f,  12.0f, 0.0f, 1.0f, 0.0f,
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

    floorTransform_.translation = glm::vec3(0.0f);
    floorTransform_.setRotationEulerDegrees(glm::vec3(0.0f));
    floorTransform_.scale = glm::vec3(1.0f);

    cubes_ = {
        {100, "ShadowCube_A", {{0.0f, 1.5f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.55f, 0.55f, 0.55f}}, {0.75f, 0.42f, 0.22f}},
        {101, "ShadowCube_B", {{2.4f, 0.5f, 1.0f}, {0.0f, 0.0f, 0.0f}, {0.5f, 0.5f, 0.5f}}, {0.28f, 0.62f, 0.74f}},
        {102, "ShadowCube_C", {{-1.6f, 0.75f, 1.8f}, {0.0f, 0.0f, 0.0f}, {0.75f, 0.75f, 0.75f}}, {0.56f, 0.72f, 0.35f}},
        {103, "ShadowCube_D", {{-2.5f, 0.35f, -1.5f}, {45.0f, 12.0f, 0.0f}, {0.35f, 0.35f, 0.35f}}, {0.72f, 0.25f, 0.24f}},
    };

    nodes_ = {
        {1, "Camera", "Shadow test orbit/fly camera", false},
        {2, "Directional Rig", "Cascade shadow study setup", false},
        {3, "Point Light", "Animated cubemap shadow source", false},
        {4, "Ground", "Shared shadow receiver plane", true},
        {100, "ShadowCube_A", "Primary blocker", true},
        {101, "ShadowCube_B", "Secondary blocker", true},
        {102, "ShadowCube_C", "Wide blocker", true},
        {103, "ShadowCube_D", "Tilted blocker", true},
    };
}

void ShadowTestContent::shutdown() {
    if (planeVao_ != 0) {
        glDeleteVertexArrays(1, &planeVao_);
        glDeleteBuffers(1, &planeVbo_);
        planeVao_ = 0;
        planeVbo_ = 0;
    }
}

void ShadowTestContent::update(float) {}

void ShadowTestContent::render(const SceneRenderMode mode, Shader& shader) const {
    if (mode == SceneRenderMode::Selection) {
        shader.setMat4("uModel", floorTransform_.matrix());
        shader.setInt("uObjectId", 4);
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

    setShadowObjectState(mode, shader, floorTransform_.matrix(), glm::vec3(0.26f, 0.26f, 0.29f));
    glBindVertexArray(planeVao_);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);

    for (const auto& cube : cubes_) {
        setShadowObjectState(mode, shader, cube.transform.matrix(), cube.albedo);
        engine::renderer::Primitives::renderCube();
    }
}

const std::vector<engine::runtime::SceneNodeInfo>& ShadowTestContent::sceneNodes() const {
    return nodes_;
}

std::vector<engine::runtime::InspectorEntry> ShadowTestContent::inspectorData(const int nodeId) const {
    if (nodeId == 4) {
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
            return {{"Controls", "RMB fly camera"}, {"Purpose", "Shadow artifact inspection"}};
        case 2:
            return {{"Mode", "Directional / Cascade"}, {"Debug", "Depth array views"}};
        case 3:
            return {{"Mode", "Point shadow"}, {"Debug", "Depth cubemap view"}};
        default:
            return {};
    }
}

bool ShadowTestContent::canEditTransform(const int nodeId) const {
    return nodeId == 4 || findInstance(nodeId) != nullptr;
}

bool ShadowTestContent::getNodeTransform(const int nodeId, Transform& transform) const {
    if (nodeId == 4) {
        transform = floorTransform_;
        return true;
    }
    if (const Instance* cube = findInstance(nodeId); cube != nullptr) {
        transform = cube->transform;
        return true;
    }
    return false;
}

bool ShadowTestContent::setNodeTransform(const int nodeId, const Transform& transform) {
    if (nodeId == 4) {
        floorTransform_ = transform;
        return true;
    }
    if (Instance* cube = findInstance(nodeId); cube != nullptr) {
        cube->transform = transform;
        return true;
    }
    return false;
}

const ShadowTestContent::Instance* ShadowTestContent::findInstance(const int nodeId) const {
    for (const auto& cube : cubes_) {
        if (cube.nodeId == nodeId) {
            return &cube;
        }
    }

    return nullptr;
}

ShadowTestContent::Instance* ShadowTestContent::findInstance(const int nodeId) {
    return const_cast<Instance*>(static_cast<const ShadowTestContent*>(this)->findInstance(nodeId));
}

}  // namespace engine::scene
