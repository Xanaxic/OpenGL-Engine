// Runs the production ocean pipeline in a hidden GL context. PPM output is
// deliberately uncompressed and requires no screenshot library or editor UI.
#include "engine/asset/asset_manager.h"
#include "engine/renderer/render_context.h"
#include "engine/runtime/ocean_fft_plan_scenario.h"
#include "engine/scene/environment_state.h"
#include "camera.h"
#include "ocean_foam_gpu_checks.h"
#include "ocean_foam_coverage_gpu_checks.h"
#include "ocean_optics_gpu_checks.h"
#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <sstream>
#include <vector>

namespace {
int errors = 0;
void APIENTRY glMessage(GLenum, GLenum type, GLuint, GLenum, GLsizei, const GLchar* message, const void*) {
    if (type == GL_DEBUG_TYPE_ERROR) {
        ++errors;
        if (errors <= 10) std::cerr << "GL ERROR: " << message << '\n';
    }
}

void saveTexture(GLuint texture, const std::filesystem::path& path, bool hdr) {
    int width = 0, height = 0;
    glGetTextureLevelParameteriv(texture, 0, GL_TEXTURE_WIDTH, &width);
    glGetTextureLevelParameteriv(texture, 0, GL_TEXTURE_HEIGHT, &height);
    std::vector<float> pixels(width * height * 4);
    glGetTextureImage(texture, 0, GL_RGBA, GL_FLOAT,
                      static_cast<GLsizei>(pixels.size() * sizeof(float)), pixels.data());
    float peak = 0.0f;
    for (float value : pixels) {
        if (!std::isfinite(value)) { ++errors; break; }
        peak = std::max(peak, value);
    }
    std::cout << path.filename().string() << ": " << width << 'x' << height << " peak=" << peak << '\n';
    if (path.filename() == "foam-coverage") {
        double sum = 0.0;
        size_t water = 0, covered = 0;
        for (size_t i = 0; i < pixels.size(); i += 4) {
            if (pixels[i + 3] < 0.5f) continue;
            // The foam debug view is achromatic. Exclude the colored boat.
            if (std::abs(pixels[i] - pixels[i + 1]) + std::abs(pixels[i] - pixels[i + 2]) > 0.001f) continue;
            ++water; sum += pixels[i];
            if (pixels[i] > 0.15f) ++covered;
        }
        if (water == 0) ++errors;
        std::cout << "Foam coverage: mean=" << sum / std::max(size_t(1), water)
                  << " areaAbove15Percent=" << double(covered) / std::max(size_t(1), water) << '\n';
    }
    if (hdr) return;
    std::ofstream out(path, std::ios::binary);
    out << "P6\n" << width << ' ' << height << "\n255\n";
    for (int y = height - 1; y >= 0; --y) {
        for (int x = 0; x < width; ++x) {
            for (int c = 0; c < 3; ++c) {
                const auto value = static_cast<unsigned char>(std::clamp(pixels[(y * width + x) * 4 + c], 0.0f, 1.0f) * 255.0f + 0.5f);
                out.write(reinterpret_cast<const char*>(&value), 1);
            }
        }
    }
    if (!out) ++errors;
}
}

