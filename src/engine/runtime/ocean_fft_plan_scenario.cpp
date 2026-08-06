#include "engine/runtime/ocean_fft_plan_scenario.h"

#include "engine/asset/asset_manager.h"
#include "engine/core/input.h"
#include "engine/core/logger.h"
#include "engine/renderer/framebuffer.h"
#include "engine/renderer/render_context.h"
#include "engine/scene/ocean_fft_plan_content.h"

#include "camera.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <sstream>

namespace {

std::string formatNumber(const float value, const int precision = 2) {
    std::ostringstream stream;
    stream << std::fixed << std::setprecision(precision) << value;
    return stream.str();
}

}  // namespace

namespace engine::runtime {

OceanFftPlanScenario::OceanFftPlanScenario(engine::asset::AssetManager& assetManager)
    : assetManager_(assetManager),
      environmentRenderer_(assetManager) {}

const char* OceanFftPlanScenario::getName() const {
    return "Ocean FFT (Plan)";
}

void OceanFftPlanScenario::onAttach() {
    time_       = 0.0f;
    lastDeltaTime_ = 0.0f;
    firstFrame_ = true;
    boatControlEnabled_ = true;
    previousResetKey_ = false;
    previousCameraKey_ = false;
    chaseHeading_ = glm::vec3(0.0f, 0.0f, -1.0f);
    boatWaveSettleFrames_ = 0;
    environmentState_.forceRecalculate();
    environmentState_.enableHdr    = true;
    environmentState_.enableBloom  = true;
    environmentState_.ambientStrength = 0.18f;
    environmentState_.sunIntensity    = 1.4f;
    // Diagnostic: force midday so the ocean shading is evaluated under
    // white sunlight and a bright sky (the default 0.08 is dawn — orange
    // sun, near-zero ambient, which makes the water look very dark).
    environmentState_.timeOfDayNormalized = 0.45f;
    environmentState_.forceRecalculate();

    oceanContent_.initialize(assetManager_);
    oceanFft_.foamParams().waveScale = waveScale_;
    oceanFft_.initialize();
    // Test hook: override the sea state via env (acceptance testing only).
    if (const char* ss = std::getenv("OPENGL_ENGINE_SEASTATE")) {
        oceanFft_.setSeaState(static_cast<float>(std::atof(ss)));
    }
    whitewater_.initialize();
    // Ticket 1: the attached foam is driven by the SAME Break Event Field as
    // the white water particles. Gain 10 restores the legacy breaker
    // intensity: breakEnergy saturates near ~0.1 in the breaker band while
    // the legacy signal reached ~1.0, so the energy needs a 10x scale to
    // produce equally bright foam. The texel coverage is set by
    // jacobianRelease (0.8 = legacy threshold), not by the gain.
    // Ticket 1: the attached foam is driven by the SAME Break Event Field as
    // the white water particles. Gain 20 lifts the (intrinsically small)
    // sustained energy to the legacy breaker intensity; the energy band gate
    // is near-zero so the foam coverage matches the legacy compression area.
    // Ticket 1: the attached foam is driven by the SAME Break Event Field as
    // the white water particles. Calibration vs the legacy baseline at
    // t=20 s (same sea state/seed): gain 20 restores the breaker intensity
    // (the sustained energy is intrinsically ~30x smaller than the legacy
    // squared compression); the near-zero energy band gate keeps the foam
    // coverage within ~10% of the legacy area.
    oceanFft_.setBreakFieldSource(whitewater_.breakEnergyTexture(),
                                  whitewater_.breakFieldTexture(), 20.0f);
    surfaceQuery_.initialize();
    boat_.initialize(assetManager_);
    sceneNodes_ = oceanContent_.sceneNodes();
    sceneNodes_.push_back({20, "Playtest Boat", "5 m FFT-buoyancy test craft", false});
    sceneNodes_.push_back({21, "Whitewater", "GPU particle + break-event counters", false});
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
    surfaceQuery_.shutdown();
    boat_.shutdown();
    whitewater_.shutdown();
    oceanFft_.shutdown();
    oceanContent_.shutdown();
    sceneNodes_.clear();
}

void OceanFftPlanScenario::onInput(const engine::core::Input& input, const float /*deltaTime*/) {
    const bool cameraKey = input.isKeyDown(GLFW_KEY_C);
    if (cameraKey && !previousCameraKey_) {
        boatControlEnabled_ = !boatControlEnabled_;
        firstFrame_ = boatControlEnabled_;
    }
    previousCameraKey_ = cameraKey;

    const bool resetKey = input.isKeyDown(GLFW_KEY_R);
    if (resetKey && !previousResetKey_) {
        const auto& samples = surfaceQuery_.samples();
        boat_.reset(surfaceQuery_.hasValidSamples() ? samples[4].height : 0.0f, true);
        chaseHeading_ = boat_.forward();
        chaseHeading_.y = 0.0f;
        chaseHeading_ = glm::normalize(chaseHeading_);
        firstFrame_ = boatControlEnabled_;
    }
    previousResetKey_ = resetKey;

    if (!boatControlEnabled_) {
        boat_.setControl(0.0f, 0.0f);
        return;
    }
    const float throttle = (input.isKeyDown(GLFW_KEY_W) ? 1.0f : 0.0f)
                         - (input.isKeyDown(GLFW_KEY_S) ? 1.0f : 0.0f);
    const float rudder = (input.isKeyDown(GLFW_KEY_D) ? 1.0f : 0.0f)
                       - (input.isKeyDown(GLFW_KEY_A) ? 1.0f : 0.0f);
    boat_.setControl(throttle, rudder);
}

bool OceanFftPlanScenario::capturesSceneCamera() const {
    return boatControlEnabled_;
}

void OceanFftPlanScenario::onUpdate(const float deltaTime) {
    lastDeltaTime_ = deltaTime;
    // Frame-rate independence test hook: OPENGL_ENGINE_FIXED_DT overrides the
    // ENTIRE simulation time step (ocean phase, foam, particles) so that
    // e.g. dt=1/30 with 60 real FPS runs the same 5 s of simulation in half
    // the wall time — the wave phase at a given simulation time is then
    // identical across 30/60/120 FPS test runs.
    static const float fixedDt = [] {
        if (const char* v = std::getenv("OPENGL_ENGINE_FIXED_DT")) {
            return static_cast<float>(std::atof(v));
        }
        return 0.0f;
    }();
    const float simDt = fixedDt > 0.0f ? fixedDt : deltaTime;
    time_ += simDt;
    environmentState_.update(deltaTime);
    oceanContent_.update(deltaTime);
    oceanFft_.update(time_, simDt);
    whitewater_.updateVelocity(oceanFft_, time_ * oceanFft_.globalParams().timeScale);
    whitewater_.updateBreakField(oceanFft_, simDt);
    // Particle stage: spawn requests are staged (emit pass), committed and
    // integrated with ocean collision (update pass), then the indirect draw
    // args are refreshed. simTime is the scaled absolute simulation time
    // (same base as updateVelocity). Wind comes from the primary cascade's
    // spectrum inputs (speed m/s, direction radians).
    whitewater_.updateParticles(
        oceanFft_, simDt,
        time_ * oceanFft_.globalParams().timeScale,
        oceanFft_.spectrumWindSpeed(0),
        oceanFft_.spectrumParams(0).windAngle,
        cameraPos_);

    std::array<float, 4> lengths{};
    std::array<float, 4> displacementWeights{};
    std::array<float, 4> slopeWeights{};
    std::array<int, 4> enabled{};
    for (int i = 0; i < 4; ++i) {
        const auto& cascade = oceanFft_.cascadeParams(i);
        lengths[i] = cascade.physicalLength;
        displacementWeights[i] = cascade.displacementWeight;
        slopeWeights[i] = cascade.slopeWeight;
        enabled[i] = oceanContent_.cascadeEnabled[i] ? 1 : 0;
    }
    surfaceQuery_.update(time_,
                         oceanFft_.displacementFoamTexture(),
                         oceanFft_.slopeDataTexture(),
                         lengths,
                         displacementWeights,
                         slopeWeights,
                         enabled,
                         waveScale_,
                         boat_.probeWorldPositions());
    if (boatWaveSettleFrames_ > 0 && surfaceQuery_.hasValidSamples()) {
        // Wave Scale is a discontinuous render-time amplitude edit. Hold the
        // boat on successive asynchronous query results until both GPU slots
        // contain the new scale; otherwise the old pose is suddenly metres
        // below the new surface and receives a false capsize impulse.
        boat_.reset(surfaceQuery_.samples()[4].height, true);
        --boatWaveSettleFrames_;
    } else {
        boat_.update(deltaTime, surfaceQuery_.samples(), surfaceQuery_.hasValidSamples());
    }

    static const bool boatDiagnostics =
        std::getenv("OPENGL_ENGINE_BOAT_DIAGNOSTICS") != nullptr;
    static bool boatDiagnosticsComplete = false;
    static float boatDiagnosticsAge = 0.0f;
    if (boatDiagnostics && !boatDiagnosticsComplete && surfaceQuery_.hasValidSamples()) {
        boatDiagnosticsAge += std::max(deltaTime, 0.0f);
        if (boatDiagnosticsAge >= 5.0f) {
            boatDiagnosticsComplete = true;
            const auto& telemetry = boat_.telemetry();
            const glm::vec3 position = boat_.transform().translation;
            const bool finite = std::isfinite(position.x) && std::isfinite(position.y)
                             && std::isfinite(position.z)
                             && std::isfinite(telemetry.speed)
                             && std::isfinite(telemetry.rollDegrees)
                             && std::isfinite(telemetry.pitchDegrees);
            engine::core::Logger::info(
                std::string("OceanBoat GPU/physics: finite ") + (finite ? "PASS" : "FAIL")
                + "; position=" + formatNumber(position.x) + ","
                + formatNumber(position.y) + "," + formatNumber(position.z)
                + "; speed=" + formatNumber(telemetry.speed)
                + "; roll=" + formatNumber(telemetry.rollDegrees)
                + "; pitch=" + formatNumber(telemetry.pitchDegrees)
                + "; wetProbes=" + std::to_string(telemetry.submergedProbes));
        }
    }
}
void OceanFftPlanScenario::onRender(engine::renderer::RenderContext& context) {
    auto* camera = context.camera();
    if (camera == nullptr) {
        return;
    }

    if (boatControlEnabled_) {
        const glm::vec3 worldUp(0.0f, 1.0f, 0.0f);
        const glm::vec3 boatPosition = boat_.transform().translation;
        glm::vec3 horizontalForward = boat_.forward();
        horizontalForward.y = 0.0f;
        const float horizontalLength = glm::length(horizontalForward);
        const float uprightness = glm::dot(boat_.up(), worldUp);
        // During a capsize the local bow direction can flip by 180 degrees.
        // Freeze the last trustworthy heading so the camera does not jump to
        // the other side and make residual momentum look like reverse drive.
        if (uprightness > 0.25f && horizontalLength > 0.15f) {
            const glm::vec3 desiredHeading = horizontalForward / horizontalLength;
            const float headingFollow =
                1.0f - std::exp(-8.0f * std::max(lastDeltaTime_, 0.0f));
            chaseHeading_ = glm::normalize(
                glm::mix(chaseHeading_, desiredHeading, headingFollow));
        }
        const glm::vec3 desiredPosition = boatPosition - chaseHeading_ * 5.2f + worldUp * 2.1f;
        if (firstFrame_) {
            camera->Position = desiredPosition;
        } else {
            const float follow = 1.0f - std::exp(-6.5f * std::max(lastDeltaTime_, 0.0f));
            camera->Position = glm::mix(camera->Position, desiredPosition, follow);
        }
        const glm::vec3 lookTarget = boatPosition + chaseHeading_ * 1.15f + worldUp * 0.18f;
        const glm::vec3 lookDirection = glm::normalize(lookTarget - camera->Position);
        camera->Yaw = glm::degrees(std::atan2(lookDirection.z, lookDirection.x));
        camera->Pitch = glm::degrees(std::asin(std::clamp(lookDirection.y, -1.0f, 1.0f)));
        camera->ProcessMouseMovement(0.0f, 0.0f);
        firstFrame_ = false;
    } else if (firstFrame_) {
        camera->Position = glm::vec3(0.0f, 18.0f, 60.0f);
        camera->Yaw = -90.0f;
        camera->Pitch = -18.0f;
        camera->ProcessMouseMovement(0.0f, 0.0f);
        firstFrame_ = false;
    }

    context.setEnvironmentState(&environmentState_);
    context.setSceneContent(&oceanContent_);

    const float aspect     = static_cast<float>(width_) / static_cast<float>(height_);
    // Match the fixed quadtree ocean extent; the far edge is hidden by the
    // original 0c305a9 fog treatment.
    const glm::mat4 proj   = glm::perspective(glm::radians(camera->Zoom), aspect, 0.1f, 8192.0f);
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
    // Phase 6: time-evolved spectrum (updates every frame as the phase
    // rotates; the ring visibly "moves" while the initial spectrum stays
    // frozen).
    context.addDebugView({"Ocean FFT: Animated Cascade 0", oceanFft_.animatedSpectrumVisualTexture(0)});
    context.addDebugView({"Ocean FFT: Animated Cascade 1", oceanFft_.animatedSpectrumVisualTexture(1)});
    context.addDebugView({"Ocean FFT: Animated Cascade 2", oceanFft_.animatedSpectrumVisualTexture(2)});
    context.addDebugView({"Ocean FFT: Animated Cascade 3", oceanFft_.animatedSpectrumVisualTexture(3)});
    // Whitewater stage A: frequency-domain surface velocity. Hue = horizontal
    // flow direction, alpha = horizontal speed.
    context.addDebugView({"Whitewater: Velocity C0", whitewater_.velocityVisualTexture(0)});
    context.addDebugView({"Whitewater: Velocity C1", whitewater_.velocityVisualTexture(1)});
    context.addDebugView({"Whitewater: Velocity C2", whitewater_.velocityVisualTexture(2)});
    context.addDebugView({"Whitewater: Velocity C3", whitewater_.velocityVisualTexture(3)});
    // Whitewater stage B: Break Event Field views.
    // 0=compression 1=crestness 2=onset 3=sustained 4=breakEnergy 5=event state.
    context.addDebugView({"Whitewater: Compression", whitewater_.breakFieldVisualTexture(0)});
    context.addDebugView({"Whitewater: Crestness",   whitewater_.breakFieldVisualTexture(1)});
    context.addDebugView({"Whitewater: Onset",       whitewater_.breakFieldVisualTexture(2)});
    context.addDebugView({"Whitewater: Sustained",   whitewater_.breakFieldVisualTexture(3)});
    context.addDebugView({"Whitewater: Break Energy", whitewater_.breakFieldVisualTexture(4)});
    context.addDebugView({"Whitewater: Event State", whitewater_.breakFieldVisualTexture(5)});
    // Phase 7: one centered-gray view per packed spatial field, for two
    // cascade sets — cascade 0 (long waves) and cascade 3 (short waves, the
    // dense detail that reads best). plan section 45 acceptance:
    // "每个字段可单独显示".
    context.addDebugView({"Ocean FFT: Dx (c0)", oceanFft_.fieldVisualTexture(0)});
    context.addDebugView({"Ocean FFT: Dy (c0)", oceanFft_.fieldVisualTexture(1)});
    context.addDebugView({"Ocean FFT: Dz (c0)", oceanFft_.fieldVisualTexture(2)});
    context.addDebugView({"Ocean FFT: Sx (c0)", oceanFft_.fieldVisualTexture(3)});
    context.addDebugView({"Ocean FFT: Sz (c0)", oceanFft_.fieldVisualTexture(4)});
    context.addDebugView({"Ocean FFT: Dxx (c0)", oceanFft_.fieldVisualTexture(5)});
    context.addDebugView({"Ocean FFT: Dzz (c0)", oceanFft_.fieldVisualTexture(6)});
    context.addDebugView({"Ocean FFT: Dxz (c0)", oceanFft_.fieldVisualTexture(7)});
    context.addDebugView({"Ocean FFT: Dx (c3)", oceanFft_.fieldVisualTexture(0, 1)});
    context.addDebugView({"Ocean FFT: Dy (c3)", oceanFft_.fieldVisualTexture(1, 1)});
    context.addDebugView({"Ocean FFT: Dz (c3)", oceanFft_.fieldVisualTexture(2, 1)});
    context.addDebugView({"Ocean FFT: Sx (c3)", oceanFft_.fieldVisualTexture(3, 1)});
    context.addDebugView({"Ocean FFT: Sz (c3)", oceanFft_.fieldVisualTexture(4, 1)});
    context.addDebugView({"Ocean FFT: Dxx (c3)", oceanFft_.fieldVisualTexture(5, 1)});
    context.addDebugView({"Ocean FFT: Dzz (c3)", oceanFft_.fieldVisualTexture(6, 1)});
    context.addDebugView({"Ocean FFT: Dxz (c3)", oceanFft_.fieldVisualTexture(7, 1)});

    oceanContent_.setEnvironmentCubemap(environmentRenderer_.currentCubemapId());

    // Phase 8a/8c: feed the FFT simulation output into the surface shader.
    // Every frame (cheap) so a resource-dirty rebuild's new texture IDs are
    // picked up automatically.
    {
        float lengths[4], dispWeights[4], slopeWeights[4], foamWeights[4];
        float dispFadeStart[4], dispFadeEnd[4], normFadeStart[4], normFadeEnd[4];
        for (int i = 0; i < 4; ++i) {
            const auto& cp = oceanFft_.cascadeParams(i);
            lengths[i]      = cp.physicalLength;
            dispWeights[i]  = cp.displacementWeight;
            slopeWeights[i] = cp.slopeWeight;
            foamWeights[i]  = cp.foamWeight;
            dispFadeStart[i]  = cp.displacementFadeStart;
            dispFadeEnd[i]    = cp.displacementFadeEnd;
            normFadeStart[i]  = cp.normalFadeStart;
            normFadeEnd[i]    = cp.normalFadeEnd;
        }
        oceanContent_.setOceanSimulationData(oceanFft_.displacementFoamTexture(),
                                             oceanFft_.slopeDataTexture(),
                                             oceanFft_.foamTexture(),
                                             lengths, dispWeights, slopeWeights,
                                             foamWeights);
        // Phase 8b/8d: distance fades (plan 35), uniformly scaled by the
        // panel's fadeScale, + viewport height (mip, plan 30).
        for (int i = 0; i < 4; ++i) {
            dispFadeStart[i] *= fadeScale_;
            dispFadeEnd[i]   *= fadeScale_;
            normFadeStart[i] *= fadeScale_;
            normFadeEnd[i]   *= fadeScale_;
        }
        oceanContent_.setCascadeFades(dispFadeStart, dispFadeEnd,
                                      normFadeStart, normFadeEnd);
        oceanContent_.setViewportSize(width_, height_);
    }

    // --- Forward HDR pass (ocean mesh) ---
    hdrSceneBuffer_.bind();
    glViewport(0, 0, width_, height_);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);

