#pragma once

#include <filesystem>
#include <string_view>

namespace engine::core {

class Paths {
public:
    static std::filesystem::path projectRoot();
    static std::filesystem::path assetsRoot();
    static std::filesystem::path shader(std::string_view relativePath);
    static std::filesystem::path texture(std::string_view relativePath);
    static std::filesystem::path model(std::string_view relativePath);
    static std::filesystem::path skybox(std::string_view relativePath);
    static std::filesystem::path cubemapFace(std::string_view folder, int faceIndex);

private:
    static std::filesystem::path resolveAssetPath(
        const std::filesystem::path& primary,
        const std::filesystem::path& legacy);
};

}  // namespace engine::core
