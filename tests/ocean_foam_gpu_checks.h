#pragma once
#include "engine/core/paths.h"
#include <glad/glad.h>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>
#include "ocean_foam_source_gpu_checks.h"

// Execute the production compute shader on a small synthetic material grid.
// These checks validate numerical behavior, not the appearance of the ocean.
inline int checkOceanFoamGpu() {
    std::ifstream file(engine::core::Paths::shader("scene/ocean_fft_plan_foam.comp"));
    const std::string source((std::istreambuf_iterator<char>(file)), {});
    const char* text = source.c_str();
    GLuint shader = glCreateShader(GL_COMPUTE_SHADER);
    glShaderSource(shader, 1, &text, nullptr);
    glCompileShader(shader);
    int ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) { glDeleteShader(shader); return 1; }
    GLuint program = glCreateProgram();
    glAttachShader(program, shader);
    glLinkProgram(program);
    glDeleteShader(shader);
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) { glDeleteProgram(program); return 1; }
    constexpr int side = 8, pixels = side * side;
    GLuint textures[3]{};
    glCreateTextures(GL_TEXTURE_2D_ARRAY, 3, textures);
    glTextureStorage3D(textures[0], 1, GL_RGBA16F, side, side, 2);
    for (int i = 1; i < 3; ++i) {
        glTextureStorage3D(textures[i], 1, GL_RGBA32F, side, side, 2);
    }
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "uSpectrumSize"), side);
    glUniform1i(glGetUniformLocation(program, "uCascade"), 0);
    glUniform1f(glGetUniformLocation(program, "uTransferRate"), 1.25f);
    glBindImageTexture(0, textures[0], 0, GL_TRUE, 0, GL_READ_ONLY, GL_RGBA16F);
    auto run = [&](std::vector<float> state, float birth, float area,
                   float dt, float diffusionWeight, int steps, float k, float d, float lifetime = 1.0f, int shift = 0) {
        std::vector<float> sourceArea(pixels * 4);
        for (int p = 0; p < pixels; ++p) { sourceArea[4 * p] = birth; sourceArea[4 * p + 1] = area; sourceArea[4 * p + 2] = lifetime; }
        glTextureSubImage3D(textures[0], 0, 0, 0, 0, side, side, 1, GL_RGBA, GL_FLOAT, sourceArea.data());
        glTextureSubImage3D(textures[1], 0, 0, 0, 0, side, side, 1, GL_RGBA, GL_FLOAT, state.data());
        glUniform1f(glGetUniformLocation(program, "uDeltaTime"), dt);
        glUniform1f(glGetUniformLocation(program, "uDiffusionWeight"), diffusionWeight);
        glUniform1f(glGetUniformLocation(program, "uFreshDecay"), k);
        glUniform1f(glGetUniformLocation(program, "uOldDecay"), d);
        glUniform2i(glGetUniformLocation(program, "uHistoryShift"), shift, 0);
        glUniform3f(glGetUniformLocation(program, "uCurrentGrid"), float(shift), 0, float(side));
        int read = 1, write = 2;
        for (int step = 0; step < steps; ++step) {
            glBindImageTexture(1, textures[read], 0, GL_TRUE, 0, GL_READ_ONLY, GL_RGBA32F);
            glBindImageTexture(2, textures[write], 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA32F);
            glDispatchCompute(1, 1, 1);
            glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
            std::swap(read, write);
        }
        glMemoryBarrier(GL_TEXTURE_UPDATE_BARRIER_BIT);
        glGetTextureSubImage(textures[read], 0, 0, 0, 0, side, side, 1, GL_RGBA, GL_FLOAT,
                          static_cast<GLsizei>(state.size() * sizeof(float)), state.data());
        return state;
    };
    int failures = 0;
    auto check = [&](bool passed, const char* name) {
        std::cout << "Foam GPU " << name << ": " << (passed ? "PASS" : "FAIL") << '\n';
        if (!passed) ++failures;
    };
    std::vector<float> empty(pixels * 4, 0.0f);
    for (int p = 0; p < pixels; ++p) empty[4 * p + 1] = 1.0f;
    // First-frame birth must be positive with a finite rise, not instantly
    // equal to the source or an opaque unit mask.
    const auto first = run(empty, 4.0f, 1.0f, 0.05f, 0.0f, 1, 4.0f, 0.22f);
    check(std::abs(first[0] - (1.0 - std::exp(-0.2))) < 0.001 && first[3] > 0.0f,
          "continuous first-frame birth");
    // Compare the real history format against the exact solution, including
    // the equal-rate limit k == d. Float16 failed this at high frame rates.
    for (float d : {0.22f, 4.0f}) {
        bool passed = true;
        const double t = 3.0, k = 4.0;
        const double ea = std::exp(-k * t), er = std::exp(-d * t);
        const double coupled = d == k ? t * er : (er - ea) / (k - d);
        const double expectedR = 1.25 * ((1.0 - er) / d - coupled);
        for (int fps : {20, 30, 60, 120}) {
            const auto result = run(empty, 4.0f, 1.0f, 1.0f / fps, 0.0f, fps * 3, 4.0f, d);
            std::cout << "Foam integration fps=" << fps << " decay=" << d
                      << " active=" << result[0] << " residual=" << result[3]
                      << " expectedResidual=" << expectedR << '\n';
            passed &= std::abs(result[0] - (1.0 - ea)) < 0.0005;
            passed &= std::abs(result[3] - expectedR) < 0.0005 * expectedR;
        }
        check(passed, d == k ? "equal decay rates" : "birth and aging across frame rates");
    }
    auto impulse = empty;
    impulse[3] = 1.0f;
    impulse[2] = 2.0f; // Two-second-old residual; B stores density * age.
    const auto spread = run(impulse, 0.0f, 1.0f, 0.0f, 0.24f, 1, 4.0f, 0.22f);
    double mass = 0.0;
    bool positive = true;
    for (int p = 0; p < pixels; ++p) {
        mass += spread[4 * p + 3] * spread[4 * p + 1];
        positive &= std::isfinite(spread[4 * p + 3]) && spread[4 * p + 3] >= 0.0f;
    }
    check(positive && std::abs(mass - 1.0) < 0.002
          && spread[4 + 3] > 0.23f
          && spread[4 * side + 3] > 0.23f,
          "positive conservative diffusion and zero-flux grid boundaries");
    const auto stretched = run(impulse, 0.0f, 2.0f, 0.0f, 0.0f, 1, 4.0f, 0.22f);
    check(std::abs(stretched[3] - 0.5f) < 0.001f, "surface stretch preserves mass");
    bool ageTransport = std::abs(stretched[2] / stretched[3] - 2.0f) < 0.001f;
    for (int p = 0; p < pixels; ++p) {
        if (spread[4 * p + 3] > 1e-5f)
            ageTransport &= std::abs(spread[4 * p + 2] / spread[4 * p + 3] - 2.0f) < 0.001f;
    }
    check(ageTransport, "diffusion and stretching preserve residual age");
    bool ageAdvances = true;
    auto oldSheet = empty;
    for (int p = 0; p < pixels; ++p) { oldSheet[4 * p + 3] = 1.0f; oldSheet[4 * p + 2] = 2.0f; }
    for (int fps : {20, 30, 60, 120}) {
        const auto result = run(oldSheet, 0.0f, 1.0f, 1.0f / fps, 0.0f, fps * 3, 4.0f, 0.55f);
        ageAdvances &= std::abs(result[2] / result[3] - 5.0f) < 0.001f;
        ageAdvances &= std::abs(result[3] - std::exp(-0.55f * 3.0f)) < 0.001f;
        const auto depositing = run(oldSheet, 4.0f, 1.0f, 1.0f / fps, 0.0f, fps * 3, 4.0f, 0.55f);
        ageAdvances &= depositing[2] / depositing[3] < 3.0f;
    }
    check(ageAdvances, "source-off aging and dilution by new deposits across frame rates");
    const auto largeResidue = run(oldSheet, 0.0f, 1.0f, 0.05f, 0.0f, 40, 4.0f, 0.4f, 1.0f);
    const auto smallResidue = run(oldSheet, 0.0f, 1.0f, 0.05f, 0.0f, 40, 4.0f, 0.4f, 0.5f);
    check(smallResidue[3] > 0.0f && smallResidue[3] < largeResidue[3] * 0.5f,
          "short-wave residue fades sooner without a hard cutoff");
    auto moving = empty;
    moving[4 * (side * 3 + 4) + 3] = 1.0f;
    moving[4 * (side * 3 + 4) + 2] = 2.0f;
    const auto shifted = run(moving, 0, 1, 0, 0, 1, 4, 0.4f, 1, 1);
    check(std::abs(shifted[4 * (side * 3 + 3) + 3] - 1.0f) < 1e-5f
          && shifted[4 * (side - 1) + 3] == 0,
          "integer grid shift keeps foam world-anchored and newly exposed cells do not wrap");
    // A new fine-grid strip must inherit enclosing history, including age.
    // A teleport outside both grids must clear it, never copy an opposite edge.
    std::vector<float> history(pixels * 4 * 2), sourceArea(history.size());
    for (int i = 0; i < pixels * 2; ++i) {
        history[4 * i + 1] = 1;
        sourceArea[4 * i + 1] = 1; sourceArea[4 * i + 2] = 1;
        if (i < pixels) { history[4 * i + 3] = 2; history[4 * i + 2] = 6; }
    }
    glTextureSubImage3D(textures[0], 0, 0, 0, 0, side, side, 2, GL_RGBA, GL_FLOAT, sourceArea.data());
    glTextureSubImage3D(textures[1], 0, 0, 0, 0, side, side, 2, GL_RGBA, GL_FLOAT, history.data());
    glBindImageTexture(1, textures[1], 0, GL_TRUE, 0, GL_READ_ONLY, GL_RGBA32F);
    glBindImageTexture(2, textures[2], 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA32F);
    glUniform1i(glGetUniformLocation(program, "uCascade"), 1);
    float grids[12] = {0, 0, 16, 0, 0, 8, 0, 0, 4, 0, 0, 2};
    glUniform3fv(glGetUniformLocation(program, "uPreviousGrid"), 4, grids);
    std::vector<float> inherited(pixels * 4);
    bool inheritance = true;
    for (int shift : {1, 100}) {
        glUniform2i(glGetUniformLocation(program, "uHistoryShift"), shift, 0);
        glUniform3f(glGetUniformLocation(program, "uCurrentGrid"), float(shift), 0, float(side));
        glDispatchCompute(1, 1, 1); glMemoryBarrier(GL_TEXTURE_UPDATE_BARRIER_BIT);
        glGetTextureSubImage(textures[2], 0, 0, 0, 1, side, side, 1, GL_RGBA, GL_FLOAT,
                            static_cast<GLsizei>(inherited.size() * sizeof(float)), inherited.data());
        const int edge = 4 * (side - 1);
        inheritance &= std::abs(inherited[edge + 3] - (shift == 1 ? 2.0f : 0.0f)) < 1e-5f;
        inheritance &= std::abs(inherited[edge + 2] - (shift == 1 ? 6.0f : 0.0f)) < 1e-5f;
        inheritance &= inherited[3] == 0;
    }
    check(inheritance, "new grid strips inherit coarse density and age; teleports outside history start empty");
    glUseProgram(0);
    glDeleteTextures(3, textures);
    glDeleteProgram(program);
    return failures + checkCombinedFoamSourceGpu();
}
