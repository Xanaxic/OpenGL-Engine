#pragma once
#include "engine/core/paths.h"
#include <glad/glad.h>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>

inline int checkCombinedFoamSourceGpu() {
    std::ifstream file(engine::core::Paths::shader("scene/ocean_fft_plan_foam_source.comp"));
    const std::string source((std::istreambuf_iterator<char>(file)), {});
    const char* text = source.c_str();
    GLuint shader = glCreateShader(GL_COMPUTE_SHADER);
    glShaderSource(shader, 1, &text, nullptr); glCompileShader(shader);
    GLint ok = 0; glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[4096]{}; glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        std::cerr << "Foam source compile: " << log << '\n';
        glDeleteShader(shader); return 1;
    }
    GLuint program = glCreateProgram();
    glAttachShader(program, shader); glLinkProgram(program); glDeleteShader(shader);
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) { glDeleteProgram(program); return 1; }
    constexpr int side = 64, pixels = side * side;
    GLuint textures[3]{}; glCreateTextures(GL_TEXTURE_2D_ARRAY, 3, textures);
    for (int i = 0; i < 3; ++i) {
        glTextureStorage3D(textures[i], i == 2 ? 1 : 7, GL_RGBA16F, side, side, i == 2 ? 1 : 4);
        glTextureParameteri(textures[i], GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTextureParameteri(textures[i], GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTextureParameteri(textures[i], GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTextureParameteri(textures[i], GL_TEXTURE_WRAP_T, GL_REPEAT);
    }
    glUseProgram(program);
    auto scalar = [&](const char* name, float v) { glUniform1f(glGetUniformLocation(program, name), v); };
    glUniform1i(glGetUniformLocation(program, "uSpectrumSize"), side);
    glUniform1i(glGetUniformLocation(program, "uCascade"), 0);
    glUniform1i(glGetUniformLocation(program, "uDisplacement"), 0);
    glUniform1i(glGetUniformLocation(program, "uDerivatives"), 1);
    scalar("uWaveScale", 1); scalar("uJacobianThreshold", 0.88f);
    scalar("uMinimumCompression", 0.03f); scalar("uFoamAddRate", 20);
    scalar("uFoamCurvStart", 0.025f); scalar("uFoamCurvFull", 0.35f);
    float weights[4] = {1, 1, 1, 1}, chop[8] = {1, 1, 1, 1, 1, 1, 1, 1};
    float fadeStart[4] = {100000, 100000, 100000, 100000};
    float fadeEnd[4] = {200000, 200000, 200000, 200000};
    glUniform1fv(glGetUniformLocation(program, "uFadeStart"), 4, fadeStart);
    glUniform1fv(glGetUniformLocation(program, "uFadeEnd"), 4, fadeEnd);
    glUniform1fv(glGetUniformLocation(program, "uWeight"), 4, weights);
    glUniform2fv(glGetUniformLocation(program, "uChoppiness"), 4, chop);
    glBindTextureUnit(0, textures[0]); glBindTextureUnit(1, textures[1]);
    glBindImageTexture(0, textures[2], 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
    auto run = [&](float wavelength0, float steepness0, float wavelength1, float steepness1,
                   bool enabled0 = true, float verticalOffset = 0.0f) {
        std::vector<float> displacement(pixels * 4 * 4), derivatives(displacement.size()), result(pixels * 4);
        float wavelengths[4] = {wavelength0, wavelength1, 32, 8};
        int enabled[4] = {enabled0 ? 1 : 0, steepness1 != 0.0f ? 1 : 0, 0, 0};
        for (int c = 0; c < 2; ++c) {
            const float steepness = c == 0 ? steepness0 : steepness1;
            const float k = 6.283185307f / wavelengths[c];
            for (int z = 0; z < side; ++z) for (int x = 0; x < side; ++x) {
                const float phase = 6.283185307f * (x + 0.5f) / side;
                const int p = 4 * (c * pixels + z * side + x);
                displacement[p + 1] = steepness / k * std::cos(phase) + verticalOffset;
                derivatives[p] = -steepness * std::cos(phase);
                derivatives[p + 3] = -steepness * k * std::cos(phase);
            }
        }
        glTextureSubImage3D(textures[0], 0, 0, 0, 0, side, side, 4, GL_RGBA, GL_FLOAT, displacement.data());
        glTextureSubImage3D(textures[1], 0, 0, 0, 0, side, side, 4, GL_RGBA, GL_FLOAT, derivatives.data());
        glGenerateTextureMipmap(textures[0]); glGenerateTextureMipmap(textures[1]);
        glUniform1fv(glGetUniformLocation(program, "uCascadeLength"), 4, wavelengths);
        glUniform1fv(glGetUniformLocation(program, "uWavelength"), 4, wavelengths);
        glUniform1iv(glGetUniformLocation(program, "uEnabled"), 4, enabled);
        glUniform3f(glGetUniformLocation(program, "uFoamGrid"), -0.5f * wavelength0 / side,
                    -0.5f * wavelength0 / side, wavelength0);
        glDispatchCompute(side / 8, side / 8, 1);
        glMemoryBarrier(GL_TEXTURE_UPDATE_BARRIER_BIT);
        glGetTextureImage(textures[2], 0, GL_RGBA, GL_FLOAT, static_cast<GLsizei>(result.size() * sizeof(float)), result.data());
        return result;
    };
    int errors = 0;
    auto check = [&](bool passed, const char* name) {
        std::cout << "Combined foam GPU " << name << ": " << (passed ? "PASS" : "FAIL") << '\n';
        if (!passed) ++errors;
    };
    const auto small = run(0.5f, 0.75f, 32, 0), large = run(256, 0.75f, 32, 0);
    check(small[0] > 0 && large[0] > small[0] * 5 && large[side * 2] == 0,
          "equal-steepness long breakers survive curvature gate; small crests stay lower-volume");
    const auto separate = run(256, 0.22f, 32, 0), combined = run(256, 0.22f, 32, 0.22f);
    const auto shortOnly = run(256, 0.22f, 32, 0.22f, false);
    check(separate[0] == 0 && shortOnly[0] == 0 && combined[0] > 0,
          "sub-threshold bands emit only when their combined compression breaks");
    const auto cancelled = run(256, 0.22f, 256, -0.22f);
    check(cancelled[0] == 0, "opposing bands cancel rather than summing foam masks");
    check(combined[0] > combined[4 * (side / 4)] * 2,
          "long-wave modulation does not repeat with the short 32-metre tile");
    const auto raised = run(256, 0, 32, 0, true, 100);
    const auto gentle = run(256, 0.05f, 32, 0.05f);
    check(raised[0] == 0 && gentle[0] == 0, "height alone and gentle summed swells do not generate foam");
    bool finite = true;
    for (float v : combined) finite &= std::isfinite(v) && v >= 0;
    check(finite, "combined source, area and lifetime remain finite and nonnegative");
    glUseProgram(0); glDeleteTextures(3, textures); glDeleteProgram(program);
    return errors;
}
