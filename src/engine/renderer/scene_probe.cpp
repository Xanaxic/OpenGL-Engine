#include "engine/renderer/scene_probe.h"

#include "engine/renderer/primitives.h"

#include "shader.h"

#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>

namespace engine::renderer {

SceneProbe::~SceneProbe() {
    shutdown();
}

void SceneProbe::initialize() {
    if (planeVao_ != 0) {
        return;
    }

    cubes_ = {
        {glm::translate(glm::mat4(1.0f), glm::vec3(-2.5f, 1.0f, 0.0f)) * glm::scale(glm::mat4(1.0f), glm::vec3(1.1f)), glm::vec3(0.82f, 0.46f, 0.22f)},
        {glm::translate(glm::mat4(1.0f), glm::vec3(1.8f, 0.65f, -1.6f)) * glm::scale(glm::mat4(1.0f), glm::vec3(0.65f)), glm::vec3(0.22f, 0.58f, 0.78f)},
        {glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.35f, 2.0f)) * glm::scale(glm::mat4(1.0f), glm::vec3(0.35f, 0.7f, 0.35f)), glm::vec3(0.48f, 0.76f, 0.32f)},
    };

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
}

void SceneProbe::shutdown() {
    if (planeVao_ != 0) {
        glDeleteVertexArrays(1, &planeVao_);
        glDeleteBuffers(1, &planeVbo_);
        planeVao_ = 0;
        planeVbo_ = 0;
    }
}

void SceneProbe::render(const Shader& shader) const {
    shader.setMat4("uModel", glm::mat4(1.0f));
    shader.setVec3("uAlbedo", glm::vec3(0.28f, 0.32f, 0.24f));
    glBindVertexArray(planeVao_);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);

    for (const auto& instance : cubes_) {
        shader.setMat4("uModel", instance.transform);
        shader.setVec3("uAlbedo", instance.albedo);
        Primitives::renderCube();
    }
}

}  // namespace engine::renderer
