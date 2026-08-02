#include "engine/asset/asset_manager.h"

#include "engine/core/logger.h"

#include "model.h"
#include "shader.h"
#include "stb_image.h"

#include <glad/glad.h>

namespace engine::asset {

AssetManager::~AssetManager() {
    for (auto& [key, texture] : textures_) {
        if (texture.id != 0) {
            glDeleteTextures(1, &texture.id);
        }
    }

    for (auto& [key, cubemap] : cubemaps_) {
        if (cubemap.id != 0) {
            glDeleteTextures(1, &cubemap.id);
        }
    }
}

Shader& AssetManager::loadShader(const std::string& key, const ShaderDescriptor& descriptor) {
    if (const auto found = shaders_.find(key); found != shaders_.end()) {
        return *found->second;
    }

    auto shader = std::make_unique<Shader>(
        descriptor.vertexPath.string().c_str(),
        descriptor.fragmentPath.string().c_str(),
        descriptor.geometryPath.empty() ? nullptr : descriptor.geometryPath.string().c_str());

    Shader& result = *shader;
    shaders_[key] = std::move(shader);
    engine::core::Logger::info("Loaded shader: " + key);
    return result;
}

Texture2D& AssetManager::loadTexture(const std::string& key, const TextureDescriptor& descriptor) {
    if (const auto found = textures_.find(key); found != textures_.end()) {
        return found->second;
    }

    Texture2D texture;
    texture.path = descriptor.path;

    glGenTextures(1, &texture.id);
    glBindTexture(GL_TEXTURE_2D, texture.id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    int channels = 0;
    stbi_set_flip_vertically_on_load(true);
    unsigned char* data = stbi_load(descriptor.path.string().c_str(), &texture.width, &texture.height, &channels, 0);
    if (data == nullptr) {
        engine::core::Logger::error("Failed to load texture: " + descriptor.path.string());
    } else {
        GLenum format = GL_RGB;
        GLenum internalFormat = descriptor.srgb ? GL_SRGB : GL_RGB;
        if (channels == 1) {
            format = GL_RED;
            internalFormat = GL_RED;
        } else if (channels == 4) {
            format = GL_RGBA;
            internalFormat = descriptor.srgb ? GL_SRGB_ALPHA : GL_RGBA;
        }

        glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, texture.width, texture.height, 0, format, GL_UNSIGNED_BYTE, data);
        glGenerateMipmap(GL_TEXTURE_2D);
        stbi_image_free(data);
    }

    Texture2D& result = textures_.emplace(key, texture).first->second;
    engine::core::Logger::info("Loaded texture: " + key);
    return result;
}

CubemapTexture& AssetManager::loadCubemap(const std::string& key, const std::vector<std::filesystem::path>& faces) {
    if (const auto found = cubemaps_.find(key); found != cubemaps_.end()) {
        return found->second;
    }

    CubemapTexture cubemap;
    cubemap.faces = faces;

    glGenTextures(1, &cubemap.id);
    glBindTexture(GL_TEXTURE_CUBE_MAP, cubemap.id);
    stbi_set_flip_vertically_on_load(false);

    for (size_t faceIndex = 0; faceIndex < faces.size(); ++faceIndex) {
        int width = 0;
        int height = 0;
        int channels = 0;
        unsigned char* data = stbi_load(faces[faceIndex].string().c_str(), &width, &height, &channels, 0);
        if (data == nullptr) {
            engine::core::Logger::error("Failed to load cubemap face: " + faces[faceIndex].string());
            continue;
        }

        GLenum format = channels == 4 ? GL_RGBA : GL_RGB;
        glTexImage2D(
            GL_TEXTURE_CUBE_MAP_POSITIVE_X + static_cast<GLenum>(faceIndex),
            0,
            format,
            width,
            height,
            0,
            format,
            GL_UNSIGNED_BYTE,
            data);
        stbi_image_free(data);
    }

    // Mipmapped cubemap so ocean reflections can blur by roughness
    // (plan section 39: lod = roughness * maxEnvironmentMip).
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glGenerateMipmap(GL_TEXTURE_CUBE_MAP);

    CubemapTexture& result = cubemaps_.emplace(key, cubemap).first->second;
    engine::core::Logger::info("Loaded cubemap: " + key);
    return result;
}

Model& AssetManager::loadModel(const std::string& key, const ModelDescriptor& descriptor) {
    if (const auto found = models_.find(key); found != models_.end()) {
        return *found->second;
    }

    auto model = std::make_unique<Model>(descriptor.path.generic_string());
    Model& result = *model;
    models_[key] = std::move(model);
    engine::core::Logger::info("Loaded model: " + key);
    return result;
}

}  // namespace engine::asset
