#include "engine/scene/ocean_fft_plan_content.h"

#include "engine/core/logger.h"
#include "engine/core/paths.h"

#include <glad/glad.h>
#include <glm/gtc/type_ptr.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <cmath>

namespace engine::scene {

// ---------------------------------------------------------------------------
// Private compilation helpers
// ---------------------------------------------------------------------------

namespace {

std::string readFile(const std::filesystem::path& path) {
    std::ifstream file(path);
    if (!file.is_open()) {
        engine::core::Logger::error("OceanFftPlanContent: cannot open shader: " + path.string());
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
            std::string("OceanFftPlanContent shader compile error [") + path.filename().string() + "]: " + log);
    }
    return id;
}

unsigned int buildPlanProgram() {
    const auto vert = engine::core::Paths::shader("scene/ocean_fft_plan.vert");
    const auto tesc = engine::core::Paths::shader("scene/ocean_fft_plan.tesc");
    const auto tese = engine::core::Paths::shader("scene/ocean_fft_plan.tese");
    const auto frag = engine::core::Paths::shader("scene/ocean_fft_plan.frag");

    const unsigned int vs   = compileStage(vert, GL_VERTEX_SHADER);
    const unsigned int tcs  = compileStage(tesc, GL_TESS_CONTROL_SHADER);
    const unsigned int tes  = compileStage(tese, GL_TESS_EVALUATION_SHADER);
    const unsigned int fs   = compileStage(frag, GL_FRAGMENT_SHADER);

    unsigned int prog = glCreateProgram();
    if (vs)  glAttachShader(prog, vs);
    if (tcs) glAttachShader(prog, tcs);
    if (tes) glAttachShader(prog, tes);
    if (fs)  glAttachShader(prog, fs);
    glLinkProgram(prog);

    int ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(prog, sizeof(log), nullptr, log);
        engine::core::Logger::error(std::string("OceanFftPlanContent program link error: ") + log);
    }

    if (vs)  glDeleteShader(vs);
    if (tcs) glDeleteShader(tcs);
    if (tes) glDeleteShader(tes);
    if (fs)  glDeleteShader(fs);

    return prog;
}

}  // namespace

// ---------------------------------------------------------------------------
// ISceneContent interface
// ---------------------------------------------------------------------------

void OceanFftPlanContent::initialize(engine::asset::AssetManager& /*assetManager*/) {
    if (initialized_) {
        return;
    }
    buildMesh();
    buildProgram();

    nodes_ = {
        {1, "Camera",             "Fly camera",                       false},
        {2, "Directional Sun",    "Day-night lighting rig",           false},
        {3, "Skybox / Environment", "Blended cubemap background",     false},
        {10, "Ocean Plane",       "Flat patch (FFT displacement later)", false},
    };

    initialized_ = true;
}

void OceanFftPlanContent::shutdown() {
    if (ebo_ != 0)     { glDeleteBuffers(1, &ebo_);       ebo_     = 0; }
    if (vbo_ != 0)     { glDeleteBuffers(1, &vbo_);       vbo_     = 0; }
    if (vao_ != 0)     { glDeleteVertexArrays(1, &vao_);  vao_     = 0; }
    if (program_ != 0) { glDeleteProgram(program_);       program_ = 0; }
    initialized_ = false;
}

void OceanFftPlanContent::update(float deltaTime) {
    time_ += deltaTime;
}

void OceanFftPlanContent::render(SceneRenderMode /*mode*/, Shader& /*shader*/) const {
    // The scenario calls renderOcean() directly; no render pass invokes this.
}

void OceanFftPlanContent::setOceanSimulationData(unsigned int displacementFoam,
                                                 unsigned int slopeData,
                                                 const float cascadeLengths[4],
                                                 const float displacementWeights[4],
                                                 const float slopeWeights[4],
                                                 const float foamWeights[4]) {
    displacementFoamTex_ = displacementFoam;
    slopeDataTex_        = slopeData;
    for (int i = 0; i < 4; ++i) {
        cascadeLength_[i]      = cascadeLengths[i];
        displacementWeight_[i] = displacementWeights[i];
        slopeWeight_[i]        = slopeWeights[i];
        foamWeight_[i]         = foamWeights[i];
    }
}

