#include "engine/scene/ocean_fft_plan_content.h"
#include "engine/asset/asset_manager.h"

#include "engine/core/logger.h"
#include "engine/core/paths.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>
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
    const auto frag = engine::core::Paths::shader("scene/ocean_fft_plan.frag");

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
        engine::core::Logger::error(std::string("OceanFftPlanContent program link error: ") + log);
    }

    if (vs) glDeleteShader(vs);
    if (fs) glDeleteShader(fs);

    return prog;
}

// Builds one static tile mesh: (cells+1)^2 vertices + 2*cells^2 triangles in
// local coordinates [0, cells]^2. The VAO also wires the per-instance
// attributes (TileInstance) from the shared dynamic instance VBO.
void buildTileMesh(int cells,
                   unsigned int& vao,
                   unsigned int& vbo,
                   unsigned int& ebo,
                   unsigned int instanceVbo,
                   int& indexCount) {
    using TileInstance = OceanTileInstance;
    const int n = cells + 1;

    std::vector<glm::vec2> vertices;
    vertices.reserve(static_cast<size_t>(n * n));
    for (int row = 0; row < n; ++row) {
        for (int col = 0; col < n; ++col) {
            vertices.push_back({static_cast<float>(col), static_cast<float>(row)});
        }
    }

    std::vector<unsigned int> indices;
    indices.reserve(static_cast<size_t>(cells * cells * 6));
    for (int row = 0; row < cells; ++row) {
        for (int col = 0; col < cells; ++col) {
            const unsigned int bl = static_cast<unsigned int>(row * n + col);
            const unsigned int br = bl + 1;
            const unsigned int tr = bl + static_cast<unsigned int>(n) + 1;
            const unsigned int tl = bl + static_cast<unsigned int>(n);
            indices.push_back(bl);
            indices.push_back(br);
            indices.push_back(tr);
            indices.push_back(bl);
            indices.push_back(tr);
            indices.push_back(tl);
        }
    }
    indexCount = static_cast<int>(indices.size());

    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glGenBuffers(1, &ebo);

    glBindVertexArray(vao);

    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(vertices.size() * sizeof(glm::vec2)),
                 vertices.data(),
                 GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(glm::vec2), nullptr);

    // Per-instance attributes from the shared dynamic buffer.
    glBindBuffer(GL_ARRAY_BUFFER, instanceVbo);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(TileInstance),
                          reinterpret_cast<void*>(0));  // originX, originZ
    glVertexAttribDivisor(1, 1);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(TileInstance),
                          reinterpret_cast<void*>(8));  // size, level
    glVertexAttribDivisor(2, 1);
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, sizeof(TileInstance),
                          reinterpret_cast<void*>(16));  // edgeMaskX0, edgeMaskX1
    glVertexAttribDivisor(3, 1);
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 2, GL_FLOAT, GL_FALSE, sizeof(TileInstance),
                          reinterpret_cast<void*>(24));  // edgeMaskZ0, edgeMaskZ1
    glVertexAttribDivisor(4, 1);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(indices.size() * sizeof(unsigned int)),
                 indices.data(),
                 GL_STATIC_DRAW);

    glBindVertexArray(0);
}

}  // namespace

// ---------------------------------------------------------------------------
// ISceneContent interface
// ---------------------------------------------------------------------------