int main(int argc, char** argv) {
    if (argc < 2) { std::cerr << "Usage: OceanRenderCapture output-dir [sea-state=2] [dt=0.05] [motion|still|check|diagnose|decay|glint-motion|grid-motion] [wave-scale=1] [cascade-mask=15]\n"; return 2; }
    const std::filesystem::path output(argv[1]);
    std::filesystem::create_directories(output);
    const float seaState = argc > 2 ? std::stof(argv[2]) : 2.0f;
    const float dt = argc > 3 ? std::stof(argv[3]) : 0.05f;
    if (!(dt > 0.0f && dt <= 0.1f)) return 2;
    if (!glfwInit()) return 2;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 6);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, GLFW_TRUE);
    GLFWwindow* window = glfwCreateWindow(1280, 720, "Ocean capture", nullptr, nullptr);
    if (!window) { glfwTerminate(); return 2; }
    glfwMakeContextCurrent(window);
    if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress))) return 2;
    glEnable(GL_DEBUG_OUTPUT);
    glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
    glDebugMessageCallback(glMessage, nullptr);
    std::cout << "GPU: " << glGetString(GL_RENDERER) << '\n';
    errors += checkOceanFoamGpu();
    errors += checkOceanFoamCoverageGpu(output);
    errors += checkOceanOpticsGpu();
    if (argc > 4 && std::string(argv[4]) == "check") {
        glfwDestroyWindow(window);
        glfwTerminate();
        return errors ? 1 : 0;
    }
    {
        engine::asset::AssetManager assets;
        engine::runtime::OceanFftPlanScenario scene(assets);
        engine::renderer::RenderContext context;
        Camera camera(glm::vec3(0.0f, 18.0f, 60.0f));
        scene.onAttach();
        scene.onResize(1280, 720);
        auto control = [&](const char* id, float value, bool toggle = false, int choice = 0) {
            engine::runtime::ScenarioControlChange change;
            change.id = id; change.floatValue = value; change.boolValue = toggle; change.intValue = choice;
            scene.applyControlChange(change);
        };
        control("boat_control", 0.0f);
        control("animate_time", 0.0f);
        control("sea_state", seaState);
        if (argc > 5) control("wave_scale", std::stof(argv[5]));
        const int cascadeMask = argc > 6 ? std::stoi(argv[6]) : 15;
        for (int i = 0; i < 4; ++i) {
            const std::string id = "cascade_" + std::to_string(i);
            control(id.c_str(), 0.0f, (cascadeMask & (1 << i)) != 0);
        }
        auto render = [&] {
            context.beginFrame(1280, 720, &camera, &assets);
            scene.onRender(context);
            glFinish();
        };
        camera.Pitch = -24.0f; camera.Yaw = -90.0f;
        camera.ProcessMouseMovement(0.0f, 0.0f);
        const std::string mode = argc > 4 ? argv[4] : "still";
        const float warmup = mode == "diagnose" ? 24.0f : 12.0f;
        // Warm both material foam channels at a deterministic wave phase.
        GLuint frameQuery = 0;
        glGenQueries(1, &frameQuery);
        double completeFrameMilliseconds = 0.0;
        const int warmupFrames = static_cast<int>(std::lround(warmup / dt));
        for (int frame = 0; frame < warmupFrames; ++frame) {
            const bool timed = frame >= warmupFrames - 8;
            if (timed) glBeginQuery(GL_TIME_ELAPSED, frameQuery);
            scene.onUpdate(dt);
            // Advance the production query ring with a rendered frame.
            render();
            if (timed) {
                glEndQuery(GL_TIME_ELAPSED);
                GLuint64 elapsed = 0;
                glGetQueryObjectui64v(frameQuery, GL_QUERY_RESULT, &elapsed);
                completeFrameMilliseconds += static_cast<double>(elapsed) / 1e6;
            }
            context.endFrame();
        }
        glDeleteQueries(1, &frameQuery);
        std::cout << "Complete update/render GPU time: " << completeFrameMilliseconds / 8.0 << " ms\n";
        GLuint timingQuery = 0;
        glGenQueries(1, &timingQuery);
        double gpuMilliseconds = 0.0;
        for (int frame = 0; frame < 8; ++frame) {
            glBeginQuery(GL_TIME_ELAPSED, timingQuery);
            render();
            glEndQuery(GL_TIME_ELAPSED);
            GLuint64 elapsed = 0;
            glGetQueryObjectui64v(timingQuery, GL_QUERY_RESULT, &elapsed);
            gpuMilliseconds += static_cast<double>(elapsed) / 1e6;
        }
        glDeleteQueries(1, &timingQuery);
        std::cout << "Scene GPU time: " << gpuMilliseconds / 8.0 << " ms\n";
        render();
        saveTexture(context.finalOutputTexture(), output / "overview.ppm", false);
        saveTexture(context.texture("scene.hdr"), output / "hdr-check", true);
        control("shading_debug_mode", 0.0f, false, 6);
        render(); saveTexture(context.finalOutputTexture(), output / "foam.ppm", false);
        saveTexture(context.texture("scene.hdr"), output / "foam-coverage", true);
        control("shading_debug_mode", 0.0f, false, 0);
        // Close oblique view exposes hard bands and directional texture
        // stretching that are easy to miss in a horizon-level composition.
        camera.Position = glm::vec3(25.0f, 12.0f, 30.0f);
        camera.Pitch = -38.0f; camera.Yaw = -90.0f;
        camera.ProcessMouseMovement(0.0f, 0.0f);
        render(); saveTexture(context.finalOutputTexture(), output / "oblique.ppm", false);
        for (int mode : {1, 4, 5, 6, 9, 10, 11, 12, 13, 14, 15}) {
            control("shading_debug_mode", 0.0f, false, mode);
            render();
            saveTexture(context.finalOutputTexture(), output / ("oblique-" + std::to_string(mode) + ".ppm"), false);
        }
        control("shading_debug_mode", 0.0f, false, 0);
        camera.Position = glm::vec3(0.0f, 45.0f, 25.0f);
        camera.Pitch = -60.0f; camera.ProcessMouseMovement(0.0f, 0.0f);
        render(); saveTexture(context.finalOutputTexture(), output / "high.ppm", false);
        camera.Position = glm::vec3(25.0f, 5.0f, 30.0f);
        camera.Pitch = -12.0f; camera.ProcessMouseMovement(0.0f, 0.0f);
        render(); saveTexture(context.finalOutputTexture(), output / "low.ppm", false);
        control("shading_debug_mode", 0.0f, false, 6);
        render(); saveTexture(context.finalOutputTexture(), output / "low-foam.ppm", false);
        control("shading_debug_mode", 0.0f, false, 0);
        // Sweep daylight with the wave field frozen. Facing the sun makes
        // crest transmission and grazing highlight errors easy to inspect.
        auto* environment = context.environmentState();
        for (const auto& sample : std::vector<std::pair<const char*, float>>{{"noon", 0.25f}, {"sunset", 0.47f}, {"night", 0.8f}}) {
            environment->timeOfDayNormalized = sample.second;
            environment->forceRecalculate();
            camera.Yaw = glm::degrees(std::atan2(environment->sunDirection.z, environment->sunDirection.x));
            camera.ProcessMouseMovement(0.0f, 0.0f);
            render(); saveTexture(context.finalOutputTexture(), output / (std::string(sample.first) + ".ppm"), false);
            saveTexture(context.texture("scene.hdr"), output / (std::string(sample.first) + "-hdr-check"), true);
        }
        // Isolate direct sun reflection from foam under a fixed sun/view.
        environment->timeOfDayNormalized = 0.08f;
        environment->forceRecalculate();
        camera.Position = glm::vec3(25.0f, 8.0f, 30.0f);
        camera.Yaw = glm::degrees(std::atan2(environment->sunDirection.z, environment->sunDirection.x));
        camera.Pitch = -18.0f; camera.ProcessMouseMovement(0.0f, 0.0f);
        render(); saveTexture(context.finalOutputTexture(), output / "glint-foam.ppm", false);
        control("foam_strength", 0.0f);
        render(); saveTexture(context.finalOutputTexture(), output / "glint-water.ppm", false);
        saveTexture(context.texture("scene.hdr"), output / "glint-hdr-check", true);
        control("shading_debug_mode", 0.0f, false, 3);
        render(); saveTexture(context.finalOutputTexture(), output / "glint-only.ppm", false);
        saveTexture(context.texture("scene.hdr"), output / "glint-only-hdr", true);
        for (const auto& sample : std::vector<std::pair<const char*, float>>{{"soft", 0.25f}, {"sharp", 3.0f}}) {
            control("spec_glint", sample.second);
            render(); saveTexture(context.finalOutputTexture(), output / (std::string("glint-") + sample.first + ".ppm"), false);
            saveTexture(context.texture("scene.hdr"), output / (std::string("glint-") + sample.first + "-hdr"), true);
        }
        control("spec_glint", 1.0f);
        control("shading_debug_mode", 0.0f, false, 0);
        // Frozen wave field: isolate water optics with foam hidden, viewing
        // the same surface both toward and away from a low sun.
        environment->timeOfDayNormalized = 0.12f;
        environment->forceRecalculate();
        camera.Position = glm::vec3(25.0f, 6.0f, 30.0f);
        camera.Pitch = -16.0f;
        const float sunYaw = glm::degrees(std::atan2(environment->sunDirection.z, environment->sunDirection.x));
        for (const auto& sample : std::vector<std::pair<const char*, float>>{{"backlit", sunYaw}, {"frontlit", sunYaw + 180.0f}}) {
            camera.Yaw = sample.second;
            camera.ProcessMouseMovement(0.0f, 0.0f);
            control("shading_debug_mode", 0.0f, false, 0);
            render(); saveTexture(context.finalOutputTexture(), output / (std::string(sample.first) + ".ppm"), false);
            saveTexture(context.texture("scene.hdr"), output / (std::string(sample.first) + "-hdr"), true);
            for (int mode : {4, 5, 16, 17, 18}) {
                control("shading_debug_mode", 0.0f, false, mode);
                render(); saveTexture(context.finalOutputTexture(), output / (std::string(sample.first) + "-" + std::to_string(mode) + ".ppm"), false);
                saveTexture(context.texture("scene.hdr"), output / (std::string(sample.first) + "-" + std::to_string(mode) + "-hdr"), true);
            }
        }
        control("shading_debug_mode", 0.0f, false, 0);
        control("foam_strength", 1.35f);
        if (mode == "motion" || mode == "decay" || mode == "glint-motion" || mode == "grid-motion") {
            environment->timeOfDayNormalized = mode == "glint-motion" ? 0.08f : 0.45f;
            environment->forceRecalculate();
            camera.Yaw = -90.0f;
            camera.Position = glm::vec3(25.0f, 12.0f, 30.0f);
            camera.Pitch = -38.0f;
            if (mode == "glint-motion") {
                camera.Yaw = glm::degrees(std::atan2(environment->sunDirection.z, environment->sunDirection.x));
                camera.Position = glm::vec3(25.0f, 8.0f, 30.0f);
                camera.Pitch = -18.0f;
            }
            camera.ProcessMouseMovement(0.0f, 0.0f);
            if (mode == "decay") control("foam_emit", 0.0f, false);
            const auto motion = output / (mode == "decay" ? "decay" : "motion");
            std::filesystem::create_directories(motion);
            for (int frame = 0; frame < (mode == "decay" ? 240 : 120); ++frame) {
                if (mode == "grid-motion") camera.Position.x = 25.0f + 0.75f * frame;
                scene.onUpdate(1.0f / 30.0f);
                render();
                std::ostringstream name;
                name << std::setw(4) << std::setfill('0') << frame << ".ppm";
                saveTexture(context.finalOutputTexture(), motion / name.str(), false);
                context.endFrame();
            }
        }
        scene.onDetach();
    }
    glfwDestroyWindow(window);
    glfwTerminate();
    std::cout << "Capture errors: " << errors << '\n';
    return errors ? 1 : 0;
}
