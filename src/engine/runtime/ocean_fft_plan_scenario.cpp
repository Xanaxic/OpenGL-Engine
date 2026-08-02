#include "engine/runtime/ocean_fft_plan_scenario.h"

#include "engine/asset/asset_manager.h"
#include "engine/renderer/framebuffer.h"
#include "engine/renderer/render_context.h"
#include "engine/scene/ocean_fft_plan_content.h"

#include "camera.h"

#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>

namespace engine::runtime {

OceanFftPlanScenario::OceanFftPlanScenario(engine::asset::AssetManager& assetManager)
    : assetManager_(assetManager),
      environmentRenderer_(assetManager) {}

const char* OceanFftPlanScenario::getName() const {
    return "Ocean FFT (Plan)";
}

void OceanFftPlanScenario::onAttach() {
    time_       = 0.0f;
    firstFrame_ = true;
    environmentState_.forceRecalculate();
    environmentState_.enableHdr    = true;
    environmentState_.enableBloom  = true;
    environmentState_.ambientStrength = 0.18f;
    environmentState_.sunIntensity    = 1.4f;

    oceanContent_.initialize(assetManager_);
    oceanFft_.initialize();
    environmentRenderer_.initialize(width_, height_);
    sunRenderer_.initialize(width_, height_);
    hdrSceneBuffer_.initialize(width_, height_);
    bloomPass_.initialize(width_, height_);
    finalCompositePass_.initialize(width_, height_);
}

void OceanFftPlanScenario::onDetach() {
    finalCompositePass_.shutdown();
    bloomPass_.shutdown();
    hdrSceneBuffer_.shutdown();
    sunRenderer_.shutdown();
    environmentRenderer_.shutdown();
    oceanFft_.shutdown();
    oceanContent_.shutdown();
}

void OceanFftPlanScenario::onUpdate(const float deltaTime) {
    time_ += deltaTime;
    environmentState_.update(deltaTime);
    oceanContent_.update(deltaTime);
    oceanFft_.update(time_, deltaTime);
}
void OceanFftPlanScenario::onRender(engine::renderer::RenderContext& context) {
    auto* camera = context.camera();
    if (camera == nullptr) {
        return;
    }

    if (firstFrame_) {
        camera->Position = glm::vec3(0.0f, 18.0f, 60.0f);
        camera->Yaw      = -90.0f;
        camera->Pitch    = -18.0f;
        camera->ProcessMouseMovement(0.0f, 0.0f); // triggers updateCameraVectors
        firstFrame_ = false;
    }

    context.setEnvironmentState(&environmentState_);
    context.setSceneContent(&oceanContent_);

    const float aspect     = static_cast<float>(width_) / static_cast<float>(height_);
    const glm::mat4 proj   = glm::perspective(glm::radians(camera->Zoom), aspect, 0.1f, 2000.0f);
    const glm::mat4 view   = camera->GetViewMatrix();

    oceanContent_.setFrameData(
        view,
        proj,
        camera->Position,
        environmentState_.sunDirection,
        environmentState_.sunColor * environmentState_.sunIntensity,
        environmentState_.ambientColor,
        time_);

    // --- Skybox + sun ---
    environmentRenderer_.render(*camera, environmentState_);
    sunRenderer_.render(*camera, environmentState_);
    context.registerTexture("environment.background", environmentRenderer_.textureId());
    context.registerTexture("environment.sun",        sunRenderer_.textureId());
    context.addDebugView({"Ocean FFT: Sky", environmentRenderer_.textureId()});
    context.addDebugView({"Ocean FFT: Sun", sunRenderer_.textureId()});
    // One per-cascade spectrum visual (RGBA8 2D, ImGui-compatible).
    context.addDebugView({"Ocean FFT: Spectrum Cascade 0", oceanFft_.spectrumVisualTexture(0)});
    context.addDebugView({"Ocean FFT: Spectrum Cascade 1", oceanFft_.spectrumVisualTexture(1)});
    context.addDebugView({"Ocean FFT: Spectrum Cascade 2", oceanFft_.spectrumVisualTexture(2)});
    context.addDebugView({"Ocean FFT: Spectrum Cascade 3", oceanFft_.spectrumVisualTexture(3)});

    oceanContent_.setEnvironmentCubemap(environmentRenderer_.currentCubemapId());

    // --- Forward HDR pass (ocean mesh) ---
    hdrSceneBuffer_.bind();
    glViewport(0, 0, width_, height_);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);

