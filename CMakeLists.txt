cmake_minimum_required(VERSION 3.21)
project(OpenGLEnginePrototype LANGUAGES C CXX)

if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR
        "OpenGLEngine requires a 64-bit build because the bundled GLFW and Assimp libraries in lib/ are x64. Reconfigure CMake with an x64 generator platform or preset.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

option(EDITOR_ENABLE_GIZMO "Enable ImGuizmo integration" OFF)
option(EDITOR_ENABLE_GRID "Enable viewport grid compositor" OFF)
option(EDITOR_ENABLE_SEQUENCER "Enable ImSequencer panel" OFF)
option(EDITOR_ENABLE_NODE_GRAPH "Enable imgui-node-editor panel" OFF)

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

set(EDITOR_VENDOR_SOURCES)
if(EDITOR_ENABLE_GIZMO)
    list(APPEND EDITOR_VENDOR_SOURCES
        "${CMAKE_SOURCE_DIR}/include/vendor/ImGuizmo/ImGuizmo.cpp")
endif()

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
    ${EDITOR_VENDOR_SOURCES}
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
    EDITOR_ENABLE_GIZMO=$<BOOL:${EDITOR_ENABLE_GIZMO}>
    EDITOR_ENABLE_GRID=$<BOOL:${EDITOR_ENABLE_GRID}>
    EDITOR_ENABLE_SEQUENCER=$<BOOL:${EDITOR_ENABLE_SEQUENCER}>
    EDITOR_ENABLE_NODE_GRAPH=$<BOOL:${EDITOR_ENABLE_NODE_GRAPH}>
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

option(OCEAN_BUILD_CAPTURE "Build deterministic offscreen ocean visual checks" OFF)
if(OCEAN_BUILD_CAPTURE)
    set(OCEAN_CAPTURE_SOURCES ${APP_SOURCES})
    list(REMOVE_ITEM OCEAN_CAPTURE_SOURCES src/main.cpp)
    add_executable(OceanRenderCapture tests/ocean_render_capture.cpp ${OCEAN_CAPTURE_SOURCES})
    target_include_directories(OceanRenderCapture PRIVATE $<TARGET_PROPERTY:OpenGLEngine,INCLUDE_DIRECTORIES>)
    target_compile_definitions(OceanRenderCapture PRIVATE $<TARGET_PROPERTY:OpenGLEngine,COMPILE_DEFINITIONS>)
    target_compile_options(OceanRenderCapture PRIVATE $<TARGET_PROPERTY:OpenGLEngine,COMPILE_OPTIONS>)
    target_link_libraries(OceanRenderCapture PRIVATE ${LIBRARY_DIR}/glfw3.lib ${LIBRARY_DIR}/assimp-vc143-mt.lib opengl32.lib)
    add_custom_command(TARGET OceanRenderCapture POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_SOURCE_DIR}/assimp-vc143-mt.dll $<TARGET_FILE_DIR:OceanRenderCapture>/)
endif()
