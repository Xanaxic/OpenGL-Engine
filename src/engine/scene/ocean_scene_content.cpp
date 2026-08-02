#include "engine/scene/ocean_scene_content.h"

#include "engine/core/logger.h"
#include "engine/core/paths.h"

#include <glad/glad.h>
#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace engine::scene {

// ---------------------------------------------------------------------------
// Private compilation helpers
// ---------------------------------------------------------------------------

namespace {

std::string readFile(const std::filesystem::path& path) {
    std::ifstream file(path);
    if (!file.is_open()) {
        engine::core::Logger::error("OceanSceneContent: cannot open shader: " + path.string());
        return "";
    }
    std::ostringstream ss;
    ss << file.rdbuf();
    return ss.str();
}

unsigned int compileStage(const std::filesystem::path& path, GLenum type) {
    const std::string src = readFile(path);
    if (src.empty()) {
        return 0;
    }
    unsigned int id = glCreateShader(type);
    const char* c   = src.c_str();
    glShaderSource(id, 1, &c, nullptr);
    glCompileShader(id);

    int ok = 0;
    glGetShaderiv(id, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(id, sizeof(log), nullptr, log);
        engine::core::Logger::error(
            std::string("OceanSceneContent shader compile error [") + path.filename().string() + "]: " + log);
    }
    return id;
}

unsigned int buildOceanProgram() {
    const auto vert = engine::core::Paths::shader("scene/ocean.vert");
    const auto frag = engine::core::Paths::shader("scene/ocean.frag");

    const unsigned int vs = compileStage(vert, GL_VERTEX_SHADER);
    const unsigned int fs = compileStage(frag, GL_FRAGMENT_SHADER);

    unsigned int prog = glCreateProgram();
    if (vs) glAttachShader(prog, vs);
    if (fs) glAttachShader(prog, fs);
    glLinkProgram(prog);

    int ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(prog, sizeof(log), nullptr, log);
        engine::core::Logger::error(std::string("OceanSceneContent program link error: ") + log);
    }

    // Shaders are linked; delete stage objects.
    if (vs) glDeleteShader(vs);
    if (fs) glDeleteShader(fs);

    return prog;
}

}  // namespace

// ---------------------------------------------------------------------------
// ISceneContent interface
// ---------------------------------------------------------------------------

void OceanSceneContent::initialize(engine::asset::AssetManager& /*assetManager*/) {
    if (initialized_) {
        return;
    }
    buildMesh();
    buildProgram();

    nodes_ = {
        {1, "Camera",             "Fly camera",                   false},
        {2, "Directional Sun",    "Day-night lighting rig",       false},
        {3, "Skybox / Environment","Blended cubemap background",  false},
        {10, "Ocean Plane",       "Vertex-displaced sine ocean",  false},
    };

    initialized_ = true;
}

void OceanSceneContent::shutdown() {
    if (ebo_ != 0)     { glDeleteBuffers(1, &ebo_);       ebo_     = 0; }
    if (vbo_ != 0)     { glDeleteBuffers(1, &vbo_);       vbo_     = 0; }
    if (vao_ != 0)     { glDeleteVertexArrays(1, &vao_);  vao_     = 0; }
    if (program_ != 0) { glDeleteProgram(program_);       program_ = 0; }
    initialized_ = false;
}

void OceanSceneContent::update(float deltaTime) {
    time_ += deltaTime;
}

void OceanSceneContent::render(SceneRenderMode /*mode*/, Shader& /*shader*/) const {
    // OceanScenario calls renderOcean() directly; no render pass invokes this.
}

void OceanSceneContent::setFFTTextures(unsigned int displacementMap, unsigned int slopeMap) {
    fftDisplacementMap_ = displacementMap;
    fftSlopeMap_        = slopeMap;
}

void OceanSceneContent::setEnvironmentCubemap(unsigned int cubemapId) {
    environmentCubemap_ = cubemapId;
}

