#version 330 core
layout (location = 0) in vec3 aPos; // 本地空间中的顶点位置
layout (location = 1) in vec2 aTexCoords;

out vec2 TexCoords;

uniform mat4 model;
uniform mat4 view; // 相机的视图矩阵
uniform mat4 projection;

void main()
{
    // 直接从视图矩阵中提取位置部分，这个位置是相对于摄像机的
    vec3 cameraPos = -view[3].xyz * mat3(view);

    // 使用model矩阵来获取每个顶点的世界空间坐标
    vec3 worldPosition = vec3(model * vec4(aPos, 1.0));

    // 计算顶点相对于摄像机位置的方向，从而使平面面向摄像机
    vec3 lookAtDir = normalize(cameraPos - worldPosition);

    // 通过这个方向和上方向（这里假设是y轴上方）来计算右方向
    vec3 up = vec3(0, 1, 0);
    vec3 right = cross(up, lookAtDir);
    vec3 newUp = cross(lookAtDir, right);

    // 构建一个新的面向摄像机的模型矩阵
    mat4 billboardModel = mat4(
        vec4(right, 0),
        vec4(newUp, 0),
        vec4(lookAtDir, 0),
        vec4(worldPosition, 1)
    );

    gl_Position = projection * view * billboardModel * vec4(aPos, 1.0);
    TexCoords = aTexCoords;
}
