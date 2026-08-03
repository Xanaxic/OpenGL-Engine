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
    // Diagnostic: force midday so the ocean shading is evaluated under
    // white sunlight and a bright sky (the default 0.08 is dawn — orange
    // sun, near-zero ambient, which makes the water look very dark).
    environmentState_.timeOfDayNormalized = 0.45f;
    environmentState_.forceRecalculate();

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
        // 45-degree aerial view: the camera is left completely alone (the
        // user flies it); this starting pose shows the wave trains the way
        // the user asked — rows of big swells from above.
        camera->Position = glm::vec3(0.0f, 60.0f, 60.0f);
        camera->Yaw      = -135.0f;
        camera->Pitch    = -45.0f;
        camera->ProcessMouseMovement(0.0f, 0.0f); // triggers updateCameraVectors
        firstFrame_ = false;
    }

    context.setEnvironmentState(&environmentState_);
    context.setSceneContent(&oceanContent_);

    const float aspect     = static_cast<float>(width_) / static_cast<float>(height_);
    // Far plane matches the quadtree ocean extent (kOceanFarPlane, ±8km);
    // the far edge is fully fogged so the clip is invisible.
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
        // Foam total-height crest gate reference (P1-4).
        oceanContent_.setSigmaTotal(oceanFft_.sigmaTotal());
    }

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

    // --- Phase 11a/12 controls ---
    // Ocean wave speed is decoupled from the environment time scale (which
    // drives the sky and defaults to a slow 0.025).
    builder.addSliderFloat("ocean_time_scale", "Ocean Time Scale", oceanContent_.timeScale,           0.0f, 4.0f);

    // --- Sea State (storminess) ---
    // 0-10 Beaufort-like slider; rebuilds the spectrum on change
    // (plan section 24.1: wind/fetch/scale require a rebuild). s=7 is a
    // 9-bft storm (Hs ~ 9 m) with heavy whitecaps.
    builder.addSliderFloat("sea_state", "Sea State 0-10", oceanFft_.seaState(), 0.0f, 10.0f);
    // R5: secondary crossing wave-system energy ratio (0 disables it).
    builder.addSliderFloat("secondary_ratio", "Secondary Wave Ratio",
                           oceanFft_.secondaryRatio(), 0.0f, 1.0f);
    // Wave Scale (stylized amplitude, research option C): linear height
    // multiplier on the spectrum amplitude, Sea-of-Thieves style. Storm +
    // Wave Scale amplifies the whole spectrum (baked at rebuild time).
    builder.addSliderFloat("wave_scale", "Wave Scale", oceanFft_.globalParams().globalAmplitude,
                           0.5f, 3.0f);
    // --- SoT-style big waves: Gerstner skeleton swells (render layer) ---
    builder.addToggle("gerstner_enabled", "Gerstner Swells", oceanContent_.gerstnerEnabled == 1);
    builder.addSliderFloat("gerstner_scale", "Gerstner Scale",
                           oceanContent_.gerstnerScale, 0.0f, 3.0f);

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
    builder.addToggle("cascade_1", "Cascade 1 (swell)", oceanContent_.cascadeEnabled[1]);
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
    builder.addChoice(
        "shading_debug_mode", "Shading Debug", oceanContent_.debugShadingMode,
        {"Final", "Normal", "Fresnel", "Specular", "Scatter", "Env Reflection", "Foam", "LOD Level", "Micro Normal"});

    // --- R6: micro-scale fBm detail normals ---
    builder.addToggle("micro_detail", "Micro Detail (fBm normals)", oceanContent_.microDetailEnabled == 1);
    builder.addSliderFloat("micro_octaves",    "Micro Octaves",    static_cast<float>(oceanContent_.microOctaves), 1.0f, 8.0f);
    builder.addSliderFloat("micro_freq",       "Micro Frequency",  oceanContent_.microFrequency, 0.1f, 4.0f);
    builder.addSliderFloat("micro_amp",        "Micro Amplitude",  oceanContent_.microAmplitude, 0.0f, 1.0f);
    builder.addSliderFloat("micro_speed",      "Micro Speed",      oceanContent_.microSpeed,     0.0f, 4.0f);
    builder.addSliderFloat("micro_strength",   "Micro Strength",   oceanContent_.microStrength,  0.0f, 4.0f);
    builder.addSliderFloat("micro_fade_start", "Micro Fade Start", oceanContent_.microFadeStart, 0.0f, 500.0f);
    builder.addSliderFloat("micro_fade_end",   "Micro Fade End",   oceanContent_.microFadeEnd,   50.0f, 2000.0f);

    // --- R8: foam distance fade ---
    builder.addSliderFloat("foam_fade_start", "Foam Fade Start", oceanContent_.foamFadeStart, 0.0f, 5000.0f);
    builder.addSliderFloat("foam_fade_end",   "Foam Fade End",   oceanContent_.foamFadeEnd,   500.0f, 10000.0f);
    builder.addSliderFloat("crest_foam_strength",  "Crest Foam",        oceanContent_.crestFoamStrength,  0.0f, 2.0f);
    builder.addSliderFloat("crest_foam_threshold", "Crest Foam Height", oceanContent_.crestFoamThreshold, 0.2f, 2.0f);

    // --- Quadtree LOD controls ---
    builder.addSliderFloat("lod_distance_factor", "LOD Distance Factor",
                           oceanContent_.lodDistanceFactor, 2.0f, 32.0f);
    builder.addToggle("lod_morph", "LOD Morph (seams)", oceanContent_.lodMorphEnabled);
    builder.addChoice("lod_grid", "Tile Grid", oceanContent_.lodGridCells == 32 ? 1 : 0,
                      {"17x17 vertices", "33x33 vertices"});
    // R7: altitude-aware distance metric (0 = horizontal distance, legacy).
    builder.addSliderFloat("lod_altitude_blend", "Altitude Blend",
                           oceanContent_.lodAltitudeBlend, 0.0f, 1.0f);
}

