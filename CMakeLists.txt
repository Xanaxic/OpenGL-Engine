cmake_minimum_required(VERSION 3.10)
project(OpenGLProject)

# 设置C++标准
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 设置输出目录
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# 查找依赖库
find_package(OpenGL REQUIRED)

# 设置库文件路径
set(LIBRARY_DIR ${CMAKE_SOURCE_DIR}/lib)
set(INCLUDE_DIR ${CMAKE_SOURCE_DIR}/include)

# 添加可执行文件
add_executable(BloomEffect
    src/main_bloom.cpp
    src/camera.cpp
    src/shader.cpp
    src/model.cpp
    src/mesh.cpp
    src/shader_m.cpp
    src/scene_Painter.cpp
    src/cubemap_painter.cpp
    src/stb_image.cpp
    # 注意：glad.c只在这里包含一次
    src/glad.c
)

# 包含头文件目录
target_include_directories(BloomEffect PRIVATE
    ${INCLUDE_DIR}
    ${OPENGL_INCLUDE_DIRS}
)

# 链接库文件
target_link_libraries(BloomEffect
    ${LIBRARY_DIR}/glfw3.lib
    ${LIBRARY_DIR}/assimp-vc143-mt.lib
    opengl32.lib
)

# 复制DLL文件到输出目录
add_custom_command(TARGET BloomEffect POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy
        ${LIBRARY_DIR}/assimp-vc143-mt.dll
        ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/
    COMMAND ${CMAKE_COMMAND} -E copy
        ${LIBRARY_DIR}/glfw3.dll
        ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/
    COMMENT "Copying required DLLs to output directory"
)

# 解决大小写敏感问题（Windows）
if(WIN32)
    add_compile_options(/bigobj)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
endif()

# 禁用特定警告（可选）
if(MSVC)
    add_compile_options(/wd4101)  # 禁用未使用变量警告
    add_compile_options(/wd4189) # 禁用未初始化变量警告
endif()