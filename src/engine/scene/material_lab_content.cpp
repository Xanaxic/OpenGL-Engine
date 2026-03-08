#include "engine/scene/material_lab_content.h"

#include "engine/asset/asset_manager.h"
#include "engine/core/paths.h"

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

void MaterialLabContent::initialize(engine::asset::AssetManager& assetManager) {
    if (quadVao_ != 0) {
        return;
    }

    setupQuad();

    normalDiffuse_ = &assetManager.loadTexture("material_lab.normal.diffuse", {engine::core::Paths::texture("bricks2.jpg"), true});
    normalMap_ = &assetManager.loadTexture("material_lab.normal.map", {engine::core::Paths::texture("bricks2_normal.jpg"), false});
    parallaxDiffuse_ = &assetManager.loadTexture("material_lab.parallax.diffuse", {engine::core::Paths::texture("brickwall.jpg"), true});
    parallaxNormal_ = &assetManager.loadTexture("material_lab.parallax.normal", {engine::core::Paths::texture("toy_box_normal.png"), false});
    heightMap_ = &assetManager.loadTexture("material_lab.parallax.height", {engine::core::Paths::texture("toy_box_disp.png"), false});

    quadTransform_.translation = glm::vec3(0.0f, 0.0f, 0.0f);
    quadTransform_.setRotationEulerDegrees(glm::vec3(0.0f, 0.0f, 0.0f));
    quadTransform_.scale = glm::vec3(1.0f, 1.0f, 1.0f);

    nodes_ = {
        {1, "Camera", "Focused material inspection view", false},
        {2, "Material Quad", "Primary tangent-space test surface", true},
        {3, "Key Light", "Single movable light source", true},
    };
}

void MaterialLabContent::shutdown() {
    if (quadVao_ != 0) {
        glDeleteVertexArrays(1, &quadVao_);
        glDeleteBuffers(1, &quadVbo_);
        quadVao_ = 0;
        quadVbo_ = 0;
    }
}

void MaterialLabContent::update(const float deltaTime) {
    if (autoRotateQuad_) {
        glm::vec3 rotationEulerDegrees = quadTransform_.rotationEulerDegrees();
        rotationEulerDegrees.y += deltaTime * 18.0f;
        quadTransform_.setRotationEulerDegrees(rotationEulerDegrees);
    }
}

void MaterialLabContent::render(const SceneRenderMode mode, Shader& shader) const {
    if (mode == SceneRenderMode::Selection) {
        shader.setMat4("uModel", quadTransform_.matrix());
        shader.setInt("uObjectId", 2);
        glBindVertexArray(quadVao_);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glBindVertexArray(0);
        return;
    }

    if (mode != SceneRenderMode::ForwardOpaque) {
        return;
    }

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, (mode_ == Mode::Parallax ? parallaxDiffuse_ : normalDiffuse_)->id);
    shader.setInt("diffuseMap", 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, (mode_ == Mode::Parallax ? parallaxNormal_ : normalMap_)->id);
    shader.setInt("normalMap", 1);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, heightMap_ != nullptr ? heightMap_->id : 0);
    shader.setInt("depthMap", 2);

    glBindVertexArray(quadVao_);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);
    glActiveTexture(GL_TEXTURE0);
}

const std::vector<engine::runtime::SceneNodeInfo>& MaterialLabContent::sceneNodes() const {
    return nodes_;
}

std::vector<engine::runtime::InspectorEntry> MaterialLabContent::inspectorData(const int nodeId) const {
    switch (nodeId) {
        case 1:
            return {{"Mode", "Close-range material study"}, {"Movement", "Standard fly camera"}};
        case 2:
            return {
                {"Technique", mode_ == Mode::Parallax ? "Parallax Mapping" : "Normal Mapping"},
                {"Rotation", formatVec3(quadTransform_.rotationEulerDegrees())},
                {"Scale", formatVec3(quadTransform_.scale)},
            };
        case 3:
            return {{"Position", formatVec3(lightPosition_)}, {"Purpose", "Accent tangent-space relief"}};
        default:
            return {};
    }
}

bool MaterialLabContent::canEditTransform(const int nodeId) const {
    return nodeId == 2 || nodeId == 3;
}

