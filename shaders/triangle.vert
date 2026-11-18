#version 450

// 第一个示例直接在 shader 中定义顶点，暂时不需要顶点缓冲。
const vec2 positions[3] = vec2[](
    vec2( 0.0, -0.6),
    vec2( 0.6,  0.6),
    vec2(-0.6,  0.6)
);
const vec3 colors[3] = vec3[](
    vec3(1.0, 0.0, 0.0),
    vec3(0.0, 1.0, 0.0),
    vec3(0.0, 0.0, 1.0)
);

layout(location = 0) out vec3 vertexColor;

void main() {
    // w=1，因此透视除法后 xy 不变；Vulkan 深度范围是 [0,1]。
    gl_Position = vec4(positions[gl_VertexIndex], 0.0, 1.0);
    vertexColor = colors[gl_VertexIndex];
}