    oceanContent_.renderOcean();
    boat_.render(view,
                 proj,
                 camera->Position,
                 environmentState_.sunDirection,
                 environmentState_.sunColor * environmentState_.sunIntensity);

    // Whitewater particles: instanced quad billboards into the HDR buffer,
    // right after the ocean surface. Camera right/up come from the view
    // matrix (view space basis).
    {
        const glm::mat3 viewBasis(view);
        const glm::vec3 camRight = glm::normalize(viewBasis[0]);
        const glm::vec3 camUp = glm::normalize(viewBasis[1]);
        cameraPos_ = camera->Position;
        engine::scene::OceanWhitewaterSimulation::RenderDebugParams renderParams;
        renderParams.typeColor         = showParticleDebugColors_;
        renderParams.velocityLines     = showParticleLines_;
        renderParams.lineScale         = particleLineScale_;
        renderParams.curlLines         = showParticleCurlLines_;
        renderParams.colorMode         = particleColorMode_;
        renderParams.showImpacts       = showParticleImpacts_;
        renderParams.impactEnergyColor = true;
        renderParams.time              = time_ * oceanFft_.globalParams().timeScale;
        whitewater_.renderParticles(proj * view, camRight, camUp, camera->Position,
                                    renderParams);
    }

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
    return sceneNodes_;
}

