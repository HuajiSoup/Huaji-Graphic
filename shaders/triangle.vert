#version 450

// location 与 C++ 的 VkVertexInputAttributeDescription 对应。
layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inColor;
layout(location = 2) in vec3 inNormal;

// C++ 传入列主序的 MVP 与 model，总共 128 字节。
layout(push_constant) uniform Transform {
    mat4 mvp;
    mat4 model;
} transform;

layout(location = 0) out vec3 vertexColor;
layout(location = 1) out vec3 worldNormal;
layout(location = 2) out vec3 worldPosition;

void main() {
    gl_Position = transform.mvp * vec4(inPosition, 1.0);
    vertexColor = inColor;
    worldPosition = (transform.model * vec4(inPosition, 1.0)).xyz;
    // 非均匀缩放时需要逆转置，才能保持法线与表面垂直。
    worldNormal = transpose(inverse(mat3(transform.model))) * inNormal;
}
