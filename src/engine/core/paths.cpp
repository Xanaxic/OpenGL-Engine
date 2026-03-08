#include "engine/core/paths.h"

#include <string>

namespace engine::core {

std::filesystem::path Paths::projectRoot() {
#ifdef PROJECT_ROOT_DIR
    return std::filesystem::path(PROJECT_ROOT_DIR);
#else
    return std::filesystem::current_path();
#endif
}

std::filesystem::path Paths::assetsRoot() {
    const std::filesystem::path runtimeAssets = std::filesystem::current_path() / "assets";
    if (std::filesystem::exists(runtimeAssets)) {
        return runtimeAssets;
    }
    return projectRoot() / "assets";
}

std::filesystem::path Paths::shader(std::string_view relativePath) {
    return resolveAssetPath(
        assetsRoot() / "shaders" / std::filesystem::path(relativePath),
        projectRoot() / "src" / "shaders" / std::filesystem::path(relativePath));
}

std::filesystem::path Paths::texture(std::string_view relativePath) {
    return resolveAssetPath(
        assetsRoot() / "textures" / std::filesystem::path(relativePath),
        projectRoot() / "res" / "textures" / std::filesystem::path(relativePath));
}

std::filesystem::path Paths::model(std::string_view relativePath) {
    return resolveAssetPath(
        assetsRoot() / "models" / std::filesystem::path(relativePath),
        projectRoot() / "res" / "models" / std::filesystem::path(relativePath));
}

std::filesystem::path Paths::skybox(std::string_view relativePath) {
    return resolveAssetPath(
        assetsRoot() / "textures" / "skybox" / std::filesystem::path(relativePath),
        projectRoot() / "res" / "textures" / "skybox" / std::filesystem::path(relativePath));
}

std::filesystem::path Paths::cubemapFace(std::string_view folder, const int faceIndex) {
    return skybox((std::filesystem::path(folder) / ("cubemap_" + std::to_string(faceIndex) + ".jpg")).generic_string());
}

std::filesystem::path Paths::resolveAssetPath(
    const std::filesystem::path& primary,
    const std::filesystem::path& legacy) {
    if (std::filesystem::exists(primary)) {
        return primary;
    }

    const std::filesystem::path runtimeCandidate = std::filesystem::current_path() / "assets" / primary.lexically_relative(assetsRoot());
    if (std::filesystem::exists(runtimeCandidate)) {
        return runtimeCandidate;
    }

    return legacy;
}

}  // namespace engine::core
