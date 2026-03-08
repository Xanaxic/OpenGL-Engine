//debug macro
#define ASSERT(x) if(!(x)) __debugbreak();
#define GLCall(x) GLClearError();\
    x;\
    ASSERT(GLLogCall(#x, __FILE__, __LINE__))

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include "glad.c"

#include <iostream>
#include <cmath>
#include <string>
#include <sstream>

//glmath
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <gui.h>
#include <stb_image.h>
#include <shader.h>
#include <camera.h>
#include <model.h>
#include <scene_Painter.h>
#include <cubemap_painter.h>

static void GLClearError();
static bool GLLogCall(const char* function, const char* file, int line);
void framebuffer_size_callback(GLFWwindow* window, int width, int height);
void mouse_callback(GLFWwindow * window, double xpos, double ypos);
void mouse_button_callback(GLFWwindow * window, int button, int action, int mods);
void scroll_callback(GLFWwindow * window, double xoffset, double yoffset);
void processInput(GLFWwindow* window);

// settings
const unsigned int SCR_WIDTH = 800;
const unsigned int SCR_HEIGHT = 600;

// camera
Camera camera(glm::vec3(0.0f, 0.0f, 3.0f));
float lastX = SCR_WIDTH / 2.0f;
float lastY = SCR_HEIGHT / 2.0f;
bool firstMouse = true;
bool rightButtonPressed = false;

//timing
float deltaTime = 0.0f; // 当前帧与上一帧的时间差
float lastFrame = 0.0f; // 上一帧的时间

int main()
{
    // glfw: initialize and configure
    // ------------------------------
    glfwInit();
    const char* glsl_version = "#version 330";
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif

    // glfw window creation
    // --------------------
    GLFWwindow* window = glfwCreateWindow(SCR_WIDTH, SCR_HEIGHT, "LearnOpenGL", NULL, NULL);
    if (window == NULL)
    {
        std::cout << "Failed to create GLFW window" << std::endl;
        glfwTerminate();
        return -1;
    }
    glfwMakeContextCurrent(window);
    glfwSetFramebufferSizeCallback(window, framebuffer_size_callback);

    // glad: load all OpenGL function pointers
    // ---------------------------------------
    if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress))
    {
        std::cout << "Failed to initialize GLAD" << std::endl;
        return -1;
    }
    //Create ImGui Context
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    

    // Setup Dear ImGui style
    ImGui::StyleColorsDark();

    // Setup Platform/Renderer backends
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init(glsl_version);

    // configure global opengl state
    // -----------------------------
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glEnable(GL_STENCIL_TEST);
    glStencilFunc(GL_NOTEQUAL, 1, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    //Load shader and model
    Basic::Shader modelShader("Vertex_model_loadin.shader", "Frag_model_loading.shader");
    Model ourModel("res/models/characters/nanosuit/nanosuit.obj");

    Basic::Shader shaderSingleColor("Vertex_stencil_testing.shader", "Frag_stencil_single_color.shader");

    Cube& cube = Cube::getInstance(camera);

    vector<std::string> faces
    {
        "res/textures/skybox/right.jpg",
        "res/textures/skybox/left.jpg",
        "res/textures/skybox/top.jpg",
        "res/textures/skybox/bottom.jpg",
        "res/textures/skybox/front.jpg",
        "res/textures/skybox/back.jpg"
    };

    CubeMap& cubemap = CubeMap::getInstance(faces);

    //Draw wireframe
    //glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);

    glfwSetCursorPosCallback(window, mouse_callback);
    glfwSetScrollCallback(window, scroll_callback);
    glfwSetMouseButtonCallback(window, mouse_button_callback);

    float outlinewidth = 0.0f;
    float threshold = 0.0f;
    float indexOfRefraction = 1.0f;

    glm::vec3 newColor = glm::vec3(0.0f,0.0f,0.0f);
    ImVec4 clearColor = ImVec4(0.0f, 0.0f, 0.0f, 1.0f);
    // render loop
    // -----------
    while (!glfwWindowShouldClose(window))
    {
        //calculate frame time gap
        float currentFrame = static_cast<float>(glfwGetTime());
        deltaTime = currentFrame - lastFrame;
        lastFrame = currentFrame;

        // input
        // -----
        // 输入
        processInput(window);

        // Start the Dear ImGui frame
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        ImGuiIO& io = ImGui::GetIO(); (void)io;

        //create a window
        ImGui::SetNextWindowSizeConstraints(ImVec2(300, 200), ImVec2(300, 200));
        ImGui::Begin("FPS and outlinewidth slidebar");
        ImGui::SliderFloat("outlinewidth", &outlinewidth, 0.0, 0.1);
        ImGui::SliderFloat("threshold", &threshold, 0.0, 0.3);
        ImGui::SliderFloat("Index of refraction", &indexOfRefraction, 1.0, 3.0);
        ImGui::ColorEdit3("clearcolor", (float*)&clearColor);
        ImGui::ColorEdit3("changecolor", &newColor[0]);
        ImGui::Text("Application average %.3f ms/frame (%.1f FPS)", 1000.0f / io.Framerate, io.Framerate);
        ImGui::End();

        ImGui::Render();
       
        glEnable(GL_DEPTH_TEST);
        // render
        // ------
        glClearColor(clearColor.x* clearColor.w, clearColor.y* clearColor.w, clearColor.z* clearColor.w, clearColor.w);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        
        //-----------------------------------------------------------------------------
        glm::mat4 projection = glm::perspective(glm::radians(camera.Zoom), (float)SCR_WIDTH / (float)SCR_HEIGHT, 0.1f, 100.0f);
        glm::mat4 view = camera.GetViewMatrix();
        glm::mat4 model = glm::mat4(1.0f);

        cubemap.drawCubeMap(camera, SCR_WIDTH, SCR_HEIGHT, projection);
        cubemap.drawCubeMapRefraction(camera, SCR_WIDTH, SCR_HEIGHT, projection, indexOfRefraction);

        cube.drawCube(camera, SCR_WIDTH, SCR_HEIGHT, projection, view);
        cube.drawLight(camera, SCR_WIDTH, SCR_HEIGHT, projection, view);
        cube.drawGround(camera, SCR_WIDTH, SCR_HEIGHT, projection, view);
        cube.drawGrass(camera, SCR_WIDTH, SCR_HEIGHT, projection, view);
        cube.drawWindow(camera, SCR_WIDTH, SCR_HEIGHT, projection, view, newColor, threshold);

        //cubemap.drawCubeMapDynamicEnvMapping(camera, SCR_WIDTH, SCR_HEIGHT);
        cubemap.drawSkyBox(camera, SCR_WIDTH, SCR_HEIGHT, projection);

        glDisable(GL_BLEND);
        //draw model
        glStencilFunc(GL_ALWAYS, 1, 0xff);
        glStencilMask(0xff);
        modelShader.use();
        modelShader.setMat4("projection", projection);
        modelShader.setMat4("view", view);

        //render the loaded model
        model = glm::translate(model, glm::vec3(0.0f, -0.5f, 1.0f)); // translate it down so it's at the center of the scene
        model = glm::scale(model, glm::vec3(0.1f, 0.1f, 0.1f));	// it's a bit too big for our scene, so scale it down
        modelShader.setMat4("model", model);
        ourModel.Draw(modelShader);

        glStencilFunc(GL_NOTEQUAL, 1, 0xff);
        glStencilMask(0x00);
        glDisable(GL_DEPTH_TEST);
        shaderSingleColor.use();
        shaderSingleColor.setMat4("projection", projection);
        shaderSingleColor.setMat4("view", view);
        shaderSingleColor.setMat4("model", model);
        shaderSingleColor.setFloat("outlineWidth", outlinewidth);
        ourModel.Draw(shaderSingleColor);

        glStencilMask(0xff);
        glStencilFunc(GL_ALWAYS, 0, 0xFF);
        glEnable(GL_DEPTH_TEST);
        glEnable(GL_BLEND);

         //rendering
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        
        // glfw: swap buffers and poll IO events (keys pressed/released, mouse moved etc.)
        // -------------------------------------------------------------------------------
        glfwSwapBuffers(window);
        glfwPollEvents();
    }

    //glfw: terminate, clearing all previously allocated GLFW resources.
    // ------------------------------------------------------------------
    glfwTerminate();
    return 0;
}

// process all input: query GLFW whether relevant keys are pressed/released this frame and react accordingly
// ---------------------------------------------------------------------------------------------------------
void processInput(GLFWwindow* window)
{
    if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS)
        glfwSetWindowShouldClose(window, true);

    float cameraSpeed = 2.5f * deltaTime; // adjust accordingly
    float cameraSpeedacceleration = 2.0f;
    //basic movement
    if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS)
        camera.Position += cameraSpeed * camera.Front;
    if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS)
        camera.Position -= cameraSpeed * camera.Front;
    if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS)
        camera.Position -= glm::normalize(glm::cross(camera.Front, camera.Up)) * cameraSpeed;
    if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS)
        camera.Position += glm::normalize(glm::cross(camera.Front, camera.Up)) * cameraSpeed;
    if (glfwGetKey(window, GLFW_KEY_SPACE) == GLFW_PRESS)
        camera.Position += camera.Up * cameraSpeed;
    if (glfwGetKey(window, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS)
        camera.Position -= camera.Up * cameraSpeed;
    //move acceleration
    if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS && glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS)
        camera.Position += cameraSpeed * camera.Front * cameraSpeedacceleration;
    if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS && glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS)
        camera.Position -= cameraSpeed * camera.Front * cameraSpeedacceleration;
    if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS && glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS)
        camera.Position -= glm::normalize(glm::cross(camera.Front, camera.Up)) * cameraSpeed * cameraSpeedacceleration;
    if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS && glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS)
        camera.Position += glm::normalize(glm::cross(camera.Front, camera.Up)) * cameraSpeed * cameraSpeedacceleration;
    if (glfwGetKey(window, GLFW_KEY_SPACE) == GLFW_PRESS && glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS)
        camera.Position += camera.Up * cameraSpeed * cameraSpeedacceleration;
    if (glfwGetKey(window, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS && glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS)
        camera.Position -= camera.Up * cameraSpeed * cameraSpeedacceleration;
}

