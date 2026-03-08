#pragma once

#include "model.h"
#include "shader.h"

#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace engine::asset {

struct ShaderDescriptor {
    std::filesystem::path vertexPath;
    std::filesystem::path fragmentPath;
    std::filesystem::path geometryPath;
};

struct TextureDescriptor {
    std::filesystem::path path;
    bool srgb = false;
};

struct Texture2D {
    unsigned int id = 0;
    int width = 0;
    int height = 0;
    std::filesystem::path path;
};

struct CubemapTexture {
    unsigned int id = 0;
    std::vector<std::filesystem::path> faces;
};

struct ModelDescriptor {
    std::filesystem::path path;
};

class AssetManager {
public:
    ~AssetManager();

    Shader& loadShader(const std::string& key, const ShaderDescriptor& descriptor);
    Texture2D& loadTexture(const std::string& key, const TextureDescriptor& descriptor);
    CubemapTexture& loadCubemap(const std::string& key, const std::vector<std::filesystem::path>& faces);
    Model& loadModel(const std::string& key, const ModelDescriptor& descriptor);

private:
    std::unordered_map<std::string, std::unique_ptr<Shader>> shaders_;
    std::unordered_map<std::string, Texture2D> textures_;
    std::unordered_map<std::string, CubemapTexture> cubemaps_;
    std::unordered_map<std::string, std::unique_ptr<Model>> models_;
};

}  // namespace engine::asset
