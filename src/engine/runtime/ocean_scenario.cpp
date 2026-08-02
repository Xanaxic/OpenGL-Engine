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

    // Fake water (video): fBm loop configured via OceanSceneContent defaults.

    // Keep the FFT pipeline initialized in the background for the later
    // FFT phase; it does not feed the mesh while fake water is active.
    oceanFFT_.initialize();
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
    oceanFFT_.shutdown();
}

void OceanScenario::onUpdate(const float deltaTime) {
    time_ += deltaTime;
    environmentState_.update(deltaTime);

    // Recompute the initial spectrum (only meaningful when parameters change,
    // but harmless per-frame at 512x512 for now).
    oceanFFT_.update(time_, deltaTime);

    // NOTE: while the Sum-of-Sines fake water is active, the FFT maps are NOT
    // fed to the mesh. setFFTTextures will be re-enabled in the FFT phase.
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
    context.addDebugView({"Ocean: Initial Spectrum",     oceanFFT_.spectrumVisualTexture()});
    context.addDebugView({"Ocean: Displacement Spectrum", oceanFFT_.displacementSpectrumTexture()});
    context.addDebugView({"Ocean: Slope Spectrum",        oceanFFT_.slopeSpectrumTexture()});
    context.addDebugView({"Ocean: Displacement Map",      oceanFFT_.displacementMapVisualTexture()});
    context.addDebugView({"Ocean: Displacement Map (Raw)", oceanFFT_.displacementMapTexture()});

    // Feed the active skybox cubemap to the ocean shader for reflections.
    oceanContent_.setEnvironmentCubemap(environmentRenderer_.currentCubemapId());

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

    // fBm wave field (video steps 1-4).
    builder.addSliderFloat("wave_sharpness", "Wave Sharpness", oceanContent_.waveSharpness, 0.0f, 3.0f);
    builder.addSliderFloat("fbm_octaves", "fBm Octaves", static_cast<float>(oceanContent_.fbmOctaves), 1.0f, 24.0f);
    builder.addSliderFloat("fbm_amp", "fBm Amp", oceanContent_.fbmAmplitude, 0.0f, 2.0f);
    builder.addSliderFloat("fbm_freq", "fBm Freq", oceanContent_.fbmFrequency, 0.01f, 0.5f);
    builder.addSliderFloat("fbm_freq_scale", "fBm Freq x", oceanContent_.fbmFreqScale, 1.0f, 1.5f);
    builder.addSliderFloat("fbm_amp_scale", "fBm Amp x", oceanContent_.fbmAmpScale, 0.5f, 0.95f);

    // Domain warping (step 4).
    builder.addSliderFloat("warp_strength", "Domain Warp", oceanContent_.warpStrength, 0.0f, 8.0f);

    // Per-pixel detail (step 5b).
    builder.addSliderFloat("detail_octaves", "Detail Octaves", static_cast<float>(oceanContent_.detailOctaves), 0.0f, 12.0f);
    builder.addSliderFloat("detail_freq", "Detail Freq", oceanContent_.detailFrequency, 0.5f, 30.0f);
    builder.addSliderFloat("detail_amp", "Detail Amp", oceanContent_.detailAmplitude, 0.0f, 0.5f);
    builder.addSliderFloat("detail_speed", "Detail Speed", oceanContent_.detailSpeed, 0.0f, 3.0f);

    // Distance fog (step 6).
    builder.addSliderFloat("fog_density", "Fog Density", oceanContent_.fogDensity, 0.0f, 0.02f);
    builder.addSliderFloat("fog_height", "Fog Height", oceanContent_.fogHeightFactor, 1.0f, 60.0f);
}

void OceanScenario::applyControlChange(const ScenarioControlChange& change) {
    if (change.id == "animate_time") {
        environmentState_.animateTime = change.boolValue;
    } else if (change.id == "time_scale") {
        environmentState_.timeScale = change.floatValue;
    } else if (change.id == "sun_intensity") {
        environmentState_.sunIntensity = change.floatValue;
    } else if (change.id == "wave_sharpness") {
        oceanContent_.waveSharpness = change.floatValue;
    } else if (change.id == "fbm_octaves") {
        oceanContent_.fbmOctaves = static_cast<int>(change.floatValue);
    } else if (change.id == "fbm_amp") {
        oceanContent_.fbmAmplitude = change.floatValue;
    } else if (change.id == "fbm_freq") {
        oceanContent_.fbmFrequency = change.floatValue;
    } else if (change.id == "fbm_freq_scale") {
        oceanContent_.fbmFreqScale = change.floatValue;
    } else if (change.id == "fbm_amp_scale") {
        oceanContent_.fbmAmpScale = change.floatValue;
    } else if (change.id == "warp_strength") {
        oceanContent_.warpStrength = change.floatValue;
    } else if (change.id == "detail_octaves") {
        oceanContent_.detailOctaves = static_cast<int>(change.floatValue);
    } else if (change.id == "detail_freq") {
        oceanContent_.detailFrequency = change.floatValue;
    } else if (change.id == "detail_amp") {
        oceanContent_.detailAmplitude = change.floatValue;
    } else if (change.id == "detail_speed") {
        oceanContent_.detailSpeed = change.floatValue;
    } else if (change.id == "fog_density") {
        oceanContent_.fogDensity = change.floatValue;
    } else if (change.id == "fog_height") {
        oceanContent_.fogHeightFactor = change.floatValue;
    }
}

}  // namespace engine::runtime
