#ifndef CUBEMAP_PAINTER_H
#define CUBEMAP_PAINTER_H

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <iostream>
#include <string>
//image loading
#include <stb_image.h>
#include <shader.h>
#include <camera.h>

#include <mutex>

#include<vector>
#include<map>
#include<scene_Painter.h>

using namespace std;

class CubeMap {
public:
    static CubeMap& getInstance(const vector<std::string>& faces)
    {
        static CubeMap instance(faces);
        return instance;
    }

    void drawSkyBox(Camera& camera, const unsigned int& SCR_WIDTH, const unsigned int& SCR_HEIGHT, glm::mat4& projection, int& currentTextureIndex, int& nextTextureIndex, float& blendFactor);
    void drawSun(Camera& camera, const unsigned int& SCR_WIDTH, const unsigned int& SCR_HEIGHT, glm::mat4& projection, glm::vec3 sunColor);
    void drawCubeMap(Camera& camera, const unsigned int& SCR_WIDTH, const unsigned int& SCR_HEIGHT, glm::mat4& projection);
    void drawCubeMapRefraction(Camera& camera, const unsigned int& SCR_WIDTH, const unsigned int& SCR_HEIGHT, glm::mat4& projection,float& index);
    //void setupTexture(const std::vector<std::string>& faces);
    size_t getCubemapTexturesSize() const;

private:
    vector<std::string> faces;
    std::vector<GLuint> cubemapTextures;
    unsigned int cubemapTexture;
    unsigned int skyboxVAO, skyboxVBO,cubemapVAO,cubemapVBO;
    unsigned int sunVAO, sunVBO, sunEBO;
    unsigned int cubemapSize;
    unsigned int sunTexture;

    Basic::Shader skyboxShader;
    Basic::Shader cubeMap;
    Basic::Shader cubeMapRefraction;
    Basic::Shader sunShader;

    CubeMap(const vector<std::string>& faces);

    ~CubeMap();

    void setupTexture(const vector<std::string>& faces);

    void setupSkybox();

    void setupSun();

    void setupCubeMap();

    unsigned int loadCubeMapTexture(vector<std::string> faces);

    unsigned int loadTexture(char const* path);
};
#endif
