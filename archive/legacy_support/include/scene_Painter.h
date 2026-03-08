#ifndef SCENE_PAINTER_H
#define SCENE_PAINTER_H

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <iostream>

//image loading
#include <stb_image.h>
#include <shader.h>
#include <camera.h>

#include <mutex>

#include<vector>
#include<map>

class Cube {
public:
    static Cube& getInstance(Camera& camera)
    {
        static Cube instance(camera);
        return instance;
    }

    void drawCube(Camera& camera, const unsigned int& SCR_WIDTH, const unsigned int& SCR_HEIGHT, glm::mat4& projection, glm::mat4& view);
    void drawLight(Camera& camera, const unsigned int& SCR_WIDTH, const unsigned int& SCR_HEIGHT, glm::mat4& projection, glm::mat4& view);
    void drawGround(Camera& camera, const unsigned int& SCR_WIDTH, const unsigned int& SCR_HEIGHT, glm::mat4& projection, glm::mat4& view);
    void drawGrass(Camera& camera, const unsigned int& SCR_WIDTH, const unsigned int& SCR_HEIGHT, glm::mat4& projection, glm::mat4& view);
    void drawWindow(Camera& camera, const unsigned int& SCR_WIDTH, const unsigned int& SCR_HEIGHT, glm::mat4& projection, glm::mat4& view, glm::vec3& newcolor,float& threshold);

    // ... 其他成员函数

private:
    unsigned int cubeVBO, cubeVAO, lightCubeVAO, groundVAO, groundVBO, transparentVAO, transparentVBO,windowVAO,windowVBO;
    unsigned int diffuseMap, groundDiffuseMap, specularMap, transparentTexture,windowTexture;

    glm::vec3 cubePositions[10];
    glm::vec3 pointLightPositions[4];
    glm::vec3 vegetationPos[5];
    glm::vec3 windowsPos[5];
    
    Basic::Shader ourShader; // 成为类的成员变量
    Basic::Shader lightCubeShader;
    Basic::Shader grassShader;
    Basic::Shader windowShader;

    bool cubeDrawn = false;

    std::map<float, glm::vec3> sorted;

    Cube(Camera& camera);

    ~Cube();

    void setupCubeVertices_and_bind(Camera& camera);

    void loadCubeTexture();

    unsigned int loadTexture(const char* path);
};

#endif 