bool MaterialLabContent::getNodeTransform(const int nodeId, Transform& transform) const {
    if (nodeId == 2) {
        transform = quadTransform_;
        return true;
    }
    if (nodeId == 3) {
        transform.translation = lightPosition_;
        transform.setRotationEulerDegrees(glm::vec3(0.0f));
        transform.scale = glm::vec3(1.0f);
        return true;
    }

    return false;
}

bool MaterialLabContent::setNodeTransform(const int nodeId, const Transform& transform) {
    if (nodeId == 2) {
        quadTransform_ = transform;
        autoRotateQuad_ = false;
        return true;
    }
    if (nodeId == 3) {
        lightPosition_ = transform.translation;
        return true;
    }

    return false;
}

void MaterialLabContent::setMode(const Mode mode) {
    mode_ = mode;
}

MaterialLabContent::Mode MaterialLabContent::mode() const {
    return mode_;
}

void MaterialLabContent::setHeightScale(const float value) {
    heightScale_ = value;
}

float MaterialLabContent::heightScale() const {
    return heightScale_;
}

const glm::vec3& MaterialLabContent::lightPosition() const {
    return lightPosition_;
}

const Transform& MaterialLabContent::quadTransform() const {
    return quadTransform_;
}

void MaterialLabContent::setupQuad() {
    const float pos1[] = {-1.0f,  1.0f, 0.0f};
    const float pos2[] = {-1.0f, -1.0f, 0.0f};
    const float pos3[] = { 1.0f, -1.0f, 0.0f};
    const float pos4[] = { 1.0f,  1.0f, 0.0f};
    const float uv1[] = {0.0f, 1.0f};
    const float uv2[] = {0.0f, 0.0f};
    const float uv3[] = {1.0f, 0.0f};
    const float uv4[] = {1.0f, 1.0f};
    const float normal[] = {0.0f, 0.0f, 1.0f};
    const float tangent[] = {1.0f, 0.0f, 0.0f};
    const float bitangent[] = {0.0f, 1.0f, 0.0f};

    const float quadVertices[] = {
        pos1[0], pos1[1], pos1[2], normal[0], normal[1], normal[2], uv1[0], uv1[1], tangent[0], tangent[1], tangent[2], bitangent[0], bitangent[1], bitangent[2],
        pos2[0], pos2[1], pos2[2], normal[0], normal[1], normal[2], uv2[0], uv2[1], tangent[0], tangent[1], tangent[2], bitangent[0], bitangent[1], bitangent[2],
        pos3[0], pos3[1], pos3[2], normal[0], normal[1], normal[2], uv3[0], uv3[1], tangent[0], tangent[1], tangent[2], bitangent[0], bitangent[1], bitangent[2],
        pos1[0], pos1[1], pos1[2], normal[0], normal[1], normal[2], uv1[0], uv1[1], tangent[0], tangent[1], tangent[2], bitangent[0], bitangent[1], bitangent[2],
        pos3[0], pos3[1], pos3[2], normal[0], normal[1], normal[2], uv3[0], uv3[1], tangent[0], tangent[1], tangent[2], bitangent[0], bitangent[1], bitangent[2],
        pos4[0], pos4[1], pos4[2], normal[0], normal[1], normal[2], uv4[0], uv4[1], tangent[0], tangent[1], tangent[2], bitangent[0], bitangent[1], bitangent[2],
    };

    glGenVertexArrays(1, &quadVao_);
    glGenBuffers(1, &quadVbo_);
    glBindVertexArray(quadVao_);
    glBindBuffer(GL_ARRAY_BUFFER, quadVbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quadVertices), quadVertices, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 14 * sizeof(float), static_cast<void*>(nullptr));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 14 * sizeof(float), reinterpret_cast<void*>(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 14 * sizeof(float), reinterpret_cast<void*>(6 * sizeof(float)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, 14 * sizeof(float), reinterpret_cast<void*>(8 * sizeof(float)));
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 3, GL_FLOAT, GL_FALSE, 14 * sizeof(float), reinterpret_cast<void*>(11 * sizeof(float)));
    glBindVertexArray(0);
}

}  // namespace engine::scene
