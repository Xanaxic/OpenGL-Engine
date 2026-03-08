#pragma once

#include <glm/glm.hpp>

#include <vector>

class Shader;

namespace engine::renderer {

struct ProbeInstance {
    glm::mat4 transform{1.0f};
    glm::vec3 albedo{1.0f, 1.0f, 1.0f};
};

class SceneProbe {
public:
    SceneProbe() = default;
    ~SceneProbe();

    void initialize();
    void shutdown();
    void render(const Shader& shader) const;

private:
    unsigned int planeVao_ = 0;
    unsigned int planeVbo_ = 0;
    std::vector<ProbeInstance> cubes_;
};

}  // namespace engine::renderer
