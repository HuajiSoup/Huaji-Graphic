#version 450

layout(location = 0) in vec3 vertexColor;
layout(location = 0) out vec4 outColor;

void main() {
    // 光栅化阶段已经对三角形内部的顶点颜色进行了插值。
    outColor = vec4(vertexColor, 1.0);
}