void OceanFftPlanContent::setCascadeFades(const float dispFadeStart[4],
                                          const float dispFadeEnd[4],
                                          const float normalFadeStart[4],
                                          const float normalFadeEnd[4]) {
    for (int i = 0; i < 4; ++i) {
        dispFadeStart_[i]   = dispFadeStart[i];
        dispFadeEnd_[i]     = dispFadeEnd[i];
        normalFadeStart_[i] = normalFadeStart[i];
        normalFadeEnd_[i]   = normalFadeEnd[i];
    }
}

void OceanFftPlanContent::setViewportSize(int width, int height) {
    viewportWidth_  = width  > 0 ? width  : 1;
    viewportHeight_ = height > 0 ? height : 1;
}

void OceanFftPlanContent::setEnvironmentCubemap(unsigned int cubemapId) {
    environmentCubemap_ = cubemapId;
    if (cubemapId != 0) {
        // Compute the top mip level from the base width so reflection LOD
        // never samples out of range (plan section 39: lod = roughness *
        // maxMip). GL_TEXTURE_MAX_LEVEL defaults to 1000 and is not usable.
        glBindTexture(GL_TEXTURE_CUBE_MAP, cubemapId);
        GLint w = 0;
        glGetTexLevelParameteriv(GL_TEXTURE_CUBE_MAP, 0, GL_TEXTURE_WIDTH, &w);
        glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
        if (w > 0) {
            int levels = 1;
            while ((w >> levels) > 0) {
                ++levels;
            }
            maxEnvironmentMip_ = static_cast<float>(levels - 1);
        }
    }
}

