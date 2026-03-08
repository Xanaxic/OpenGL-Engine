cmake_minimum_required(VERSION 3.21)
project(OpenGLEnginePrototype LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

find_package(OpenGL REQUIRED)

set(LIBRARY_DIR ${CMAKE_SOURCE_DIR}/lib)
set(INCLUDE_DIR ${CMAKE_SOURCE_DIR}/include)

file(GLOB_RECURSE ENGINE_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/include/engine/*.h")
file(GLOB_RECURSE ENGINE_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/src/engine/*.cpp")
file(GLOB IMGUI_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/include/ImGui/imgui*.cpp")

list(REMOVE_ITEM ENGINE_SOURCES
    "${CMAKE_SOURCE_DIR}/src/engine/editor/node_graph_document.cpp"
    "${CMAKE_SOURCE_DIR}/src/engine/editor/sequencer_model.cpp"
    "${CMAKE_SOURCE_DIR}/src/engine/editor/viewport_compositor.cpp"
    "${CMAKE_SOURCE_DIR}/src/engine/editor/panels/node_graph_panel.cpp"
    "${CMAKE_SOURCE_DIR}/src/engine/editor/panels/sequencer_panel.cpp")

set(APP_SOURCES
    src/main.cpp
    src/camera.cpp
    src/shader.cpp
    src/model.cpp
    src/mesh.cpp
    src/stb_image.cpp
    src/glad.c
    ${ENGINE_SOURCES}
    ${IMGUI_SOURCES}
)

add_executable(OpenGLEngine
    ${APP_SOURCES}
    ${ENGINE_HEADERS}
)

target_include_directories(OpenGLEngine PRIVATE
    ${INCLUDE_DIR}
    ${INCLUDE_DIR}/ImGui
    ${INCLUDE_DIR}/vendor/ImGuizmo
    ${INCLUDE_DIR}/vendor/imgui_node_editor
    ${OPENGL_INCLUDE_DIRS}
)

target_compile_definitions(OpenGLEngine PRIVATE
    PROJECT_ROOT_DIR="${CMAKE_SOURCE_DIR}"
    _CRT_SECURE_NO_WARNINGS
)

if(MSVC)
    target_compile_options(OpenGLEngine PRIVATE /bigobj)
endif()

target_link_libraries(OpenGLEngine PRIVATE
    ${LIBRARY_DIR}/glfw3.lib
    ${LIBRARY_DIR}/assimp-vc143-mt.lib
    opengl32.lib
)

add_custom_command(TARGET OpenGLEngine POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/assimp-vc143-mt.dll
        $<TARGET_FILE_DIR:OpenGLEngine>/
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/assets
        $<TARGET_FILE_DIR:OpenGLEngine>/assets
    COMMENT "Copying runtime assets"
)