std::vector<InspectorEntry> OceanFftPlanScenario::inspectorData(const int nodeId) const {
    if (nodeId == 21) {
        // Whitewater particle + break-event counters (async display only).
        std::array<unsigned int, 9> counts{};
        const bool ready = whitewater_.readParticleCounters(counts);
        if (!ready) {
            return {{"Whitewater", "counters warming up"}};
        }
        const unsigned int alive = counts[0];
        const unsigned int deadTop = counts[1];
        return {
            {"Type", "GPU whitewater particle system"},
            {"Alive particles", std::to_string(alive)},
            {"Pool free slots", std::to_string(deadTop)},
            {"Pool invariant", alive + deadTop == 65536 ? "PASS" : "FAIL"},
            {"Spawn requests", std::to_string(counts[6])},
            {"Emitted spray", std::to_string(counts[2])},
            {"Emitted spume", std::to_string(counts[3])},
            {"Emitted mist", std::to_string(counts[4])},
            {"Active break events", std::to_string(counts[5])},
            {"Impact events", std::to_string(counts[7])},
            {"Inversion max residual", std::to_string(counts[8])},
            {"Simulation", "GPU-only (SSBO alive/dead list + indirect draw)"},
        };
    }
    if (nodeId == 20) {
        const auto& telemetry = boat_.telemetry();
        return {
            {"Type", "5 m distributed-buoyancy playtest boat"},
            {"Controls", boatControlEnabled_ ? "W/S throttle, A/D rudder, R reset, C free camera"
                                             : "C: return to boat control"},
            {"Speed", formatNumber(telemetry.speed) + " m/s"},
            {"Roll", formatNumber(telemetry.rollDegrees, 1) + " deg"},
            {"Pitch", formatNumber(telemetry.pitchDegrees, 1) + " deg"},
            {"Vertical speed", formatNumber(telemetry.verticalSpeed) + " m/s"},
            {"Wet probes", std::to_string(telemetry.submergedProbes) + " / 9"},
            {"Impact", formatNumber(telemetry.impact)},
            {"Airborne", formatNumber(100.0f * telemetry.airborneFraction, 1) + "%"},
            {"Uprightness", formatNumber(telemetry.uprightness, 2)},
            {"Drive state", telemetry.capsized ? "CAPSIZED - engine off, press R"
                                                : "propulsion available"},
            {"FFT query", surfaceQuery_.hasValidSamples() ? "asynchronous GPU samples valid"
                                                          : "warming up"},
        };
    }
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
    builder.addToggle("boat_control", "Boat Control / Chase Camera (C)", boatControlEnabled_);
    builder.addToggle("boat_reset", "Reset Boat (R)", false);
    builder.addSliderFloat("boat_buoyancy", "Boat Buoyancy", boat_.buoyancyScale, 0.5f, 1.8f);
    builder.addSliderFloat("boat_damping", "Boat Water Damping", boat_.waterDamping, 100.0f, 900.0f);
    builder.addSliderFloat("boat_thrust", "Boat Max Thrust", boat_.maxThrust, 1000.0f, 10000.0f);
    builder.addSliderFloat("boat_stability", "Boat Ballast Stability", boat_.stability, 0.0f, 2.5f);
    builder.addToggle("animate_time",  "Animate Time",  environmentState_.animateTime);
    builder.addSliderFloat("time_scale",    "Time Scale",    environmentState_.timeScale,    0.0f, 0.1f);
    builder.addSliderFloat("sun_intensity", "Sun Intensity", environmentState_.sunIntensity, 0.1f, 4.0f);

    // --- Phase 11a/12 controls ---
    // Ocean wave speed is decoupled from the environment time scale (which
    // drives the sky and defaults to a slow 0.025).
    builder.addSliderFloat("ocean_time_scale", "Ocean Time Scale", oceanContent_.timeScale,           0.0f, 4.0f);

    // --- Sea State (storminess) ---
    // 0-10 Beaufort-like slider; rebuilds the spectrum on change
    // (plan section 24.1: wind/fetch/scale require a rebuild). s=7 is a
    // 9-bft storm (Hs ~ 9 m) with heavy whitecaps.
    builder.addSliderFloat("sea_state", "Sea State 0-10", oceanFft_.seaState(), 0.0f, 10.0f);
    // Wave Scale (stylized amplitude, research option C): render-time
    // displacement scaling (Phase 2 dramatization A) — the geometry is
    // scaled in the surface shaders each frame, so no spectrum rebuild.
    // Storm + Wave Scale 1.5-2.0 reaches the dramatic 13-18 m seas.
    builder.addSliderFloat("wave_scale", "Wave Scale", waveScale_, 0.5f, 3.0f);

    // --- Swell band controls ---
    // Live-tuning of the low-frequency secondary spectrum (intensity /
    // direction / peakedness / wavelength). Every change goes through
    // setSwellParams, which rebuilds the spectrum itself.
    builder.addSliderFloat("swell_intensity", "Swell Intensity", oceanFft_.swellIntensity(), 0.0f, 1.0f);
    builder.addSliderFloat("swell_direction", "Swell Direction (deg)", swellDirDeg_, -90.0f, 90.0f);
    builder.addSliderFloat("swell_gamma", "Swell Gamma", swellGamma_, 1.0f, 7.0f);
    builder.addSliderFloat("swell_wavelength", "Swell Wavelength (m)", swellWavelength_, 150.0f, 1500.0f);

    // --- Phase 8a: per-cascade FFT displacement switches ---
    // Lets each cascade be enabled/disabled individually so the contribution
    // of every wavelength band can be inspected (plan 45 Phase 8 acceptance:
    // "逐层启用时尺度明显不同").
    // Choppy horizontal displacement strength (plan section 26, range [0,2];
    // >2 risks excessive folding). lambda is a render-time parameter: it is
    // applied in the assemble pass each frame and does NOT rebuild the
    // spectrum (plan section 24.1). Values around 1.2-1.8 give the sharp
    // wave crests of real seas.
    auto& g = oceanFft_.globalParams();
    builder.addSliderFloat("lambda_x", "Choppy Lambda X", g.lambdaX, 0.0f, 2.0f);
    builder.addSliderFloat("lambda_z", "Choppy Lambda Z", g.lambdaZ, 0.0f, 2.0f);
    builder.addToggle("cascade_0", "Cascade 0 (2048m)", oceanContent_.cascadeEnabled[0]);
    builder.addToggle("cascade_1", "Cascade 1 (512m)",  oceanContent_.cascadeEnabled[1]);
    builder.addToggle("cascade_2", "Cascade 2 (128m)",  oceanContent_.cascadeEnabled[2]);
    builder.addToggle("cascade_3", "Cascade 3 (32m)",   oceanContent_.cascadeEnabled[3]);
    builder.addChoice("debug_waves", "Wave Source", oceanContent_.debugWaves,
                      {"FFT displacement", "Debug sine"});

    // --- Phase 8d: per-cascade synthesis weights + fade scale ---
    // Render-time parameters (plan 24.1: no spectrum rebuild needed); the
    // scenario syncs them into the surface shader every frame.
    const auto& c0 = oceanFft_.cascadeParams(0);
    const auto& c1 = oceanFft_.cascadeParams(1);
    const auto& c2 = oceanFft_.cascadeParams(2);
    const auto& c3 = oceanFft_.cascadeParams(3);
    builder.addSliderFloat("disp_w_0", "Disp Weight C0", c0.displacementWeight, 0.0f, 2.0f);
    builder.addSliderFloat("disp_w_1", "Disp Weight C1", c1.displacementWeight, 0.0f, 2.0f);
    builder.addSliderFloat("disp_w_2", "Disp Weight C2", c2.displacementWeight, 0.0f, 2.0f);
    builder.addSliderFloat("disp_w_3", "Disp Weight C3", c3.displacementWeight, 0.0f, 2.0f);
    builder.addSliderFloat("slope_w_0", "Slope Weight C0", c0.slopeWeight, 0.0f, 2.0f);
    builder.addSliderFloat("slope_w_1", "Slope Weight C1", c1.slopeWeight, 0.0f, 2.0f);
    builder.addSliderFloat("slope_w_2", "Slope Weight C2", c2.slopeWeight, 0.0f, 2.0f);
    builder.addSliderFloat("slope_w_3", "Slope Weight C3", c3.slopeWeight, 0.0f, 2.0f);
    builder.addSliderFloat("fade_scale", "Fade Distance Scale", fadeScale_, 0.25f, 4.0f);

    // --- Phase 12 water shading controls (plan section 42) ---
    builder.addSliderFloat("roughness",        "Roughness",        oceanContent_.roughness,           0.01f, 1.0f);
    builder.addSliderFloat("normal_strength",  "Normal Strength",  oceanContent_.normalStrength,      0.0f, 3.0f);
    builder.addSliderFloat("env_strength",     "Env Reflection",   oceanContent_.environmentStrength, 0.0f, 2.0f);
    builder.addSliderFloat("spec_glint",       "Sun Glint Sharp",  oceanContent_.specNormalStrength, 0.0f, 6.0f);
    builder.addSliderFloat("fog_density",      "Fog Density",      oceanContent_.fogDensity, 0.0f, 0.01f);
    builder.addSliderFloat("transmission",     "Crest Transmission", oceanContent_.transmissionStrength, 0.0f, 5.0f);
    builder.addSliderFloat("wave_peak",        "Wave Peak Scatter", oceanContent_.wavePeakStrength,   0.0f, 4.0f);
    builder.addSliderFloat("foam_strength",    "Foam Strength",    oceanContent_.foamStrength,        0.0f, 2.0f);
    // Active/residual aging balance and micro-grain tuning.
    // Transfer controls visible residual density; old decay controls its
    // lifetime independently of the active breaker.
    // Foam-band width (user-approved A): threshold = how deep the
    // compression must be (0.85 = >15% compression, narrow crest core;
    // 1.0 = any compression, wide band); crest gate = how high on the wave
    // the foam must sit.
    builder.addSliderFloat("foam_threshold",  "Foam Band Width",  oceanFft_.foamParams().jacobianThreshold, 0.5f, 1.0f);
    builder.addSliderFloat("foam_crest_gate", "Foam Crest Gate",  oceanFft_.foamParams().foamCrestGate, 0.1f, 1.0f);
    builder.addSliderFloat("foam_fresh_decay",    "Foam Fresh Decay",   oceanFft_.foamParams().foamFreshDecayRate, 2.0f, 10.0f);
    builder.addSliderFloat("foam_old_decay",      "Foam Old Decay",     oceanFft_.foamParams().foamOldDecayRate, 0.3f, 3.0f);
    builder.addSliderFloat("foam_aging_transfer", "Foam Aging Transfer", oceanFft_.foamParams().foamAgingTransferRate, 0.1f, 2.0f);
    builder.addSliderFloat("foam_old_tint",       "Foam Old Tint",     oceanContent_.foamOldColorScale, 0.2f, 1.0f);
    builder.addSliderFloat("foam_grain",          "Foam Grain",        oceanContent_.foamNormalStrength, 0.0f, 1.0f);
    builder.addChoice(
        "shading_debug_mode", "Shading Debug", oceanContent_.debugShadingMode,
        {"Final", "Normal", "Fresnel", "Specular", "Scatter", "Env Reflection", "Foam", "LOD Level", "Foam Aged"});

    builder.addSliderFloat("lod_distance_factor", "LOD Distance Factor",
                           oceanContent_.lodDistanceFactor, 2.0f, 32.0f);
    builder.addToggle("lod_morph", "LOD Morph (seams)", oceanContent_.lodMorphEnabled);
    builder.addChoice("lod_grid", "Tile Grid", oceanContent_.lodGridCells == 32 ? 1 : 0,
                      {"17x17 vertices", "33x33 vertices"});
    builder.addSliderFloat("lod_altitude_blend", "Altitude Blend",
                           oceanContent_.lodAltitudeBlend, 0.0f, 1.0f);

    // --- Whitewater: Break Event Field parameters ---
    const auto& wwBreak = whitewater_.breakFieldParams();
    builder.addSliderFloat("ww_jacobian_release", "Break Jacobian Release",
                           wwBreak.jacobianRelease, 0.3f, 1.0f);
    builder.addSliderFloat("ww_jacobian_hard", "Break Jacobian Hard",
                           wwBreak.jacobianHard, 0.0f, 0.8f);
    builder.addSliderFloat("ww_curv_min", "Crest Curvature Min",
                           wwBreak.curvatureMin, 0.0f, 0.05f);
    builder.addSliderFloat("ww_curv_max", "Crest Curvature Max",
                           wwBreak.curvatureMax, 0.005f, 0.2f);
    builder.addSliderFloat("ww_speed_min", "Break Speed Min",
                           wwBreak.speedMin, 0.0f, 5.0f);
    builder.addSliderFloat("ww_speed_max", "Break Speed Max",
                           wwBreak.speedMax, 1.0f, 10.0f);
    builder.addSliderFloat("ww_comp_power", "Compression Power",
                           wwBreak.compressionPower, 0.5f, 4.0f);
    builder.addSliderFloat("ww_crest_power", "Crestness Power",
                           wwBreak.crestPower, 0.5f, 4.0f);
    builder.addSliderFloat("ww_onset_gain", "Onset Gain",
                           wwBreak.onsetGain, 0.0f, 2.0f);
    builder.addSliderFloat("ww_enter", "Event Enter Threshold",
                           wwBreak.enterThreshold, 0.0f, 0.5f);
    builder.addSliderFloat("ww_exit", "Event Exit Threshold",
                           wwBreak.exitThreshold, 0.0f, 0.5f);
    builder.addSliderFloat("ww_filter", "Event Filter Alpha",
                           wwBreak.filterAlpha, 0.0f, 1.0f);

    // --- Whitewater: emission parameters ---
    const auto& wwEmit = whitewater_.emitParams();
    builder.addSliderFloat("ww_spawn_rate", "Spawn Rate", wwEmit.spawnRate, 0.0f, 10000.0f);
    builder.addSliderFloat("ww_candidates", "Candidates/Cell", static_cast<float>(wwEmit.candidatesPerCell), 1.0f, 8.0f);
    builder.addSliderFloat("ww_cone_angle", "Cone Angle (rad)", wwEmit.coneAngle, 0.0f, 1.5f);
    builder.addSliderFloat("ww_n_imp_min", "Normal Impulse Min", wwEmit.normalImpulseMin, 0.0f, 5.0f);
    builder.addSliderFloat("ww_n_imp_max", "Normal Impulse Max", wwEmit.normalImpulseMax, 0.0f, 10.0f);
    builder.addSliderFloat("ww_t_imp_min", "Tangent Impulse Min", wwEmit.tangentImpulseMin, 0.0f, 5.0f);
    builder.addSliderFloat("ww_t_imp_max", "Tangent Impulse Max", wwEmit.tangentImpulseMax, 0.0f, 10.0f);
    builder.addSliderFloat("ww_turbulence", "Turbulence Impulse", wwEmit.turbulenceImpulse, 0.0f, 3.0f);

    // --- Whitewater: debug render toggles ---
    builder.addToggle("ww_show_lines", "Particle Velocity Lines", showParticleLines_);
    builder.addToggle("ww_debug_colors", "Particle Type Colors", showParticleDebugColors_);
    builder.addSliderFloat("ww_line_scale", "Velocity Line Scale", particleLineScale_, 0.05f, 2.0f);
    builder.addToggle("ww_show_curl", "Particle Curl Lines", showParticleCurlLines_);
    builder.addToggle("ww_show_impacts", "Particle Impact Quads", showParticleImpacts_);
    builder.addChoice("ww_color_mode", "Particle Color Mode", particleColorMode_,
                      {"Type colors", "Inversion residual", "LOD class"});

    // --- Whitewater: ticket-2 physics / collision / LOD ---
    const auto& wwPhys = whitewater_.physicsParams();
    builder.addSliderFloat("ww_drag_lin_0", "Linear Drag Spray", wwPhys.linearDrag[0], 0.0f, 2.0f);
    builder.addSliderFloat("ww_drag_lin_1", "Linear Drag Spume", wwPhys.linearDrag[1], 0.0f, 2.0f);
    builder.addSliderFloat("ww_drag_lin_2", "Linear Drag Mist", wwPhys.linearDrag[2], 0.0f, 2.0f);
    builder.addSliderFloat("ww_grav_0", "Gravity Scale Spray", wwPhys.gravityScale[0], 0.0f, 2.0f);
    builder.addSliderFloat("ww_grav_1", "Gravity Scale Spume", wwPhys.gravityScale[1], 0.0f, 2.0f);
    builder.addSliderFloat("ww_grav_2", "Gravity Scale Mist", wwPhys.gravityScale[2], 0.0f, 2.0f);
    builder.addSliderFloat("ww_turb_0", "Turbulence Spray", wwPhys.turbulenceStrength[0], 0.0f, 2.0f);
    builder.addSliderFloat("ww_turb_1", "Turbulence Spume", wwPhys.turbulenceStrength[1], 0.0f, 2.0f);
    builder.addSliderFloat("ww_turb_2", "Turbulence Mist", wwPhys.turbulenceStrength[2], 0.0f, 2.0f);

    const auto& wwColl = whitewater_.collisionParams();
    builder.addSliderFloat("ww_coll_eps", "Collision Epsilon", wwColl.collisionEpsilon, 0.0f, 0.1f);

    const auto& wwLod = whitewater_.lodParams();
    builder.addSliderFloat("ww_lod_near", "LOD Near Dist", wwLod.nearDist, 5.0f, 100.0f);
    builder.addSliderFloat("ww_lod_mid", "LOD Mid Dist", wwLod.midDist, 20.0f, 200.0f);
    builder.addSliderFloat("ww_spawn_budget", "Spawn Budget", wwLod.spawnBudget, 100.0f, 6000.0f);

    const auto& wwTog = whitewater_.debugToggles();
    builder.addToggle("ww_toggle_gravity", "Enable Gravity", wwTog.enableGravity != 0);
    builder.addToggle("ww_toggle_drag", "Enable Drag", wwTog.enableDrag != 0);
    builder.addToggle("ww_toggle_wind", "Enable Wind", wwTog.enableWind != 0);
    builder.addToggle("ww_toggle_turbulence", "Enable Turbulence", wwTog.enableTurbulence != 0);
    builder.addToggle("ww_toggle_collision", "Enable Collision", wwTog.enableCollision != 0);
    builder.addToggle("ww_toggle_substeps", "Enable Substeps", wwTog.enableSubsteps != 0);
}

