#include "engine/runtime/ocean_scenario.h"

#include "engine/asset/asset_manager.h"
#include "engine/renderer/framebuffer.h"
#include "engine/renderer/render_context.h"

#include "camera.h"

#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>

namespace engine::runtime {

OceanScenario::OceanScenario(engine::asset::AssetManager& assetManager)
    : assetManager_(assetManager),
      environmentRenderer_(assetManager) {}

const char* OceanScenario::getName() const {
    return "FFT Ocean";
}

void OceanScenario::onAttach() {
    time_       = 0.0f;
    firstFrame_ = true;
    environmentState_.forceRecalculate();
    environmentState_.enableHdr    = true;
    environmentState_.enableBloom  = true;
    environmentState_.ambientStrength = 0.18f;
    environmentState_.sunIntensity    = 1.4f;

    // Keep ocean animation visibly active on attach.
    oceanContent_.waveAmplitude = 5.0f;
    oceanContent_.waveOmega     = 0.08f;
    oceanContent_.wavePhi       = 2.2f;

    oceanContent_.initialize(assetManager_);
    environmentRenderer_.initialize(width_, height_);
    sunRenderer_.initialize(width_, height_);
    hdrSceneBuffer_.initialize(width_, height_);
    bloomPass_.initialize(width_, height_);
    finalCompositePass_.initialize(width_, height_);
}

void OceanScenario::onDetach() {
    finalCompositePass_.shutdown();
    bloomPass_.shutdown();
    hdrSceneBuffer_.shutdown();
    sunRenderer_.shutdown();
    environmentRenderer_.shutdown();
    oceanContent_.shutdown();
}

void OceanScenario::onUpdate(const float deltaTime) {
    time_ += deltaTime;
    environmentState_.update(deltaTime);
}

void OceanScenario::onRender(engine::renderer::RenderContext& context) {
    auto* camera = context.camera();
    if (camera == nullptr) {
        return;
    }

    // Place the camera at a good viewpoint the first time this scenario activates.
    if (firstFrame_) {
        camera->Position = glm::vec3(0.0f, 18.0f, 60.0f);
        camera->Yaw      = -90.0f;
        camera->Pitch    = -18.0f;
        camera->ProcessMouseMovement(0.0f, 0.0f); // triggers updateCameraVectors
        firstFrame_ = false;
    }

    context.setEnvironmentState(&environmentState_);
    context.setSceneContent(&oceanContent_);

    // Build matrices.
    const float aspect     = static_cast<float>(width_) / static_cast<float>(height_);
    const glm::mat4 proj   = glm::perspective(glm::radians(camera->Zoom), aspect, 0.1f, 2000.0f);
    const glm::mat4 view   = camera->GetViewMatrix();

    // Upload per-frame data to the ocean mesh.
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
    context.addDebugView({"Ocean: Sky",     environmentRenderer_.textureId()});
    context.addDebugView({"Ocean: Sun",     sunRenderer_.textureId()});

    // --- Forward HDR pass (ocean mesh) ---
    hdrSceneBuffer_.bind();
    glViewport(0, 0, width_, height_);
    // alpha=0 so empty pixels are transparent; final_composite blends
    // mix(skybox, ocean, sceneHdr.a) → skybox shows through empty areas.
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);

    // The ocean content manages its own tessellation program.
    oceanContent_.renderOcean();

    engine::renderer::Framebuffer::bindDefault();

    context.registerTexture("scene.hdr",        hdrSceneBuffer_.sceneColorTexture());
    context.registerTexture("scene.brightness", hdrSceneBuffer_.brightnessTexture());
    context.addDebugView({"Ocean: HDR Scene",  hdrSceneBuffer_.sceneColorTexture()});

    bloomPass_.execute(context);
    finalCompositePass_.execute(context);
}

void OceanScenario::onResize(const int width, const int height) {
    width_  = width  > 0 ? width  : 1;
    height_ = height > 0 ? height : 1;
    environmentRenderer_.resize(width_, height_);
    sunRenderer_.resize(width_, height_);
    hdrSceneBuffer_.resize(width_, height_);
    bloomPass_.resize(width_, height_);
    finalCompositePass_.resize(width_, height_);
}

const std::vector<SceneNodeInfo>& OceanScenario::sceneNodes() const {
    return oceanContent_.sceneNodes();
}

std::vector<InspectorEntry> OceanScenario::inspectorData(const int nodeId) const {
    return oceanContent_.inspectorData(nodeId);
}

bool OceanScenario::canEditTransform(int /*nodeId*/) const {
    return false;
}

bool OceanScenario::getNodeTransform(int /*nodeId*/, engine::scene::Transform& /*transform*/) const {
    return false;
}

bool OceanScenario::setNodeTransform(int /*nodeId*/, const engine::scene::Transform& /*transform*/) {
    return false;
}

void OceanScenario::buildControls(ScenarioControlsBuilder& builder) const {
    builder.addToggle("animate_time",  "Animate Time",       environmentState_.animateTime);
    builder.addSliderFloat("time_scale",    "Time Scale",         environmentState_.timeScale,    0.0f, 0.1f);
    builder.addSliderFloat("sun_intensity", "Sun Intensity",      environmentState_.sunIntensity, 0.1f, 4.0f);
    builder.addSliderFloat("wave_amp",      "Wave Amplitude",     oceanContent_.waveAmplitude,    0.0f, 8.0f);
    builder.addSliderFloat("wave_omega",    "Wave Omega",         oceanContent_.waveOmega,        0.005f, 0.20f);
    builder.addSliderFloat("wave_phi",      "Wave Phi",           oceanContent_.wavePhi,          0.0f, 4.0f);
}

void OceanScenario::applyControlChange(const ScenarioControlChange& change) {
    if (change.id == "animate_time") {
        environmentState_.animateTime = change.boolValue;
    } else if (change.id == "time_scale") {
        environmentState_.timeScale = change.floatValue;
    } else if (change.id == "sun_intensity") {
        environmentState_.sunIntensity = change.floatValue;
    } else if (change.id == "wave_amp") {
        oceanContent_.waveAmplitude = change.floatValue;
    } else if (change.id == "wave_omega") {
        oceanContent_.waveOmega = change.floatValue;
    } else if (change.id == "wave_phi") {
        oceanContent_.wavePhi = change.floatValue;
    }
}

}  // namespace engine::runtime