void OceanFftPlanContent::renderOcean() const {
    if (program_ == 0 || vao_ == 0) {
        return;
    }

    const GLboolean cullFaceEnabled = glIsEnabled(GL_CULL_FACE);
    if (cullFaceEnabled == GL_TRUE) {
        glDisable(GL_CULL_FACE);
    }

    glUseProgram(program_);

    // REQUIRED for tessellation: the mesh is one quad patch per grid cell
    // (4 control points, see buildMesh). OpenGL's default is 3 (triangle
    // patches); without this the TCS layout(vertices=4) out reads out of
    // bounds and the patch geometry is torn into filament cracks.
    glPatchParameteri(GL_PATCH_VERTICES, 4);

    glUniformMatrix4fv(glGetUniformLocation(program_, "uView"),       1, GL_FALSE, glm::value_ptr(view_));
    glUniformMatrix4fv(glGetUniformLocation(program_, "uProjection"), 1, GL_FALSE, glm::value_ptr(projection_));
    glUniform3fv(glGetUniformLocation(program_, "uOceanOrigin"), 1, glm::value_ptr(oceanOrigin_));

    glUniform3fv(glGetUniformLocation(program_, "uSunDirection"), 1, glm::value_ptr(sunDirection_));
    glUniform3fv(glGetUniformLocation(program_, "uSunColor"),     1, glm::value_ptr(sunColor_));
    glUniform3fv(glGetUniformLocation(program_, "uCameraPos"),    1, glm::value_ptr(cameraPos_));

    // Phase 12 water shading params (plan section 42).
    glUniform1f(glGetUniformLocation(program_, "uNormalStrength"),      normalStrength);
    glUniform1f(glGetUniformLocation(program_, "uRoughness"),           roughness);
    glUniform1f(glGetUniformLocation(program_, "uEnvironmentStrength"), environmentStrength);
    glUniform1f(glGetUniformLocation(program_, "uSpecNormalStrength"),  specNormalStrength);
    glUniform1f(glGetUniformLocation(program_, "uFogDensity"),          fogDensity);
    glUniform1f(glGetUniformLocation(program_, "uViewScatterStrength"), viewScatterStrength);
    glUniform1f(glGetUniformLocation(program_, "uLightScatterStrength"), lightScatterStrength);
    glUniform3fv(glGetUniformLocation(program_, "uAbsorption"), 1, glm::value_ptr(absorption));
    glUniform1f(glGetUniformLocation(program_, "uTransmissionStrength"), transmissionStrength);
    glUniform1f(glGetUniformLocation(program_, "uBubbleDensity"),       bubbleDensity);
    glUniform3fv(glGetUniformLocation(program_, "uBubbleColor"),   1, glm::value_ptr(bubbleColor));
    glUniform3fv(glGetUniformLocation(program_, "uWaterScatterColor"), 1, glm::value_ptr(waterScatterColor));
    glUniform1f(glGetUniformLocation(program_, "uFoamStrength"),       foamStrength);
    glUniform3fv(glGetUniformLocation(program_, "uFoamColor"),    1, glm::value_ptr(foamColor));
    glUniform1f(glGetUniformLocation(program_, "uFoamRoughnessAdd"),   foamRoughnessAdd);
    glUniform1f(glGetUniformLocation(program_, "uMaxEnvironmentMip"),  maxEnvironmentMip_);
    glUniform1i(glGetUniformLocation(program_, "uDebugMode"),          debugShadingMode);

    // Tessellation + debug-wave knobs.
    glUniform1f(glGetUniformLocation(program_, "uTessLevel"),     tessLevel);
    glUniform1f(glGetUniformLocation(program_, "uMaxTessLevel"),  maxTessLevel);
    glUniform1f(glGetUniformLocation(program_, "uTessDistance"),  tessDistance);
    glUniform1f(glGetUniformLocation(program_, "uTime"),          time_ * timeScale);
    glUniform1i(glGetUniformLocation(program_, "uDebugWaves"),    debugWaves);
    glUniform1f(glGetUniformLocation(program_, "uDebugAmp"),      debugAmp);
    glUniform1f(glGetUniformLocation(program_, "uDebugFreq"),     debugFreq);
    glUniform2f(glGetUniformLocation(program_, "uDebugDir"),      debugDir.x, debugDir.y);

    // Phase 8a/8c: FFT displacement + slope sampling (texture units 1 and 2;
    // unit 0 is the environment cubemap below).
    if (displacementFoamTex_ != 0 && slopeDataTex_ != 0) {
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D_ARRAY, displacementFoamTex_);
        glUniform1i(glGetUniformLocation(program_, "uDisplacementFoam"), 1);
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D_ARRAY, slopeDataTex_);
        glUniform1i(glGetUniformLocation(program_, "uSlopeData"), 2);
        glUniform1fv(glGetUniformLocation(program_, "uCascadeLength"), 4, cascadeLength_);
        glUniform1fv(glGetUniformLocation(program_, "uCascadeWeight"), 4, displacementWeight_);
        glUniform1fv(glGetUniformLocation(program_, "uSlopeWeight"), 4, slopeWeight_);
        glUniform1fv(glGetUniformLocation(program_, "uFoamWeight"), 4, foamWeight_);
        glUniform1f(glGetUniformLocation(program_, "uFoamBias"), foamBias_);
        glUniform1f(glGetUniformLocation(program_, "uFoamAdvection"), foamAdvection_);
        glUniform1f(glGetUniformLocation(program_, "uFoamCrestGate"), foamCrestGate_);
        glUniform1f(glGetUniformLocation(program_, "uSigmaTotal"), sigmaTotal_);
        // Phase 8b: distance fades + viewport height (mip selection).
        glUniform1fv(glGetUniformLocation(program_, "uDispFadeStart"), 4, dispFadeStart_);
        glUniform1fv(glGetUniformLocation(program_, "uDispFadeEnd"), 4, dispFadeEnd_);
        glUniform1fv(glGetUniformLocation(program_, "uNormalFadeStart"), 4, normalFadeStart_);
        glUniform1fv(glGetUniformLocation(program_, "uNormalFadeEnd"), 4, normalFadeEnd_);
        glUniform1f(glGetUniformLocation(program_, "uViewportHeight"),
                    static_cast<float>(viewportHeight_));
        int enabled[4];
        for (int i = 0; i < 4; ++i) {
            enabled[i] = cascadeEnabled[i] ? 1 : 0;
        }
        glUniform1iv(glGetUniformLocation(program_, "uCascadeEnabled"), 4, enabled);
    }

    if (environmentCubemap_ != 0) {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_CUBE_MAP, environmentCubemap_);
        glUniform1i(glGetUniformLocation(program_, "uEnvironment"), 0);
    }

    glBindVertexArray(vao_);
    glDrawElements(GL_PATCHES, indexCount_, GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);

    if (environmentCubemap_ != 0) {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    }
    glBindVertexArray(0);

    glUseProgram(0);

    if (cullFaceEnabled == GL_TRUE) {
        glEnable(GL_CULL_FACE);
    }
}