    oceanContent_.renderOcean();

    engine::renderer::Framebuffer::bindDefault();

    context.registerTexture("scene.hdr",        hdrSceneBuffer_.sceneColorTexture());
    context.registerTexture("scene.brightness", hdrSceneBuffer_.brightnessTexture());
    context.addDebugView({"Ocean FFT: HDR Scene", hdrSceneBuffer_.sceneColorTexture()});

    bloomPass_.execute(context);
    finalCompositePass_.execute(context);
}

void OceanFftPlanScenario::onResize(const int width, const int height) {
    width_  = width  > 0 ? width  : 1;
    height_ = height > 0 ? height : 1;
    environmentRenderer_.resize(width_, height_);
    sunRenderer_.resize(width_, height_);
    hdrSceneBuffer_.resize(width_, height_);
    bloomPass_.resize(width_, height_);
    finalCompositePass_.resize(width_, height_);
}

const std::vector<SceneNodeInfo>& OceanFftPlanScenario::sceneNodes() const {
    return oceanContent_.sceneNodes();
}

std::vector<InspectorEntry> OceanFftPlanScenario::inspectorData(const int nodeId) const {
    std::vector<InspectorEntry> entries = oceanContent_.inspectorData(nodeId);
    if (nodeId == 10) {
        // Append the FFT simulation resource report (plan Phase 1 acceptance:
        // all texture sizes and layer counts correct, GL error-free).
        for (const std::string& line : oceanFft_.resourceReport()) {
            entries.push_back({"", line});
        }
    }
    return entries;
}

bool OceanFftPlanScenario::canEditTransform(int /*nodeId*/) const {
    return false;
}

bool OceanFftPlanScenario::getNodeTransform(int /*nodeId*/, engine::scene::Transform& /*transform*/) const {
    return false;
}

bool OceanFftPlanScenario::setNodeTransform(int /*nodeId*/, const engine::scene::Transform& /*transform*/) {
    return false;
}

void OceanFftPlanScenario::buildControls(ScenarioControlsBuilder& builder) const {
    builder.addToggle("animate_time",  "Animate Time",  environmentState_.animateTime);
    builder.addSliderFloat("time_scale",    "Time Scale",    environmentState_.timeScale,    0.0f, 0.1f);
    builder.addSliderFloat("sun_intensity", "Sun Intensity", environmentState_.sunIntensity, 0.1f, 4.0f);

    // --- Phase 12 water shading controls (plan section 42) ---
    builder.addSliderFloat("roughness",        "Roughness",        oceanContent_.roughness,           0.01f, 1.0f);
    builder.addSliderFloat("normal_strength",  "Normal Strength",  oceanContent_.normalStrength,      0.0f, 3.0f);
    builder.addSliderFloat("env_strength",     "Env Reflection",   oceanContent_.environmentStrength, 0.0f, 2.0f);
    builder.addSliderFloat("wave_peak",        "Wave Peak Scatter", oceanContent_.wavePeakStrength,   0.0f, 4.0f);
    builder.addSliderFloat("foam_strength",    "Foam Strength",    oceanContent_.foamStrength,        0.0f, 1.0f);
    builder.addChoice(
        "shading_debug_mode", "Shading Debug", oceanContent_.debugShadingMode,
        {"Final", "Normal", "Fresnel", "Specular", "Scatter", "Env Reflection", "Foam"});
}

void OceanFftPlanScenario::applyControlChange(const ScenarioControlChange& change) {
    if (change.id == "animate_time") {
        environmentState_.animateTime = change.boolValue;
    } else if (change.id == "time_scale") {
        environmentState_.timeScale = change.floatValue;
    } else if (change.id == "sun_intensity") {
        environmentState_.sunIntensity = change.floatValue;
    } else if (change.id == "roughness") {
        oceanContent_.roughness = change.floatValue;
    } else if (change.id == "normal_strength") {
        oceanContent_.normalStrength = change.floatValue;
    } else if (change.id == "env_strength") {
        oceanContent_.environmentStrength = change.floatValue;
    } else if (change.id == "wave_peak") {
        oceanContent_.wavePeakStrength = change.floatValue;
    } else if (change.id == "foam_strength") {
        oceanContent_.foamStrength = change.floatValue;
    } else if (change.id == "shading_debug_mode") {
        oceanContent_.debugShadingMode = change.intValue;
    }
}

}  // namespace engine::runtime