void OceanFftPlanContent::initialize(engine::asset::AssetManager& assetManager) {
    if (initialized_) {
        return;
    }
    buildTileGrids();
    buildProgram();
    // Linear density data, not an sRGB color map. The asset manager owns it.
    foamDetailTex_ = assetManager.loadTexture("ocean.foam_detail",
        {engine::core::Paths::texture("ocean/foam_detail.png"), false}).id;
    if (glfwExtensionSupported("GL_EXT_texture_filter_anisotropic") ||
        glfwExtensionSupported("GL_ARB_texture_filter_anisotropic")) {
        // The bundled GL loader predates the core 4.6 anisotropy constants.
        constexpr GLenum maxAnisotropy = 0x84FF;
        constexpr GLenum textureAnisotropy = 0x84FE;
        float maximum = 1.0f;
        glGetFloatv(maxAnisotropy, &maximum);
        glTextureParameterf(foamDetailTex_, textureAnisotropy,
                            (std::min)(maximum, 8.0f));
    }

    nodes_ = {
        {1, "Camera",             "Fly camera",                       false},
        {2, "Directional Sun",    "Day-night lighting rig",           false},
        {3, "Skybox / Environment", "Blended cubemap background",     false},
        {10, "Ocean Plane",       "Quadtree LOD ocean (FFT displacement)", false},
    };

    initialized_ = true;
}

void OceanFftPlanContent::shutdown() {
    for (unsigned int id : {ebo17_, vbo17_, ebo33_, vbo33_, instanceVbo_}) {
        if (id != 0) { glDeleteBuffers(1, &id); }
    }
    for (unsigned int id : {vao17_, vao33_}) {
        if (id != 0) { glDeleteVertexArrays(1, &id); }
    }
    ebo17_ = vbo17_ = ebo33_ = vbo33_ = instanceVbo_ = 0;
    vao17_ = vao33_ = 0;
    foamDetailTex_ = 0;
    if (program_ != 0) { glDeleteProgram(program_);       program_ = 0; }
    tiles_.clear();
    tileCount_ = 0;
    initialized_ = false;
}

void OceanFftPlanContent::update(float deltaTime) {
    time_ += deltaTime;
}

void OceanFftPlanContent::render(SceneRenderMode /*mode*/, Shader& /*shader*/) const {
    // The scenario calls renderOcean() directly; no render pass invokes this.
}

void OceanFftPlanContent::setFoamGrids(const glm::vec3 grids[4]) {
    for (int i = 0; i < 4; ++i) foamGrids_[i] = grids[i];
}