void OceanFftPlanScenario::applyControlChange(const ScenarioControlChange& change) {
    if (change.id == "animate_time") {
        environmentState_.animateTime = change.boolValue;
    } else if (change.id == "sea_state") {
        oceanFft_.setSeaState(change.floatValue);
    } else if (change.id == "secondary_ratio") {
        oceanFft_.setSecondaryRatio(change.floatValue);
    } else if (change.id == "wave_scale") {
        // Amplitude multiplier is baked into the spectrum (spectrum.comp
        // reads uGlobalAmplitude at rebuild time), so it needs a rebuild.
        oceanFft_.globalParams().globalAmplitude = change.floatValue;
        oceanFft_.markSpectrumDirty();
    } else if (change.id == "gerstner_enabled") {
        oceanContent_.gerstnerEnabled = change.boolValue ? 1 : 0;
    } else if (change.id == "gerstner_scale") {
        oceanContent_.gerstnerScale = change.floatValue;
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
    } else if (change.id == "micro_detail") {
        oceanContent_.microDetailEnabled = change.boolValue ? 1 : 0;
    } else if (change.id == "micro_octaves") {
        oceanContent_.microOctaves = static_cast<int>(change.floatValue);
    } else if (change.id == "micro_freq") {
        oceanContent_.microFrequency = change.floatValue;
    } else if (change.id == "micro_amp") {
        oceanContent_.microAmplitude = change.floatValue;
    } else if (change.id == "micro_speed") {
        oceanContent_.microSpeed = change.floatValue;
    } else if (change.id == "micro_strength") {
        oceanContent_.microStrength = change.floatValue;
    } else if (change.id == "micro_fade_start") {
        oceanContent_.microFadeStart = change.floatValue;
    } else if (change.id == "micro_fade_end") {
        oceanContent_.microFadeEnd = change.floatValue;
    } else if (change.id == "foam_fade_start") {
        oceanContent_.foamFadeStart = change.floatValue;
    } else if (change.id == "foam_fade_end") {
        oceanContent_.foamFadeEnd = change.floatValue;
    } else if (change.id == "crest_foam_strength") {
        oceanContent_.crestFoamStrength = change.floatValue;
    } else if (change.id == "crest_foam_threshold") {
        oceanContent_.crestFoamThreshold = change.floatValue;
    }
}

}  // namespace engine::runtime