void OceanSceneContent::renderOcean() const {
    if (program_ == 0 || vao_ == 0) {
        return;
    }

    const GLboolean cullFaceEnabled = glIsEnabled(GL_CULL_FACE);
    if (cullFaceEnabled == GL_TRUE) {
        glDisable(GL_CULL_FACE);
    }

    glUseProgram(program_);

    // Matrices
    glUniformMatrix4fv(glGetUniformLocation(program_, "uView"),       1, GL_FALSE, glm::value_ptr(view_));
    glUniformMatrix4fv(glGetUniformLocation(program_, "uProjection"), 1, GL_FALSE, glm::value_ptr(projection_));

    // Lighting
    glUniform3fv(glGetUniformLocation(program_, "uSunDirection"), 1, glm::value_ptr(sunDirection_));
    glUniform3fv(glGetUniformLocation(program_, "uSunColor"),     1, glm::value_ptr(sunColor_));
    glUniform3fv(glGetUniformLocation(program_, "uAmbientColor"), 1, glm::value_ptr(ambientColor_));
    glUniform3fv(glGetUniformLocation(program_, "uCameraPos"),    1, glm::value_ptr(cameraPos_));

    // Adaptive tessellation
    glUniform1f(glGetUniformLocation(program_, "uTessLevel"),     tessLevel);
    glUniform1f(glGetUniformLocation(program_, "uMaxTessLevel"),  tessLevel * 8.0f);
    glUniform1f(glGetUniformLocation(program_, "uTessDistance"),  80.0f);

    // --- Wave field (video steps 1-4): single fBm loop ---
    glUniform1f(glGetUniformLocation(program_, "uWaveSharpness"), waveSharpness);
    glUniform1f(glGetUniformLocation(program_, "uTime"),      time_);

    glUniform1i(glGetUniformLocation(program_, "uFbmOctaves"),   fbmOctaves);
    glUniform1f(glGetUniformLocation(program_, "uFbmAmplitude"), fbmAmplitude);
    glUniform1f(glGetUniformLocation(program_, "uFbmFrequency"), fbmFrequency);
    glUniform1f(glGetUniformLocation(program_, "uFbmFreqScale"), fbmFreqScale);
    glUniform1f(glGetUniformLocation(program_, "uFbmAmpScale"),  fbmAmpScale);
    glUniform1f(glGetUniformLocation(program_, "uFbmSpeed"),     fbmSpeed);
    glUniform1f(glGetUniformLocation(program_, "uFbmDirection"), fbmDirection);
    glUniform1f(glGetUniformLocation(program_, "uWarpStrength"), warpStrength);

    // --- Per-pixel detail (step 5b) ---
    glUniform1i(glGetUniformLocation(program_, "uDetailOctaves"),   detailOctaves);
    glUniform1f(glGetUniformLocation(program_, "uDetailFrequency"), detailFrequency);
    glUniform1f(glGetUniformLocation(program_, "uDetailAmplitude"), detailAmplitude);
    glUniform1f(glGetUniformLocation(program_, "uDetailSpeed"),     detailSpeed);

    // --- Distance fog (step 6) ---
    glUniform1f(glGetUniformLocation(program_, "uFogDensity"),      fogDensity);
    glUniform1f(glGetUniformLocation(program_, "uFogHeightFactor"), fogHeightFactor);
    glUniform3fv(glGetUniformLocation(program_, "uFogColor"), 1, glm::value_ptr(fogColor));

    // --- Environment cubemap for reflections (step 5) ---
    if (environmentCubemap_ != 0) {
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_CUBE_MAP, environmentCubemap_);
        glUniform1i(glGetUniformLocation(program_, "uEnvironment"), 2);
    }

    glBindVertexArray(vao_);
    glDrawElements(GL_TRIANGLES, indexCount_, GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);

    if (environmentCubemap_ != 0) {
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    }
    glBindVertexArray(0);

    glUseProgram(0);

    if (cullFaceEnabled == GL_TRUE) {
        glEnable(GL_CULL_FACE);
    }
}

const std::vector<engine::runtime::SceneNodeInfo>& OceanSceneContent::sceneNodes() const {
    return nodes_;
}

std::vector<engine::runtime::InspectorEntry> OceanSceneContent::inspectorData(int nodeId) const {
    if (nodeId == 10) {
        return {
            {"Type",       "fBm fake water (GL_TRIANGLES)"},
            {"Grid",       std::to_string(kDefaultGridN) + " x " + std::to_string(kDefaultGridN) + " cells"},
            {"World size", std::to_string(static_cast<int>(kDefaultSize)) + " x " + std::to_string(static_cast<int>(kDefaultSize)) + " units"},
            {"fBm octaves", std::to_string(fbmOctaves)},
            {"Sharpness",  std::to_string(waveSharpness)},
        };
    }
    return {};
}

// ---------------------------------------------------------------------------
// Per-frame data upload
// ---------------------------------------------------------------------------

void OceanSceneContent::setFrameData(const glm::mat4& view,
                                     const glm::mat4& projection,
                                     const glm::vec3& cameraPos,
                                     const glm::vec3& sunDirection,
                                     const glm::vec3& sunColor,
                                     const glm::vec3& ambientColor,
                                     float time) {
    view_         = view;
    projection_   = projection;
    cameraPos_    = cameraPos;
    sunDirection_ = sunDirection;
    sunColor_     = sunColor;
    ambientColor_ = ambientColor;
    time_         = time;
}

// ---------------------------------------------------------------------------
// Private helpers
// ---------------------------------------------------------------------------

void OceanSceneContent::buildMesh() {
    constexpr int   N    = kDefaultGridN;
    constexpr float size = kDefaultSize;
    constexpr float step = size / static_cast<float>(N);
    constexpr float half = size / 2.0f;

    // Build (N+1)*(N+1) vertices in the XZ plane.
    std::vector<glm::vec2> vertices;
    vertices.reserve(static_cast<size_t>((N + 1) * (N + 1)));
    for (int row = 0; row <= N; ++row) {
        for (int col = 0; col <= N; ++col) {
            const float x = -half + static_cast<float>(col) * step;
            const float z = -half + static_cast<float>(row) * step;
            vertices.push_back({x, z});
        }
    }

    // Build N*N cells, 2 triangles per cell.
    std::vector<unsigned int> indices;
    indices.reserve(static_cast<size_t>(N * N * 6));
    for (int row = 0; row < N; ++row) {
        for (int col = 0; col < N; ++col) {
            const unsigned int p0 =  row      * (N + 1) + col;
            const unsigned int p1 =  row      * (N + 1) + col + 1;
            const unsigned int p2 = (row + 1) * (N + 1) + col + 1;
            const unsigned int p3 = (row + 1) * (N + 1) + col;

            indices.push_back(p0);
            indices.push_back(p1);
            indices.push_back(p2);

            indices.push_back(p0);
            indices.push_back(p2);
            indices.push_back(p3);
        }
    }
    indexCount_ = static_cast<int>(indices.size());

    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glGenBuffers(1, &ebo_);

    glBindVertexArray(vao_);

    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(vertices.size() * sizeof(glm::vec2)),
                 vertices.data(),
                 GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(glm::vec2), nullptr);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo_);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(indices.size() * sizeof(unsigned int)),
                 indices.data(),
                 GL_STATIC_DRAW);

    glBindVertexArray(0);
}

void OceanSceneContent::buildProgram() {
    program_ = buildOceanProgram();
}

}  // namespace engine::scene