void OceanFftPlanScenario::applyControlChange(const ScenarioControlChange& change) {
    if (change.id == "boat_control") {
        boatControlEnabled_ = change.boolValue;
        firstFrame_ = boatControlEnabled_;
        if (!boatControlEnabled_) {
            boat_.setControl(0.0f, 0.0f);
        }
    } else if (change.id == "boat_reset") {
        const auto& samples = surfaceQuery_.samples();
        boat_.reset(surfaceQuery_.hasValidSamples() ? samples[4].height : 0.0f, true);
        chaseHeading_ = boat_.forward();
        chaseHeading_.y = 0.0f;
        chaseHeading_ = glm::normalize(chaseHeading_);
        firstFrame_ = boatControlEnabled_;
    } else if (change.id == "boat_buoyancy") {
        boat_.buoyancyScale = change.floatValue;
    } else if (change.id == "boat_damping") {
        boat_.waterDamping = change.floatValue;
    } else if (change.id == "boat_thrust") {
        boat_.maxThrust = change.floatValue;
    } else if (change.id == "boat_stability") {
        boat_.stability = change.floatValue;
    } else if (change.id == "animate_time") {
        environmentState_.animateTime = change.boolValue;
    } else if (change.id == "sea_state") {
        oceanFft_.setSeaState(change.floatValue);
    } else if (change.id == "wave_scale") {
        // Render-time displacement scaling (Phase 2 dramatization A): the
        // shaders scale geometry + normals by uDisplacementScale each frame;
        // the spectrum (and its sigma calibration, which relies on
        // globalAmplitude == 1.0) is NOT rebuilt.
        waveScale_ = change.floatValue;
        oceanContent_.displacementScale = change.floatValue;
        oceanFft_.foamParams().waveScale = change.floatValue;
        boatWaveSettleFrames_ = 8;
    } else if (change.id == "swell_intensity") {
        // Intensity feeds directly from the slider (do NOT read the old
        // value first); setSwellParams clamps and marks the spectrum dirty.
        oceanFft_.setSwellParams(change.floatValue, swellDirDeg_, swellGamma_, swellWavelength_);
    } else if (change.id == "swell_direction") {
        swellDirDeg_ = change.floatValue;
        oceanFft_.setSwellParams(oceanFft_.swellIntensity(), swellDirDeg_, swellGamma_, swellWavelength_);
    } else if (change.id == "swell_gamma") {
        swellGamma_ = change.floatValue;
        oceanFft_.setSwellParams(oceanFft_.swellIntensity(), swellDirDeg_, swellGamma_, swellWavelength_);
    } else if (change.id == "swell_wavelength") {
        swellWavelength_ = change.floatValue;
        oceanFft_.setSwellParams(oceanFft_.swellIntensity(), swellDirDeg_, swellGamma_, swellWavelength_);
    } else if (change.id == "time_scale") {
        environmentState_.timeScale = change.floatValue;
    } else if (change.id == "ocean_time_scale") {
        oceanContent_.timeScale = change.floatValue;
    } else if (change.id == "lambda_x") {
        oceanFft_.globalParams().lambdaX = change.floatValue;
    } else if (change.id == "lambda_z") {
        oceanFft_.globalParams().lambdaZ = change.floatValue;
    } else if (change.id == "cascade_0") {
        oceanContent_.cascadeEnabled[0] = change.boolValue;
    } else if (change.id == "cascade_1") {
        oceanContent_.cascadeEnabled[1] = change.boolValue;
    } else if (change.id == "cascade_2") {
        oceanContent_.cascadeEnabled[2] = change.boolValue;
    } else if (change.id == "cascade_3") {
        oceanContent_.cascadeEnabled[3] = change.boolValue;
    } else if (change.id == "debug_waves") {
        oceanContent_.debugWaves = change.intValue;
    } else if (change.id == "disp_w_0") {
        oceanFft_.cascadeParams(0).displacementWeight = change.floatValue;
    } else if (change.id == "disp_w_1") {
        oceanFft_.cascadeParams(1).displacementWeight = change.floatValue;
    } else if (change.id == "disp_w_2") {
        oceanFft_.cascadeParams(2).displacementWeight = change.floatValue;
    } else if (change.id == "disp_w_3") {
        oceanFft_.cascadeParams(3).displacementWeight = change.floatValue;
    } else if (change.id == "slope_w_0") {
        oceanFft_.cascadeParams(0).slopeWeight = change.floatValue;
    } else if (change.id == "slope_w_1") {
        oceanFft_.cascadeParams(1).slopeWeight = change.floatValue;
    } else if (change.id == "slope_w_2") {
        oceanFft_.cascadeParams(2).slopeWeight = change.floatValue;
    } else if (change.id == "slope_w_3") {
        oceanFft_.cascadeParams(3).slopeWeight = change.floatValue;
    } else if (change.id == "fade_scale") {
        fadeScale_ = change.floatValue;
    } else if (change.id == "sun_intensity") {
        environmentState_.sunIntensity = change.floatValue;
    } else if (change.id == "roughness") {
        oceanContent_.roughness = change.floatValue;
    } else if (change.id == "normal_strength") {
        oceanContent_.normalStrength = change.floatValue;
    } else if (change.id == "env_strength") {
        oceanContent_.environmentStrength = change.floatValue;
    } else if (change.id == "spec_glint") {
        oceanContent_.specNormalStrength = change.floatValue;
    } else if (change.id == "fog_density") {
        oceanContent_.fogDensity = change.floatValue;
    } else if (change.id == "transmission") {
        oceanContent_.transmissionStrength = change.floatValue;
    } else if (change.id == "wave_peak") {
        oceanContent_.wavePeakStrength = change.floatValue;
    } else if (change.id == "foam_strength") {
        oceanContent_.foamStrength = change.floatValue;
    } else if (change.id == "foam_threshold") {
        oceanFft_.foamParams().jacobianThreshold = change.floatValue;
    } else if (change.id == "foam_crest_gate") {
        oceanFft_.foamParams().foamCrestGate = change.floatValue;
    } else if (change.id == "foam_fresh_decay") {
        oceanFft_.foamParams().foamFreshDecayRate = change.floatValue;
    } else if (change.id == "foam_old_decay") {
        oceanFft_.foamParams().foamOldDecayRate = change.floatValue;
    } else if (change.id == "foam_aging_transfer") {
        oceanFft_.foamParams().foamAgingTransferRate = change.floatValue;
    } else if (change.id == "foam_old_tint") {
        oceanContent_.foamOldColorScale = change.floatValue;
    } else if (change.id == "foam_grain") {
        oceanContent_.foamNormalStrength = change.floatValue;
    } else if (change.id == "shading_debug_mode") {
        oceanContent_.debugShadingMode = change.intValue;
    } else if (change.id == "lod_distance_factor") {
        oceanContent_.lodDistanceFactor = change.floatValue;
    } else if (change.id == "lod_morph") {
        oceanContent_.lodMorphEnabled = change.boolValue;
    } else if (change.id == "lod_grid") {
        oceanContent_.lodGridCells = (change.intValue == 1) ? 32 : 16;
    } else if (change.id == "lod_altitude_blend") {
        oceanContent_.lodAltitudeBlend = change.floatValue;
    } else if (change.id == "ww_jacobian_release") {
        whitewater_.breakFieldParams().jacobianRelease = change.floatValue;
    } else if (change.id == "ww_jacobian_hard") {
        whitewater_.breakFieldParams().jacobianHard = change.floatValue;
    } else if (change.id == "ww_curv_min") {
        whitewater_.breakFieldParams().curvatureMin = change.floatValue;
    } else if (change.id == "ww_curv_max") {
        whitewater_.breakFieldParams().curvatureMax = change.floatValue;
    } else if (change.id == "ww_speed_min") {
        whitewater_.breakFieldParams().speedMin = change.floatValue;
    } else if (change.id == "ww_speed_max") {
        whitewater_.breakFieldParams().speedMax = change.floatValue;
    } else if (change.id == "ww_comp_power") {
        whitewater_.breakFieldParams().compressionPower = change.floatValue;
    } else if (change.id == "ww_crest_power") {
        whitewater_.breakFieldParams().crestPower = change.floatValue;
    } else if (change.id == "ww_onset_gain") {
        whitewater_.breakFieldParams().onsetGain = change.floatValue;
    } else if (change.id == "ww_enter") {
        whitewater_.breakFieldParams().enterThreshold = change.floatValue;
    } else if (change.id == "ww_exit") {
        whitewater_.breakFieldParams().exitThreshold = change.floatValue;
    } else if (change.id == "ww_filter") {
        whitewater_.breakFieldParams().filterAlpha = change.floatValue;
    } else if (change.id == "ww_spawn_rate") {
        whitewater_.emitParams().spawnRate = change.floatValue;
    } else if (change.id == "ww_candidates") {
        whitewater_.emitParams().candidatesPerCell = static_cast<int>(change.floatValue);
    } else if (change.id == "ww_cone_angle") {
        whitewater_.emitParams().coneAngle = change.floatValue;
    } else if (change.id == "ww_n_imp_min") {
        whitewater_.emitParams().normalImpulseMin = change.floatValue;
    } else if (change.id == "ww_n_imp_max") {
        whitewater_.emitParams().normalImpulseMax = change.floatValue;
    } else if (change.id == "ww_t_imp_min") {
        whitewater_.emitParams().tangentImpulseMin = change.floatValue;
    } else if (change.id == "ww_t_imp_max") {
        whitewater_.emitParams().tangentImpulseMax = change.floatValue;
    } else if (change.id == "ww_turbulence") {
        whitewater_.emitParams().turbulenceImpulse = change.floatValue;
    } else if (change.id == "ww_show_lines") {
        showParticleLines_ = change.boolValue;
    } else if (change.id == "ww_debug_colors") {
        showParticleDebugColors_ = change.boolValue;
    } else if (change.id == "ww_line_scale") {
        particleLineScale_ = change.floatValue;
    } else if (change.id == "ww_show_curl") {
        showParticleCurlLines_ = change.boolValue;
    } else if (change.id == "ww_show_impacts") {
        showParticleImpacts_ = change.boolValue;
    } else if (change.id == "ww_color_mode") {
        particleColorMode_ = change.intValue;
    } else if (change.id == "ww_drag_lin_0") {
        whitewater_.physicsParams().linearDrag[0] = change.floatValue;
    } else if (change.id == "ww_drag_lin_1") {
        whitewater_.physicsParams().linearDrag[1] = change.floatValue;
    } else if (change.id == "ww_drag_lin_2") {
        whitewater_.physicsParams().linearDrag[2] = change.floatValue;
    } else if (change.id == "ww_grav_0") {
        whitewater_.physicsParams().gravityScale[0] = change.floatValue;
    } else if (change.id == "ww_grav_1") {
        whitewater_.physicsParams().gravityScale[1] = change.floatValue;
    } else if (change.id == "ww_grav_2") {
        whitewater_.physicsParams().gravityScale[2] = change.floatValue;
    } else if (change.id == "ww_turb_0") {
        whitewater_.physicsParams().turbulenceStrength[0] = change.floatValue;
    } else if (change.id == "ww_turb_1") {
        whitewater_.physicsParams().turbulenceStrength[1] = change.floatValue;
    } else if (change.id == "ww_turb_2") {
        whitewater_.physicsParams().turbulenceStrength[2] = change.floatValue;
    } else if (change.id == "ww_coll_eps") {
        whitewater_.collisionParams().collisionEpsilon = change.floatValue;
    } else if (change.id == "ww_lod_near") {
        whitewater_.lodParams().nearDist = change.floatValue;
    } else if (change.id == "ww_lod_mid") {
        whitewater_.lodParams().midDist = change.floatValue;
    } else if (change.id == "ww_spawn_budget") {
        whitewater_.lodParams().spawnBudget = change.floatValue;
    } else if (change.id == "ww_toggle_gravity") {
        whitewater_.debugToggles().enableGravity = change.boolValue ? 1 : 0;
    } else if (change.id == "ww_toggle_drag") {
        whitewater_.debugToggles().enableDrag = change.boolValue ? 1 : 0;
    } else if (change.id == "ww_toggle_wind") {
        whitewater_.debugToggles().enableWind = change.boolValue ? 1 : 0;
    } else if (change.id == "ww_toggle_turbulence") {
        whitewater_.debugToggles().enableTurbulence = change.boolValue ? 1 : 0;
    } else if (change.id == "ww_toggle_collision") {
        whitewater_.debugToggles().enableCollision = change.boolValue ? 1 : 0;
    } else if (change.id == "ww_toggle_substeps") {
        whitewater_.debugToggles().enableSubsteps = change.boolValue ? 1 : 0;
    }
}

}  // namespace engine::runtime
