#pragma once
#include "engine/core/paths.h"
#include <glad/glad.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

// Sweep the production coverage function independently of lighting and waves.
// This catches density reversals, hard transitions and permanently open holes.
inline int checkOceanFoamCoverageGpu(const std::filesystem::path& output) {
    std::ifstream file(engine::core::Paths::shader("scene/ocean_fft_plan.frag"));
    const std::string fragment((std::istreambuf_iterator<char>(file)), {});
    const auto begin = fragment.find("float freshFoamCoverage(");
    const auto end = fragment.find("void foamCoverage(", begin);
    if (begin == std::string::npos || end == std::string::npos) return 1;
    constexpr int side = 257;
    const std::string source = std::string(
        "#version 460 core\nlayout(local_size_x=16,local_size_y=16) in;\n"
        "layout(std430,binding=0) buffer Results { float values[]; };\n")
        + fragment.substr(begin, end - begin) + R"(
void main() {
    uvec2 p = gl_GlobalInvocationID.xy;
    if (any(greaterThanEqual(p, uvec2(257)))) return;
    values[p.y * 257 + p.x] = freshFoamCoverage(float(p.y) / 32.0, float(p.x) / 256.0);
})";
    const char* text = source.c_str();
    GLuint shader = glCreateShader(GL_COMPUTE_SHADER);
    glShaderSource(shader, 1, &text, nullptr); glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048]{}; glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        std::cerr << "Foam coverage GPU compilation: " << log << '\n';
        glDeleteShader(shader); return 1;
    }
    GLuint program = glCreateProgram();
    glAttachShader(program, shader); glLinkProgram(program); glDeleteShader(shader);
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) { glDeleteProgram(program); return 1; }
    std::vector<float> values(side * side);
    GLuint buffer = 0;
    glCreateBuffers(1, &buffer);
    glNamedBufferData(buffer, values.size() * sizeof(float), nullptr, GL_DYNAMIC_READ);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, buffer);
    glUseProgram(program); glDispatchCompute(17, 17, 1);
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    glGetNamedBufferSubData(buffer, 0, values.size() * sizeof(float), values.data());
    glUseProgram(0); glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, 0);
    glDeleteBuffers(1, &buffer); glDeleteProgram(program);
    int errors = 0;
    auto check = [&](bool success, const char* name) {
        std::cout << "Foam coverage GPU " << name << ": " << (success ? "PASS" : "FAIL") << '\n';
        if (!success) ++errors;
    };
    bool bounded = true, monotone = true, continuous = true, empty = true;
    for (int y = 0; y < side; ++y) {
        const float amount = y / 32.0f, ceiling = amount / (amount + 1.0f);
        for (int x = 0; x < side; ++x) {
            const float value = values[y * side + x];
            bounded &= std::isfinite(value) && value >= 0 && value <= ceiling + 1e-6f;
            if (y == 0) empty &= value == 0;
            if (x) monotone &= value + 1e-6f >= values[y * side + x - 1];
            if (y) {
                const float delta = value - values[(y - 1) * side + x];
                monotone &= delta >= -1e-6f;
                continuous &= delta < 0.04f;
            }
        }
    }
    check(bounded && empty, "finite bounded coverage and zero density stays empty");
    check(monotone && continuous, "continuous monotone density and detail response");
    check(values[32 * side] == 0 && values[32 * side + 256] == 0.5f,
          "thin foam retains open gaps and translucent highlights");
    check(values[256 * side] > 0.85f && values[128 * side] > 0.6f,
          "dense fresh foam closes even the darkest texture gaps");
    std::ofstream csv(output / "coverage-sweep.csv");
    csv << "density,detail,coverage\n";
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x)
            csv << y / 32.0f << ',' << x / 256.0f << ',' << values[y * side + x] << '\n';
    if (!csv) ++errors;
    return errors;
}
