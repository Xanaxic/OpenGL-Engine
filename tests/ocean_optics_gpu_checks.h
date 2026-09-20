#pragma once
#include "engine/core/paths.h"
#include <glad/glad.h>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

// Compile the actual production optical-distance/phase functions, rather
// than a CPU copy, and compare their results with analytic reference cases.
inline int checkOceanOpticsGpu() {
    std::ifstream file(engine::core::Paths::shader("scene/ocean_fft_plan.frag"));
    const std::string fragment((std::istreambuf_iterator<char>(file)), {});
    const auto begin = fragment.find("float waterExitDistance(");
    const auto end = fragment.find("vec3 waterScattering(", begin);
    if (begin == std::string::npos || end == std::string::npos) return 1;
    const std::string source = std::string(
        "#version 460 core\nlayout(local_size_x=1) in;\n"
        "layout(std430,binding=0) buffer Results { float values[]; };\n"
        "const float kPi=3.14159265;\n"
        "struct WaterSurface { vec2 gradient; mat2 curvature; float radius; };\n") + fragment.substr(begin, end - begin) + R"(
void main() {
    vec3 p=vec3(0,-2,0), d=vec3(0.6,0.8,0);
    values[0]=waterExitDistance(p,d,vec2(0),mat2(0));
    values[1]=waterExitDistance(p,d,vec2(0.5,0),mat2(0));
    values[2]=waterExitDistance(p,d,vec2(0),mat2(-0.5,0,0,0));
    values[3]=waterExitDistance(p,d,vec2(0),mat2(0.5,0,0,0));
    values[4]=waterExitDistance(p,vec3(1,0,0),vec2(0),mat2(-0.5,0,0,0));
    values[5]=waterExitDistance(p,d,vec2(0),mat2(1e-8));
    values[6]=waterExitDistance(p*2,d,vec2(0),mat2(0));
    values[7]=waterExitDistance(p,vec3(0,-1,0),vec2(0),mat2(0));
    values[8]=waterPhase(1);
    values[9]=waterPhase(-1);
    values[10]=waterExitDistance(vec3(0,-1.77,0),d,vec2(0),mat2(0.5,0,0,0));
    values[11]=waterExitDistance(vec3(0,-1.78,0),d,vec2(0),mat2(0.5,0,0,0));
    WaterSurface surface=WaterSurface(vec2(0),mat2(-0.05,0,0,0),1.5);
    values[12]=localWaterExitDistance(vec3(0,-10,0),d,surface);
    values[13]=localWaterExitDistance(vec3(0,-0.1,0),d,surface);
})";
    const char* text = source.c_str();
    GLuint shader = glCreateShader(GL_COMPUTE_SHADER);
    glShaderSource(shader, 1, &text, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048]{}; glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        std::cerr << "Optics GPU compilation: " << log << '\n';
        glDeleteShader(shader); return 1;
    }
    GLuint program = glCreateProgram();
    glAttachShader(program, shader); glLinkProgram(program); glDeleteShader(shader);
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) { glDeleteProgram(program); return 1; }
    float values[14]{};
    GLuint buffer = 0;
    glCreateBuffers(1, &buffer);
    glNamedBufferData(buffer, sizeof(values), values, GL_DYNAMIC_READ);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, buffer);
    glUseProgram(program);
    glDispatchCompute(1, 1, 1);
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    glGetNamedBufferSubData(buffer, 0, sizeof(values), values);
    glUseProgram(0); glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, 0);
    glDeleteBuffers(1, &buffer); glDeleteProgram(program);
    int errors = 0;
    auto check = [&](bool success, const char* name) {
        std::cout << "Optics GPU " << name << ": " << (success ? "PASS" : "FAIL") << '\n';
        if (!success) ++errors;
    };
    bool finite = true;
    for (float value : values) finite &= std::isfinite(value) && value >= 0.0f;
    check(finite, "finite nonnegative distances and phase");
    check(std::abs(values[0] - 2.5f) < 1e-4f && std::abs(values[1] - 4.0f) < 1e-4f,
          "flat and tilted water path lengths");
    check(values[2] > 0.0f && values[2] < values[0] && values[3] == 80.0f,
          "convex crest transmits a shorter path than a trough");
    check(std::abs(values[4] - std::sqrt(8.0f)) < 1e-4f && values[7] == 80.0f,
          "grazing and non-exiting rays");
    check(std::abs(values[5] - values[0]) < 1e-4f && std::abs(values[6] - 5.0f) < 1e-4f,
          "near-flat stability and increased water thickness");
    check(values[8] > values[9] && std::abs(values[8] - 0.4774648f) < 1e-5f,
          "normalized forward scattering response");
    check(std::abs(values[10] - values[11]) < 0.2f,
          "uncertain tangent exits fade continuously");
    check(std::abs(values[12] - 12.5f) < 1e-4f && values[13] > 0.0f && values[13] < 0.125f,
          "local ripple affects shallow light without distorting deep paths");
    return errors;
}