//check errors and print error log
static void GLClearError()
{
    while (glGetError() != GL_NO_ERROR);
}

static bool GLLogCall(const char* function, const char* file, int line)
{
    while (GLenum error = glGetError())
    {
        std::cout << "[OpenGl Error](" << error << "):" << function << "" << file << ":" << line << std::endl;
        return false;
    }
    return true;
}

// glfw: whenever the window size changed (by OS or user resize) this callback function executes
// ---------------------------------------------------------------------------------------------
void framebuffer_size_callback(GLFWwindow* window, int width, int height)
{
    // make sure the viewport matches the new window dimensions; note that width and 
    // height will be significantly larger than specified on retina displays.
    glViewport(0, 0, width, height);
}

void mouse_button_callback(GLFWwindow* window, int button, int action, int mods)
{
    ImGuiIO& io = ImGui::GetIO();
    io.AddMouseButtonEvent(button,action);

    if (button == GLFW_MOUSE_BUTTON_RIGHT)
    { 
       if (action == GLFW_PRESS && !io.WantCaptureMouse)
       {
           rightButtonPressed = true;
           glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
       }
       else if (action == GLFW_RELEASE)
       {
           rightButtonPressed = false;
           glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
       }
    }
}

void mouse_callback(GLFWwindow* window, double xposIn, double yposIn)
{
    float xpos = static_cast<float>(xposIn);
    float ypos = static_cast<float>(yposIn);

    ImGuiIO& io = ImGui::GetIO();
    io.AddMousePosEvent(xposIn, yposIn);

    if (firstMouse)
    {
        lastX = xpos;
        lastY = ypos;
        firstMouse = false;
    }

    if (rightButtonPressed && !io.WantCaptureMouse) // 只有在按下鼠标右键时才处理摄像头移动
    {
        float xoffset = xpos - lastX;
        float yoffset = lastY - ypos; // reversed since y-coordinates go from bottom to top
    
        camera.ProcessMouseMovement(xoffset, yoffset);
    }

    lastX = xpos;
    lastY = ypos;
}


void scroll_callback(GLFWwindow* window, double xoffset, double yoffset)
{
    camera.ProcessMouseScroll(static_cast<float>(yoffset));
}