void OceanFftPlanContent::setOceanSimulationData(unsigned int displacementFoam,
                                                 unsigned int slopeData,
                                                 unsigned int foamData,
                                                 const float cascadeLengths[4],
                                                 const float displacementWeights[4],
                                                 const float slopeWeights[4]) {
    displacementFoamTex_ = displacementFoam;
    slopeDataTex_        = slopeData;
    foamDataTex_         = foamData;
    for (int i = 0; i < 4; ++i) {
        cascadeLength_[i]      = cascadeLengths[i];
        displacementWeight_[i] = displacementWeights[i];
        slopeWeight_[i]        = slopeWeights[i];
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

void OceanFftPlanContent::setEnvironmentCubemap(unsigned int cubemapId, unsigned int nextCubemapId, float blend) {
    environmentCubemap_ = cubemapId;
    nextEnvironmentCubemap_ = nextCubemapId;
    environmentBlend_ = blend;
    if (cubemapId != 0) {
        // Compute the top mip level from the base width so reflection LOD
        // never samples out of range (plan section 39: lod = roughness *
        // maxMip). GL_TEXTURE_MAX_LEVEL defaults to 1000 and is not usable.
        // Use the texture-object query (GL 4.5): glGetTexLevelParameteriv
        // rejects GL_TEXTURE_CUBE_MAP as a target (only the *_POSITIVE_* face
        // enums are accepted) and would raise GL_INVALID_ENUM every frame,
        // leaving maxEnvironmentMip_ stuck at its default.
        GLint w = 0;
        glGetTextureLevelParameteriv(cubemapId, 0, GL_TEXTURE_WIDTH, &w);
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
    if (program_ == 0 || tileCount_ <= 0) {
        return;
    }

    const GLboolean cullFaceEnabled = glIsEnabled(GL_CULL_FACE);
    if (cullFaceEnabled == GL_TRUE) {
        glDisable(GL_CULL_FACE);
    }

    glUseProgram(program_);

    glUniformMatrix4fv(glGetUniformLocation(program_, "uView"),       1, GL_FALSE, glm::value_ptr(view_));
    glUniformMatrix4fv(glGetUniformLocation(program_, "uProjection"), 1, GL_FALSE, glm::value_ptr(projection_));

    glUniform3fv(glGetUniformLocation(program_, "uSunDirection"), 1, glm::value_ptr(sunDirection_));
    glUniform3fv(glGetUniformLocation(program_, "uSunColor"),     1, glm::value_ptr(sunColor_));
    glUniform3fv(glGetUniformLocation(program_, "uCameraPos"),    1, glm::value_ptr(cameraPos_));

    // Phase 12 water shading params (plan section 42).
    glUniform1f(glGetUniformLocation(program_, "uNormalStrength"),      normalStrength);
    glUniform1f(glGetUniformLocation(program_, "uRoughness"),           roughness);
    glUniform1f(glGetUniformLocation(program_, "uSunGlintSharpness"),    sunGlintSharpness);
    glUniform1f(glGetUniformLocation(program_, "uEnvironmentStrength"), environmentStrength);
    glUniform1f(glGetUniformLocation(program_, "uFogDensity"),          fogDensity);
    glUniform1f(glGetUniformLocation(program_, "uViewScatterStrength"), viewScatterStrength);
    glUniform1f(glGetUniformLocation(program_, "uLightScatterStrength"), lightScatterStrength);
    glUniform3fv(glGetUniformLocation(program_, "uAbsorption"), 1, glm::value_ptr(absorption));
    glUniform1f(glGetUniformLocation(program_, "uTransmissionStrength"), transmissionStrength);
    glUniform1f(glGetUniformLocation(program_, "uWaterDepth"), waterDepth);
    glUniform1f(glGetUniformLocation(program_, "uBubbleDensity"),       bubbleDensity);
    glUniform3fv(glGetUniformLocation(program_, "uBubbleColor"),   1, glm::value_ptr(bubbleColor));
    glUniform3fv(glGetUniformLocation(program_, "uWaterScatterColor"), 1, glm::value_ptr(waterScatterColor));
    glUniform1f(glGetUniformLocation(program_, "uFoamStrength"),       foamStrength);
    glBindTextureUnit(5, foamDetailTex_);
    glUniform1i(glGetUniformLocation(program_, "uFoamDetail"), 5);
    glUniform3fv(glGetUniformLocation(program_, "uFoamColor"),    1, glm::value_ptr(foamColor));
    // Phase 2 P4: foam mip bias clamped to [-2, 0] — negative keeps the
    // sparse far-field foam visible; positive would re-dilute it.
    glUniform1f(glGetUniformLocation(program_, "uFoamMipBias"),
                (std::clamp)(foamMipBias, -2.0f, 0.0f));
    // Phase 3 P5: aged-tint scale; P8: foam micro-normal grain params.
    glUniform1f(glGetUniformLocation(program_, "uFoamOldColorScale"), foamOldColorScale);
    glUniform1f(glGetUniformLocation(program_, "uFoamNormalStrength"), foamNormalStrength);
    glUniform1f(glGetUniformLocation(program_, "uFoamNormalFadeStart"), foamNormalFadeStart);
    glUniform1f(glGetUniformLocation(program_, "uFoamNormalFadeEnd"),   foamNormalFadeEnd);
    // Banding fix A2: two-layer world-space foam intensity variation.
    glUniform1f(glGetUniformLocation(program_, "uFoamVariationScale"),    foamVariationScale);
    glUniform1f(glGetUniformLocation(program_, "uFoamVariationScale2"),   foamVariationScale2);
    glUniform1f(glGetUniformLocation(program_, "uFoamVariationStrength"), foamVariationStrength);
    // Emergence modulation: world-space time-drifting noise, breaks the
    // synchronized crest-foam breathing.
    glUniform1f(glGetUniformLocation(program_, "uMaxEnvironmentMip"),  maxEnvironmentMip_);
    glUniform1i(glGetUniformLocation(program_, "uDebugMode"),          debugShadingMode);
    glActiveTexture(GL_TEXTURE4);
    glBindTexture(GL_TEXTURE_CUBE_MAP, nextEnvironmentCubemap_);
    glUniform1i(glGetUniformLocation(program_, "uEnvironmentNext"), 4);
    glUniform1f(glGetUniformLocation(program_, "uEnvironmentBlend"), environmentBlend_);

    // Quadtree LOD + debug-wave knobs.
    glUniform1f(glGetUniformLocation(program_, "uTime"),          time_ * timeScale);
    glUniform1i(glGetUniformLocation(program_, "uDebugWaves"),    debugWaves);
    glUniform1f(glGetUniformLocation(program_, "uDebugAmp"),      debugAmp);
    glUniform1f(glGetUniformLocation(program_, "uDebugFreq"),     debugFreq);
    glUniform2f(glGetUniformLocation(program_, "uDebugDir"),      debugDir.x, debugDir.y);
    glUniform1f(glGetUniformLocation(program_, "uLodGridCells"),  static_cast<float>(lodGridCells));
    glUniform1i(glGetUniformLocation(program_, "uLodMorphEnabled"), lodMorphEnabled ? 1 : 0);
    glUniform1f(glGetUniformLocation(program_, "uLodMorphRange"), lodMorphRange);
    // R7: altitude-aware distance metric (shared by vert mipLod/fade + frag fades).
    glUniform1f(glGetUniformLocation(program_, "uLodAltitudeBlend"), lodAltitudeBlend);

    // Phase 8a/8c: FFT displacement + slope + foam sampling (texture units
    // 1, 2 and 3; unit 0 is the environment cubemap below).
    if (displacementFoamTex_ != 0 && slopeDataTex_ != 0 && foamDataTex_ != 0) {
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D_ARRAY, displacementFoamTex_);
        glUniform1i(glGetUniformLocation(program_, "uDisplacementFoam"), 1);
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D_ARRAY, slopeDataTex_);
        glUniform1i(glGetUniformLocation(program_, "uSlopeData"), 2);
        glActiveTexture(GL_TEXTURE3);
        glBindTexture(GL_TEXTURE_2D_ARRAY, foamDataTex_);
        glUniform1i(glGetUniformLocation(program_, "uFoamData"), 3);
        glUniform3fv(glGetUniformLocation(program_, "uFoamGrid"), 4, glm::value_ptr(foamGrids_[0]));
        glUniform1fv(glGetUniformLocation(program_, "uCascadeLength"), 4, cascadeLength_);
        glUniform1fv(glGetUniformLocation(program_, "uCascadeWeight"), 4, displacementWeight_);
        glUniform1f(glGetUniformLocation(program_, "uDisplacementScale"), displacementScale);
        glUniform1fv(glGetUniformLocation(program_, "uSlopeWeight"), 4, slopeWeight_);
        glUniform1f(glGetUniformLocation(program_, "uFoamBias"), foamBias_);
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

    // Upload the per-frame quadtree tile list (24 B * tileCount) and draw all
    // tiles instanced in a single call. Both tile grids share the same vertex
    // attribute layout, so only the VAO/EBO index count differ.
    const int cells = lodGridCells == 32 ? 32 : 16;
    const unsigned int vao = (cells == 32) ? vao33_ : vao17_;
    const int indexCount  = (cells == 32) ? indexCount33_ : indexCount17_;
    if (vao == 0 || indexCount <= 0) {
        glUseProgram(0);
        if (cullFaceEnabled == GL_TRUE) { glEnable(GL_CULL_FACE); }
        return;
    }

    glBindBuffer(GL_ARRAY_BUFFER, instanceVbo_);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(tiles_.size()) * sizeof(OceanTileInstance),
                 tiles_.data(),
                 GL_DYNAMIC_DRAW);

    glBindVertexArray(vao);
    glDrawElementsInstanced(GL_TRIANGLES, indexCount, GL_UNSIGNED_INT, nullptr,
                            static_cast<GLsizei>(tiles_.size()));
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

    // Fixed world-space quadtree: the mesh itself never moves. The camera
    // only drives which tiles are subdivided (near = small tiles, far = big
    // tiles), so there is no "plate following the camera" anymore.
    buildTileList(cameraPos);
}

const std::vector<engine::runtime::SceneNodeInfo>& OceanFftPlanContent::sceneNodes() const {
    return nodes_;
}

std::vector<engine::runtime::InspectorEntry> OceanFftPlanContent::inspectorData(int nodeId) const {
    if (nodeId == 10) {
        const long long vertexCount = static_cast<long long>(tileCount_) *
                                      static_cast<long long>(lodGridCells + 1) *
                                      static_cast<long long>(lodGridCells + 1);
        return {
            {"Type",       "Ocean Quadtree LOD (FFT displacement)"},
            {"Tiles",      std::to_string(tileCount_)},
            {"Vertices",   std::to_string(vertexCount)},
            {"LOD factor", std::to_string(lodDistanceFactor) + " (min tile " +
                           std::to_string(static_cast<int>(kMinTileSize)) + "m)"},
            {"Tile grid",  std::to_string(lodGridCells) + " x " + std::to_string(lodGridCells) +
                           " cells per tile"},
            {"World size", std::to_string(static_cast<int>(kRootSize)) + " x " +
                           std::to_string(static_cast<int>(kRootSize)) + " units"},
        };
    }
    return {};
}

// ---------------------------------------------------------------------------
// Private helpers
// ---------------------------------------------------------------------------

void OceanFftPlanContent::buildTileGrids() {
    glGenBuffers(1, &instanceVbo_);
    // Sized per frame in renderOcean(); a zero-size allocation here keeps
    // glVertexAttribPointer bindings valid before the first frame.
    glBindBuffer(GL_ARRAY_BUFFER, instanceVbo_);
    glBufferData(GL_ARRAY_BUFFER, 0, nullptr, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    buildTileMesh(16, vao17_, vbo17_, ebo17_, instanceVbo_, indexCount17_);
    buildTileMesh(32, vao33_, vbo33_, ebo33_, instanceVbo_, indexCount33_);
}

void OceanFftPlanContent::buildTileList(const glm::vec3& cameraPos) {
    tiles_.clear();
    // Clamp the LOD window center back into the world rect so the ocean
    // never disappears when the camera leaves the ±8km region.
    const float cx = glm::clamp(cameraPos.x, kRootOrigin, -kRootOrigin);
    const float cz = glm::clamp(cameraPos.z, kRootOrigin, -kRootOrigin);
    // R7: altitude-aware distance metric — the vertical offset enters the
    // squared distance, so a high camera stops over-subdividing the ground
    // directly below it. visit() and tileLevelAt() MUST use the same value.
    const float camY       = lodAltitudeBlend * (std::max)(cameraPos.y, 0.0f);
    const float altitudeSq = camY * camY;
    visit(kRootOrigin, kRootOrigin, kRootSize, kMaxLevel, cx, cz, altitudeSq);

    // Second pass: for each tile edge, look up the LOD level of the tile
    // just outside that edge (deterministic descent, same predicate as
    // visit()). Note: level DECREASES as tiles get finer (root = kMaxLevel,
    // 8m tile = 0), so a COARSER neighbour has level > level. Mark the edge
    // for morphing only then — the finer side snaps onto the coarser grid so
    // both sides sample identical displacement. Same-level shared edges keep
    // mask 0 and stay seamless on the fine grid.
    for (auto& t : tiles_) {
        const int level = static_cast<int>(t.level);
        const float half = t.size * 0.5f;
        const float eps  = t.size * 0.005f;  // nudge past the boundary
        t.edgeMaskX0 = tileLevelAt(t.originX - eps, t.originZ + half, cx, cz, altitudeSq) > level ? 1.0f : 0.0f;
        t.edgeMaskX1 = tileLevelAt(t.originX + t.size + eps, t.originZ + half, cx, cz, altitudeSq) > level ? 1.0f : 0.0f;
        t.edgeMaskZ0 = tileLevelAt(t.originX + half, t.originZ - eps, cx, cz, altitudeSq) > level ? 1.0f : 0.0f;
        t.edgeMaskZ1 = tileLevelAt(t.originX + half, t.originZ + t.size + eps, cx, cz, altitudeSq) > level ? 1.0f : 0.0f;
    }
    tileCount_ = static_cast<int>(tiles_.size());
}

void OceanFftPlanContent::visit(float ox,
                                float oz,
                                float size,
                                int level,
                                float cx,
                                float cz,
                                float altitudeSq) {
    const float half = size * 0.5f;
    const float cxx  = ox + half;
    const float czz  = oz + half;
    const float dx   = cxx - cx;
    const float dz   = czz - cz;
    // Effective squared distance: horizontal + altitude (R7). The far-plane
    // cull below keeps the HORIZONTAL distance (it bounds world coverage).
    const float dSq = dx * dx + dz * dz + altitudeSq;

    // Conservative far-plane culling (tile half-diagonal margin).
    const float reach = kOceanFarPlane + 0.70710678f * size;
    const float horizSq = dx * dx + dz * dz;
    if (horizSq > reach * reach) {
        return;
    }

    // Subdivide while the tile center is closer than size * k and the tile
    // is above the minimum size. Restricted-quadtree property: for k >= 2
    // neighbouring tiles never differ by more than one level, so no
    // adjacency fix-up pass is needed.
    if (size > kMinTileSize &&
        dSq < (size * lodDistanceFactor) * (size * lodDistanceFactor)) {
        const float s2 = size * 0.5f;
        visit(ox,      oz,      s2, level - 1, cx, cz, altitudeSq);
        visit(ox + s2, oz,      s2, level - 1, cx, cz, altitudeSq);
        visit(ox,      oz + s2, s2, level - 1, cx, cz, altitudeSq);
        visit(ox + s2, oz + s2, s2, level - 1, cx, cz, altitudeSq);
        return;
    }

    tiles_.push_back({ox, oz, size, static_cast<float>(level), 0.0f, 0.0f, 0.0f, 0.0f});
}

// Level of the tile containing (x, z), decided by the SAME predicate as
// visit() (tile-center distance < size*k, with the same R7 altitude term).
// The neighbour's level can only differ by one (restricted quadtree), so
// comparing against `level` is enough — no need to handle larger gaps.
int OceanFftPlanContent::tileLevelAt(float x, float z, float cx, float cz,
                                     float altitudeSq) const {
    float ox = kRootOrigin, oz = kRootOrigin;
    float size = kRootSize;
    int level = kMaxLevel;
    while (size > kMinTileSize) {
        const float cxx = ox + size * 0.5f;
        const float czz = oz + size * 0.5f;
        const float dx = cxx - cx, dz = czz - cz;
        const float dSq = dx * dx + dz * dz + altitudeSq;
        if (dSq >= (size * lodDistanceFactor) * (size * lodDistanceFactor)) {
            break;
        }
        const float s2 = size * 0.5f;
        if (x >= ox + s2) { ox += s2; }
        if (z >= oz + s2) { oz += s2; }
        size = s2;
        --level;
    }
    return level;
}

void OceanFftPlanContent::buildProgram() {
    program_ = buildPlanProgram();
}

}  // namespace engine::scene