void OceanFftPlanContent::setFrameData(const glm::mat4& view,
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

    // Camera-following patch origin (plan section 32): snap to the grid so
    // the mesh does not visually slide under the camera between snap steps.
    oceanOrigin_.x = std::floor(cameraPos.x / kSnapSize) * kSnapSize;
    oceanOrigin_.z = std::floor(cameraPos.z / kSnapSize) * kSnapSize;
}

const std::vector<engine::runtime::SceneNodeInfo>& OceanFftPlanContent::sceneNodes() const {
    return nodes_;
}

std::vector<engine::runtime::InspectorEntry> OceanFftPlanContent::inspectorData(int nodeId) const {
    if (nodeId == 10) {
        return {
            {"Type",       "Ocean FFT (Plan) — Phase 0 skeleton"},
            {"Grid",       std::to_string(kGridN) + " x " + std::to_string(kGridN) + " cells"},
            {"World size", std::to_string(static_cast<int>(kSize)) + " x " + std::to_string(static_cast<int>(kSize)) + " units"},
            {"Status",     "Flat patch; FFT pipeline not yet connected"},
        };
    }
    return {};
}

// ---------------------------------------------------------------------------
// Private helpers
// ---------------------------------------------------------------------------

void OceanFftPlanContent::buildMesh() {
    constexpr int   N    = kGridN;
    constexpr float size = kSize;
    constexpr float step = size / static_cast<float>(N);
    constexpr float half = size / 2.0f;

    // (N+1)*(N+1) vertices in the XZ plane, centered on origin.
    std::vector<glm::vec2> vertices;
    vertices.reserve(static_cast<size_t>((N + 1) * (N + 1)));
    for (int row = 0; row <= N; ++row) {
        for (int col = 0; col <= N; ++col) {
            const float x = -half + static_cast<float>(col) * step;
            const float z = -half + static_cast<float>(row) * step;
            vertices.push_back({x, z});
        }
    }

    // Each grid cell becomes ONE quad patch with 4 control points
    // (GL_PATCHES, layout(vertices=4) out). Control point ordering matches
    // the TES assumption:
    //   p0 = bottom-left, p1 = bottom-right, p2 = top-right, p3 = top-left
    std::vector<unsigned int> indices;
    indices.reserve(static_cast<size_t>(N * N * 4));
    for (int row = 0; row < N; ++row) {
        for (int col = 0; col < N; ++col) {
            const unsigned int p0 =  row      * (N + 1) + col;      // bottom-left
            const unsigned int p1 =  row      * (N + 1) + col + 1;  // bottom-right
            const unsigned int p2 = (row + 1) * (N + 1) + col + 1;  // top-right
            const unsigned int p3 = (row + 1) * (N + 1) + col;      // top-left

            indices.push_back(p0);
            indices.push_back(p1);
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

void OceanFftPlanContent::buildProgram() {
    program_ = buildPlanProgram();
}

}  // namespace engine::scene
